// src/cpk_patch.c on a small CPK built here: the replaced entry points at the appended mod file, stored uncompressed;
// the original archive is unchanged; an archive without replaced entries is not written.
#include "cpk_patch.h"
#include "mod_overlay.h"
#include <stdint.h>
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

static void be32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (24 - 8 * i));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

// One-row-per-entry @UTF table: columns (flags, name), row values as given (u32/u64/string offsets).
typedef struct {
    uint8_t data[2048];
    size_t strings_length;
    char strings[512];
} Table;

static uint32_t add_string(Table *t, const char *s) {
    uint32_t offset = (uint32_t)t->strings_length;
    strcpy(t->strings + offset, s);
    t->strings_length += strlen(s) + 1;
    return offset;
}

// columns: names, types (4 = u32, 6 = u64, 0xA = string); values[row][column] (strings as pointers)
static size_t build_utf(uint8_t *out, int columns, const char *const *names, const int *types, int rows,
                        const uint64_t *values, const char *const *texts) {
    Table t = { 0 };
    add_string(&t, "<NULL>");
    uint32_t table_name = add_string(&t, "T");
    size_t row_length = 0;
    for (int c = 0; c < columns; c++)
        row_length += types[c] == 6 ? 8 : 4;
    size_t position = 32;
    for (int c = 0; c < columns; c++) {
        t.data[position] = (uint8_t)(0x50 | types[c]);
        be32(t.data + position + 1, add_string(&t, names[c]));
        position += 5;
    }
    size_t rows_offset = position - 8;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < columns; c++) {
            uint64_t v = types[c] == 0xA ? add_string(&t, texts[r * columns + c]) : values[r * columns + c];
            if (types[c] == 6) {
                be32(t.data + position, (uint32_t)(v >> 32));
                be32(t.data + position + 4, (uint32_t)v);
                position += 8;
            } else {
                be32(t.data + position, (uint32_t)v);
                position += 4;
            }
        }
    size_t strings_offset = position - 8;
    memcpy(t.data + position, t.strings, t.strings_length);
    position += t.strings_length;
    memcpy(t.data, "@UTF", 4);
    be32(t.data + 4, (uint32_t)(position - 8));
    be32(t.data + 8, (uint32_t)rows_offset);
    be32(t.data + 12, (uint32_t)strings_offset);
    be32(t.data + 16, (uint32_t)(position - 8));
    be32(t.data + 20, table_name);
    t.data[24] = 0;
    t.data[25] = (uint8_t)columns;
    t.data[26] = (uint8_t)(row_length >> 8);
    t.data[27] = (uint8_t)row_length;
    be32(t.data + 28, (uint32_t)rows);
    memcpy(out, t.data, position);
    return position;
}

enum { TOC_AT = 0x800, CONTENT_AT = 0x1000, ALIGN = 0x800 };

// CPK with two entries, pl/pl1010.dat ("AAAA" at content+0) and ui/ui.dat ("BBBB" at content+0x800)
static void write_cpk(const char *path) {
    static uint8_t file[CONTENT_AT + 2 * ALIGN];
    memset(file, 0, sizeof file);
    const char *header_names[] = { "TocOffset", "TocSize", "ContentOffset", "Align" };
    const int header_types[] = { 6, 6, 6, 4 };
    const uint64_t header_values[] = { TOC_AT, 0x400, CONTENT_AT, ALIGN };
    memcpy(file, "CPK ", 4);
    build_utf(file + 16, 4, header_names, header_types, 1, header_values, NULL);
    const char *toc_names[] = { "DirName", "FileName", "FileSize", "ExtractSize", "FileOffset" };
    const int toc_types[] = { 0xA, 0xA, 4, 4, 6 };
    const uint64_t toc_values[] = { 0, 0, 4, 4, CONTENT_AT - TOC_AT, 0, 0, 4, 4, CONTENT_AT - TOC_AT + ALIGN };
    const char *toc_texts[] = { "pl", "pl1010.dat", 0, 0, 0, "ui", "ui.dat", 0, 0, 0 };
    memcpy(file + TOC_AT, "TOC ", 4);
    build_utf(file + TOC_AT + 16, 5, toc_names, toc_types, 2, toc_values, toc_texts);
    memcpy(file + CONTENT_AT, "AAAA", 4);
    memcpy(file + CONTENT_AT + ALIGN, "BBBB", 4);
    FILE *f = fopen(path, "wb");
    fwrite(file, 1, sizeof file, f);
    fclose(f);
}

// the entry's bytes, read through the patched TOC the way CRI does (base = TOC offset, the smaller of the two)
static int read_entry(const char *path, int row, char *out, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    uint8_t toc[0x400];
    fseek(f, TOC_AT + 16, SEEK_SET);
    fread(toc, 1, sizeof toc, f);
    uint32_t rows_offset = get32(toc + 8);
    const uint8_t *r = toc + 8 + rows_offset + row * 24;   // 4 + 4 + 4 + 4 + 8
    uint32_t file_size = get32(r + 8), extract_size = get32(r + 12);
    uint64_t offset = (uint64_t)get32(r + 16) << 32 | get32(r + 20);
    if (file_size != extract_size || file_size >= size)
        return -1;
    fseek(f, (long)(TOC_AT + offset), SEEK_SET);
    size_t got = fread(out, 1, file_size, f);
    out[got] = 0;
    fclose(f);
    return 0;
}

int main(void) {
    char root[] = "/tmp/cpk_patch_test_XXXXXX";
    if (!mkdtemp(root))
        return 1;
    char cpk[1100], out[1100], mod_dir[1100], mod_file[1200], text[64];
    snprintf(cpk, sizeof cpk, "%s/data000.cpk", root);
    snprintf(out, sizeof out, "%s/patched.cpk", root);
    snprintf(mod_dir, sizeof mod_dir, "%s/mods/m/ui", root);
    write_cpk(cpk);

    char mods[1100];
    snprintf(mods, sizeof mods, "%s/mods", root);
    mkdir(mods, 0755);
    snprintf(mod_file, sizeof mod_file, "%s/mods/m", root);
    mkdir(mod_file, 0755);
    mkdir(mod_dir, 0755);
    snprintf(mod_file, sizeof mod_file, "%s/UI.DAT", mod_dir);
    FILE *f = fopen(mod_file, "w");
    fputs("modded ui", f);
    fclose(f);

    ModOverlay *overlay = mod_overlay_load(mods);
    CHECK(cpk_patch(overlay, cpk, out) == 1);
    CHECK(read_entry(out, 1, text, sizeof text) == 0 && !strcmp(text, "modded ui"));
    CHECK(read_entry(out, 0, text, sizeof text) == 0 && !strcmp(text, "AAAA"));   // untouched entry
    CHECK(read_entry(cpk, 1, text, sizeof text) == 0 && !strcmp(text, "BBBB"));   // original archive unchanged
    mod_overlay_free(overlay);

    unlink(mod_file);
    snprintf(mod_file, sizeof mod_file, "%s/other.dat", mod_dir);
    f = fopen(mod_file, "w");
    fclose(f);
    overlay = mod_overlay_load(mods);
    unlink(out);
    CHECK(cpk_patch(overlay, cpk, out) == 0);   // nothing in this archive: not written
    CHECK(access(out, F_OK) != 0);
    CHECK(cpk_patch(overlay, mod_file, out) == -1);   // not a CPK
    mod_overlay_free(overlay);

    char command[1200];
    snprintf(command, sizeof command, "rm -rf '%s'", root);
    system(command);
    if (failures)
        return 1;
    printf("test_cpk_patch: ok\n");
    return 0;
}
