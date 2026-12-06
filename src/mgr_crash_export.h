// The EXPORT LOGS action: zips the newest game logs and crash reports into one
// file on the Desktop for a bug report.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace mgr_crash_export {

inline constexpr size_t kMaxLogs = 5, kMaxReports = 5;

// The zip's file name: MGR-Recompiled-Report-<stamp>.zip.
[[nodiscard]] std::string ArchiveName(const std::string& stamp);

// The newest `limit` regular files in `dir` whose name starts with one of the
// prefixes and ends with one of the suffixes (an empty list allows any), newest first.
[[nodiscard]] std::vector<std::filesystem::path> Newest(const std::filesystem::path& dir,
                                                        const std::vector<std::string>& prefixes,
                                                        const std::vector<std::string>& suffixes,
                                                        size_t limit);

// ~/Library/Logs/DiagnosticReports on macOS.
[[nodiscard]] std::filesystem::path CrashReportsDir();

// Copies the newest logs from `logs_dir` and this app's crash reports from
// `reports_dir` into a folder under `scratch`, zips it to `desktop`/<name> with
// ditto, removes the folder and returns the zip path (empty on failure).
[[nodiscard]] std::filesystem::path Export(const std::filesystem::path& logs_dir,
                                           const std::filesystem::path& reports_dir,
                                           const std::filesystem::path& desktop,
                                           const std::filesystem::path& scratch,
                                           const std::string& stamp);

// The folder the game logs go to (set once at startup), and the user's Desktop.
void SetLogsDir(std::filesystem::path logs_dir);
[[nodiscard]] std::filesystem::path LogsDir();
[[nodiscard]] std::filesystem::path DesktopDir();

}  // namespace mgr_crash_export
