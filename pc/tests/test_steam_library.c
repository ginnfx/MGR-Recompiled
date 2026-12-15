// src/steam_library.c: the game found in the second Steam library, escapes read, missing game and file handled.
#include "steam_library.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void make_dirs(const char *path) {
    char command[1200];
    snprintf(command, sizeof command, "mkdir -p '%s'", path);
    if (system(command))
        fprintf(stderr, "could not make %s\n", path);
}

int main(void) {
    char root[] = "/tmp/steam_library_test_XXXXXX";
    if (!mkdtemp(root))
        return 1;
    char steam[300], second[300], game[600], vdf_path[600], out[1200];
    snprintf(steam, sizeof steam, "%s/Steam", root);
    snprintf(second, sizeof second, "%s/Other \\\"Lib\\\"", root);   // a quote in the name, escaped in the VDF
    snprintf(game, sizeof game, "%s/Other \"Lib\"/steamapps/common/My Game", root);
    make_dirs(game);
    snprintf(vdf_path, sizeof vdf_path, "%s/steamapps", steam);
    make_dirs(vdf_path);
    snprintf(vdf_path, sizeof vdf_path, "%s/steamapps/libraryfolders.vdf", steam);

    // no libraryfolders.vdf yet
    CHECK(!steam_library_find_game_from(steam, "My Game", out, sizeof out));

    FILE *file = fopen(vdf_path, "w");
    fprintf(file,
            "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"%s\"\n\t\t\"label\"\t\t\"\"\n\t}\n"
            "\t\"1\"\n\t{\n\t\t\"path\"\t\t\"%s\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"1\"\t\t\"2\"\n\t\t}\n\t}\n}\n",
            steam, second);
    fclose(file);

    CHECK(steam_library_find_game_from(steam, "My Game", out, sizeof out));
    CHECK(!strcmp(out, game));
    CHECK(!steam_library_find_game_from(steam, "Not Installed", out, sizeof out));
    CHECK(!steam_library_find_game("\"path\"", "My Game", out, sizeof out));   // cut off after the key

    char command[400];
    snprintf(command, sizeof command, "rm -rf '%s'", root);
    if (system(command))
        fprintf(stderr, "could not remove %s\n", root);
    if (failures)
        return 1;
    printf("test_steam_library: ok\n");
    return 0;
}
