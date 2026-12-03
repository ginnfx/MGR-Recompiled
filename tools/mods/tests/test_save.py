"""PC save conversion. Run: python3 -m pytest tools/mods/tests/test_save.py"""
import json
import os
import struct
import zipfile

import pytest

from helpers import REPO
from modconv import inputs, report as rp
from modconv.formats import save
from modconv.run import run

SAMPLES = os.path.join(REPO, "private", "mods-downloads", "Savefiles-13-1-0-1566802439")
SAMPLE_ZIPS = [os.path.join(SAMPLES, name) for name in ("MGR_NGPlus_BaseFile.zip", "MGR_Everything_Save.zip")]
TEST_HEADER = os.path.join(REPO, "private", "user-test", save.PROFILE, save.TITLE,
                           "Headers", "00000001", "SaveData.header")
PAIR = os.path.join(REPO, "private", "save-pair")
needs_samples = pytest.mark.skipif(not all(os.path.exists(path) for path in SAMPLE_ZIPS),
                                   reason="PC save samples not found")


def pc_offset(x_offset):
    for pc, x, size in save.RANGES:
        if x <= x_offset < x + size:
            return pc + x_offset - x
    raise ValueError(hex(x_offset))


def test_slot_summary_and_field_widths():
    pc = bytearray(save.PC_SLOT_SIZE)
    pc[0:4] = b"\x01\x02\x03\x04"
    pc[pc_offset(0x2C20):pc_offset(0x2C20) + 4] = b"\x01\x02\x03\x04"
    pc[pc_offset(0x54CC):pc_offset(0x54CC) + 4] = struct.pack("<I", 0x12345678)
    pc[pc_offset(0x54D4):pc_offset(0x54D4) + 4] = struct.pack("<I", 0x89ABCDEF)
    pc[pc_offset(0x55F4):pc_offset(0x5628)] = b"btl_01\0" + bytes(0x5628 - 0x55F4 - 7)
    pc[pc_offset(0x55F0):pc_offset(0x55F0) + 4] = struct.pack("<I", 0x100)
    pc[0x47D0:0x47D4] = struct.pack("<f", 3600)
    pc[pc_offset(0x4AC0):pc_offset(0x4AC0) + 4] = struct.pack("<I", 4)
    pc[pc_offset(0x4AC4):pc_offset(0x4AC4) + 4] = struct.pack("<I", 2)
    for offset, value in ((0x2E00, 3), (0x2E20, 2), (0x2E40, 3), (0x2E60, 3)):
        pc[pc_offset(offset)] = value
    for offset in (0x2E80, 0x2EA0, 0x2EC0, 0x2EE0, 0x2F00):
        pc[pc_offset(offset)] = 3
    pc[pc_offset(0x5450):pc_offset(0x5450) + 4] = struct.pack("<I", 99)

    out = save.convert_slot(bytes(pc))
    assert len(out) == save.X360_SAVE_SIZE
    assert out[:16] == struct.pack(">IIBBHI", 1, 60, 7, 7, 0, 99)
    raw = out[16:]
    assert raw[:4] == b"\x04\x03\x02\x01"
    assert raw[0x2C20:0x2C24] == b"\x01\x02\x03\x04"
    assert struct.unpack_from(">HH", raw, 0x54CC) == (0x1234, 0x5678)
    assert struct.unpack_from(">HH", raw, 0x54D4) == (0x89AB, 0xCDEF)
    assert raw[0x55F4:0x55FC] == b"btl_01\0\0"
    assert raw[0x2A80:0x2A84] == bytes(4)
    assert save.to_pc(out)[pc_offset(0x55F0):pc_offset(0x55F0) + 4] == struct.pack("<I", 0x100)


def test_playtime_comes_from_the_pc_total_field():
    pc = bytearray(save.PC_SLOT_SIZE)
    struct.pack_into("<f", pc, 0x47D0, 3600.0)
    pc[0x29D0:0x47D0] = b"\xff" * (0x47D0 - 0x29D0)  # per-chapter records must not leak
    out = save.convert_slot(bytes(pc))
    assert struct.unpack_from(">I", out, 4)[0] == 60
    assert out[16 + 0x2A10:16 + 0x2A20] == bytes(16)


