#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

uint64_t SetupWizard::RequiredBytes() {
  uint64_t total = add_content_ ? 0 : mgr_install::TotalBytes(mgr_install::Manifest());
  std::lock_guard lock(dlc_mutex_);
  for (const auto& d : dlc_) total += d.info.size;
  if (title_update_) total += title_update_->info.size;
  return total;
}

void SetupWizard::ContentSpace(ui::Panel& p) {
  p.Heading("Install");
  p.Paragraph("The content will be installed to:");
  p.Paragraph(Tilde(data_root_), ui::kAsh, ui::GetFonts().mono);
  const uint64_t required = RequiredBytes() + kSpaceMargin;
  std::error_code ec;
  const auto space = fs::space(data_root_.parent_path(), ec);
  p.Paragraph("Needs " + GiB(required) + "  ·  free " +
              (ec ? std::string("unknown") : GiB(space.available)));
  if (!ec && space.available < required) {
    p.Alert("There isn't enough free space.");
    return;
  }
  p.Option("install", "Next");
}

}  // namespace mgr_setup_wizard_detail
