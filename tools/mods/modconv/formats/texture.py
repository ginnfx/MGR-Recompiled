"""WTA/WTB texture tables and WTP texture data: PC (DDS, little-endian) -> 360 (tiled, big-endian).

WTA header (both platforms): u32 magic 'WTB\\0', u32 1, u32 count, then offsets of five u32 tables
(texture offsets, sizes, flags, ids) and of the 360-only 52-byte texture headers (0 on PC).
Measured rules (research/progress-modconv-2026-11-28.md): tables start at 0x20 and are 32-byte
aligned; 360 flag = (PC flag & ~2) | 0x40000000; 360 textures are 4 KiB aligned in the WTP.
"""
import struct
from dataclasses import dataclass

from . import xenos
from ..registry import CONVERT, ConvertError, Format, PairFormat, VerifyError

WTA_MAGIC = 0x00425457  # bytes "WTB\0" read as a little-endian u32
TABLE_ALIGN = 32
WTA_END_ALIGN = 16  # measured: 360 WTAs are padded to 16 bytes
TEXTURE_ALIGN = 4096
INFO_SIZE = 52
PC_ONLY_FLAG = 0x2
XBOX_FLAG = 0x40000000
# D3DResource + MipFlush part of the 360 texture header (constant on every MGR texture).
RESOURCE_WORDS = (3, 1, 0, 0, 0, 0xFFFF0000, 0xFFFF0000)
# Fields of the 360 texture fetch words (see xbox_header).
XENOS_FORMAT_MASK = 0x3F
XENOS_SIZE_MASK = 0x1FFF
XENOS_HEIGHT_SHIFT = 13
XENOS_LEVEL_SHIFT = 6
XENOS_LEVEL_MASK = 0xF
FETCH_TYPE_TEXTURE = 2
DIMENSION_2D = 1
SWIZZLE_WORD = {xenos.A8R8G8B8.xenos_id: 0xC14}
DEFAULT_SWIZZLE_WORD = 0xD10
DDS_HEADER_SIZE = 128
MAX_TEXTURE_SIDE = XENOS_SIZE_MASK + 1  # the 360 size words hold side - 1 in 13 bits
WTA_HEADER_SIZE = 32
# bit count and R, G, B, A masks of an uncompressed 32-bit BGRA DDS
DDS_A8R8G8B8_MASKS = (32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
# TexMod packs often store the same layout with no alpha channel declared.
DDS_BGRA_NO_ALPHA_MASKS = (32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0x00000000)
DDS_FOURCC = {b"DXT1": xenos.DXT1, b"DXT3": xenos.DXT3, b"DXT5": xenos.DXT5}


class TextureError(ConvertError):
    """A texture that cannot be converted; the message says which and why."""


@dataclass(frozen=True)
class WtaTable:
    offsets: tuple
    sizes: tuple
    flags: tuple
    ids: tuple
    infos: tuple  # raw 52-byte headers (360) or ()


def parse_wta(data, endian):
    if len(data) < WTA_HEADER_SIZE:
        raise TextureError("not a WTA/WTB texture table (shorter than its header)")
    magic, _, count, off_o, off_s, off_f, off_i, off_info = struct.unpack(endian + "8I", data[:WTA_HEADER_SIZE])
    if magic != WTA_MAGIC:
        raise TextureError("not a WTA/WTB texture table")
    # Every texture needs a table entry in the file, so a count past this cannot be genuine.
    if count > len(data) // 4:
        raise TextureError(f"WTA/WTB texture count {count} does not fit a {len(data)}-byte file")
    for off in (off_o, off_s, off_f, off_i):
        if off and (off < WTA_HEADER_SIZE or off + 4 * count > len(data)):
            raise TextureError(f"WTA/WTB table at 0x{off:x} runs past the end of the file")
    if off_info and (off_info < WTA_HEADER_SIZE or off_info + INFO_SIZE * count > len(data)):
        raise TextureError(f"WTA/WTB texture headers at 0x{off_info:x} run past the end of the file")

    def table(off):
        return struct.unpack(endian + f"{count}I", data[off:off + 4 * count]) if off else (0,) * count

    infos = tuple(data[off_info + INFO_SIZE * i:off_info + INFO_SIZE * (i + 1)]
                  for i in range(count)) if off_info else ()
    return WtaTable(table(off_o), table(off_s), table(off_f), table(off_i), infos)


def build_wta(table, endian, with_infos):
    count = len(table.ids)
    offs, cursor = [], 0x20
    for _ in range(4):
        offs.append(cursor)
        cursor = xenos.align(cursor + 4 * count, TABLE_ALIGN)
    info_off = cursor if with_infos else 0
    out = bytearray(struct.pack(endian + "8I", WTA_MAGIC, 1, count, *offs, info_off))
    for off, values in zip(offs, (table.offsets, table.sizes, table.flags, table.ids)):
        out += b"\0" * (off - len(out))
        out += struct.pack(endian + f"{count}I", *values)
    out += b"\0" * (cursor - len(out))
    if with_infos:
        out += b"".join(table.infos)
    out += b"\0" * (xenos.align(len(out), WTA_END_ALIGN) - len(out))
    return bytes(out)


@dataclass(frozen=True)
class Dds:
    width: int
    height: int
    fmt: xenos.Format
    max_level: int
    levels: tuple


def check_size(width, height, name):
    """The 360 texture header stores each side minus one in 13 bits."""
    if not 0 < width <= MAX_TEXTURE_SIDE or not 0 < height <= MAX_TEXTURE_SIDE:
        raise TextureError(f"{name}: texture size {width}x{height} is outside 1..{MAX_TEXTURE_SIDE}, "
                           "which the 360 game cannot hold")


def parse_dds(data, name):
    if data[:4] != b"DDS ":
        raise TextureError(f"{name}: texture data is not a DDS file")
    if len(data) < DDS_HEADER_SIZE:
        raise TextureError(f"{name}: DDS is shorter than its {DDS_HEADER_SIZE}-byte header")
    height, width = struct.unpack("<II", data[12:20])
    check_size(width, height, name)
    mip_count = max(struct.unpack("<I", data[28:32])[0], 1)
    fourcc = data[84:88]
    fmt = DDS_FOURCC.get(fourcc)
    if fmt is None and struct.unpack("<5I", data[88:108]) in (
            DDS_A8R8G8B8_MASKS, DDS_BGRA_NO_ALPHA_MASKS):
        fmt = xenos.A8R8G8B8
    if fmt is None:
        kind = fourcc.decode("ascii", "replace") if any(fourcc) else "uncompressed"
        raise TextureError(f"{name}: DDS format {kind} is not supported yet (DXT1/DXT3/DXT5 are)")
    max_level = min(mip_count - 1, (max(width, height)).bit_length() - 1)
    levels, cursor = [], DDS_HEADER_SIZE
    for level in range(max_level + 1):
        size = xenos.linear_level_size(width, height, fmt, level)
        if cursor + size > len(data):
            raise TextureError(f"{name}: DDS is shorter than its {mip_count} mip levels")
        levels.append(data[cursor:cursor + size])
        cursor += size
    return Dds(width, height, fmt, max_level, tuple(levels))


def opaque_if_undeclared(data, dds):
    """dds, with alpha 255 when its DDS bytes declare no alpha channel: D3D reads those as
    opaque, whatever the fourth byte holds."""
    if dds.fmt != xenos.A8R8G8B8 or struct.unpack("<5I", data[88:108]) != DDS_BGRA_NO_ALPHA_MASKS:
        return dds
    levels = []
    for level in dds.levels:
        filled = bytearray(level)
        filled[3::4] = b"\xff" * (len(filled) // 4)
        levels.append(bytes(filled))
    return Dds(dds.width, dds.height, dds.fmt, dds.max_level, tuple(levels))


def xbox_header(dds, layout):
    check_size(dds.width, dds.height, "texture")
    fmt = dds.fmt
    words = (
        FETCH_TYPE_TEXTURE | (layout.pitch_div32 << 22) | (1 << 31),
        fmt.xenos_id | (fmt.endian << 6),
        (dds.width - 1) | ((dds.height - 1) << 13),
        SWIZZLE_WORD.get(fmt.xenos_id, DEFAULT_SWIZZLE_WORD),
        dds.max_level << 6,
        (DIMENSION_2D << 9) | (1 << 11) | layout.mip_address,
    )
    return struct.pack(">13I", *RESOURCE_WORDS, *words)


def parse_xbox_texture(info, data, name):
    """A 360 texture (52-byte header + tiled data) as a Dds with linear PC-order levels.

    The inverse of xbox_header + tile_texture: header word 8 holds the format, word 9 the
    size, word 11 the last mip level.
    """
    words = struct.unpack(">13I", info)
    fmt = xenos.FORMATS.get(words[8] & XENOS_FORMAT_MASK)
    if fmt is None:
        raise TextureError(f"{name}: 360 texture format {words[8] & XENOS_FORMAT_MASK} is not supported")
    width = (words[9] & XENOS_SIZE_MASK) + 1
    height = ((words[9] >> XENOS_HEIGHT_SHIFT) & XENOS_SIZE_MASK) + 1
    max_level = (words[11] >> XENOS_LEVEL_SHIFT) & XENOS_LEVEL_MASK
    layout = xenos.texture_layout(width, height, fmt, max_level)
    if len(data) < layout.total_size:
        raise TextureError(f"{name}: 360 texture data is shorter than its header says")
    return Dds(width, height, fmt, max_level, tuple(xenos.detile_texture(data, layout)))


def _convert_list(table, source, name, start):
    """Tile every DDS of a PC table; textures are placed 4 KiB aligned from start."""
    infos, offsets, sizes, chunks, cursor = [], [], [], [], start
    for i, (off, size) in enumerate(zip(table.offsets, table.sizes)):
        dds = parse_dds(source[off:off + size], f"{name} texture {i}")
        layout = xenos.texture_layout(dds.width, dds.height, dds.fmt, dds.max_level)
        chunks.append((cursor, xenos.tile_texture(list(dds.levels), layout)))
        infos.append(xbox_header(dds, layout))
        offsets.append(cursor)
        sizes.append(layout.total_size)
        cursor = xenos.align(cursor + layout.total_size, TEXTURE_ALIGN)
    flags = tuple((f & ~PC_ONLY_FLAG) | XBOX_FLAG for f in table.flags)
    xbox_table = WtaTable(tuple(offsets), tuple(sizes), flags, table.ids, tuple(infos))
    end = offsets[-1] + sizes[-1] if offsets else start
    return xbox_table, chunks, end


def _place_chunks(out, chunks):
    for start, blob in chunks:
        out[start:start + len(blob)] = blob


def convert_textures(pc_wta, pc_wtp, name):
    """PC WTA bytes + PC WTP bytes -> (360 WTA bytes, 360 WTP bytes)."""
    xbox_table, chunks, end = _convert_list(parse_wta(pc_wta, "<"), pc_wtp, name, 0)
    wtp = bytearray(xenos.align(end, TEXTURE_ALIGN) if chunks else 0)
    _place_chunks(wtp, chunks)
    return build_wta(xbox_table, ">", True), bytes(wtp)


def convert_wtb(pc_wtb, name):
    """PC WTB (table + DDS data in one file) -> 360 WTB.

    Measured on ui/*.dtt: the first texture starts at 0x1000, the rest 4 KiB aligned, and the
    file ends where the last texture ends.
    """
    table = parse_wta(pc_wtb, "<")
    probe = build_wta(WtaTable(table.offsets, table.sizes, table.flags, table.ids,
                               (b"\0" * INFO_SIZE,) * len(table.ids)), ">", True)
    start = xenos.align(len(probe), TEXTURE_ALIGN)
    xbox_table, chunks, end = _convert_list(table, pc_wtb, name, start)
    out = bytearray(end)
    header = build_wta(xbox_table, ">", True)
    out[:len(header)] = header
    _place_chunks(out, chunks)
    return bytes(out)


def _check_textures(pc_table, pc_source, x_table, x_source, name):
    """Every 360 texture must de-tile to the blocks of its PC DDS."""
    for i, (off, size) in enumerate(zip(pc_table.offsets, pc_table.sizes)):
        dds = parse_dds(pc_source[off:off + size], f"{name} texture {i}")
        layout = xenos.texture_layout(dds.width, dds.height, dds.fmt, dds.max_level)
        x_off = x_table.offsets[i]
        levels = xenos.detile_texture(x_source[x_off:x_off + layout.total_size], layout)
        if tuple(levels) != dds.levels:
            raise VerifyError(f"{name} texture {i}: the 360 texture does not de-tile to the PC texture")


def _convert_wtb(piece):
    return convert_wtb(piece.data, piece.name)


def _verify_wtb(piece, out):
    _check_textures(parse_wta(piece.data, "<"), piece.data, parse_wta(out, ">"), out, piece.name)


def _convert_pair(wta, wtp):
    return convert_textures(wta.data, wtp.data, wta.name.rsplit(".", 1)[0])


def _verify_pair(wta, wtp, wta_out, wtp_out):
    _check_textures(parse_wta(wta.data, "<"), wtp.data, parse_wta(wta_out, ">"), wtp_out, wta.name)


FORMATS = (
    Format("wtb", ("wtb",), CONVERT, "texture_format", convert=_convert_wtb, verify=_verify_wtb),
    PairFormat("textures", ("wta", "wtp"), ((".dat", ".dtt"), (".dtt",)), "texture_format",
               _convert_pair, _verify_pair, align=4096),
)
