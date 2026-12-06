#include "mgr_crash_export.h"

#include <spawn.h>
#include <sys/wait.h>

#include <algorithm>
#include <cstdlib>
#include <system_error>
#include <utility>

extern char** environ;

namespace mgr_crash_export {
namespace fs = std::filesystem;
namespace {
fs::path g_logs_dir;
constexpr const char* kDitto = "/usr/bin/ditto";
// Crash reports are named after the executable: mgr-<date>.ips, mgr_tu4-...
const std::vector<std::string> kReportPrefixes = {"mgr"};
const std::vector<std::string> kReportSuffixes = {".ips", ".crash"};
const std::vector<std::string> kLogSuffixes = {".log", ".txt"};

bool HasSuffix(const std::string& name, const std::vector<std::string>& suffixes) {
  return suffixes.empty() ||
         std::any_of(suffixes.begin(), suffixes.end(), [&](const std::string& s) {
           return name.size() >= s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0;
         });
}
bool HasPrefix(const std::string& name, const std::vector<std::string>& prefixes) {
  return prefixes.empty() ||
         std::any_of(prefixes.begin(), prefixes.end(),
                     [&](const std::string& p) { return name.compare(0, p.size(), p) == 0; });
}

bool CopyAll(const std::vector<fs::path>& files, const fs::path& to) {
  std::error_code ec;
  fs::create_directories(to, ec);
  for (const fs::path& file : files) {
    fs::copy_file(file, to / file.filename(), fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
  }
  return !ec;
}

bool RunDitto(const fs::path& folder, const fs::path& archive) {
  const std::string from = folder.string(), to = archive.string();
  char* const args[] = {const_cast<char*>(kDitto), const_cast<char*>("-c"), const_cast<char*>("-k"),
                        const_cast<char*>("--keepParent"), const_cast<char*>(from.c_str()),
                        const_cast<char*>(to.c_str()), nullptr};
  pid_t pid = 0;
  if (posix_spawn(&pid, kDitto, nullptr, nullptr, args, environ) != 0) return false;
  int status = 0;
  return waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
}  // namespace

std::string ArchiveName(const std::string& stamp) { return "MGR-Recompiled-Report-" + stamp + ".zip"; }

std::vector<fs::path> Newest(const fs::path& dir, const std::vector<std::string>& prefixes,
                             const std::vector<std::string>& suffixes, size_t limit) {
  std::vector<std::pair<fs::file_time_type, fs::path>> found;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (!it->is_regular_file(ec) || !HasPrefix(name, prefixes) || !HasSuffix(name, suffixes)) continue;
    found.emplace_back(it->last_write_time(ec), it->path());
  }
  std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<fs::path> newest;
  for (size_t i = 0; i < found.size() && i < limit; ++i) newest.push_back(found[i].second);
  return newest;
}

fs::path CrashReportsDir() {
  const char* home = std::getenv("HOME");
  return home ? fs::path(home) / "Library/Logs/DiagnosticReports" : fs::path();
}

fs::path Export(const fs::path& logs_dir, const fs::path& reports_dir, const fs::path& desktop,
                const fs::path& scratch, const std::string& stamp) {
  const fs::path staging = scratch / ("MGR-Recompiled-Report-" + stamp);
  const fs::path archive = desktop / ArchiveName(stamp);
  std::error_code ec;
  fs::remove_all(staging, ec);
  const bool copied = CopyAll(Newest(logs_dir, {}, kLogSuffixes, kMaxLogs), staging / "logs") &&
                      CopyAll(Newest(reports_dir, kReportPrefixes, kReportSuffixes, kMaxReports),
                              staging / "crash-reports");
  const bool zipped = copied && RunDitto(staging, archive);
  fs::remove_all(staging, ec);
  return zipped ? archive : fs::path();
}

void SetLogsDir(fs::path logs_dir) { g_logs_dir = std::move(logs_dir); }
fs::path LogsDir() { return g_logs_dir; }
fs::path DesktopDir() {
  const char* home = std::getenv("HOME");
  return home ? fs::path(home) / "Desktop" : fs::path();
}

}  // namespace mgr_crash_export
