#include "mod_overlay.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum { MAX_DEPTH = 16, PATH_SIZE = 1024, DISABLED_FILE_MAX = 64 * 1024 };
static const char *const DISABLED_FILE = ".disabled";

typedef struct {
    char *key;   // normalized GameData-relative path
    char *host;   // the mod's file
    char *relative;   // GameData-relative path as the mod spells it
    const char *mod;
} Entry;

struct ModOverlay {
    Entry *entries;
    size_t count, capacity;
    char **mods;   // folder names, owned
    size_t mod_count;
};

// lowercase, '/' separators, no "./" parts or doubled separators
static void normalize(const char *path, char *out, size_t size) {
    size_t length = 0;
    for (const char *p = path; *p && length + 1 < size; p++) {
        char ch = *p == '\\' ? '/' : (char)tolower((unsigned char)*p);
        int at_part_start = length == 0 || out[length - 1] == '/';
        if (ch == '/' && at_part_start)
            continue;
        if (ch == '.' && at_part_start && (p[1] == '/' || p[1] == '\\')) {
            p++;
            continue;
        }
        out[length++] = ch;
    }
    out[length] = 0;
}

static int compare_entries(const void *a, const void *b) {
    return strcmp(((const Entry *)a)->key, ((const Entry *)b)->key);
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int add_entry(ModOverlay *overlay, const char *key, const char *host, const char *relative, const char *mod) {
    if (overlay->count == overlay->capacity) {
        size_t capacity = overlay->capacity ? overlay->capacity * 2 : 64;
        Entry *grown = realloc(overlay->entries, capacity * sizeof *grown);
        if (!grown)
            return -1;
        overlay->entries = grown;
        overlay->capacity = capacity;
    }
    Entry entry = { strdup(key), strdup(host), strdup(relative), mod };
    if (!entry.key || !entry.host || !entry.relative) {
        free(entry.key);
        free(entry.host);
        free(entry.relative);
        return -1;
    }
    overlay->entries[overlay->count++] = entry;
    return 0;
}

static void scan(ModOverlay *overlay, const char *folder, const char *relative, const char *mod, int depth) {
    if (depth > MAX_DEPTH)
        return;
    DIR *dir = opendir(folder);
    if (!dir)
        return;
    struct dirent *item;
    while ((item = readdir(dir))) {
        if (item->d_name[0] == '.')
            continue;
        char host[PATH_SIZE], child[PATH_SIZE];
        snprintf(host, sizeof host, "%s/%s", folder, item->d_name);
        snprintf(child, sizeof child, "%s%s%s", relative, relative[0] ? "/" : "", item->d_name);
        struct stat info;
        if (stat(host, &info))
            continue;
        if (S_ISDIR(info.st_mode)) {
            scan(overlay, host, child, mod, depth + 1);
        } else if (S_ISREG(info.st_mode)) {
            char key[PATH_SIZE];
            normalize(child, key, sizeof key);
            if (add_entry(overlay, key, host, child, mod))
                fprintf(stderr, "[mods] out of memory at %s\n", host);
        }
    }
    closedir(dir);
}

static char *read_disabled_list(const char *mods_root) {
    char path[PATH_SIZE];
    snprintf(path, sizeof path, "%s/%s", mods_root, DISABLED_FILE);
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    char *text = calloc(1, DISABLED_FILE_MAX + 1);
    if (text)
        fread(text, 1, DISABLED_FILE_MAX, file);
    fclose(file);
    return text;
}

static int is_disabled(const char *list, const char *mod) {
    if (!list)
        return 0;
    size_t mod_length = strlen(mod);
    for (const char *p = list; *p;) {
        while (*p == ',' || isspace((unsigned char)*p))
            p++;
        const char *end = p;
        while (*end && *end != ',')
            end++;
        const char *last = end;
        while (last > p && isspace((unsigned char)last[-1]))
            last--;
        if ((size_t)(last - p) == mod_length && !strncmp(p, mod, mod_length))
            return 1;
        p = end;
    }
    return 0;
}

static int list_mods(ModOverlay *overlay, const char *mods_root) {
    DIR *dir = opendir(mods_root);
    if (!dir)
        return -1;
    char *disabled = read_disabled_list(mods_root);
    size_t capacity = 0;
    struct dirent *item;
    while ((item = readdir(dir))) {
        char path[PATH_SIZE];
        struct stat info;
        snprintf(path, sizeof path, "%s/%s", mods_root, item->d_name);
        if (item->d_name[0] == '.' || stat(path, &info) || !S_ISDIR(info.st_mode))
            continue;
        if (is_disabled(disabled, item->d_name)) {
            fprintf(stderr, "[mods] %s is turned off\n", item->d_name);
            continue;
        }
        if (overlay->mod_count == capacity) {
            capacity = capacity ? capacity * 2 : 8;
            char **grown = realloc(overlay->mods, capacity * sizeof *grown);
            if (!grown)
                break;
            overlay->mods = grown;
        }
        overlay->mods[overlay->mod_count] = strdup(item->d_name);
        if (overlay->mods[overlay->mod_count])
            overlay->mod_count++;
    }
    closedir(dir);
    free(disabled);
    qsort(overlay->mods, overlay->mod_count, sizeof *overlay->mods, compare_names);
    return 0;
}

// sorted by key with the mods' name order kept for equal keys (mergesort is stable): keep the first of each key
static void drop_conflicts(ModOverlay *overlay) {
    mergesort(overlay->entries, overlay->count, sizeof *overlay->entries, compare_entries);
    size_t kept = 0;
    for (size_t i = 0; i < overlay->count; i++) {
        Entry *entry = &overlay->entries[i];
        if (kept && !strcmp(overlay->entries[kept - 1].key, entry->key)) {
            fprintf(stderr, "[mods] %s: %s is used, %s is not\n", entry->key, overlay->entries[kept - 1].mod,
                    entry->mod);
            free(entry->key);
            free(entry->host);
            free(entry->relative);
            continue;
        }
        overlay->entries[kept++] = *entry;
    }
    overlay->count = kept;
}

ModOverlay *mod_overlay_load(const char *mods_root) {
    ModOverlay *overlay = calloc(1, sizeof *overlay);
    if (!overlay || list_mods(overlay, mods_root)) {
        mod_overlay_free(overlay);
        return NULL;
    }
    for (size_t i = 0; i < overlay->mod_count; i++) {
        char folder[PATH_SIZE];
        snprintf(folder, sizeof folder, "%s/%s", mods_root, overlay->mods[i]);
        scan(overlay, folder, "", overlay->mods[i], 0);
    }
    drop_conflicts(overlay);
    if (!overlay->count) {
        mod_overlay_free(overlay);
        return NULL;
    }
    return overlay;
}

void mod_overlay_free(ModOverlay *overlay) {
    if (!overlay)
        return;
    for (size_t i = 0; i < overlay->count; i++) {
        free(overlay->entries[i].key);
        free(overlay->entries[i].host);
        free(overlay->entries[i].relative);
    }
    for (size_t i = 0; i < overlay->mod_count; i++)
        free(overlay->mods[i]);
    free(overlay->entries);
    free(overlay->mods);
    free(overlay);
}

size_t mod_overlay_count(const ModOverlay *overlay) {
    return overlay ? overlay->count : 0;
}

const char *mod_overlay_find(const ModOverlay *overlay, const char *relative) {
    if (!overlay)
        return NULL;
    char key[PATH_SIZE];
    normalize(relative, key, sizeof key);
    Entry probe = { key, NULL, NULL, NULL };
    const Entry *found = bsearch(&probe, overlay->entries, overlay->count, sizeof *overlay->entries, compare_entries);
    return found ? found->host : NULL;
}

int mod_overlay_entry(const ModOverlay *overlay, size_t index, const char **relative, const char **host) {
    if (!overlay || index >= overlay->count)
        return 0;
    *relative = overlay->entries[index].relative;
    *host = overlay->entries[index].host;
    return 1;
}
