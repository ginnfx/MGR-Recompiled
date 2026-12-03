#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::ContentIntro(ui::Panel& p) {
  p.Heading("Setup");
  if (LocationMissing()) {
    p.Help("The game files are on a drive that isn't connected.");
    p.Alert("Connect " + Tilde(install_root_.parent_path()) +
                " and open the app again, or install again.",
            ui::kIce);
  } else if (reason_ == MgrSetupReason::kDamaged) {
    p.Help("Your game files need to be added again.");
  } else if (reason_ == MgrSetupReason::kRequested || reason_ == MgrSetupReason::kAddContent) {
    p.Help("The game is already installed.");
    p.Option("play", "Play");
    p.Option("add-content", "Add DLC or Title Update");
    p.Option("intro-next", "Reinstall", {}, true);
    return;
  } else {
    p.Help("Install your Xbox 360 copy of the game.");
  }
  p.Option("intro-next", "Install");
  p.Option("quit", "Quit", {}, true);
}

}  // namespace mgr_setup_wizard_detail
