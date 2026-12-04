// Keep-or-revert for the Video page: the values are noted on entering the page,
// and leaving it with any of them changed asks once. Revert, cancel or the
// timeout puts every changed value back.
#pragma once

#include <chrono>
#include <string>
#include <vector>

namespace mgr_options_confirm {

inline constexpr int kConfirmSeconds = 15;

struct Setting {
  std::string key, value;
  bool operator==(const Setting&) const = default;
};
using Settings = std::vector<Setting>;

// The entries of `before` whose value differs in `after`, with their old values.
Settings Changed(const Settings& before, const Settings& after);

class Confirm {
 public:
  using Clock = std::chrono::steady_clock;

  // Opens the prompt for `changes` (old values), with Keep selected. Does
  // nothing when there are none. Returns whether the prompt is open.
  bool Open(Settings changes, Clock::time_point now);
  bool Pending() const { return !changes_.empty(); }
  // Whole seconds left, counted up (15 .. 1); 0 when nothing is pending.
  int SecondsLeft(Clock::time_point now) const;
  bool Expired(Clock::time_point now) const { return Pending() && now >= deadline_; }
  bool KeepSelected() const { return keep_selected_; }
  void Select(bool keep) { keep_selected_ = keep; }
  // Both close the prompt; Revert returns the values to put back.
  void Keep() { changes_.clear(); }
  Settings Revert();

 private:
  Settings changes_;
  Clock::time_point deadline_{};
  bool keep_selected_ = true;
};

}  // namespace mgr_options_confirm
