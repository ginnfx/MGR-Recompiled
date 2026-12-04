#include "mgr_options_confirm.h"

#include <algorithm>
#include <utility>

namespace mgr_options_confirm {

Settings Changed(const Settings& before, const Settings& after) {
  Settings changed;
  for (const Setting& old : before) {
    const auto now = std::find_if(after.begin(), after.end(),
                                  [&](const Setting& s) { return s.key == old.key; });
    if (now != after.end() && now->value != old.value) changed.push_back(old);
  }
  return changed;
}

bool Confirm::Open(Settings changes, Clock::time_point now) {
  changes_ = std::move(changes);
  keep_selected_ = true;
  deadline_ = now + std::chrono::seconds(kConfirmSeconds);
  return Pending();
}

int Confirm::SecondsLeft(Clock::time_point now) const {
  if (!Pending() || now >= deadline_) return 0;
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline_ - now).count();
  return int((left + 999) / 1000);
}

Settings Confirm::Revert() { return std::exchange(changes_, {}); }

}  // namespace mgr_options_confirm
