// Waits for one key or mouse button press for the Options Controls page. The
// press is taken from the window before the game's keyboard input sees it.
#pragma once

#include <optional>
#include <string>

namespace rex::ui {
class Window;
}

// Listens on `window` (once, after it opens).
void MgrKeyCaptureAttach(rex::ui::Window* window);
// Arms the capture; the press already in flight is not taken.
void MgrKeyCaptureStart();
void MgrKeyCaptureCancel();
// The result once the player pressed something: a keybind name such as "Space",
// "Shift+A" or "LMB", or empty when they pressed Escape to cancel.
std::optional<std::string> MgrKeyCaptureTake();
