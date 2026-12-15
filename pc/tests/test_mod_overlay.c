// src/mod_overlay.c and src/mod_tree.c: lookup in any case and separator, first mod in name order wins, .disabled and dot names skipped
#include "mod_overlay.h"
#include "mod_tree.h"
#include <limits.h>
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

static char root[] = "/tmp/mod_overlay_test_XXXXXX";

static void make_file(const char *relative) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", root, relative);
    for (char *p = path + strlen(root) + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            mkdir(path, 0755);
            *p = '/';
        }
    FILE *file = fopen(path, "w");
    if (file)
        fclose(file);
}

static int ends_with(const char *text, const char *end) {
    if (!text)
        return 0;
    size_t a = strlen(text), b = strlen(end);
    return a >= b && !strcmp(text + a - b, end);
}

int main(void) {
    if (!mkdtemp(root))
        return 1;
    CHECK(mod_overlay_load(root) == NULL);   // empty: nothing to do
    make_file("b_mod/pl/pl1010.dat");
    make_file("a_mod/pl/PL1010.dat");
    make_file("a_mod/ui/ui_core.dtt");
    make_file("c_off/pl/pl1020.dat");
    make_file(".hidden/pl/pl1030.dat");
    make_file("b_mod/.DS_Store");
    make_file(".disabled");
    FILE *disabled = fopen(strcat(strcpy((char[1024]){ 0 }, root), "/.disabled"), "w");
    fputs(" other , c_off\n", disabled);
    fclose(disabled);

    ModOverlay *overlay = mod_overlay_load(root);
    CHECK(overlay != NULL);
    CHECK(mod_overlay_count(overlay) == 2);
    CHECK(ends_with(mod_overlay_find(overlay, "pl/pl1010.dat"), "a_mod/pl/PL1010.dat"));   // first in name order
    CHECK(ends_with(mod_overlay_find(overlay, "PL\\PL1010.DAT"), "a_mod/pl/PL1010.dat"));
    CHECK(ends_with(mod_overlay_find(overlay, "./ui//ui_core.dtt"), "a_mod/ui/ui_core.dtt"));
    CHECK(mod_overlay_find(overlay, "pl/pl1020.dat") == NULL);   // turned off
    CHECK(mod_overlay_find(overlay, "pl/pl1030.dat") == NULL);   // hidden folder
    CHECK(mod_overlay_find(overlay, "pl/pl9999.dat") == NULL);
    CHECK(mod_overlay_find(NULL, "pl/pl1010.dat") == NULL);

    // merged tree: GameData entries linked, a mod file over the game's, a linked folder opened up for a mod file
    make_file("game/data000.cpk");
    make_file("game/ui/ui_core.dtt");
    make_file("game/ui/ui_other.dtt");
    char game[1024], tree[1024], resolved[PATH_MAX], path[1100];
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(tree, sizeof tree, "%s/.merged", root);
    CHECK(mod_tree_build(overlay, game, tree) == 0);
    CHECK(mod_tree_build(overlay, game, tree) == 0);   // again over the old tree
    snprintf(path, sizeof path, "%s/data000.cpk", tree);
    CHECK(realpath(path, resolved) && ends_with(resolved, "game/data000.cpk"));
    snprintf(path, sizeof path, "%s/ui/ui_core.dtt", tree);
    CHECK(realpath(path, resolved) && ends_with(resolved, "a_mod/ui/ui_core.dtt"));
    snprintf(path, sizeof path, "%s/ui/ui_other.dtt", tree);
    CHECK(realpath(path, resolved) && ends_with(resolved, "game/ui/ui_other.dtt"));
    snprintf(path, sizeof path, "%s/pl/PL1010.dat", tree);
    CHECK(realpath(path, resolved) && ends_with(resolved, "a_mod/pl/PL1010.dat"));
    snprintf(path, sizeof path, "%s/ui/ui_core.dtt", game);
    struct stat info;
    CHECK(lstat(path, &info) == 0 && S_ISREG(info.st_mode));   // the game's own file is untouched
    mod_overlay_free(overlay);
    CHECK(mod_overlay_load("/nonexistent/mods") == NULL);

    char command[1100];
    snprintf(command, sizeof command, "rm -rf '%s'", root);
    system(command);
    if (failures)
        return 1;
    printf("test_mod_overlay: ok\n");
    return 0;
}
