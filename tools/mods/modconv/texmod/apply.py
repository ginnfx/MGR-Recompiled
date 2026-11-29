"""Put TexMod DDS pixels into the PC textures and rebuild the archives they live in.

The result is PC-order .dat/.dtt files, so the normal converter turns them into 360
files. A pack entry replaces one texture; when the pack only carries the top mip and
the size and format match the PC texture, the vanilla lower mips are kept.
"""
import struct
from dataclasses import dataclass, field

from ..formats import dat, texture, xenos

TEXTURE_ALIGN = texture.TEXTURE_ALIGN
DDS_HEADER_SIZE = texture.DDS_HEADER_SIZE
MIPMAPCOUNT_FLAG = 0x20000
COMPLEX_CAPS = 0x8
MIPMAP_CAPS = 0x400000


@dataclass(frozen=True)
class Applied:
    name: str
    status: str
    reason: str = ""


@dataclass
class _State:
    ok: int = 0
    skipped: list = field(default_factory=list)


def _build_dds(header, levels):
    out = bytearray(header[:DDS_HEADER_SIZE])
    if len(levels) > 1:
        struct.pack_into("<I", out, 8, struct.unpack_from("<I", out, 8)[0] | MIPMAPCOUNT_FLAG)
        struct.pack_into("<I", out, 108, struct.unpack_from("<I", out, 108)[0] | COMPLEX_CAPS | MIPMAP_CAPS)
    struct.pack_into("<I", out, 28, len(levels))
    for level in levels:
        out += level
    return bytes(out)


def _replacement_dds(entry_dds, vanilla_bytes, name):
    """The pack texture, keeping the vanilla lower mips when the size and format match."""
    new = texture.parse_dds(entry_dds, name)
    levels = new.levels
    if len(new.levels) == 1:
        try:
            vanilla = texture.parse_dds(vanilla_bytes, name)
        except texture.TextureError:
            vanilla = None
        if vanilla is not None and vanilla.fmt == new.fmt and \
                (vanilla.width, vanilla.height) == (new.width, new.height):
            levels = (new.levels[0],) + vanilla.levels[1:]
    return _build_dds(entry_dds, levels)


def _place(blobs, start):
    offsets, cursor = [], start
    for blob in blobs:
        offsets.append(cursor)
        cursor = xenos.align(cursor + len(blob), TEXTURE_ALIGN)
    return offsets


def _rebuild_pair(table_bytes, data_bytes, name, replacements):
    """(WTA bytes, WTP bytes, {texture number: skip reason})."""
    table = texture.parse_wta(table_bytes, "<")
    blobs, skipped = [], {}
    for number, (offset, size) in enumerate(zip(table.offsets, table.sizes)):
        original = data_bytes[offset:offset + size]
        if number in replacements:
            try:
                blobs.append(_replacement_dds(replacements[number], original, f"{name} texture {number}"))
                continue
            except texture.TextureError as err:
                skipped[number] = str(err)
        blobs.append(original)
    offsets = _place(blobs, 0)
    sizes = [len(blob) for blob in blobs]
    new_table = texture.WtaTable(tuple(offsets), tuple(sizes), table.flags, table.ids, ())
    wtp = bytearray(offsets[-1] + sizes[-1] if blobs else 0)
    for offset, blob in zip(offsets, blobs):
        wtp[offset:offset + len(blob)] = blob
    return texture.build_wta(new_table, "<", False), bytes(wtp), skipped


def _rebuild_wtb(data, name, replacements):
    """(WTB bytes, {texture number: skip reason})."""
    table = texture.parse_wta(data, "<")
    blobs, skipped = [], {}
    for number, (offset, size) in enumerate(zip(table.offsets, table.sizes)):
        original = data[offset:offset + size]
        if number in replacements:
            try:
                blobs.append(_replacement_dds(replacements[number], original, f"{name} texture {number}"))
                continue
            except texture.TextureError as err:
                skipped[number] = str(err)
        blobs.append(original)
    header_len = len(texture.build_wta(
        texture.WtaTable(table.offsets, table.sizes, table.flags, table.ids, ()), "<", False))
    start = xenos.align(max(header_len, table.offsets[0] if table.offsets else 0), TEXTURE_ALIGN)
    offsets = _place(blobs, start)
    sizes = [len(blob) for blob in blobs]
    new_table = texture.WtaTable(tuple(offsets), tuple(sizes), table.flags, table.ids, ())
    header = texture.build_wta(new_table, "<", False)
    out = bytearray(offsets[-1] + sizes[-1] if blobs else 0)
    out[:len(header)] = header
    for offset, blob in zip(offsets, blobs):
        out[offset:offset + len(blob)] = blob
    return bytes(out), skipped


