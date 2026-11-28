"""Byte-order conversion for formats whose layout is the same on PC and 360 (only the byte order
differs). Each format lists the regions that hold 16- or 32-bit values; every other byte (strings,
u8 data, padding) is copied unchanged. A swap is its own inverse, so the same code converts either
way; the source byte order is only needed to read counts and offsets.

Layouts measured on PC/360 pairs of the vanilla files (research/progress-modconv-2026-11-28.md).
"""
import struct


class SchemaError(ValueError):
    """The file does not have the layout the schema expects."""


class Swapper:
    def __init__(self, data, endian):
        self.data = data
        self.e = endian
        self.out = bytearray(data)

    def u16(self, offset):
        self._check(offset, 2)
        return struct.unpack_from(self.e + "H", self.data, offset)[0]

    def u32(self, offset):
        self._check(offset, 4)
        return struct.unpack_from(self.e + "I", self.data, offset)[0]

    def i16(self, offset):
        self._check(offset, 2)
        return struct.unpack_from(self.e + "h", self.data, offset)[0]

    def swap(self, offset, width, count=1):
        """Reverse count values of width bytes starting at offset."""
        end = offset + width * count
        self._check(offset, width * count)
        for pos in range(offset, end, width):
            self.out[pos:pos + width] = self.data[pos:pos + width][::-1]

    def _check(self, offset, size):
        if offset < 0 or offset + size > len(self.data):
            raise SchemaError(f"field at 0x{offset:x} (+{size}) is outside the {len(self.data)}-byte file")

    def result(self):
        return bytes(self.out)


def detect_endian(data, offset, plausible):
    """Byte order in which the u32 at offset passes plausible(value)."""
    for endian in (">", "<"):
        if plausible(struct.unpack_from(endian + "I", data, offset)[0]):
            return endian
    raise SchemaError("cannot tell the byte order")


# --- SOP: "sop\0", u32 version, u32 entry count, u32 entry offsets[count]; each entry is 32-bit
# words except four raw bytes at +4 (measured on 40 vanilla pairs). --------------------------------

SOP_MAGIC = b"sop\0"
SOP_ENTRY_BYTES_AT = 4


def swap_sop(data, endian):
    if data[:4] != SOP_MAGIC or len(data) % 4:
        raise SchemaError("not a SOP file")
    s = Swapper(data, endian)
    count = s.u32(8)
    raw = {s.u32(12 + 4 * i) + SOP_ENTRY_BYTES_AT for i in range(count)}
    for offset in range(4, len(data), 4):
        if offset not in raw:
            s.swap(offset, 4)
    return s.result()


# --- MOT: animation. ----------------------------------------------------------------------------
# Header: "mot\0", u32 version, u16 flags, u16 frame count, u32 records offset, u32 record count,
# 4 raw bytes, char name[20]. Record (12 bytes): i16 bone, u8 index, u8 interpolation, u16 key
# count, u16 pad, u32 value (a float for interpolation 0, else the data offset from the record).
# Key data per interpolation: (header bytes, header value width, key layout) where the key layout
# lists the width of each field (1 = byte, 2 = u16/half, 4 = u32/float, -2 = u16 stored big-endian
# on both platforms).

MOT_MAGIC = b"mot\0"
MOT_RECORD_SIZE = 12
MOT_TERMINATOR_BONE = 0x7FFF
MOT_INTERPOLATION = {
    1: (0, 4, (4,)),
    2: (8, 4, (2,)),
    3: (4, 2, (1,)),
    4: (0, 4, (2, 2, 4, 4, 4)),
    5: (24, 4, (2, 2, 2, 2)),
    6: (12, 2, (1, 1, 1, 1)),
    7: (12, 2, (1, 1, 1, 1)),
    8: (12, 2, (-2, 1, 1, 1)),
}


def swap_mot(data, endian):
    if data[:4] != MOT_MAGIC:
        raise SchemaError("not a MOT file")
    s = Swapper(data, endian)
    s.swap(4, 4)  # version
    s.swap(8, 2, 2)  # flags, frame count
    records_off, record_count = s.u32(12), s.u32(16)
    s.swap(12, 4, 2)
    # The records are followed by an uncounted terminator record (bone 0x7fff, measured).
    for i in range(record_count + 1):
        rec = records_off + MOT_RECORD_SIZE * i
        if i == record_count and (rec + MOT_RECORD_SIZE > len(data) or s.i16(rec) != MOT_TERMINATOR_BONE):
            break
        interpolation, key_count = data[rec + 3], s.u16(rec + 4)
        value = s.u32(rec + 8)
        s.swap(rec, 2)  # bone
        s.swap(rec + 4, 2, 2)  # key count, pad
        s.swap(rec + 8, 4)  # float value or data offset
        if interpolation == 0 or key_count == 0:
            continue
        if interpolation not in MOT_INTERPOLATION:
            raise SchemaError(f"MOT interpolation type {interpolation} is unknown")
        _swap_mot_keys(s, rec + value, interpolation, key_count)
    return s.result()


def _swap_mot_keys(s, start, interpolation, key_count):
    header_size, header_width, key_fields = MOT_INTERPOLATION[interpolation]
    s.swap(start, header_width, header_size // header_width)
    pos = start + header_size
    for _ in range(key_count):
        for width in key_fields:
            if width > 1:
                s.swap(pos, width)
            pos += abs(width)
