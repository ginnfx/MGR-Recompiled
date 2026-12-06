"""WMB4 models: PC (little-endian, triangle lists) <-> 360 (big-endian, triangle strips).

Layout measured on PC/360 pairs of the vanilla models (research/progress-modconv-2026-11-28.md):
header 0x00 "WMB4", 0x04 u32 (0 on PC, 0xffffffff on 360), 0x08 u32 vertex format, 0x0c u16 x2,
0x10 f32 bounding box[6], 0x28 u32[17] offset/count pairs:
  vertex headers, batches, batch description (offset only), bones, bone index table (offset, size),
  bone sets, materials, textures, meshes.
The 360 index buffers are triangle strips with 0xffff restarts; PC uses lists. Everything else
has the same layout and only differs in byte order, so the file is swapped field by field, the
index buffers are re-encoded as strips (or back to lists) and the offsets behind them move by the
size change.
"""
import struct

import numpy as np

from ..registry import CONVERT, Format, VerifyError
from .swapper import SchemaError, Swapper

MAGIC = b"WMB4"
HEADER_TABLE = 0x28
HEADER_FIELDS = 18  # 0x28..0x6c; 0x70..0x7f are zero
HEADER_ZERO_WORDS = 4
XBOX_WORD_04 = 0xFFFFFFFF
VERTEX_HEADER_SIZE = 28  # u32 offset, offset 2, 0, 0, vertex count, index offset, index count
VERTEX_HEADER_FIELDS = 7
BATCH_SIZE = 20
BATCH_DESC_GROUPS = 4
BATCH_DESC_ENTRY = 16
BONE_SIZE = 32
BONE_SET_SIZE = 8
MATERIAL_SIZE = 24
TEXTURE_SIZE = 8
MESH_SIZE = 68
MESH_BATCH_GROUPS = 4
RESTART = 0xFFFF
# Re-encoded index buffers grow or shrink by a multiple of this, so every later block keeps the
# alignment the PC file gave it (360 files pad blocks to 4..32 bytes).
INDEX_BLOCK_PAD = 16
FORMAT_BONES = 0x30
FORMAT_COLOR = 0x10000
FORMAT_UV2 = 0x200
KNOWN_FORMAT_BITS = 0x7 | FORMAT_BONES | 0x100 | FORMAT_UV2 | FORMAT_COLOR
# The extra section (header 0x6c) is a nested structure at the end of the file that is not decoded
# yet. It has the same size on both platforms; when a mod leaves it as the game ships it, the 360
# original is used with its internal offsets moved.
# Header field slots (index into the u32 at 0x28).
H_VERTEX_HEADERS, H_VERTEX_HEADER_COUNT, H_BATCHES, H_BATCH_COUNT, H_BATCH_DESC = 0, 1, 2, 3, 4
H_BONES, H_BONE_COUNT, H_BONE_TABLE, H_BONE_TABLE_SIZE = 5, 6, 7, 8
H_BONE_SETS, H_BONE_SET_COUNT, H_MATERIALS, H_MATERIAL_COUNT = 9, 10, 11, 12
H_TEXTURES, H_TEXTURE_COUNT, H_MESHES, H_MESH_COUNT, H_EXTRA = 13, 14, 15, 16, 17
HEADER_OFFSET_SLOTS = (H_VERTEX_HEADERS, H_BATCHES, H_BATCH_DESC, H_BONES, H_BONE_TABLE,
                       H_BONE_SETS, H_MATERIALS, H_TEXTURES, H_MESHES, H_EXTRA)
# 360 header u16 at 0x0c: 1 without the extra section, 0 with it (PC always 0; 80 vanilla pairs).
XBOX_FLAG_NO_EXTRA = 1


def vertex_layouts(fmt):
    """Field widths of vertex stream 0 and stream 1 (4 = u32/float, 2 = halves, 1 = bytes)."""
    if fmt & ~KNOWN_FORMAT_BITS or (fmt & 0x7) != 0x7:
        raise SchemaError(f"WMB vertex format 0x{fmt:x} is not supported yet")
    base = [4, 4, 4, 2, 2, 4, 4]  # position, UV (2 halves), normal, tangent
    extra = [4] if fmt & (FORMAT_COLOR | FORMAT_UV2) else []
    extra += [2, 2] if fmt & FORMAT_UV2 else []
    if fmt & FORMAT_BONES:
        return base + [1] * 8, extra  # bone indices, bone weights; colour/UV2 move to stream 1
    return base + extra, []


