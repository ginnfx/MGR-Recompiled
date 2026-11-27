#include "mgr_mods_paths.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

using mgr_mods::ArchivePath;
using mgr_mods::CheckModFile;
using mgr_mods::FileProblem;
using mgr_mods::GuestNameKey;

namespace {

std::vector<uint8_t> DatHeader(bool little_endian, uint32_t count) {
  std::vector<uint8_t> b = {'D', 'A', 'T', 0, 0, 0, 0, 0};
  for (int i = 0; i < 4; ++i) b[4 + i] = uint8_t(count >> (little_endian ? 8 * i : 24 - 8 * i));
  return b;
}

void TestArchivePath() {
  assert(ArchivePath("pl/pl1014.dat") == "pl/pl1014.dat");
  assert(ArchivePath("PL/PL1014.DAT") == "pl/pl1014.dat");          // case folded like the game
  assert(ArchivePath("GameData/ui/ui_title.dtt") == "ui/ui_title.dtt");  // PC layout
  assert(ArchivePath("gamedata/pl/pl0010.dat") == "pl/pl0010.dat");
  assert(!ArchivePath("readme.txt"));         // loose file at the mod root
  assert(!ArchivePath("pl/.DS_Store"));       // hidden files
  assert(!ArchivePath("pl/../../evil.dat"));  // no escaping the mod folder
  assert(!ArchivePath(""));
}

void TestGuestNameKey() {
  assert(GuestNameKey("ui\\ui_title.dtt") == "ui/ui_title.dtt");
  assert(GuestNameKey("PL\\pl1014.DAT") == "pl/pl1014.dat");
  assert(GuestNameKey("Game:\\media\\ui\\ui_title.dtt") == "ui/ui_title.dtt");
  assert(GuestNameKey("\\core\\coreui.dat") == "core/coreui.dat");
}

void TestCheckModFile() {
  const auto be = DatHeader(false, 12);
  const auto le = DatHeader(true, 12);
  assert(CheckModFile("pl/pl1014.dat", be) == FileProblem::kNone);
  assert(CheckModFile("pl/pl1014.dat", le) == FileProblem::kPcContainer);
  assert(CheckModFile("ui/ui_title.dtt", le) == FileProblem::kPcContainer);
  assert(CheckModFile("pl/pl1014.wtp", le) == FileProblem::kNone);  // only containers are checked
  assert(CheckModFile("scripts/fix.asi", be) == FileProblem::kCodeMod);
  assert(CheckModFile("x/d3d9.dll", {}) == FileProblem::kCodeMod);
  assert(CheckModFile("pl/short.dat", std::vector<uint8_t>{'D', 'A'}) == FileProblem::kNone);
  assert(*mgr_mods::Describe(FileProblem::kPcContainer) != '\0');
}

}  // namespace

int main() {
  TestArchivePath();
  TestGuestNameKey();
  TestCheckModFile();
  std::cout << "mods: all checks passed\n";
  return 0;
}
