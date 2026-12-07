"""Damaged and hostile inputs: truncated files, bad counts, path escapes, decompression bombs.

Every parser must either convert or raise a ConvertError; the pipeline must turn one damaged file
into a FAILED item and keep converting the rest. Synthetic data only, so these always run.
Run: python3 -m pytest tools/mods/tests/test_hostile_input.py
"""
import io
import os
import random
import struct
import zipfile

import pytest

from helpers import make_dds
from modconv import inputs, report as rp
from modconv.formats import REGISTRY, dat, est, mot, sop, texture, wem, xenos
from modconv.formats.swapper import SchemaError
from modconv.pipeline import Pipeline
from modconv.registry import ConvertError
from modconv.run import _write_outputs
from modconv.texmod import tpf
from test_wem import build as build_wem

TOP = {"pl", "ui"}
MAX_TEXTURE_SIDE = 8192


# --- synthetic samples ------------------------------------------------------------------------

def sample_mot():
    header = bytearray(36)
    header[0:4] = b"mot\0"
    struct.pack_into("<IHHII", header, 4, 1, 0, 10, 36, 1)
    record = struct.pack("<hBBHHI", 0, 0, 1, 1, 0, 24)  # one key of interpolation 1, data after both records
    terminator = struct.pack("<hBBHHI", 0x7FFF, 0, 0, 0, 0, 0)
    return bytes(header) + record + terminator + struct.pack("<f", 1.0)


def sample_sop():
    return b"sop\0" + struct.pack("<III", 1, 1, 16) + struct.pack("<4I", 1, 2, 3, 4)


def sample_wtb():
    dds = make_dds(32, 32, b"DXT1", [b"\x11" * xenos.linear_level_size(32, 32, xenos.DXT1, lv) for lv in range(6)])
    probe = texture.build_wta(texture.WtaTable((0,), (len(dds),), (0x20000022,), (0x1234,), ()), "<", False)
    table = texture.WtaTable((len(probe),), (len(dds),), (0x20000022,), (0x1234,), ())
    return texture.build_wta(table, "<", False) + dds


def sample_dat():
    children = (dat.Child("a.mot", "mot", sample_mot()), dat.Child("b.sop", "sop", sample_sop()))
    return dat.write(dat.DatArchive("<", children), "<")


def sample_est(overlap=False):
    """One emitter whose 23 record kinds are back to back (or kind 2 overlapping kind 0)."""
    sizes = [est.KNOWN_SIZES[k][-1] for k in range(est.RECORD_KINDS)]
    for kind in range(4):
        sizes[kind] = est.KNOWN_SIZES[kind][0]
    base = 0x30 + est.RECORD_KINDS * est.DIRECTORY_ENTRY
    out = bytearray(base + sum(sizes))
    out[0:4] = est.MAGIC
    struct.pack_into("<IIIIII", out, 4, 1, 0x20, 0x30, base, est.DIRECTORY_ENTRY, est.RECORD_KINDS)
    struct.pack_into("<I", out, 0x20, base)
    cursor = 0
    for kind, size in enumerate(sizes):
        offset = 0 if overlap and kind == 2 else cursor
        struct.pack_into("<IIII", out, 0x30 + est.DIRECTORY_ENTRY * kind, 0, 0, size, offset)
        cursor += size
    return bytes(out)


SAMPLES = {
    "dat": (sample_dat(), dat.parse),
    "mot": (sample_mot(), lambda d: mot.swap_mot(d, "<")),
    "sop": (sample_sop(), lambda d: sop.swap_sop(d, "<")),
    "est": (sample_est(), lambda d: est.swap_est(d, "<")),
    "wem": (build_wem("<"), lambda d: wem.swap_vorbis_wem(d, "<")),
    "wtb": (sample_wtb(), lambda d: texture.convert_wtb(d, "t.wtb")),
}


def outcome(parse, data):
    """True when parse returned, False on a ConvertError; any other exception fails the test."""
    try:
        parse(data)
        return True
    except ConvertError:
        return False


