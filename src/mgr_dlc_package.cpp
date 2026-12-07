// Xbox Live content package (STFS) check for the setup's DLC step.
#include "mgr_game_install.h"

#include "mgr_byte_order.h"

#include <CommonCrypto/CommonDigest.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <system_error>

namespace mgr_install {
namespace {

namespace fs = std::filesystem;

constexpr uint32_t kMagicLive = 0x4C495645;  // "LIVE"
constexpr uint32_t kMagicPirs = 0x50495253;  // "PIRS"
constexpr uint32_t kMarketplaceContent = 2;
constexpr uint32_t kAvatarItemContent = 0x9000;
constexpr size_t kHeaderSizeOffset = 0x340;
constexpr size_t kContentTypeOffset = 0x344;
constexpr size_t kTitleIdOffset = 0x360;
constexpr size_t kDescriptorOffset = 0x379;
constexpr size_t kVolumeTypeOffset = 0x3A9;
constexpr size_t kDisplayNameOffset = 0x411;
constexpr size_t kDisplayNameBytes = 0x80;
constexpr size_t kMinHeaderBytes = 0x971A;
constexpr size_t kBlockSize = 0x1000;
constexpr uint64_t kBlocksPerTable = 170;
constexpr uint64_t kBlocksPerLevel1 = kBlocksPerTable * kBlocksPerTable;
constexpr size_t kHashEntrySize = 0x18;

// Read-only packages keep one hash table per group; these mirror the SDK's
// block placement (stfs_container_device.cpp) for that layout.
uint64_t DataBlockPosition(uint64_t block) {
  uint64_t position = block;
  uint64_t span = kBlocksPerTable;
  for (int level = 0; level < 3; ++level) {
    position += (block + span) / span;
    if (block < span) break;
    span *= kBlocksPerTable;
  }
  return position;
}

uint64_t Level0TablePosition(uint64_t block) {
  if (block < kBlocksPerTable) return 0;
  const uint64_t position =
      (block / kBlocksPerTable) * (kBlocksPerTable + 1) + block / kBlocksPerLevel1 + 1;
  return block < kBlocksPerLevel1 ? position : position + 1;
}

std::string DisplayName(const uint8_t* utf16be) {
  std::string name;
  for (size_t i = 0; i + 1 < kDisplayNameBytes; i += 2) {
    const uint32_t c = uint32_t{utf16be[i]} << 8 | utf16be[i + 1];
    if (c == 0) break;
    if (c < 0x80) {
      name += char(c);
    } else if (c < 0x800) {
      name += char(0xC0 | c >> 6);
      name += char(0x80 | (c & 0x3F));
    } else {
      name += char(0xE0 | c >> 12);
      name += char(0x80 | (c >> 6 & 0x3F));
      name += char(0x80 | (c & 0x3F));
    }
  }
  return name;
}

struct Mapping {
  explicit Mapping(const fs::path& path) {
    const int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return;
    const off_t end = lseek(fd, 0, SEEK_END);
    if (end > 0) {
      void* mapped = mmap(nullptr, size_t(end), PROT_READ, MAP_PRIVATE, fd, 0);
      if (mapped != MAP_FAILED) {
        data = static_cast<const uint8_t*>(mapped);
        size = size_t(end);
      }
    }
    close(fd);
  }
  ~Mapping() {
    if (data) munmap(const_cast<uint8_t*>(data), size);
  }
  Mapping(const Mapping&) = delete;
  Mapping& operator=(const Mapping&) = delete;
  const uint8_t* data = nullptr;
  size_t size = 0;
};

bool VerifyBlocks(const Mapping& file, size_t base, uint64_t total_blocks) {
  for (uint64_t block = 0; block < total_blocks; ++block) {
    const uint64_t table = base + Level0TablePosition(block) * kBlockSize;
    const uint64_t data = base + DataBlockPosition(block) * kBlockSize;
    if (table + kBlockSize > file.size || data + kBlockSize > file.size) return false;
    uint8_t digest[CC_SHA1_DIGEST_LENGTH];
    CC_SHA1(file.data + data, CC_LONG(kBlockSize), digest);
    const uint8_t* expected = file.data + table + (block % kBlocksPerTable) * kHashEntrySize;
    if (std::memcmp(digest, expected, sizeof(digest)) != 0) return false;
  }
  return true;
}

constexpr size_t kVersionOffset = 0x358;
constexpr size_t kBaseVersionOffset = 0x35C;
constexpr size_t kMediaIdOffset = 0x354;

enum class LayoutCheck { kOk, kUnsupported, kDamaged };

// Read-only STFS volume whose data blocks all match their level-0 hashes.
LayoutCheck CheckLayout(const Mapping& file) {
  const uint8_t* h = file.data;
  const uint8_t* descriptor = h + kDescriptorOffset;
  const bool read_only = descriptor[2] & 1;
  if (ReadBE32(h + kVolumeTypeOffset) != 0 || !read_only) return LayoutCheck::kUnsupported;
  const uint32_t header_size = ReadBE32(h + kHeaderSizeOffset);
  const size_t base = (size_t(header_size) + kBlockSize - 1) & ~(kBlockSize - 1);
  const uint32_t total_blocks = ReadBE32(descriptor + 0x1C);
  // With no blocks VerifyBlocks would check nothing and pass.
  if (total_blocks == 0) return LayoutCheck::kDamaged;
  return VerifyBlocks(file, base, total_blocks) ? LayoutCheck::kOk : LayoutCheck::kDamaged;
}

// STFS file table (descriptor +5: first block, 24-bit little endian); entry 0
// names the first file: 0x28 name bytes, name length in the low 6 bits of +0x28.
constexpr size_t kFileTableBlockOffset = 5;
constexpr size_t kEntryNameBytes = 0x28;
constexpr uint8_t kEntryNameLengthMask = 0x3F;

std::string FirstFileName(const Mapping& file) {
  const uint8_t* descriptor = file.data + kDescriptorOffset;
  const uint32_t table_block = uint32_t(descriptor[kFileTableBlockOffset]) |
                               uint32_t(descriptor[kFileTableBlockOffset + 1]) << 8 |
                               uint32_t(descriptor[kFileTableBlockOffset + 2]) << 16;
  const uint32_t header_size = ReadBE32(file.data + kHeaderSizeOffset);
  const size_t base = (size_t(header_size) + kBlockSize - 1) & ~(kBlockSize - 1);
  const size_t entry = base + DataBlockPosition(table_block) * kBlockSize;
  if (entry + kBlockSize > file.size) return {};
  const size_t length = file.data[entry + kEntryNameBytes] & kEntryNameLengthMask;
  return std::string(reinterpret_cast<const char*>(file.data + entry),
                     std::min(length, kEntryNameBytes));
}

// data106 (VR missions), data107 (Jetstream Sam), data108 (Blade Wolf).
bool NeedsTitleUpdate(std::string name) {
  for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
  return name.starts_with("data106.") || name.starts_with("data107.") || name.starts_with("data108.");
}

bool IsDiscImage(const fs::path& path) {
  std::string ext = path.extension().string();
  for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".iso";
}

bool HasPackageMagic(const fs::path& path) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) < kMinHeaderBytes || ec) return false;
  uint8_t magic[4] = {};
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  const bool read_ok = read(fd, magic, sizeof(magic)) == ssize_t(sizeof(magic));
  close(fd);
  const uint32_t value = ReadBE32(magic);
  return read_ok && (value == kMagicLive || value == kMagicPirs);
}

