#include "mgr_setup_wizard_internal.h"

#include <sys/stat.h>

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

uint64_t SetupWizard::DlcBytes() {
  std::lock_guard lock(dlc_mutex_);
  uint64_t total = 0;
  for (const auto& d : dlc_) total += d.info.size;
  return total;
}

void SetupWizard::ContentSpace(ui::Panel& p) {
  p.Heading("Install");
  p.Help("");
  // DLC lives in the data folder and needs the package plus its unpacked copy; the
  // game and the title update go to the install location.
  const uint64_t dlc = DlcBytes();
  const uint64_t unpack = 2 * dlc;
  const fs::path ancestor = ExistingAncestor(install_root_);
  struct stat install_stat = {};
  struct stat data_stat = {};
  const bool shared =
      install_root_ == data_root_ || (stat(ancestor.c_str(), &install_stat) == 0 &&
                                      stat(ExistingAncestor(data_root_).c_str(), &data_stat) == 0 &&
                                      install_stat.st_dev == data_stat.st_dev);
  const uint64_t required = RequiredBytes() - dlc + (shared ? unpack : 0) + kSpaceMargin;
  std::error_code ec;
  const auto space = fs::space(ancestor, ec);
  std::error_code data_ec;
  const auto data_space = fs::space(ExistingAncestor(data_root_), data_ec);
  const bool data_fits = shared || data_ec || data_space.available >= unpack;
  p.Facts(
      {{"INSTALL TO", Tilde(install_root_), true},
       {"SPACE", "Needs " + GiB(required) + ", " +
                     (ec ? std::string("free space unknown") : GiB(space.available) + " free")}});
  const bool fits = ec || space.available >= required;
  if (!fits) p.Alert("There isn't enough free space.");
  if (fits && !data_fits) p.Alert("The data folder needs " + GiB(unpack) + " free for the DLC.");
  if (fits && data_fits) p.Option("install", "Start");
  if (CanChooseLocation()) p.Option("change-location", "Change Location", {}, true);
}

}  // namespace mgr_setup_wizard_detail
