// Title update 4 install for the TU4 build.
//
// The disc build reads data_root/game. The TU4 build reads data_root/game-tu4:
// hard links to every file of game/ (no extra disk space) plus default.xexp
// from the package, with the package's patch_data/ under game-tu4/update
// (mounted as update:). default.xexp never sits beside the disc build's
// default.xex: the disc build would patch its memory under v4 code.
#pragma once

#include "mgr_game_install.h"

#include <filesystem>

namespace mgr_install {

inline constexpr const char* kTitleUpdateGameDir = "game-tu4";
inline constexpr const char* kTitleUpdateDataDir = "update";
inline constexpr const char* kTitleUpdatePatchFile = "default.xexp";

// data_root/game-tu4 and its update/ folder.
[[nodiscard]] std::filesystem::path TitleUpdateGameRoot(const std::filesystem::path& data_root);
[[nodiscard]] std::filesystem::path TitleUpdateDataRoot(const std::filesystem::path& data_root);

// True when game-tu4 holds default.xex, default.xexp and the update folder.
[[nodiscard]] bool IsTitleUpdateInstalled(const std::filesystem::path& data_root);

// Checks the package (CheckTitleUpdate), then builds data_root/game-tu4 from the
// installed disc files in data_root/game. Needs the disc installed first.
[[nodiscard]] InstallResult InstallTitleUpdate(const std::filesystem::path& package,
                                               const std::filesystem::path& data_root);

// Removes data_root/game-tu4 (hard links and extracted files only).
[[nodiscard]] InstallResult RemoveTitleUpdate(const std::filesystem::path& data_root);
// After the game is reinstalled: rebuilds the TU4 tree's links against the new
// game/ (they still point at the old files), keeping the update's own files.
[[nodiscard]] InstallResult RelinkTitleUpdate(const std::filesystem::path& data_root);

// A sibling default.xexp would make the disc build patch guest memory while
// running disc code (the patched image also outgrows the v4 image size).
[[nodiscard]] bool HasStrayPatchFile(const std::filesystem::path& game_root);

}  // namespace mgr_install
