// The Steam PC version, run by its own executable in this app (Contents/MacOS/MGRPC, built from pc/). Setup records
// the player's choice in <data root>/game-engine; at launch the app hands over to MGRPC when it says "pc" (Option held
// opens setup instead, where the Xbox 360 game can be chosen again).
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace mgr_pc {

enum class GameCheck {
  kOk,
  kNotFound,      // no Steam library has the game
  kWrongRelease,  // the exe isn't the release MGRPC was translated from
};

bool IsChosen(const std::filesystem::path& data_root);
// Writes or removes the choice; false if it couldn't be written.
bool SetChosen(const std::filesystem::path& data_root, bool chosen);

// The game's folder in the player's Steam libraries, if installed.
std::optional<std::filesystem::path> FindSteamGame(const std::filesystem::path& home);
GameCheck CheckGame(const std::optional<std::filesystem::path>& folder);
std::string Describe(GameCheck check);

// MGRPC beside this app's executable; empty if this build has none.
std::optional<std::filesystem::path> Binary();
// Replaces this process with MGRPC (same arguments); returns only if that failed.
void Launch();

}  // namespace mgr_pc
