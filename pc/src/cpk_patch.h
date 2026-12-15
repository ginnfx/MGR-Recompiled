// Mods for files inside the game's CPK archives. The game never reads loose copies of CPK content, so the archive
// itself changes: an APFS clone of it (no copy of the data) gets each mod file appended, and the clone's table of
// contents points that entry at it, stored uncompressed.
#pragma once
#include "mod_overlay.h"

// Writes cpk_out as cpk_in with every entry the overlay replaces. Returns the number of replaced entries, 0 when the
// archive has none (nothing is written), -1 on failure (logged; cpk_out is removed).
int cpk_patch(const ModOverlay *overlay, const char *cpk_in, const char *cpk_out);
