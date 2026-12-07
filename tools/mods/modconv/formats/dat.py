"""PlatinumGames DAT/DTT container: read and write in either byte order.

Layout (measured on 360 and PC copies of the same archives, which share every offset):
  0x00 "DAT\\0", u32 count, u32 positions_off, u32 extensions_off, u32 names_off,
  u32 sizes_off, u32 hashmap_off, u32 0
  positions: u32[count]; extensions: char[4][count]; names: u32 name_len + char[name_len][count];
  sizes: u32[count]; hash map: u32 pre_hash_shift, u32 buckets_off, u32 hashes_off,
  u32 indices_off (relative to the hash map), u16 buckets[], u32 hashes[], u16 indices[].
Only the numeric fields change with byte order; names and extensions are plain bytes.
"""
import struct
import zlib
from dataclasses import dataclass, field

from ..registry import CONTAINER, ConvertError, Format, VerifyError

MAGIC = b"DAT\0"
HEADER_SIZE = 32
HASHMAP_HEADER_SIZE = 16
CHILD_ALIGN = 16
FILE_ALIGN = 2048
HASH_MASK = 0x7FFFFFFF
MIN_SHIFT = 24  # 128 buckets
MAX_SHIFT = 30  # 2 buckets


class DatError(ConvertError):
    """The archive cannot be read as a DAT/DTT."""


@dataclass(frozen=True)
class Child:
    name: str
    ext: str
    data: bytes


@dataclass(frozen=True)
class Layout:
    """Where an existing archive put things, so a rewrite can keep them byte for byte."""
    positions_off: int
    extensions_off: int
    names_off: int
    sizes_off: int
    hashmap_off: int
    name_len: int
    offsets: tuple
    hashmap: bytes  # hash map as stored, in the source byte order
    total_size: int
    tail: bytes = b""  # bytes between the last child and the end (normally zero padding)


@dataclass(frozen=True)
class DatArchive:
    endian: str  # ">" or "<"
    children: tuple
    layout: Layout = field(default=None, compare=False)

    def child(self, name):
        for c in self.children:
            if c.name.lower() == name.lower():
                return c
        return None


def is_dat(data):
    return len(data) >= HEADER_SIZE and data[:4] == MAGIC


def detect_endian(data):
    """Positions always follow the 32-byte header, so its offset field tells the byte order."""
    if struct.unpack(">I", data[8:12])[0] == HEADER_SIZE:
        return ">"
    if struct.unpack("<I", data[8:12])[0] == HEADER_SIZE:
        return "<"
    raise DatError("DAT header: positions offset is not 0x20 in either byte order")


def _check_region(data, name, offset, size):
    if offset < 0 or size < 0 or offset + size > len(data):
        raise DatError(f"DAT {name} table (0x{offset:x}, {size} bytes) is outside the {len(data)}-byte archive")


def parse(data):
    """Read a DAT/DTT; every damaged-file failure is a DatError."""
    if not is_dat(data):
        raise DatError("not a DAT/DTT archive")
    try:
        return _parse(data)
    except (struct.error, IndexError, UnicodeDecodeError, OverflowError) as err:
        raise DatError(f"DAT archive is damaged ({type(err).__name__}: {err})") from err


def _parse(data):
    e = detect_endian(data)
    count, pos_off, ext_off, name_off, size_off, hash_off = struct.unpack(e + "6I", data[4:28])
    if count == 0:
        hash_end = _hashmap_end(data, e, hash_off, 0) if hash_off else hash_off
        name_len = struct.unpack(e + "I", data[name_off:name_off + 4])[0] if name_off + 4 <= len(data) else 0
        layout = Layout(pos_off, ext_off, name_off, size_off, hash_off, name_len, (),
                        data[hash_off:hash_end], len(data))
        return DatArchive(e, (), layout)
    _check_region(data, "position", pos_off, 4 * count)
    _check_region(data, "extension", ext_off, 4 * count)
    _check_region(data, "size", size_off, 4 * count)
    _check_region(data, "name", name_off, 4)
    offsets = struct.unpack(e + f"{count}I", data[pos_off:pos_off + 4 * count])
    sizes = struct.unpack(e + f"{count}I", data[size_off:size_off + 4 * count])
    name_len = struct.unpack(e + "I", data[name_off:name_off + 4])[0]
    _check_region(data, "name", name_off + 4, name_len * count)
    children = []
    for i in range(count):
        ext = data[ext_off + 4 * i:ext_off + 4 * i + 4].split(b"\0")[0].decode("ascii")
        raw = data[name_off + 4 + name_len * i:name_off + 4 + name_len * (i + 1)]
        name = raw.split(b"\0")[0].decode("ascii")
        end = offsets[i] + sizes[i]
        if end > len(data):
            raise DatError(f"DAT child {name} runs past the end of the archive")
        children.append(Child(name, ext, data[offsets[i]:end]))
    hash_end = _hashmap_end(data, e, hash_off, count) if hash_off else hash_off
    last_end = max(o + s for o, s in zip(offsets, sizes))
    layout = Layout(pos_off, ext_off, name_off, size_off, hash_off, name_len, tuple(offsets),
                    data[hash_off:hash_end] if hash_off else b"", len(data), data[last_end:])
    return DatArchive(e, tuple(children), layout)


