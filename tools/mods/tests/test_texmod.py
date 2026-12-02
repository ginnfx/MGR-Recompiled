"""TexMod packs: reader, hash index and apply. Real packs and the PC install are optional."""
import os

import pytest

from helpers import REPO
from modconv import sources
from modconv.texmod import read_pack, tpf

SHADOW = os.path.join(REPO, "private", "mods-downloads",
                      "HD SHADOW-46-1-0-1655606522", "MGRR HD SHADOW.tpf")
PC_GAME = os.path.expanduser(
    "~/Library/Application Support/Steam/steamapps/common/METAL GEAR RISING REVENGEANCE/GameData")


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


@pytest.mark.skipif(not os.path.exists(os.path.join(PC_GAME, "data000.cpk")) or not os.path.exists(SHADOW),
                    reason="PC install or HD SHADOW pack not found")
def test_shadow_pack_maps_and_applies():
    from modconv.cri import cpk
    from modconv.formats import dat, texture
    from modconv.texmod.apply import apply
    from modconv.texmod.index import build_index

    pc = cpk.CpkSet([os.path.join(PC_GAME, name) for name in sources.PC_CPK_NAMES])
    index = build_index(pc)
    entries = read_pack(SHADOW)
    assert all(entry.hash_value in index for entry in entries)

    outputs, results = apply(entries, index, pc)
    assert len(outputs) == 18
    assert all(result.status == "applied" for result in results)

    entry = entries[0]
    target = index[entry.hash_value][0]
    table_archive = dat.parse(outputs[target.table_archive])
    data_archive = dat.parse(outputs[target.data_archive])
    table_child = next(child for child in table_archive.children if child.name == target.table)
    data_child = next(child for child in data_archive.children if child.name == target.data)
    table = texture.parse_wta(table_child.data, "<")
    offset, size = table.offsets[target.texture], table.sizes[target.texture]
    written = texture.parse_dds(data_child.data[offset:offset + size], entry.name)
    assert written.levels[0] == texture.parse_dds(entry.dds, entry.name).levels[0]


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

    def write(archive, changes):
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
    outputs, results = ap.apply(entries, index, pc=None)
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
    outputs, results = ap.apply(entries, index, pc=None)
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
