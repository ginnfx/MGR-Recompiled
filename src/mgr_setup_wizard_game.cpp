#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::Pick(bool folder) {
  const auto chosen = MgrPickGameCopy(folder);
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

void SetupWizard::ContentGame(ui::Panel& p) {
  p.Heading("Game files");
  p.Paragraph("Choose the disc image, or the folder with default.xex and media.");
  const bool ok = picked_ && xex_ == XexCheck::kOk;
  p.Checks({{"Game", picked_ ? Shorten(copy_name_, 40) : "", !picked_ ? 0 : ok ? 1 : 2}});
  if (picked_ && !ok) p.Alert(mgr_install::Describe(xex_));
  if (ok) p.Option("game-next", "Next");
  p.Option("add-files", "Add Files", ".iso", ok);
  p.Option("add-folder", "Add Folder", {}, ok);
}

}  // namespace mgr_setup_wizard_detail