def _hashmap_end(data, e, hash_off, count):
    _, _, _, indices_off = struct.unpack(e + "4I", data[hash_off:hash_off + HASHMAP_HEADER_SIZE])
    return hash_off + indices_off + 2 * count


def swap_hashmap(raw, src, dst, count):
    """Re-encode a stored hash map from byte order src to dst."""
    if not raw or src == dst:
        return raw
    shift, buckets_off, hashes_off, indices_off = struct.unpack(src + "4I", raw[:16])
    n_buckets = (hashes_off - buckets_off) // 2
    out = bytearray(struct.pack(dst + "4I", shift, buckets_off, hashes_off, indices_off))
    out += raw[16:buckets_off]
    out += _swap_array(raw[buckets_off:buckets_off + 2 * n_buckets], src, dst, "H")
    out += raw[buckets_off + 2 * n_buckets:hashes_off]
    out += _swap_array(raw[hashes_off:hashes_off + 4 * count], src, dst, "I")
    out += raw[hashes_off + 4 * count:indices_off]
    out += _swap_array(raw[indices_off:indices_off + 2 * count], src, dst, "H")
    return bytes(out)


def _swap_array(raw, src, dst, code):
    n = len(raw) // struct.calcsize(code)
    return struct.pack(dst + f"{n}{code}", *struct.unpack(src + f"{n}{code}", raw))


def name_hash(name):
    return zlib.crc32(name.lower().encode("ascii")) & HASH_MASK


def build_hashmap(names, endian, shift):
    """Hash map as the game reads it: bucket = hash >> shift, entries sorted by bucket."""
    count = len(names)
    n_buckets = 1 << (31 - shift)
    hashed = sorted(((name_hash(n) >> shift, name_hash(n), i) for i, n in enumerate(names)),
                    key=lambda t: (t[0], t[2]))
    buckets = [0xFFFF] * n_buckets
    for pos, (bucket, _, _) in enumerate(hashed):
        if buckets[bucket] == 0xFFFF:
            buckets[bucket] = pos
    buckets_off = HASHMAP_HEADER_SIZE
    hashes_off = buckets_off + 2 * n_buckets
    indices_off = hashes_off + 4 * count
    out = struct.pack(endian + "4I", shift, buckets_off, hashes_off, indices_off)
    out += struct.pack(endian + f"{n_buckets}H", *buckets)
    out += struct.pack(endian + f"{count}I", *(h for _, h, _ in hashed))
    out += struct.pack(endian + f"{count}H", *(i for _, _, i in hashed))
    return out


def default_shift(count):
    """Shift the original packer used (measured): buckets = largest power of two <= count,
    clamped to 2..128, i.e. shift = 31 - log2(buckets) in 24..30."""
    log2 = max(count, 1).bit_length() - 1
    return min(MAX_SHIFT, max(MIN_SHIFT, 31 - log2))


def _align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def write(archive, endian, align_for=None):
    """Serialize archive in byte order endian.

    When archive.layout is set and every child still fits its original slot, the original
    offsets, hash map and total size are kept, so an unchanged archive round-trips exactly.
    Otherwise children after the first one that grew are packed again (align_for(ext) or 16).
    """
    children = archive.children
    layout = archive.layout
    if layout is not None and len(layout.offsets) == len(children):
        return _write_with_layout(archive, endian, align_for)
    return _write_fresh(children, endian, align_for)


def _table_sizes(children):
    name_len = max((len(c.name) for c in children), default=0) + 1
    return name_len