def test_synthetic_samples_parse():
    for name, (data, parse) in SAMPLES.items():
        assert outcome(parse, data), name


@pytest.mark.parametrize("name", sorted(SAMPLES))
def test_truncated_input_never_gives_a_raw_exception(name):
    data, parse = SAMPLES[name]
    for cut in sorted(set(range(0, len(data), 4)) | {1, 2, 3, 5, len(data) - 1}):
        outcome(parse, data[:cut])


@pytest.mark.parametrize("name", sorted(SAMPLES))
def test_header_words_set_to_extremes_never_give_a_raw_exception(name):
    data, parse = SAMPLES[name]
    rnd = random.Random(7)
    for _ in range(300):
        mutated = bytearray(data)
        at = rnd.randrange(0, min(len(data) - 3, 0x60)) & ~3
        mutated[at:at + 4] = rnd.choice((b"\xff\xff\xff\xff", b"\x00\x00\x00\x00", b"\x00\x00\x00\x7f",
                                         b"\xfe\xff\xff\xff", rnd.randbytes(4)))
        outcome(parse, bytes(mutated))


# --- the specific crashes found in review --------------------------------------------------------

def test_dat_with_a_non_ascii_child_name_is_a_convert_error():
    data = bytearray(sample_dat())
    parsed = dat.parse(bytes(data))
    data[parsed.layout.names_off + 4] = 0xE9
    with pytest.raises(ConvertError):
        dat.parse(bytes(data))


def test_dat_header_that_is_not_a_dat_layout_is_a_convert_error():
    with pytest.raises(ConvertError):
        dat.parse(b"DAT\0" + bytes(28))


def test_dat_with_a_huge_count_is_a_convert_error():
    data = bytearray(sample_dat())
    struct.pack_into("<I", data, 4, 0xFFFFFFF0)
    with pytest.raises(ConvertError):
        dat.parse(bytes(data))


def test_est_directory_past_the_file_is_a_convert_error():
    data = bytearray(sample_est())
    struct.pack_into("<I", data, 0x20, len(data) + 0x1000)
    with pytest.raises(ConvertError):
        est.swap_est(bytes(data), "<")


def test_est_records_that_do_not_tile_the_emitter_are_refused():
    with pytest.raises(SchemaError, match="no record covers"):
        est.swap_est(sample_est(overlap=True), "<")


def test_sop_entry_offset_into_the_header_is_refused():
    data = bytearray(sample_sop())
    struct.pack_into("<I", data, 12, 0)
    with pytest.raises(SchemaError):
        sop.swap_sop(bytes(data), "<")


def test_mot_records_offset_past_the_file_is_a_convert_error():
    data = bytearray(sample_mot())
    struct.pack_into("<I", data, 12, len(data) + 0x100)
    with pytest.raises(ConvertError):
        mot.swap_mot(bytes(data), "<")


def test_dds_shorter_than_its_header_is_a_texture_error():
    with pytest.raises(texture.TextureError):
        texture.parse_dds(b"DDS " + bytes(20), "t")


def test_wem_riff_whose_first_chunk_is_not_fmt_is_a_convert_error():
    data = bytearray(build_wem("<"))
    data[12:16] = b"junk"
    with pytest.raises(ConvertError):
        wem.swap_vorbis_wem(bytes(data), "<")


@pytest.mark.parametrize("count", [0x04000000, 0xFFFFFFFF, 0x03000000])
def test_wta_count_larger_than_the_file_is_refused_before_allocating(count):
    data = bytearray(struct.pack("<8I", texture.WTA_MAGIC, 1, count, 0, 0, 0, 0, 0))
    with pytest.raises(texture.TextureError):
        texture.parse_wta(bytes(data), "<")


def test_wta_table_offset_past_the_file_is_refused():
    data = struct.pack("<8I", texture.WTA_MAGIC, 1, 2, 0x20, 0x40000, 0x20, 0x20, 0)
    with pytest.raises(texture.TextureError):
        texture.parse_wta(data + bytes(32), "<")