def test_complete_file_writes_nonempty_slots_and_header(tmp_path):
    data = bytearray(save.PC_SAVE_SIZE)
    data[0] = 1
    data[2 * save.PC_SLOT_SIZE] = 1
    outputs, items = save.convert_file(bytes(data))
    assert sorted(outputs) == sorted((f"{save.SAVE_DIR}/GameData_00", f"{save.SAVE_DIR}/GameData_02",
                                      save.HEADER_PATH))
    assert [item.status for item in items] == [rp.CONVERTED, rp.SKIPPED, rp.CONVERTED, rp.CONVERTED]
    assert items[1].reason == "empty PC slot; no file written"

    source = tmp_path / "MGR.sav"
    source.write_bytes(data)
    report, out = run(str(source), str(tmp_path / "import"), media_dir=str(tmp_path / "missing"))
    assert not report.failed
    assert (tmp_path / "import" / f"{save.SAVE_DIR}/GameData_00").is_file()
    assert not (tmp_path / "import" / f"{save.SAVE_DIR}/GameData_01").exists()
    assert json.loads((tmp_path / "import" / rp.REPORT_NAME).read_text())["input"]["kind"] == inputs.SAVE


@needs_samples
def test_save_zip_is_detected(tmp_path):
    with zipfile.ZipFile(SAMPLE_ZIPS[0]) as source, zipfile.ZipFile(tmp_path / "save.zip", "w") as target:
        target.writestr("MGR.sav", source.read("MGR.sav"))
        target.writestr("ReadMe.txt", "sample")

    class Sources:
        def top_folders(self):
            return set()

    with inputs.open_input(str(tmp_path / "save.zip"), Sources()) as found:
        assert found.kind == inputs.SAVE
        assert list(found.files) == ["MGR.sav"]

    with zipfile.ZipFile(tmp_path / "save.zip", "a") as target:
        target.writestr("pl/pl0010.dat", b"mod data")
    with inputs.open_input(str(tmp_path / "save.zip"), Sources()) as found:
        assert found.kind == inputs.ZIP
        assert sorted(found.files) == ["MGR.sav", "ReadMe.txt", "pl/pl0010.dat"]


@needs_samples
def test_save_zip_needs_no_game_data(tmp_path):
    with zipfile.ZipFile(SAMPLE_ZIPS[0]) as source, zipfile.ZipFile(tmp_path / "MGR_NGPlus_BaseFile.zip", "w") as target:
        target.writestr("MGR.sav", source.read("MGR.sav"))
        target.writestr("ReadMe.txt", "sample")

    report, out = run(str(tmp_path / "MGR_NGPlus_BaseFile.zip"), str(tmp_path / "import"),
                      media_dir=str(tmp_path / "missing"))
    assert not report.failed
    assert (tmp_path / "import" / f"{save.SAVE_DIR}/GameData_00").is_file()
    assert json.loads((tmp_path / "import" / rp.REPORT_NAME).read_text())["input"]["kind"] == inputs.SAVE


def test_bad_save_size_is_rejected():
    with pytest.raises(save.SaveError, match="expected"):
        save.convert_file(bytes(12))


def test_pc_only_fields_are_zeroed():
    pc = bytearray(save.PC_SLOT_SIZE)
    pc[0x4864] = 1
    pc[0x699C:0x69D4] = b"\xab" * 0x38
    out = save.convert_slot(bytes(pc))
    assert out[16 + 0x2A64:16 + 0x2A68] == bytes(4)
    assert out[16 + 0x4B9C:16 + 0x4BD4] == bytes(0x38)


@needs_samples
def test_real_samples_round_trip_every_shared_byte():
    for path in SAMPLE_ZIPS:
        with zipfile.ZipFile(path) as archive:
            data = archive.read("MGR.sav")
        for slot in range(3):
            pc = data[slot * save.PC_SLOT_SIZE:(slot + 1) * save.PC_SLOT_SIZE]
            if not any(pc):
                continue
            out = save.convert_slot(pc)
            expanded = save.to_pc(out)
            for pc_offset, x_offset, size in save.RANGES:
                for relative in range(size):
                    if any(start <= x_offset + relative < end for start, end in save.PC_ONLY):
                        continue
                    assert expanded[pc_offset + relative] == pc[pc_offset + relative], \
                        f"{path}, slot {slot}, 360 offset {x_offset + relative:x}"


