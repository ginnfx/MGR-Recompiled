"""Entry point, inputs, registry and report tests. Run: python3 -m pytest tools/mods/tests"""
import json
import os
import struct
import zipfile

import pytest

from helpers import MEDIA, PC, make_dds, needs_360, needs_both
from modconv import inputs, report as rp, sources
from modconv.cri import cpk
from modconv.formats import REGISTRY, dat, texture, xenos
from modconv.pipeline import Pipeline
from modconv.registry import CONVERT, SAME, UNSUPPORTED, Format, Registry
from modconv.run import run

TOP = {"pl", "ui", "em", "core"}


class FakeSources:
    """Sources with no game data: nothing is vanilla, nothing has a 360 original."""
    has_pc = False

    def archive(self, which, path):
        return None

    def child(self, which, path, name):
        return None

    def loose(self, path):
        return None

    def top_folders(self):
        return TOP


def convert(files):
    data = dict(files)
    return Pipeline(FakeSources(), REGISTRY).convert({k: k for k in data}, data.__getitem__)


def test_registry_finds_formats_by_extension_and_magic():
    assert REGISTRY.by_ext("WMB").name == "wmb"
    assert REGISTRY.for_file("x/unknown.bin2", b"DAT\0" + bytes(28)).name == "dat"
    assert REGISTRY.pair_member("wtp").exts == ("wta", "wtp")
    assert REGISTRY.align_for("wtp") == 4096 and REGISTRY.align_for("bnk") == 2048


def test_registry_refuses_two_formats_for_one_extension():
    with pytest.raises(ValueError, match="wmb"):
        Registry([Format("a", ("wmb",), SAME), Format("b", ("wmb",), UNSUPPORTED)])


def test_loose_files_get_typed_statuses():
    _, items = convert({"scripts/fix.asi": b"", "sound/bgm.wem": b"", "x/unknown.zzz": b"",
                        "readme.txt": b"hi", "ui/a.bxm": b"x"})
    by = {i.path: i for i in items}
    assert by["scripts/fix.asi"].kind == "code_mod" and by["scripts/fix.asi"].status == rp.FAILED
    assert by["sound/bgm.wem"].kind == "audio_codec"
    assert by["x/unknown.zzz"].kind == "unknown_format"
    assert by["readme.txt"].status == rp.SKIPPED
    assert by["ui/a.bxm"].status == rp.CONVERTED


def test_failed_conversion_is_reported_with_the_format_kind():
    bad = Format("bad", ("zzz",), CONVERT, "bad_kind", convert=lambda p: (_ for _ in ()).throw(texture.TextureError("nope")))
    registry = Registry(REGISTRY.formats + (bad,))
    out, items = Pipeline(FakeSources(), registry).convert({"a/b.zzz": "a/b.zzz"}, lambda _: b"x")
    assert not out and items[0].kind == "bad_kind" and "nope" in items[0].reason


def test_pc_archive_without_vanilla_converts_its_textures():
    levels = [b"\x11" * xenos.linear_level_size(32, 32, xenos.DXT1, lv) for lv in range(6)]
    dds = make_dds(32, 32, b"DXT1", levels)
    table = texture.WtaTable((0,), (len(dds),), (0x20000022,), (0x1234,), ())
    wta = texture.build_wta(table, "<", False)
    dtt = dat.write(dat.DatArchive("<", (dat.Child("t.wta", "wta", wta), dat.Child("t.wtp", "wtp", dds))), "<")
    out, items = convert({"ui/t.dtt": dtt})
    assert items[0].status == rp.CONVERTED
    assert [c.status for c in items[0].children] == [rp.CONVERTED, rp.CONVERTED]
    assert dat.parse(out["ui/t.dtt"]).endian == ">"


def test_archive_paths_drop_gamedata_and_one_wrapper_folder():
    assert inputs.archive_path("GameData/pl/pl1010.dat", TOP) == "pl/pl1010.dat"
    assert inputs.archive_path("My Mod/GameData/ui/x.dtt", TOP) == "ui/x.dtt"
    assert inputs.archive_path("My Mod/pl/pl1010.dat", TOP) == "pl/pl1010.dat"
    assert inputs.archive_path("pl/pl1010.dat", TOP) == "pl/pl1010.dat"
    assert inputs.archive_path("readme.txt", TOP) == "readme.txt"


