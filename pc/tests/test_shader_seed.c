// src/shader_seed.c against a small DAT archive built here: shaders written once with the runtime's names, non-shader
// entries skipped, existing files kept, missing archives reported.
#include "shader_seed.h"
#include <dirent.h>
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

// vs_3_0: a 2-word comment, one 1-operand instruction, end
static const uint32_t VERTEX_SHADER[] = { 0xFFFE0300, 0x0002FFFE, 0x11111111, 0x22222222, 0x01000001,
                                          0x0F0F0F0F, 0x0000FFFF, 0xDEADBEEF /* padding after the end token */ };
// ps_2_0: no instructions
static const uint32_t PIXEL_SHADER[] = { 0xFFFF0200, 0x0000FFFF };
static const uint32_t NOT_A_SHADER[] = { 0x12345678, 0x0000FFFF };

static void put_u32(uint8_t *at, uint32_t value) {
    for (int i = 0; i < 4; i++)
        at[i] = (uint8_t)(value >> (8 * i));
}

// A DAT archive of three entries (layout as tools/extract_shaders.py reads it)
static size_t build_archive(uint8_t *out) {
    const void *entries[] = { VERTEX_SHADER, PIXEL_SHADER, NOT_A_SHADER };
    const uint32_t sizes[] = { sizeof VERTEX_SHADER, sizeof PIXEL_SHADER, sizeof NOT_A_SHADER };
    enum { COUNT = 3, OFFSETS = 24, EXTENSIONS = OFFSETS + 4 * COUNT, NAMES = EXTENSIONS + 4 * COUNT, NAME_LENGTH = 8 };
    const uint32_t size_table = NAMES + 4 + NAME_LENGTH * COUNT;
    uint32_t data_at = size_table + 4 * COUNT;
    memset(out, 0, 1024);
    memcpy(out, "DAT\0", 4);
    put_u32(out + 4, COUNT);
    put_u32(out + 8, OFFSETS);
    put_u32(out + 12, EXTENSIONS);
    put_u32(out + 16, NAMES);
    put_u32(out + 20, size_table);
    put_u32(out + NAMES, NAME_LENGTH);
    for (int i = 0; i < COUNT; i++) {
        put_u32(out + OFFSETS + 4 * i, data_at);
        put_u32(out + size_table + 4 * i, sizes[i]);
        memcpy(out + data_at, entries[i], sizes[i]);
        data_at += sizes[i];
    }
    return data_at;
}

static int count_files(const char *folder) {
    DIR *dir = opendir(folder);
    int count = 0;
    struct dirent *entry;
    while (dir && (entry = readdir(dir)))
        count += entry->d_name[0] != '.';
    if (dir)
        closedir(dir);
    return count;
}

static void write_file(const char *path, const uint8_t *data, size_t size) {
    FILE *file = fopen(path, "wb");
    fwrite(data, 1, size, file);
    fclose(file);
}

int main(void) {
    char root[] = "/tmp/shader_seed_test_XXXXXX";
    if (!mkdtemp(root))
        return 1;
    char game_data[256], data_dir[256], shaders[300], path[400];
    snprintf(game_data, sizeof game_data, "%s/GameData", root);
    snprintf(data_dir, sizeof data_dir, "%s/data", root);
    snprintf(shaders, sizeof shaders, "%s/shaders", data_dir);
    mkdir(game_data, 0755);
    mkdir(data_dir, 0755);

    // bytecode length: up to and including the end token, comments skipped, non-shaders rejected
    CHECK(shader_seed_bytecode_length((const uint8_t *)VERTEX_SHADER, sizeof VERTEX_SHADER) == 7 * 4);
    CHECK(shader_seed_bytecode_length((const uint8_t *)PIXEL_SHADER, sizeof PIXEL_SHADER) == 2 * 4);
    CHECK(shader_seed_bytecode_length((const uint8_t *)NOT_A_SHADER, sizeof NOT_A_SHADER) == 0);
    CHECK(shader_seed_bytecode_length((const uint8_t *)VERTEX_SHADER, 6) == 0);   // not whole words
    // FNV-1a 32 reference value ("a")
    CHECK(shader_seed_hash((const uint8_t *)"a", 1) == 0xE40C292Cu);

    uint8_t archive[1024];
    size_t size = build_archive(archive);
    snprintf(path, sizeof path, "%s/shader.dat", game_data);
    write_file(path, archive, size);

    // shader2.dat and shadereff.dat are missing: reported, but shader.dat's two shaders are written
    CHECK(shader_seed(game_data, data_dir) == -1);
    CHECK(count_files(shaders) == 2);
    snprintf(path, sizeof path, "%s/vs_%08x.bin", shaders, shader_seed_hash((const uint8_t *)VERTEX_SHADER, 7 * 4));
    struct stat st;
    CHECK(stat(path, &st) == 0 && st.st_size == 7 * 4);

    // all three archives present: nothing new to write the second time
    snprintf(path, sizeof path, "%s/shader2.dat", game_data);
    write_file(path, archive, size);
    snprintf(path, sizeof path, "%s/shadereff.dat", game_data);
    write_file(path, archive, size);
    CHECK(shader_seed(game_data, data_dir) == 0);
    CHECK(count_files(shaders) == 2);

    // not an archive
    write_file(path, (const uint8_t *)"nope", 4);
    CHECK(shader_seed(game_data, data_dir) == -1);

    char command[400];
    snprintf(command, sizeof command, "rm -rf '%s'", root);
    if (system(command))
        fprintf(stderr, "could not remove %s\n", root);
    if (failures)
        return 1;
    printf("test_shader_seed: ok\n");
    return 0;
}
