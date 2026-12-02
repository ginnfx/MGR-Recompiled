#include "mgr_setup_wizard_internal.h"

namespace mgr_setup_wizard_detail {

void SetupWizard::PickDlc() {
  auto picked = MgrPickDlcPackages();
  if (picked.empty()) return;
  if (worker_.joinable()) worker_.join();
  {
    // Notes describe the latest pick; packages already accepted stay.
    std::lock_guard lock(dlc_mutex_);
    dlc_notices_.clear();
    damaged_.clear();
    avatar_items_ = 0;
  }
  dlc_checking_ = 1;  // shows "Checking…" while folders are searched
  worker_ = std::thread([this, picked = std::move(picked)] {
    const auto packages = mgr_install::FindContentPackages(picked);
    dlc_checking_ = int(packages.size());
    {
      std::lock_guard lock(dlc_mutex_);
      if (packages.empty())
        dlc_notices_.push_back("No DLC or title update packages found there. They are files with "
                               "long hex names, usually in a 00000002 folder.");
    }
    for (const auto& path : packages) {
      CheckPicked(path);
      --dlc_checking_;
    }
  });
}

void SetupWizard::CheckPicked(const fs::path& path) {
  mgr_install::DlcPackage info;
  try {
    info = mgr_install::CheckDlcPackage(path);
  } catch (const std::exception& error) {  // would otherwise end the app
    REXLOG_ERROR("Setup: DLC check of {} failed: {}", path.string(), error.what());
  }
  REXLOG_INFO("Setup: DLC {} ({}) -> {}", path.filename().string(), info.name,
              mgr_install::Describe(info.check));
  // Not DLC: it may be title update 4, picked in the same step.
  mgr_install::TitleUpdatePackage tu;
  if (info.check == DlcCheck::kNotDlc) tu = mgr_install::CheckTitleUpdate(path);
  const std::string file = path.filename().string();
  const std::string label = info.name.empty() ? file : info.name;
  std::lock_guard lock(dlc_mutex_);
  if (tu.check == mgr_install::TitleUpdateCheck::kOk) {
    REXLOG_INFO("Setup: title update 4 {}", file);
    title_update_ = Dlc{path, {DlcCheck::kOk, "Title update 4", tu.size}};
  } else if (info.check == DlcCheck::kNotDlc && tu.check != mgr_install::TitleUpdateCheck::kNotTitleUpdate) {
    dlc_notices_.push_back(file + ": " + mgr_install::Describe(tu.check));
  } else if (info.check == DlcCheck::kOk) {
    damaged_.erase(file);  // a good copy of a package that was also picked damaged
    const bool known = std::any_of(dlc_.begin(), dlc_.end(),
                                   [&](const Dlc& d) { return d.path.filename() == path.filename(); });
    if (!known) dlc_.push_back({path, info});
  } else if (info.check == DlcCheck::kAvatarItem) {
    ++avatar_items_;
  } else if (info.check == DlcCheck::kDamaged) {
    const bool have_good = std::any_of(dlc_.begin(), dlc_.end(),
                                       [&](const Dlc& d) { return d.path.filename() == path.filename(); });
    if (!have_good) damaged_[file] = label + ": " + mgr_install::Describe(info.check);
  } else {
    dlc_notices_.push_back(label + ": " + mgr_install::Describe(info.check));
  }
}

std::string SetupWizard::DlcNotes() {
  std::vector<std::string> notes = dlc_notices_;
  for (const auto& [file, note] : damaged_) notes.push_back(note);
  const bool story_dlc = std::any_of(dlc_.begin(), dlc_.end(),
                                     [](const Dlc& d) { return d.info.needs_title_update; });
  if (story_dlc && !title_update_ && !tu_installed_)
    notes.push_back("Jetstream Sam, Blade Wolf and the VR missions only play with title update 4. "
                    "Add it here too (a file named like tu00000004_00000000).");
  std::string joined;
  for (const auto& note : notes) joined += (joined.empty() ? "" : "\n") + note;
  return joined;
}

std::string SetupWizard::DlcInfo() {
  if (avatar_items_ == 0) return {};
  return "Skipped " + std::to_string(avatar_items_) + (avatar_items_ == 1 ? " avatar item" : " avatar items") +
         " (dashboard clothing, not game content).";
}

void SetupWizard::ContentDlc(ui::Panel& p) {
  p.Heading("DLC and title update");
  p.Paragraph("Optional. Add the files or folders; title update 4 unlocks Sam, Wolf and the VR "
              "missions.");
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
  if (!info.empty()) p.Paragraph(info, ui::kAsh);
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
