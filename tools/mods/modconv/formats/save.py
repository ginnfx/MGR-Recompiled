"""PC MGR.sav slots to Xbox 360 GameData_00..02.

A PC file holds three 0x8ee0-byte states. The 360 state is 0x6fe0 bytes and each
file adds a 16-byte menu summary. The larger PC state has three ranges with no
360 counterpart; the shared ranges round-trip byte for byte after accounting for
integer byte order, byte arrays and the current-location string.
"""
import math
import os
import struct

from .. import report as rp
from ..inputs import InputError

PC_SLOT_SIZE = 0x8EE0
PC_SAVE_SIZE = PC_SLOT_SIZE * 3
X360_RAW_SIZE = 0x6FE0
X360_SAVE_SIZE = X360_RAW_SIZE + 16  # 16-byte menu summary

PROFILE = "B13EBABEBABEBABE"
TITLE = "4B4E080A"
SAVE_DIR = f"{PROFILE}/{TITLE}/00000001/SaveData"
HEADER_PATH = f"{PROFILE}/{TITLE}/Headers/00000001/SaveData.header"

# (PC offset, 360 offset, byte count). The PC state carries an extra 0x1e00 bytes
# of per-chapter records at 0x29d0..0x47d0; the fields after them (total playtime
# at 0x47d0) line up with 360 0x29d0. Unmapped PC ranges are 0x29d0..0x47d0,
# 0x73f0..0x7490 and 0x8e80..0x8ee0, none of which has a 360 counterpart.
RANGES = (
    (0x0000, 0x0000, 0x29D0),
    (0x47D0, 0x29D0, 0x00B0),
    (0x4880, 0x2A80, 0x2B70),
    (0x7490, 0x55F0, 0x19F0),
)

# 360 code accesses these as bytes, not 32-bit numbers. The ranges cover the
# complete words so adjacent byte flags keep their positions too.
BYTE_RANGES = (
    (0x2AA0, 0x2AA4),
    (0x2B00, 0x2B04),
    (0x2B40, 0x2B44),
    (0x2C20, 0x2D84),
    (0x2DE0, 0x2DE4),
    (0x2E00, 0x30C4),
    (0x3C40, 0x3C44),
)
LOCATION_STRING = (0x55F4, 0x5628)
# PC-only fields inside the shared blocks. PC 0x9c4120 initializes the second-block
# bytes at 360 +0x4b9c..+0x4bd3 and the 360 initializer never touches them; +0x2a64
# is a reserved word that is 1 on PC and 0 in every 360 save. Keep both zero.
PC_ONLY = ((0x2A64, 0x2A68), (0x4B9C, 0x4BD4))
CHAPTER_IDS = {0: 0, 0x100: 1, 0x200: 2, 0x300: 3, 0x400: 4,
               0x500: 5, 0x600: 6, 0x700: 7, 0xA00: 0}


SUMMARY_SIZE = 16
CHAPTER_FIELD = 0x55F0
CHAPTER_MASK = 0xF00
PLAYTIME_FIELD = 0x29D0


class SaveError(InputError):
    """The save is damaged or fails its conversion check."""


def default_out_dir(input_path):
    return os.path.join(os.path.dirname(os.path.abspath(input_path)), "MGR-360")


def _raw_word(offset):
    return any(start <= offset < end for start, end in BYTE_RANGES) or \
        LOCATION_STRING[0] <= offset < LOCATION_STRING[1]


def _convert_shared(source, reverse=False):
    target = bytearray(PC_SLOT_SIZE if reverse else X360_RAW_SIZE)
    for pc_offset, x_offset, size in RANGES:
        for relative in range(0, size, 4):
            x_pos = x_offset + relative
            source_pos = (x_offset if reverse else pc_offset) + relative
            target_pos = (pc_offset if reverse else x_offset) + relative
            chunk = source[source_pos:source_pos + 4]
            converted = chunk if _raw_word(x_pos) else chunk[::-1]
            target[target_pos:target_pos + 4] = converted
    if not reverse:
        for start, end in PC_ONLY:
            target[start:end] = bytes(end - start)
    return bytes(target)


