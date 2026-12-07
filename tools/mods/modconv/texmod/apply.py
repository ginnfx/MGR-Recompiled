"""Put TexMod DDS pixels into the 360 game textures and rebuild the archives they live in.

The 360 data is used even when the PC game is installed: some PC textures are bigger than
their 360 versions, and the game only has memory for the 360 sizes. A pack entry replaces
one texture; when the pack only carries the top mip and the size and format match
the vanilla texture, the vanilla lower mips are kept. A pack texture bigger than the game
texture is used from the first of its mips that fits (the 360 game has no memory for more).
A 32-bit or mip-less pack texture is turned into the game texture's format, downscaled and
given mips as needed.
"""
import struct
from dataclasses import dataclass, field

from .. import formats
from ..formats import dat, dxt, texture, xenos

TEXTURE_ALIGN = texture.TEXTURE_ALIGN
# A pack texture may use no more 360 memory than the game texture it replaces. The game has
# no room for bigger ones: the prologue stays on LOADING with HD CHARACTER as is
# (pl1010.dtt 3 -> 29 MB) and even with every texture capped at 4x (3 -> 6 MB).
MEMORY_BUDGET = 1
# Re-encoding decodes the texture to float arrays (about 50 bytes a pixel); 4096 x 4096 is the cap.
MAX_ENCODE_PIXELS = 1 << 24


@dataclass(frozen=True)
class Applied:
    name: str
    status: str
    reason: str = ""


@dataclass
class _State:
    ok: int = 0
    skipped: list = field(default_factory=list)


def _with_vanilla_mips(new, vanilla):
    """A one-level pack texture of the vanilla size and format takes the vanilla lower mips."""
    if len(new.levels) == 1 and vanilla.fmt.xenos_id == new.fmt.xenos_id and \
            (vanilla.width, vanilla.height) == (new.width, new.height):
        return texture.Dds(new.width, new.height, new.fmt, vanilla.max_level,
                           (new.levels[0],) + vanilla.levels[1:])
    return new


def _memory(dds):
    return xenos.texture_layout(dds.width, dds.height, dds.fmt, dds.max_level).total_size


def _trim_mips(new, max_level):
    """The texture without the low mips past max_level."""
    if new.max_level <= max_level:
        return new
    return texture.Dds(new.width, new.height, new.fmt, max_level, new.levels[:max_level + 1])


def _fit(new, vanilla, name):
    """The largest version of the pack texture within the memory budget.

    Low mips the game texture does not have are dropped before any resolution is.
    """
    limit = MEMORY_BUDGET * _memory(vanilla)
    while _memory(new) > limit:
        trimmed = _trim_mips(new, vanilla.max_level)
        if _memory(trimmed) <= limit:
            return trimmed
        if len(new.levels) == 1:
            raise texture.TextureError(
                f"{name}: {new.width}x{new.height} is too big for the 360 game ({vanilla.width}x{vanilla.height}) "
                f"and the pack has no smaller mip")
        new = texture.Dds(max(1, new.width >> 1), max(1, new.height >> 1), new.fmt, new.max_level - 1,
                          new.levels[1:])
    return new


def _needs_encoding(new, vanilla):
    """True for a 32-bit pack texture over a DXT one, and for a mip-less one that has to
    shrink or needs mips."""
    if vanilla.fmt not in dxt.ENCODABLE or new.fmt not in dxt.ENCODABLE:
        return False
    if new.fmt == xenos.A8R8G8B8 and vanilla.fmt != xenos.A8R8G8B8:
        return True
    return len(new.levels) == 1 and (vanilla.max_level > 0 or _memory(new) > MEMORY_BUDGET * _memory(vanilla))


def _encode(new, vanilla, name):
    """The pack texture in the vanilla format, at the largest size within the memory budget.

    Pack mips are the source where it has them (kept byte for byte when already in that
    format); the rest are box filtered from the level above.
    """
    if new.width * new.height > MAX_ENCODE_PIXELS:
        raise texture.TextureError(f"{name}: {new.width}x{new.height} is too big to resize here "
                                   f"(at most {MAX_ENCODE_PIXELS} pixels)")
    limit = MEMORY_BUDGET * _memory(vanilla)
    width, height, skip = new.width, new.height, 0
    while True:
        max_level = min(vanilla.max_level, max(width, height).bit_length() - 1)
        if xenos.texture_layout(width, height, vanilla.fmt, max_level).total_size <= limit:
            break
        if width == 1 and height == 1:
            raise texture.TextureError(f"{name}: no size of the pack texture fits the 360 game")
        width, height, skip = max(1, width >> 1), max(1, height >> 1), skip + 1
    levels, image = [], None
    for number in range(skip + max_level + 1):
        if number < len(new.levels):
            image = dxt.decode(new.levels[number], max(1, new.width >> number), max(1, new.height >> number),
                               new.fmt)
        else:
            image = dxt.halve(image)
        if number < skip:
            continue
        keep = number < len(new.levels) and new.fmt == vanilla.fmt
        levels.append(new.levels[number] if keep else dxt.encode(image, vanilla.fmt))
    return texture.Dds(width, height, vanilla.fmt, max_level, tuple(levels))


