"""models tests. Run: python3 -m pytest tools/mods/tests"""
import os
import random
import struct

import pytest

from helpers import HAS_360, MEDIA, PC, SAMPLE, make_dds, needs_360, needs_both, pairs, sample
from modconv import sources
from modconv.cri import cpk
from modconv.formats import dat, mot, sop, texture, wmb, xenos
from modconv.formats.swapper import SchemaError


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
    out = sop.swap_sop(data, "<")
    assert out[:4] == b"sop\0" and out[20:24] == bytes([1, 2, 3, 4])
    assert struct.unpack(">I", out[16:20])[0] == 9
    assert sop.swap_sop(out, ">") == data


def test_unknown_vertex_format_is_reported():
    with pytest.raises(SchemaError, match="0x8007"):
        wmb.vertex_layouts(0x8007)


@needs_both
def test_vanilla_pc_animations_and_sop_convert_exactly():
    for ext, swap in (("mot", mot.swap_mot), ("sop", sop.swap_sop)):
        found = pairs(ext, SAMPLE, 3)
        assert found
        for name, pc_data, xbox_data in found:
            assert swap(pc_data, "<") == xbox_data, name


@needs_both
def test_vanilla_pc_models_convert_to_the_same_triangles():
    for name, pc_data, xbox_data in pairs("wmb", max(SAMPLE // 4, 10), 4):
        wmb.verify_pc_to_360(pc_data, wmb.pc_to_360(pc_data, (pc_data, xbox_data)))
