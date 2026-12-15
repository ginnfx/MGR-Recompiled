#include "cpk_patch.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/clonefile.h>
#include <sys/stat.h>
#include <unistd.h>

// CRI CPK: "CPK " header and "TOC " table, each a 16-byte chunk header and a big-endian @UTF table
enum {
    CHUNK_HEADER = 16,
    UTF_HEADER = 32,   // "@UTF", size, rows, strings, data, name offsets, columns, row length, rows
    UTF_BASE = 8,   // the offsets above count from after "@UTF" and the size
    HEADER_READ = 0x800,
    TOC_MAX = 64 << 20,
    COPY_CHUNK = 1 << 20,
    STORAGE_MASK = 0xF0,
    TYPE_MASK = 0x0F,
    STORAGE_CONSTANT = 0x30,
    STORAGE_PER_ROW = 0x50,
    TYPE_U32 = 4,
    TYPE_U64 = 6,
    TYPE_STRING = 0xA,
    DEFAULT_ALIGN = 0x800,
};

typedef struct {
    const uint8_t *data;   // the @UTF table
    size_t size;
    uint32_t rows_offset, strings_offset, data_offset;
    uint16_t columns, row_length;
    uint32_t rows;
} Utf;

static uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be64(const uint8_t *p) {
    return (uint64_t)be32(p) << 32 | be32(p + 4);
}
static void put_be32(uint8_t *p, uint32_t value) {
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(value >> (24 - 8 * i));
}
static void put_be64(uint8_t *p, uint64_t value) {
    put_be32(p, (uint32_t)(value >> 32));
    put_be32(p + 4, (uint32_t)value);
}

static int type_size(int type) {
    static const int sizes[16] = { 1, 1, 2, 2, 4, 4, 8, 8, 4, 0, 4, 8 };
    return sizes[type & TYPE_MASK];
}

static int utf_open(const uint8_t *data, size_t size, Utf *utf) {
    if (size < UTF_HEADER || memcmp(data, "@UTF", 4))
        return -1;
    *utf = (Utf){ data, size, be32(data + 8), be32(data + 12), be32(data + 16), 0, 0, 0 };
    utf->columns = (uint16_t)(data[24] << 8 | data[25]);
    utf->row_length = (uint16_t)(data[26] << 8 | data[27]);
    utf->rows = be32(data + 28);
    uint64_t rows_end = UTF_BASE + utf->rows_offset + (uint64_t)utf->rows * utf->row_length;
    return rows_end <= size && UTF_BASE + (uint64_t)utf->data_offset <= size ? 0 : -1;
}

static const char *utf_string(const Utf *utf, uint32_t offset) {
    size_t start = UTF_BASE + (size_t)utf->strings_offset + offset;
    size_t end = UTF_BASE + (size_t)utf->data_offset;
    return start < end && memchr(utf->data + start, 0, end - start) ? (const char *)utf->data + start : NULL;
}

// A column's storage and type, and where its value is: in each row (offset within the row) or the column itself.
typedef struct {
    int found, storage, type;
    size_t offset;
} Column;

static Column utf_column(const Utf *utf, const char *name) {
    size_t position = UTF_HEADER, row_offset = 0;
    for (int i = 0; i < utf->columns && position + 5 <= utf->size; i++) {
        int flags = utf->data[position];
        const char *column_name = utf_string(utf, be32(utf->data + position + 1));
        position += 5;
        Column column = { 1, flags & STORAGE_MASK, flags & TYPE_MASK, 0 };
        if (column.storage == STORAGE_CONSTANT) {
            column.offset = position;
            position += type_size(column.type);
        } else if (column.storage == STORAGE_PER_ROW) {
            column.offset = row_offset;
            row_offset += type_size(column.type);
        }
        if (column_name && !strcmp(column_name, name))
            return column;
    }
    return (Column){ 0 };
}

static uint64_t utf_number(const Utf *utf, Column column, uint32_t row) {
    const uint8_t *p = column.storage == STORAGE_PER_ROW
                           ? utf->data + UTF_BASE + utf->rows_offset + (size_t)row * utf->row_length + column.offset
                           : utf->data + column.offset;
    switch (column.type) {
    case 0:
    case 1:
        return p[0];
    case 2:
    case 3:
        return (uint64_t)(p[0] << 8 | p[1]);
    case 4:
    case 5:
        return be32(p);
    case 6:
    case 7:
        return be64(p);
    default:
        return 0;
    }
}

static const char *utf_text(const Utf *utf, Column column, uint32_t row) {
    if (column.type != TYPE_STRING)
        return NULL;
    const uint8_t *p = column.storage == STORAGE_PER_ROW
                           ? utf->data + UTF_BASE + utf->rows_offset + (size_t)row * utf->row_length + column.offset
                           : utf->data + column.offset;
    return utf_string(utf, be32(p));
}

static int read_at(int fd, void *buffer, size_t size, off_t offset) {
    return pread(fd, buffer, size, offset) == (ssize_t)size ? 0 : -1;
}

// appends the file at the end of out (aligned); its position, size in *position, *size
static int append_file(int out, const char *path, uint64_t align, uint64_t *position, uint64_t *size) {
    int in = open(path, O_RDONLY);
    if (in < 0)
        return -1;
    off_t end = lseek(out, 0, SEEK_END);
    uint64_t start = (uint64_t)(end + (off_t)align - 1) / align * align;
    static uint8_t buffer[COPY_CHUNK];
    uint64_t written = 0;
    ssize_t length;
    int failed = 0;
    while (!failed && (length = read(in, buffer, sizeof buffer)) > 0) {
        failed = pwrite(out, buffer, (size_t)length, (off_t)(start + written)) != length;
        written += (uint64_t)length;
    }
    close(in);
    *position = start;
    *size = written;
    return failed || written > UINT32_MAX ? -1 : 0;
}

