"""TexMod packs: reader, hash index and apply. Real packs and the 360 game data are optional."""
import os

import pytest

from helpers import HAS_360, MEDIA, REPO
from modconv import sources
from modconv.texmod import read_pack, tpf

SHADOW = os.path.join(REPO, "private", "mods-downloads",
                      "HD SHADOW-46-1-0-1655606522", "MGRR HD SHADOW.tpf")


def test_pack_names_and_xor():
    assert tpf._hash_from_name("METAL GEAR RISING REVENGEANCE.EXE_0x5B095A04.dds") == 0x5B095A04
    assert tpf._hash_from_name("texmod.def") is None
    assert tpf._de_xor(b"\xf4\x74\xa7\x3b") == b"PK\x03\x04"


@pytest.mark.skipif(not os.path.exists(SHADOW), reason="HD SHADOW pack not found")
def test_real_pack_reads():
    entries = read_pack(SHADOW)
    assert len(entries) == 20
    assert all(entry.dds[:4] == b"DDS " for entry in entries)
    assert {len(entry.dds) for entry in entries} == {1048704, 4194432, 16777344}
    assert all(entry.hash_value is not None for entry in entries)


@pytest.mark.skipif(not HAS_360 or not os.path.exists(SHADOW), reason="360 game data or HD SHADOW pack not found")
def test_shadow_pack_maps_and_applies():
    from modconv.texmod.apply import apply
    from modconv.texmod.index import build_index

    game = sources.open_sources(MEDIA, None).x360_with_extras()
    index = build_index(game)
    entries = read_pack(SHADOW)
    assert all(entry.hash_value in index for entry in entries)

    outputs, results = apply(entries, index, game)
    # Every pack texture is uncompressed 32-bit without mips: each is encoded to the game format.
    assert outputs
    assert all(result.status == "applied" for result in results)


def _fake_apply(monkeypatch, failing):
    """apply() over stub archives; _write raises for the paths in failing."""
    from modconv.texmod import apply as ap

    class Stub:
        def __init__(self, path):
            self.path = path
            self.data = b""

    monkeypatch.setattr(ap, "_parse", lambda pc, path: Stub(path))
    monkeypatch.setattr(ap, "_child", lambda archive, name: Stub(name))
    monkeypatch.setattr(ap, "_rebuild_wtb", lambda data, name, repl: (b"wtb", {}))
    monkeypatch.setattr(ap, "_rebuild_pair", lambda table, data, name, repl: (b"wta", b"wtp", {}))

    def write(archive, changes, align_for=None):
        if archive.path in failing:
            raise ValueError(f"cannot write {archive.path}")
        return b"rebuilt " + archive.path.encode()

    monkeypatch.setattr(ap, "_write", write)
    return ap


def test_a_failed_archive_only_fails_its_own_entries(monkeypatch):
    from modconv.texmod.index import Target
    ap = _fake_apply(monkeypatch, {"a.dat"})
    index = {
        1: [Target("a.dat", "a.wtb", "a.dat", "a.wtb", 0, 4, 4, "dxt1")],
        2: [Target("b.dat", "b.wtb", "b.dat", "b.wtb", 0, 4, 4, "dxt1")],
    }
    entries = [tpf.Entry("one.dds", 1, b""), tpf.Entry("two.dds", 2, b"")]
    outputs, results = ap.apply(entries, index, game=None)
    assert sorted(outputs) == ["b.dat"]
    status = {result.name: result for result in results}
    assert status["one.dds"].status == "skipped" and "a.dat" in status["one.dds"].reason
    assert status["two.dds"].status == "applied"


def test_a_failed_table_archive_drops_its_data_archive(monkeypatch):
    from modconv.texmod.index import Target
    ap = _fake_apply(monkeypatch, {"c.dat"})
    index = {
        1: [Target("c.dat", "c.wta", "c.dtt", "c.wtp", 0, 4, 4, "dxt1")],
        2: [Target("d.dat", "d.wtb", "d.dat", "d.wtb", 0, 4, 4, "dxt1")],
    }
    entries = [tpf.Entry("one.dds", 1, b""), tpf.Entry("two.dds", 2, b"")]
    outputs, results = ap.apply(entries, index, game=None)
    # A new .wtp beside the old .wta would point the table at the wrong bytes.
    assert sorted(outputs) == ["d.dat"]
    status = {result.name: result.status for result in results}
    assert status == {"one.dds": "skipped", "two.dds": "applied"}


