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

}  // namespace mgr_mods
