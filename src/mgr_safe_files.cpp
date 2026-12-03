#include "mgr_safe_files.h"

#include <cerrno>
#include <fstream>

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
  errno = 0;
  {
    std::ofstream out(draft, std::ios::binary | std::ios::trunc);
    out.write(text.data(), std::streamsize(text.size()));
    out.flush();
    if (!out) {
      ec = std::error_code(errno ? errno : EIO, std::generic_category());
      std::error_code ignored;
      fs::remove(draft, ignored);
      return false;
    }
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
