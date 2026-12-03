#include "mgr_uninstall.h"

#include "mgr_bundle_paths.h"

#include <filesystem>
#include <fstream>

#include <algorithm>
#include <cassert>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using mgr_uninstall::Part;

namespace {

constexpr const char* kDlcContent = "user/0000000000000000/4B4E080A/00000002";

void Write(const fs::path& file, size_t bytes) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << std::string(bytes, 'x');
}

// A data root laid out like the packaged app's (src/mgr_bundle_paths.h).
fs::path MakeRoot(const fs::path& root) {
  fs::remove_all(root);
  Write(root / "game/default.xex", 4000);
  Write(root / "game/media/data000.cpk", 6000);
  fs::create_directories(root / "game-tu4/media");
  fs::create_hard_link(root / "game/media/data000.cpk", root / "game-tu4/media/data000.cpk");
  Write(root / "game-tu4/update/patch_data/data003.cpk", 1000);
  Write(root / kDlcContent / "ABCD/data107.cpk", 500);
  Write(root / "user/0000000000000000/4B4E080A/00000001/save.bin", 100);
  Write(root / "mgr.toml", 10);
  Write(root / "mods/HD SHADOW/pl/pl0010.dtt", 300);
  Write(root / "modtools/mgr-modconv/mgr-modconv", 200);
  Write(root / "logs/mgr.log", 50);
  return root;
}

const mgr_uninstall::Item* Find(const mgr_uninstall::Plan& plan, Part part) {
  for (const auto& item : plan.items)
    if (item.part == part) return &item;
  return nullptr;
}

bool Has(const std::vector<fs::path>& paths, const fs::path& path) {
  return std::find(paths.begin(), paths.end(), path) != paths.end();
}

void TestPlanGroupsTheDataRoot(const fs::path& root) {
  const auto plan = mgr_uninstall::MakePlan(root);
  const auto* game = Find(plan, Part::kGame);
  assert(game && game->chosen_by_default);
  assert(Has(game->paths, root / "game") && Has(game->paths, root / "game-tu4"));
  assert(Has(game->paths, root / kDlcContent));  // installed DLC, not the saves beside it
  assert(Has(game->paths, root / "logs"));
  // The title update root is hard links into game/: counted once.
  assert(game->bytes >= 4000 + 6000 + 1000 + 500 + 50 && game->bytes < 4000 + 6000 + 1000 + 500 + 50 + 6000);

  const auto* saves = Find(plan, Part::kSaves);
  assert(saves && !saves->chosen_by_default);  // never removed unless the player asks
  assert(Has(saves->paths, root / "user") && Has(saves->paths, root / "mgr.toml"));

  assert(Find(plan, Part::kMods) && Find(plan, Part::kMods)->chosen_by_default);
  assert(Find(plan, Part::kModTools) && Find(plan, Part::kModTools)->chosen_by_default);
}

void TestGameWithoutSavesKeepsTheSaves(const fs::path& root) {
  const auto plan = mgr_uninstall::MakePlan(root);
  const auto paths = mgr_uninstall::PathsToTrash(plan, {Part::kGame});
  assert(Has(paths, root / kDlcContent));
  assert(!Has(paths, root / "user") && !Has(paths, root / "mgr.toml") && !Has(paths, root / "mods"));
}

void TestNestedPathsAreTrashedOnce(const fs::path& root) {
  const auto plan = mgr_uninstall::MakePlan(root);
  const auto paths = mgr_uninstall::PathsToTrash(plan, {Part::kGame, Part::kSaves});
  assert(Has(paths, root / "user") && !Has(paths, root / kDlcContent));
}

void TestEverythingTrashesTheWholeFolder(const fs::path& root) {
  const auto plan = mgr_uninstall::MakePlan(root);
  const auto paths = mgr_uninstall::PathsToTrash(plan, {Part::kGame, Part::kSaves, Part::kMods, Part::kModTools});
  assert(paths == std::vector<fs::path>{root});
}

void TestNothingChosenTrashesNothing(const fs::path& root) {
  assert(mgr_uninstall::PathsToTrash(mgr_uninstall::MakePlan(root), {}).empty());
}

void TestMissingPartsAreLeftOut(const fs::path& base) {
  const fs::path root = base / "only-game";
  fs::remove_all(root);
  Write(root / "game/default.xex", 10);
  const auto plan = mgr_uninstall::MakePlan(root);
  assert(plan.items.size() == 1 && plan.items[0].part == Part::kGame);
  assert(mgr_uninstall::MakePlan(base / "no-such-folder").items.empty());
}

// Game files setup put on another drive go too, beside the data folder.
void TestGameOnAnotherDrive(const fs::path& base) {
  const fs::path root = base / "moved-data";
  const fs::path drive = base / "drive" / "MGR-Recompiled";
  fs::remove_all(root);
  fs::remove_all(base / "drive");
  Write(root / "mgr.toml", 10);
  Write(drive / "game/default.xex", 10);
  assert(mgr_bundle::SetContentRoot(root, drive));
  assert(mgr_bundle::ContentRoot(root) == drive);
  assert(mgr_bundle::Layout(root).game == drive / "game");
  const auto plan = mgr_uninstall::MakePlan(root);
  assert(Has(Find(plan, Part::kGame)->paths, drive / "game"));
  const auto all = mgr_uninstall::PathsToTrash(plan, {Part::kGame, Part::kSaves});
  assert(Has(all, root) && Has(all, drive / "game") && all.size() == 2);
  assert(mgr_bundle::SetContentRoot(root, root));
  assert(mgr_bundle::ContentRoot(root) == root);
}

void TestSizeText() {
  assert(mgr_uninstall::SizeText(512) == "512 bytes");
  assert(mgr_uninstall::SizeText(3 * 1000 * 1000) == "3.0 MB");
  assert(mgr_uninstall::SizeText(uint64_t{2500} * 1000 * 1000) == "2.50 GB");
}

}  // namespace

int main() {
  const fs::path base = fs::temp_directory_path() / "mgr_uninstall_checks";
  const fs::path root = MakeRoot(base / "data");
  TestPlanGroupsTheDataRoot(root);
  TestGameWithoutSavesKeepsTheSaves(root);
  TestNestedPathsAreTrashedOnce(root);
  TestEverythingTrashesTheWholeFolder(root);
  TestNothingChosenTrashesNothing(root);
  TestMissingPartsAreLeftOut(base);
  TestGameOnAnotherDrive(base);
  TestSizeText();
  fs::remove_all(base);
  std::cout << "uninstall checks passed\n";
  return 0;
}
