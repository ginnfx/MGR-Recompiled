"""Vorbis WEM byte-order conversion: synthetic files always, the game's own sounds when the 360 data is present."""
import struct

import pytest

from helpers import needs_360
from modconv.formats import wem
from modconv.formats.swapper import SchemaError

PACKETS = (b"\x01\x02\x03", b"\x04\x05", b"\x06")


def build(endian, tag=0xFFFF, packets=PACKETS):
    """A minimal Wwise-style WEM: 66-byte fmt chunk, one data chunk of size-prefixed packets."""
    fmt = bytearray(wem.FMT_SIZE)
    struct.pack_into(endian + "HH", fmt, 0, tag, 2)
    struct.pack_into(endian + "I", fmt, 4, 48000)
    struct.pack_into(endian + "I", fmt, wem.FMT_LAYOUT_AT, 3)
    body = b"".join(struct.pack(endian + "H", len(p)) + p for p in packets)
    chunks = (b"fmt " + struct.pack(endian + "I", len(fmt)) + bytes(fmt)
              + b"data" + struct.pack(endian + "I", len(body)) + body)
    if len(body) & 1:
        chunks += b"\0"
    riff = b"RIFF" if endian == "<" else b"RIFX"
    return riff + struct.pack(endian + "I", len(chunks) + 4) + b"WAVE" + chunks


def test_vorbis_wem_converts_between_byte_orders_and_back():
    little, big = build("<"), build(">")
    assert wem.swap_vorbis_wem(little, "<") == big
    assert wem.swap_vorbis_wem(big, ">") == little


def test_non_vorbis_wem_is_a_typed_failure():
    with pytest.raises(SchemaError, match="not Vorbis"):
        wem.swap_vorbis_wem(build("<", tag=0x0166), "<")


def test_table_before_the_first_packet_is_a_typed_failure():
    data = bytearray(build("<"))
    struct.pack_into("<H", data, data.find(b"data") + 8, 200)
    with pytest.raises(SchemaError, match="table"):
        wem.swap_vorbis_wem(bytes(data), "<")


def test_codec_tag_reads_either_byte_order():
    assert wem.codec_tag(build("<")) == wem.codec_tag(build(">")) == 0xFFFF
    assert wem.codec_tag(b"not a wem") is None
