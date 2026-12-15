// Game shaders written for the runtime's startup compile (see shader_seed.c)
#pragma once
#include <stddef.h>
#include <stdint.h>

// Fills <data_dir>/shaders from <game_data_dir>/shader*.dat; files already there are kept. Returns how many were
// written, or -1 if an archive was missing or unreadable (the others are still written).
int shader_seed(const char *game_data_dir, const char *data_dir);

// The runtime's shader hash (sm3msl.h sm3_hash): FNV-1a 32 of the bytecode.
uint32_t shader_seed_hash(const uint8_t *bytes, size_t length);

// Bytes of SM2+ bytecode up to and including the end token, or 0 if the blob isn't SM2+ shader bytecode.
size_t shader_seed_bytecode_length(const uint8_t *blob, size_t size);