std::string Sha256Hex(const fs::path& file) {
  const Mapping map(file);
  if (!map.data) return {};
  uint8_t digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(map.data, CC_LONG(map.size), digest);
  std::string hex;
  constexpr char kDigits[] = "0123456789abcdef";
  for (const uint8_t byte : digest) {
    hex += kDigits[byte >> 4];
    hex += kDigits[byte & 0xF];
  }
  return hex;
}

uint64_t FolderBytes(const fs::path& dir) {
  uint64_t total = 0;
  std::error_code ec;
  auto options = fs::directory_options::skip_permission_denied;
  for (fs::recursive_directory_iterator it(dir, options, ec), end; !ec && it != end;
       it.increment(ec)) {
    std::error_code size_error;
    if (it->is_regular_file(size_error)) total += it->file_size(size_error);
  }
  return total;
}

TitleUpdatePackage CheckTitleUpdateFolder(const fs::path& dir) {
  std::error_code ec;
  const fs::path patch = dir / "default.xexp";
  if (!fs::is_regular_file(patch, ec)) return {};
  TitleUpdatePackage result{TitleUpdateCheck::kOtherVersion, "Title update 4", FolderBytes(dir)};
  if (fs::file_size(patch, ec) != kTitleUpdatePatchBytes ||
      Sha256Hex(patch) != kTitleUpdatePatchSha256)
    return result;
  result.check = fs::is_directory(dir / "patch_data", ec) ? TitleUpdateCheck::kOk
                                                          : TitleUpdateCheck::kNoPatchData;
  return result;
}

}  // namespace

