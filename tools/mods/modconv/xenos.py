"""Xbox 360 (Xenos) 2D texture memory layout: tiling, mip storage and the packed mip tail.

Python port of the layout math in vendor/rexglue-sdk/src/graphics/pipeline/texture/util.cpp
(GetTiledOffset2D, GetPackedMipLevel, GetPackedMipOffset, GetGuestTextureLayout; derived from
Xenia, BSD licence, see THIRD_PARTY_NOTICES). Only what MGR textures use: 2D, tiled, one slice.
"""
from dataclasses import dataclass

import numpy as np

TILE = 32  # texture tiles are 32x32 blocks
SUBRESOURCE_ALIGN = 4096


@dataclass(frozen=True)
class Format:
    xenos_id: int
    block: int  # block width/height in texels (4 for DXT, 1 for plain)
    bytes_per_block: int
    endian: int  # fetch constant endianness: 1 = 8in16, 2 = 8in32


DXT1 = Format(18, 4, 8, 1)
DXT3 = Format(19, 4, 16, 1)
DXT5 = Format(20, 4, 16, 1)
DXN = Format(49, 4, 16, 1)
A8R8G8B8 = Format(6, 1, 4, 2)
FORMATS = {f.xenos_id: f for f in (DXT1, DXT3, DXT5, DXN, A8R8G8B8)}


def align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def log2_ceil(value):
    return max(value - 1, 0).bit_length()


def next_pow2(value):
    return 1 << log2_ceil(value)


def packed_mip_level(width, height):
    log2_size = log2_ceil(min(width, height))
    return log2_size - 4 if log2_size > 4 else 0


def packed_mip_offset(width, height, fmt, mip):
    """Block offset of mip inside the packed tail, or None when that mip is not packed."""
    log2_w, log2_h = log2_ceil(width), log2_ceil(height)
    log2_size = min(log2_w, log2_h)
    if log2_size > 4 + mip:
        return None
    packed_base = log2_size - 4 if log2_size > 4 else 0
    packed = mip - packed_base
    if packed < 3:
        x, y = (0, 16 >> packed) if log2_w > log2_h else (16 >> packed, 0)
    elif log2_w > log2_h:
        x, y = (1 << (log2_w - packed_base)) >> (packed - 2), 0
    else:
        x, y = 0, (1 << (log2_h - packed_base)) >> (packed - 2)
    return x // fmt.block, y // fmt.block


def level_blocks(width, height, fmt, level):
    w = max(width >> level, 1)
    h = max(height >> level, 1)
    return (w + fmt.block - 1) // fmt.block, (h + fmt.block - 1) // fmt.block


@dataclass(frozen=True)
class StoredLevel:
    """One stored subresource: the base, a mip, or a packed tail holding several mips."""
    offset: int  # bytes from the start of the texture data
    pitch_blocks: int  # tile-aligned row pitch in blocks
    rows_blocks: int
    size: int  # 4 KiB aligned
    sublevels: tuple  # ((mip, x_blocks, y_blocks), ...)


@dataclass(frozen=True)
class Layout:
    width: int
    height: int
    fmt: Format
    max_level: int
    pitch_div32: int  # fetch constant pitch (base row pitch in texels >> 5)
    base: StoredLevel
    mips: tuple  # StoredLevel for levels >= 1 (or one tail when packed level is 0)
    mip_address: int  # bytes; 0 when the texture has no mips
    total_size: int


