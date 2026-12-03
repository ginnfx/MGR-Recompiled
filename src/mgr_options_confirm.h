// Keep-or-revert for display changes made in Options (fullscreen, frame rate,
// vsync, upscaling, anti-aliasing): a change applies at once, and goes back to
// the old value unless it is kept within kConfirmSeconds.
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace mgr_options_confirm {

inline constexpr int kConfirmSeconds = 15;

// True for the cvars whose change can leave the screen unusable.
bool NeedsConfirm(std::string_view key);

class Confirm {
 public:
  using Clock = std::chrono::steady_clock;
  struct Change {
    std::string key, old_value;
  };

  // Starts (or restarts) the countdown for `key`; the first old value of a key
  // is kept, so changing the same row twice still reverts to the original.
  void Begin(std::string_view key, std::string_view old_value, Clock::time_point now);
  bool Pending() const { return change_.has_value(); }
  // Whole seconds left, counted up (15 .. 1); 0 when nothing is pending.
  int SecondsLeft(Clock::time_point now) const;
  // The change to undo once the countdown has run out, else nothing.
  std::optional<Change> Expired(Clock::time_point now);
  // Ends the countdown; Revert returns the change to undo.
  void Keep() { change_.reset(); }
  std::optional<Change> Revert();

 private:
  std::optional<Change> change_;
  Clock::time_point deadline_{};
};

}  // namespace mgr_options_confirm
