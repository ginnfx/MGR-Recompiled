// Host-only checks for the folder swap and file write used by installs and settings.
#include "mgr_safe_files.h"

#include <unistd.h>

#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace {

fs::path NewDir() {
  static int next = 0;
  const fs::path dir = fs::temp_directory_path() /
                       ("mgr_safe_files_test_" + std::to_string(getpid()) + "_" + std::to_string(next++));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

void Write(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path) << text;
}

std::string Read(const fs::path& path) {
  std::ifstream in(path);
  return {std::istreambuf_iterator<char>(in), {}};
}

void TestReplaceDirInstallsFresh() {
  const fs::path dir = NewDir();
  Write(dir / "staging/a.txt", "new");
  std::error_code ec;
  assert(mgr_files::ReplaceDir(dir / "staging", dir / "target", ec) && !ec);
  assert(Read(dir / "target/a.txt") == "new");
  assert(!fs::exists(dir / "staging") && !fs::exists(dir / "target.old"));
}

void TestReplaceDirSwapsOutTheOldCopy() {
  const fs::path dir = NewDir();
  Write(dir / "target/a.txt", "old");
  Write(dir / "staging/a.txt", "new");
  std::error_code ec;
  assert(mgr_files::ReplaceDir(dir / "staging", dir / "target", ec));
  assert(Read(dir / "target/a.txt") == "new");
  assert(!fs::exists(dir / "target.old"));
}

void TestReplaceDirFailureKeepsTheOldCopy() {
  const fs::path dir = NewDir();
  Write(dir / "target/a.txt", "old");
  std::error_code ec;
  assert(!mgr_files::ReplaceDir(dir / "missing", dir / "target", ec) && ec);
  assert(Read(dir / "target/a.txt") == "old");  // put back
  assert(!fs::exists(dir / "target.old"));
}

void TestReplaceDirKeepsLeftoverOldUntilDone() {
  const fs::path dir = NewDir();
  Write(dir / "target.old/a.txt", "only copy");  // an interrupted swap left only this
  std::error_code ec;
  assert(!mgr_files::ReplaceDir(dir / "missing", dir / "target", ec));
  assert(Read(dir / "target.old/a.txt") == "only copy");
  Write(dir / "staging/a.txt", "new");
  assert(mgr_files::ReplaceDir(dir / "staging", dir / "target", ec));
  assert(!fs::exists(dir / "target.old"));
}

void TestWriteTextReplacesTheFile() {
  const fs::path dir = NewDir();
  Write(dir / "mgr.toml", "old = 1\n");
  std::error_code ec;
  assert(mgr_files::WriteTextAtomically(dir / "mgr.toml", "new = 2\n", ec) && !ec);
  assert(Read(dir / "mgr.toml") == "new = 2\n");
  assert(!fs::exists(dir / "mgr.toml.new"));
}

void TestWriteTextFailureKeepsTheFile() {
  const fs::path dir = NewDir();
  Write(dir / "mgr.toml", "old = 1\n");
  fs::create_directories(dir / "mgr.toml.new");  // the draft cannot be written
  std::error_code ec;
  assert(!mgr_files::WriteTextAtomically(dir / "mgr.toml", "new = 2\n", ec) && ec);
  assert(Read(dir / "mgr.toml") == "old = 1\n");
}

}  // namespace

int main() {
  TestReplaceDirInstallsFresh();
  TestReplaceDirSwapsOutTheOldCopy();
  TestReplaceDirFailureKeepsTheOldCopy();
  TestReplaceDirKeepsLeftoverOldUntilDone();
  TestWriteTextReplacesTheFile();
  TestWriteTextFailureKeepsTheFile();
  std::cout << "safe_files: all checks passed\n";
  return 0;
}