def _write_fresh(children, endian, align_for):
    count = len(children)
    name_len = _table_sizes(children)
    pos_off = HEADER_SIZE
    ext_off = pos_off + 4 * count
    name_off = ext_off + 4 * count
    size_off = _align(name_off + 4 + name_len * count, 4)
    hash_off = size_off + 4 * count
    hashmap = build_hashmap([c.name for c in children], endian, default_shift(count)) if count else b""
    data_start = _align(hash_off + len(hashmap), CHILD_ALIGN)
    offsets, cursor = [], data_start
    for c in children:
        if not c.data:
            offsets.append(0)  # the original packer stores empty children at offset 0
            continue
        cursor = _align(cursor, align_for(c.ext) if align_for else CHILD_ALIGN)
        offsets.append(cursor)
        cursor += len(c.data)
    layout = Layout(pos_off, ext_off, name_off, size_off, hash_off, name_len, tuple(offsets),
                    hashmap, _align(cursor, FILE_ALIGN))
    return _serialize(children, endian, layout, endian)


def _write_with_layout(archive, endian, align_for):
    layout = archive.layout
    children = archive.children
    if _fits_original_slots(children, layout):
        return _serialize(children, endian, layout, archive.endian)
    offsets, cursor = [], min((o for o in layout.offsets if o), default=0)
    for c in children:
        if not c.data:
            offsets.append(0)
            continue
        cursor = _align(cursor, align_for(c.ext) if align_for else CHILD_ALIGN)
        offsets.append(cursor)
        cursor += len(c.data)
    layout = Layout(layout.positions_off, layout.extensions_off, layout.names_off,
                    layout.sizes_off, layout.hashmap_off, layout.name_len, tuple(offsets),
                    layout.hashmap, _align(cursor, FILE_ALIGN))
    return _serialize(children, endian, layout, archive.endian)


def _fits_original_slots(children, layout):
    """True when every child fits between its stored offset and the next stored child."""
    starts = sorted(o for o, c in zip(layout.offsets, children) if c.data)
    for offset, c in zip(layout.offsets, children):
        if not c.data:
            continue
        later = [o for o in starts if o > offset]
        limit = later[0] if later else layout.total_size
        if offset + len(c.data) > limit:
            return False
    return True


def _serialize(children, endian, layout, hashmap_endian):
    count = len(children)
    out = bytearray(layout.total_size)
    struct.pack_into(endian + "4s7I", out, 0, MAGIC, count, layout.positions_off,
                     layout.extensions_off, layout.names_off, layout.sizes_off,
                     layout.hashmap_off, 0)
    if layout.names_off + 4 <= layout.total_size:
        struct.pack_into(endian + "I", out, layout.names_off, layout.name_len)
    if count:
        struct.pack_into(endian + f"{count}I", out, layout.positions_off, *layout.offsets)
        struct.pack_into(endian + f"{count}I", out, layout.sizes_off, *(len(c.data) for c in children))
    for i, c in enumerate(children):
        out[layout.extensions_off + 4 * i:layout.extensions_off + 4 * i + 4] = c.ext.encode("ascii").ljust(4, b"\0")
        start = layout.names_off + 4 + layout.name_len * i
        out[start:start + layout.name_len] = c.name.encode("ascii").ljust(layout.name_len, b"\0")
        out[layout.offsets[i]:layout.offsets[i] + len(c.data)] = c.data
    if layout.hashmap:
        hashmap = swap_hashmap(layout.hashmap, hashmap_endian, endian, count)
        out[layout.hashmap_off:layout.hashmap_off + len(hashmap)] = hashmap
    if layout.tail and count:
        last_end = max(o + len(c.data) for o, c in zip(layout.offsets, children))
        last_end = max(last_end, layout.hashmap_off + len(layout.hashmap))
        if last_end + len(layout.tail) == layout.total_size:
            out[last_end:] = layout.tail
    return bytes(out)


def verify_written(children, data):
    """The written archive must parse back to exactly these children."""
    parsed = parse(data)
    got = [(c.name, c.data) for c in parsed.children]
    if got != [(c.name, c.data) for c in children]:
        raise VerifyError("the written archive does not read back to the same files")


FORMATS = (Format("dat", ("dat", "dtt", "eff", "eft"), CONTAINER, "nested_archive",
                  "this archive is already in the 360 layout or could not be read as a PC archive", detect=is_dat, align=4096),)