typedef struct {
    Utf toc;
    uint8_t *toc_data;   // the TOC's @UTF table, patched in memory, then written back
    uint64_t toc_utf_offset, base, align;
    Column dir, name, file_size, extract_size, file_offset;
} Archive;

static int archive_open(int fd, const char *path, Archive *archive) {
    uint8_t header[HEADER_READ];
    Utf utf;
    if (read_at(fd, header, sizeof header, 0) || memcmp(header, "CPK ", 4) ||
        utf_open(header + CHUNK_HEADER, sizeof header - CHUNK_HEADER, &utf)) {
        fprintf(stderr, "[mods] %s is not a CPK archive\n", path);
        return -1;
    }
    uint64_t toc_offset = utf_number(&utf, utf_column(&utf, "TocOffset"), 0);
    uint64_t toc_size = utf_number(&utf, utf_column(&utf, "TocSize"), 0);
    uint64_t content_offset = utf_number(&utf, utf_column(&utf, "ContentOffset"), 0);
    Column align = utf_column(&utf, "Align");
    archive->align = align.found && utf_number(&utf, align, 0) ? utf_number(&utf, align, 0) : DEFAULT_ALIGN;
    archive->base = content_offset && content_offset < toc_offset ? content_offset : toc_offset;
    if (!toc_offset || toc_size <= CHUNK_HEADER || toc_size > TOC_MAX)
        return -1;
    archive->toc_utf_offset = toc_offset + CHUNK_HEADER;
    archive->toc_data = malloc(toc_size - CHUNK_HEADER);
    if (!archive->toc_data || read_at(fd, archive->toc_data, toc_size - CHUNK_HEADER, (off_t)archive->toc_utf_offset) ||
        utf_open(archive->toc_data, toc_size - CHUNK_HEADER, &archive->toc)) {
        fprintf(stderr, "[mods] %s: unreadable table of contents (encrypted?)\n", path);
        return -1;
    }
    Utf *toc = &archive->toc;
    archive->dir = utf_column(toc, "DirName");
    archive->name = utf_column(toc, "FileName");
    archive->file_size = utf_column(toc, "FileSize");
    archive->extract_size = utf_column(toc, "ExtractSize");
    archive->file_offset = utf_column(toc, "FileOffset");
    int writable = archive->file_size.storage == STORAGE_PER_ROW && archive->file_size.type == TYPE_U32 &&
                   archive->extract_size.storage == STORAGE_PER_ROW && archive->extract_size.type == TYPE_U32 &&
                   archive->file_offset.storage == STORAGE_PER_ROW && archive->file_offset.type == TYPE_U64;
    if (!archive->name.found || !writable) {
        fprintf(stderr, "[mods] %s: table of contents laid out differently, not patched\n", path);
        return -1;
    }
    return 0;
}

static uint8_t *row_field(const Archive *archive, uint32_t row, Column column) {
    return archive->toc_data + UTF_BASE + archive->toc.rows_offset + (size_t)row * archive->toc.row_length +
           column.offset;
}

static const char *replacement_for(const ModOverlay *overlay, const Archive *archive, uint32_t row) {
    const char *dir = archive->dir.found ? utf_text(&archive->toc, archive->dir, row) : NULL;
    const char *name = utf_text(&archive->toc, archive->name, row);
    if (!name)
        return NULL;
    char path[1024];
    snprintf(path, sizeof path, "%s%s%s", dir && *dir ? dir : "", dir && *dir ? "/" : "", name);
    return mod_overlay_find(overlay, path);
}

static int count_replaced(const ModOverlay *overlay, const Archive *archive) {
    int count = 0;
    for (uint32_t row = 0; row < archive->toc.rows; row++)
        count += replacement_for(overlay, archive, row) != NULL;
    return count;
}

static int patch_rows(const ModOverlay *overlay, Archive *archive, int out) {
    for (uint32_t row = 0; row < archive->toc.rows; row++) {
        const char *replacement = replacement_for(overlay, archive, row);
        if (!replacement)
            continue;
        uint64_t position, size;
        if (append_file(out, replacement, archive->align, &position, &size)) {
            fprintf(stderr, "[mods] can't add %s: %s\n", replacement, strerror(errno));
            return -1;
        }
        put_be32(row_field(archive, row, archive->file_size), (uint32_t)size);
        put_be32(row_field(archive, row, archive->extract_size), (uint32_t)size);   // stored uncompressed
        put_be64(row_field(archive, row, archive->file_offset), position - archive->base);
    }
    return pwrite(out, archive->toc_data, archive->toc.size, (off_t)archive->toc_utf_offset) ==
                   (ssize_t)archive->toc.size
               ? 0
               : -1;
}

int cpk_patch(const ModOverlay *overlay, const char *cpk_in, const char *cpk_out) {
    int in = open(cpk_in, O_RDONLY);
    if (in < 0)
        return -1;
    Archive archive = { 0 };
    int replaced = archive_open(in, cpk_in, &archive) ? -1 : count_replaced(overlay, &archive);
    close(in);
    if (replaced <= 0) {
        free(archive.toc_data);
        return replaced;
    }
    unlink(cpk_out);
    int out = -1;
    if (clonefile(cpk_in, cpk_out, 0) || (out = open(cpk_out, O_RDWR)) < 0 || patch_rows(overlay, &archive, out)) {
        fprintf(stderr, "[mods] can't write %s: %s (APFS clones need the game and this folder on one disk)\n", cpk_out,
                strerror(errno));
        if (out >= 0)
            close(out);
        unlink(cpk_out);
        free(archive.toc_data);
        return -1;
    }
    close(out);
    free(archive.toc_data);
    return replaced;
}
