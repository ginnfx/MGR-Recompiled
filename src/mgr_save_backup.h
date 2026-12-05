// Copies of the saves taken at each launch, and putting one back (no runtime
// dependencies, unit tested). A backup is <backups>/<stamp>/<profile>/<title>/...
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace mgr_backup {

inline constexpr size_t kBackupsKept = 10;
// Holds the name of the backup to put back at the next launch.
inline constexpr const char* kRestoreRequest = "restore.txt";

// <user data>-backups, beside the user data folder.
[[nodiscard]] std::filesystem::path BackupsDir(const std::filesystem::path& user_root);

// Copies the saves to <backups>/<stamp> and drops the oldest past `keep`. Does
// nothing when there are no saves or the newest backup already matches them.
// False only when a copy failed.
bool BackUp(const std::filesystem::path& user_root, const std::string& stamp,
            size_t keep = kBackupsKept);

// Asks for <backups>/<name> to be restored at the next launch.
bool RequestRestore(const std::filesystem::path& user_root, const std::string& name);

// Does a pending request: the current saves are backed up as <stamp> first.
// True when saves were replaced.
bool RestoreIfRequested(const std::filesystem::path& user_root, const std::string& stamp);

}  // namespace mgr_backup
