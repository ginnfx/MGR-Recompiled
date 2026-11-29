#include "mgr_mods.h"

#include "mgr_game_addresses.h"
#include "mgr_mods_paths.h"

#include <rex/cvar.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/vfs.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

REXCVAR_DEFINE_BOOL(mgr_mods_enabled, true, "MGR/Mods", "Load mods from the mods folder");
REXCVAR_DEFINE_STRING(mgr_mods_disabled, "", "MGR/Mods",
                      "Comma-separated mod folder names to skip (case-sensitive)");
REXCVAR_DEFINE_STRING(mgr_mods_root, "", "MGR/Mods",
                      "Mods folder (default: mods/ beside the installed game)");
REXCVAR_DEFINE_BOOL(mgr_mods_trace, false, "MGR/Mods",
                    "Log each file name the game looks up (once per name), to find what a mod must replace");

namespace {

namespace fs = std::filesystem;

constexpr const char* kGameMount = "\\Device\\Harddisk0\\Partition1";
constexpr const char* kMergedDir = ".merged";
constexpr size_t kHeadBytes = 16;
constexpr size_t kMaxGuestName = 260;

struct ModFile {
  fs::path host;
  std::string mod;
  uint64_t size = 0;
};

// Archive path (lower case, '/') -> winning file. Written once before the guest starts.
std::map<std::string, ModFile> mod_files;

std::set<std::string> SplitNames(const std::string& text) {
  std::set<std::string> names;
  std::stringstream list(text);
  for (std::string name; std::getline(list, name, ',');)
    if (!name.empty()) names.insert(name);
  return names;
}

std::set<std::string> DisabledMods() { return SplitNames(REXCVAR_GET(mgr_mods_disabled)); }

std::vector<uint8_t> ReadHead(const fs::path& path) {
  std::vector<uint8_t> head(kHeadBytes);
  std::ifstream in(path, std::ios::binary);
  in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
  head.resize(size_t(in.gcount()));
  return head;
}

// Later folders (name order) win, so "zz_fix" overrides "base_pack".
void ScanMod(const fs::path& mod_dir) {
  const std::string mod = mod_dir.filename().string();
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(mod_dir, ec); !ec && it != fs::end(it); it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const auto archive = mgr_mods::ArchivePath(fs::relative(it->path(), mod_dir, ec));
    if (!archive) continue;
    const auto problem = mgr_mods::CheckModFile(*archive, ReadHead(it->path()));
    if (problem != mgr_mods::FileProblem::kNone) {
      REXLOG_WARN("Mods: {}/{} skipped: {}", mod, *archive, mgr_mods::Describe(problem));
      continue;
    }
    mod_files[*archive] = {it->path(), mod, uint64_t(it->file_size(ec))};
  }
  if (ec) REXLOG_ERROR("Mods: cannot read {}: {}", mod_dir.string(), ec.message());
}

// <mods>/.merged/<archive path> -> symlink to the winning file.
bool BuildMergedTree(const fs::path& merged, std::string& error) {
  std::error_code ec;
  fs::remove_all(merged, ec);
  for (const auto& [archive, file] : mod_files) {
    const fs::path link = merged / archive;
    fs::create_directories(link.parent_path(), ec);
    if (!ec) fs::create_symlink(file.host, link, ec);
    if (ec) {
      error = link.string() + ": " + ec.message();
      return false;
    }
  }
  return true;
}

// Top-level folders that the disc install already has loose (sound/, movie/)
// cannot be shadowed by a mod device without hiding the original files.
void DropFoldersPresentInGame(const fs::path& game_root, std::set<std::string>& folders) {
  for (auto it = folders.begin(); it != folders.end();) {
    std::error_code ec;
    if (fs::is_directory(game_root / "media" / *it, ec)) {
      REXLOG_WARN("Mods: files under {}/ are not supported yet (the game keeps loose files there)", *it);
      std::erase_if(mod_files, [&](const auto& entry) { return entry.first.starts_with(*it + "/"); });
      it = folders.erase(it);
    } else {
      ++it;
    }
  }
}

std::unique_ptr<rex::filesystem::HostPathDevice> MakeDevice(const std::string& mount, const fs::path& host) {
  auto device = std::make_unique<rex::filesystem::HostPathDevice>(mount, host, true);
  if (!device->Initialize()) return nullptr;
  return device;
}

