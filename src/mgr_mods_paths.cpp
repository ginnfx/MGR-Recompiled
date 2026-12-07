#include "mgr_mods_paths.h"

#include "mgr_mods_report.h"
#include "mgr_safe_files.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>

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
      return "PC (little-endian) file: convert the mod with Convert PC Mod... in the app menu first";
    case FileProblem::kCodeMod:
      return "PC code mod (.asi/.dll): x86 code cannot run here and needs a port";
  }
  return "";
}

namespace {

std::string JoinList(const std::set<std::string>& names) {
  std::string out;
  for (const auto& name : names) out += (out.empty() ? "" : ",") + name;
  return out;
}

std::vector<std::string> ReportProblems(const std::filesystem::path& mod_dir) {
  std::string error;
  const auto report = ReadModconvReport(mod_dir / kModconvReportFile, &error);
  if (report) return report->problems;
  if (!error.empty()) return {std::string(kModconvReportFile) + ": " + error};
  return {};
}

constexpr size_t kHeadBytes = 8;  // enough for CheckModFile's DAT header test

FileProblem CheckHostFile(const std::filesystem::path& host, std::string_view archive_path) {
  std::vector<uint8_t> head(kHeadBytes);
  std::ifstream in(host, std::ios::binary);
  in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
  head.resize(size_t(std::max<std::streamsize>(in.gcount(), 0)));
  return CheckModFile(archive_path, head);
}

struct GameFileList {
  std::vector<std::string> files;
  size_t pc_files = 0;
};

GameFileList GameFiles(const std::filesystem::path& mod_dir) {
  GameFileList list;
  std::error_code ec;
  for (auto it = std::filesystem::recursive_directory_iterator(mod_dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    auto path = ArchivePath(std::filesystem::relative(it->path(), mod_dir, ec));
    if (!path) continue;
    if (CheckHostFile(it->path(), *path) == FileProblem::kPcContainer) ++list.pc_files;
    list.files.push_back(std::move(*path));
  }
  return list;
}

bool CanBeDisabled(std::string_view name) {
  return name.find(',') == std::string_view::npos && !name.empty() && name.front() != ' ' &&
         name.back() != ' ';
}

}  // namespace

std::set<std::string> DisabledSet(std::string_view list) {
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

bool IsDisabled(std::string_view disabled_list, std::string_view mod) {
  return DisabledSet(disabled_list).contains(std::string(mod));
}

std::string ToggleDisabled(std::string_view disabled_list, std::string_view mod) {
  auto names = DisabledSet(disabled_list);
  const std::string key(mod);
  if (!names.erase(key)) names.insert(key);
  return JoinList(names);
}

DisabledLists ToggleMod(const DisabledLists& lists, std::string_view mod) {
  const bool off = IsDisabled(lists.file, mod) || IsDisabled(lists.config, mod);
  if (!off) return {ToggleDisabled(lists.file, mod), lists.config};
  auto file = DisabledSet(lists.file);
  auto config = DisabledSet(lists.config);
  file.erase(std::string(mod));
  // The config keeps its own spelling unless this mod was in it.
  return {JoinList(file), config.erase(std::string(mod)) ? JoinList(config) : lists.config};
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
  const std::string text = std::string(list) + '\n';
  return mgr_files::WriteTextAtomically(mods_root / kDisabledFile, text, ec);
}

std::string DisplayName(std::string_view name, size_t max_chars) {
  constexpr const char* kFallback = "MOD";
  std::string shown;
  bool gap = false;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    const bool keep = std::isalnum(u) && u < 0x80;  // UTF-8 bytes have no glyph either
    if (!keep) {
      gap = !shown.empty();
      continue;
    }
    if (gap && shown.size() + 1 < max_chars) shown += ' ';
    gap = false;
    if (shown.size() >= max_chars) break;
    shown += static_cast<char>(std::toupper(u));
  }
  return shown.empty() ? kFallback : shown;
}

namespace {

constexpr std::string_view kCut = "...";
constexpr size_t kMinPart = 12;  // a shorter cut of a help part says nothing useful

// "first item. +N more <what>." or "" for an empty list.
std::string FirstOf(const std::vector<std::string>& items, const char* what) {
  if (items.empty()) return {};
  std::string text = items.front() + ".";
  if (items.size() > 1) text += " +" + std::to_string(items.size() - 1) + " more " + what + ".";
  return text;
}

std::string Shortened(const std::string& text, size_t max_chars) {
  if (text.size() <= max_chars) return text;
  if (max_chars <= kCut.size()) return text.substr(0, max_chars);
  return text.substr(0, max_chars - kCut.size()) + std::string(kCut);
}

}  // namespace

std::string ModHelpText(const ModSummary& mod, size_t max_chars) {
  const std::string tail = std::to_string(mod.files) + (mod.files == 1 ? " file. " : " files. ") +
                           (mod.enabled ? "Applies on restart." : "Off.");
  const std::string pc = mod.pc_files ? "PC files: convert it with Convert PC Mod in the app menu." : "";
  const size_t room = max_chars > tail.size() ? max_chars - tail.size() : 0;
  std::string help;
  for (const auto& part : {pc, FirstOf(mod.conflicts, "conflicts"), FirstOf(mod.problems, "problems")}) {
    if (part.empty()) continue;
    const size_t left = room - help.size();
    if (left <= kMinPart) break;
    help += Shortened(part, left - 1) + " ";
  }
  return Shortened(help + tail, max_chars);
}

std::vector<ModSummary> ListMods(const std::filesystem::path& mods_root, std::string_view disabled_list) {
  // Each mod keeps its file list through the sort: folders are not listed in
  // name order, so two parallel vectors would pair files with the wrong mod.
  struct Found {
    ModSummary mod;
    std::vector<std::string> files;
  };
  std::vector<Found> found;
  std::error_code ec;
  std::filesystem::directory_iterator it(mods_root, ec);
  for (const std::filesystem::directory_iterator end; !ec && it != end; it.increment(ec)) {
    const auto& entry = *it;
    const std::string name = entry.path().filename().string();
    std::error_code type_ec;
    if (name.empty() || name.front() == '.' || !entry.is_directory(type_ec)) continue;
    Found item;
    item.mod.name = name;
    item.mod.enabled = !IsDisabled(disabled_list, name);
    if (!CanBeDisabled(name))
      item.mod.problems.push_back(
          "Rename the folder: names with commas or edge spaces cannot be turned off");
    auto game_files = GameFiles(entry.path());
    item.files = std::move(game_files.files);
    item.mod.files = item.files.size();
    item.mod.pc_files = game_files.pc_files;
    for (auto& problem : ReportProblems(entry.path()))
      item.mod.problems.push_back(std::move(problem));
    found.push_back(std::move(item));
  }
  std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.mod.name < b.mod.name; });
  std::vector<ModSummary> mods;
  std::vector<std::vector<std::string>> files;
  for (auto& item : found) {
    mods.push_back(std::move(item.mod));
    files.push_back(std::move(item.files));
  }
  // A path two enabled mods both replace is a conflict; the later mod in name
  // order wins at load (owners are pushed in name order, so the winner is last).
  std::map<std::string, std::vector<std::string>> owners;
  for (size_t i = 0; i < mods.size(); ++i)
    if (mods[i].enabled)
      for (const auto& path : files[i]) owners[path].push_back(mods[i].name);
  for (size_t i = 0; i < mods.size(); ++i) {
    if (!mods[i].enabled) continue;
    std::set<std::string> seen;
    for (const auto& path : files[i]) {
      const auto& who = owners[path];
      if (who.size() < 2 || !seen.insert(path).second) continue;
      if (who.back() != mods[i].name) {
        mods[i].conflicts.push_back(path + ": " + who.back() + " wins");
        continue;
      }
      std::string losers;
      for (const auto& name : who)
        if (name != mods[i].name) losers += (losers.empty() ? "" : ", ") + name;
      mods[i].conflicts.push_back(path + ": wins over " + losers);
    }
  }
  return mods;
}

}  // namespace mgr_mods