TitleUpdatePackage CheckTitleUpdate(const fs::path& package) {
  std::error_code ec;
  if (fs::is_directory(package, ec)) return CheckTitleUpdateFolder(package);
  TitleUpdatePackage result;
  const Mapping file(package);
  if (!file.data || file.size < kMinHeaderBytes) return result;
  const uint8_t* h = file.data;
  const uint32_t magic = ReadBE32(h);
  if (magic != kMagicLive && magic != kMagicPirs) return result;
  result.size = file.size;
  result.name = DisplayName(h + kDisplayNameOffset);
  auto with = [&](TitleUpdateCheck check) { return TitleUpdatePackage{check, result.name, result.size}; };
  if (ReadBE32(h + kTitleIdOffset) != kTitleId) return with(TitleUpdateCheck::kOtherGame);
  if (ReadBE32(h + kContentTypeOffset) != kTitleUpdateContent) return with(TitleUpdateCheck::kNotTitleUpdate);
  if (ReadBE32(h + kMediaIdOffset) != kMediaId || ReadBE32(h + kVersionOffset) != kTitleUpdateVersion ||
      ReadBE32(h + kBaseVersionOffset) != kVersion)
    return with(TitleUpdateCheck::kOtherVersion);
  switch (CheckLayout(file)) {
    case LayoutCheck::kOk: return with(TitleUpdateCheck::kOk);
    case LayoutCheck::kUnsupported: return with(TitleUpdateCheck::kUnsupported);
    case LayoutCheck::kDamaged: return with(TitleUpdateCheck::kDamaged);
  }
  return with(TitleUpdateCheck::kUnsupported);
}

const char* Describe(TitleUpdateCheck check) {
  switch (check) {
    case TitleUpdateCheck::kOk:
      return "Title update 4 found.";
    case TitleUpdateCheck::kNotPackage:
      return "Not a title update.";
    case TitleUpdateCheck::kOtherGame:
      return "Title update for a different game.";
    case TitleUpdateCheck::kNotTitleUpdate:
      return "Not a title update.";
    case TitleUpdateCheck::kOtherVersion:
      return "Not title update 4 for this disc.";
    case TitleUpdateCheck::kUnsupported:
      return "Title update format not supported yet.";
    case TitleUpdateCheck::kDamaged:
      return "Title update is damaged.";
    case TitleUpdateCheck::kNoPatchData: return "Title update folder has no patch_data.";
  }
  return "";
}

// Disc v4 recognises data101-105 only; data106-108 (VR, Jetstream Sam, Blade
// Wolf) are used by the title update 4 build.
DlcPackage CheckDlcPackage(const fs::path& package) {
  DlcPackage result;
  const Mapping file(package);
  if (!file.data || file.size < kMinHeaderBytes) return result;
  const uint8_t* h = file.data;
  const uint32_t magic = ReadBE32(h);
  if (magic != kMagicLive && magic != kMagicPirs) return result;
  result.size = file.size;
  result.name = DisplayName(h + kDisplayNameOffset);
  if (ReadBE32(h + kTitleIdOffset) != kTitleId) return {DlcCheck::kOtherGame, result.name, result.size};
  const uint32_t content_type = ReadBE32(h + kContentTypeOffset);
  if (content_type == kAvatarItemContent) return {DlcCheck::kAvatarItem, result.name, result.size};
  if (content_type != kMarketplaceContent) return {DlcCheck::kNotDlc, result.name, result.size};

  switch (CheckLayout(file)) {
    case LayoutCheck::kOk: result.check = DlcCheck::kOk; break;
    case LayoutCheck::kUnsupported: result.check = DlcCheck::kUnsupported; break;
    case LayoutCheck::kDamaged: result.check = DlcCheck::kDamaged; break;
  }
  if (result.check == DlcCheck::kOk) result.needs_title_update = NeedsTitleUpdate(FirstFileName(file));
  return result;
}

