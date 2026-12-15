// src/exe_check.c: SHA-256 of a known file, matching in any case, a different or missing file rejected.
#include "exe_check.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// SHA-256("abc"), FIPS 180-2 example
static const char *const ABC_SHA256 = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

int main(void) {
    char path[] = "/tmp/exe_check_test_XXXXXX";
    int descriptor = mkstemp(path);
    if (descriptor < 0)
        return 1;
    if (write(descriptor, "abc", 3) != 3)
        return 1;
    close(descriptor);

    char hex[65];
    CHECK(exe_check_sha256(path, hex, sizeof hex) == 0 && !strcmp(hex, ABC_SHA256));
    CHECK(exe_check_sha256(path, hex, 10) == -1);   // buffer too small
    CHECK(exe_check_matches(path, ABC_SHA256));
    CHECK(exe_check_matches(path, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    CHECK(!exe_check_matches(path, "00"));   // too short
    CHECK(!exe_check_matches(path, "ca7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    unlink(path);
    CHECK(!exe_check_matches(path, ABC_SHA256));   // gone
    if (failures)
        return 1;
    printf("test_exe_check: ok\n");
    return 0;
}
