#include "mgr_mods_paths.h"

#include <algorithm>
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

}  // namespace mgr_mods
