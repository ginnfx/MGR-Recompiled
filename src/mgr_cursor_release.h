// Click to capture the mouse (header only, unit tested). Mouse camera used to lock the cursor
// from the moment the game started, which also hid the menu bar in fullscreen. Now the cursor
// stays free until the player clicks in the game; Escape or leaving the app frees it again.
#pragma once

#include <optional>

namespace mgr_cursor {

class MouseCapture {
 public:
  // Each call returns the mouse look value to set when it should change. While the Options menu is
  // open every call is ignored: the menu has switched mouse look off itself and puts back whatever
  // was set when it opened, so changing it now would be undone or would contradict it.
  [[nodiscard]] std::optional<bool> OnClick(bool options_open) { return Set(true, options_open); }
  [[nodiscard]] std::optional<bool> OnRelease(bool options_open) {
    return Set(false, options_open);
  }
  // The menu item: capture when free, release when captured.
  [[nodiscard]] std::optional<bool> OnToggle(bool options_open) {
    return Set(!captured_, options_open);
  }
  [[nodiscard]] bool captured() const { return captured_; }

 private:
  std::optional<bool> Set(bool want, bool options_open) {
    if (options_open || captured_ == want) return std::nullopt;
    captured_ = want;
    return want;
  }

  bool captured_ = false;
};

}  // namespace mgr_cursor
