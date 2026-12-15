#include "mgr_pc_game.h"

#include <crt_externs.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string_view>

#include <rex/filesystem.h>

extern "C" {
#include "exe_check.h"
#include "pc_release.h"
#include "steam_library.h"
}

namespace fs = std::filesystem;

namespace mgr_pc {
namespace {
constexpr std::string_view kChoiceFile = "game-engine";
constexpr std::string_view kPcChoice = "pc";
constexpr char kBinaryName[] = "MGRPC";
}  // namespace

bool IsChosen(const fs::path& data_root) {
  std::ifstream file(data_root / kChoiceFile);
  std::string word;
  return file >> word && word == kPcChoice;
}

bool SetChosen(const fs::path& data_root, bool chosen) {
  std::error_code ec;
  const auto path = data_root / kChoiceFile;
  if (!chosen) {
    fs::remove(path, ec);
    return !ec;
  }
  fs::create_directories(data_root, ec);
  std::ofstream file(path, std::ios::trunc);
  file << kPcChoice << '\n';
  return static_cast<bool>(file);
}

std::optional<fs::path> FindSteamGame(const fs::path& home) {
  const auto steam = home / "Library/Application Support/Steam";
  char folder[2048];
  if (!steam_library_find_game_from(steam.c_str(), MGR_PC_INSTALL_FOLDER, folder, sizeof folder))
    return std::nullopt;
  return fs::path(folder);
}

GameCheck CheckGame(const std::optional<fs::path>& folder) {
  if (!folder) return GameCheck::kNotFound;
  const auto exe = *folder / MGR_PC_EXE;
  std::error_code ec;
  if (!fs::is_regular_file(exe, ec)) return GameCheck::kNotFound;
  return exe_check_matches(exe.c_str(), MGR_PC_EXE_SHA256) ? GameCheck::kOk : GameCheck::kWrongRelease;
}

std::string Describe(GameCheck check) {
  switch (check) {
    case GameCheck::kOk:
      return "Steam PC version found";
    case GameCheck::kNotFound:
      return "The Steam PC version isn't installed. Install it with Steam first.";
    case GameCheck::kWrongRelease:
      return "This Steam copy is a different release. Update it in Steam or verify its files.";
  }
  return {};
}

std::optional<fs::path> Binary() {
  const auto binary = rex::filesystem::GetExecutableFolder() / kBinaryName;
  std::error_code ec;
  if (!fs::is_regular_file(binary, ec)) return std::nullopt;
  return binary;
}

void Launch() {
  const auto binary = Binary();
  if (!binary) {
    std::fprintf(stderr, "[mgr] this build has no %s; starting the Xbox 360 game\n", kBinaryName);
    return;
  }
  char** argv = *_NSGetArgv();
  argv[0] = const_cast<char*>(binary->c_str());
  execv(binary->c_str(), argv);
  std::fprintf(stderr, "[mgr] could not start %s\n", binary->c_str());
}

}  // namespace mgr_pc
