#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::StartInstall() {
  if (worker_.joinable()) worker_.join();
  std::vector<Dlc> dlc;
  std::optional<Dlc> title_update;
  {
    std::lock_guard lock(dlc_mutex_);
    dlc = dlc_;
    title_update = title_update_;
  }
  if (!add_content_) {
    std::error_code ec;
    fs::create_directories(install_root_, ec);
    if (ec || !mgr_bundle::SetContentRoot(data_root_, install_root_)) {
      result_ = {false, false, "Could not write to " + Tilde(install_root_) + "."};
      Go(Screen::kFailed);
      return;
    }
  }
  total_bytes_ = RequiredBytes();
  cancel_ = false;
  confirm_cancel_ = false;
  done_bytes_ = 0;
  worker_done_ = false;
  Go(Screen::kInstall);
  worker_ = std::thread([this, dlc = std::move(dlc), title_update = std::move(title_update)] {
    mgr_install::InstallResult result{true, false, {}};
    if (!add_content_) {
      result = mgr_install::InstallFrom(
          *source_, data_root_, [this](uint64_t done, uint64_t) { done_bytes_ = done; }, cancel_);
      // A reinstall keeps an installed title update, now relinked to the new game files.
      if (result.ok && !title_update) {
        result = mgr_install::RelinkTitleUpdate(data_root_);
        if (!result.ok) REXLOG_WARN("Setup: {}", result.error);
      }
    }
    // A cancel that skips DLC or the title update counts as cancelled, so the
    // wizard goes back instead of saying everything went in.
    bool stopped = false;
    for (const auto& d : dlc) {
      if (!result.ok) break;
      if (cancel_) { stopped = true; break; }
      result = mgr_install::QueueDlcPackage(d.path, data_root_);
      done_bytes_ += d.info.size;
    }
    if (title_update && result.ok && !stopped) {
      if (cancel_) {
        stopped = true;
      } else {
        result = mgr_install::InstallTitleUpdate(title_update->path, data_root_);
        REXLOG_INFO("Setup: title update 4 install -> {}", result.ok ? "ok" : result.error);
      }
    }
    if (stopped) result = {false, true, {}};
    result_ = result;
    worker_done_ = true;
  });
}

void SetupWizard::ContentInstall(ui::Panel& p) {
  const uint64_t done = std::min<uint64_t>(done_bytes_, total_bytes_);
  const float fraction = total_bytes_ ? float(double(done) / double(total_bytes_)) : 0;
  char pct[16];
  std::snprintf(pct, sizeof(pct), "%d%%", int(fraction * 100));
  p.Progress(fraction, pct, {});
  if (confirm_cancel_) {
    p.Alert("Cancel the install?");
    p.Option("keep", "No");
    p.Option("stop", "Yes", {}, true);
  } else {
    p.Option("cancel", "Cancel", {}, true);
  }
}

// Install worker finished: move on.
void SetupWizard::AdvanceWhenInstallFinished() {
  if (screen_ == Screen::kInstall && worker_done_) {
    worker_.join();
    worker_done_ = false;
    if (result_.ok) Go(Screen::kDone);
    else if (result_.cancelled) Go(Screen::kSpace);
    else Go(Screen::kFailed);
  }
}

}  // namespace mgr_setup_wizard_detail
