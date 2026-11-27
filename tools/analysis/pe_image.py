"""Code range of a decrypted guest image (PE headers at the image base).

Replaces the hard-coded disc v4 range so the analysis scripts also work on the
title update 4 image (private/tu/image_tu4.bin).
"""
import struct

IMAGE_BASE = 0x82000000
SECTION_HEADER_SIZE = 40
IMAGE_SCN_MEM_EXECUTE = 0x20000000


def code_range(img):
    """Return (start, end) guest addresses spanning every executable section."""
    if img[:2] != b"MZ":
        raise ValueError("image does not start with an MZ header")
    pe = struct.unpack_from("<I", img, 0x3C)[0]
    if img[pe:pe + 4] != b"PE\0\0":
        raise ValueError(f"no PE signature at 0x{pe:X}")
    count, = struct.unpack_from("<H", img, pe + 6)
    optional_size, = struct.unpack_from("<H", img, pe + 20)
    table = pe + 24 + optional_size
    spans = []
    for i in range(count):
        hdr = table + i * SECTION_HEADER_SIZE
        vsize, vaddr = struct.unpack_from("<II", img, hdr + 8)
        flags, = struct.unpack_from("<I", img, hdr + 36)
        if flags & IMAGE_SCN_MEM_EXECUTE:
            spans.append((IMAGE_BASE + vaddr, IMAGE_BASE + vaddr + vsize))
    if not spans:
        raise ValueError("no executable section")
    return min(s for s, _ in spans), max(e for _, e in spans)


if __name__ == "__main__":
    import sys
    start, end = code_range(open(sys.argv[1], "rb").read())
    print(f"0x{start:08X} 0x{end:08X}")
