// Guest post-processing experiments for 4B4E080A / 0.0.0.4 (see
// research/postfx-removal.md). Strong symbols override the generated weak
// entry points; __imp__sub_* is the original implementation.
//
// mgr_bloom (default on): when off, the per-scene filter draw (sub_828559D0,
// vtable 0x821DAD20 slot 1, the console counterpart of PC cFilter::draw) skips
// its four glare-level calls to sub_82853E68 (320x176, 80x48, 48x32, 48x32:
// a downsample, three blur passes and three resolves each) and its three direct
// sub_82853408 composites that read them. Skips are keyed by guest return
// address, so the trailing sub_828546F8 copy (which also calls sub_82853408)
// and all other callers are untouched. The glare targets have no other runtime
// reader (research/postfx-removal.md).
//
// The bright pass sub_828538C0 and the two quads (sub_82793BE0) that fill the
// glare source target must still run: skipping them was tried and turns the
// whole image red with white blocks (2026-10-22 captures), so that target has a
// reader beyond the glare chain.
//
// Ordering-table diagnostics (render thread, environment only):
//   MGR_OT_PROFILE=1      CPU time per render callback of the OT executor.
//   MGR_OT_SKIP=hex,...   do not call these callbacks. Research only: the
//                         skipped work's consumers are not preserved.
#include "mgr_camera.h"
#include "mgr_ot_census.h"
#include "mgr_ot_key.h"
#include "mgr_game_addresses.h"

#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <algorithm>
#include <iterator>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

REX_EXTERN(MGR_IMP(Game_OtExecute));
REX_EXTERN(MGR_IMP(Game_GlareLevel));
REX_EXTERN(MGR_IMP(Game_GlareComposite));

REXCVAR_DEFINE_BOOL(mgr_bloom, true, "MGR/Graphics",
                    "Glare/bloom glow of the scene filter. Off skips the blur chain and its "
                    "composites (about 19 small passes and 12 resolves per frame); the image "
                    "loses the glow around lights and Blade Mode effects");

namespace {

using Clock = std::chrono::steady_clock;

// OT manager (sub_82794780 registers into it) and the executor's layout.
constexpr uint32_t kOtManager = mgr::game::kOtManager;
constexpr uint32_t kOtManagerEnabled = 100;
constexpr uint32_t kOtManagerFirst = 60;
constexpr uint32_t kOtEntryKey = 0;
constexpr uint32_t kOtEntryCallback = 8;
constexpr uint32_t kOtEntryArgument = 12;
constexpr uint32_t kOtEntryNext = 20;
constexpr uint32_t kOtFrameSize = 112;
constexpr uint32_t kOtKeyOffset = 80;  // callback r3: {u8 layer, u8 priority, u16 stale, u32 user}
constexpr uint32_t kOtCallReturn = mgr::game::kOtCallReturn;
constexpr uint32_t kOtSpriteThunk = mgr::game::kOtSpriteThunk;
constexpr uint32_t kVtableDrawSlot = 4;  // vtable[1], what the thunk calls
constexpr uint32_t kOtMenuLayerClass = mgr::game::kOtMenuLayerClass;
constexpr uint32_t kOtReportExecutions = 300;
constexpr size_t kOtReportCallbacks = 64;

uint32_t LoadU32(const uint8_t* base, uint32_t address) {
  uint32_t value;
  std::memcpy(&value, base + address, sizeof(value));
  return __builtin_bswap32(value);
}

void StoreU32(uint8_t* base, uint32_t address, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(base + address, &value, sizeof(value));
}

const std::unordered_set<uint32_t>& OtSkipped() {
  static const std::unordered_set<uint32_t> skipped = [] {
    auto parsed = mgr_ot::ParseAddressList(std::getenv("MGR_OT_SKIP"));
    for (uint32_t address : parsed) {
      std::fprintf(stderr, "[mgr-ot] MGR_OT_SKIP: not calling render callback %08X\n", address);
    }
    return parsed;
  }();
  return skipped;
}

bool OtProfiling() {
  static const bool enabled = [] {
    const char* value = std::getenv("MGR_OT_PROFILE");
    return value && value[0] == '1';
  }();
  return enabled;
}

struct OtCallbackTotals {
  uint32_t key = 0;  // last sort key word: layer, priority, sub-priority
  uint64_t calls = 0;
  uint64_t ns = 0;
};

// Only the guest render thread runs the executor.
std::unordered_map<uint32_t, OtCallbackTotals> ot_totals;
uint64_t ot_executions = 0;
uint64_t ot_total_ns = 0;

void ReportOtProfile() {
  std::vector<std::pair<uint32_t, OtCallbackTotals>> ranked(ot_totals.begin(), ot_totals.end());
  std::sort(ranked.begin(), ranked.end(),
            [](const auto& x, const auto& y) { return x.second.ns > y.second.ns; });
  const double executions = double(ot_executions);
  std::fprintf(stderr, "[mgr-ot] %llu executions: %.3f ms render callbacks per execution\n",
               static_cast<unsigned long long>(ot_executions), ot_total_ns / 1e6 / executions);
  for (size_t i = 0; i < std::min(ranked.size(), kOtReportCallbacks); ++i) {
    const auto& [callback, totals] = ranked[i];
    const mgr_ot::Key key = mgr_ot::Unpack(totals.key);
    std::fprintf(stderr, "[mgr-ot]   %7.3f ms  x%5.2f  prio %u.%u.%u  %08X\n",
                 totals.ns / 1e6 / executions, totals.calls / executions, key.layer,
                 key.priority, key.sub, callback);
  }
  ot_totals.clear();
  ot_executions = 0;
  ot_total_ns = 0;
}

// Return addresses (ctx.lr) of the calls inside the per-scene filter draw.
using mgr::game::kGlareCompositeReturns;
using mgr::game::kGlareLevelReturns;

template <size_t N>
bool ReturnsTo(const PPCContext& ctx, const uint32_t (&returns)[N]) {
  return std::find(std::begin(returns), std::end(returns), uint32_t(ctx.lr)) != std::end(returns);
}

template <size_t N>
bool SkipBloomCall(const PPCContext& ctx, const uint32_t (&returns)[N]) {
  return ReturnsTo(ctx, returns) && !REXCVAR_GET(mgr_bloom);
}

// True when the list holds the menu layer (pause, options, weapon wheel): its
// thunk object's first word is the menu layer class.
bool ListHasMenuLayer(const uint8_t* base, uint32_t entry, uint32_t max_entries) {
  for (uint32_t walked = 0; entry && walked < max_entries; ++walked) {
    const uint32_t callback = LoadU32(base, entry + kOtEntryCallback);
    const uint32_t argument = LoadU32(base, entry + kOtEntryArgument);
    if (callback == kOtSpriteThunk && argument && LoadU32(base, argument) == kOtMenuLayerClass)
      return true;
    entry = LoadU32(base, entry + kOtEntryNext);
  }
  return false;
}

}  // namespace

