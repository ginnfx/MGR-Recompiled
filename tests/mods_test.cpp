#include "mgr_mods_paths.h"
#include "mgr_mods_report.h"

#include <filesystem>
#include <fstream>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <set>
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

void TestDisabledList() {
  assert((mgr_mods::DisabledSet(" a, b ,,c") == std::set<std::string>{"a", "b", "c"}));
  assert(mgr_mods::IsDisabled("a, b", "b"));
  assert(!mgr_mods::IsDisabled("ab", "a"));
  assert(mgr_mods::ToggleDisabled("", "b") == "b");
  assert(mgr_mods::ToggleDisabled("c,b", "a") == "a,b,c");
  assert(mgr_mods::ToggleDisabled("a,b", "a") == "b");

  using mgr_mods::ToggleMod;
  const auto off = ToggleMod({"", "x, y"}, "a");  // off: the page's own file only
  assert(off.file == "a" && off.config == "x, y");
  const auto on = ToggleMod({"a", "x"}, "a");
  assert(on.file.empty() && on.config == "x");
  const auto from_config = ToggleMod({"", "x, a"}, "a");  // off in the config: back on in game
  assert(from_config.file.empty() && from_config.config == "x");
  const auto both = ToggleMod({"a,b", "a"}, "a");
  assert(both.file == "b" && both.config.empty());
}

void TestListMods() {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "mgr_mods_list_test";
  fs::remove_all(root);
  fs::create_directories(root / "b_mod" / "ui");
  fs::create_directories(root / "a_mod" / "GameData" / "pl");
  fs::create_directories(root / ".merged");
  std::ofstream(root / "b_mod" / "ui" / "ui_title_us.dtt") << "x";
  std::ofstream(root / "b_mod" / mgr_mods::kModconvReportFile)
      << R"({"version": 2, "items": [{"path": "pl/pl0010.dat", "status": "partial", "children": [)"
         R"({"path": "pl0010_col.hkx", "status": "failed", "reason": "pl0010_col.hkx changed: not supported"}]}]})";
  std::ofstream(root / "a_mod" / "GameData" / "pl" / "pl1010.dat") << "x";
  std::ofstream(root / "a_mod" / "readme.txt") << "x";
  {
    const auto pc = DatHeader(true, 12);
    std::ofstream(root / "b_mod" / "ui" / "ui_pc.dat", std::ios::binary).write(reinterpret_cast<const char*>(pc.data()), pc.size());
  }
  const auto mods = mgr_mods::ListMods(root, "b_mod");
  assert(mods.size() == 2);
  assert(mods[0].name == "a_mod" && mods[0].enabled && mods[0].files == 1 && mods[0].problems.empty());
  assert(mods[1].name == "b_mod" && !mods[1].enabled && mods[1].files == 2 && mods[1].problems.size() == 1);
  assert(mods[0].pc_files == 0 && mods[1].pc_files == 1);
  assert(mgr_mods::ReadDisabledFile(root).empty());
  assert(mgr_mods::WriteDisabledFile(root, "a_mod,b_mod"));
  assert(mgr_mods::ReadDisabledFile(root) == "a_mod,b_mod");
  fs::remove_all(root);
}


void TestConflicts() {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "mgr_mods_conflict_test";
  fs::remove_all(root);
  fs::create_directories(root / "a" / "pl");
  fs::create_directories(root / "b" / "pl");
  std::ofstream(root / "a" / "pl" / "same.dat") << "x";
  std::ofstream(root / "b" / "pl" / "same.dat") << "x";
  std::ofstream(root / "b" / "pl" / "own.dat") << "x";
  const auto mods = mgr_mods::ListMods(root, "");
  assert(mods.size() == 2);
  assert(mods[0].name == "a" && mods[0].files == 1 && mods[0].conflicts.size() == 1);
  assert(mods[0].conflicts[0] == "pl/same.dat: b wins");
  assert(mods[1].name == "b" && mods[1].files == 2 && mods[1].conflicts.size() == 1);
  assert(mods[1].conflicts[0] == "pl/same.dat: wins over a");
  const auto off = mgr_mods::ListMods(root, "b");
  assert(off[0].conflicts.empty() && off[1].conflicts.empty());
  fs::remove_all(root);
}

// Folders are not listed in name order on APFS; conflicts must follow the mod
// they belong to after ListMods sorts by name.
void TestConflictsFollowTheirMod() {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "mgr_mods_conflict_order_test";
  fs::remove_all(root);
  for (const char* mod : {"zeta", "alpha", "mid", "beta"}) fs::create_directories(root / mod / "pl");
  std::ofstream(root / "alpha" / "pl" / "same.dat") << "x";
  std::ofstream(root / "zeta" / "pl" / "same.dat") << "x";
  std::ofstream(root / "beta" / "pl" / "own1.dat") << "x";
  std::ofstream(root / "mid" / "pl" / "own2.dat") << "x";
  const auto mods = mgr_mods::ListMods(root, "");
  assert(mods.size() == 4);
  assert(mods[0].name == "alpha" && mods[0].conflicts.size() == 1);
  assert(mods[0].conflicts[0] == "pl/same.dat: zeta wins");
  assert(mods[1].name == "beta" && mods[1].conflicts.empty());
  assert(mods[2].name == "mid" && mods[2].conflicts.empty());
  assert(mods[3].name == "zeta" && mods[3].conflicts.size() == 1);
  assert(mods[3].conflicts[0] == "pl/same.dat: wins over alpha");
  fs::remove_all(root);
}