def _xbox_replacement(entry_dds, info, original, name):
    """(360 header, tiled data) of the pack texture, keeping vanilla lower mips when they fit."""
    vanilla = texture.parse_xbox_texture(info, original, name)
    new = _with_vanilla_mips(texture.parse_dds(entry_dds, name), vanilla)
    if _needs_encoding(new, vanilla):
        new = _encode(texture.opaque_if_undeclared(entry_dds, new), vanilla, name)
    else:
        new = _fit(new, vanilla, name)
    layout = xenos.texture_layout(new.width, new.height, new.fmt, new.max_level)
    info, blob = texture.xbox_header(new, layout), xenos.tile_texture(list(new.levels), layout)
    if texture.parse_xbox_texture(info, blob, name).levels != new.levels:
        raise texture.TextureError(f"{name}: the rebuilt 360 texture does not read back to the pack texture")
    return info, blob


def _rebuild_list(table, source, name, replacements, start):
    """(new WtaTable, [(offset, blob)], end, {texture number: skip reason}) for a 360 table."""
    chunks, infos, offsets, sizes, skipped, cursor = [], [], [], [], {}, start
    for number, (offset, size) in enumerate(zip(table.offsets, table.sizes)):
        info, blob = table.infos[number], source[offset:offset + size]
        if number in replacements:
            try:
                info, blob = _xbox_replacement(replacements[number], info, blob, f"{name} texture {number}")
            except Exception as err:  # one bad texture must not skip the whole table
                skipped[number] = str(err) if isinstance(err, texture.TextureError) else \
                    f"{name} texture {number}: damaged ({type(err).__name__}: {err})"
        chunks.append((cursor, blob))
        infos.append(info)
        offsets.append(cursor)
        sizes.append(len(blob))
        cursor = xenos.align(cursor + len(blob), TEXTURE_ALIGN)
    end = offsets[-1] + sizes[-1] if offsets else start
    return texture.WtaTable(tuple(offsets), tuple(sizes), table.flags, table.ids, tuple(infos)), chunks, end, skipped


def _rebuild_pair(table_bytes, data_bytes, name, replacements):
    """360 WTA + WTP: (WTA bytes, WTP bytes, {texture number: skip reason})."""
    new_table, chunks, end, skipped = _rebuild_list(
        texture.parse_wta(table_bytes, ">"), data_bytes, name, replacements, 0)
    wtp = bytearray(xenos.align(end, TEXTURE_ALIGN) if chunks else 0)
    for offset, blob in chunks:
        wtp[offset:offset + len(blob)] = blob
    return texture.build_wta(new_table, ">", True), bytes(wtp), skipped


def _rebuild_wtb(data, name, replacements):
    """360 WTB (table and data in one file): (WTB bytes, {texture number: skip reason})."""
    table = texture.parse_wta(data, ">")
    start = xenos.align(len(texture.build_wta(table, ">", True)), TEXTURE_ALIGN)
    new_table, chunks, end, skipped = _rebuild_list(table, data, name, replacements, start)
    out = bytearray(end)
    header = texture.build_wta(new_table, ">", True)
    out[:len(header)] = header
    for offset, blob in chunks:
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


def _write(archive, changes, align_for):
    children = tuple(dat.Child(child.name, child.ext, changes.get(child.name, child.data))
                     for child in archive.children)
    out = dat.write(dat.DatArchive(archive.endian, children, archive.layout), archive.endian, align_for)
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


def apply(entries, index, game):
    """({archive path: rebuilt 360 bytes}, [Applied]) for the entries the index knows.

    game is the 360 CpkSet the index was built from; the rebuilt archives are ready for the
    mod folder.
    """
    align_for = formats.registry().align_for  # 360 child alignment
    groups = {}
    states = {}
    for entry in entries:
        states.setdefault(entry.name, _State())
        targets = index.get(entry.hash_value)
        if not targets:
            states[entry.name].skipped.append("no game texture has this hash")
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
            archives[table_archive] = _parse(game, table_archive)
        table_child = _child(archives[table_archive], table_name)
        replacements, winners = {}, {}
        for target, dds, entry_name in items:
            if target.texture in winners:  # the later entry wins; say so for the earlier one
                states[winners[target.texture]].skipped.append(
                    f"{entry_name} replaces the same texture ({table_name} texture {target.texture})")
            replacements[target.texture], winners[target.texture] = dds, entry_name
        try:
            if example.data_archive == table_archive and example.data == table_name:
                new_table, skipped = _rebuild_wtb(table_child.data, table_name, replacements)
                rebuilt = {(table_archive, table_name): new_table}
            else:
                if example.data_archive not in archives:
                    archives[example.data_archive] = _parse(game, example.data_archive)
                data_child = _child(archives[example.data_archive], example.data)
                new_table, new_data, skipped = _rebuild_pair(
                    table_child.data, data_child.data, table_name, replacements)
                rebuilt = {(table_archive, table_name): new_table, (example.data_archive, example.data): new_data}
        except Exception as err:
            skipped, rebuilt = {target.texture: str(err) for target, _, _ in items}, {}
        if len(skipped) < len(replacements):  # nothing went in: leave the archives alone
            for (path, child), data in rebuilt.items():
                changes.setdefault(path, {})[child] = data
        for target, _, entry_name in items:
            if winners[target.texture] != entry_name:
                continue
            if target.texture in skipped:
                states[entry_name].skipped.append(skipped[target.texture])
            else:
                done.append((entry_name, target))

    written, failed = {}, {}
    for path, replaced in changes.items():
        try:
            written[path] = _write(archives[path], replaced, align_for)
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
