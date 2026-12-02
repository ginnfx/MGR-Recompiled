// Path and format rules for the mods folder (no runtime dependencies, unit tested).
//
// A mod is a folder under <data root>/mods/<mod>/ that mirrors the paths inside
// the game's CPK archives (pl/pl1014.dat, ui/ui_title.dtt). PC mods ship the
// same tree under GameData/, which is accepted and stripped.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mgr_mods {

// Lower-case, '/'-separated path relative to the archive root, or nullopt for
// files the loader ignores (hidden files, files outside a folder, "..").
[[nodiscard]] std::optional<std::string> ArchivePath(const std::filesystem::path& relative_to_mod);

// The game's file name as passed to its file layer ("ui\ui_title.dtt",
// sometimes with a "game:\media\" prefix) in the same form as ArchivePath.
[[nodiscard]] std::string GuestNameKey(std::string_view guest_name);

enum class FileProblem {
  kNone,
  kPcContainer,  // little-endian DAT/DTT from the PC version: needs tools/mods/mgr_modconv.py
  kCodeMod,      // .asi/.dll: x86 code, cannot run here
};
[[nodiscard]] FileProblem CheckModFile(std::string_view archive_path, std::span<const uint8_t> head);
[[nodiscard]] const char* Describe(FileProblem problem);

// mgr_mods_disabled holds a comma-separated list of mod folder names.
[[nodiscard]] bool IsDisabled(std::string_view disabled_list, std::string_view mod);
// The list with mod added (when enabled) or removed (when disabled), in name order.
[[nodiscard]] std::string ToggleDisabled(std::string_view disabled_list, std::string_view mod);

// The Mods page keeps its own list in <mods root>/.disabled (same comma format), so it never
// rewrites the player's config. The loader skips mods named in either list.
inline constexpr const char* kDisabledFile = ".disabled";
[[nodiscard]] std::string ReadDisabledFile(const std::filesystem::path& mods_root);
[[nodiscard]] bool WriteDisabledFile(const std::filesystem::path& mods_root, std::string_view list);

// What the Mods page shows for one folder under the mods root.
struct ModSummary {
  std::string name;
  bool enabled = true;
  size_t files = 0;                   // game files the mod replaces
  std::vector<std::string> problems;  // from the converter report (mgr_mods_report.h)
  // Game files another enabled mod also provides: "pl/pl1010.dat with b_mod".
  std::vector<std::string> conflicts;
};
// A folder name as the in-game Options label font can draw it: capitals, digits and single
// spaces, at most max_chars long ("hd_shadow" -> "HD SHADOW"). "MOD" when nothing is left.
[[nodiscard]] std::string DisplayName(std::string_view name, size_t max_chars);

// Mod folders in name order (the load order); hidden folders such as .merged are skipped.
[[nodiscard]] std::vector<ModSummary> ListMods(const std::filesystem::path& mods_root,
                                               std::string_view disabled_list);

}  // namespace mgr_mods
