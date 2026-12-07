"""Convert a PC mod's files to 360 files with a report item for each piece.

Archives are walked child by child. A child the mod left as PC vanilla is replaced by the 360
original (reused); a changed child is converted by its registered format and checked by the
format's verify step; anything else keeps the 360 original and is reported as failed.
"""
from . import report as rp
from .formats import dat
from .formats.passthrough import SAME_REASON
from .registry import CONTAINER, CONVERT, SAME, SKIP, UNSUPPORTED, ConvertError, PairFormat, Piece, extension

DAMAGED_KIND = "damaged_file"
PC_HINT = " (install the PC game to let the converter tell unchanged files apart)"


def damaged_item(name, fmt_name, err, fallback=False):
    """FAILED item for a file that made a parser raise something other than a ConvertError."""
    reason = f"{name}: damaged or unreadable ({type(err).__name__}: {err})"
    if fallback:
        reason += "; the game's original is used"
    return rp.Item(name, rp.FAILED, fmt_name, DAMAGED_KIND, reason)


class Pipeline:
    def __init__(self, sources, registry):
        self.sources = sources
        self.registry = registry

    def convert(self, files, read):
        """files: {archive path: host path}; read(host path) -> bytes. Returns ({path: bytes}, items)."""
        archives, outputs, items = {}, {}, []
        for rel, host in sorted(files.items()):
            try:
                data = read(host)
                if dat.is_dat(data):
                    archives[rel] = data
                    continue
                out, item = self._convert_loose(rel, data)
            except Exception as err:  # one damaged file must not stop the rest
                out, item = None, damaged_item(rel, "", err)
            items.append(item)
            if out is not None:
                outputs[rel] = out
        converted, archive_items = self._convert_archives(archives)
        outputs.update(converted)
        return outputs, sorted(items + archive_items, key=lambda i: i.path)

    # --- loose files ----------------------------------------------------------------------------

    def _convert_loose(self, rel, data):
        fmt = self.registry.for_file(rel, data)
        if fmt is None:
            return None, rp.Item(rel, rp.FAILED, kind="unknown_format",
                                 reason=f"{rel}: unknown file type, not converted")
        if fmt.handling == SKIP:
            return None, rp.Item(rel, rp.SKIPPED, fmt.name, reason=fmt.reason)
        if fmt.handling == SAME:
            return data, rp.Item(rel, rp.CONVERTED, fmt.name, reason=fmt.reason)
        if fmt.handling == CONVERT and not self.registry.pair_member(extension(rel)):
            piece = Piece(rel, data, None, self.sources.loose(rel))
            return self._run_format(fmt, piece, None)
        reason = fmt.reason or "this file type is only converted inside its .dat/.dtt archive"
        return None, rp.Item(rel, rp.FAILED, fmt.name, fmt.fail_kind, f"{rel}: {reason}")

    def _run_format(self, fmt, piece, fallback):
        try:
            out = fmt.convert(piece)
            if fmt.verify is not None:
                fmt.verify(piece, out)
            return out, rp.Item(piece.name, rp.CONVERTED, fmt.name)
        except ConvertError as err:
            reason = f"{piece.name}: {err}" if piece.name not in str(err) else str(err)
            if fallback is not None:
                reason += "; the game's original is used"
            return fallback, rp.Item(piece.name, rp.FAILED, fmt.name, fmt.fail_kind, reason)
        except Exception as err:
            return fallback, damaged_item(piece.name, fmt.name, err, fallback is not None)

    # --- archives -------------------------------------------------------------------------------

    def _convert_archives(self, archives):
        parsed, outputs, items = {}, {}, []
        for path, raw in archives.items():
            try:
                parsed[path] = dat.parse(raw)
            except Exception as err:
                items.append(damaged_item(path, "dat", err))
        pairs = self._convert_pairs(parsed)
        for path in sorted(set(parsed) | {p for p, _ in pairs}):
            try:
                data, item = self._convert_archive(path, parsed.get(path), pairs)
            except Exception as err:
                data, item = None, damaged_item(path, "dat", err)
            items.append(item)
            if data is not None:
                outputs[path] = data
        return outputs, items

    def _pc_child(self, path, name):
        return self.sources.child("pc", path, name)

    def _changed(self, path, child, pc_child=None):
        original = (pc_child or (lambda name: self._pc_child(path, name)))(child.name)
        return original is None or original.data != child.data

    def _convert_pairs(self, parsed):
        """Changed pair members (WTA/WTP) -> {(archive path, child name): (360 bytes or None, Item)}."""
        found = {}
        for path, archive in parsed.items():
            if archive.endian != "<":
                continue
            for child in archive.children:
                pair = self.registry.pair_member(child.ext)
                if pair is not None and self._changed(path, child):
                    key = (pair, child.name.rsplit(".", 1)[0])
                    found.setdefault(key, set()).add(path.rsplit(".", 1)[0])
        converted = {}
        for (pair, base), stems in sorted(found.items(), key=lambda kv: kv[0][1]):
            for stem in sorted(stems):
                converted.update(self._convert_pair(parsed, pair, stem, base))
        return converted

    def _find_child(self, parsed, path, name):
        archive = parsed.get(path)
        if archive is not None and archive.endian == "<" and archive.child(name):
            return archive.child(name)
        return self._pc_child(path, name)

    def _locate(self, parsed, stem, homes, name):
        path = next((stem + h for h in homes if self._find_child(parsed, stem + h, name)), None)
        return path, (self._find_child(parsed, path, name) if path else None)

    def _convert_pair(self, parsed, pair, stem, base):
        names = [f"{base}.{ext}" for ext in pair.exts]
        (first_path, first), (second_path, second) = (
            self._locate(parsed, stem, homes, name) for homes, name in zip(pair.homes, names))
        first_path = first_path or stem + pair.homes[0][0]
        second_path = second_path or stem + pair.homes[1][0]
        keys = ((first_path, names[0]), (second_path, names[1]))
        if first is None or second is None:
            missing = names[0] if first is None else names[1]
            fail = rp.Item(base, rp.FAILED, pair.name, "missing_pair",
                           f"{missing} is needed to convert these textures (not in the mod or the PC install)")
            return {k: (None, fail) for k in keys}
        pieces = (Piece(names[0], first.data), Piece(names[1], second.data))
        try:
            outs = pair.convert(*pieces)
            pair.verify(*pieces, *outs)
        except ConvertError as err:
            fail = rp.Item(base, rp.FAILED, pair.name, pair.fail_kind, str(err))
            return {k: (None, fail) for k in keys}
        except Exception as err:
            fail = damaged_item(base, pair.name, err)
            return {k: (None, fail) for k in keys}
        return {k: (out, rp.Item(k[1], rp.CONVERTED, pair.name)) for k, out in zip(keys, outs)}

    def _convert_archive(self, path, archive, pairs):
        base_360 = self.sources.archive("x360", path)
        from_vanilla = archive is None  # only touched through a pair: start from the 360 original
        if from_vanilla:
            if base_360 is None:
                return None, rp.Item(path, rp.FAILED, "dat", "missing_original",
                                     f"{path}: no 360 original to add the converted textures to")
            archive = dat.DatArchive("<", base_360.children)
        if archive.endian == ">":
            return dat.write(archive, ">"), rp.Item(path, rp.CONVERTED, "dat", reason="already a 360 file")
        children, child_items = [], []
        for child in archive.children:
            original = base_360.child(child.name) if base_360 else None
            new, item = self._guarded_child(path, child, original, pairs, from_vanilla)
            child_items.append(item)
            if new is not None:
                children.append(dat.Child(child.name, child.ext, new))
        if len(children) != len(archive.children):
            return None, rp.Item(path, rp.FAILED, "dat", "child_failed",
                                 f"{path}: a changed file has no 360 original to fall back to",
                                 tuple(child_items))
        return self._write_archive(path, base_360, tuple(children), tuple(child_items))

    def _write_archive(self, path, base_360, children, child_items):
        same_names = base_360 and [c.name for c in base_360.children] == [c.name for c in children]
        layout = base_360.layout if same_names else None
        out = dat.write(dat.DatArchive(">", children, layout), ">", self.registry.align_for)
        try:
            dat.verify_written(children, out)
        except ConvertError as err:
            return None, rp.Item(path, rp.FAILED, "dat", "archive_layout", f"{path}: {err}", child_items)
        statuses = {i.status for i in child_items}
        status = rp.CONVERTED if rp.CONVERTED in statuses else rp.REUSED
        if rp.FAILED in statuses:
            status = rp.PARTIAL
        return out, rp.Item(path, status, "dat", children=child_items)

    def _guarded_child(self, path, child, original, pairs, from_vanilla, pc_child=None):
        try:
            return self._convert_child(path, child, original, pairs, from_vanilla, pc_child)
        except Exception as err:
            fallback = original.data if original else None
            return fallback, damaged_item(child.name, "", err, fallback is not None)

    def _convert_child(self, path, child, original, pairs, from_vanilla, pc_child=None):
        """pc_child: name -> the PC vanilla child; for a nested archive it looks inside that archive."""
        key = (path, child.name)
        if key in pairs:
            data, item = pairs[key]
            return (original.data if data is None and original else data), item
        pc_child = pc_child or (lambda name: self._pc_child(path, name))
        changed = not from_vanilla and (original is None or self._changed(path, child, pc_child))
        fmt = self.registry.by_ext(child.ext)
        if changed and dat.is_dat(child.data) and dat.detect_endian(child.data) == "<":
            return self._convert_nested(child, original, pc_child(child.name))
        if changed and fmt is not None and fmt.handling == CONVERT and not self.registry.pair_member(child.ext):
            pc = pc_child(child.name)
            piece = Piece(child.name, child.data, pc.data if pc else None, original.data if original else None)
            return self._run_format(fmt, piece, original.data if original else None)
        if not changed and original is not None:
            return original.data, rp.Item(child.name, rp.REUSED)
        if (fmt is not None and fmt.handling == SAME) or not child.data:
            return child.data, rp.Item(child.name, rp.CONVERTED, "same", reason=SAME_REASON)
        return (original.data if original else None), self._failed_child(child, fmt)

    def _convert_nested(self, child, original, pc_original):
        """An archive inside an archive (.eff, .eft, .evn, nested .dat): convert it child by child.
        Its textures cannot be paired here, so changed textures inside it are reported."""
        parsed = dat.parse(child.data)
        base = dat.parse(original.data) if original and dat.is_dat(original.data) else None
        pc_base = dat.parse(pc_original.data) if pc_original and dat.is_dat(pc_original.data) else None
        pc_lookup = pc_base.child if pc_base else (lambda name: None)
        children, items = [], []
        for nested in parsed.children:
            nested_original = base.child(nested.name) if base else None
            new, item = self._guarded_child(child.name, nested, nested_original, {}, False, pc_lookup)
            items.append(item)
            if new is not None:
                children.append(dat.Child(nested.name, nested.ext, new))
        fallback = original.data if original else None
        if len(children) != len(parsed.children):
            failed = rp.Item(child.name, rp.FAILED, "dat", "child_failed",
                             f"{child.name}: a changed file has no 360 original to fall back to", tuple(items))
            return fallback, failed
        out, item = self._write_archive(child.name, base, tuple(children), tuple(items))
        return (out if out is not None else fallback), item

    def _failed_child(self, child, fmt):
        if isinstance(fmt, PairFormat):
            kind, reason = "nested_texture_pair", ("textures inside an effect or event archive are not converted "
                                                   "yet (only the .wta/.wtp or .dtt of a top-level archive are)")
        elif fmt is not None and fmt.handling in (CONTAINER, UNSUPPORTED):
            kind, reason = fmt.fail_kind, fmt.reason
        else:
            kind, reason = "format_not_converted", f"{child.ext.upper()} files are not converted yet"
        item = rp.Item(child.name, rp.FAILED, fmt.name if fmt else "", kind, f"{child.name} changed: {reason}")
        return item if self.sources.has_pc else item.with_reason(PC_HINT)