def test_360_byte_order_wta_read_as_pc_is_refused():
    wta = texture.build_wta(texture.WtaTable((0,), (0,), (0,), (1,), (bytes(52),)), ">", True)
    with pytest.raises(texture.TextureError):
        texture.parse_wta(wta, "<")


@pytest.mark.parametrize("width,height", [(MAX_TEXTURE_SIDE + 1, 4), (4, MAX_TEXTURE_SIDE + 1), (0, 4), (4, 0)])
def test_texture_sizes_the_360_header_cannot_hold_are_refused(width, height):
    dds = texture.Dds(width, height, xenos.DXT1, 0, (b"",))
    layout = xenos.texture_layout(8, 8, xenos.DXT1, 0)
    with pytest.raises(texture.TextureError):
        texture.xbox_header(dds, layout)
    with pytest.raises(texture.TextureError):
        texture.parse_dds(make_dds(width, height, b"DXT1", [b"\0" * 8]), "t")


def test_largest_texture_side_keeps_its_size_in_the_header():
    dds = texture.Dds(MAX_TEXTURE_SIDE, 4, xenos.DXT1, 0, (b"",))
    header = texture.xbox_header(dds, xenos.texture_layout(8, 8, xenos.DXT1, 0))
    size_word = struct.unpack(">13I", header)[9]
    assert (size_word & 0x1FFF) + 1 == MAX_TEXTURE_SIDE
    assert ((size_word >> 13) & 0x1FFF) + 1 == 4


# --- the pipeline keeps going --------------------------------------------------------------------

class OriginalSources:
    """Sources whose 360 game holds the given archives (path -> DatArchive); no PC game."""
    has_pc = False

    def __init__(self, archives=None):
        self.archives = archives or {}

    def archive(self, which, path):
        return self.archives.get(path) if which == "x360" else None

    def child(self, which, path, name):
        archive = self.archive(which, path)
        return archive.child(name) if archive else None

    def loose(self, path):
        return None

    def top_folders(self):
        return TOP


def convert(files, sources=None):
    return Pipeline(sources or OriginalSources(), REGISTRY).convert({k: k for k in files}, files.__getitem__)


def test_one_damaged_loose_file_is_a_failed_item_and_the_rest_converts():
    files = {"x/bad.mot": sample_mot()[:40], "x/good.sop": sample_sop(), "x/bad.wtb": sample_wtb()[:40],
             "x/bad.sop": b"sop\0" + bytes(4) + b"\xff\xff\xff\xff" + bytes(4)}
    out, items = convert(files)
    by = {i.path: i for i in items}
    assert by["x/good.sop"].status == rp.CONVERTED and "x/good.sop" in out
    for name in ("x/bad.mot", "x/bad.wtb", "x/bad.sop"):
        assert by[name].status == rp.FAILED and name not in out


def test_a_raw_exception_inside_a_format_becomes_a_damaged_file_item():
    def boom(piece):
        raise struct_error()

    from modconv.registry import CONVERT, Format, Registry
    registry = Registry(REGISTRY.formats + (Format("boom", ("zzz",), CONVERT, "bad_kind", convert=boom),))
    out, items = Pipeline(OriginalSources(), registry).convert({"a/b.zzz": "a/b.zzz"}, lambda _: b"x")
    assert not out and items[0].status == rp.FAILED
    assert items[0].kind == "damaged_file" and "a/b.zzz" in items[0].reason and "error" in items[0].reason


def struct_error():
    try:
        struct.unpack("<I", b"")
    except struct.error as err:
        return err


def test_an_unreadable_archive_fails_alone():
    broken = b"DAT\0" + bytes(28)
    out, items = convert({"pl/broken.dat": broken, "x/good.sop": sample_sop()})
    by = {i.path: i for i in items}
    assert by["pl/broken.dat"].status == rp.FAILED and "pl/broken.dat" not in out
    assert by["x/good.sop"].status == rp.CONVERTED


