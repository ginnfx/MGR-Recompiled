// Mods folder: files in <data root>/mods/<mod>/ replace the game's CPK entries.
//
// The game's file layer resolves a name to a mount entry (Game_FileFindMount)
// and a size (Game_FileSize) before reading. For a modded name both hooks
// answer with the binder-less entry, so the game reads Game:\media\<name> from
// disk. Each top-level mod folder (ui/, pl/, ...) is mounted at that path from
// a merged tree of links (<mods>/.merged), registered ahead of the game device.
#pragma once

#include <filesystem>

namespace rex::filesystem {
class VirtualFileSystem;
}

// Scans the mods folder and mounts the merged tree. Call after the VFS exists
// and before the guest starts. Logs every redirected file and every file it
// refuses, with the reason.
void MgrModsSetup(rex::filesystem::VirtualFileSystem* vfs, const std::filesystem::path& game_root,
                  const std::filesystem::path& mods_root);

// The mods folder the loader was set up with (empty when mods are off or absent).
[[nodiscard]] std::filesystem::path MgrModsRoot();
