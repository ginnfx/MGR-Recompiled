// The recompiled code in this build was translated from one release of the game's executable: the image the app
// loads (data, resources, the addresses the native code relies on) has to be that release, read from the player's
// own game folder. A different exe would run with mismatched code, so the app checks its SHA-256 first.
#include "exe_check.h"
#include <CommonCrypto/CommonDigest.h>
#include <stdio.h>
#include <strings.h>

enum { READ_CHUNK = 1 << 20 };

int exe_check_sha256(const char *path, char *out, size_t size) {
    if (size < 2 * CC_SHA256_DIGEST_LENGTH + 1)
        return -1;
    FILE *file = fopen(path, "rb");
    if (!file)
        return -1;
    CC_SHA256_CTX context;
    CC_SHA256_Init(&context);
    static unsigned char buffer[READ_CHUNK];
    size_t length;
    while ((length = fread(buffer, 1, sizeof buffer, file)) > 0)
        CC_SHA256_Update(&context, buffer, (CC_LONG)length);
    int failed = ferror(file);
    fclose(file);
    if (failed)
        return -1;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(digest, &context);
    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++)
        snprintf(out + 2 * i, 3, "%02x", digest[i]);
    return 0;
}

int exe_check_matches(const char *path, const char *expected_sha256) {
    char actual[2 * CC_SHA256_DIGEST_LENGTH + 1];
    return exe_check_sha256(path, actual, sizeof actual) == 0 && strcasecmp(actual, expected_sha256) == 0;
}
