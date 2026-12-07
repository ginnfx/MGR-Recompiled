// Ordering-table census (research). See mgr_ot_census.h.
#include "mgr_ot_census.h"

#include "mgr_ot_key.h"

#include <rex/cvar.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

REXCVAR_DEFINE_STRING(mgr_ot_census, "", "MGR/Debug",
                      "Research: label for an ordering-table census window; the render callbacks "
                      "seen while it is set are logged when it changes. Empty = off");

namespace {

struct EntryKey {
  uint32_t callback;
  uint32_t order;  // layer, priority, sub (user bits dropped)
  uint32_t vtable;
  uint32_t draw;
  bool operator==(const EntryKey&) const = default;
};

struct EntryKeyHash {
  size_t operator()(const EntryKey& k) const {
    uint64_t h = (uint64_t(k.callback) << 32) ^ k.vtable;
    h ^= (uint64_t(k.order) << 17) ^ (uint64_t(k.draw) << 7);
    return std::hash<uint64_t>{}(h);
  }
};

struct EntryTotals {
  uint64_t calls = 0;
  uint64_t executions_seen = 0;
  uint64_t last_execution = 0;
};

std::string active_label;
uint64_t executions = 0;
std::unordered_map<EntryKey, EntryTotals, EntryKeyHash> entries;

void Dump() {
  if (active_label.empty() || entries.empty()) return;
  std::vector<std::pair<EntryKey, EntryTotals>> sorted(entries.begin(), entries.end());
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
    return std::tie(a.first.order, a.first.callback, a.first.vtable) <
           std::tie(b.first.order, b.first.callback, b.first.vtable);
  });
  std::fprintf(stderr, "[ot-census] label=%s executions=%llu entries=%zu\n", active_label.c_str(),
               static_cast<unsigned long long>(executions), sorted.size());
  for (const auto& [key, totals] : sorted) {
    const mgr_ot::Key fields = mgr_ot::Unpack(key.order);
    std::fprintf(stderr,
                 "[ot-census] %s cb=%08X prio=%u.%u.%u vt=%08X draw=%08X per_exec=%.2f "
                 "seen=%llu/%llu\n",
                 active_label.c_str(), key.callback, fields.layer, fields.priority, fields.sub,
                 key.vtable, key.draw,
                 double(totals.calls) / double(std::max<uint64_t>(executions, 1)),
                 static_cast<unsigned long long>(totals.executions_seen),
                 static_cast<unsigned long long>(executions));
  }
}

}  // namespace

bool MgrOtCensusActive() { return !REXCVAR_GET(mgr_ot_census).empty() || !active_label.empty(); }

void MgrOtCensusBeginExecution() {
  const std::string label = REXCVAR_GET(mgr_ot_census);
  if (label != active_label) {
    Dump();
    active_label = label;
    executions = 0;
    entries.clear();
  }
  if (!active_label.empty()) ++executions;
}

void MgrOtCensusNote(uint32_t callback, uint32_t key_word, uint32_t vtable, uint32_t draw) {
  if (active_label.empty()) return;
  constexpr uint32_t kOrderMask = 0xFFF00000u;  // layer, priority, sub
  EntryTotals& totals = entries[{callback, key_word & kOrderMask, vtable, draw}];
  ++totals.calls;
  if (totals.last_execution != executions) {
    totals.last_execution = executions;
    ++totals.executions_seen;
  }
}
