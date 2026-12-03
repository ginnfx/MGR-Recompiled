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

}  // namespace

int main() {
  TestModTools();
  std::cout << "modtools: all checks passed\n";
  return 0;
}