def test_a_damaged_child_keeps_the_360_original_and_the_archive_is_partial():
    original = dat.DatArchive("<", (dat.Child("a.mot", "mot", b"ORIGINAL-MOT"), dat.Child("b.sop", "sop", b"ORIGINAL-SOP")))
    sources = OriginalSources({"pl/m.dat": dat.parse(dat.write(original, ">"))})
    damaged = dat.write(dat.DatArchive("<", (dat.Child("a.mot", "mot", sample_mot()[:40]),
                                             dat.Child("b.sop", "sop", sample_sop()))), "<")
    out, items = convert({"pl/m.dat": damaged}, sources)
    assert items[0].status == rp.PARTIAL
    children = {c.path: c for c in items[0].children}
    assert children["a.mot"].status == rp.FAILED and children["b.sop"].status == rp.CONVERTED
    result = dat.parse(out["pl/m.dat"])
    assert result.child("a.mot").data == b"ORIGINAL-MOT"


def test_damaged_nested_archive_fails_without_stopping_its_parent():
    original = dat.DatArchive("<", (dat.Child("a.eff", "eff", b"ORIGINAL-EFF"), dat.Child("b.sop", "sop", b"ORIGINAL-SOP")))
    sources = OriginalSources({"pl/m.dat": dat.parse(dat.write(original, ">"))})
    nested = b"DAT\0" + bytes(28)
    damaged = dat.write(dat.DatArchive("<", (dat.Child("a.eff", "eff", nested), dat.Child("b.sop", "sop", sample_sop()))), "<")
    out, items = convert({"pl/m.dat": damaged}, sources)
    children = {c.path: c for c in items[0].children}
    assert children["a.eff"].status == rp.FAILED and children["b.sop"].status == rp.CONVERTED
    assert dat.parse(out["pl/m.dat"]).child("a.eff").data == b"ORIGINAL-EFF"


# --- paths ---------------------------------------------------------------------------------------

@pytest.mark.parametrize("rel", ["..\\..\\evil.dat", "pl/../../evil.dat", "../evil.dat", "pl\\..\\..\\evil.dat"])
def test_archive_path_refuses_parent_folders(rel):
    assert inputs.archive_path(rel, TOP) is None


def test_write_outputs_never_leaves_the_output_folder(tmp_path):
    out_dir = tmp_path / "work" / "out"
    out_dir.mkdir(parents=True)
    with pytest.raises(inputs.InputError):
        _write_outputs(str(out_dir), {"pl/ok.dat": b"fine", "../evil.dat": b"bad"})
    assert not (tmp_path / "work" / "evil.dat").exists()
    assert not (out_dir / "pl" / "ok.dat").exists()  # nothing is written when one path is bad
    assert sorted(p.name for p in (tmp_path / "work").iterdir()) == ["out"]


def test_write_outputs_refuses_a_symlinked_folder_that_points_outside(tmp_path):
    out_dir, elsewhere = tmp_path / "out", tmp_path / "elsewhere"
    out_dir.mkdir()
    elsewhere.mkdir()
    os.symlink(elsewhere, out_dir / "pl")
    with pytest.raises(inputs.InputError):
        _write_outputs(str(out_dir), {"pl/x.dat": b"bad"})
    assert not any(elsewhere.iterdir())


def test_mod_folder_with_backslash_file_names_writes_nothing_outside(tmp_path):
    mod = tmp_path / "work" / "mod"
    mod.mkdir(parents=True)
    (mod / "..\\..\\evil.dat").write_bytes(b"x")
    (mod / "pl\\..\\..\\evil2.dat").write_bytes(b"x")
    listed = inputs.folder_files(str(mod), TOP)
    assert not any("evil" in name for name in listed)
    assert sorted(p.name for p in (tmp_path / "work").iterdir()) == ["mod"]