// Each mod folder is mounted inside the game device; the VFS picks the longest
// matching mount path (patches/rexglue-vfs-longest-mount.patch), so the game
// device keeps serving everything else and its open files stay valid.
bool MountFolders(rex::filesystem::VirtualFileSystem* vfs, const fs::path& merged,
                  const std::set<std::string>& folders) {
  bool ok = true;
  for (const auto& folder : folders) {
    auto device = MakeDevice(std::string(kGameMount) + "\\media\\" + folder, merged / folder);
    if (device) {
      vfs->RegisterDevice(std::move(device));
    } else {
      REXLOG_ERROR("Mods: cannot mount {}", (merged / folder).string());
      ok = false;
    }
  }
  return ok;
}

void TraceName(const std::string& key, bool modded) {
  static std::mutex mutex;
  static std::set<std::string> seen;
  std::lock_guard lock(mutex);
  if (seen.insert(key).second) REXLOG_INFO("Mods: lookup {}{}", key, modded ? " (mod)" : "");
}

const ModFile* FindGuestName(const uint8_t* base, uint32_t guest_name) {
  const bool trace = REXCVAR_GET(mgr_mods_trace);
  if ((mod_files.empty() && !trace) || guest_name == 0) return nullptr;
  const char* name = reinterpret_cast<const char*>(base + guest_name);
  const std::string key = mgr_mods::GuestNameKey(std::string_view(name, strnlen(name, kMaxGuestName)));
  const auto it = mod_files.find(key);
  const ModFile* file = it == mod_files.end() ? nullptr : &it->second;
  if (trace) TraceName(key, file != nullptr);
  return file;
}

}  // namespace

namespace {
fs::path g_mods_root;
}

fs::path MgrModsRoot() { return g_mods_root; }

void MgrModsSetup(rex::filesystem::VirtualFileSystem* vfs, const fs::path& game_root, const fs::path& mods_root) {
  mod_files.clear();
  g_mods_root = mods_root;
  std::error_code ec;
  if (!REXCVAR_GET(mgr_mods_enabled) || !vfs || mods_root.empty() || !fs::is_directory(mods_root, ec)) return;
  std::vector<fs::path> mods;
  auto disabled = DisabledMods();
  for (const auto& name : SplitNames(mgr_mods::ReadDisabledFile(mods_root))) disabled.insert(name);
  for (const auto& entry : fs::directory_iterator(mods_root, ec)) {
    const std::string name = entry.path().filename().string();
    if (!entry.is_directory() || name.starts_with('.')) continue;
    if (disabled.contains(name)) REXLOG_INFO("Mods: {} disabled", name);
    else mods.push_back(entry.path());
  }
  std::sort(mods.begin(), mods.end());
  for (const auto& mod : mods) ScanMod(mod);

  std::set<std::string> folders;
  for (const auto& [archive, file] : mod_files) folders.insert(archive.substr(0, archive.find('/')));
  DropFoldersPresentInGame(game_root, folders);
  if (mod_files.empty()) return;

  const fs::path merged = mods_root / kMergedDir;
  std::string error;
  if (!BuildMergedTree(merged, error) || !MountFolders(vfs, merged, folders)) {
    REXLOG_ERROR("Mods: setup failed ({}); playing without mods", error.empty() ? "mount" : error);
    mod_files.clear();
    return;
  }
  for (const auto& [archive, file] : mod_files) REXLOG_INFO("Mods: {} <- {}", archive, file.mod);
  REXLOG_INFO("Mods: {} file(s) from {} mod(s)", mod_files.size(), mods.size());
}

#ifdef Game_FileFindMount
REX_EXTERN(MGR_IMP(Game_FileFindMount));
REX_EXTERN(MGR_IMP(Game_FileSize));

// r3 = file name; returns the mount entry to read it from.
extern "C" REX_FUNC(Game_FileFindMount) {
  if (FindGuestName(base, ctx.r3.u32)) {
    ctx.r3.u64 = mgr::game::kFileDefaultMount;
    return;
  }
  MGR_IMP(Game_FileFindMount)(ctx, base);
}

// r3 = file name; returns its size in bytes.
extern "C" REX_FUNC(Game_FileSize) {
  if (const ModFile* file = FindGuestName(base, ctx.r3.u32)) {
    ctx.r3.u64 = uint32_t(file->size);
    return;
  }
  MGR_IMP(Game_FileSize)(ctx, base);
}
#endif
