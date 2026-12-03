"""Match TexMod hashes to the game textures they replace.

A texture is either a WTA/WTP pair (the table in a .dat or .dtt, the data in the same
file or the same-stem .dtt) or a self-contained WTB. The hash is the CRC32 of the
vanilla top mip (linear PC block order) with the final XOR removed, which is how TexMod
names its entries. The PC game stores that top mip as DDS; the 360 game stores the same
blocks tiled, so the 360 data is enough to match them.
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


def _xbox_textures(table_child, source):
    """(number, Dds) of every 360 texture in a table, de-tiled to PC block order."""
    table = texture.parse_wta(table_child.data, ">")
    for number, (offset, size) in enumerate(zip(table.offsets, table.sizes)):
        if number >= len(table.infos):
            return
        try:
            yield number, texture.parse_xbox_texture(table.infos[number], source[offset:offset + size],
                                                     f"{table_child.name} {number}")
        except texture.TextureError:
            continue


def _record(index, textures, table_archive, table_child, data_archive, data_child, source):
    try:
        found = list(textures(table_child, source))
    except Exception:  # short/empty .wtb children and unknown tables are not textures
        return
    for number, dds in found:
        index.setdefault(texture_hash(dds), []).append(Target(
            table_archive, table_child.name, data_archive, data_child.name, number,
            dds.width, dds.height, dds.fmt.xenos_id))


def _build(source, textures):
    names = set(source.names())
    index = {}
    for path in sorted(name for name in names if name.endswith((".dat", ".dtt"))):
        archive = _parse(source, path)
        if archive is None:
            continue
        for child in archive.children:
            if child.ext == "wta":
                data_archive, wtp = _wtp_child(source, names, path, archive, child)
                if wtp is not None:
                    _record(index, textures, path, child, data_archive, wtp, wtp.data)
            elif child.ext == "wtb":
                _record(index, textures, path, child, path, child, child.data)
    return index


def build_index(x360):
    """Every 360 texture that can be identified by its top-mip hash.

    Measured on the HD packs with base data: HD SHADOW 20/20, HD MAP 98/105, HD CHARACTER
    61/102; with the title update and DLC archives added: MAP 101, CHARACTER 83. The rest are
    half size or redrawn on 360.
    """
    return _build(x360, _xbox_textures)
