#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::ContentIntro(ui::Panel& p) {
  p.Heading("Kept you waiting, huh?");
  if (reason_ == MgrSetupReason::kDamaged) {
    p.Paragraph("Your game files didn't pass the launch check. Add your copy again.");
  } else if (reason_ == MgrSetupReason::kRequested || reason_ == MgrSetupReason::kAddContent) {
    p.Paragraph("The game is already installed.");
    p.Option("play", "Play");
    p.Option("add-content", "Add DLC or Title Update");
    p.Option("intro-next", "Reinstall", {}, true);
    return;
  } else {
    p.Paragraph("Install your own Xbox 360 copy of Metal Gear Rising: Revengeance.");
  }
  p.Option("intro-next", "Next");
  p.Option("quit", "Quit", {}, true);
}

}  // namespace mgr_setup_wizard_detail
