"""EST effect files (the .est children of .eff/.eft archives): the same layout on PC and 360.

Layout, measured on 4,179 PC/360 pairs of the vanilla files (all the same size):
  0x00 "EFF\\0", u32 emitter count, u32 data-offset table (0x20), u32 directory start (0x30),
  u32 end of the directories, u32 directory entry size (16), u32 entries per emitter (23), u32 0.
  at 0x20: u32 data offset per emitter. At 0x30: one directory per emitter, each 23 entries of
  (u32 0, 4-char tag, u32 size, u32 offset into the emitter's data). The tag is a u32, so it
  reads reversed on the 360. Entry n of every directory always names the same record kind and
  size (PART, MOVE, EMIF, TEX and 19 more); the emitter data is those records back to back.
Every 4-byte word of the file is a 32-bit value except the slots in RECORD_WORDS, which hold two
16-bit values or raw bytes. RECORD_WORDS lists them per record kind (directory entry index),
derived from the pairs: every listed slot matched all samples that held data in it.
"""
import struct

from ..registry import CONVERT, Format, VerifyError
from .swapper import SchemaError, Swapper

MAGIC = b"EFF\0"
HEADER_SIZE = 0x20
DIRECTORY_ENTRY = 16
RECORD_KINDS = 23
SLOT_BYTES = 4
# Slot codes: how the four bytes of a word are reordered (index = byte taken from the other platform).
#   S 32-bit value (the default)   H two 16-bit values   R four raw bytes
#   A 16-bit value then two raw bytes   B two raw bytes then a 16-bit value
SLOT_ORDER = {"S": (3, 2, 1, 0), "H": (1, 0, 3, 2), "R": (0, 1, 2, 3), "A": (1, 0, 2, 3), "B": (0, 1, 3, 2)}
# Record size per kind (directory entry index): a kind is either absent (0) or has this size, the same
# in every vanilla file (4,179 .est and 131 .sst pairs, 5,000+ 360 files). Anything else is refused.
KNOWN_SIZES = (
    (0x40,), (0x180,), (0x30,), (0xB0,), (0, 0x60), (0, 0x60), (0, 0x60), (0, 0x50), (0, 0x20), (0, 0x1B0),
    (0,), (0, 0x60), (0,), (0,), (0, 0x20), (0, 0x20), (0, 0x50), (0, 0x50), (0, 0x50), (0, 0x50),
    (0, 0x40), (0, 0x10), (0, 0x30),
)
RECORD_WORDS = {
    0: {0x00: "H", 0x0C: "H", 0x10: "H", 0x14: "R", 0x1C: "B"},
    1: {0x78: "B", 0xE8: "H", 0x13C: "A", 0x148: "H", 0x150: "R", 0x17C: "H"},
    2: {0x00: "H", 0x04: "H", 0x08: "H", 0x0C: "R", 0x10: "R"},
    3: {0x04: "H", 0x1C: "A", 0x24: "R", 0x2C: "A", 0x50: "B"},
    8: {0x00: "H", 0x04: "H", 0x08: "H", 0x0C: "H", 0x10: "R", 0x14: "R"},
    9: {0x78: "B", 0xB8: "H", 0xE8: "H", 0x148: "H"},
    14: {0x00: "H", 0x04: "H", 0x14: "A"},
    15: {0x14: "A"},
    16: {0x00: "H", 0x04: "H", 0x08: "H", 0x10: "B"},
    17: {0x00: "H", 0x08: "H", 0x10: "B"},
    18: {0x00: "H", 0x08: "H", 0x10: "B"},
    19: {0x0C: "H", 0x10: "B", 0x3C: "H"},
    20: {0x0C: "B", 0x38: "H"},
}
# Record kind 1 (MOVE): when the byte at 0x78 is 1, the word at 0xB8 holds two 16-bit values
# instead of a 32-bit one (40 of 354 samples, all with that flag).
MOVE_KIND, MOVE_FLAG_AT, MOVE_UNION_AT = 1, 0x78, 0xB8


def _permute(s, offset, code):
    order = SLOT_ORDER[code]
    s.require(offset, SLOT_BYTES)
    s.out[offset:offset + SLOT_BYTES] = bytes(s.data[offset + i] for i in order)


def _record_slots(s, start, kind, size):
    """Swap one record: every word, with the RECORD_WORDS exceptions."""
    slots = dict(RECORD_WORDS.get(kind, {}))
    if kind == MOVE_KIND and s.u8(start + MOVE_FLAG_AT) == 1:
        slots[MOVE_UNION_AT] = "H"
    for rel in range(0, size, SLOT_BYTES):
        _permute(s, start + rel, slots.get(rel, "S"))


def swap_est(data, endian):
    """Swap an EST between byte orders (the same code converts either way)."""
    if data[:4] != MAGIC or len(data) % SLOT_BYTES or len(data) < HEADER_SIZE:
        raise SchemaError("not an EST effect file")
    s = Swapper(data, endian)
    emitters, table, directory, directories_end, entry_size, kinds = (s.u32(4 * i) for i in range(1, 7))
    if entry_size != DIRECTORY_ENTRY or kinds != RECORD_KINDS or table != HEADER_SIZE:
        raise SchemaError(f"EST header (directory entry {entry_size}, {kinds} record kinds) is not the layout "
                          "of the game's files")
    covered = [(0, directories_end)]
    for e in range(emitters):
        base = s.u32(table + 4 * e)
        covered.extend(_swap_emitter(s, directory + kinds * DIRECTORY_ENTRY * e, base))
    _swap_rest(s, covered, len(data))
    return s.result()


def _swap_emitter(s, directory, base):
    """Swap one emitter's records; returns the exact (start, end) range of each record."""
    spans = []
    for kind in range(RECORD_KINDS):
        entry = directory + DIRECTORY_ENTRY * kind
        size, offset = s.u32(entry + 8), s.u32(entry + 12)
        if size not in KNOWN_SIZES[kind]:
            raise SchemaError(f"EST record kind {kind} has size 0x{size:x}, which no game file uses")
        if size:
            _record_slots(s, base + offset, kind, size)
            spans.append((base + offset, base + offset + size))
    return spans


def _swap_rest(s, covered, length):
    """Words outside the emitters' records (header, directories): all 32-bit except the magic."""
    marks = bytearray(length)
    for start, end in covered:
        for i in range(start, min(end, length)):
            marks[i] = 1
    for offset in range(4, length, SLOT_BYTES):
        if offset < covered[0][1]:
            _permute(s, offset, "S")
        elif not marks[offset]:
            raise SchemaError(f"EST has data at 0x{offset:x} that no record covers")


def _convert(piece):
    return swap_est(piece.data, "<")


def _verify(piece, out):
    if swap_est(out, ">") != piece.data:
        raise VerifyError(f"{piece.name}: swapping the 360 file back does not give the PC file")


# .sst files inside .eff archives use the same layout (131 of 131 vanilla files are the same size).
FORMATS = (Format("est", ("est", "sst"), CONVERT, "format_layout", convert=_convert, verify=_verify),)