@pytest.mark.skipif(not os.path.exists(os.path.join(PAIR, "MGR.sav")), reason="matched save pair not found")
def test_matched_pair_differs_only_in_mutable_state():
    pc = open(os.path.join(PAIR, "MGR.sav"), "rb").read()[:save.PC_SLOT_SIZE]
    real = open(os.path.join(PAIR, "GameData_01"), "rb").read()
    out = save.convert_slot(pc)
    assert struct.unpack(">IIBBHI", out[:16]) == (0, 4, 0, 0, 0, 1)
    diff = {offset - 16 for offset in range(16, len(real)) if out[offset] != real[offset]}
    assert len(diff) <= 32
    assert not any(0x2A64 <= offset < 0x2A68 for offset in diff)
    assert not any(0x4B9C <= offset < 0x4BD4 for offset in diff)


@pytest.mark.skipif(not os.path.exists(TEST_HEADER), reason="360 test header not found")
def test_header_matches_the_console_header():
    assert save.make_header() == open(TEST_HEADER, "rb").read()


@pytest.mark.parametrize("name,head", [
    ("mod.zip", b"PK\x03\x04"),
    ("pl0010.dat", b"DAT\0"),
    ("pack.tpf", bytes([0xF4, 0x74])),
    ("pack.7z", b"7z\xbc\xaf"),
])
def test_save_sized_archives_are_not_saves(tmp_path, name, head):
    path = tmp_path / name
    path.write_bytes(head + bytes(save.PC_SAVE_SIZE - len(head)))
    assert not inputs.is_save(str(path))


def test_save_sized_file_without_an_archive_header_is_a_save(tmp_path):
    path = tmp_path / "slot_backup.bin"
    path.write_bytes(bytes(save.PC_SAVE_SIZE))
    assert inputs.is_save(str(path))


def test_save_sized_zip_goes_to_the_mod_path(tmp_path):
    path = tmp_path / "mod.zip"
    path.write_bytes(b"PK\x03\x04" + bytes(save.PC_SAVE_SIZE - 4))
    with pytest.raises(Exception) as caught:
        run(str(path), str(tmp_path / "out"), media_dir=str(tmp_path / "missing"))
    assert not isinstance(caught.value, save.SaveError)
    assert not (tmp_path / "out" / save.SAVE_DIR).exists()


def _good_slot():
    pc = bytearray(save.PC_SLOT_SIZE)
    pc[pc_offset(0x55F4):pc_offset(0x55F4) + 7] = b"btl_01\0"
    pc[pc_offset(0x55F0):pc_offset(0x55F0) + 4] = struct.pack("<I", 0x100)
    pc[0x47D0:0x47D4] = struct.pack("<f", 60.0)
    return pc


def test_verify_accepts_a_good_save():
    save.convert_slot(bytes(_good_slot()))


def test_verify_rejects_unknown_chapter_id():
    pc = _good_slot()
    pc[pc_offset(0x55F0):pc_offset(0x55F0) + 4] = struct.pack("<I", 0x900)
    with pytest.raises(save.SaveError, match="chapter"):
        save.convert_slot(bytes(pc))


def test_verify_rejects_unterminated_location():
    pc = _good_slot()
    start, end = pc_offset(0x55F4), pc_offset(0x5628)
    pc[start:end] = b"A" * (end - start)
    with pytest.raises(save.SaveError, match="NUL"):
        save.convert_slot(bytes(pc))


@pytest.mark.parametrize("seconds", [float("nan"), float("inf"), -1.0])
def test_verify_rejects_bad_playtime(seconds):
    pc = _good_slot()
    struct.pack_into("<f", pc, 0x47D0, seconds)
    with pytest.raises(save.SaveError, match="playtime"):
        save.convert_slot(bytes(pc))


SNAPSHOT_BYTES = {0x29B7, 0x29D1, 0x29D2, 0x29D3, 0x5361, 0x5362, 0x5363, 0x537B,
                  0x537F, 0x5393, 0x53AF, *range(0x5420, 0x5428), 0x543B}


@pytest.mark.skipif(not os.path.exists(os.path.join(PAIR, "MGR.sav")), reason="matched save pair not found")
def test_matched_pair_differs_only_in_the_snapshot_bytes():
    pc = open(os.path.join(PAIR, "MGR.sav"), "rb").read()[:save.PC_SLOT_SIZE]
    real = open(os.path.join(PAIR, "GameData_01"), "rb").read()
    out = save.convert_slot(pc)
    diff = {offset - 16 for offset in range(16, len(real)) if out[offset] != real[offset]}
    assert len(SNAPSHOT_BYTES) == 20
    assert diff <= SNAPSHOT_BYTES
