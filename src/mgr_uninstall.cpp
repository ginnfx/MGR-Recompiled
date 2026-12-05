#include "mgr_uninstall.h"

#include "mgr_bundle_paths.h"

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <system_error>
#include <utility>

namespace mgr_uninstall {
namespace {

namespace fs = std::filesystem;

// Xbox title ID and content type of DLC packages (user/<profile>/<title>/<type>/).
constexpr const char* kTitleId = "4B4E080A";
constexpr const char* kDlcContent = "00000002";
constexpr double kKilo = 1000.0;
constexpr double kMega = kKilo * kKilo;
constexpr double kGiga = kMega * kKilo;

bool Exists(const fs::path& path) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(path, ec));
}

// user/<profile>/4B4E080A/00000002 for every profile with installed DLC.
std::vector<fs::path> InstalledDlc(const fs::path& user) {
  std::vector<fs::path> found;
  std::error_code ec;
  fs::directory_iterator profile(user, ec);
  for (const fs::directory_iterator end; !ec && profile != end; profile.increment(ec)) {
    const fs::path content = profile->path() / kTitleId / kDlcContent;
    if (Exists(content)) found.push_back(content);
  }
  std::sort(found.begin(), found.end());
  return found;
}

using InodeSet = std::set<std::pair<dev_t, ino_t>>;

uint64_t FileBytes(const fs::path& file, InodeSet& seen) {
  struct stat info {};
  if (lstat(file.c_str(), &info) != 0 || !seen.insert({info.st_dev, info.st_ino}).second) return 0;
  return uint64_t(info.st_size);
}

// Bytes under every path; a file reached through several hard links counts once.
uint64_t DiskBytes(const std::vector<fs::path>& paths, InodeSet& seen) {
  uint64_t total = 0;
  for (const auto& path : paths) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(path, ec))) {
      total += FileBytes(path, seen);
      continue;
    }
    for (auto it = fs::recursive_directory_iterator(path, ec); !ec && it != fs::end(it); it.increment(ec))
      if (it->is_regular_file(ec)) total += FileBytes(it->path(), seen);
  }
  return total;
}

std::vector<fs::path> Existing(std::vector<fs::path> paths) {
  std::erase_if(paths, [](const fs::path& path) { return !Exists(path); });
  return paths;
}

void Add(Plan& plan, Part part, std::string label, std::vector<fs::path> candidates, bool chosen,
         InodeSet& seen) {
  auto paths = Existing(std::move(candidates));
  if (paths.empty()) return;
  const uint64_t bytes = DiskBytes(paths, seen);
  plan.items.push_back({part, std::move(label), std::move(paths), bytes, chosen});
}

bool Inside(const fs::path& path, const fs::path& folder) {
  const auto rel = path.lexically_relative(folder);
  return !rel.empty() && *rel.begin() != ".." && rel != ".";
}

}  // namespace

Plan MakePlan(const fs::path& data_root) {
  Plan plan{data_root, {}};
  InodeSet seen;
  std::vector<fs::path> game = {data_root / "game",          data_root / "game.partial",
                                data_root / "game.old",      data_root / "game-tu4",
                                data_root / "game-tu4.partial", data_root / "game-tu4.old", data_root / "dlc",
                                data_root / "cache",         data_root / "logs"};
  // Game files setup put on another drive (mgr_bundle::ContentRoot).
  if (const fs::path content = mgr_bundle::ContentRoot(data_root); content != data_root) {
    for (const char* name :
         {"game", "game.partial", "game.old", "game-tu4", "game-tu4.partial", "game-tu4.old"})
      game.push_back(content / name);
  }
  for (auto& content : InstalledDlc(data_root / "user")) game.push_back(std::move(content));
  Add(plan, Part::kGame, "Game files, title update and DLC", std::move(game), true, seen);
  Add(plan, Part::kModTools, "Mod tools",
      {data_root / "modtools", data_root / "modtools.new", data_root / "modtools.old"}, true, seen);
  Add(plan, Part::kMods, "Mods", {data_root / "mods"}, true, seen);
  Add(plan, Part::kSaves, "Saves and settings",
      {data_root / "user", data_root / "user-backups", data_root / "mgr.toml"}, false, seen);
  return plan;
}

std::vector<fs::path> PathsToTrash(const Plan& plan, const std::set<Part>& chosen) {
  const bool everything = !plan.items.empty() &&
                          std::all_of(plan.items.begin(), plan.items.end(),
                                      [&](const Item& item) { return chosen.contains(item.part); });
  std::vector<fs::path> paths;
  if (everything) paths.push_back(plan.root);
  for (const auto& item : plan.items)
    if (chosen.contains(item.part)) paths.insert(paths.end(), item.paths.begin(), item.paths.end());
  std::vector<fs::path> outer;
  for (const auto& path : paths) {
    const bool nested = std::any_of(paths.begin(), paths.end(), [&](const fs::path& other) { return Inside(path, other); });
    if (!nested) outer.push_back(path);
  }
  return outer;
}

std::string SizeText(uint64_t bytes) {
  char text[32];
  if (double(bytes) >= kGiga) std::snprintf(text, sizeof(text), "%.2f GB", double(bytes) / kGiga);
  else if (double(bytes) >= kMega) std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / kMega);
  else if (double(bytes) >= kKilo) std::snprintf(text, sizeof(text), "%.0f KB", double(bytes) / kKilo);
  else std::snprintf(text, sizeof(text), "%llu bytes", static_cast<unsigned long long>(bytes));
  return text;
}

}  // namespace mgr_uninstall
