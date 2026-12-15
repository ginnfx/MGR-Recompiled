// The game's executable, checked against the release this build was translated from (see exe_check.c)
#pragma once
#include <stddef.h>

// SHA-256 of the file at path as 64 lowercase hex characters in out (at least 65 bytes); 0 on success, -1 if the file
// can't be read.
int exe_check_sha256(const char *path, char *out, size_t size);

// 1 when the file at path has the expected SHA-256 (hex, any case), 0 when it differs or can't be read.
int exe_check_matches(const char *path, const char *expected_sha256);