def test_entry_data_starts_after_the_local_extra_field():
    import io
    import zipfile
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as bundle:
        info = zipfile.ZipInfo("a.dds")
        info.extra = b"\x01\x02\x04\x00abcd"  # local extra, 8 bytes
        bundle.writestr(info, b"PAYLOAD")
    raw = bytearray(buf.getvalue())
    # Drop the central-directory extra so it differs from the local one.
    with zipfile.ZipFile(io.BytesIO(bytes(raw))) as bundle:
        entry = bundle.infolist()[0]
        entry.extra = b""
        assert tpf._entry_bytes("t", bytes(raw), entry) == b"PAYLOAD"


def test_entry_with_bad_local_signature_is_rejected():
    import io
    import zipfile
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as bundle:
        bundle.writestr("a.dds", b"PAYLOAD")
    raw = bytearray(buf.getvalue())
    raw[0:4] = b"XXXX"
    entry = zipfile.ZipInfo("a.dds")
    entry.header_offset = 0
    entry.compress_size = 7
    with pytest.raises(tpf.PackError, match="local header"):
        tpf._entry_bytes("t", bytes(raw), entry)


# 360 data without the PC game: a tiny synthetic game of two archives.

def _levels(width, height, seed):
    import random
    from modconv.formats import xenos
    rng = random.Random(seed)
    count = xenos.log2_ceil(max(width, height)) + 1
    return [bytes(rng.randrange(256) for _ in range(xenos.linear_level_size(width, height, xenos.DXT1, lv)))
            for lv in range(count)]


def _pc_table(dds_list):
    from modconv.formats import texture
    offsets, cursor = [], 0
    for dds in dds_list:
        offsets.append(cursor)
        cursor += len(dds)
    count = len(dds_list)
    return texture.WtaTable(tuple(offsets), tuple(len(d) for d in dds_list), (0x20000022,) * count,
                            tuple(range(count)), ())


def _xbox_game():
    """(fake 360 CpkSet, {texture name: PC levels}) with a WTB in a.dat and a WTA/WTP pair in b.dat/b.dtt."""
    from helpers import make_dds
    from modconv import formats
    from modconv.formats import dat, texture

    levels = {"a0": _levels(32, 32, 1), "a1": _levels(16, 16, 2), "b0": _levels(64, 32, 3)}
    a_dds = [make_dds(32, 32, b"DXT1", levels["a0"]), make_dds(16, 16, b"DXT1", levels["a1"])]
    table = _pc_table(a_dds)
    header_size = len(texture.build_wta(table, "<", False))  # a WTB's DDS data follows its table
    shifted = texture.WtaTable(tuple(o + header_size for o in table.offsets), table.sizes,
                               table.flags, table.ids, ())
    pc_wtb = texture.build_wta(shifted, "<", False) + b"".join(a_dds)
    xbox_wtb = texture.convert_wtb(pc_wtb, "a.wtb")

    b_dds = [make_dds(64, 32, b"DXT1", levels["b0"])]
    wta, wtp = texture.convert_textures(texture.build_wta(_pc_table(b_dds), "<", False), b"".join(b_dds), "b.wta")

    align = formats.registry().align_for

    def archive(*children):
        return dat.write(dat.DatArchive(">", tuple(dat.Child(n, n.rsplit(".", 1)[1], d) for n, d in children)),
                         ">", align)

    files = {"pl/a.dat": archive(("a.wtb", xbox_wtb)), "pl/b.dat": archive(("b.wta", wta)),
             "pl/b.dtt": archive(("b.wtp", wtp))}

    class Game:
        def names(self):
            return list(files)

        def read(self, name):
            return files[name]

    return Game(), levels


def _read_xbox(outputs, target, game):
    from modconv.formats import dat, texture
    table_archive = dat.parse(outputs.get(target.table_archive) or game.read(target.table_archive))
    data_archive = dat.parse(outputs.get(target.data_archive) or game.read(target.data_archive))
    table = texture.parse_wta(table_archive.child(target.table).data, ">")
    source = data_archive.child(target.data).data
    number = target.texture
    data = source[table.offsets[number]:table.offsets[number] + table.sizes[number]]
    return texture.parse_xbox_texture(table.infos[number], data, target.table)


