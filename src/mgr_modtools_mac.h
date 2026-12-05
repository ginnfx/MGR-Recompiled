// App menu side of the optional mod tools (src/mgr_modtools.h), packaged app only.
#pragma once

#include <filesystem>

// "Convert PC Mod…": offers the mod tools download when missing, then converts
// a picked PC mod into a new folder in the mods root and shows the report.
void MgrConvertPcMod();

// A file or folder dropped on the game window: a ready mod folder is copied into
// the mods root, a PC mod is converted (offering the tools download first).
// Returns at once; dialogs open from the main queue.
void MgrInstallDroppedMod(const std::filesystem::path& input);

// "Reveal Mods Folder": shows the folder. While the mod tools are missing it
// first says once (until "Don't show this again") that PC mods need converting.
void MgrRevealModsFolder();
