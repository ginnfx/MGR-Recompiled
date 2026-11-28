"""SOP: 32-bit words except four raw bytes per entry; the same layout on PC and 360."""
from ..registry import CONVERT, Format, VerifyError
from .swapper import SchemaError, Swapper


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


def _convert(piece):
    return swap_sop(piece.data, "<")


def _verify(piece, out):
    if swap_sop(out, ">") != piece.data:
        raise VerifyError(f"{piece.name}: swapping the 360 file back does not give the PC file")


FORMATS = (Format("sop", ("sop",), CONVERT, "format_layout", convert=_convert, verify=_verify),)
