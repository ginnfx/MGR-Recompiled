// Finding an installed game in the Steam libraries (see steam_library.c)
#pragma once
#include <stddef.h>

// The first library listed in vdf_text (the text of libraryfolders.vdf) that has steamapps/common/<install_folder>:
// that folder in out, returns 1; 0 if none has it.
int steam_library_find_game(const char *vdf_text, const char *install_folder, char *out, size_t size);

// The same, reading <steam_dir>/steamapps/libraryfolders.vdf; 0 if it can't be read.
int steam_library_find_game_from(const char *steam_dir, const char *install_folder, char *out, size_t size);
