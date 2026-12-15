// Where MGR's saves live (our folder, or the Steam Play prefix shared with the Windows release) and their backups
#pragma once
#include <stddef.h>
#include <stdint.h>

// The Steam Play prefix's Documents/MGR for a game in <library>/steamapps/common/<game>; 0 when there is no prefix
int saves_steam_folder(const char *game_dir, uint32_t app_id, char *out, size_t size);

// Before the game starts: link <data_dir>/MGR to the save folder in use, back up MGR.sav
void saves_prepare(const char *data_dir, const char *game_dir, uint32_t app_id);