const char* Describe(DlcCheck check) {
  switch (check) {
    case DlcCheck::kOk:
      return "Good to go.";
    case DlcCheck::kNotPackage:
      return "Not a DLC package.";
    case DlcCheck::kOtherGame:
      return "DLC for a different game.";
    case DlcCheck::kNotDlc:
      return "Not DLC.";
    case DlcCheck::kAvatarItem:
      return "Avatar item, not game content.";
    case DlcCheck::kUnsupported:
      return "Package format not supported yet.";
    case DlcCheck::kDamaged:
      return "Package is damaged.";
  }
  return "";
}

InstallResult QueueDlcPackage(const fs::path& package, const fs::path& data_root) {
  std::error_code ec;
  const fs::path dir = data_root / "dlc";
  fs::create_directories(dir, ec);
  const uintmax_t size = fs::file_size(package, ec);
  if (ec) return {false, false, "Could not read the DLC package: " + ec.message()};
  // A different package with the same file name gets its own queue name.
  fs::path target = dir / package.filename();
  for (int n = 2; fs::exists(target, ec); ++n) {
    if (fs::file_size(target, ec) == size) return {true, false, {}};  // already queued
    target =
        dir / (package.stem().string() + "-" + std::to_string(n) + package.extension().string());
  }
  const fs::path partial = fs::path(target).concat(".partial");
  ec.clear();
  if (!ec) fs::copy_file(package, partial, fs::copy_options::overwrite_existing, ec);
  if (!ec) fs::rename(partial, target, ec);
  if (ec) {
    const std::string reason = ec.message();
    fs::remove(partial, ec);
    return {false, false, "Could not copy the DLC package: " + reason};
  }
  return {true, false, {}};
}

std::filesystem::path DamagedPackagePath(const std::filesystem::path& package) {
  std::filesystem::path aside = package;
  aside += ".damaged";
  return aside;
}

bool IsPendingPackageFile(const std::filesystem::path& package) {
  const auto ext = package.extension();
  return ext != ".partial" && ext != ".damaged";
}

bool LooksLikePackage(const fs::path& path) { return HasPackageMagic(path); }

namespace {
constexpr int kMaxSearchDepth = 8;
constexpr size_t kMaxSearchFiles = 50000;

// Folders a content search never enters: hidden ones, app bundles, Library.
bool SkipsSearch(const fs::path& dir) {
  const std::string name = dir.filename().string();
  return (!name.empty() && name.front() == '.') || name == "Library" || dir.extension() == ".app";
}
}  // namespace

std::vector<fs::path> FindContentPackages(const std::vector<fs::path>& picked,
                                          const std::atomic<bool>* cancel) {
  std::vector<fs::path> found;
  auto keep = [&](const fs::path& path) {
    const auto normal = path.lexically_normal();
    if (std::find(found.begin(), found.end(), normal) == found.end()) found.push_back(normal);
  };
  // An extracted title update is its folder: default.xexp beside patch_data/.
  auto add = [&](const fs::path& path) {
    if (path.filename() == "default.xexp")
      keep(path.parent_path());
    else if (!IsDiscImage(path) && HasPackageMagic(path))
      keep(path);
  };
  for (const auto& path : picked) {
    std::error_code ec;
    if (!fs::is_directory(path, ec)) {
      add(path);
      continue;
    }
    auto options = fs::directory_options::skip_permission_denied;
    size_t visited = 0;
    for (fs::recursive_directory_iterator it(path, options, ec), end; !ec && it != end; it.increment(ec)) {
      if ((cancel && cancel->load()) || ++visited > kMaxSearchFiles) break;
      std::error_code type_error;
      if (it->is_directory(type_error)) {
        if (SkipsSearch(it->path()) || it.depth() >= kMaxSearchDepth)
          it.disable_recursion_pending();
        continue;
      }
      if (it->is_regular_file(type_error)) add(it->path());
    }
  }
  return found;
}

}  // namespace mgr_install
