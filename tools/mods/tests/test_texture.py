"""texture tests. Run: python3 -m pytest tools/mods/tests"""
import os
import random
import struct

import pytest

from helpers import HAS_360, MEDIA, PC, SAMPLE, make_dds, needs_360, needs_both, pairs, sample
from modconv import sources
from modconv.cri import cpk
from modconv.formats import dat, mot, sop, texture, wmb, xenos
from modconv.formats.swapper import SchemaError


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


@needs_both
def test_vanilla_pc_textures_convert_like_the_360_files():
    pc = cpk.CpkSet([os.path.join(PC, n) for n in sources.CPK_NAMES])
    x360 = cpk.CpkSet([os.path.join(MEDIA, n) for n in sources.CPK_NAMES])
    names = sorted(n for n in set(pc.names()) & set(x360.names()) if n.startswith("ui/") and n.endswith(".dtt"))
    exact = total = 0
    for name in sample(names, SAMPLE, 2):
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
