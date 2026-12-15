// Mods folder over the game's data: <mods root>/<mod>/<path as in GameData> replaces GameData/<path>.
// The PC game prefers loose files in GameData over its CPK archives, so a redirected path is all a mod needs.
#pragma once
#include <stddef.h>

typedef struct ModOverlay ModOverlay;

// Scans every folder in mods_root (in name order; names starting with '.' and those listed in mods_root/.disabled,
// comma separated, are skipped). When two mods have the same file, the first in name order wins; the others are
// logged. Returns NULL when there is no mods folder or no file in it. Not changed after loading: safe to read from
// any thread.
ModOverlay *mod_overlay_load(const char *mods_root);
void mod_overlay_free(ModOverlay *overlay);
size_t mod_overlay_count(const ModOverlay *overlay);

// Entry index (0 to count - 1): its GameData-relative path as the mod spells it and its host file; 0 past the end.
int mod_overlay_entry(const ModOverlay *overlay, size_t index, const char **relative, const char **host);

// The host file replacing a GameData-relative path ("pl/pl1010.dat", any case, '\\' or '/'), or NULL.
const char *mod_overlay_find(const ModOverlay *overlay, const char *relative);
