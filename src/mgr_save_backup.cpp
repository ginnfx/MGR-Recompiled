#include "mgr_save_backup.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string_view>
#include <system_error>
#include <vector>

#include "mgr_safe_files.h"

namespace fs = std::filesystem;

namespace mgr_backup {
namespace {

constexpr const char* kTitleId = "4B4E080A";
constexpr const char* kSavedGame = "00000001";  // content type; DLC is another one

// Save folders relative to `root`: <profile>/<title>/{saves, headers}.
std::vector<fs::path> SaveDirs(const fs::path& root) {
  std::vector<fs::path> found;
  std::error_code ec;
  fs::directory_iterator it(root, ec);
  for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
    const auto& profile = *it;
    const fs::path title = profile.path().filename() / kTitleId;
    for (const fs::path& part : {title / kSavedGame, title / "Headers" / kSavedGame})
      if (fs::is_directory(root / part, ec)) found.push_back(part);
  }
  return found;
}

// Relative path to contents, for "has anything changed".
std::map<std::string, std::string> Snapshot(const fs::path& root) {
  std::map<std::string, std::string> files;
  std::error_code ec;
  for (const auto& dir : SaveDirs(root))
    for (fs::recursive_directory_iterator it(root / dir, ec), end; !ec && it != end;
         it.increment(ec)) {
      const auto& entry = *it;
      if (!entry.is_regular_file(ec)) continue;
      std::ifstream in(entry.path(), std::ios::binary);
      files[entry.path().lexically_relative(root).string()] =
          std::string(std::istreambuf_iterator<char>(in), {});
    }
  return files;
}

// "YYYY-MM-DD_HH.MM.SS", optionally followed by "_<suffix>".
bool IsStamp(const std::string& name) {
  constexpr std::string_view kShape = "dddd-dd-dd_dd.dd.dd";
  if (name.size() < kShape.size() || (name.size() > kShape.size() && name[kShape.size()] != '_'))
    return false;
  for (size_t i = 0; i < kShape.size(); ++i) {
    const bool digit = name[i] >= '0' && name[i] <= '9';
    if (kShape[i] == 'd' ? !digit : name[i] != kShape[i]) return false;
  }
  return true;
}

// Backup folder names, oldest first (stamps sort by time). Folders the player
// added by hand are not backups and are never counted or pruned.
std::vector<std::string> Names(const fs::path& backups) {
  std::vector<std::string> names;
  std::error_code ec;
  fs::directory_iterator it(backups, ec);
  for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    std::error_code type_ec;
    if (it->is_directory(type_ec) && IsStamp(name)) names.push_back(name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

bool CopyDir(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  if (!ec) fs::copy(from, to, fs::copy_options::recursive, ec);
  if (ec) std::fprintf(stderr, "[mgr-backup] %s: %s\n", from.c_str(), ec.message().c_str());
  return !ec;
}

// Puts staging/<dir> in place of user_root/<dir> for every dir, or for none: the
// replaced folders wait in `undo` and come back if any step fails.
bool SwapIn(const fs::path& user_root, const fs::path& staging, const fs::path& undo,
            const std::vector<fs::path>& dirs) {
  std::error_code ec;
  fs::remove_all(undo, ec);
  std::vector<fs::path> parked, placed;
  bool ok = true;
  for (const auto& dir : dirs) {
    if (!ok) break;
    fs::create_directories((user_root / dir).parent_path(), ec);
    if (ec) {
      ok = false;
      break;
    }
    if (fs::exists(user_root / dir, ec)) {
      fs::create_directories((undo / dir).parent_path(), ec);
      if (!ec) fs::rename(user_root / dir, undo / dir, ec);
      if (ec) {
        ok = false;
        break;
      }
      parked.push_back(dir);
    }
    fs::rename(staging / dir, user_root / dir, ec);
    if (ec)
      ok = false;
    else
      placed.push_back(dir);
  }
  if (ok) {
    fs::remove_all(undo, ec);
    return true;
  }
  for (const auto& dir : placed) fs::remove_all(user_root / dir, ec);
  bool back = true;
  for (const auto& dir : parked) {
    fs::rename(undo / dir, user_root / dir, ec);
    back = back && !ec;
  }
  std::fprintf(stderr, "[mgr-backup] restore failed; %s\n",
               back ? "the saves were put back" : "the old saves stay in the .undo folder");
  if (back) fs::remove_all(undo, ec);
  return false;
}

}  // namespace

fs::path BackupsDir(const fs::path& user_root) {
  fs::path root = user_root.lexically_normal();
  if (!root.has_filename()) root = root.parent_path();
  return root.parent_path() / (root.filename().string() + "-backups");
}

bool BackUp(const fs::path& user_root, const std::string& stamp, size_t keep) {
  const auto now = Snapshot(user_root);
  if (now.empty()) return true;
  const fs::path backups = BackupsDir(user_root);
  auto names = Names(backups);
  if (!names.empty() && Snapshot(backups / names.back()) == now) return true;

  // Copied under a hidden name first: a half copy never looks like a backup.
  const fs::path staging = backups / ".partial";
  std::error_code ec;
  fs::remove_all(staging, ec);
  for (const auto& dir : SaveDirs(user_root))
    if (!CopyDir(user_root / dir, staging / dir)) return false;
  if (!mgr_files::ReplaceDir(staging, backups / stamp, ec)) return false;

  names = Names(backups);
  for (size_t i = 0; i + keep < names.size(); ++i) fs::remove_all(backups / names[i], ec);
  return true;
}

bool RequestRestore(const fs::path& user_root, const std::string& name) {
  const fs::path backups = BackupsDir(user_root);
  std::error_code ec;
  if (name.empty() || fs::path(name).filename() != name || name.starts_with('.') ||
      SaveDirs(backups / name).empty())
    return false;
  return mgr_files::WriteTextAtomically(backups / kRestoreRequest, name, ec);
}

bool RestoreIfRequested(const fs::path& user_root, const std::string& stamp) {
  const fs::path backups = BackupsDir(user_root);
  std::string name;
  std::ifstream(backups / kRestoreRequest) >> name;
  if (name.empty()) return false;
  std::error_code ec;
  fs::remove(backups / kRestoreRequest, ec);  // one try, so a bad request cannot repeat

  // Taken out first: backing up the current saves may prune the one asked for.
  const fs::path staging = backups / ".restore";
  fs::remove_all(staging, ec);
  const auto dirs = SaveDirs(backups / name);
  if (fs::path(name).filename() != name || dirs.empty()) return false;
  for (const auto& dir : dirs)
    if (!CopyDir(backups / name / dir, staging / dir)) return false;
  if (!BackUp(user_root, stamp)) return false;

  const bool replaced = SwapIn(user_root, staging, backups / ".undo", dirs);
  fs::remove_all(staging, ec);
  return replaced;
}

}  // namespace mgr_backup
