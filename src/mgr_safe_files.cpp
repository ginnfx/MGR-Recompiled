#include "mgr_safe_files.h"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>

namespace mgr_files {

namespace fs = std::filesystem;

namespace {
fs::path WithSuffix(const fs::path& path, const char* suffix) { return fs::path(path).concat(suffix); }
}  // namespace

bool ReplaceDir(const fs::path& staging, const fs::path& target, std::error_code& ec) {
  ec.clear();
  const fs::path old = WithSuffix(target, ".old");
  const bool had_target = fs::exists(target, ec);
  if (ec) return false;
  if (had_target) {
    fs::remove_all(old, ec);
    if (!ec) fs::rename(target, old, ec);
    if (ec) return false;
  }
  fs::rename(staging, target, ec);
  if (ec) {
    std::error_code ignored;  // ec is the reason the caller needs
    if (had_target && !fs::exists(target, ignored)) fs::rename(old, target, ignored);
    return false;
  }
  std::error_code ignored;  // the new copy is in place; a stale .old is only disk space
  fs::remove_all(old, ignored);
  return true;
}

bool WriteTextAtomically(const fs::path& path, std::string_view text, std::error_code& ec) {
  ec.clear();
  const fs::path draft = WithSuffix(path, ".new");
  // Flushed to disk before the rename, so a power cut cannot leave a zero-length file.
  const int fd = open(draft.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  bool ok = fd >= 0;
  for (size_t done = 0; ok && done < text.size();) {
    const ssize_t n = write(fd, text.data() + done, text.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0)
      ok = false;
    else
      done += size_t(n);
  }
  ok = ok && fsync(fd) == 0;
  const int saved = errno;
  if (fd >= 0) close(fd);
  if (!ok) {
    ec = std::error_code(saved ? saved : EIO, std::generic_category());
    std::error_code ignored;
    fs::remove(draft, ignored);
    return false;
  }
  fs::rename(draft, path, ec);
  if (ec) {
    std::error_code ignored;
    fs::remove(draft, ignored);
    return false;
  }
  return true;
}

}  // namespace mgr_files
