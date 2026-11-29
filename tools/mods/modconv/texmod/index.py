"""Match TexMod hashes to the PC textures they replace.

A texture is either a WTA/WTP pair (the table in a .dat or .dtt, the DDS data in the
same file or the same-stem .dtt) or a self-contained WTB. The hash is the CRC32 of the
vanilla top mip with the final XOR removed, which is how TexMod names its entries.
"""
import zlib
from dataclasses import dataclass

from ..formats import dat, texture


@dataclass(frozen=True)
class Target:
    table_archive: str
    table: str
    data_archive: str
    data: str
    texture: int
    width: int
    height: int
    fmt: str


def texture_hash(dds):
    return zlib.crc32(dds.levels[0]) ^ 0xFFFFFFFF


def _parse(pc, path):
    if path is None:
        return None
    data = pc.read(path)
    if not data or not dat.is_dat(data):
        return None
    try:
        return dat.parse(data)
    except Exception:
        return None


def _children(archive):
    return {child.name: child for child in archive.children}


def _wtp_child(pc, names, table_archive, archive, child):
    """(archive path, .wtp child) holding this .wta's data, or (None, None)."""
    stem = child.name.rsplit(".", 1)[0]
    same = _children(archive).get(stem + ".wtp")
    if same is not None:
        return table_archive, same
    if not table_archive.endswith(".dat"):
        return None, None
    partner = table_archive[:-4] + ".dtt"
    if partner not in names:
        return None, None
    other = _parse(pc, partner)
    if other is None:
        return None, None
    found = _children(other).get(stem + ".wtp")
    return (partner, found) if found is not None else (None, None)


def _record(index, table_archive, table_child, data_archive, data_child, source):
    try:
        table = texture.parse_wta(table_child.data, "<")
    except Exception:  # short/empty .wtb children and unknown tables are not textures
        return
    for number, (offset, size) in enumerate(zip(table.offsets, table.sizes)):
        try:
            dds = texture.parse_dds(source[offset:offset + size], f"{table_child.name} {number}")
        except texture.TextureError:
            continue
        index.setdefault(texture_hash(dds), []).append(Target(
            table_archive, table_child.name, data_archive, data_child.name, number,
            dds.width, dds.height, dds.fmt.xenos_id))


def build_index(pc):
    """Every PC texture that can be identified by its top-mip hash."""
    names = set(pc.names())
    index = {}
    for path in sorted(name for name in names if name.endswith((".dat", ".dtt"))):
        archive = _parse(pc, path)
        if archive is None:
            continue
        for child in archive.children:
            if child.ext == "wta":
                data_archive, wtp = _wtp_child(pc, names, path, archive, child)
                if wtp is not None:
                    _record(index, path, child, data_archive, wtp, wtp.data)
            elif child.ext == "wtb":
                _record(index, path, child, path, child, child.data)
    return index