void TestReport() {
  std::string error;
  const auto report = mgr_mods::ParseModconvReport(R"({
    "version": 2, "input": {"path": "mod", "kind": "zip"}, "pc_vanilla": true,
    "counts": {"converted": 2, "reused": 1, "skipped": 0, "failed": 1, "partial": 1},
    "items": [
      {"path": "pl/a.dat", "status": "partial", "format": "dat", "children": [
        {"path": "a.hkx", "status": "failed", "kind": "havok_physics", "reason": "a.hkx changed: no \"Havok\" é"},
        {"path": "a.wmb", "status": "converted"}]},
      {"path": "x.zzz", "status": "failed", "reason": "x.zzz: unknown"},
      {"path": "y.dat", "status": "failed"},
      {"path": "ui/b.dtt", "status": "converted"}]})",
                                                   &error);
  assert(report && error.empty());
  assert(report->input_kind == "zip");
  assert(report->converted == 2 && report->reused == 1 && report->failed == 1 && report->partial == 1);
  assert(report->problems.size() == 3);
  assert(report->problems[0] == "a.hkx changed: no \"Havok\" \xc3\xa9");
  assert(report->problems[1] == "x.zzz: unknown");
  assert(report->problems[2] == "y.dat: failed");

  assert(!mgr_mods::ParseModconvReport(R"({"version": 1, "items": []})", &error));
  assert(error.find("version") != std::string::npos);
  assert(!mgr_mods::ParseModconvReport(R"({"version": 2, "items": [)", &error));
  assert(!mgr_mods::ParseModconvReport("[1] x", &error));
  assert(
      !mgr_mods::ParseModconvReport(R"({"version": 2-1, "items": []})", &error));  // not a number
  assert(!mgr_mods::ParseModconvReport(R"({"version": 1e999, "items": []})", &error));
  assert(!mgr_mods::ParseModconvReport(std::string(100, '['), &error));  // nesting limit
  assert(!mgr_mods::ReadModconvReport("/nonexistent/modconv-report.json"));
}

// The Options label font only draws capitals, digits and spaces.
void TestDisplayName() {
  using mgr_mods::DisplayName;
  assert(DisplayName("zeta", 28) == "ZETA");
  assert(DisplayName("hd_shadow", 28) == "HD SHADOW");
  assert(DisplayName("MGRR HD-Shadow (v2)", 28) == "MGRR HD SHADOW V2");
  assert(DisplayName("  __a__b  ", 28) == "A B");
  assert(DisplayName("abcdefghij", 4) == "ABCD");
  assert(DisplayName("long name here", 9) == "LONG NAME");
  assert(DisplayName("___", 28) == "MOD");
  assert(DisplayName("caf\xc3\xa9", 28) == "CAF");
}

void TestModHelpText() {
  using mgr_mods::ModHelpText;
  mgr_mods::ModSummary mod;
  mod.files = 1;
  assert(ModHelpText(mod, 150) == "1 file. Applies on restart.");
  mod.enabled = false;
  mod.files = 3;
  assert(ModHelpText(mod, 150) == "3 files. Off.");
  mod.enabled = true;
  mod.conflicts = {"pl/a.dat: b wins", "pl/c.dat: b wins"};
  mod.problems = {"a.hkx changed: not supported"};
  assert(ModHelpText(mod, 150) ==
         "pl/a.dat: b wins. +1 more conflicts. a.hkx changed: not supported. 3 files. Applies on restart.");
  mod.pc_files = 2;
  const auto full = ModHelpText(mod, 150);
  assert(full.starts_with("PC files: convert it with Convert PC Mod in the app menu. pl/a.dat: b wins."));
  assert(full.size() <= 150 && full.ends_with("3 files. Applies on restart."));
  mod.problems = {std::string(400, 'x')};
  const auto cut = ModHelpText(mod, 150);
  assert(cut.size() <= 150 && cut.ends_with("Applies on restart.") && cut.find("...") != std::string::npos);
  assert(ModHelpText(mod, 10).size() <= 10);
}

}  // namespace

int main() {
  TestModHelpText();
  TestDisplayName();
  TestDisabledList();
  TestListMods();
  TestConflicts();
  TestConflictsFollowTheirMod();
  TestArchivePath();
  TestGuestNameKey();
  TestCheckModFile();
  TestReport();
  std::cout << "mods: all checks passed\n";
  return 0;
}
