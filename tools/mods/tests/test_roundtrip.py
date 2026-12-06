"""Byte-order round trips on the game's own files: 360 -> PC byte order -> 360 must be byte-identical.

Needs only the 360 CPKs (MGR_GAME_MEDIA). The files are read from the game data at test time and
never stored. MGR_MODCONV_SAMPLE sets how many archives are walked (default 120; 0 = all).
Run: python3 -m pytest tools/mods/tests/test_roundtrip.py
"""
import functools
import os
import struct

import pytest

from helpers import MEDIA, PC, SAMPLE, needs_360, needs_both, sample
from modconv import sources
from modconv.cri import cpk
from modconv.formats import dat, est, mot, sop, wmb
from modconv.formats.swapper import SchemaError

SWAPPERS = {"mot": mot.swap_mot, "sop": sop.swap_sop, "est": est.swap_est, "sst": est.swap_est}


@functools.cache
def game_children():
    """{extension: [(label, data)]} for children of a sample of 360 archives, nested archives included."""
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    names = sorted(n for n in x360.names() if n.endswith((".dat", ".dtt")))
    chosen = names if SAMPLE <= 0 else sample(names, SAMPLE, 11)
    found = {}
    for name in chosen:
        _collect(found, name, x360.read(name))
    return found


def _collect(found, label, data):
    if not dat.is_dat(data):
        return
    for child in dat.parse(data).children:
        if dat.is_dat(child.data):
            _collect(found, f"{label}/{child.name}", child.data)
        elif child.data:
            found.setdefault(child.ext, []).append((f"{label}/{child.name}", child.data))


def test_est_swap_moves_the_tag_and_keeps_the_magic():
    header = b"EFF\0" + struct.pack("<7I", 0, 0x20, 0x20, 0x20, 0x10, 0x17, 0)
    out = est.swap_est(header, "<")
    assert out[:4] == b"EFF\0" and struct.unpack(">I", out[8:12])[0] == 0x20
    assert est.swap_est(out, ">") == header


def test_est_with_an_unknown_layout_is_a_typed_failure():
    header = b"EFF\0" + struct.pack("<7I", 0, 0x20, 0x20, 0x20, 0x20, 0x17, 0)
    with pytest.raises(SchemaError, match="directory entry"):
        est.swap_est(header, "<")
    with pytest.raises(SchemaError, match="not an EST"):
        est.swap_est(b"XXXX" + bytes(28), "<")


@needs_360
@pytest.mark.parametrize("ext", sorted(SWAPPERS))
def test_360_files_round_trip_byte_for_byte(ext):
    files = game_children().get(ext, [])
    if not files:
        pytest.skip(f"no .{ext} files in the sampled archives (raise MGR_MODCONV_SAMPLE)")
    for label, data in files:
        pc = SWAPPERS[ext](data, ">")
        assert SWAPPERS[ext](pc, "<") == data, label


@needs_360
def test_360_models_round_trip_byte_for_byte_and_keep_their_triangles():
    models = [(label, data) for label, data in game_children().get("wmb", [])
              if data[:4] == wmb.MAGIC and struct.unpack_from(">I", data, wmb.HEADER_TABLE + 4 * wmb.H_EXTRA)[0] == 0]
    if not models:
        pytest.skip("no model without an extra section in the sampled archives")
    for label, data in models:
        pc = wmb.x360_to_pc(data)
        wmb.verify_360_to_pc(data, pc)
        assert struct.unpack_from("<I", pc, 4)[0] == 0
        assert wmb.pc_to_360(pc, None, wmb.batch_strips(data)) == data, label


@needs_360
def test_other_model_versions_are_a_typed_failure():
    old = [data for _, data in game_children().get("wmb", []) if data[:4] != wmb.MAGIC]
    for data in old:
        with pytest.raises(SchemaError, match="only WMB4"):
            wmb.x360_to_pc(data)


@needs_360
def test_360_model_with_an_extra_section_needs_the_game_copy():
    models = [data for _, data in game_children().get("wmb", [])
              if data[:4] == wmb.MAGIC and struct.unpack_from(">I", data, wmb.HEADER_TABLE + 4 * wmb.H_EXTRA)[0]]
    if not models:
        pytest.skip("no model with an extra section in the sample")
    with pytest.raises(SchemaError, match="extra section"):
        wmb.x360_to_pc(models[0])