def _parse(pc, path):
    data = pc.read(path)
    if not data or not dat.is_dat(data):
        raise texture.TextureError(f"{path}: not a DAT archive")
    return dat.parse(data)


def _child(archive, name):
    for child in archive.children:
        if child.name == name:
            return child
    raise texture.TextureError(f"{name} is not in the archive")


def _write(archive, changes):
    children = tuple(dat.Child(child.name, child.ext, changes.get(child.name, child.data))
                     for child in archive.children)
    out = dat.write(dat.DatArchive(archive.endian, children, archive.layout), archive.endian)
    dat.verify_written(children, out)
    return out


def _fail_partners(done, failed):
    """A table and its texture data are written together or not at all.

    When one archive of a pair fails, its partner is dropped too, which can fail
    further pairs that share that partner; repeat until nothing changes.
    """
    changed = True
    while changed:
        changed = False
        for _, target in done:
            pair = (target.table_archive, target.data_archive)
            reason = next((failed[path] for path in pair if path in failed), None)
            for path in pair:
                if reason and path not in failed:
                    failed[path] = reason
                    changed = True


def apply(entries, index, pc):
    """({archive path: rebuilt PC bytes}, [Applied]) for the entries the index knows."""
    groups = {}
    states = {}
    for entry in entries:
        states.setdefault(entry.name, _State())
        targets = index.get(entry.hash_value)
        if not targets:
            states[entry.name].skipped.append("no PC texture has this hash")
            continue
        for target in targets:
            groups.setdefault((target.table_archive, target.table), []).append(
                (target, entry.dds, entry.name))

    archives = {}
    changes = {}
    done = []  # (entry name, target) rebuilt in memory, applied once its archives are written
    for (table_archive, table_name), items in groups.items():
        example = items[0][0]
        if table_archive not in archives:
            archives[table_archive] = _parse(pc, table_archive)
        table_child = _child(archives[table_archive], table_name)
        replacements = {target.texture: dds for target, dds, _ in items}
        try:
            if example.data_archive == table_archive and example.data == table_name:
                new_table, skipped = _rebuild_wtb(table_child.data, table_name, replacements)
                changes.setdefault(table_archive, {})[table_name] = new_table
            else:
                if example.data_archive not in archives:
                    archives[example.data_archive] = _parse(pc, example.data_archive)
                data_child = _child(archives[example.data_archive], example.data)
                new_table, new_data, skipped = _rebuild_pair(
                    table_child.data, data_child.data, table_name, replacements)
                changes.setdefault(table_archive, {})[table_name] = new_table
                changes.setdefault(example.data_archive, {})[example.data] = new_data
        except Exception as err:
            skipped = {target.texture: str(err) for target, _, _ in items}
        for target, _, entry_name in items:
            if target.texture in skipped:
                states[entry_name].skipped.append(skipped[target.texture])
            else:
                done.append((entry_name, target))

    written, failed = {}, {}
    for path, replaced in changes.items():
        try:
            written[path] = _write(archives[path], replaced)
        except Exception as err:
            failed[path] = f"{path}: {err}"
    _fail_partners(done, failed)
    outputs = {path: data for path, data in written.items() if path not in failed}
    for entry_name, target in done:
        reason = failed.get(target.table_archive) or failed.get(target.data_archive)
        if reason:
            states[entry_name].skipped.append(reason)
        else:
            states[entry_name].ok += 1

    results = []
    for entry in entries:
        state = states[entry.name]
        if state.ok and not state.skipped:
            results.append(Applied(entry.name, "applied", f"{state.ok} texture(s)"))
        elif state.ok:
            results.append(Applied(entry.name, "partial", f"{state.ok} applied, {len(state.skipped)} skipped: {state.skipped[0]}"))
        else:
            results.append(Applied(entry.name, "skipped", state.skipped[0] if state.skipped else "not applied"))
    return outputs, results
