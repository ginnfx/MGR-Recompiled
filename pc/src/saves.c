// Where MGR's saves live, and their backups.
//
// The game writes %USERPROFILE%\Documents\MGR\SaveData\MGR.sav, which the runtime maps to <data folder>/MGR. When the
// game is in a Steam library that has a Steam Play prefix for it (NotProton, CrossOver-style Steam installs), that
// <data folder>/MGR becomes a link to the prefix's Documents/MGR: the same save as the Windows release, which Steam
// Cloud syncs. MGRPC_SAVE_DIR=<folder> links to another folder instead (test runs), MGRPC_SAVE_DIR=local keeps our own.
// Before the game starts, MGR.sav is copied to <data folder>/save-backups (the last SAVE_BACKUPS_KEPT are kept).
#include "saves.h"
#include "rt32.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SAVE_BACKUPS_KEPT 10
#define SAVE_FILE "MGR.sav"
#define STEAM_PREFIX_USER "pfx/drive_c/users/steamuser"

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// <library>/steamapps/common/<game> -> <library>/steamapps/compatdata/<app id>/pfx/.../steamuser/Documents/MGR
int saves_steam_folder(const char *game_dir, uint32_t app_id, char *out, size_t size) {
    char steamapps[1024];
    snprintf(steamapps, sizeof steamapps, "%s", game_dir);
    for (int level = 0; level < 2; level++) {   // drop "<game>" and "common"
        char *slash = strrchr(steamapps, '/');
        if (!slash)
            return 0;
        *slash = 0;
    }
    char user[1200];
    snprintf(user, sizeof user, "%s/compatdata/%u/%s", steamapps, app_id, STEAM_PREFIX_USER);
    if (!is_dir(user))
        return 0;
    snprintf(out, size, "%s/Documents/MGR", user);
    return 1;
}

static int make_dirs(const char *path) {
    char partial[1200];
    snprintf(partial, sizeof partial, "%s", path);
    for (char *cursor = partial + 1; *cursor; cursor++) {
        if (*cursor != '/')
            continue;
        *cursor = 0;
        if (mkdir(partial, 0755) && errno != EEXIST)
            return -1;
        *cursor = '/';
    }
    return mkdir(partial, 0755) && errno != EEXIST ? -1 : 0;
}

// <data>/MGR as a link to the folder. A real folder there (saves made before) is renamed, never deleted
static int link_save_folder(const char *data_dir, const char *folder) {
    char target[PATH_MAX];
    if (make_dirs(folder) || !realpath(folder, target)) {
        rt_log("[saves] could not use %s: %s", folder, strerror(errno));
        return -1;
    }
    char link_path[1200];
    snprintf(link_path, sizeof link_path, "%s/MGR", data_dir);
    char current[1200];
    ssize_t length = readlink(link_path, current, sizeof current - 1);
    if (length >= 0) {
        current[length] = 0;
        if (!strcmp(current, target))
            return 0;
        unlink(link_path);
    } else if (is_dir(link_path)) {
        char kept[1300];
        snprintf(kept, sizeof kept, "%s/MGR-own-%ld", data_dir, (long)time(NULL));
        if (rename(link_path, kept)) {
            rt_log("[saves] could not move %s aside: %s", link_path, strerror(errno));
            return -1;
        }
        rt_log("[saves] earlier saves kept in %s", kept);
    }
    if (symlink(target, link_path)) {
        rt_log("[saves] could not use %s: %s", target, strerror(errno));
        return -1;
    }
    return 0;
}

// a local folder again (MGRPC_SAVE_DIR=local): drop the link, the game makes the folder itself
static void unlink_save_folder(const char *data_dir) {
    char link_path[1200], current[1200];
    snprintf(link_path, sizeof link_path, "%s/MGR", data_dir);
    if (readlink(link_path, current, sizeof current) >= 0)
        unlink(link_path);
}

static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (!in)
        return -1;
    FILE *out = fopen(to, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    char buffer[65536];
    size_t got;
    int failed = 0;
    while ((got = fread(buffer, 1, sizeof buffer, in)) > 0)
        failed |= fwrite(buffer, 1, got, out) != got;
    failed |= ferror(in);
    fclose(in);
    failed |= fclose(out) != 0;
    return failed ? -1 : 0;
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// backups are named MGR-<YYYYmmdd-HHMMSS>.sav, so sorted names are oldest first
static void trim_backups(const char *backup_dir) {
    DIR *dir = opendir(backup_dir);
    if (!dir)
        return;
    char *names[256];
    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) && count < 256)
        if (!strncmp(entry->d_name, "MGR-", 4))
            names[count++] = strdup(entry->d_name);
    closedir(dir);
    qsort(names, (size_t)count, sizeof *names, compare_names);
    for (int i = 0; i < count; i++) {
        if (i < count - SAVE_BACKUPS_KEPT) {
            char path[1400];
            snprintf(path, sizeof path, "%s/%s", backup_dir, names[i]);
            unlink(path);
        }
        free(names[i]);
    }
}

static void back_up_save(const char *data_dir) {
    char save[1200];
    snprintf(save, sizeof save, "%s/MGR/SaveData/%s", data_dir, SAVE_FILE);
    struct stat st;
    if (stat(save, &st) || !st.st_size)
        return;
    char backup_dir[1200], backup[1300], stamp[32];
    snprintf(backup_dir, sizeof backup_dir, "%s/save-backups", data_dir);
    time_t now = time(NULL);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(backup, sizeof backup, "%s/MGR-%s.sav", backup_dir, stamp);
    if (make_dirs(backup_dir) || copy_file(save, backup)) {
        rt_log("[saves] could not back up %s: %s", save, strerror(errno));
        return;
    }
    trim_backups(backup_dir);
}

void saves_prepare(const char *data_dir, const char *game_dir, uint32_t app_id) {
    const char *chosen = getenv("MGRPC_SAVE_DIR");
    char target[1200] = "";
    if (chosen && !strcmp(chosen, "local"))
        unlink_save_folder(data_dir);
    else if (chosen && chosen[0])
        snprintf(target, sizeof target, "%s", chosen);
    else
        saves_steam_folder(game_dir, app_id, target, sizeof target);
    if (target[0] && !link_save_folder(data_dir, target))
        rt_log("[saves] saves in %s", target);
    back_up_save(data_dir);
}
