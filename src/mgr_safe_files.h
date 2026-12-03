// Folder swaps and file writes that never leave the player with half a copy.
#pragma once

#include <filesystem>
#include <string_view>
#include <system_error>

namespace mgr_files {

// Moves the finished `staging` folder to `target`. An existing target waits as
// <target>.old until the new copy is in place and is put back if the move fails.
// With no target, a <target>.old left by an interrupted swap stays until the new
// copy is in place. False with the reason in ec on failure.
[[nodiscard]] bool ReplaceDir(const std::filesystem::path& staging, const std::filesystem::path& target,
                              std::error_code& ec);

// Writes text to <path>.new and renames it over path, so a failed write (full
// disk, crash) leaves the old file as it was. False with the reason in ec.
[[nodiscard]] bool WriteTextAtomically(const std::filesystem::path& path, std::string_view text,
                                       std::error_code& ec);

}  // namespace mgr_files
