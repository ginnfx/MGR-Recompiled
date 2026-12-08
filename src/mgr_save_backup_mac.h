// "Restore Save Backup…" in the app menu.
#pragma once

#include <filesystem>

void MgrAddSaveBackupMenuItem(const std::filesystem::path& user_root);

// What happened to the saves at launch, shown once the window is up.
enum class MgrSaveNotice { kNone, kRestored, kRestoreFailed, kBackupFailed };
void MgrShowSaveNotice(MgrSaveNotice notice);
