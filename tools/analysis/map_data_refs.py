"""Map guest data/return addresses from the disc v4 image to the TU4 image.

For each v4 address: find code that builds it (lis hi + addi/ori/load/store lo) in
a function present in the v4 -> TU4 function map, decode the same instruction
pair at the same offset in the TU4 function, and report the TU4 address when all
references agree. Code addresses (return addresses) map by function offset.

usage: map_data_refs.py v4_image tu4_image v4_to_tu4.json ADDR...
"""
import json
import struct
import sys
from bisect import bisect_right

from pe_image import IMAGE_BASE, code_range

LO_OPS = {14, 24, 32, 34, 36, 38, 40, 44, 48, 50, 52, 54}  # addi ori lwz lbz stw stb lhz sth lfs lfd stfs stfd
LIS_WINDOW = 12
MAX_REFS = 40


def word(img, a):
    return struct.unpack_from(">I", img, a - IMAGE_BASE)[0]


def signed16(v):
    return v - 0x10000 if v & 0x8000 else v


def lo_target(hi, w):
    op = w >> 26
    if op == 24:  # ori: unsigned
        return (hi << 16) | (w & 0xFFFF)
    return ((hi << 16) + signed16(w & 0xFFFF)) & 0xFFFFFFFF


def refs(img, start, end, target):
    """(lis_addr, lo_addr) pairs in [start, end) that build target."""
    hi_want = ((target + 0x8000) >> 16) & 0xFFFF
    hi_ori = target >> 16
    out = []
    for a in range(start, end, 4):
        w = word(img, a)
        if w >> 26 != 15 or (w >> 16) & 0x1F != 0:  # lis rD, imm (addis rD, 0, imm)
            continue
        imm, rd = w & 0xFFFF, (w >> 21) & 0x1F
        if imm not in (hi_want, hi_ori):
            continue
        for b in range(a + 4, min(a + 4 * LIS_WINDOW, end), 4):
            x = word(img, b)
            if x >> 26 in LO_OPS and (x >> 16) & 0x1F == rd and lo_target(imm, x) == target:
                out.append((a, b))
                break
        if len(out) >= MAX_REFS:
            break
    return out


def decode(img, lis_addr, lo_addr):
    w, x = word(img, lis_addr), word(img, lo_addr)
    if w >> 26 != 15 or x >> 26 not in LO_OPS:
        return None
    return lo_target(w & 0xFFFF, x)


def main():
    v4 = open(sys.argv[1], "rb").read()
    tu = open(sys.argv[2], "rb").read()
    fmap = {int(k, 16): int(v, 16) for k, v in json.load(open(sys.argv[3])).items()}
    starts = sorted(fmap)
    cs, ce = code_range(v4)
    for arg in sys.argv[4:]:
        target = int(arg, 16)
        if cs <= target < ce:  # code address: same offset in the mapped function
            f = starts[bisect_right(starts, target) - 1]
            print(f"{target:08X} -> {fmap[f] + target - f:08X} (code, function {f:08X} -> {fmap[f]:08X})")
            continue
        votes = {}
        for lis_a, lo_a in refs(v4, cs, ce, target):
            f = starts[bisect_right(starts, lis_a) - 1]
            t = fmap[f]
            got = decode(tu, t + lis_a - f, t + lo_a - f)
            if got is not None:
                votes[got] = votes.get(got, 0) + 1
        best = sorted(votes.items(), key=lambda kv: -kv[1])
        shown = ", ".join(f"{a:08X}x{n}" for a, n in best[:3]) or "no references"
        print(f"{target:08X} -> {shown}")


if __name__ == "__main__":
    main()
