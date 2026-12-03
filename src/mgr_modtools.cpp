#include "mgr_modtools.h"

#include <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>

namespace mgr_modtools {
namespace {

constexpr size_t kReadChunk = 1 << 16;
constexpr int kMaxFolderSuffix = 1000;

std::string Trimmed(std::string text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

void AppendCount(std::string& out, int count, const char* what) {
  if (count == 0) return;
  out += (out.empty() ? "" : ", ") + std::to_string(count) + " " + what;
}

}  // namespace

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
