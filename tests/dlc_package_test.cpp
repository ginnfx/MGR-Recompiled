#include "mgr_game_install.h"

#include <CommonCrypto/CommonDigest.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using mgr_install::DlcCheck;

namespace {

constexpr size_t kBlock = 0x1000;
constexpr size_t kBase = 0xA000;  // header_size 0x9720 rounded up
constexpr uint32_t kDataBlocks = 5;

void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (24 - 8 * i));
}

// A minimal read-only LIVE package: one hash table, then kDataBlocks blocks.
std::vector<uint8_t> FakePackage(uint32_t title = mgr_install::kTitleId, uint32_t type = 2) {
  std::vector<uint8_t> b(kBase + (1 + kDataBlocks) * kBlock, 0);
  Put32(b, 0, 0x4C495645);  // "LIVE"
  Put32(b, 0x340, 0x9720);
  Put32(b, 0x344, type);
  Put32(b, 0x360, title);
  b[0x379] = 0x24;           // descriptor length
  b[0x379 + 2] = 1;          // read-only format
  Put32(b, 0x379 + 0x1C, kDataBlocks);
  const std::u16string name = u"Wolf's Side Story";
  for (size_t i = 0; i < name.size(); ++i) b[0x411 + 2 * i + 1] = uint8_t(name[i]);
  for (uint32_t block = 0; block < kDataBlocks; ++block) {
    uint8_t* data = &b[kBase + (block + 1) * kBlock];
    for (size_t i = 0; i < kBlock; ++i) data[i] = uint8_t(block * 31 + i);
    CC_SHA1(data, CC_LONG(kBlock), &b[kBase + block * 0x18]);
  }
  return b;
}

fs::path Write(const std::vector<uint8_t>& bytes, const std::string& name) {
  const fs::path path = fs::temp_directory_path() / ("mgr_dlc_test_" + std::to_string(getpid()) + name);
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                              std::streamsize(bytes.size()));
  return path;
}

DlcCheck Check(const std::vector<uint8_t>& bytes) {
  const fs::path path = Write(bytes, "pkg");
  const auto result = mgr_install::CheckDlcPackage(path).check;
  fs::remove(path);
  return result;
}

mgr_install::TitleUpdateCheck CheckTu(const std::vector<uint8_t>& bytes) {
  const fs::path path = Write(bytes, "tu");
  const auto result = mgr_install::CheckTitleUpdate(path).check;
  fs::remove(path);
  return result;
}

// Title update 4 header: content type 0x000B0000, media ID, version 4 on base 4.
std::vector<uint8_t> FakeTitleUpdate(uint32_t version = mgr_install::kTitleUpdateVersion,
                                     uint32_t media = mgr_install::kMediaId) {
  auto b = FakePackage(mgr_install::kTitleId, mgr_install::kTitleUpdateContent);
  Put32(b, 0x354, media);
  Put32(b, 0x358, version);
  Put32(b, 0x35C, mgr_install::kVersion);
  return b;
}

void TestTitleUpdate() {
  using mgr_install::TitleUpdateCheck;
  const auto tu = FakeTitleUpdate();
  assert(CheckTu(tu) == TitleUpdateCheck::kOk);
  assert(CheckTu(FakeTitleUpdate(3)) == TitleUpdateCheck::kOtherVersion);
  assert(CheckTu(FakeTitleUpdate(4, 0x12345678)) == TitleUpdateCheck::kOtherVersion);
  assert(CheckTu(FakePackage()) == TitleUpdateCheck::kNotTitleUpdate);  // DLC
  auto other = tu;
  Put32(other, 0x360, 0x5345085E);
  assert(CheckTu(other) == TitleUpdateCheck::kOtherGame);
  auto damaged = tu;
  damaged[kBase + 2 * kBlock + 7] ^= 0xFF;
  assert(CheckTu(damaged) == TitleUpdateCheck::kDamaged);
  assert(CheckTu(std::vector<uint8_t>(64, 0)) == TitleUpdateCheck::kNotPackage);
  // A title update is never accepted as DLC.
  assert(Check(tu) == DlcCheck::kNotDlc);
  for (auto c : {TitleUpdateCheck::kOk, TitleUpdateCheck::kOtherVersion, TitleUpdateCheck::kDamaged})
    assert(*mgr_install::Describe(c) != '\0');
}

// The first file-table entry names the archive the game keys the DLC on.
std::vector<uint8_t> WithFirstFile(std::vector<uint8_t> b, const std::string& name) {
  uint8_t* table = &b[kBase + 1 * kBlock];  // file table at data block 0
  std::memcpy(table, name.data(), name.size());
  table[0x28] = uint8_t(name.size());
  CC_SHA1(table, CC_LONG(kBlock), &b[kBase]);
  return b;
}

mgr_install::DlcPackage Info(const std::vector<uint8_t>& bytes) {
  const fs::path path = Write(bytes, "info");
  const auto result = mgr_install::CheckDlcPackage(path);
  fs::remove(path);
  return result;
}