def test_360_textures_read_back_to_their_pc_levels():
    from modconv.texmod.index import build_index, texture_hash
    game, levels = _xbox_game()
    index = build_index(game)
    targets = {target.table + str(target.texture): target for found in index.values() for target in found}
    assert set(targets) == {"a.wtb0", "a.wtb1", "b.wta0"}
    for key, name in (("a.wtb0", "a0"), ("a.wtb1", "a1"), ("b.wta0", "b0")):
        assert targets[key].data == {"a.wtb": "a.wtb", "b.wta": "b.wtp"}[targets[key].table]
        assert list(_read_xbox({}, targets[key], game).levels) == levels[name]
    assert texture_hash(_read_xbox({}, targets["b.wta0"], game)) in index


def test_360_apply_replaces_the_top_mip_and_keeps_vanilla_mips():
    from helpers import make_dds
    from modconv.texmod.apply import apply
    from modconv.texmod.index import build_index, texture_hash
    game, levels = _xbox_game()
    index = build_index(game)
    by_name = {}
    for value, found in index.items():
        for target in found:
            by_name[target.table + str(target.texture)] = (value, target)
    new_a0 = _levels(32, 32, 9)[0]
    new_b0 = _levels(64, 32, 8)
    entries = [tpf.Entry("a0.dds", by_name["a.wtb0"][0], make_dds(32, 32, b"DXT1", [new_a0])),
               tpf.Entry("b0.dds", by_name["b.wta0"][0], make_dds(64, 32, b"DXT1", new_b0)),
               tpf.Entry("none.dds", 0x12345678, make_dds(4, 4, b"DXT1", [b"\0" * 8]))]
    outputs, results = apply(entries, index, game)
    assert sorted(outputs) == ["pl/a.dat", "pl/b.dat", "pl/b.dtt"]
    status = {result.name: result.status for result in results}
    assert status == {"a0.dds": "applied", "b0.dds": "applied", "none.dds": "skipped"}
    a0 = _read_xbox(outputs, by_name["a.wtb0"][1], game)
    assert list(a0.levels) == [new_a0] + levels["a0"][1:]  # one-level pack texture: vanilla mips kept
    assert list(_read_xbox(outputs, by_name["a.wtb1"][1], game).levels) == levels["a1"]
    assert list(_read_xbox(outputs, by_name["b.wta0"][1], game).levels) == new_b0
    assert texture_hash(a0) != by_name["a.wtb0"][0]


def test_installed_title_update_and_dlc_cpks_follow_the_base_data(tmp_path):
    media = tmp_path / "game" / "media"
    media.mkdir(parents=True)
    patch = tmp_path / sources.TITLE_UPDATE_GAME_DIR / sources.TITLE_UPDATE_DATA_DIR / "patch_data"
    patch.mkdir(parents=True)
    (patch / "patch_data000.cpk").write_bytes(b"")
    dlc_root = tmp_path / "user" / "profile" / sources.TITLE_ID / sources.DLC_CONTENT
    for package, cpk_name in (("B", "data107.cpk"), ("A", "data106.cpk")):
        (dlc_root / package).mkdir(parents=True)
        (dlc_root / package / cpk_name).write_bytes(b"")
    (dlc_root / "A" / "notes.txt").write_bytes(b"")
    found = [os.path.relpath(path, tmp_path) for path in sources.installed_extra_cpks(str(media))]
    assert found == [os.path.join("game-tu4", "update", "patch_data", "patch_data000.cpk"),
                     os.path.join("user", "profile", sources.TITLE_ID, sources.DLC_CONTENT, "A", "data106.cpk"),
                     os.path.join("user", "profile", sources.TITLE_ID, sources.DLC_CONTENT, "B", "data107.cpk")]


def test_extra_cpks_are_found_under_a_folder_with_glob_characters(tmp_path):
    root = tmp_path / "data [1]"
    patch = root / sources.TITLE_UPDATE_GAME_DIR / sources.TITLE_UPDATE_DATA_DIR / "patch_data"
    patch.mkdir(parents=True)
    (patch / "data003.cpk").write_bytes(b"")
    assert sources.installed_extra_cpks(str(root / "game" / "media")) == [str(patch / "data003.cpk")]


def test_no_extra_cpks_keeps_the_base_360_set(tmp_path):
    media = tmp_path / "game" / "media"
    media.mkdir(parents=True)
    base = object()
    assert sources.Sources(base, None, str(media)).x360_with_extras() is base


