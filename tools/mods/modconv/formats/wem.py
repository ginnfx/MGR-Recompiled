"""WEM audio (Wwise) with the Vorbis codec: PC RIFF (little-endian) <-> 360 RIFX (big-endian).

The 360 game plays Vorbis too: 6,326 of the 7,000 streamed sounds in its own stream.cpk files and
205 sounds inside its banks are Vorbis, with the same size as the PC file. Only the byte order
differs (measured on all 6,326 PC/360 pairs of the vanilla streams):
  RIFF/RIFX header and chunk sizes: 32-bit.
  fmt (66 bytes, format tag 0xFFFF): 16/32-bit fields listed in FMT_FIELDS; the last 6 bytes are raw.
  data: Wwise Vorbis packets, each a 16-bit size followed by that many bytes; only the sizes swap.
    (Sounds with fmt layout 0x33 start with a table of 16-bit values instead: reported, not converted.)
  cue: u32 count, then 24-byte entries (u32 id, u32 position, 4 raw bytes "data", 3 x u32).
  smpl: 32-bit words.
Codecs other than Vorbis are not converted: the 360 plays XMA2 and the PC has no such sounds.
"""
import struct

from ..registry import CONVERT, Format, VerifyError
from .swapper import SchemaError, Swapper

RIFF_LE, RIFF_BE = b"RIFF", b"RIFX"
WAVE = b"WAVE"
VORBIS_TAG = 0xFFFF
XMA2_TAG = 0x0166
FMT_SIZE = 66
CHUNK_HEADER = 8
RIFF_HEADER = 12
PACKET_HEADER = 2
CUE_ENTRY = 24
# fmt: format tag, channels, rate, avg bytes, align, bits, extra size, then the 48-byte Wwise block
# (widths from the pairs; the bytes at 60..65 are a hash and two block-size bytes: not swapped).
FMT_FIELDS = (2, 2, 4, 4, 2, 2, 2, 2, 4, 4, 4, 4, 2, 2, 4, 4, 2, 2, 4, 4)
FMT_RAW_TAIL = 6
FMT_LAYOUT_AT = 20  # u32: the channel mask (3, 4, 0x3f), or 0x33 for sounds with a table before the packets
FMT_LAYOUT_WITH_TABLE = 0x33


def _chunks(data, endian):
    """[(id, body offset, size)] of a RIFF/RIFX file; the sizes are read in `endian`."""
    out, pos = [], RIFF_HEADER
    while pos + CHUNK_HEADER <= len(data):
        size = struct.unpack_from(endian + "I", data, pos + 4)[0]
        if pos + CHUNK_HEADER + size > len(data):
            raise SchemaError(f"chunk {data[pos:pos + 4]!r} at 0x{pos:x} runs past the end of the file")
        out.append((data[pos:pos + 4], pos + CHUNK_HEADER, size))
        pos += CHUNK_HEADER + size + (size & 1)
    return out


def codec_tag(data):
    """The wFormatTag of a WEM in either byte order, or None when it is not a RIFF/RIFX WAVE."""
    if data[:4] not in (RIFF_LE, RIFF_BE) or data[8:12] != WAVE or len(data) < 30 or data[12:16] != b"fmt ":
        return None
    return struct.unpack_from("<H" if data[:4] == RIFF_LE else ">H", data, 20)[0]


def swap_vorbis_wem(data, endian):
    """Swap a Vorbis WEM between byte orders (the same code converts either way)."""
    want = RIFF_LE if endian == "<" else RIFF_BE
    if data[:4] != want or data[8:12] != WAVE:
        raise SchemaError(f"not a {want.decode()} WAVE file")
    tag = codec_tag(data)
    if tag is None:
        raise SchemaError("WEM has no fmt chunk first, so its codec cannot be read")
    if tag != VORBIS_TAG:
        raise SchemaError(f"WEM codec 0x{tag:04x} is not Vorbis (0xffff); only Vorbis sounds are converted")
    s = Swapper(data, endian)
    s.swap(0x4, 4)
    s.out[0:4] = RIFF_BE if endian == "<" else RIFF_LE
    pieces = _chunks(data, endian)
    for chunk_id, body, size in pieces:
        s.swap(body - 4, 4)
        _SWAP_CHUNK.get(chunk_id, _unknown_chunk)(s, chunk_id, body, size)
    return s.result()


def _unknown_chunk(s, chunk_id, body, size):
    raise SchemaError(f"WEM chunk {chunk_id.decode('latin1')!r} is not supported yet")


def _swap_fmt(s, chunk_id, body, size):
    if size != FMT_SIZE:
        raise SchemaError(f"Vorbis fmt chunk is {size} bytes, expected {FMT_SIZE}")
    if s.u32(body + FMT_LAYOUT_AT) == FMT_LAYOUT_WITH_TABLE:
        raise SchemaError("this Vorbis sound stores a table of 16-bit values in front of its first packet "
                          "(fmt layout 0x33, 117 of the game's 6,326 sounds); that layout is not converted yet")
    pos = body
    for width in FMT_FIELDS:
        s.swap(pos, width)
        pos += width
    if pos + FMT_RAW_TAIL != body + size:
        raise SchemaError("Vorbis fmt field list does not cover the chunk")


def _swap_data(s, chunk_id, body, size):
    """Each Vorbis packet is a 16-bit size and its bytes; the walk must end exactly at the chunk end."""
    pos, end = body, body + size
    while pos < end:
        if pos + PACKET_HEADER > end:
            raise SchemaError("this Vorbis sound has a table in front of its first packet (about 1.5% of the game's "
                              "own sounds do); that layout is not converted yet")
        length = s.u16(pos)
        s.swap(pos, PACKET_HEADER)
        pos += PACKET_HEADER + length
    if pos != end:
        raise SchemaError("this Vorbis sound has a table in front of its first packet (about 1.5% of the game's "
                          "own sounds do); that layout is not converted yet")


def _swap_cue(s, chunk_id, body, size):
    count = s.u32(body)
    if size != 4 + CUE_ENTRY * count:
        raise SchemaError("cue chunk size does not match its entry count")
    s.swap(body, 4)
    for i in range(count):
        entry = body + 4 + CUE_ENTRY * i
        s.swap(entry, 4, 2)
        s.swap(entry + 12, 4, 3)


def _swap_smpl(s, chunk_id, body, size):
    if size % 4:
        raise SchemaError("smpl chunk size is not a multiple of 4")
    s.swap(body, 4, size // 4)


_SWAP_CHUNK = {b"fmt ": _swap_fmt, b"data": _swap_data, b"cue ": _swap_cue, b"smpl": _swap_smpl}


def _convert(piece):
    original = piece.x360_original
    if original is not None and codec_tag(original) not in (None, VORBIS_TAG):
        raise SchemaError(f"the game's own copy of this sound is {_codec_name(codec_tag(original))} and its "
                          "bank entry names that codec, so a Vorbis sound cannot replace it yet")
    return swap_vorbis_wem(piece.data, "<")


def _codec_name(tag):
    return {XMA2_TAG: "XMA2 (0x0166)", VORBIS_TAG: "Vorbis"}.get(tag, f"codec 0x{tag:04x}")


def _verify(piece, out):
    if swap_vorbis_wem(out, ">") != piece.data:
        raise VerifyError(f"{piece.name}: swapping the 360 file back does not give the PC file")


FORMATS = (Format("wem", ("wem",), CONVERT, "audio_codec", convert=_convert, verify=_verify),)
