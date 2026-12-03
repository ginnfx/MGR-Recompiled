// What "Uninstall…" can move to the Trash (no runtime dependencies, unit tested).
//
// The packaged app keeps everything under one data root (src/mgr_bundle_paths.h).
// The player picks parts of it; saves and settings stay unless they are picked.
#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace mgr_uninstall {

enum class Part {
  kGame,      // game files, title update 4, installed DLC, caches and logs
  kModTools,  // the optional converter download
  kMods,      // the mods folder
  kSaves,     // saves, profile and mgr.toml
};

struct Item {
  Part part;
  std::string label;
  std::vector<std::filesystem::path> paths;  // the ones that exist
  uint64_t bytes = 0;                         // on disk, hard links counted once
  bool chosen_by_default = false;
};

struct Plan {
  std::filesystem::path root;
  std::vector<Item> items;  // only parts with something on disk
};

// Every part found under data_root.
[[nodiscard]] Plan MakePlan(const std::filesystem::path& data_root);

// The paths to trash for the chosen parts, none inside another. With every part of the
// plan chosen, the data root itself.
[[nodiscard]] std::vector<std::filesystem::path> PathsToTrash(const Plan& plan, const std::set<Part>& chosen);

// "512 bytes", "3.0 MB", "2.50 GB" (decimal units, like Finder).
[[nodiscard]] std::string SizeText(uint64_t bytes);

}  // namespace mgr_uninstall
