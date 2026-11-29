"""Shared paths and helpers for the converter tests

Synthetic tests always run. Tests marked game_data need the 360 CPKs (MGR_GAME_MEDIA, default
private/game/media) and, for PC comparisons, the PC GameData folder (MGR_PC_GAMEDATA).
"""
import os
import random
import struct
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from modconv import sources  # noqa: E402
from modconv.cri import cpk  # noqa: E402
from modconv.formats import dat  # noqa: E402

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
MEDIA = os.environ.get("MGR_GAME_MEDIA", os.path.join(REPO, "private", "game", "media"))
PC = os.environ.get("MGR_PC_GAMEDATA", sources.DEFAULT_PC)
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


def sample(names, count, seed):
    rnd = random.Random(seed)
    return rnd.sample(names, min(count, len(names)))


def pairs(ext, count, seed):
    pc = cpk.CpkSet([os.path.join(PC, n) for n in sources.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    names = sorted(n for n in set(pc.names()) & set(x360.names()) if n.endswith(".dat"))
    out = []
    for name in sample(names, len(names), seed):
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
