#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::PickDlc() {
  auto picked = MgrPickDlcPackages();
  ForgetHeldInput();
  if (picked.empty()) return;
  if (worker_.joinable()) worker_.join();
  // Notes from earlier picks stay until a good copy replaces them (CheckPicked),
  // so Add More does not hide a damaged package.
  {
    std::lock_guard lock(dlc_mutex_);
    notes_.erase(kEmptyPickNote);
  }
  dlc_checking_ = 1;  // shows "Checking…" while folders are searched
  worker_ = std::thread([this, picked = std::move(picked)] {
    const auto packages = mgr_install::FindContentPackages(picked, &cancel_);
    dlc_checking_ = int(packages.size());
    {
      std::lock_guard lock(dlc_mutex_);
      if (packages.empty()) notes_[kEmptyPickNote] = "No DLC or title update found there.";
    }
    for (const auto& path : packages) {
      CheckPicked(path);
      --dlc_checking_;
    }
  });
}

void SetupWizard::CheckPicked(const fs::path& path) {
  if (!mgr_install::IsPendingPackageFile(path)) {  // the unpacker skips these names
    const std::string file = path.filename().string();
    std::lock_guard lock(dlc_mutex_);
    notes_[file] = file + ": rename the file, .partial and .damaged are reserved";
    return;
  }
  mgr_install::DlcPackage info;
  try {
    info = mgr_install::CheckDlcPackage(path);
  } catch (const std::exception& error) {  // would otherwise end the app
    REXLOG_ERROR("Setup: DLC check of {} failed: {}", path.string(), error.what());
  }
  REXLOG_INFO("Setup: DLC {} ({}) -> {}", path.filename().string(), info.name,
              mgr_install::Describe(info.check));
  // Not DLC: it may be title update 4 (a package or an extracted folder), picked in the same step.
  std::error_code ec;
  const bool maybe_tu = info.check == DlcCheck::kNotDlc || fs::is_directory(path, ec);
  mgr_install::TitleUpdatePackage tu;
  if (maybe_tu) tu = mgr_install::CheckTitleUpdate(path);
  const std::string file = path.filename().string();
  const std::string label = info.name.empty() ? file : info.name;
  // Same file name, size and header title: packages that only share a generic name stay separate.
  const auto same = [&](const Dlc& d) {
    return d.path.filename() == path.filename() && d.info.size == info.size &&
           d.info.name == info.name;
  };
  std::lock_guard lock(dlc_mutex_);
  if (tu.check == mgr_install::TitleUpdateCheck::kOk) {
    REXLOG_INFO("Setup: title update 4 {}", file);
    notes_.erase(file);
    title_update_ = Dlc{path, {DlcCheck::kOk, "Title update 4", tu.size}};
  } else if (maybe_tu && tu.check != mgr_install::TitleUpdateCheck::kNotTitleUpdate) {
    notes_[file] = file + ": " + mgr_install::Describe(tu.check);
  } else if (info.check == DlcCheck::kOk) {
    notes_.erase(file);  // a good copy of a package that was also picked damaged
    const bool known = std::any_of(dlc_.begin(), dlc_.end(), [&](const Dlc& d) { return same(d); });
    if (!known) dlc_.push_back({path, info});
  } else if (info.check == DlcCheck::kAvatarItem) {
    avatar_files_.insert(file);
  } else if (info.check == DlcCheck::kDamaged) {
    const bool have_good =
        std::any_of(dlc_.begin(), dlc_.end(), [&](const Dlc& d) { return same(d); });
    if (!have_good) notes_[file] = label + ": " + mgr_install::Describe(info.check);
  } else {
    notes_[file] = label + ": " + mgr_install::Describe(info.check);
  }
}

std::string SetupWizard::DlcNotes() {
  std::vector<std::string> notes;
  for (const auto& [file, note] : notes_) notes.push_back(note);
  const bool story_dlc = std::any_of(dlc_.begin(), dlc_.end(),
                                     [](const Dlc& d) { return d.info.needs_title_update; });
  if (story_dlc && !title_update_ && !tu_installed_)
    notes.push_back("Jetstream Sam, Blade Wolf and VR need title update 4.");
  std::string joined;
  for (const auto& note : notes) joined += (joined.empty() ? "" : "\n") + note;
  return joined;
}

std::string SetupWizard::DlcInfo() {
  const size_t avatars = avatar_files_.size();
  if (avatars == 0) return {};
  return "Skipped " + std::to_string(avatars) + (avatars == 1 ? " avatar item" : " avatar items") +
         ".";
}

void SetupWizard::ContentDlc(ui::Panel& p) {
  p.Heading("DLC and title update");
  p.Help("Optional.");
  std::lock_guard lock(dlc_mutex_);
  std::vector<ui::CheckRow> rows;
  if (title_update_) rows.push_back({title_update_->info.name, GiB(title_update_->info.size), 1});
  else if (tu_installed_) rows.push_back({"Title update 4 (installed)", {}, 1});
  for (const auto& d : dlc_) rows.push_back({Shorten(d.info.name, 40), GiB(d.info.size), 1});
  if (dlc_checking_ > 0) rows.push_back({"Checking…", {}, 0});
  if (!rows.empty()) p.Checks(rows);
  const std::string notes = DlcNotes();
  if (!notes.empty()) p.Alert(notes, ui::kIce);
  const std::string info = DlcInfo();
  if (!info.empty()) p.Paragraph(info);
  if (dlc_checking_ > 0) return;
  if (dlc_.empty() && !title_update_) {
    p.Option("add-dlc", "Add Files or Folders");
    if (!add_content_) p.Option("dlc-next", "Skip", {}, true);
  } else {
    p.Option("dlc-next", "Next");
    p.Option("add-dlc", "Add More", {}, true);
  }
}

}  // namespace mgr_setup_wizard_detail