@needs_both
def test_models_with_an_extra_section_round_trip_with_the_game_copy():
    pc = cpk.CpkSet([os.path.join(PC, n) for n in sources.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    checked = 0
    for name in sorted(n for n in set(pc.names()) & set(x360.names()) if n.endswith(".dat")):
        if not dat.is_dat(x360.read(name)) or checked >= 8:
            continue
        a, b = dat.parse(x360.read(name)), dat.parse(pc.read(name))
        for child in a.children:
            other = b.child(child.name)
            if (child.ext != "wmb" or other is None or child.data[:4] != wmb.MAGIC or other.data[:4] != wmb.MAGIC or
                    not struct.unpack_from(">I", child.data, wmb.HEADER_TABLE + 4 * wmb.H_EXTRA)[0]):
                continue
            vanilla = (other.data, child.data)
            out = wmb.x360_to_pc(child.data, vanilla)
            wmb.verify_360_to_pc(child.data, out)
            # the way back uses the converted file as its PC copy: the game's PC file may differ
            # from the 360 one beyond byte order (re-authored models)
            back = wmb.pc_to_360(out, (out, child.data), wmb.batch_strips(child.data))
            assert back == child.data, child.name
            checked += 1
    assert checked


def _pc_effect_archive(est_data):
    effect = dat.write(dat.DatArchive("<", (dat.Child("001.est", "est", est_data),)), "<")
    return dat.write(dat.DatArchive("<", (dat.Child("a.eff", "eff", effect),)), "<")


def test_effect_archive_inside_an_archive_is_converted_child_by_child():
    from test_pipeline import convert
    header = b"EFF\0" + struct.pack("<7I", 0, 0x20, 0x20, 0x20, 0x10, 0x17, 0)
    out, items = convert({"ba/a.dat": _pc_effect_archive(header)})
    archive = dat.parse(out["ba/a.dat"])
    effect = dat.parse(archive.child("a.eff").data)
    assert archive.endian == effect.endian == ">"
    assert effect.child("001.est").data == est.swap_est(header, "<")
    assert items[0].status == "converted"


def test_changed_texture_inside_an_effect_archive_is_a_typed_failure():
    from test_pipeline import convert
    effect = dat.write(dat.DatArchive("<", (dat.Child("t.wta", "wta", b"WTB\0" + bytes(60)),)), "<")
    mod = dat.write(dat.DatArchive("<", (dat.Child("a.eff", "eff", effect),)), "<")
    out, items = convert({"ba/a.dat": mod})
    failed = items[0].children[0].children[0]
    assert failed.status == "failed" and failed.kind == "nested_texture_pair" and "t.wta" in failed.reason


@needs_both
def test_edited_effect_in_a_pc_archive_converts_to_the_game_file_plus_the_edit():
    from modconv.formats import REGISTRY
    from modconv.pipeline import Pipeline
    src = sources.open_sources(MEDIA, PC)
    path = "ba/ba0012.dat"
    pc_archive, x360_archive = dat.parse(src.pc.read(path)), dat.parse(src.x360.read(path))
    effect = dat.parse(pc_archive.child("ba0012.eff").data)
    edited = bytearray(effect.child("001.est").data)
    first_emitter = struct.unpack_from("<I", edited, est.HEADER_SIZE)[0]
    struct.pack_into("<f", edited, first_emitter + 0x40 + 0x80, 1.25)  # a float in the first MOVE record
    effect = dat.DatArchive("<", tuple(dat.Child(c.name, c.ext, bytes(edited)) if c.name == "001.est" else c
                                       for c in effect.children))
    mod = dat.write(dat.DatArchive("<", tuple(
        dat.Child(c.name, c.ext, dat.write(effect, "<")) if c.name == "ba0012.eff" else c
        for c in pc_archive.children)), "<")
    out, _ = Pipeline(src, REGISTRY).convert({path: path}, lambda _: mod)
    result = dat.parse(out[path])
    got = dat.parse(result.child("ba0012.eff").data).child("001.est").data
    want = bytearray(dat.parse(x360_archive.child("ba0012.eff").data).child("001.est").data)
    struct.pack_into(">f", want, first_emitter + 0x40 + 0x80, 1.25)
    assert got == bytes(want)
    assert [c.name for c in result.children if c.data != x360_archive.child(c.name).data] == ["ba0012.eff"]


def _archive_with_model_animation_and_effect(pc, x360):
    """(path, PC archive, 360 archive, model name, animation name, effect name) of an archive whose three
    files convert to exactly the game's 360 files, so an edit to them has a known expected result."""
    for path in sorted(n for n in set(pc.names()) & set(x360.names()) if n.endswith(".dat")):
        if not dat.is_dat(x360.read(path)):
            continue
        a, b = dat.parse(pc.read(path)), dat.parse(x360.read(path))
        names = {ext: next((c.name for c in b.children if c.ext == ext and c.data), None)
                 for ext in ("wmb", "mot", "eff")}
        if not all(names.values()) or any(a.child(n) is None for n in names.values()):
            continue
        model_pc, model_360 = a.child(names["wmb"]).data, b.child(names["wmb"]).data
        if len(model_pc) != len(model_360) or model_360[:4] != wmb.MAGIC:
            continue
        if struct.unpack_from(">I", model_360, wmb.HEADER_TABLE + 4 * wmb.H_EXTRA)[0]:
            continue
        if wmb.pc_to_360(model_pc, None, wmb.batch_strips(model_360)) != model_360:
            continue
        if mot.swap_mot(a.child(names["mot"]).data, "<") != b.child(names["mot"]).data:
            continue
        if not dat.is_dat(a.child(names["eff"]).data) or not dat.is_dat(b.child(names["eff"]).data):
            continue
        return path, a, b, names["wmb"], names["mot"], names["eff"]
    return None


@needs_both
def test_edited_model_animation_and_effect_convert_end_to_end(tmp_path):
    """A PC mod folder with one archive whose model, animation and effect were edited: the converter's
    output is the game's 360 archive plus the same three edits, nothing else changed."""
    from modconv.run import run
    pc = cpk.CpkSet([os.path.join(PC, n) for n in sources.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    found = _archive_with_model_animation_and_effect(pc, x360)
    if found is None:
        pytest.skip("no archive with an unmodified-equivalent model, animation and effect")
    path, pc_archive, x_archive, model_name, mot_name, eff_name = found

    def edit(data, endian, offset, value):
        out = bytearray(data)
        struct.pack_into(endian + "f", out, offset, value)
        return bytes(out)

    model_edit = (0x10, 2.5)  # bounding box minimum x
    mot_edit = (struct.unpack_from("<I", pc_archive.child(mot_name).data, 12)[0] + 8, 0.75)  # first record's float
    pc_effect = dat.parse(pc_archive.child(eff_name).data)
    est_name = next(c.name for c in pc_effect.children if c.ext == "est" and len(c.data) > 64)
    emitter = struct.unpack_from("<I", pc_effect.child(est_name).data, est.HEADER_SIZE)[0]
    est_edit = (emitter + 0x40 + 0x80, 1.25)  # a float in the first MOVE record

    def mod_child(child):
        if child.name == model_name:
            return edit(child.data, "<", *model_edit)
        if child.name == mot_name:
            return edit(child.data, "<", *mot_edit)
        if child.name == eff_name:
            inner = tuple(dat.Child(c.name, c.ext, edit(c.data, "<", *est_edit)) if c.name == est_name else c
                          for c in pc_effect.children)
            return dat.write(dat.DatArchive("<", inner), "<")
        return child.data

    mod = dat.write(dat.DatArchive("<", tuple(dat.Child(c.name, c.ext, mod_child(c)) for c in pc_archive.children)), "<")
    mod_dir = tmp_path / "mod" / os.path.dirname(path)
    mod_dir.mkdir(parents=True)
    (tmp_path / "mod" / path).write_bytes(mod)
    report, _ = run(str(tmp_path / "mod"), str(tmp_path / "out"), MEDIA, PC)
    assert not report.failed, report.problems()
    result = dat.parse((tmp_path / "out" / path).read_bytes())
    assert sorted(c.name for c in result.children if c.data != x_archive.child(c.name).data) == sorted(
        [model_name, mot_name, eff_name])
    assert result.child(model_name).data == edit(x_archive.child(model_name).data, ">", *model_edit)
    assert result.child(mot_name).data == edit(x_archive.child(mot_name).data, ">", *mot_edit)
    got = dat.parse(result.child(eff_name).data).child(est_name).data
    assert got == edit(dat.parse(x_archive.child(eff_name).data).child(est_name).data, ">", *est_edit)
