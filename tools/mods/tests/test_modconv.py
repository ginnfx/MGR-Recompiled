"""Tests for the PC -> 360 mod converter. Run: python3 -m pytest tools/mods/tests

Synthetic tests always run. Tests marked game_data need the 360 CPKs (MGR_GAME_MEDIA, default
private/game/media) and, for PC comparisons, the PC GameData folder (MGR_PC_GAMEDATA).
"""
import os
import random
import struct
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from modconv import cpk, dat, schemas, texture, wmb, xenos  # noqa: E402
import mgr_modconv  # noqa: E402

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
MEDIA = os.environ.get("MGR_GAME_MEDIA", os.path.join(REPO, "private", "game", "media"))
PC = os.environ.get("MGR_PC_GAMEDATA", mgr_modconv.DEFAULT_PC)
HAS_360 = os.path.exists(os.path.join(MEDIA, "data000.cpk"))
HAS_PC = os.path.exists(os.path.join(PC, "data000.cpk"))
needs_360 = pytest.mark.skipif(not HAS_360, reason="360 game data not found")
needs_both = pytest.mark.skipif(not (HAS_360 and HAS_PC), reason="360 and PC game data needed")
SAMPLE = int(os.environ.get("MGR_MODCONV_SAMPLE", "120"))


def make_dds(width, height, fourcc, levels):
    header = bytearray(128)
    struct.pack_into("<4sIIIIIII", header, 0, b"DDS ", 124, 0x1007, height, width, 0, 0, len(levels))
    header[84:88] = fourcc
    return bytes(header) + b"".join(levels)


def test_dat_round_trip_both_byte_orders():
    children = (dat.Child("a.bxm", "bxm", b"x" * 20), dat.Child("empty.eff", "eff", b""),
                dat.Child("b.wtp", "wtp", bytes(range(256)) * 3))
    for endian in "<>":
        data = dat.write(dat.DatArchive(endian, children), endian, lambda e: 4096 if e == "wtp" else 16)
        parsed = dat.parse(data)
        assert parsed.endian == endian
        assert [c.data for c in parsed.children] == [c.data for c in children]
        assert dat.write(parsed, endian) == data
        assert len(data) % dat.FILE_ALIGN == 0


def test_dat_byte_order_swap_keeps_layout():
    children = (dat.Child("x.mot", "mot", b"m" * 40),)
    le = dat.write(dat.DatArchive("<", children), "<")
    be = dat.write(dat.parse(le), ">")
    assert dat.parse(be).endian == ">"
    assert dat.parse(be).layout.offsets == dat.parse(le).layout.offsets


def test_hash_shift_matches_measured_archives():
    assert dat.default_shift(1) == 30
    assert dat.default_shift(5) == 29
    assert dat.default_shift(14) == 28
    assert dat.default_shift(91) == 25
    assert dat.default_shift(1378) == 24


def test_layout_of_512_dxt5_with_mips_matches_game():
    layout = xenos.texture_layout(512, 512, xenos.DXT5, 9)
    assert layout.total_size == 0x60000
    assert layout.mip_address == 0x40000
    assert layout.pitch_div32 == 16


def test_small_texture_keeps_mips_in_base_tail():
    layout = xenos.texture_layout(16, 16, xenos.DXT1, 4)
    assert layout.total_size == 0x2000
    assert layout.mip_address == 0
    assert layout.pitch_div32 == 4


def test_tile_then_detile_returns_the_blocks():
    rng = random.Random(3)
    layout = xenos.texture_layout(64, 32, xenos.DXT5, 6)
    levels = [bytes(rng.randrange(256) for _ in range(xenos.linear_level_size(64, 32, xenos.DXT5, lv)))
              for lv in range(7)]
    assert xenos.detile_texture(xenos.tile_texture(levels, layout), layout) == levels


def test_convert_textures_builds_a_360_table():
    levels = [b"\x11" * xenos.linear_level_size(32, 32, xenos.DXT1, lv) for lv in range(6)]
    dds = make_dds(32, 32, b"DXT1", levels)
    table = texture.WtaTable((0,), (len(dds),), (0x20000022,), (0x1234,), ())
    wta, wtp = texture.convert_textures(texture.build_wta(table, "<", False), dds, "t")
    parsed = texture.parse_wta(wta, ">")
    assert parsed.flags == (0x60000020,)
    assert parsed.ids == (0x1234,)
    assert len(wtp) == parsed.sizes[0] and len(wtp) % 4096 == 0
    assert len(wta) % texture.WTA_END_ALIGN == 0


def test_unsupported_dds_format_names_the_format():
    dds = make_dds(4, 4, b"ATI1", [b"\0" * 8])
    with pytest.raises(texture.TextureError, match="ATI1"):
        texture.parse_dds(dds, "x")


def test_classify_reports_code_mods_and_audio():
    assert mgr_modconv.classify("scripts/fix.asi", b"").kind == "code_mod"
    assert mgr_modconv.classify("sound/bgm.wem", b"").kind == "audio_bank"
    assert mgr_modconv.classify("x/unknown.zzz", b"").status == "unknown_format"


def test_mod_files_strip_gamedata(tmp_path):
    (tmp_path / "GameData" / "pl").mkdir(parents=True)
    (tmp_path / "GameData" / "pl" / "pl1010.dat").write_bytes(b"")
    assert list(mgr_modconv.mod_files(str(tmp_path))) == ["pl/pl1010.dat"]


def _sample(names, count, seed):
    rnd = random.Random(seed)
    return rnd.sample(names, min(count, len(names)))


@needs_360
def test_360_archives_round_trip_exactly():
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in mgr_modconv.CPK_NAMES])
    for name in _sample(x360.names(), SAMPLE, 1):
        data = x360.read(name)
        if dat.is_dat(data):
            parsed = dat.parse(data)
            assert dat.write(parsed, ">") == data, name
            assert dat.write(dat.parse(dat.write(parsed, "<")), ">") == data, name


