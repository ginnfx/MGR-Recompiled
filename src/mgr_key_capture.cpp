#include "mgr_key_capture.h"

#include "mgr_keybind_text.h"

#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

#include <SDL3/SDL.h>

#include <mutex>

namespace {
// Ahead of ImGui (64) and the developer dialog (65), so the press reaches neither.
constexpr size_t kCaptureZOrder = 70;

using rex::ui::VirtualKey;

std::string ModifierName(VirtualKey key) {
  if (key == VirtualKey::kShift || key == VirtualKey::kLShift || key == VirtualKey::kRShift) return "Shift";
  if (key == VirtualKey::kControl || key == VirtualKey::kLControl || key == VirtualKey::kRControl) return "Control";
  if (key == VirtualKey::kMenu || key == VirtualKey::kLMenu || key == VirtualKey::kRMenu) return "Alt";
  return {};
}

const char* MouseName(rex::ui::MouseEvent::Button button) {
  using B = rex::ui::MouseEvent::Button;
  switch (button) {
    case B::kLeft: return "LMB";
    case B::kRight: return "RMB";
    case B::kMiddle: return "MMB";
    case B::kX1: return "X1MB";
    case B::kX2: return "X2MB";
    default: return nullptr;
  }
}

// Events arrive on the UI thread; the Options page asks from the guest thread.
class Capture final : public rex::ui::WindowInputListener {
 public:
  void Start() {
    std::lock_guard lock(mutex_);
    armed_ = true; result_.reset(); modifier_.clear();
  }
  void Cancel() {
    std::lock_guard lock(mutex_);
    armed_ = false; result_.reset(); modifier_.clear();
  }
  std::optional<std::string> Take() {
    std::lock_guard lock(mutex_);
    auto out = std::move(result_);
    result_.reset();
    return out;
  }

  void OnKeyDown(rex::ui::KeyEvent& e) override {
    std::lock_guard lock(mutex_);
    if (!armed_) return;
    e.set_handled(true);
    if (e.prev_state() || e.is_super_pressed()) return;  // key repeat, or a Cmd shortcut
    if (e.virtual_key() == VirtualKey::kEscape) return Finish("");
    // A modifier alone binds on release; with another key it becomes a chord.
    if (const std::string modifier = ModifierName(e.virtual_key()); !modifier.empty()) {
      modifier_ = modifier;
      return;
    }
    const std::string key = rex::ui::VirtualKeyToString(e.virtual_key());
    if (key.empty()) return;
    Finish(mgr_keybind_text::Chord(key, e.is_ctrl_pressed(), e.is_shift_pressed(), e.is_alt_pressed()));
  }
  // Releases always pass on, so no key stays held in the game's input.
  void OnKeyUp(rex::ui::KeyEvent& e) override {
    std::lock_guard lock(mutex_);
    if (armed_ && !modifier_.empty() && ModifierName(e.virtual_key()) == modifier_) Finish(modifier_);
  }
  void OnMouseDown(rex::ui::MouseEvent& e) override {
    std::lock_guard lock(mutex_);
    if (!armed_) return;
    e.set_handled(true);
    const char* name = MouseName(e.button());
    const SDL_Keymod mods = SDL_GetModState();
    if (!name || (mods & SDL_KMOD_GUI)) return;
    Finish(mgr_keybind_text::Chord(name, mods & SDL_KMOD_CTRL, mods & SDL_KMOD_SHIFT, mods & SDL_KMOD_ALT));
  }

 private:
  void Finish(std::string key) {
    armed_ = false; modifier_.clear();
    result_ = std::move(key);
  }

  std::mutex mutex_;
  bool armed_ = false;
  std::string modifier_;
  std::optional<std::string> result_;
};

Capture& Instance() {
  static Capture capture;
  return capture;
}
}  // namespace

void MgrKeyCaptureAttach(rex::ui::Window* window) {
  static bool attached = false;
  if (!window || attached) return;
  window->AddInputListener(&Instance(), kCaptureZOrder);
  attached = true;
}
void MgrKeyCaptureStart() { Instance().Start(); }
void MgrKeyCaptureCancel() { Instance().Cancel(); }
std::optional<std::string> MgrKeyCaptureTake() { return Instance().Take(); }
