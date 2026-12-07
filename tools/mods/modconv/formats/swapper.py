"""Byte-order conversion for formats whose layout is the same on PC and 360 (only the byte order
differs). Each format lists the regions that hold 16- or 32-bit values; every other byte (strings,
u8 data, padding) is copied unchanged. A swap is its own inverse, so the same code converts either
way; the source byte order is only needed to read counts and offsets.

Layouts measured on PC/360 pairs of the vanilla files (research/progress-modconv-2026-11-28.md).
"""
import struct

from ..registry import ConvertError


class SchemaError(ConvertError):
    """The file does not have the layout the schema expects."""


class Swapper:
    def __init__(self, data, endian):
        self.data = data
        self.e = endian
        self.out = bytearray(data)

    def u8(self, offset):
        self._check(offset, 1)
        return self.data[offset]

    def require(self, offset, size):
        """Raise SchemaError unless size bytes at offset lie inside the file."""
        self._check(offset, size)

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
