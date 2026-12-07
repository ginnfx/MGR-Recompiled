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
const std::string kA = "2026-01-01_10.00.00", kB = "2026-01-01_10.00.01",
                  kC = "2026-01-01_10.00.02", kD = "2026-01-01_10.00.03",
                  kE = "2026-01-01_10.00.04";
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

  assert(BackUp(user, kA) && !fs::exists(backups / kA));  // no saves yet

  Write(user / kSave, "one");
  Write(user / kDlc, "big");
  assert(BackUp(user, kA) && Read(backups / kA / kSave) == "one");
  assert(!fs::exists(backups / kA / kDlc));
  assert(BackUp(user, kB) && !fs::exists(backups / kB));  // unchanged

  Write(user / kSave, "two");
  assert(BackUp(user, kB, 2));
  Write(user / kSave, "three");
  assert(BackUp(user, kC, 2));
  assert(!fs::exists(backups / kA) && fs::exists(backups / kB) && fs::exists(backups / kC));

  assert(!RequestRestore(user, "nothing"));
  assert(!RequestRestore(user, "../user"));
  assert(!RestoreIfRequested(user, kD));

  Write(user / kSave, "four");
  assert(RequestRestore(user, kB));
  assert(RestoreIfRequested(user, kD));
  assert(Read(user / kSave) == "two");
  assert(Read(backups / kD / kSave) == "four");  // what was replaced is kept
  assert(Read(user / kDlc) == "big");
  assert(!RestoreIfRequested(user, kE));  // done once

  // A folder the player keeps among the backups is never pruned.
  fs::create_directories(backups / "my 100% run");
  Write(user / kSave, "five");
  assert(BackUp(user, "2026-01-01_10.00.05", 1));
  assert(fs::exists(backups / "my 100% run") && !fs::exists(backups / kD));

  fs::remove_all(root);
  std::puts("save backup checks passed");
}
