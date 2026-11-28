"""MOT animations: the same layout on PC and 360, only the byte order differs."""
from ..registry import CONVERT, Format, VerifyError
from .swapper import SchemaError, Swapper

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


def _convert(piece):
    return swap_mot(piece.data, "<")


def _verify(piece, out):
    if swap_mot(out, ">") != piece.data:
        raise VerifyError(f"{piece.name}: swapping the 360 file back does not give the PC file")


FORMATS = (Format("mot", ("mot",), CONVERT, "format_layout", convert=_convert, verify=_verify),)
