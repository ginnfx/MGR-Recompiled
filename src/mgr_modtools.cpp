#include "mgr_modtools.h"

#include "mgr_mods_paths.h"

#include <CommonCrypto/CommonDigest.h>

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <cctype>
#include <span>
#include <cstdio>
#include <fstream>

namespace mgr_modtools {
namespace {

constexpr size_t kReadChunk = 1 << 16;
constexpr int kMaxFolderSuffix = 1000;
constexpr size_t kMaxFolderFiles = 20000;  // a mod folder is hundreds of files, not a home folder
constexpr int kMaxFolderDepth = 8;
constexpr int kPackSearchDepth = 3;  // folder of packs > a folder per pack > the pack
constexpr uintmax_t kMaxModBytes = uintmax_t{8} << 30;

std::string Trimmed(std::string text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

void AppendCount(std::string& out, int count, const char* what) {
  if (count == 0) return;
  out += (out.empty() ? "" : ", ") + std::to_string(count) + " " + what;
}

std::string LowerExtension(const std::filesystem::path& file) {
  std::string extension = file.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return extension;
}

mgr_mods::FileProblem ProblemOf(const std::filesystem::path& file, const std::string& name) {
  std::array<uint8_t, 8> head{};
  std::ifstream in(file, std::ios::binary);
  in.read(reinterpret_cast<char*>(head.data()), head.size());
  return mgr_mods::CheckModFile(name, std::span(head.data(), size_t(in.gcount())));
}

// A folder is ready when it holds game files and none of them is a PC container.
DropKind ClassifyFolder(const std::filesystem::path& folder) {
  std::error_code ec;
  bool loadable = false;
  size_t visited = 0;
  for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end;
       it.increment(ec)) {
    if (++visited > kMaxFolderFiles) return DropKind::kUnsupported;
    if (it.depth() >= kMaxFolderDepth) it.disable_recursion_pending();
    if (!it->is_regular_file(ec)) continue;
    const auto path = mgr_mods::ArchivePath(std::filesystem::relative(it->path(), folder, ec));
    if (!path) continue;
    const auto problem = ProblemOf(it->path(), *path);
    if (problem == mgr_mods::FileProblem::kPcContainer) return DropKind::kConvert;
    if (problem == mgr_mods::FileProblem::kNone &&
        (path->ends_with(".dat") || path->ends_with(".dtt")))
      loadable = true;
  }
  return loadable && !ec ? DropKind::kModFolder : DropKind::kUnsupported;
}

// True when `inner` is `outer` or lies under it (symlinks resolved).
bool ContainsPath(const std::filesystem::path& outer, const std::filesystem::path& inner) {
  std::error_code ec;
  const auto a = std::filesystem::weakly_canonical(outer, ec);
  const auto b = std::filesystem::weakly_canonical(inner, ec);
  const auto rel = b.lexically_relative(a);
  return !rel.empty() && *rel.begin() != "..";
}

bool FolderTooBig(const std::filesystem::path& folder) {
  std::error_code ec;
  uintmax_t bytes = 0;
  size_t visited = 0;
  for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end;
       it.increment(ec)) {
    if (++visited > kMaxFolderFiles * 5) return true;
    std::error_code size_ec;
    if (it->is_regular_file(size_ec)) bytes += it->file_size(size_ec);
    if (bytes > kMaxModBytes) return true;
  }
  return false;
}

}  // namespace

DropKind ClassifyDrop(const std::filesystem::path& input) {
  const auto path = input.has_filename() ? input : input.parent_path();
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec)) return ClassifyFolder(path);
  if (!std::filesystem::is_regular_file(path, ec)) return DropKind::kUnsupported;
  const std::string extension = LowerExtension(path);
  if (extension == ".sav") return DropKind::kPcSave;
  const bool convertible =
      extension == ".zip" || extension == ".tpf" || extension == ".dat" || extension == ".dtt";
  return convertible ? DropKind::kConvert : DropKind::kUnsupported;
}

std::vector<std::filesystem::path> ExpandPicked(const std::filesystem::path& input) {
  namespace fs = std::filesystem;
  const fs::path path = input.has_filename() ? input : input.parent_path();
  std::error_code ec;
  if (!fs::is_directory(path, ec) || ClassifyFolder(path) != DropKind::kUnsupported) return {path};
  std::vector<fs::path> packs;
  size_t visited = 0;
  for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
    if (++visited > kMaxFolderFiles) break;
    if (it.depth() >= kPackSearchDepth) it.disable_recursion_pending();
    if (!it->is_regular_file(ec) || it->path().filename().string().starts_with('.')) continue;
    const std::string extension = LowerExtension(it->path());
    if (extension == ".tpf" || extension == ".zip" || extension == ".sav")
      packs.push_back(it->path());
  }
  if (packs.empty()) return {path};
  std::sort(packs.begin(), packs.end());
  return packs;
}

