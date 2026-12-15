// The game lists GameData once at startup and keeps the loose files it saw, so mod files have to appear in the
// listings: a merged tree of symbolic links holds every GameData entry with the mods' files over them.
#pragma once
#include "mod_overlay.h"

// Rebuilds merged_dir (removed first; it only ever holds links and folders) from game_data_dir and the overlay.
// 0 on success, -1 on failure (logged).
int mod_tree_build(const ModOverlay *overlay, const char *game_data_dir, const char *merged_dir);