def _permutation(widths):
    perm, pos = [], 0
    for width in widths:
        perm.extend(range(pos + width - 1, pos - 1, -1) if width > 1 else [pos])
        pos += width
    return np.array(perm, dtype=np.int64)


class _Parse:
    """Collects the swaps and the offset fields of one WMB file (source byte order e)."""

    def __init__(self, data, endian):
        if data[:4] != MAGIC:
            raise SchemaError(f"not a WMB4 model (this file is {data[:4].decode('ascii', 'replace')!r}; "
                              "only WMB4 is supported)")
        self.s = Swapper(data, endian)
        self.data = data
        self.offset_fields = []  # file positions of u32 fields that hold file offsets
        self.arrays = []  # (start, count, stride permutation) bulk swaps
        self.blocks = []  # (start, size, kind): every piece of the file, for the layout
        self.h = [self.s.u32(HEADER_TABLE + 4 * i) for i in range(HEADER_FIELDS)]
        self.fmt = self.s.u32(8)

    def offset(self, pos):
        if self.s.u32(pos):
            self.offset_fields.append(pos)
        self.s.swap(pos, 4)

    def run(self):
        s, h = self.s, self.h
        s.swap(4, 4)
        s.swap(8, 4)
        s.swap(0xC, 2, 2)
        s.swap(0x10, 4, 6)
        for i in range(HEADER_FIELDS):
            pos = HEADER_TABLE + 4 * i
            self.offset(pos) if i in HEADER_OFFSET_SLOTS else s.swap(pos, 4)
        s.swap(HEADER_TABLE + 4 * HEADER_FIELDS, 4, HEADER_ZERO_WORDS)
        self.vertex_headers = [self._vertex_header(h[H_VERTEX_HEADERS] + VERTEX_HEADER_SIZE * i)
                               for i in range(h[H_VERTEX_HEADER_COUNT])]
        self._table(h[H_BATCHES], h[H_BATCH_COUNT], BATCH_SIZE, [4] * 5, "batches")
        self._batch_description(h[H_BATCH_DESC])
        self._table(h[H_BONES], h[H_BONE_COUNT], BONE_SIZE, [2, 2, 2, 2] + [4] * 6, "bones")
        if h[H_BONE_TABLE]:
            self._table(h[H_BONE_TABLE], h[H_BONE_TABLE_SIZE] // 2, 2, [2], "bone_table")
        if h[H_BONE_SET_COUNT]:
            self.blocks.append((h[H_BONE_SETS], BONE_SET_SIZE * h[H_BONE_SET_COUNT], "bone_sets"))
        for i in range(h[H_BONE_SET_COUNT]):
            pos = h[H_BONE_SETS] + BONE_SET_SIZE * i  # u32 offset, u8 count, 3 raw bytes
            self.blocks.append((s.u32(pos), self.data[pos + 4], "bone_set_indices"))
            self.offset(pos)
        if h[H_MATERIAL_COUNT]:
            self.blocks.append((h[H_MATERIALS], MATERIAL_SIZE * h[H_MATERIAL_COUNT], "materials"))
        for i in range(h[H_MATERIAL_COUNT]):
            self._material(h[H_MATERIALS] + MATERIAL_SIZE * i)
        self._table(h[H_TEXTURES], h[H_TEXTURE_COUNT], TEXTURE_SIZE, [4, 4], "textures")
        if h[H_MESH_COUNT]:
            self.blocks.append((h[H_MESHES], MESH_SIZE * h[H_MESH_COUNT], "meshes"))
        for i in range(h[H_MESH_COUNT]):
            self._mesh(h[H_MESHES] + MESH_SIZE * i)
        self.blocks.append((0, HEADER_TABLE + 4 * (HEADER_FIELDS + HEADER_ZERO_WORDS), "header"))
        if h[H_VERTEX_HEADER_COUNT]:
            self.blocks.append((h[H_VERTEX_HEADERS], VERTEX_HEADER_SIZE * h[H_VERTEX_HEADER_COUNT], "vertex_headers"))
        if h[H_BATCH_DESC]:
            self.blocks.append((h[H_BATCH_DESC], 8 * BATCH_DESC_GROUPS, "batch_desc"))
        if h[H_EXTRA]:
            self.blocks.append((h[H_EXTRA], len(self.data) - h[H_EXTRA], "extra"))
        return self

    def _table(self, start, count, size, widths, kind):
        if count and start:
            self.arrays.append((start, count, size, _permutation(widths)))
            self.blocks.append((start, count * size, kind))

    def _string(self, pos, kind):
        end = self.data.find(b"\0", pos)
        if pos and end >= 0:
            self.blocks.append((pos, end + 1 - pos, kind))

    def _vertex_header(self, pos):
        s = self.s
        fields = [s.u32(pos + 4 * i) for i in range(VERTEX_HEADER_FIELDS)]
        for i in range(VERTEX_HEADER_FIELDS):
            self.offset(pos + 4 * i) if i in (0, 1, 5) else s.swap(pos + 4 * i, 4)
        stream0, stream1 = vertex_layouts(self.fmt)
        count = fields[4]
        if count:
            self._table(fields[0], count, sum(stream0), stream0, "vertices")
            if stream1:
                if not fields[1]:
                    raise SchemaError("WMB vertex format needs a second vertex stream")
                self._table(fields[1], count, sum(stream1), stream1, "vertices2")
        if fields[6]:
            self._table(fields[5], fields[6], 2, [2], "indices")
        return {"pos": pos, "index_offset": fields[5], "index_count": fields[6]}

    def _batch_description(self, start):
        if not start:
            return
        for group in range(BATCH_DESC_GROUPS):
            pos = start + 8 * group
            entries, count = self.s.u32(pos), self.s.u32(pos + 4)
            self.offset(pos)
            self.s.swap(pos + 4, 4)
            # u32 batch, u32 mesh, u16 material, u16 bone set, 4 raw bytes
            self._table(entries, count, BATCH_DESC_ENTRY, [4, 4, 2, 2, 1, 1, 1, 1], "batch_desc_entries")

    def _material(self, pos):
        s = self.s
        texture_list, params = s.u32(pos + 4), s.u32(pos + 12)
        # u16 flags, u16 texture count, u16 0, u16 parameter count (measured)
        texture_count, param_count = s.u16(pos + 18), s.u16(pos + 22)
        self._string(s.u32(pos), "shader_name")
        self.offset(pos)
        self.offset(pos + 4)
        s.swap(pos + 8, 4)
        self.offset(pos + 12)
        s.swap(pos + 16, 2, 4)
        if texture_list:
            self._table(texture_list, texture_count, 8, [4, 4], "material_textures")
        if params:
            self._table(params, param_count, 4, [4], "material_params")

    def _mesh(self, pos):
        s = self.s
        self._string(s.u32(pos), "mesh_name")
        self.offset(pos)
        s.swap(pos + 4, 4, 6)
        for group in range(MESH_BATCH_GROUPS + 1):  # four batch lists, then the material list
            field = pos + 28 + 8 * group
            start, count = s.u32(field), s.u32(field + 4)
            self.offset(field)
            s.swap(field + 4, 4)
            self._table(start, count, 2, [2], "mesh_list")

    def swapped(self):
        out = np.frombuffer(self.s.result(), dtype=np.uint8).copy()
        src = np.frombuffer(self.data, dtype=np.uint8)
        for start, count, size, perm in self.arrays:
            if start + count * size > len(src):
                raise SchemaError(f"WMB table at 0x{start:x} runs past the end of the file")
            block = src[start:start + count * size].reshape(count, size)
            out[start:start + count * size] = block[:, perm].reshape(-1)
        return out.tobytes()


def list_to_strip(indices):
    """Triangle list -> one strip with 0xffff restarts, same triangles and winding.

    Greedy: each strip grows while some unused triangle continues it with the winding a strip
    gives its next triangle (even triangles a,b,c; odd ones b,a,c). Degenerate triangles are dropped.
    """
    tris = [tuple(indices[i:i + 3]) for i in range(0, len(indices) - 2, 3)]
    tris = [t for t in tris if len(set(t)) == 3]
    by_edge = {}
    for n, (a, b, c) in enumerate(tris):
        for edge, third in (((a, b), c), ((b, c), a), ((c, a), b)):
            by_edge.setdefault(edge, []).append((n, third))
    used = [False] * len(tris)
    out = []
    for start, (a, b, c) in enumerate(tris):
        if used[start]:
            continue
        used[start] = True
        strip = [a, b, c]
        while True:
            k = len(strip) - 2
            edge = (strip[-2], strip[-1]) if k % 2 == 0 else (strip[-1], strip[-2])
            nxt = next(((n, third) for n, third in by_edge.get(edge, ()) if not used[n]), None)
            if nxt is None:
                break
            used[nxt[0]] = True
            strip.append(nxt[1])
        if out:
            out.append(RESTART)
        out.extend(strip)
    return out


def strip_to_triangles(indices):
    """Strip with restarts -> triangles in list winding (used to check list_to_strip)."""
    tris, run = [], []
    for value in list(indices) + [RESTART]:
        if value != RESTART:
            run.append(value)
            continue
        for k in range(len(run) - 2):
            a, b, c = run[k:k + 3]
            if len({a, b, c}) == 3:
                tris.append((a, b, c) if k % 2 == 0 else (b, a, c))
        run = []
    return tris


def pc_to_360(data, vanilla=None, strips=None):
    """Convert a PC WMB4 to the 360 layout.

    vanilla: (PC original, 360 original) of the same model, needed when it has an extra section.
    strips: optional {batch index: 360 index list} used instead of stripifying those batches
    (see reusable_strips).
    """
    return _convert_model(data, "<", vanilla, strips)


def x360_to_pc(data, vanilla=None):
    """Convert a 360 WMB4 to the PC layout (strips become triangle lists).

    vanilla: (PC original, 360 original) of the same model, needed when it has an extra section.
    """
    return _convert_model(data, ">", vanilla, None)


def _batch_indices(data, parse, endian, batches, vh_index, index_lists):
    """The new index list of one vertex buffer and where each of its batches lands in it."""
    source = struct.unpack_from(f"{endian}{parse.vertex_headers[vh_index]['index_count']}H", data,
                                parse.vertex_headers[vh_index]["index_offset"])
    out, ranges = [], {}
    for _, i in sorted((b[2], i) for i, b in enumerate(batches) if b[0] == vh_index):
        start, count = batches[i][2], batches[i][4]
        if index_lists is not None and i in index_lists:
            new = index_lists[i]
        elif endian == "<":
            new = list_to_strip(source[start:start + count])
        else:
            new = [v for t in strip_to_triangles(source[start:start + count]) for v in t]
        ranges[i] = (len(out), len(new))
        out.extend(new)
    return out, ranges


def _convert_model(data, endian, vanilla, index_lists):
    parse = _Parse(data, endian).run()
    to_pc = endian == ">"
    dest = "<" if to_pc else ">"
    swapped = bytearray(parse.swapped())
    h = parse.h
    batches = [struct.unpack_from(f"{endian}5I", data, h[H_BATCHES] + BATCH_SIZE * i) for i in range(h[H_BATCH_COUNT])]
    new_index, new_ranges = {}, {}
    for vh_index in range(len(parse.vertex_headers)):
        indices, ranges = _batch_indices(data, parse, endian, batches, vh_index, index_lists)
        new_index[vh_index] = indices
        new_ranges.update(ranges)
    out, moved = _assemble(swapped, parse, new_index, new_ranges, dest)
    extra = parse.h[H_EXTRA]
    struct.pack_into(dest + "H", out, 0xC, 0 if extra or to_pc else XBOX_FLAG_NO_EXTRA)
    struct.pack_into(dest + "I", out, 4, 0 if to_pc else XBOX_WORD_04)
    if extra:
        out[moved(extra):] = _extra_section(data[extra:], extra, moved(extra), vanilla, to_pc)
    return bytes(out)


def _relative_words(section, start, endian):
    """The section's 32-bit words with the offsets inside it made relative to its start, so the same
    section at another position compares equal."""
    words = struct.unpack(f"{endian}{len(section) // 4}I", section[:len(section) // 4 * 4])
    return [w - start if start <= w < start + len(section) else w for w in words]


def _extra_section(section, input_start, new_start, vanilla, to_pc):
    """The extra section of the converted model: the other platform's original with the offsets
    inside it moved. The section is only converted while the mod leaves it as the game ships it
    (compared apart from where it sits in the file)."""
    if vanilla is None:
        raise SchemaError("model has an extra section (header 0x6c) and the game's copy of the model is "
                          "needed to convert it")
    pc_original, xbox_original = vanilla
    pc_start = struct.unpack_from("<I", pc_original, HEADER_TABLE + 4 * H_EXTRA)[0]
    x_start = struct.unpack_from(">I", xbox_original, HEADER_TABLE + 4 * H_EXTRA)[0]
    given_start, given_original, given_endian = ((x_start, xbox_original, ">") if to_pc else
                                                  (pc_start, pc_original, "<"))
    if not pc_start or not x_start or (_relative_words(given_original[given_start:], given_start, given_endian)
                                       != _relative_words(section, input_start, given_endian)):
        raise SchemaError("the model's extra section (header 0x6c) was changed; converting it is not "
                          "supported yet")
    base_original, base_start, dest = (pc_original, pc_start, "<") if to_pc else (xbox_original, x_start, ">")
    result = bytearray(base_original[base_start:])
    x_section, pc_section = xbox_original[x_start:], pc_original[pc_start:]
    for rel in range(0, len(result) - 3, 4):
        x_word = struct.unpack_from(">I", x_section, rel)[0]
        pc_word = struct.unpack_from("<I", pc_section, rel)[0]
        if x_start <= x_word < len(xbox_original) and pc_word - x_word == pc_start - x_start:  # an offset
            word = struct.unpack_from(dest + "I", result, rel)[0]
            struct.pack_into(dest + "I", result, rel, word - base_start + new_start)
    return bytes(result)


def _index_gap(parse, data_end, length):
    """Zero bytes between the end of an index buffer and the next block the parser knows (at most
    INDEX_BLOCK_PAD - 1): they pad the buffer and move with it."""
    starts = [start for start, size, _ in parse.blocks if size and start >= data_end]
    gap = min(starts, default=length) - data_end
    tail = parse.data[data_end:data_end + gap]
    return gap if 0 < gap < INDEX_BLOCK_PAD and not any(tail) else 0


def _assemble(swapped, parse, new_index, new_ranges, e):
    """Rebuild the file in byte order e with the new index buffers; returns (bytes, position mapper).

    A resized index buffer grows or shrinks by the smallest amount that keeps every later block at
    the same position modulo INDEX_BLOCK_PAD, counting the zero padding behind the buffer.
    """
    h = parse.h
    blocks = []  # (start, buffer bytes + padding, vertex header index)
    for i, vh in enumerate(parse.vertex_headers):
        if vh["index_count"]:
            end = vh["index_offset"] + 2 * vh["index_count"]
            blocks.append((vh["index_offset"], 2 * vh["index_count"] + _index_gap(parse, end, len(parse.data)), i))
    blocks.sort()

    def new_length(length, i):
        size = 2 * len(new_index[i])
        return size + (length - size) % INDEX_BLOCK_PAD

    def moved(position):
        shift = 0
        for start, length, i in blocks:
            if start + length <= position and position > start:
                shift += new_length(length, i) - length
        return position + shift

    out, prev = bytearray(), 0
    for start, length, i in blocks:
        out += swapped[prev:start]
        data = struct.pack(f"{e}{len(new_index[i])}H", *new_index[i])
        out += data + b"\0" * (new_length(length, i) - len(data))
        prev = start + length
    out += swapped[prev:]
    for field in parse.offset_fields:
        target = moved(field)
        value = struct.unpack_from(e + "I", swapped, field)[0]
        struct.pack_into(e + "I", out, target, moved(value))
    for i, vh in enumerate(parse.vertex_headers):
        struct.pack_into(e + "I", out, moved(vh["pos"]) + 24, len(new_index[i]))
    batch_table = moved(h[H_BATCHES])
    for i, (start, count) in new_ranges.items():
        struct.pack_into(e + "I", out, batch_table + BATCH_SIZE * i + 8, start)  # index start
        struct.pack_into(e + "I", out, batch_table + BATCH_SIZE * i + 16, count)  # index count
    return out, moved


def _batch_triangles(data, parse, endian, strip):
    """Triangles of every batch, each rotated to start at its smallest index, sorted per batch."""
    h = parse.h
    out = []
    for i in range(h[H_BATCH_COUNT]):
        vh, _, start, _, count = struct.unpack_from(endian + "5I", data, h[H_BATCHES] + BATCH_SIZE * i)
        at = parse.vertex_headers[vh]["index_offset"] + 2 * start
        indices = struct.unpack_from(f"{endian}{count}H", data, at)
        if strip:
            tris = strip_to_triangles(indices)
        else:
            tris = [t for t in (tuple(indices[j:j + 3]) for j in range(0, count - 2, 3)) if len(set(t)) == 3]
        out.append(sorted(min(t[k:] + t[:k] for k in range(3)) for t in tris))
    return out


def verify_pc_to_360(pc, out):
    """The 360 strips must draw exactly the PC triangles, batch by batch."""
    source, result = _Parse(pc, "<").run(), _Parse(out, ">").run()
    if len(source.vertex_headers) != len(result.vertex_headers):
        raise VerifyError("the converted model has a different number of vertex buffers")
    if _batch_triangles(pc, source, "<", False) != _batch_triangles(out, result, ">", True):
        raise VerifyError("the converted model's strips do not draw the PC triangles")


def verify_360_to_pc(x360, out):
    """The PC triangle lists must be exactly the triangles the 360 strips draw, batch by batch."""
    source, result = _Parse(x360, ">").run(), _Parse(out, "<").run()
    if len(source.vertex_headers) != len(result.vertex_headers):
        raise VerifyError("the converted model has a different number of vertex buffers")
    if _batch_triangles(x360, source, ">", True) != _batch_triangles(out, result, "<", False):
        raise VerifyError("the converted model's triangles are not the ones the 360 strips draw")


def batch_strips(x360):
    """{batch index: index list} of a 360 model, as the game stores it (pass to pc_to_360 as strips)."""
    parse = _Parse(x360, ">").run()
    h = parse.h
    out = {}
    for i in range(h[H_BATCH_COUNT]):
        vh, _, start, _, count = struct.unpack_from(">5I", x360, h[H_BATCHES] + BATCH_SIZE * i)
        out[i] = list(struct.unpack_from(f">{count}H", x360, parse.vertex_headers[vh]["index_offset"] + 2 * start))
    return out


def reusable_strips(data, pc_original, x360_original):
    """The game's own 360 strips for every batch whose PC triangle list the mod did not change, so
    untouched geometry converts to the same bytes the game ships. {} when the layouts differ."""
    try:
        mine, theirs = _Parse(data, "<").run(), _Parse(pc_original, "<").run()
        strips = batch_strips(x360_original)
        if mine.h[H_BATCH_COUNT] != theirs.h[H_BATCH_COUNT] or len(strips) != mine.h[H_BATCH_COUNT]:
            return {}
        original = _batch_lists(pc_original, theirs)
        return {i: strips[i] for i, indices in _batch_lists(data, mine).items() if indices == original[i]}
    except (SchemaError, struct.error):
        return {}


def _batch_lists(data, parse):
    """{batch index: index list} of a PC model."""
    h = parse.h
    out = {}
    for i in range(h[H_BATCH_COUNT]):
        vh, _, start, _, count = struct.unpack_from("<5I", data, h[H_BATCHES] + BATCH_SIZE * i)
        out[i] = struct.unpack_from(f"<{count}H", data, parse.vertex_headers[vh]["index_offset"] + 2 * start)
    return out


def _convert(piece):
    both = piece.pc_original and piece.x360_original
    vanilla = (piece.pc_original, piece.x360_original) if both else None
    strips = reusable_strips(piece.data, piece.pc_original, piece.x360_original) if both else None
    return pc_to_360(piece.data, vanilla, strips)


def _verify(piece, out):
    try:
        verify_pc_to_360(piece.data, out)
    except VerifyError as err:
        raise VerifyError(f"{piece.name}: {err}") from err


FORMATS = (Format("wmb", ("wmb",), CONVERT, "model_layout", convert=_convert, verify=_verify, align=4096),)
