// src/saves.c against a temporary folder tree: make test-saves
#include "saves.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define APP_ID 235460
#define GAME "lib/steamapps/common/MGR"
#define PREFIX_DOCS "lib/steamapps/compatdata/235460/pfx/drive_c/users/steamuser/Documents"

static void run(const char *command) {
    int status = system(command);
    if (status) {
        fprintf(stderr, "failed: %s\n", command);
        exit(1);
    }
}

static void assert_link_to(const char *link_path, const char *folder) {
    char link[PATH_MAX], expected[PATH_MAX];
    ssize_t length = readlink(link_path, link, sizeof link - 1);
    assert(length > 0);
    link[length] = 0;
    assert(realpath(folder, expected));
    assert(!strcmp(link, expected));
}

static void test_no_prefix_means_no_steam_folder(void) {
    char out[1200];
    run("mkdir -p " GAME);
    assert(!saves_steam_folder(GAME, APP_ID, out, sizeof out));
}

static void test_prefix_gives_documents_mgr(void) {
    char out[1200];
    run("mkdir -p " PREFIX_DOCS "/MGR/SaveData && echo steam > " PREFIX_DOCS "/MGR/SaveData/MGR.sav");
    assert(saves_steam_folder(GAME, APP_ID, out, sizeof out));
    assert(!strcmp(out, PREFIX_DOCS "/MGR"));
}

static void test_own_saves_kept_and_steam_save_backed_up(void) {
    run("mkdir -p data/MGR/SaveData && echo own > data/MGR/SaveData/MGR.sav");
    saves_prepare("data", GAME, APP_ID);
    assert_link_to("data/MGR", PREFIX_DOCS "/MGR");
    run("grep -q own data/MGR-own-*/SaveData/MGR.sav");
    run("grep -q steam data/save-backups/MGR-*.sav");
    saves_prepare("data", GAME, APP_ID);   // a second launch moves nothing again
    run("test $(ls -d data/MGR-own-* | wc -l) -eq 1");
}

static void test_backups_trimmed_to_ten(void) {
    for (int i = 0; i < 12; i++) {
        char command[200];
        snprintf(command, sizeof command, "touch data/save-backups/MGR-2000%02d01-000000.sav", i + 1);
        run(command);
    }
    saves_prepare("data", GAME, APP_ID);
    run("test $(ls data/save-backups | wc -l) -eq 10");
    run("test ! -e data/save-backups/MGR-20000101-000000.sav");
}

static void test_save_dir_override_and_local(void) {
    setenv("MGRPC_SAVE_DIR", "test-saves", 1);
    saves_prepare("data", GAME, APP_ID);
    assert_link_to("data/MGR", "test-saves");
    setenv("MGRPC_SAVE_DIR", "local", 1);
    saves_prepare("data", GAME, APP_ID);
    struct stat st;
    assert(lstat("data/MGR", &st) != 0);
    unsetenv("MGRPC_SAVE_DIR");
}

static void test_steam_save_never_changed(void) {
    run("grep -qx steam " PREFIX_DOCS "/MGR/SaveData/MGR.sav");
}

int main(void) {
    char folder[] = "/tmp/mgrpc-saves-XXXXXX";
    assert(mkdtemp(folder) && !chdir(folder));
    test_no_prefix_means_no_steam_folder();
    test_prefix_gives_documents_mgr();
    test_own_saves_kept_and_steam_save_backed_up();
    test_backups_trimmed_to_ten();
    test_save_dir_override_and_local();
    test_steam_save_never_changed();
    char cleanup[100];
    snprintf(cleanup, sizeof cleanup, "rm -rf %s", folder);
    run(cleanup);
    puts("saves: all tests passed");
    return 0;
}
