// Short notices drawn over the game (achievement unlocks, and any other
// one-line message through MgrShowToast) and the achievements list. The
// default renderer has no SDK ImGui drawer, so the host brings its own and
// draws on the game's presents, only while a toast or the list is showing.
#pragma once

#include <filesystem>
#include <memory>
#include <string>

namespace rex::ui {
class AchievementNotificationDialog;
class Window;
}  // namespace rex::ui

struct MgrToast {
  std::string title;  // small first line, e.g. "Achievement unlocked"
  std::string text;   // the main line
};

// Queues a toast on the running host. Any thread. False when there is no host
// (Xenos renderer, or the game has not launched yet).
bool MgrShowToast(MgrToast toast);

// Shows the "Keep these settings?" window, or hides it (nullopt). Any thread.
// False when there is no host to draw it.
struct MgrConfirmView;
bool MgrSetConfirmPopup(const MgrConfirmView* view);

// Opens or closes the achievements list (also bound to F7). UI thread.
void MgrToggleAchievementList();
// Adds "Achievements (F7)" to the application menu (mgr_achievements_menu_mac.mm).
void MgrAddAchievementsMenuItem();

// The host, handed to the SDK as its achievement notification UI
// (rex::ReXApp::CreateAchievementNotificationDialog), which owns it. UI thread,
// before the guest starts presenting. nullptr when the default renderer is off.
std::unique_ptr<rex::ui::AchievementNotificationDialog> MgrCreateToastHost(rex::ui::Window* window);