def test_zip_slip_entries_write_nothing_outside_and_are_reported(tmp_path):
    work = tmp_path / "work"
    work.mkdir()
    path = work / "mod.zip"
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("Mod/pl/ok.dat", b"x")
        z.writestr("../evil.dat", b"x")
        z.writestr("..\\evil2.dat", b"x")
        z.writestr("a/../../evil3.dat", b"x")
        z.writestr("/abs/evil4.dat", b"x")
    before = set(os.listdir(tmp_path))
    with inputs.open_input(str(path), OriginalSources()) as mod:
        assert sorted(mod.files) == ["pl/ok.dat"]
        skipped = {name for name, _ in mod.skipped}
        assert skipped == {"../evil.dat", "..\\evil2.dat", "a/../../evil3.dat", "/abs/evil4.dat"}
    assert set(os.listdir(tmp_path)) == before
    assert sorted(os.listdir(work)) == ["mod.zip"]
    assert not list(tmp_path.rglob("evil*"))


def test_zip_with_a_file_and_a_folder_of_the_same_name_is_an_input_error(tmp_path):
    path = tmp_path / "mod.zip"
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("pl", b"x")
        z.writestr("pl/a.dat", b"x")
    with pytest.raises(inputs.InputError):
        with inputs.open_input(str(path), OriginalSources()):
            pass


def test_zip_member_over_the_size_cap_is_refused(tmp_path, monkeypatch):
    monkeypatch.setattr(inputs, "MAX_ZIP_MEMBER_BYTES", 1000)
    path = tmp_path / "mod.zip"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("pl/big.dat", bytes(5000))
    with pytest.raises(inputs.InputError, match="too large"):
        with inputs.open_input(str(path), OriginalSources()):
            pass


def test_zip_total_over_the_size_cap_is_refused(tmp_path, monkeypatch):
    monkeypatch.setattr(inputs, "MAX_ZIP_TOTAL_BYTES", 1500)
    path = tmp_path / "mod.zip"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for i in range(3):
            z.writestr(f"pl/f{i}.dat", bytes(1000))
    with pytest.raises(inputs.InputError, match="too large"):
        with inputs.open_input(str(path), OriginalSources()):
            pass


# --- TexMod packs ---------------------------------------------------------------------------------

def make_pack(path, payload, method=zipfile.ZIP_DEFLATED):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", method) as bundle:
        bundle.writestr("x_0x1234.dds", payload)
    raw = bytearray(buf.getvalue())
    raw[0::2] = bytes(b ^ tpf.XOR_KEY[0] for b in raw[0::2])
    raw[1::2] = bytes(b ^ tpf.XOR_KEY[1] for b in raw[1::2])
    path.write_bytes(bytes(raw))


def test_pack_entry_reads_back(tmp_path):
    make_pack(tmp_path / "a.tpf", b"DDS " + bytes(100))
    assert tpf.read_pack(str(tmp_path / "a.tpf"))[0].dds == b"DDS " + bytes(100)


def test_pack_entry_that_expands_past_the_cap_is_refused(tmp_path, monkeypatch):
    monkeypatch.setattr(tpf, "MAX_ENTRY_BYTES", 1000)
    make_pack(tmp_path / "a.tpf", b"DDS " + bytes(50000))
    with pytest.raises(tpf.PackError, match="too large"):
        tpf.read_pack(str(tmp_path / "a.tpf"))


def test_pack_entry_that_expands_past_its_declared_size_is_refused(tmp_path):
    make_pack(tmp_path / "a.tpf", b"DDS " + bytes(50000))
    raw = bytearray(tpf._de_xor((tmp_path / "a.tpf").read_bytes()))
    for at in (raw.find(b"PK\x03\x04") + 22, raw.find(b"PK\x01\x02") + 24):
        struct.pack_into("<I", raw, at, 100)  # declared uncompressed size, local and central
    (tmp_path / "b.tpf").write_bytes(tpf._de_xor(bytes(raw)))
    with pytest.raises(tpf.PackError):
        tpf.read_pack(str(tmp_path / "b.tpf"))