def test_inputs_detect_folder_zip_tpf_and_save(tmp_path):
    (tmp_path / "mod" / "GameData" / "pl").mkdir(parents=True)
    (tmp_path / "mod" / "GameData" / "pl" / "pl1010.dat").write_bytes(b"x")
    (tmp_path / "mod" / ".DS_Store").write_bytes(b"x")
    with zipfile.ZipFile(tmp_path / "mod.zip", "w") as z:
        z.writestr("Mod/pl/pl1010.dat", b"x")
        z.writestr("../evil.dat", b"x")
    (tmp_path / "pack.tpf").write_bytes(inputs.TPF_MAGIC + b"\0" * 10)
    (tmp_path / "MGR.sav").write_bytes(b"\0" * 10)
    found = {}
    assert not (tmp_path / "evil.dat").exists()
    for name in ("mod", "mod.zip", "pack.tpf", "MGR.sav"):
        with inputs.open_input(str(tmp_path / name), FakeSources()) as mod:
            found[name] = (mod.kind, sorted(mod.files))
    assert found["mod"] == (inputs.MOD_FOLDER, ["pl/pl1010.dat"])
    assert found["mod.zip"] == (inputs.ZIP, ["pl/pl1010.dat"])
    assert found["pack.tpf"][0] == inputs.TEXMOD
    assert found["MGR.sav"][0] == inputs.SAVE
    assert not (tmp_path / "evil.dat").exists() and not list(tmp_path.parent.glob("evil.dat"))


def test_7z_input_asks_to_unpack(tmp_path):
    (tmp_path / "m.7z").write_bytes(b"7z\xbc\xaf\x27\x1c\0\0")
    with pytest.raises(inputs.InputError, match="unpack"):
        with inputs.open_input(str(tmp_path / "m.7z"), FakeSources()):
            pass


def test_report_json_round_trips_and_lists_problems():
    child = rp.Item("a.hkx", rp.FAILED, "hkx", "havok_physics", "a.hkx changed: not supported")
    report = rp.Report("mod", inputs.MOD_FOLDER, True, (
        rp.Item("pl/a.dat", rp.PARTIAL, "dat", children=(child, rp.Item("a.wmb", rp.CONVERTED, "wmb"))),
        rp.Item("x.zzz", rp.FAILED, kind="unknown_format", reason="x.zzz: unknown")))
    data = json.loads(json.dumps(report.to_json()))
    assert data["counts"]["partial"] == 1 and data["counts"]["failed"] == 1
    assert rp.Report.from_json(data) == report
    assert report.problems() == ["a.hkx changed: not supported", "x.zzz: unknown"]
    assert report.failed


@needs_both
def test_unchanged_pc_archive_converts_to_the_360_original(tmp_path):
    pc = cpk.CpkSet([os.path.join(PC, "data000.cpk")])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    mod = tmp_path / "mod" / "pl"
    mod.mkdir(parents=True)
    (mod / "pl0010.dat").write_bytes(pc.read("pl/pl0010.dat"))
    report, out = run(str(tmp_path / "mod"), str(tmp_path / "out"), MEDIA, PC)
    assert report.items[0].status == rp.REUSED
    assert (tmp_path / "out" / "pl" / "pl0010.dat").read_bytes() == x360.read("pl/pl0010.dat")
    assert json.loads((tmp_path / "out" / rp.REPORT_NAME).read_text())["version"] == rp.VERSION


@needs_360
def test_single_archive_input_finds_its_game_path(tmp_path):
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    (tmp_path / "pl0010.dat").write_bytes(x360.read("pl/pl0010.dat"))
    report, _ = run(str(tmp_path / "pl0010.dat"), str(tmp_path / "out"), MEDIA, None)
    assert report.input_kind == inputs.ARCHIVE and report.items[0].path == "pl/pl0010.dat"
