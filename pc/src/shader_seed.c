// First launch without prebuilt shaders: write every D3D9 shader in the game's shader archives (GameData/shader.dat,
// shader2.dat, shadereff.dat) into <data dir>/shaders as {vs,ps}_<hash>.bin, the runtime's dump format. The runtime
// converts and compiles that folder in the background at startup (mtl_render.m preload_main), so the game doesn't
// wait on shaders it meets for the first time. Same logic as tools/extract_shaders.py (used for the offline build).
#include "shader_seed.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const ARCHIVES[] = { "shader.dat", "shader2.dat", "shadereff.dat" };
enum {
    DAT_HEADER_SIZE = 24,
    END_TOKEN = 0x0000FFFF,
    VERTEX_VERSION = 0xFFFE,
    PIXEL_VERSION = 0xFFFF,
    COMMENT_OPCODE = 0xFFFE,
    MIN_SHADER_MODEL = 2,
    MAX_ARCHIVE_SIZE = 64 * 1024 * 1024,
};
static const uint32_t FNV_OFFSET = 2166136261u;
static const uint32_t FNV_PRIME = 16777619u;

static uint32_t read_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

uint32_t shader_seed_hash(const uint8_t *bytes, size_t length) {
    uint32_t value = FNV_OFFSET;
    for (size_t i = 0; i < length; i++)
        value = (value ^ bytes[i]) * FNV_PRIME;
    return value;
}

size_t shader_seed_bytecode_length(const uint8_t *blob, size_t size) {
    if (size < 8 || size % 4)
        return 0;
    size_t count = size / 4;
    uint32_t version = read_u32(blob);
    if ((version >> 16 != VERTEX_VERSION && version >> 16 != PIXEL_VERSION) || (version >> 8 & 0xFF) < MIN_SHADER_MODEL)
        return 0;
    size_t index = 1;
    while (index < count) {
        uint32_t token = read_u32(blob + 4 * index);
        if (token == END_TOKEN)
            return 4 * (index + 1);
        if ((token & 0xFFFF) == COMMENT_OPCODE)
            index += 1 + (token >> 16);   // a comment: its length in the high word
        else
            index += 1 + (token >> 24 & 0x0F);   // an instruction: its length in bits 24-27
    }
    return 0;
}

static int write_shader(const char *folder, const uint8_t *tokens, size_t length, int *written) {
    const char *stage = read_u32(tokens) >> 16 == VERTEX_VERSION ? "vs" : "ps";
    char path[1400];
    snprintf(path, sizeof path, "%s/%s_%08x.bin", folder, stage, shader_seed_hash(tokens, length));
    if (!access(path, F_OK))
        return 0;
    char temporary[1450];
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    FILE *file = fopen(temporary, "wb");
    if (!file)
        return -1;
    int ok = fwrite(tokens, 1, length, file) == length;
    ok = !fclose(file) && ok;
    if (!ok || rename(temporary, path)) {
        unlink(temporary);
        return -1;
    }
    (*written)++;
    return 0;
}

// The entries of one PlatinumGames DAT archive: header "DAT\0", count, then offsets of the offset, extension, name
// and size tables; names are fixed-length records after a 4-byte length.
static int seed_archive(const uint8_t *data, size_t size, const char *folder, int *written) {
    if (size < DAT_HEADER_SIZE || memcmp(data, "DAT\0", 4) != 0)
        return -1;
    uint32_t count = read_u32(data + 4), offsets = read_u32(data + 8), sizes = read_u32(data + 20);
    if ((uint64_t)offsets + 4ull * count > size || (uint64_t)sizes + 4ull * count > size)
        return -1;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t offset = read_u32(data + offsets + (size_t)4 * i), length = read_u32(data + sizes + (size_t)4 * i);
        if ((uint64_t)offset + length > size)
            return -1;
        size_t bytecode = shader_seed_bytecode_length(data + offset, length);
        if (bytecode && write_shader(folder, data + offset, bytecode, written))
            return -1;
    }
    return 0;
}

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    uint8_t *data = NULL;
    if (!fseek(file, 0, SEEK_END)) {
        long length = ftell(file);
        if (length > 0 && length <= MAX_ARCHIVE_SIZE && !fseek(file, 0, SEEK_SET))
            data = malloc((size_t)length);
        if (data) {
            if (fread(data, 1, (size_t)length, file) == (size_t)length)
                *size = (size_t)length;
            else {
                free(data);
                data = NULL;
            }
        }
    }
    fclose(file);
    return data;
}

int shader_seed(const char *game_data_dir, const char *data_dir) {
    char folder[1100];
    snprintf(folder, sizeof folder, "%s/shaders", data_dir);
    if (mkdir(folder, 0755) && errno != EEXIST) {
        fprintf(stderr, "[shaders] can't make %s: %s\n", folder, strerror(errno));
        return -1;
    }
    int written = 0, failed = 0;
    for (size_t i = 0; i < sizeof ARCHIVES / sizeof *ARCHIVES; i++) {
        char path[1200];
        snprintf(path, sizeof path, "%s/%s", game_data_dir, ARCHIVES[i]);
        size_t size = 0;
        uint8_t *data = read_file(path, &size);
        if (!data) {
            fprintf(stderr, "[shaders] %s could not be read, skipped\n", path);
            failed++;
            continue;
        }
        if (seed_archive(data, size, folder, &written)) {
            fprintf(stderr, "[shaders] %s is not a shader archive this build knows, skipped\n", path);
            failed++;
        }
        free(data);
    }
    if (written)
        fprintf(stderr, "[shaders] %d game shaders added to %s for compiling at startup\n", written, folder);
    return failed ? -1 : written;
}
