"""DXT codec on synthetic blocks."""
import struct

import numpy as np
import pytest

import helpers  # noqa: F401  (puts tools/mods on the path)
from modconv.formats import dxt, xenos


def _solid(bgra, size=8):
    return np.tile(np.array(bgra, np.uint8), (size, size, 1))


def _round_trip(image, fmt):
    height, width = image.shape[:2]
    data = dxt.encode(image, fmt)
    assert len(data) == xenos.linear_level_size(width, height, fmt, 0)
    return dxt.decode(data, width, height, fmt)


@pytest.mark.parametrize("fmt", dxt.FORMATS)
@pytest.mark.parametrize("bgra", [(0, 0, 0, 255), (255, 255, 255, 255), (0, 0, 255, 255), (132, 130, 66, 255)])
def test_solid_565_colours_are_exact(fmt, bgra):
    assert np.array_equal(_round_trip(_solid(bgra), fmt), _solid(bgra))


def test_solid_alpha_is_exact_in_dxt5():
    for alpha in (0, 1, 127, 200, 255):
        assert (_round_trip(_solid((0, 0, 0, alpha)), xenos.DXT5)[..., 3] == alpha).all()


@pytest.mark.parametrize("fmt", dxt.FORMATS)
def test_gradient_error_is_bounded(fmt):
    ramp = np.arange(32) * 8
    image = np.empty((32, 32, 4), np.uint8)
    image[..., 0] = ramp[None, :]
    image[..., 1] = ramp[None, :]
    image[..., 2] = 255 - ramp[None, :]  # runs against the other channels
    image[..., 3] = 255
    error = np.abs(_round_trip(image, fmt).astype(int) - image.astype(int))
    assert error.max() <= 10 and error.mean() < 4


@pytest.mark.parametrize("fmt, bound", [(xenos.DXT3, 8), (xenos.DXT5, 3)])
def test_alpha_gradient_error_is_bounded(fmt, bound):
    image = _solid((40, 80, 120, 0), 16)
    image[..., 3] = (np.arange(16) * 17)[None, :]
    assert np.abs(_round_trip(image, fmt)[..., 3].astype(int) - image[..., 3]).max() <= bound


def test_dxt1_keeps_transparent_texels():
    image = _solid((0, 0, 255, 255), 4)
    image[:2] = (0, 255, 0, 0)
    out = _round_trip(image, xenos.DXT1)
    assert (out[:2, :, 3] == 0).all()
    assert np.array_equal(out[2:], image[2:])


def test_decodes_a_hand_made_dxt1_block():
    # c0 = red, c1 = blue, rows use indices 0..3
    data = struct.pack("<HHI", 0xF800, 0x001F, 0xFFAA5500)
    out = dxt.decode(data, 4, 4, xenos.DXT1)
    assert [tuple(out[row, 0]) for row in range(4)] == [
        (0, 0, 255, 255), (255, 0, 0, 255), (85, 0, 170, 255), (170, 0, 85, 255)]


@pytest.mark.parametrize("size", [(1, 1), (2, 8), (6, 5)])
def test_sizes_below_and_between_blocks(size):
    width, height = size
    image = np.tile(np.array((255, 0, 0, 255), np.uint8), (height, width, 1))
    assert np.array_equal(_round_trip(image, xenos.DXT5), image)


def test_halve_averages_2x2_and_keeps_a_side_of_one():
    image = np.zeros((2, 2, 4), np.uint8)
    image[0] = 200
    assert (dxt.halve(image) == 100).all() and dxt.halve(image).shape == (1, 1, 4)
    assert dxt.halve(np.zeros((1, 8, 4), np.uint8)).shape == (1, 4, 4)