void TestStoryDlcAndAvatars() {
  // Jetstream (data107), Blade Wolf (data108) and the VR missions (data106) need title update 4.
  for (const char* archive : {"data106.cpk", "data107.cpk", "data108.cpk"}) {
    const auto info = Info(WithFirstFile(FakePackage(), archive));
    assert(info.check == DlcCheck::kOk && info.needs_title_update);
  }
  assert(!Info(WithFirstFile(FakePackage(), "data104.cpk")).needs_title_update);
  assert(!Info(WithFirstFile(FakePackage(), "DATA101.DAT")).needs_title_update);
  // Avatar items (content type 0x9000) are dashboard content, not game DLC.
  assert(Check(FakePackage(mgr_install::kTitleId, 0x9000)) == DlcCheck::kAvatarItem);
  assert(*mgr_install::Describe(DlcCheck::kAvatarItem) != '\0');
}

void TestFindPackages() {
  const fs::path dir = fs::temp_directory_path() / ("mgr_dlc_find_" + std::to_string(getpid()));
  fs::create_directories(dir / "Sam" / "4B4E080A" / "00000002");
  fs::create_directories(dir / "Avatar");
  const auto pkg = FakePackage();
  auto write_to = [](const fs::path& path, const std::vector<uint8_t>& bytes) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                                std::streamsize(bytes.size()));
  };
  write_to(dir / "Sam" / "4B4E080A" / "00000002" / "AB80", pkg);
  write_to(dir / "Avatar" / "C0FFEE", FakePackage(mgr_install::kTitleId, 0x9000));
  write_to(dir / "Vimm's Lair.txt", std::vector<uint8_t>(300, 'x'));
  write_to(dir / "game.iso", pkg);  // disc images are never content packages
  auto found = mgr_install::FindContentPackages({dir});
  std::sort(found.begin(), found.end());
  assert(found.size() == 2);
  assert(found[0].filename() == "C0FFEE" && found[1].filename() == "AB80");
  // A picked file is kept as is; duplicates are dropped.
  found = mgr_install::FindContentPackages({dir / "Avatar" / "C0FFEE", dir / "Avatar"});
  assert(found.size() == 1);
  fs::remove_all(dir);
}

}  // namespace

// An extracted title update is a folder: found by its default.xexp, accepted
// only for the exact TU4 patch and with patch_data/ beside it.
void TestTitleUpdateFolder() {
  using mgr_install::TitleUpdateCheck;
  const fs::path dir = fs::temp_directory_path() / ("mgr_tu_folder_" + std::to_string(getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir / "tu4" / "patch_data");
  assert(mgr_install::CheckTitleUpdate(dir / "tu4").check == TitleUpdateCheck::kNotPackage);
  std::ofstream(dir / "tu4" / "default.xexp", std::ios::binary) << "XEX2 not the real patch";
  assert(mgr_install::CheckTitleUpdate(dir / "tu4").check == TitleUpdateCheck::kOtherVersion);
  const auto found = mgr_install::FindContentPackages({dir});
  assert(found.size() == 1 && found[0] == (dir / "tu4").lexically_normal());
  assert(mgr_install::FindContentPackages({dir / "tu4" / "default.xexp"}).size() == 1);
  assert(std::string(mgr_install::Describe(TitleUpdateCheck::kNoPatchData)).find("patch_data") !=
         std::string::npos);
  fs::remove_all(dir);
}

int main() {
  TestTitleUpdate();
  TestTitleUpdateFolder();
  TestStoryDlcAndAvatars();
  TestFindPackages();
  assert(mgr_install::DamagedPackagePath("pending/wolf.pkg") == fs::path("pending/wolf.pkg.damaged"));
  assert(mgr_install::IsPendingPackageFile("pending/wolf"));
  assert(!mgr_install::IsPendingPackageFile("pending/wolf.partial"));
  assert(!mgr_install::IsPendingPackageFile("pending/wolf.damaged"));
  const auto good = FakePackage();
  const fs::path path = Write(good, "good");
  const auto info = mgr_install::CheckDlcPackage(path);
  assert(info.check == DlcCheck::kOk);
  assert(info.name == "Wolf's Side Story");

  auto damaged = good;
  damaged[kBase + 3 * kBlock + 100] ^= 0xFF;  // one byte in data block 2
  assert(Check(damaged) == DlcCheck::kDamaged);
  auto truncated = good;
  truncated.resize(truncated.size() - kBlock);
  assert(Check(truncated) == DlcCheck::kDamaged);
  assert(Check(FakePackage(0x5345085E)) == DlcCheck::kOtherGame);
  assert(Check(FakePackage(mgr_install::kTitleId, 1)) == DlcCheck::kNotDlc);
  auto empty = good;
  Put32(empty, 0x379 + 0x1C, 0);  // no data blocks, so nothing could be verified
  assert(Check(empty) == DlcCheck::kDamaged);
  auto writable = good;
  writable[0x379 + 2] = 0;
  assert(Check(writable) == DlcCheck::kUnsupported);
  auto not_package = good;
  not_package[0] = 'X';
  assert(Check(not_package) == DlcCheck::kNotPackage);
  assert(Check(std::vector<uint8_t>(64, 0)) == DlcCheck::kNotPackage);

  // Queueing copies the package under its own name into data_root/dlc.
  const fs::path root = fs::temp_directory_path() / ("mgr_dlc_root_" + std::to_string(getpid()));
  assert(mgr_install::QueueDlcPackage(path, root).ok);
  assert(fs::file_size(root / "dlc" / path.filename()) == good.size());
  assert(!fs::exists(root / "dlc" / (path.filename().string() + ".partial")));
  fs::remove_all(root);
  fs::remove(path);
  std::cout << "dlc_package: all checks passed\n";
  return 0;
}
