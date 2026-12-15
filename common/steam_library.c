// The game's folder in any Steam library: Steam lists its libraries in steamapps/libraryfolders.vdf ("path" keys,
// one per library, the default library first); a game lives in <library>/steamapps/common/<install folder>.
#include "steam_library.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum { MAX_VDF_SIZE = 1024 * 1024 };

static int is_directory(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// The next quoted string at or after *cursor (VDF escapes \" and \\), copied into out; 0 at the end of the text
static int next_quoted(const char **cursor, char *out, size_t size) {
    const char *at = strchr(*cursor, '"');
    if (!at)
        return 0;
    size_t length = 0;
    for (at++; *at && *at != '"'; at++) {
        if (*at == '\\' && (at[1] == '"' || at[1] == '\\'))
            at++;
        if (length + 1 < size)
            out[length++] = *at;
    }
    out[length] = 0;
    *cursor = *at ? at + 1 : at;
    return 1;
}

int steam_library_find_game(const char *vdf_text, const char *install_folder, char *out, size_t size) {
    const char *cursor = vdf_text;
    char token[1024];
    while (next_quoted(&cursor, token, sizeof token)) {
        if (strcmp(token, "path") != 0)
            continue;
        char library[1024];
        if (!next_quoted(&cursor, library, sizeof library))
            return 0;
        char game[2200];
        snprintf(game, sizeof game, "%s/steamapps/common/%s", library, install_folder);
        if (is_directory(game)) {
            snprintf(out, size, "%s", game);
            return 1;
        }
    }
    return 0;
}

int steam_library_find_game_from(const char *steam_dir, const char *install_folder, char *out, size_t size) {
    char path[1200];
    snprintf(path, sizeof path, "%s/steamapps/libraryfolders.vdf", steam_dir);
    FILE *file = fopen(path, "rb");
    if (!file)
        return 0;
    char *text = malloc(MAX_VDF_SIZE + 1);
    size_t length = text ? fread(text, 1, MAX_VDF_SIZE, file) : 0;
    fclose(file);
    if (!text)
        return 0;
    text[length] = 0;
    int found = steam_library_find_game(text, install_folder, out, size);
    free(text);
    return found;
}