def _u32(data, offset):
    return struct.unpack_from(">I", data, offset)[0]


def _menu_summary(raw):
    chapter = CHAPTER_IDS.get(_u32(raw, 0x55F0) & 0xF00, 0xFFFFFFFF)
    seconds = struct.unpack_from(">f", raw, 0x29D0)[0]
    if not math.isfinite(seconds) or seconds <= 0:
        seconds = 0.0
    minutes = min(int(seconds / 60), 0xFFFFFFFF)
    cleared = (_u32(raw, 0x4AC0) + sum(raw[offset] >= 3 for offset in
                                      (0x2E00, 0x2E20, 0x2E40, 0x2E60))) & 0xFF
    other = (_u32(raw, 0x4AC4) + sum(raw[offset] >= 3 for offset in
                                    (0x2E80, 0x2EA0, 0x2EC0, 0x2EE0, 0x2F00))) & 0xFF
    return struct.pack(">IIBBHI", chapter, minutes, cleared, other, 0, _u32(raw, 0x5450))


def to_pc(data):
    """Expand one 360 file to the PC state; PC-only ranges are zero-filled."""
    if len(data) != X360_SAVE_SIZE:
        raise SaveError(f"360 save is {len(data)} bytes, expected {X360_SAVE_SIZE}")
    return _convert_shared(data[SUMMARY_SIZE:], reverse=True)


def _verify(x360):
    """Sanity-check a converted 360 file; each check can fail on a bad source slot."""
    if len(x360) != X360_SAVE_SIZE:
        raise SaveError(f"converted save is {len(x360)} bytes, expected {X360_SAVE_SIZE}")
    raw = x360[SUMMARY_SIZE:]
    chapter = _u32(raw, CHAPTER_FIELD) & CHAPTER_MASK
    if chapter not in CHAPTER_IDS:
        raise SaveError(f"save has an unknown chapter id {chapter:#x}")
    seconds = struct.unpack_from(">f", raw, PLAYTIME_FIELD)[0]
    if not math.isfinite(seconds) or seconds < 0:
        raise SaveError(f"save has an invalid playtime ({seconds})")
    start, end = LOCATION_STRING
    if 0 not in raw[start:end]:
        raise SaveError("save location string is not NUL-terminated")


def convert_slot(pc):
    if len(pc) != PC_SLOT_SIZE:
        raise SaveError(f"PC save slot is {len(pc)} bytes, expected {PC_SLOT_SIZE}")
    raw = _convert_shared(pc)
    out = _menu_summary(raw) + raw
    _verify(out)
    return out


def make_header():
    header = bytearray(328)
    struct.pack_into(">II", header, 0, 1, 1)
    title = "Save Data".encode("utf-16-be")
    header[8:8 + len(title)] = title
    header[0x108:0x110] = b"SaveData"
    header[0x134:0x138] = b"Data"
    header[0x140:0x144] = b"KN\x08\x0a"
    header[0x144] = 0x79
    return bytes(header)


def convert_file(data):
    """Return ({output path: bytes}, report items) for a complete PC MGR.sav."""
    if len(data) != PC_SAVE_SIZE:
        raise SaveError(f"PC save is {len(data)} bytes, expected {PC_SAVE_SIZE}")
    outputs, items = {}, []
    for slot in range(3):
        name = f"GameData_{slot:02d}"
        pc = data[slot * PC_SLOT_SIZE:(slot + 1) * PC_SLOT_SIZE]
        if not any(pc):
            items.append(rp.Item(name, rp.SKIPPED, "pc_save", reason="empty PC slot; no file written"))
            continue
        outputs[f"{SAVE_DIR}/{name}"] = convert_slot(pc)
        items.append(rp.Item(name, rp.CONVERTED, "pc_save"))
    if outputs:
        outputs[HEADER_PATH] = make_header()
        items.append(rp.Item("SaveData.header", rp.CONVERTED, "x360_content_header"))
    return outputs, items
