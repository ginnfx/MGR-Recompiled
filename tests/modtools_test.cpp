#include "mgr_modtools.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void TestModTools() {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "mgr_modtools_test";
  fs::remove_all(root);
  const auto paths = mgr_modtools::PathsIn(root / "modtools");
  assert(paths.executable == root / "modtools" / "mgr-modconv" / "mgr-modconv");
  assert(!mgr_modtools::IsInstalled(paths, "0.1.0"));
  fs::create_directories(paths.executable.parent_path());
  std::ofstream(paths.executable) << "x";
  assert(!mgr_modtools::IsInstalled(paths, "0.1.0"));  // no VERSION yet: still downloading
  std::ofstream(paths.version_file) << "0.1.0\n";
  assert(mgr_modtools::IsInstalled(paths, "0.1.0"));
  assert(!mgr_modtools::IsInstalled(paths, "0.2.0"));  // app updated: fetch matching tools
  assert(!mgr_modtools::IsInstalled(paths, ""));

  const auto args = mgr_modtools::ConverterArgs("/in/m.zip", "/mods/m", "/game/media");
  assert((args == std::vector<std::string>{"/in/m.zip", "/mods/m", "--game-media", "/game/media", "--json"}));

  const fs::path mods = root / "mods";
  fs::create_directories(mods / "HD Shadow");
  fs::create_directories(root / "in" / "Wig Mod");
  assert(mgr_modtools::NewModFolder(mods, "/x/Other.zip") == mods / "Other");
  assert(mgr_modtools::NewModFolder(mods, "/x/HD Shadow.zip") == mods / "HD Shadow 2");
  assert(mgr_modtools::NewModFolder(mods, root / "in" / "Wig Mod") == mods / "Wig Mod");
  assert(mgr_modtools::NewModFolder(mods, root / "in" / "Wig Mod" / "") == mods / "Wig Mod");
  // Every name taken: no folder, rather than one that holds another mod.
  fs::create_directories(mods / "Full");
  for (int n = 2; n < 1000; ++n) fs::create_directories(mods / ("Full " + std::to_string(n)));
  assert(mgr_modtools::NewModFolder(mods, "/x/Full.zip").empty());

  std::ofstream(root / "abc.txt") << "abc";  // FIPS 180-2 test vector
  assert(mgr_modtools::Sha256Hex(root / "abc.txt") ==
         "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  assert(!mgr_modtools::Sha256Hex(root / "missing"));

  mgr_mods::ModconvReport report;
  assert(mgr_modtools::ReportSummary(report, 2) == "Nothing to convert");
  report.converted = 3;
  report.failed = 1;
  report.problems = {"a.hkx: no", "b.bnk: no", "c.usm: no"};
  assert(mgr_modtools::ReportSummary(report, 2) ==
         "3 converted, 1 not converted\na.hkx: no\nb.bnk: no\n+1 more in modconv-report.json");
  fs::remove_all(root);
}

void Write(const std::filesystem::path& file, const std::string& bytes) {
  std::filesystem::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << bytes;
}

void TestDroppedItems() {
  namespace fs = std::filesystem;
  using mgr_modtools::ClassifyDrop;
  using mgr_modtools::DropKind;
  const fs::path root = fs::temp_directory_path() / "mgr_drop_test";
  fs::remove_all(root);
  const std::string console_dat("DAT\0\0\0\0\x02", 8);  // big-endian file count
  const std::string pc_dat("DAT\0\x02\0\0\0", 8);
  Write(root / "ready" / "pl" / "pl1010.dat", console_dat);
  Write(root / "ready" / "readme.txt", "x");
  Write(root / "pc" / "GameData" / "pl" / "pl1010.dat", pc_dat);
  Write(root / "code" / "scripts" / "fix.asi", "x");
  Write(root / "notes" / "readme.txt", "x");
  Write(root / "pack.zip", "x");
  Write(root / "hd.TPF", "x");
  Write(root / "pl1010.dtt", pc_dat);
  Write(root / "MGR.sav", "x");
  assert(ClassifyDrop(root / "ready") == DropKind::kModFolder);
  assert(ClassifyDrop(root / "ready" / "") == DropKind::kModFolder);
  assert(ClassifyDrop(root / "pc") == DropKind::kConvert);
  assert(ClassifyDrop(root / "code") == DropKind::kUnsupported);
  assert(ClassifyDrop(root / "notes") == DropKind::kUnsupported);
  assert(ClassifyDrop(root / "pack.zip") == DropKind::kConvert);
  assert(ClassifyDrop(root / "hd.TPF") == DropKind::kConvert);
  assert(ClassifyDrop(root / "pl1010.dtt") == DropKind::kConvert);
  assert(ClassifyDrop(root / "MGR.sav") == DropKind::kPcSave);
  assert(ClassifyDrop(root / "missing") == DropKind::kUnsupported);

  // A folder of packs becomes its packs; a mod folder, a file and a folder with nothing to convert
  // stay as picked.
  Write(root / "packs" / "HD MAP.tpf", "x");
  Write(root / "packs" / "HD SHADOW.TPF", "x");
  Write(root / "packs" / "Saves" / "Everything.zip", "x");
  Write(root / "packs" / "Saves" / "MGR.sav", "x");
  Write(root / "packs" / "Saves" / "._Everything.zip", "x");  // macOS resource fork
  Write(root / "packs" / "readme.txt", "x");
  using mgr_modtools::ExpandPicked;
  const auto packs = ExpandPicked(root / "packs");
  assert(packs.size() == 4);
  assert(packs[0] == root / "packs" / "HD MAP.tpf");
  assert(packs[1] == root / "packs" / "HD SHADOW.TPF");
  assert(packs[2] == root / "packs" / "Saves" / "Everything.zip");
  assert(packs[3] == root / "packs" / "Saves" / "MGR.sav");
  assert(ExpandPicked(root / "pc") == std::vector<fs::path>{root / "pc"});
  assert(ExpandPicked(root / "ready") == std::vector<fs::path>{root / "ready"});
  assert(ExpandPicked(root / "notes") == std::vector<fs::path>{root / "notes"});
  assert(ExpandPicked(root / "pack.zip") == std::vector<fs::path>{root / "pack.zip"});

  std::string error;
  const fs::path mods = root / "mods";
  assert(mgr_modtools::InstallModFolder(root / "ready", mods / "ready", &error));
  assert(fs::is_regular_file(mods / "ready" / "pl" / "pl1010.dat"));
  for (const auto& entry : fs::directory_iterator(mods))
    assert(entry.path().filename() == "ready");  // no staging left
  // An existing folder is never overwritten.
  assert(!mgr_modtools::InstallModFolder(root / "ready", mods / "ready", &error) && !error.empty());
  // A source that contains the mods folder is refused, a reserved empty folder is filled.
  assert(!mgr_modtools::InstallModFolder(root, mods / "all", &error) && !fs::exists(mods / "all"));
  fs::create_directories(mods / "reserved");
  assert(mgr_modtools::InstallModFolder(root / "ready", mods / "reserved", &error));
  assert(fs::is_regular_file(mods / "reserved" / "pl" / "pl1010.dat"));
  fs::remove_all(root);
}

}  // namespace

int main() {
  TestModTools();
  TestDroppedItems();
  std::cout << "modtools: all checks passed\n";
  return 0;
}
