#include "mgr_save_backup.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace mgr_backup;

namespace {
const fs::path kSave = "B13EBABEBABEBABE/4B4E080A/00000001/SaveData/GameData_00";
const fs::path kDlc = "0000000000000000/4B4E080A/00000002/pack";

void Write(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path) << text;
}
std::string Read(const fs::path& path) {
  std::string text;
  std::ifstream(path) >> text;
  return text;
}
}  // namespace

int main() {
  const fs::path root = fs::temp_directory_path() / ("mgr-backup-" + std::to_string(getpid()));
  fs::remove_all(root);
  const fs::path user = root / "user", backups = BackupsDir(user);
  assert(backups == root / "user-backups");
  assert(BackupsDir(user / "") == backups);

  assert(BackUp(user, "a") && !fs::exists(backups / "a"));  // no saves yet

  Write(user / kSave, "one");
  Write(user / kDlc, "big");
  assert(BackUp(user, "a") && Read(backups / "a" / kSave) == "one");
  assert(!fs::exists(backups / "a" / kDlc));
  assert(BackUp(user, "b") && !fs::exists(backups / "b"));  // unchanged

  Write(user / kSave, "two");
  assert(BackUp(user, "b", 2));
  Write(user / kSave, "three");
  assert(BackUp(user, "c", 2));
  assert(!fs::exists(backups / "a") && fs::exists(backups / "b") && fs::exists(backups / "c"));

  assert(!RequestRestore(user, "nothing"));
  assert(!RequestRestore(user, "../user"));
  assert(!RestoreIfRequested(user, "d"));

  Write(user / kSave, "four");
  assert(RequestRestore(user, "b"));
  assert(RestoreIfRequested(user, "d"));
  assert(Read(user / kSave) == "two");
  assert(Read(backups / "d" / kSave) == "four");  // what was replaced is kept
  assert(Read(user / kDlc) == "big");
  assert(!RestoreIfRequested(user, "e"));  // done once

  fs::remove_all(root);
  std::puts("save backup checks passed");
}
