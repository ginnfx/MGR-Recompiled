#include "mgr_setup_wizard_internal.h"

#include <cstdlib>

#include "mgr_pc_game.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::Pick(bool folder) {
  const auto chosen = MgrPickGameCopy(folder);
  ForgetHeldInput();
  if (!chosen) return;
  picked_ = true;
  copy_name_ = chosen->filename().string();
  if (folder) {
    std::error_code ec;
    source_ = fs::is_regular_file(*chosen / "default.xex", ec)
                  ? std::make_unique<mgr_install::FolderSource>(*chosen)
                  : nullptr;
  } else {
    source_ = mgr_install::OpenDiscImage(*chosen);
  }
  xex_ = source_ ? mgr_install::CheckSourceXex(*source_) : XexCheck::kNotXex;
  REXLOG_INFO("Setup: {} -> {}", chosen->string(), mgr_install::Describe(xex_));
  Go(Screen::kGame);  // focus lands on Next when the copy is good
}

// The player's Steam copy of the PC version: checked, recorded, then this app hands over to its executable.
void SetupWizard::UsePcGame() {
  const char* home = std::getenv("HOME");
  const auto check = mgr_pc::CheckGame(home ? mgr_pc::FindSteamGame(home) : std::nullopt);
  REXLOG_INFO("Setup: Steam PC version: {}", mgr_pc::Describe(check));
  if (check != mgr_pc::GameCheck::kOk) {
    pc_problem_ = mgr_pc::Describe(check);
    return;
  }
  if (!mgr_pc::SetChosen(data_root_, true)) {
    pc_problem_ = "The choice could not be saved in " + data_root_.string();
    return;
  }
  mgr_pc::Launch();  // returns only if it failed
  mgr_pc::SetChosen(data_root_, false);
  pc_problem_ = "This build of the app doesn't include the PC version.";
}

void SetupWizard::ContentGame(ui::Panel& p) {
  p.Heading("Game files");
  p.Help("Choose your disc image or game folder, or use the Steam PC version.");
  const bool ok = picked_ && xex_ == XexCheck::kOk;
  if (picked_) p.Checks({{"Game", Shorten(copy_name_, 40), ok ? 1 : 2}});
  if (picked_ && !ok) p.Alert(mgr_install::Describe(xex_));
  if (!pc_problem_.empty()) p.Alert(pc_problem_);
  if (ok) p.Option("game-next", "Next");
  p.Option("add-files", "Add Files", {}, ok);
  p.Option("add-folder", "Add Folder", {}, ok);
  if (mgr_pc::Binary()) p.Option("pc-game", "Steam PC Version", {}, ok);
}

}  // namespace mgr_setup_wizard_detail
