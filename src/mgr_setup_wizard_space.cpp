#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

namespace {

// fs::space needs a folder that exists; the install folder may not yet.
fs::path ExistingAncestor(fs::path path) {
  std::error_code ec;
  while (!path.empty() && path != path.root_path() && !fs::exists(path, ec))
    path = path.parent_path();
  return path;
}

}  // namespace

bool SetupWizard::LocationMissing() const {
  std::error_code ec;
  return install_root_ != data_root_ && !fs::exists(install_root_.parent_path(), ec);
}

void SetupWizard::PickLocation() {
  const auto chosen = MgrPickInstallFolder();
  ForgetHeldInput();
  if (!chosen) return;
  install_root_ = *chosen == data_root_ || *chosen == data_root_.parent_path()
                      ? data_root_
                      : *chosen / mgr_bundle::kDataFolderName;
  REXLOG_INFO("Setup: install location {}", install_root_.string());
}

uint64_t SetupWizard::RequiredBytes() {
  uint64_t total = add_content_ ? 0 : mgr_install::TotalBytes(mgr_install::Manifest());
  std::lock_guard lock(dlc_mutex_);
  for (const auto& d : dlc_) total += d.info.size;
  if (title_update_) total += title_update_->info.size;
  return total;
}

void SetupWizard::ContentSpace(ui::Panel& p) {
  p.Heading("Install");
  p.Help("");
  const uint64_t required = RequiredBytes() + kSpaceMargin;
  std::error_code ec;
  const auto space = fs::space(ExistingAncestor(install_root_), ec);
  p.Facts(
      {{"INSTALL TO", Tilde(install_root_), true},
       {"SPACE", "Needs " + GiB(required) + ", " +
                     (ec ? std::string("free space unknown") : GiB(space.available) + " free")}});
  const bool fits = ec || space.available >= required;
  if (!fits) p.Alert("There isn't enough free space.");
  if (fits) p.Option("install", "Start");
  if (CanChooseLocation()) p.Option("change-location", "Change Location", {}, true);
}

}  // namespace mgr_setup_wizard_detail
