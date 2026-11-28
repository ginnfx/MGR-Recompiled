/* CRILAYLA decompressor (CRI CPK entry compression), C port of
 * tools/assets/mgr_cpk.py:crilayla for speed. Built on demand by crilayla.py.
 *
 * Layout: "CRILAYLA", u32le uncompressed size, u32le header offset, compressed
 * bit stream read backwards from header offset + 0x10 - 1, then a raw 0x100-byte
 * prefix at header offset + 0x10. Output is written back to front.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const uint8_t *src;
    ptrdiff_t pos;
    uint32_t pool;
    int left;
} BitReader;

static int read_bits(BitReader *r, int count, uint32_t *value) {
    uint32_t v = 0;
    while (count > 0) {
        if (r->left == 0) {
            if (r->pos < 0) return -1;
            r->pool = r->src[r->pos--];
            r->left = 8;
        }
        int take = count < r->left ? count : r->left;
        v = (v << take) | ((r->pool >> (r->left - take)) & ((1u << take) - 1u));
        r->left -= take;
        count -= take;
    }
    *value = v;
    return 0;
}

/* Returns the number of bytes written (usize + 0x100) or a negative error. */
long crilayla_decompress(const uint8_t *src, size_t src_len, uint8_t *out, size_t out_len) {
    static const int kLevels[4] = {2, 3, 5, 8};
    if (src_len < 16 || memcmp(src, "CRILAYLA", 8) != 0) return -1;
    uint32_t usize, hoff;
    memcpy(&usize, src + 8, 4);
    memcpy(&hoff, src + 12, 4);
    if ((size_t)hoff + 0x110 > src_len || out_len < (size_t)usize + 0x100) return -2;
    memcpy(out, src + hoff + 0x10, 0x100);
    BitReader r = {src, (ptrdiff_t)hoff + 0x10 - 1, 0, 0};
    size_t oend = 0x100 + (size_t)usize - 1;
    size_t done = 0;
    while (done < usize) {
        uint32_t flag;
        if (read_bits(&r, 1, &flag)) return -3;
        if (!flag) {
            uint32_t byte;
            if (read_bits(&r, 8, &byte)) return -3;
            out[oend - done] = (uint8_t)byte;
            done++;
            continue;
        }
        uint32_t back;
        if (read_bits(&r, 13, &back)) return -3;
        size_t boff = oend - done + back + 3;
        size_t blen = 3;
        int level = 0;
        for (; level < 4; level++) {
            uint32_t t;
            if (read_bits(&r, kLevels[level], &t)) return -3;
            blen += t;
            if (t != (1u << kLevels[level]) - 1u) break;
        }
        if (level == 4) {
            uint32_t t;
            do {
                if (read_bits(&r, 8, &t)) return -3;
                blen += t;
            } while (t == 255);
        }
        if (blen > usize - done || boff > oend) return -4;
        for (size_t i = 0; i < blen; i++) {
            out[oend - done] = out[boff--];
            done++;
        }
    }
    return (long)usize + 0x100;
}