def test_pack_entry_with_a_corrupt_deflate_stream_is_a_pack_error(tmp_path):
    make_pack(tmp_path / "a.tpf", b"DDS " + bytes(5000))
    raw = bytearray(tpf._de_xor((tmp_path / "a.tpf").read_bytes()))
    start = raw.find(b"PK\x03\x04") + 30 + len("x_0x1234.dds")
    raw[start:start + 8] = b"\xff" * 8
    (tmp_path / "b.tpf").write_bytes(tpf._de_xor(bytes(raw)))
    with pytest.raises(tpf.PackError):
        tpf.read_pack(str(tmp_path / "b.tpf"))



# --- output folder, CPK and CRILAYLA ----------------------------------------------------------------

def test_output_folder_must_be_separate_from_the_input(tmp_path):
    from modconv.run import _check_out_dir
    mod = tmp_path / "mod"
    mod.mkdir()
    for out in (mod, mod / "out", tmp_path):
        with pytest.raises(inputs.InputError):
            _check_out_dir(str(out), str(mod), True)
    _check_out_dir(str(tmp_path / "elsewhere"), str(mod), False)


def test_non_empty_output_folder_needs_force_and_loses_its_stale_report(tmp_path):
    from modconv.run import _check_out_dir, _drop_stale_report
    out = tmp_path / "out"
    out.mkdir()
    (out / rp.REPORT_NAME).write_text("old")
    with pytest.raises(inputs.InputError, match="--force"):
        _check_out_dir(str(out), str(tmp_path / "in"), False)
    _check_out_dir(str(out), str(tmp_path / "in"), True)
    _drop_stale_report(str(out))
    assert not (out / rp.REPORT_NAME).exists()


def test_python_crilayla_refuses_a_stream_that_runs_out():
    import sys
    sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "assets"))
    import mgr_cpk
    src = b"CRILAYLA" + struct.pack("<II", 64, 0) + bytes(0x120)
    with pytest.raises(ValueError):
        mgr_cpk.crilayla(src)
    with pytest.raises(ValueError):
        mgr_cpk.crilayla(b"CRILAYLA" + struct.pack("<II", 1 << 31, 0) + bytes(0x120))


def test_a_damaged_cached_crilayla_helper_is_rebuilt(tmp_path, monkeypatch):
    from modconv.cri import crilayla
    monkeypatch.setattr(crilayla, "_CACHE", str(tmp_path))
    monkeypatch.setattr(crilayla, "_lib", None)
    cached = crilayla._library_path()
    os.makedirs(tmp_path, exist_ok=True)
    with open(cached, "wb") as f:
        f.write(b"not a library")
    lib = crilayla._load()
    monkeypatch.setattr(crilayla, "_lib", None)
    assert lib is not None
    assert not [n for n in os.listdir(tmp_path) if n.endswith(".tmp")]


def test_a_texmod_entry_for_the_same_texture_twice_reports_the_loser():
    from modconv.texmod import apply as tm
    target = type("T", (), {"texture": 0, "table_archive": "a.dat", "table": "t.wtb",
                            "data_archive": "a.dat", "data": "t.wtb"})()
    levels = [b"\x11" * xenos.linear_level_size(32, 32, xenos.DXT1, lv) for lv in range(6)]
    dds = make_dds(32, 32, b"DXT1", levels)
    wtb = texture.convert_wtb(sample_wtb(), "t.wtb")
    archive = dat.write(dat.DatArchive(">", (dat.Child("t.wtb", "wtb", wtb),)), ">")

    class Game:
        def read(self, name):
            return archive

    entries = [tpf.Entry("one.dds", 1, dds), tpf.Entry("two.dds", 2, dds)]
    _, applied = tm.apply(entries, {1: [target], 2: [target]}, Game())
    by = {a.name: a for a in applied}
    assert by["two.dds"].status == "applied"
    assert by["one.dds"].status == "skipped" and "two.dds" in by["one.dds"].reason


def test_self_test_passes_from_source():
    from modconv import selftest
    assert selftest.run() is None


def test_cli_self_test_flag_exits_zero():
    import mgr_modconv
    assert mgr_modconv.main(["--self-test"]) == 0