def test_a_bigger_pack_texture_uses_the_first_mip_that_fits():
    from modconv.formats import texture, xenos
    from modconv.texmod.apply import _fit
    vanilla = texture.Dds(256, 256, xenos.DXT1, 8, tuple(_levels(256, 256, 4)))  # 64 KiB on 360
    pack = texture.Dds(1024, 512, xenos.DXT1, 10, tuple(_levels(1024, 512, 5)))  # 360 KiB; 512x256 is 104
    fitted = _fit(pack, vanilla, "t")
    assert (fitted.width, fitted.height, fitted.max_level) == (256, 128, 8)
    assert fitted.levels == pack.levels[2:]
    assert _fit(vanilla, vanilla, "t") is vanilla


def test_a_bigger_pack_texture_without_mips_is_skipped():
    from modconv.formats import texture, xenos
    from modconv.texmod.apply import _fit
    vanilla = texture.Dds(256, 256, xenos.DXT1, 8, tuple(_levels(256, 256, 4)))
    pack = texture.Dds(512, 512, xenos.DXT1, 0, (_levels(512, 512, 6)[0],))
    with pytest.raises(texture.TextureError, match="too big for the 360 game"):
        _fit(pack, vanilla, "t")


def test_extra_low_mips_are_dropped_before_resolution():
    from modconv.formats import texture, xenos
    from modconv.texmod.apply import _fit
    vanilla = texture.Dds(256, 256, xenos.DXT1, 0, (_levels(256, 256, 4)[0],))
    for size in (256, 512):
        levels = tuple(_levels(size, size, 7))
        pack = texture.Dds(size, size, xenos.DXT1, len(levels) - 1, levels)
        fitted = _fit(pack, vanilla, "t")
        assert (fitted.width, fitted.height, fitted.max_level) == (256, 256, 0)
        assert fitted.levels == (levels[0 if size == 256 else 1],)


@pytest.mark.parametrize("pack_size", [64, 256, 1024])
def test_a_32_bit_pack_texture_becomes_the_game_format_within_budget(pack_size):
    from modconv.formats import texture, xenos
    from modconv.texmod.apply import _memory, _xbox_replacement
    vanilla = texture.Dds(256, 256, xenos.DXT1, 8, tuple(_levels(256, 256, 4)))
    layout = xenos.texture_layout(256, 256, xenos.DXT1, 8)
    info = texture.xbox_header(vanilla, layout)
    original = xenos.tile_texture(list(vanilla.levels), layout)
    from helpers import make_dds
    dds = bytearray(make_dds(pack_size, pack_size, b"DXT1", [bytes((0, 0, 255, 255)) * pack_size ** 2]))
    dds[84:88] = bytes(4)
    dds[88:108] = __import__("struct").pack("<5I", *texture.DDS_A8R8G8B8_MASKS)
    new_info, blob = _xbox_replacement(bytes(dds), info, original, "t")
    out = texture.parse_xbox_texture(new_info, blob, "t")
    size = min(pack_size, 256)
    assert (out.fmt, out.width, out.height) == (xenos.DXT1, size, size)
    assert out.max_level == min(8, size.bit_length() - 1)
    assert _memory(out) <= _memory(vanilla)
    assert out.levels[0][:4] == bytes((0x00, 0xF8, 0x00, 0xF8))  # solid red endpoints


def test_a_mip_less_dxt_pack_keeps_its_top_blocks_and_gains_mips():
    from modconv.formats import texture, xenos
    from modconv.texmod.apply import _encode, _needs_encoding
    vanilla = texture.Dds(256, 256, xenos.DXT1, 8, tuple(_levels(256, 256, 4)))
    pack = texture.Dds(128, 128, xenos.DXT1, 0, (_levels(128, 128, 6)[0],))
    assert _needs_encoding(pack, vanilla)
    out = _encode(pack, vanilla, "t")
    assert (out.width, out.max_level) == (128, 7)
    assert out.levels[0] == pack.levels[0]


def test_undeclared_alpha_is_opaque():
    import struct
    from helpers import make_dds
    from modconv.formats import texture, xenos
    data = bytearray(make_dds(4, 4, bytes(4), [bytes((1, 2, 3, 0)) * 16]))
    data[88:108] = struct.pack("<5I", *texture.DDS_BGRA_NO_ALPHA_MASKS)
    out = texture.opaque_if_undeclared(bytes(data), texture.parse_dds(bytes(data), "t"))
    assert out.levels[0] == bytes((1, 2, 3, 255)) * 16
    assert out.fmt == xenos.A8R8G8B8
