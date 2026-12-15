// Private to the setup wizard sources (mgr_setup_wizard*.cpp): the dialog class
// and the helpers its screens share.
#pragma once

#include "mgr_setup_wizard.h"

#include <SDL3/SDL.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <exception>
#include <vector>

#include "mgr_bundle_paths.h"
#include "mgr_disc_source.h"
#include "mgr_game_install.h"
#include "mgr_title_update.h"
#include "mgr_setup_ui.h"

namespace mgr_setup_wizard_detail {

namespace fs = std::filesystem;
namespace ui = mgr_setup_ui;
using mgr_install::DlcCheck;
using mgr_install::XexCheck;

constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
constexpr uint64_t kSpaceMargin = 256ull << 20;  // logs, cache and the install marker

std::string GiB(uint64_t bytes);
std::string Tilde(const fs::path& path);
std::string Shorten(const std::string& text, size_t max);
// The key or click that opened a file picker is released inside the picker, so
// ImGui would think it is still held after it closes.
inline void ForgetHeldInput() {
  ImGui::GetIO().ClearInputKeys();
  ImGui::GetIO().ClearInputMouse();
}

// Controller buttons, latched by an SDL event watch and consumed per frame.
enum PadBits : uint32_t { kPadUp = 1, kPadDown = 2, kPadA = 4, kPadB = 8, kPadAny = 16, kPadPlayStation = 32 };

class SetupWizard final : public rex::ui::ImGuiDialog {
 public:
  SetupWizard(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
              const MgrSetupPaths& paths, MgrSetupReason reason, std::function<void(bool)> done)
      : ImGuiDialog(drawer),
        immediate_(immediate),
        data_root_(paths.data_root),
        install_root_(mgr_bundle::ContentRoot(paths.data_root)),
        reason_(reason),
        done_(std::move(done)),
        screen_(FirstScreen(reason)),
        add_content_(reason == MgrSetupReason::kAddContent),
        tu_installed_(mgr_install::IsTitleUpdateInstalled(data_root_)) {
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    SDL_AddEventWatch(WatchPad, this);
    // Dev/test: with MGR_SETUP_PICK_DLC the content page picks at once (hidden runs).
    if (add_content_ && std::getenv("MGR_SETUP_PICK_DLC")) PickDlc();
    OpenScreenForTest();
  }

  ~SetupWizard() override {
    SDL_RemoveEventWatch(WatchPad, this);
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
    for (auto* pad : pads_) SDL_CloseGamepad(pad);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  }

 protected:
  void OnDraw(ImGuiIO& io) override;
  // Dev/test: MGR_SETUP_SCREEN=game|dlc|space|failed|done opens that screen, so hidden
  // runs (MGR_SETUP_CAPTURE_DIR) can capture each one.
  void OpenScreenForTest();

 private:
  // Same pages as Unleashed Recompiled's installer.
  enum class Screen { kIntro, kGame, kDlc, kSpace, kInstall, kFailed, kDone };

  static Screen FirstScreen(MgrSetupReason reason) {
    if (reason == MgrSetupReason::kAddContent) return Screen::kDlc;
    return Screen::kIntro;
  }

  struct Dlc {
    fs::path path;
    mgr_install::DlcPackage info;
  };

  static bool SDLCALL WatchPad(void* self, SDL_Event* event);
  void Go(Screen screen);
  void Finish(bool installed);
  void UsePcGame();
  void Pick(bool folder);
  void PickDlc();
  void PickLocation();
  // Only a first install may move the game: a title update links into game/.
  bool CanChooseLocation() const { return reason_ == MgrSetupReason::kFirstRun && !add_content_; }
  // install_root_ is on a drive that isn't connected.
  bool LocationMissing() const;
  void CheckPicked(const fs::path& path);  // worker thread
  std::string DlcNotes();                  // problems, with dlc_mutex_ held
  std::string DlcInfo();                   // informational, with dlc_mutex_ held
  void StartInstall();
  void Content(ui::Panel& panel);
  // One per screen, each defined in its own mgr_setup_wizard_<screen>.cpp.
  void ContentIntro(ui::Panel& p);
  void ContentGame(ui::Panel& p);
  void ContentDlc(ui::Panel& p);
  void ContentSpace(ui::Panel& p);
  void ContentInstall(ui::Panel& p);
  void ContentFailed(ui::Panel& p);
  void ContentDone(ui::Panel& p);
  void AdvanceWhenInstallFinished();  // install worker done: pick the next screen
  uint64_t RequiredBytes();
  uint64_t DlcBytes();
  std::string DrawScreen(ImDrawList* dl, ImVec2 size, uint32_t pad, bool confirm);
  // The footer follows the last device used, or the BUTTON PROMPTS option when set.
  mgr_setup_ui::PromptKeys FooterKeys() const;
  void Act(const std::string& id);
  void KeepInstalling();
  std::string AutoConfirm();
  void Back();

  rex::ui::ImmediateDrawer* immediate_;
  fs::path data_root_;
  // Where game/ and game-tu4/ go: data_root_ or a folder on another drive.
  fs::path install_root_;
  MgrSetupReason reason_;
  std::function<void(bool)> done_;
  Screen screen_;
  // DLC and title update only: the installed game stays as it is.
  bool add_content_ = false;
  // Title update 4 already in data_root/game-tu4 (checked once, not every frame).
  bool tu_installed_ = false;
  static constexpr int kNoFocus =
      -1;  // no option highlighted until an arrow or the mouse picks one
  int focus_ = 0;
  bool pad_mode_ = false;
  bool pad_playstation_ = false;  // the last pad used was a PlayStation one
  bool finished_ = false;
  ui::Backdrop backdrop_;
  ui::Panel panel_;

  std::atomic<uint32_t> pad_edges_{0};
  std::vector<SDL_Gamepad*> pads_;

  // The chosen copy and its check.
  std::unique_ptr<mgr_install::GameSource> source_;
  std::string copy_name_;
  XexCheck xex_ = XexCheck::kNotXex;
  bool picked_ = false;
  std::string pc_problem_;  // why the Steam PC version can't be used (empty: not tried)

  std::mutex dlc_mutex_;
  std::vector<Dlc> dlc_;
  // Title update 4 picked with the DLC files (installed to game-tu4 after the game).
  std::optional<Dlc> title_update_;
  std::atomic<int> dlc_checking_{0};
  // Problems by file name, kept across picks; a good copy with the same name
  // clears its note. kEmptyPickNote is the latest pick finding nothing.
  static constexpr const char* kEmptyPickNote = "";
  std::map<std::string, std::string> notes_;
  std::set<std::string> avatar_files_;  // skipped, by file name

  // Install worker.
  std::thread worker_;
  std::atomic<bool> cancel_{false};
  std::atomic<bool> confirm_cancel_{false};
  std::atomic<uint64_t> done_bytes_{0};
  std::atomic<bool> worker_done_{false};
  mgr_install::InstallResult result_;
  uint64_t total_bytes_ = 0;
};

}  // namespace mgr_setup_wizard_detail
