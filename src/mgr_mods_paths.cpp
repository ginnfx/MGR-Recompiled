#include "mgr_mods_paths.h"

#include "mgr_mods_report.h"

#include <algorithm>
#include <fstream>
#include <set>
#include <cctype>

namespace mgr_mods {
namespace {

constexpr std::string_view kPcRoot = "gamedata/";
constexpr std::string_view kGuestMediaPrefix = "game:/media/";
constexpr uint32_t kDatMagic = 0x44415400;  // "DAT\0"
// The 360 header stores the file count big-endian; read as big-endian, a
// little-endian (PC) count shows up as a huge number (CruelerThanDAT does the same).
constexpr uint32_t kMaxPlausibleFiles = 0xFFFF;

std::string Lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
  return out;
}

bool EndsWith(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

uint32_t ReadBE32(std::span<const uint8_t> b, size_t at) {
  return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3];
}

}  // namespace

std::optional<std::string> ArchivePath(const std::filesystem::path& relative_to_mod) {
  std::string path = Lower(relative_to_mod.generic_string());
  std::replace(path.begin(), path.end(), '\\', '/');
  if (path.starts_with(kPcRoot)) path.erase(0, kPcRoot.size());
  if (path.empty() || path.find('/') == std::string::npos) return std::nullopt;
  for (size_t start = 0; start < path.size();) {
    const size_t end = std::min(path.find('/', start), path.size());
    const std::string_view part(path.data() + start, end - start);
    if (part.empty() || part == "." || part == ".." || part.front() == '.') return std::nullopt;
    start = end + 1;
  }
  return path;
}

std::string GuestNameKey(std::string_view guest_name) {
  std::string key = Lower(guest_name);
  std::replace(key.begin(), key.end(), '\\', '/');
  if (key.starts_with(kGuestMediaPrefix)) key.erase(0, kGuestMediaPrefix.size());
  while (key.starts_with('/')) key.erase(0, 1);
  return key;
}

FileProblem CheckModFile(std::string_view archive_path, std::span<const uint8_t> head) {
  if (EndsWith(archive_path, ".asi") || EndsWith(archive_path, ".dll")) return FileProblem::kCodeMod;
  const bool container = EndsWith(archive_path, ".dat") || EndsWith(archive_path, ".dtt");
  if (container && head.size() >= 8 && ReadBE32(head, 0) == kDatMagic && ReadBE32(head, 4) > kMaxPlausibleFiles)
    return FileProblem::kPcContainer;
  return FileProblem::kNone;
}

const char* Describe(FileProblem problem) {
  switch (problem) {
    case FileProblem::kNone:
      return "ok";
    case FileProblem::kPcContainer:
      return "PC (little-endian) file: convert the mod with tools/mods/mgr_modconv.py first";
    case FileProblem::kCodeMod:
      return "PC code mod (.asi/.dll): x86 code cannot run here and needs a port";
  }
  return "";
}

namespace {

std::set<std::string> SplitList(std::string_view list) {
  std::set<std::string> names;
  size_t start = 0;
  while (start <= list.size()) {
    const size_t comma = std::min(list.find(',', start), list.size());
    std::string name(list.substr(start, comma - start));
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    if (!name.empty()) names.insert(std::move(name));
    start = comma + 1;
  }
  return names;
}

std::vector<std::string> ReportProblems(const std::filesystem::path& mod_dir) {
  std::string error;
  const auto report = ReadModconvReport(mod_dir / kModconvReportFile, &error);
  if (report) return report->problems;
  if (!error.empty()) return {std::string(kModconvReportFile) + ": " + error};
  return {};
}

size_t CountGameFiles(const std::filesystem::path& mod_dir) {
  size_t count = 0;
  std::error_code ec;
  for (auto it = std::filesystem::recursive_directory_iterator(mod_dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (it->is_regular_file(ec) && ArchivePath(std::filesystem::relative(it->path(), mod_dir, ec)))
      ++count;
  }
  return count;
}

}  // namespace

bool IsDisabled(std::string_view disabled_list, std::string_view mod) {
  return SplitList(disabled_list).contains(std::string(mod));
}

std::string ToggleDisabled(std::string_view disabled_list, std::string_view mod) {
  auto names = SplitList(disabled_list);
  const std::string key(mod);
  if (!names.erase(key)) names.insert(key);
  std::string out;
  for (const auto& name : names) out += (out.empty() ? "" : ",") + name;
  return out;
}

std::string ReadDisabledFile(const std::filesystem::path& mods_root) {
  std::ifstream in(mods_root / kDisabledFile);
  std::string list;
  std::getline(in, list);
  return list;
}

bool WriteDisabledFile(const std::filesystem::path& mods_root, std::string_view list) {
  std::error_code ec;
  std::filesystem::create_directories(mods_root, ec);
  std::ofstream out(mods_root / kDisabledFile, std::ios::trunc);
  out << list << '\n';
  return static_cast<bool>(out);
}

std::vector<ModSummary> ListMods(const std::filesystem::path& mods_root, std::string_view disabled_list) {
  std::vector<ModSummary> mods;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(mods_root, ec)) {
    const std::string name = entry.path().filename().string();
    if (name.empty() || name.front() == '.' || !entry.is_directory(ec)) continue;
    ModSummary mod;
    mod.name = name;
    mod.enabled = !IsDisabled(disabled_list, name);
    mod.files = CountGameFiles(entry.path());
    mod.problems = ReportProblems(entry.path());
    mods.push_back(std::move(mod));
  }
  std::sort(mods.begin(), mods.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
  return mods;
}

}  // namespace mgr_mods
