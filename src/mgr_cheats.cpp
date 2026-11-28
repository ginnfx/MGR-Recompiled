// Cheats from the PC "Metal Gear Rising Cheat Table" (v0.8), as options. Each one hooks the
// 360 function that matches the PC code the table patched (found by instruction shape).
#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <cstdio>
#include <cstring>

#include "mgr_game_addresses.h"

REX_EXTERN(MGR_IMP(Game_PlayerAddDamage));
REX_EXTERN(MGR_IMP(Game_BehaviorAddDamage));
REX_EXTERN(MGR_IMP(Game_PlayerUseFuel));
REX_EXTERN(MGR_IMP(Game_ItemUse));

REXCVAR_DEFINE_BOOL(mgr_cheat_infinite_health, false, "MGR/Cheats", "Raiden takes no damage");
REXCVAR_DEFINE_BOOL(mgr_cheat_one_hit_kill, false, "MGR/Cheats", "Any hit kills an enemy");
REXCVAR_DEFINE_BOOL(mgr_cheat_infinite_blade_mode, false, "MGR/Cheats", "Blade Mode never drains");
REXCVAR_DEFINE_BOOL(mgr_cheats_trace, false, "MGR/Cheats", "Log damage, fuel and item events");
REXCVAR_DEFINE_BOOL(mgr_cheat_infinite_items, false, "MGR/Cheats",
                    "Grenades, recovery items and other consumables are not used up");

namespace {
// Health (int) of every behaviour object, player and enemies (PC +0x870).
constexpr uint32_t kHealthOffset = 0x860;

int32_t LoadS32(const uint8_t* base, uint32_t address) {
  uint32_t value;
  std::memcpy(&value, base + address, sizeof(value));
  return static_cast<int32_t>(__builtin_bswap32(value));
}
}  // namespace

// Player takes damage: r3 = player, r4 = damage.
extern "C" REX_FUNC(Game_PlayerAddDamage) {
  const uint32_t player = ctx.r3.u32, damage = ctx.r4.u32;
  const int32_t before = player ? LoadS32(base, player + kHealthOffset) : 0;
  if (!REXCVAR_GET(mgr_cheat_infinite_health)) MGR_IMP(Game_PlayerAddDamage)(ctx, base);
  if (REXCVAR_GET(mgr_cheats_trace) && player)
    std::fprintf(stderr, "[mgr-cheats] player damage %d: health %d -> %d\n", static_cast<int32_t>(damage), before,
                 LoadS32(base, player + kHealthOffset));
}

// Enemy (any non-player behaviour) takes damage: r3 = object, r4 = damage, r5 = keep alive.
extern "C" REX_FUNC(Game_BehaviorAddDamage) {
  if (REXCVAR_GET(mgr_cheat_one_hit_kill) && ctx.r3.u32 && static_cast<int32_t>(ctx.r4.u32) > 0) {
    const int32_t health = LoadS32(base, ctx.r3.u32 + kHealthOffset);
    if (health > static_cast<int32_t>(ctx.r4.u32)) ctx.r4.u64 = static_cast<uint32_t>(health);
  }
  const uint32_t object = ctx.r3.u32, damage = ctx.r4.u32;
  MGR_IMP(Game_BehaviorAddDamage)(ctx, base);
  if (REXCVAR_GET(mgr_cheats_trace) && object)
    std::fprintf(stderr, "[mgr-cheats] enemy damage %d: health now %d\n", static_cast<int32_t>(damage),
                 LoadS32(base, object + kHealthOffset));
}

// Blade Mode drains fuel: r3 = player, f1 = amount.
extern "C" REX_FUNC(Game_PlayerUseFuel) {
  if (REXCVAR_GET(mgr_cheats_trace)) std::fprintf(stderr, "[mgr-cheats] fuel use %.3f\n", ctx.f1.f64);
  if (REXCVAR_GET(mgr_cheat_infinite_blade_mode)) return;
  MGR_IMP(Game_PlayerUseFuel)(ctx, base);
}

// A consumable is used: r3 = item possession object.
extern "C" REX_FUNC(Game_ItemUse) {
  if (REXCVAR_GET(mgr_cheats_trace)) std::fprintf(stderr, "[mgr-cheats] item use\n");
  if (REXCVAR_GET(mgr_cheat_infinite_items)) return;
  MGR_IMP(Game_ItemUse)(ctx, base);
}
