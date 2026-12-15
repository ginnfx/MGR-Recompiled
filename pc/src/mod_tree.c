#include "mod_tree.h"
#include "cpk_patch.h"
#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_SIZE = 1024, OPEN_FOLDERS = 16 };

static int remove_entry(const char *path, const struct stat *info, int type, struct FTW *walk) {
    (void)info;
    (void)walk;
    return type == FTW_DP ? rmdir(path) : unlink(path);   // links are removed, never followed
}

static int remove_tree(const char *path) {
    struct stat info;
    if (lstat(path, &info))
        return errno == ENOENT ? 0 : -1;
    return nftw(path, remove_entry, OPEN_FOLDERS, FTW_DEPTH | FTW_PHYS);
}

// merged/<name> -> source/<name> for every entry of source
static int link_children(const char *source, const char *merged) {
    DIR *dir = opendir(source);
    if (!dir)
        return -1;
    struct dirent *item;
    int result = 0;
    while ((item = readdir(dir))) {
        if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, ".."))
            continue;
        char from[PATH_SIZE], to[PATH_SIZE];
        snprintf(from, sizeof from, "%s/%s", source, item->d_name);
        snprintf(to, sizeof to, "%s/%s", merged, item->d_name);
        if (symlink(from, to) && errno != EEXIST)
            result = -1;
    }
    closedir(dir);
    return result;
}

// Makes merged_dir/<folder> a real folder: a link to a GameData folder becomes a folder of links to its entries.
static int open_folder(const char *merged_path) {
    struct stat info;
    if (lstat(merged_path, &info)) {
        return mkdir(merged_path, 0755);
    }
    if (S_ISDIR(info.st_mode))
        return 0;
    if (!S_ISLNK(info.st_mode))
        return -1;   // a file where the mod has a folder
    char target[PATH_SIZE];
    ssize_t length = readlink(merged_path, target, sizeof target - 1);
    if (length < 0)
        return -1;
    target[length] = 0;
    struct stat target_info;
    if (stat(target, &target_info) || !S_ISDIR(target_info.st_mode))
        return -1;
    if (unlink(merged_path) || mkdir(merged_path, 0755))
        return -1;
    return link_children(target, merged_path);
}

static int add_file(const char *merged_dir, const char *relative, const char *host) {
    char path[PATH_SIZE];
    int length = snprintf(path, sizeof path, "%s/%s", merged_dir, relative);
    if (length < 0 || length >= (int)sizeof path)
        return -1;
    for (char *p = path + strlen(merged_dir) + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = 0;
        int failed = open_folder(path);
        *p = '/';
        if (failed)
            return -1;
    }
    unlink(path);   // the game's own file, if any
    return symlink(host, path);
}

// Every CPK at the top of GameData with a replaced entry becomes a patched clone in the tree (cpk_patch.h).
static void patch_archives(const ModOverlay *overlay, const char *game_data_dir, const char *merged_dir) {
    DIR *dir = opendir(game_data_dir);
    if (!dir)
        return;
    struct dirent *item;
    while ((item = readdir(dir))) {
        size_t length = strlen(item->d_name);
        if (length < 4 || strcasecmp(item->d_name + length - 4, ".cpk"))
            continue;
        char from[PATH_SIZE], to[PATH_SIZE];
        snprintf(from, sizeof from, "%s/%s", game_data_dir, item->d_name);
        snprintf(to, sizeof to, "%s/%s", merged_dir, item->d_name);
        int replaced = cpk_patch(overlay, from, to);
        if (replaced > 0)
            fprintf(stderr, "[mods] %s: %d files replaced\n", item->d_name, replaced);
        else if (replaced < 0)
            symlink(from, to);   // the game's own archive, unchanged
    }
    closedir(dir);
}

int mod_tree_build(const ModOverlay *overlay, const char *game_data_dir, const char *merged_dir) {
    if (remove_tree(merged_dir) || mkdir(merged_dir, 0755) || link_children(game_data_dir, merged_dir)) {
        fprintf(stderr, "[mods] can't build %s from %s: %s\n", merged_dir, game_data_dir, strerror(errno));
        return -1;
    }
    const char *relative, *host;
    for (size_t i = 0; mod_overlay_entry(overlay, i, &relative, &host); i++)
        if (add_file(merged_dir, relative, host))
            fprintf(stderr, "[mods] %s not used: %s\n", relative, strerror(errno));
    patch_archives(overlay, game_data_dir, merged_dir);
    return 0;
}
