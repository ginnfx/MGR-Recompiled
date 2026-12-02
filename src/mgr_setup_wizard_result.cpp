#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::ContentFailed(ui::Panel& p) {
  p.Heading("Installation failed");
  p.Alert(result_.error);
  p.Option("retry", "Retry");
  p.Option("quit", "Quit", {}, true);
}

void SetupWizard::ContentDone(ui::Panel& p) {
  p.Heading(add_content_ ? "Content added" : "Installation complete");
  p.Paragraph("Play to start the game.");
  p.Option("play", "Play");
}

}  // namespace mgr_setup_wizard_detail
