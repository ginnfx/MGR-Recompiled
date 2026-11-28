"""Convert one PC mod's files to 360 files, child by child, with a typed status for each piece.

Statuses: converted, reused_original (unchanged from PC vanilla, so the 360 original is used),
unsupported (kind + reason; the 360 original is kept when there is one), unknown_format.
"""
from dataclasses import dataclass, field

from . import dat, schemas, texture, wmb

SAME_FORMAT_EXTS = {"bxm", "evn", "sas", "sae", "seq", "gad", "bin"}  # byte-identical on both
ALIGN_4K_EXTS = {"wtp", "wta", "wmb", "eff", "eft", "scr", "dat", "ctx"}
ALIGN_2K_EXTS = {"bnk"}
UNSUPPORTED_KINDS = {
    "hkx": ("havok_physics", "Havok physics/collision conversion is not supported yet"),
    "bnk": ("audio_bank", "PC audio banks use Vorbis; the 360 build needs XMA2"),
    "wem": ("audio_bank", "PC audio uses Vorbis; the 360 build needs XMA2"),
    "usm": ("movie", "PC movies cannot be converted to the 360 movie format yet"),
}


@dataclass
class Result:
    path: str
    status: str
    kind: str = ""
    reason: str = ""
    children: list = field(default_factory=list)

    def to_json(self):
        out = {"path": self.path, "status": self.status}
        if self.kind:
            out["kind"] = self.kind
        if self.reason:
            out["reason"] = self.reason
        if self.children:
            out["children"] = [c.to_json() for c in self.children]
        return out


def align_for(ext):
    if ext in ALIGN_4K_EXTS:
        return 4096
    if ext in ALIGN_2K_EXTS:
        return 2048
    return dat.CHILD_ALIGN


def _wtb(data, child, pc_original, original):
    return texture.convert_wtb(data, child.name)


def _sop(data, child, pc_original, original):
    return schemas.swap_sop(data, "<")


def _mot(data, child, pc_original, original):
    return schemas.swap_mot(data, "<")


def _wmb(data, child, pc_original, original):
    vanilla = (pc_original.data, original.data) if pc_original is not None and original is not None else None
    return wmb.pc_to_360(data, vanilla)


# ext -> (convert(data, child, PC original child, 360 original child), failure kind)
SCHEMA_CONVERTERS = {
    "wtb": (_wtb, "texture_format"),
    "sop": (_sop, "format_layout"),
    "mot": (_mot, "format_layout"),
    "wmb": (_wmb, "model_layout"),
}


def unsupported_child(child):
    kind, reason = UNSUPPORTED_KINDS.get(
        child.ext, ("format_not_converted", f"{child.ext.upper()} files are not converted yet"))
    return Result(child.name, "unsupported", kind, f"{child.name} changed: {reason}")