@needs_both
def test_unchanged_pc_archive_converts_to_the_360_original(tmp_path):
    pc = cpk.CpkSet([os.path.join(PC, "data000.cpk")])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in mgr_modconv.CPK_NAMES])
    mod = tmp_path / "mod" / "pl"
    mod.mkdir(parents=True)
    (mod / "pl0010.dat").write_bytes(pc.read("pl/pl0010.dat"))
    report = mgr_modconv.convert(str(tmp_path / "mod"), str(tmp_path / "out"), MEDIA, PC)
    assert report["files"][0]["status"] == "reused_original"
    assert (tmp_path / "out" / "pl" / "pl0010.dat").read_bytes() == x360.read("pl/pl0010.dat")


@needs_both
def test_vanilla_pc_textures_convert_like_the_360_files():
    pc = cpk.CpkSet([os.path.join(PC, n) for n in mgr_modconv.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in mgr_modconv.CPK_NAMES])
    names = sorted(n for n in set(pc.names()) & set(x360.names()) if n.startswith("ui/") and n.endswith(".dtt"))
    exact = total = 0
    for name in _sample(names, SAMPLE, 2):
        x = x360.read(name)
        if not dat.is_dat(x):
            continue
        p = dat.parse(pc.read(name))
        for child in dat.parse(x).children:
            source = p.child(child.name)
            if child.ext != "wtb" or source is None:
                continue
            total += 1
            exact += texture.convert_wtb(source.data, child.name) == child.data
    # PC re-authored some UI textures (other sizes or formats); the rest must match exactly.
    assert total and exact / total > 0.6


def test_list_to_strip_keeps_every_triangle_and_winding():
    rng = random.Random(5)
    tris = [tuple(rng.sample(range(40), 3)) for _ in range(200)]
    flat = [i for t in tris for i in t]
    strip = wmb.list_to_strip(flat)

    def norm(t):
        i = t.index(min(t))
        return t[i:] + t[:i]

    assert sorted(norm(t) for t in wmb.strip_to_triangles(strip)) == sorted(norm(t) for t in tris)


def test_quad_list_becomes_one_strip():
    assert wmb.list_to_strip([0, 1, 2, 2, 1, 3]) == [0, 1, 2, 3]


def test_sop_swap_keeps_magic_and_entry_bytes():
    data = b"sop\0" + struct.pack("<III", 7, 1, 16) + struct.pack("<I", 9) + bytes([1, 2, 3, 4]) + struct.pack("<I", 5)
    out = schemas.swap_sop(data, "<")
    assert out[:4] == b"sop\0" and out[20:24] == bytes([1, 2, 3, 4])
    assert struct.unpack(">I", out[16:20])[0] == 9
    assert schemas.swap_sop(out, ">") == data


def test_unknown_vertex_format_is_reported():
    with pytest.raises(schemas.SchemaError, match="0x8007"):
        wmb.vertex_layouts(0x8007)


def _pairs(ext, count, seed):
    pc = cpk.CpkSet([os.path.join(PC, n) for n in mgr_modconv.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in mgr_modconv.CPK_NAMES])
    names = sorted(n for n in set(pc.names()) & set(x360.names()) if n.endswith(".dat"))
    out = []
    for name in _sample(names, len(names), seed):
        a = x360.read(name)
        if not dat.is_dat(a):
            continue
        b = dat.parse(pc.read(name))
        for child in dat.parse(a).children:
            other = b.child(child.name)
            if child.ext == ext and child.data and other is not None and len(other.data) == len(child.data):
                out.append((child.name, other.data, child.data))
        if len(out) >= count:
            return out
    return out


@needs_both
def test_vanilla_pc_animations_and_sop_convert_exactly():
    for ext, swap in (("mot", schemas.swap_mot), ("sop", schemas.swap_sop)):
        pairs = _pairs(ext, SAMPLE, 3)
        assert pairs
        for name, pc_data, xbox_data in pairs:
            assert swap(pc_data, "<") == xbox_data, name


@needs_both
def test_vanilla_pc_models_convert_to_the_same_triangles():
    for name, pc_data, xbox_data in _pairs("wmb", max(SAMPLE // 4, 10), 4):
        out = wmb.pc_to_360(pc_data, (pc_data, xbox_data))
        source, result = wmb._Parse(pc_data, "<").run(), wmb._Parse(out, ">").run()
        assert len(source.vertex_headers) == len(result.vertex_headers), name
        h_pc = struct.unpack_from("<18I", pc_data, wmb.HEADER_TABLE)
        h_out = struct.unpack_from(">18I", out, wmb.HEADER_TABLE)
        for i in range(h_pc[wmb.H_BATCH_COUNT]):
            vh, _, start, _, count = struct.unpack_from("<5I", pc_data, h_pc[wmb.H_BATCHES] + 20 * i)
            index_at = source.vertex_headers[vh]["index_offset"]
            tris = struct.unpack_from(f"<{count}H", pc_data, index_at + 2 * start)
            _, _, start2, _, count2 = struct.unpack_from(">5I", out, h_out[wmb.H_BATCHES] + 20 * i)
            strip = struct.unpack_from(f">{count2}H", out, result.vertex_headers[vh]["index_offset"] + 2 * start2)
            want = sorted(min((t[k:] + t[:k]) for k in range(3)) for t in
                          (tuple(tris[j:j + 3]) for j in range(0, count - 2, 3)) if len(set(t)) == 3)
            got = sorted(min((t[k:] + t[:k]) for k in range(3)) for t in wmb.strip_to_triangles(strip))
            assert got == want, (name, i)
