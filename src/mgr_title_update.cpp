// Title update 4 install: hard-link game tree + files extracted from the package.
#include "mgr_title_update.h"

#include "mgr_bundle_paths.h"
#include "mgr_safe_files.h"

#include <rex/filesystem.h>
#include <rex/filesystem/devices/stfs_container_device.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>

#include <fstream>
#include <system_error>
#include <vector>

namespace mgr_install {
namespace {

namespace fs = std::filesystem;
namespace rfs = rex::filesystem;

constexpr size_t kCopyChunk = 1 << 20;
constexpr const char* kPartialSuffix = ".partial";

InstallResult Fail(const std::string& message) { return {false, false, message}; }

// Mirrors game/ into dest with hard links, so the TU4 root costs no disk space.
bool LinkTree(const fs::path& source, const fs::path& dest, std::string& error) {
  std::error_code ec;
  fs::create_directories(dest, ec);
  if (ec) {
    error = "Could not create " + dest.string() + ": " + ec.message();
    return false;
  }
  for (auto it = fs::recursive_directory_iterator(source, ec);!ec && it != fs::end(it); it.increment(ec)) {
    const fs::path target = dest / fs::relative(it->path(), source, ec);
    if (ec) break;
    if (it->is_directory(ec)) {
      fs::create_directories(target, ec);
    } else if (it->is_regular_file(ec)) {
      fs::create_hard_link(it->path(), target, ec);
      // game/ on another volume than the TU4 tree: links cannot cross, so copy.
      if (ec == std::errc::cross_device_link) {
        ec.clear();
        fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec);
      }
    }
    if (ec) {
      error = "Could not link " + it->path().string() + ": " + ec.message();
      return false;
    }
  }
  if (ec) error = "Could not read the installed game: " + ec.message();
  return !ec;
}

bool CopyOut(rfs::Entry* entry, const fs::path& target, std::string& error) {
  rfs::File* file = nullptr;
  if (entry->Open(rfs::FileAccess::kGenericRead, &file) != 0 || !file) {
    error = "Could not open " + entry->path() + " in the title update";
    return false;
  }
  // The tree is hard links into game/ (LinkTree): drop the link first, so a
  // stray game/default.xexp is not overwritten through it.
  std::error_code ec;
  fs::remove(target, ec);
  std::ofstream out(target, std::ios::binary);
  std::vector<uint8_t> buffer(kCopyChunk);
  bool ok = bool(out);
  for (size_t offset = 0; ok && offset < entry->size(); offset += buffer.size()) {
    const size_t want = std::min(buffer.size(), entry->size() - offset);
    size_t read = 0;
    ok = file->ReadSync(std::span(buffer.data(), want), offset, &read) == 0 && read == want;
    if (ok) out.write(reinterpret_cast<const char*>(buffer.data()), std::streamsize(read));
    ok = ok && bool(out);
  }
  file->Destroy();
  // A full disk can fail only when the last block is flushed.
  out.close();
  ok = ok && !out.fail();
  if (!ok) error = "Could not extract " + entry->path() + " from the title update";
  return ok;
}

// default.xexp goes beside default.xex; everything else under update/.
bool Extract(rfs::Entry* dir, const fs::path& game_root, const fs::path& relative, std::string& error) {
  for (const auto& child : dir->children()) {
    // Package names are untrusted: a "..", "." or a separator would write
    // outside update/ (for example over default.xex).
    const std::string& name = child->name();
    if (name.empty() || name == "." || name == ".." ||
        name.find_first_of("/\\") != std::string::npos) {
      error = "The title update package has an invalid file name.";
      return false;
    }
    const fs::path rel = relative / name;
    const bool is_dir = child->attributes() & rfs::kFileAttributeDirectory;
    const fs::path target = (rel == kTitleUpdatePatchFile) ? game_root / rel
                                                            : game_root / kTitleUpdateDataDir / rel;
    std::error_code ec;
    fs::create_directories(is_dir ? target : target.parent_path(), ec);
    if (ec) {
      error = "Could not create " + target.string() + ": " + ec.message();
      return false;
    }
    if (is_dir ? !Extract(child.get(), game_root, rel, error) : !CopyOut(child.get(), target, error))
      return false;
  }
  return true;
}

// An extracted title update: default.xexp beside default.xex, the rest under update/.
bool CopyFolder(const fs::path& folder, const fs::path& game_root, std::string& error) {
  std::error_code ec;
  fs::create_directories(game_root / kTitleUpdateDataDir, ec);
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path name = it->path().filename();
    // Only the update itself: the patch and its data folder, not whatever else
    // sits in the folder the player picked.
    if (name != kTitleUpdatePatchFile && name != "patch_data") continue;
    const fs::path target =
        name == kTitleUpdatePatchFile ? game_root / name : game_root / kTitleUpdateDataDir / name;
    // Same as CopyOut: never write through a hard link into game/.
    fs::remove(target, ec);
    fs::copy(it->path(), target, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
             ec);
    if (ec) {
      error = "Could not copy " + it->path().string() + ": " + ec.message();
      return false;
    }
  }
  if (ec) error = "Could not read the title update folder: " + ec.message();
  return !ec;
}