def _stored(offset, fmt, pitch_texels, rows_texels, sublevels):
    pitch_blocks = align(align(pitch_texels, fmt.block) // fmt.block, TILE)
    rows_blocks = align(align(rows_texels, fmt.block) // fmt.block, TILE)
    size = align(pitch_blocks * rows_blocks * fmt.bytes_per_block, SUBRESOURCE_ALIGN)
    return StoredLevel(offset, pitch_blocks, rows_blocks, size, tuple(sublevels))


def _tail_sublevels(width, height, fmt, first, last):
    out = []
    for mip in range(first, last + 1):
        pos = packed_mip_offset(width, height, fmt, mip)
        out.append((mip, pos[0], pos[1]))
    return out


def texture_layout(width, height, fmt, max_level):
    """Where every mip of a tiled 2D texture with packed mips lives (GetGuestTextureLayout)."""
    # Fetch pitch is the tile-aligned block row in texels (measured: 16x16 DXT -> 4, i.e. 128 texels).
    pitch_div32 = align(align(width, fmt.block) // fmt.block, TILE) * fmt.block // TILE
    packed = packed_mip_level(width, height)
    if packed == 0:
        # Measured on MGR textures: the base tail also holds every mip and mip_address is 0.
        base_subs = _tail_sublevels(width, height, fmt, 0, max_level)
    else:
        base_subs = [(0, 0, 0)]
    base = _stored(0, fmt, pitch_div32 * TILE, height, base_subs)
    mips, offset = [], base.size
    if max_level > 0 and packed > 0:
        for level in range(1, min(max_level, packed) + 1):
            if level == packed:
                subs = _tail_sublevels(width, height, fmt, level, max_level)
            else:
                subs = [(level, 0, 0)]
            pitch = max(next_pow2(width) >> level, 1)
            rows = max(next_pow2(height) >> level, 1)
            stored = _stored(offset, fmt, pitch, rows, subs)
            mips.append(stored)
            offset += stored.size
    total = base.size + sum(m.size for m in mips)
    return Layout(width, height, fmt, max_level, pitch_div32, base, tuple(mips),
                  base.size if mips else 0, total)


def tiled_offsets(width_blocks, height_blocks, pitch_blocks, bpb_log2, x0=0, y0=0):
    """Byte offset of every block (rows of y, columns of x) inside a tiled surface."""
    pitch = align(pitch_blocks, TILE)
    y, x = np.meshgrid(np.arange(height_blocks, dtype=np.int64) + y0,
                       np.arange(width_blocks, dtype=np.int64) + x0, indexing="ij")
    macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (bpb_log2 + 7)
    micro = ((x & 7) + ((y & 0xE) << 2)) << bpb_log2
    offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4)
    return (((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2)
            + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F))


def _bpb_log2(fmt):
    return fmt.bytes_per_block.bit_length() - 1


def swap_endian(data, endian):
    """Apply the fetch constant byte swap (it is its own inverse)."""
    arr = np.frombuffer(data, dtype=np.uint8)
    if endian == 1:
        return arr.reshape(-1, 2)[:, ::-1].tobytes()
    if endian == 2:
        return arr.reshape(-1, 4)[:, ::-1].tobytes()
    return bytes(data)


def linear_level_size(width, height, fmt, level):
    bw, bh = level_blocks(width, height, fmt, level)
    return bw * bh * fmt.bytes_per_block


def tile_texture(levels, layout):
    """Linear per-mip block data (PC order, little-endian) -> 360 texture data."""
    fmt = layout.fmt
    out = np.zeros(layout.total_size, dtype=np.uint8)
    for stored in (layout.base,) + layout.mips:
        for mip, bx, by in stored.sublevels:
            _place(out, stored, levels[mip], layout, mip, bx, by)
    return swap_endian(out.tobytes(), fmt.endian)


def detile_texture(data, layout):
    """360 texture data -> linear per-mip block data (PC order, little-endian)."""
    fmt = layout.fmt
    src = np.frombuffer(swap_endian(data[:layout.total_size], fmt.endian), dtype=np.uint8)
    levels = [None] * (layout.max_level + 1)
    for stored in (layout.base,) + layout.mips:
        for mip, bx, by in stored.sublevels:
            levels[mip] = _take(src, stored, layout, mip, bx, by)
    return levels


def _block_index(stored, layout, mip, bx, by):
    fmt = layout.fmt
    bw, bh = level_blocks(layout.width, layout.height, fmt, mip)
    offs = tiled_offsets(bw, bh, stored.pitch_blocks, _bpb_log2(fmt), bx, by)
    return stored.offset + offs


def _place(out, stored, level_data, layout, mip, bx, by):
    bpb = layout.fmt.bytes_per_block
    offs = _block_index(stored, layout, mip, bx, by).reshape(-1)
    blocks = np.frombuffer(level_data, dtype=np.uint8).reshape(-1, bpb)
    idx = offs[:, None] + np.arange(bpb)[None, :]
    out[idx] = blocks


def _take(src, stored, layout, mip, bx, by):
    bpb = layout.fmt.bytes_per_block
    offs = _block_index(stored, layout, mip, bx, by).reshape(-1)
    idx = offs[:, None] + np.arange(bpb)[None, :]
    return src[idx].tobytes()