// OT executor: walks the manager's sorted entry list and calls each
// callback(r3 = key, r4 = argument). Mirrors the guest loop exactly when a
// diagnostic is enabled; otherwise the original runs.
extern "C" REX_FUNC(Game_OtExecute) {
  const bool profiling = OtProfiling();
  const auto& skipped = OtSkipped();
  const bool census = MgrOtCensusActive();
  if (!profiling && skipped.empty() && !census && !MgrHudHideActive()) {
    MGR_IMP(Game_OtExecute)(ctx, base);
    return;
  }
  if (census) MgrOtCensusBeginExecution();
  if (!LoadU32(base, kOtManager + kOtManagerEnabled)) return;
  uint32_t entry = LoadU32(base, kOtManager + kOtManagerFirst);
  if (!entry) return;
  const uint32_t caller_stack = ctx.r1.u32;
  const uint32_t frame = caller_stack - kOtFrameSize;
  StoreU32(base, frame, caller_stack);  // back chain, as stwu would write
  ctx.r1.u32 = frame;
  const uint32_t key = frame + kOtKeyOffset;
  const auto execution_start = Clock::now();
  // A cyclic or corrupted list would hang the render thread: stop after a generous bound.
  constexpr uint32_t kOtMaxEntries = 1u << 16;
  if (MgrHudHideActive()) MgrHudSetMenuOpen(ListHasMenuLayer(base, entry, kOtMaxEntries));
  uint32_t walked = 0;
  while (entry) {
    if (++walked > kOtMaxEntries) {
      std::fprintf(stderr, "[mgr-postfx] OT list longer than %u entries, stopped\n", kOtMaxEntries);
      break;
    }
    const uint32_t current = entry;
    entry = LoadU32(base, current + kOtEntryNext);
    const uint32_t callback = LoadU32(base, current + kOtEntryCallback);
    if (!callback) continue;
    const uint32_t word = LoadU32(base, current + kOtEntryKey);
    const mgr_ot::Key fields = mgr_ot::Unpack(word);
    base[key + 0] = uint8_t(fields.layer);
    base[key + 1] = uint8_t(fields.priority);
    StoreU32(base, key + 4, fields.user);
    const uint32_t argument = LoadU32(base, current + kOtEntryArgument);
    // The thunk itself reads object->vtable[1] right after, so both are valid
    // whenever the game is about to call it with a non-null object.
    uint32_t vtable = 0;
    uint32_t draw = 0;
    if (callback == kOtSpriteThunk && argument) {
      vtable = LoadU32(base, argument);
      if (vtable) draw = LoadU32(base, vtable + kVtableDrawSlot);
    }
    if (census) MgrOtCensusNote(callback, word, vtable, draw);
    if (skipped.count(callback) ||
        MgrHudCallbackHidden(fields.layer, fields.priority, callback, vtable))
      continue;
    ctx.last_indirect_target = callback;  // reported if the address is invalid
    PPCFunc* function = rex::runtime::ResolveIndirectFunction(callback);
    ctx.r3.u64 = key;
    ctx.r4.u64 = argument;
    ctx.lr = kOtCallReturn;
    const auto start = Clock::now();
    function(ctx, base);
    if (profiling) {
      OtCallbackTotals& totals = ot_totals[callback];
      totals.key = word;
      ++totals.calls;
      totals.ns += uint64_t(
          std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
    }
  }
  ctx.r1.u32 = caller_stack;
  if (!profiling) return;
  ot_total_ns += uint64_t(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - execution_start)
          .count());
  if (++ot_executions >= kOtReportExecutions) ReportOtProfile();
}

// Glare level: downsample, three blur passes and resolves (no return value).
extern "C" REX_FUNC(Game_GlareLevel) {
  if (SkipBloomCall(ctx, kGlareLevelReturns)) return;
  MGR_IMP(Game_GlareLevel)(ctx, base);
}

// Filter08 composite of a glare level onto the scene (no return value).
extern "C" REX_FUNC(Game_GlareComposite) {
  if (SkipBloomCall(ctx, kGlareCompositeReturns)) return;
  MGR_IMP(Game_GlareComposite)(ctx, base);
}