bool InstallModFolder(const std::filesystem::path& input, const std::filesystem::path& dest,
                      std::string* error) {
  namespace fs = std::filesystem;
  const fs::path source = input.has_filename() ? input : input.parent_path();
  static std::atomic<unsigned> counter{0};
  const fs::path staging =
      dest.parent_path() / ("." + dest.filename().string() + ".new-" + std::to_string(getpid()) +
                            "-" + std::to_string(counter++));
  std::error_code ec;
  // An empty folder is a reservation made by the caller; anything else is a real mod.
  if (fs::exists(dest, ec) && !(fs::is_directory(dest, ec) && fs::is_empty(dest, ec))) {
    *error = dest.string() + " already exists.";
    return false;
  }
  if (ContainsPath(source, dest.parent_path())) {
    *error = "This folder contains the mods folder. Drop the mod's own folder instead.";
    return false;
  }
  if (FolderTooBig(source)) {
    *error = "This folder is too big for a mod. Drop the mod's own folder instead.";
    return false;
  }
  fs::remove_all(staging, ec);
  fs::create_directories(dest.parent_path(), ec);
  if (!ec)
    fs::copy(source, staging, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
  if (!ec) fs::rename(staging, dest, ec);
  if (!ec) return true;
  *error = ec.message();
  std::error_code cleanup;
  fs::remove_all(staging, cleanup);
  return false;
}

Paths PathsIn(const std::filesystem::path& modtools_dir) {
  return {modtools_dir, modtools_dir / kToolName / kToolName, modtools_dir / kVersionFile};
}

bool IsInstalled(const Paths& paths, std::string_view app_version) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(paths.executable, ec)) return false;
  std::ifstream in(paths.version_file);
  std::string version;
  std::getline(in, version);
  return in && !app_version.empty() && Trimmed(version) == app_version;
}

std::vector<std::string> ConverterArgs(const std::filesystem::path& input, const std::filesystem::path& out_dir,
                                       const std::filesystem::path& game_media) {
  return {input.string(), out_dir.string(), "--game-media", game_media.string(), "--json"};
}

std::filesystem::path NewModFolder(const std::filesystem::path& mods_root, const std::filesystem::path& input) {
  const auto trimmed = input.has_filename() ? input : input.parent_path();
  std::string name = std::filesystem::is_directory(trimmed) ? trimmed.filename().string() : trimmed.stem().string();
  if (name.empty() || name.front() == '.') name = "mod";
  auto taken = [](const std::filesystem::path& folder) {
    std::error_code ec;
    return std::filesystem::exists(folder, ec) || ec;  // unreadable counts as taken
  };
  if (!taken(mods_root / name)) return mods_root / name;
  for (int n = 2; n < kMaxFolderSuffix; ++n)
    if (auto folder = mods_root / (name + " " + std::to_string(n)); !taken(folder)) return folder;
  return {};
}

std::optional<std::string> Sha256Hex(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  CC_SHA256_CTX context;
  CC_SHA256_Init(&context);
  std::array<char, kReadChunk> chunk;
  while (in.read(chunk.data(), chunk.size()) || in.gcount() > 0)
    CC_SHA256_Update(&context, chunk.data(), static_cast<CC_LONG>(in.gcount()));
  if (in.bad()) return std::nullopt;
  std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> digest;
  CC_SHA256_Final(digest.data(), &context);
  std::string hex;
  for (const unsigned char byte : digest) {
    char pair[3];
    std::snprintf(pair, sizeof(pair), "%02x", byte);
    hex += pair;
  }
  return hex;
}

std::string ReportSummary(const mgr_mods::ModconvReport& report, size_t max_problems) {
  std::string out;
  AppendCount(out, report.converted, "converted");
  AppendCount(out, report.reused, "unchanged");
  AppendCount(out, report.partial, "partly converted");
  AppendCount(out, report.failed, "not converted");
  if (out.empty()) out = "Nothing to convert";
  const size_t shown = std::min(max_problems, report.problems.size());
  for (size_t i = 0; i < shown; ++i) out += "\n" + report.problems[i];
  if (report.problems.size() > shown)
    out += "\n+" + std::to_string(report.problems.size() - shown) + " more in modconv-report.json";
  return out;
}

}  // namespace mgr_modtools
