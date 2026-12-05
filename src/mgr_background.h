// What the app does while another app is in front: the game is told the system
// overlay opened (it pauses itself, as on the console) and the sound is muted.
#pragma once

#include <rex/ui/window_listener.h>

// A window listener; add it once the window exists.
class MgrBackgroundListener : public rex::ui::WindowListener {
 public:
  void OnLostFocus(rex::ui::UISetupEvent& event) override;
  void OnGotFocus(rex::ui::UISetupEvent& event) override;

 private:
  // What this listener changed, so only that is undone.
  bool paused_ = false, muted_ = false;
};
