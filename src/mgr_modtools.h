// The optional mod tools download: the PC mod converter (tools/mods) frozen with
// its own Python by scripts/package-modtools.sh. The app fetches it into
// <data root>/modtools on demand and runs it from the app menu ("Convert PC Mod…").
// No AppKit here, so it is unit tested (tests/mods_test.cpp).
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mgr_mods_report.h"

namespace mgr_modtools {

inline constexpr const char* kToolName = "mgr-modconv";
inline constexpr const char* kVersionFile = "VERSION";
// Exit codes of tools/mods/mgr_modconv.py.
inline constexpr int kExitConverted = 0;
inline constexpr int kExitSomeFailed = 1;
inline constexpr int kExitBadInput = 2;

struct Paths {
  std::filesystem::path dir;           // <data root>/modtools
  std::filesystem::path executable;    // dir/mgr-modconv/mgr-modconv
  std::filesystem::path version_file;  // dir/VERSION, written once the download is in place
};
[[nodiscard]] Paths PathsIn(const std::filesystem::path& modtools_dir);

// The download is usable: the executable exists and VERSION matches this app,
// so an app update asks for the matching tools again.
[[nodiscard]] bool IsInstalled(const Paths& paths, std::string_view app_version);

// Arguments for the converter (see tools/mods/mgr_modconv.py).
[[nodiscard]] std::vector<std::string> ConverterArgs(const std::filesystem::path& input,
                                                     const std::filesystem::path& out_dir,
                                                     const std::filesystem::path& game_media);

// A new folder under mods_root for the converted mod: the input's name without
// its extension ("HD Shadow.zip" -> "HD Shadow"), with " 2", " 3"... when taken.
// Empty when every name up to " 999" is taken.
[[nodiscard]] std::filesystem::path NewModFolder(const std::filesystem::path& mods_root,
                                                 const std::filesystem::path& input);

// Lower-case hex SHA-256 of a file, or nullopt when it cannot be read.
[[nodiscard]] std::optional<std::string> Sha256Hex(const std::filesystem::path& file);

// What a file or folder dropped on the game window is.
enum class DropKind {
  kModFolder,    // already in the loader's format: copied into the mods folder
  kConvert,      // a PC mod: goes through the converter
  kPcSave,       // MGR.sav, converted elsewhere
  kUnsupported,  // nothing the game could load
};
[[nodiscard]] DropKind ClassifyDrop(const std::filesystem::path& input);

// What to convert for something the player picked or dropped. A file, a mod folder (or a folder of
// loose game files) is itself. A folder of packs gives each .tpf, .zip and .sav inside it, a few
// levels down, sorted by path. A folder with neither is itself, so the converter can say why.
[[nodiscard]] std::vector<std::filesystem::path> ExpandPicked(const std::filesystem::path& input);

// Copies a ready mod folder to dest, which must not exist (an empty folder the
// caller made to reserve the name is fine). The copy is built beside dest under a
// hidden name unique to this call, so the loader never sees half a mod. Refuses a
// source that contains the mods folder or is too big. Links are skipped. On failure returns false
// with the reason in error.
[[nodiscard]] bool InstallModFolder(const std::filesystem::path& input,
                                    const std::filesystem::path& dest, std::string* error);

// What the app shows when a conversion ends: counts, then up to max_problems problems.
[[nodiscard]] std::string ReportSummary(const mgr_mods::ModconvReport& report, size_t max_problems);

}  // namespace mgr_modtools