class Converter:
    """Holds the vanilla sources: x360 = CpkSet of the 360 game, pc = CpkSet of PC GameData or None."""

    def __init__(self, x360, pc):
        self.x360 = x360
        self.pc = pc

    def _vanilla(self, source, path):
        if source is None or source.find(path) is None:
            return None
        data = source.read(path)
        return dat.parse(data) if dat.is_dat(data) else None

    def convert_archives(self, mod_files):
        """mod_files: {path: bytes} of DAT/DTT files. Returns ({path: bytes}, [Result])."""
        parsed = {p: dat.parse(b) for p, b in mod_files.items()}
        textures = self._convert_texture_pairs(parsed)
        out, results = {}, []
        for path in sorted(set(parsed) | {p for p, _ in textures}):
            data, result = self._convert_archive(path, parsed.get(path), textures)
            results.append(result)
            if data is not None:
                out[path] = data
        return out, results

    def _convert_texture_pairs(self, parsed):
        """Changed WTA/WTP pairs -> {(archive path, child name): (360 bytes, Result)}."""
        found = {}
        for path, archive in parsed.items():
            if archive.endian != "<":
                continue
            for child in archive.children:
                if child.ext in ("wta", "wtp") and self._changed(path, child):
                    found.setdefault(child.name.rsplit(".", 1)[0], set()).add(path.rsplit(".", 1)[0])
        converted = {}
        for base, stems in found.items():
            for stem in stems:
                converted.update(self._convert_pair(parsed, stem, base))
        return converted

    def _find_child(self, parsed, path, name):
        archive = parsed.get(path)
        if archive is not None and archive.endian == "<" and archive.child(name):
            return archive.child(name)
        vanilla = self._vanilla(self.pc, path)
        return vanilla.child(name) if vanilla else None

    def _convert_pair(self, parsed, stem, base):
        wta_name, wtp_name = base + ".wta", base + ".wtp"
        wta_path = next((p for p in (stem + ".dat", stem + ".dtt") if self._find_child(parsed, p, wta_name)), None)
        wtp_path = stem + ".dtt"
        wta = self._find_child(parsed, wta_path, wta_name) if wta_path else None
        wtp = self._find_child(parsed, wtp_path, wtp_name)
        if wta is None or wtp is None:
            missing = wta_name if wta is None else wtp_name
            reason = f"{missing} is needed to convert these textures (not in the mod or the PC install)"
            fail = Result(base, "unsupported", "missing_pair", reason)
            return {(stem + ".dat", wta_name): (None, fail), (wtp_path, wtp_name): (None, fail)}
        try:
            wta_360, wtp_360 = texture.convert_textures(wta.data, wtp.data, base)
        except texture.TextureError as err:
            fail = Result(base, "unsupported", "texture_format", str(err))
            return {(wta_path, wta_name): (None, fail), (wtp_path, wtp_name): (None, fail)}
        return {(wta_path, wta_name): (wta_360, Result(wta_name, "converted")),
                (wtp_path, wtp_name): (wtp_360, Result(wtp_name, "converted"))}

    def _convert_schema(self, path, child, original):
        convert, kind = SCHEMA_CONVERTERS[child.ext]
        vanilla = self._vanilla(self.pc, path)
        pc_original = vanilla.child(child.name) if vanilla else None
        try:
            return convert(child.data, child, pc_original, original), Result(child.name, "converted")
        except (texture.TextureError, schemas.SchemaError) as err:
            fallback = original.data if original else None
            reason = f"{child.name}: {err}" + ("; the game's original is used" if fallback else "")
            return fallback, Result(child.name, "unsupported", kind, reason)

    def _changed(self, path, child):
        vanilla = self._vanilla(self.pc, path)
        original = vanilla.child(child.name) if vanilla else None
        return original is None or original.data != child.data

    def _convert_archive(self, path, archive, textures):
        base_360 = self._vanilla(self.x360, path)
        if archive is None:  # only touched through a texture pair: start from the 360 original
            if base_360 is None:
                return None, Result(path, "unsupported", "missing_original",
                                    f"{path}: no 360 original to add the converted textures to")
            archive = dat.DatArchive("<", base_360.children)
            from_vanilla = True
        else:
            from_vanilla = False
        if archive.endian == ">":
            return dat.write(archive, ">"), Result(path, "converted", reason="already a 360 file")
        children, child_results, failed = [], [], False
        for child in archive.children:
            original = base_360.child(child.name) if base_360 else None
            new, result = self._convert_child(path, child, original, textures, from_vanilla)
            child_results.append(result)
            if new is None:
                failed = True
                continue
            children.append(dat.Child(child.name, child.ext, new))
        if failed:
            return None, Result(path, "unsupported", "child_failed",
                                f"{path}: a changed file has no 360 original to fall back to",
                                child_results)
        layout = base_360.layout if base_360 and [c.name for c in base_360.children] == [c.name for c in children] else None
        out = dat.write(dat.DatArchive(">", tuple(children), layout), ">", align_for)
        status = "converted" if any(r.status == "converted" for r in child_results) else "reused_original"
        if any(r.status == "unsupported" for r in child_results):
            status = "partial"
        return out, Result(path, status, children=child_results)

    def _convert_child(self, path, child, original, textures, from_vanilla):
        key = (path, child.name)
        if key in textures:
            data, result = textures[key]
            if data is None and original is not None:
                return original.data, result
            return data, result
        changed = not from_vanilla and (original is None or self._changed(path, child))
        if changed and child.ext in SCHEMA_CONVERTERS:
            return self._convert_schema(path, child, original)
        if from_vanilla or (original is not None and not self._changed(path, child)):
            if original is not None:
                return original.data, Result(child.name, "reused_original")
        if child.ext in SAME_FORMAT_EXTS or not child.data:
            return child.data, Result(child.name, "converted", reason="same format on both platforms")
        result = unsupported_child(child)
        if self.pc is None:
            result.reason += " (install the PC game to let the converter tell unchanged files apart)"
        return (original.data if original else None), result
