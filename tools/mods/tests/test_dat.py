"""dat tests. Run: python3 -m pytest tools/mods/tests"""
import os
import random
import struct

import pytest

from helpers import HAS_360, MEDIA, PC, SAMPLE, make_dds, needs_360, needs_both, pairs, sample
from modconv import sources
from modconv.cri import cpk
from modconv.formats import dat, mot, sop, texture, wmb, xenos
from modconv.formats.swapper import SchemaError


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


@needs_360
def test_360_archives_round_trip_exactly():
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    for name in sample(x360.names(), SAMPLE, 1):
        data = x360.read(name)
        if dat.is_dat(data):
            parsed = dat.parse(data)
            assert dat.write(parsed, ">") == data, name
            assert dat.write(dat.parse(dat.write(parsed, "<")), ">") == data, name
