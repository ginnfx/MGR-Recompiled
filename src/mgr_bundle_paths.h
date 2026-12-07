// Paths for the packaged MGR Recompiled.app. A signed bundle is read-only, so
// game files, saves, caches, logs and mgr.toml live under Application Support;
// dev builds (scripts/run.sh from build/) keep their command-line paths.
#pragma once

#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "mgr_safe_files.h"

namespace mgr_bundle {

inline constexpr const char* kDataFolderName = "MGR-Recompiled";

// exe_dir without a trailing separator, so parent_path() steps up one level.
inline std::filesystem::path Normalized(const std::filesystem::path& exe_dir) {
  auto dir = exe_dir.lexically_normal();
  return dir.has_filename() ? dir : dir.parent_path();
}

inline bool IsAppBundle(const std::filesystem::path& exe_dir) {
  const auto macos = Normalized(exe_dir);
  const auto contents = macos.parent_path();
  return macos.filename() == "MacOS" && contents.filename() == "Contents" &&
         contents.parent_path().extension() == ".app";
}

inline std::filesystem::path ResourcesDir(const std::filesystem::path& exe_dir) {
  return Normalized(exe_dir).parent_path() / "Resources";
}

inline std::filesystem::path HomeDir() {
  if (const char* home = std::getenv("HOME"); home && *home) return home;
  if (const passwd* pw = getpwuid(getuid()); pw && pw->pw_dir) return pw->pw_dir;
  return {};
}

inline std::filesystem::path DataRoot(const std::filesystem::path& home) {
  return home / "Library" / "Application Support" / kDataFolderName;
}

struct DataLayout {
  std::filesystem::path game;
  std::filesystem::path user;
  std::filesystem::path cache;
  std::filesystem::path logs;
  std::filesystem::path config;
  std::filesystem::path dlc;       // DLC packages waiting to be unpacked
  std::filesystem::path mods;      // one folder per mod (src/mgr_mods_paths.h)
  std::filesystem::path modtools;  // the optional mod tools download (src/mgr_modtools.h)
};

// The game files may sit on another drive: data_root/game-location names that
// folder (setup writes it). Saves, settings, logs and mods stay in data_root.
inline constexpr const char* kGameLocationFile = "game-location";

inline std::filesystem::path ContentRoot(const std::filesystem::path& data_root) {
  std::ifstream in(data_root / kGameLocationFile);
  std::string line;
  if (in && std::getline(in, line) && !line.empty() && line.front() == '/') return line;
  return data_root;
}

// Writes the location, or removes it when the game goes back into data_root.
inline bool SetContentRoot(const std::filesystem::path& data_root,
                           const std::filesystem::path& content_root) {
  std::error_code ec;
  const auto file = data_root / kGameLocationFile;
  if (content_root.lexically_normal() == data_root.lexically_normal()) {
    std::filesystem::remove(file, ec);
    return !ec;
  }
  std::filesystem::create_directories(data_root, ec);
  const std::string text = content_root.string() + '\n';
  return mgr_files::WriteTextAtomically(file, text, ec);
}

inline DataLayout Layout(const std::filesystem::path& root) {
  return {ContentRoot(root) / "game", root / "user", root / "cache", root / "logs",
          root / "mgr.toml",          root / "dlc",  root / "mods",  root / "modtools"};
}

// MGR_SETUP_DATA_ROOT=<dir> gives a dev build the packaged app's data layout under <dir>.
inline constexpr const char* kDataRootEnv = "MGR_SETUP_DATA_ROOT";

// The data root the packaged app (or a dev build with kDataRootEnv) uses.
inline std::filesystem::path ActiveDataRoot() {
  if (const char* root = std::getenv(kDataRootEnv); root && *root) return root;
  return DataRoot(HomeDir());
}

// The mgr_mods_root cvar when set, else the layout's mods folder.
inline std::filesystem::path ModsRoot(std::string_view configured, const DataLayout& layout) {
  return configured.empty() ? layout.mods : std::filesystem::path(configured);
}

}  // namespace mgr_bundle