bool AddUpdateFiles(const fs::path& package, const fs::path& game_root, std::string& error) {
  std::error_code ec;
  if (fs::is_directory(package, ec)) return CopyFolder(package, game_root, error);
  rfs::StfsContainerDevice device("\\TU", package);
  rfs::Entry* patch = device.Initialize() ? device.ResolvePath(kTitleUpdatePatchFile) : nullptr;
  if (!patch || !patch->parent() || !Extract(patch->parent(), game_root, {}, error)) {
    if (error.empty()) error = "The title update package has no default.xexp.";
    return false;
  }
  return true;
}

}  // namespace

// Beside game/, wherever setup put it: the hard links need the same drive.
fs::path TitleUpdateGameRoot(const fs::path& data_root) {
  return mgr_bundle::ContentRoot(data_root) / kTitleUpdateGameDir;
}
fs::path TitleUpdateDataRoot(const fs::path& data_root) {
  return TitleUpdateGameRoot(data_root) / kTitleUpdateDataDir;
}

bool IsTitleUpdateInstalled(const fs::path& data_root) {
  std::error_code ec;
  const fs::path root = TitleUpdateGameRoot(data_root);
  return fs::is_regular_file(root / "default.xex", ec) && fs::is_regular_file(root / kTitleUpdatePatchFile, ec) &&
         fs::is_directory(root / kTitleUpdateDataDir, ec);
}

bool HasStrayPatchFile(const fs::path& game_root) {
  std::error_code ec;
  return fs::exists(game_root / kTitleUpdatePatchFile, ec);
}

InstallResult InstallTitleUpdate(const fs::path& package, const fs::path& data_root) {
  const TitleUpdatePackage info = CheckTitleUpdate(package);
  if (info.check != TitleUpdateCheck::kOk) return Fail(Describe(info.check));
  const fs::path game = mgr_bundle::ContentRoot(data_root) / "game";
  if (!IsInstalled(game)) return Fail("Install the game from the disc first, then add title update 4.");

  const fs::path final_root = TitleUpdateGameRoot(data_root);
  fs::path partial = final_root;
  partial += kPartialSuffix;
  std::error_code ec;
  fs::remove_all(partial, ec);
  std::string error;
  if (!LinkTree(game, partial, error)) {
    fs::remove_all(partial, ec);
    return Fail(error);
  }

  if (!AddUpdateFiles(package, partial, error)) {
    fs::remove_all(partial, ec);
    return Fail(error);
  }
  // The installed update stays until the new one is in place.
  if (!mgr_files::ReplaceDir(partial, final_root, ec)) {
    const std::string reason = ec.message();
    fs::remove_all(partial, ec);
    return Fail("Could not finish the title update install: " + reason);
  }
  return {true, false, {}};
}

InstallResult RelinkTitleUpdate(const fs::path& data_root) {
  const fs::path final_root = TitleUpdateGameRoot(data_root);
  std::error_code ec;
  if (!fs::is_regular_file(final_root / kTitleUpdatePatchFile, ec))
    return {true, false, {}};  // no title update installed: nothing to refresh
  const fs::path game = mgr_bundle::ContentRoot(data_root) / "game";
  fs::path partial = final_root;
  partial += kPartialSuffix;
  fs::remove_all(partial, ec);
  std::string error;
  // The links point at the old game/ files; rebuild them against the new
  // install and carry over the update's own files.
  const bool ok =
      LinkTree(game, partial, error) && (fs::remove(partial / kTitleUpdatePatchFile, ec), true) &&
      (fs::copy_file(final_root / kTitleUpdatePatchFile, partial / kTitleUpdatePatchFile, ec),
       !ec) &&
      (fs::copy(final_root / kTitleUpdateDataDir, partial / kTitleUpdateDataDir,
                fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec),
       !ec) &&
      mgr_files::ReplaceDir(partial, final_root, ec);
  if (!ok) {
    const std::string reason = error.empty() ? ec.message() : error;
    fs::remove_all(partial, ec);
    return Fail("Could not refresh title update 4 after the reinstall: " + reason);
  }
  return {true, false, {}};
}

InstallResult RemoveTitleUpdate(const fs::path& data_root) {
  std::error_code ec;
  fs::remove_all(TitleUpdateGameRoot(data_root), ec);
  if (ec) return Fail("Could not remove title update 4: " + ec.message());
  return {true, false, {}};
}

}  // namespace mgr_install
