#include "mods.h"
#include "mod_overlay.h"
#include "mod_tree.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

extern char rt_game_dir[1024];
extern char rt_data_dir[1024];

static const char *const GAME_DATA_FOLDER = "GameData";
static const char *const MERGED_FOLDER = ".merged";

// set once before the game's threads start, read only after
static ModOverlay *overlay;
static int log_lookups;   // MGRPC_MODS_LOG: every GameData path the game asks for
static char game_data[1100];
static size_t game_data_length;
static char merged[1200];   // empty: GameData paths stay as they are

void mods_setup(void) {
    char root[1100];
    snprintf(root, sizeof root, "%s/mods", rt_data_dir);
    mkdir(root, 0755);   // there for the player to find
    snprintf(game_data, sizeof game_data, "%s/%s", rt_game_dir, GAME_DATA_FOLDER);
    game_data_length = strlen(game_data);
    log_lookups = getenv("MGRPC_MODS_LOG") != NULL;
    if (getenv("MGRPC_NO_MODS")) {
        fprintf(stderr, "[mods] off (MGRPC_NO_MODS)\n");
        return;
    }
    overlay = mod_overlay_load(root);
    if (!overlay)
        return;
    char tree[1200];
    snprintf(tree, sizeof tree, "%s/%s", root, MERGED_FOLDER);
    if (mod_tree_build(overlay, game_data, tree))
        return;
    snprintf(merged, sizeof merged, "%s", tree);
    fprintf(stderr, "[mods] %zu files from %s replace the game's\n", mod_overlay_count(overlay), root);
}

// runtime hook (rt32.h): GameData paths go to the merged tree when mods are on
void rt_game_redirect_path(char *path, size_t size) {
    if (!game_data_length || strncasecmp(path, game_data, game_data_length))
        return;
    const char *rest = path + game_data_length;
    if (*rest && *rest != '/')
        return;   // another folder starting with "GameData"
    if (log_lookups) {
        const char *replacement = *rest ? mod_overlay_find(overlay, rest + 1) : NULL;
        fprintf(stderr, "[mods] %s%s%s\n", *rest ? rest + 1 : ".", replacement ? " -> " : "",
                replacement ? replacement : "");
    }
    if (!merged[0])
        return;
    char redirected[1400];
    int length = snprintf(redirected, sizeof redirected, "%s%s", merged, rest);
    if (length > 0 && (size_t)length < size)
        memcpy(path, redirected, (size_t)length + 1);
}
