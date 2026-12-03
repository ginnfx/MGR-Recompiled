"""DXT1/3/5 block codec for textures the pack does not ship in a usable size or format.

Images are (height, width, 4) uint8 arrays in B, G, R, A order, the byte order of an
A8R8G8B8 DDS. Blocks are in linear PC order. The encoder fits two endpoints along the
main colour axis of each 4x4 block; it favours short code over the last bit of quality.
"""
import numpy as np

from . import xenos

FORMATS = (xenos.DXT1, xenos.DXT3, xenos.DXT5)
ENCODABLE = FORMATS + (xenos.A8R8G8B8,)
ALPHA_CUTOFF = 128  # DXT1 has one alpha bit
AXIS_ITERATIONS = 8


def _expand565(packed):
    """565 words -> (..., 3) B, G, R in 0..255."""
    b, g, r = packed & 31, (packed >> 5) & 63, packed >> 11
    return np.stack(((b << 3) | (b >> 2), (g << 2) | (g >> 4), (r << 3) | (r >> 2)), axis=-1)


def _pack565(bgr):
    scaled = np.rint(np.clip(bgr, 0, 255) * (np.array((31, 63, 31)) / 255)).astype(np.int32)
    return scaled[..., 0] | (scaled[..., 1] << 5) | (scaled[..., 2] << 11)


def _palette(c0, c1, three_colour):
    """(blocks, 4, 3) colours; three_colour marks the blocks whose index 3 is transparent."""
    a, b = _expand565(c0), _expand565(c1)
    three = three_colour[:, None]
    third = np.where(three, (a + b) // 2, (2 * a + b) // 3)
    fourth = np.where(three, 0, (a + 2 * b) // 3)
    return np.stack((a, b, third, fourth), axis=1)


def _alpha_palette(a0, a1):
    """(blocks, 8) DXT5 alpha values."""
    eight = [a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)]
    six = [a0, a1] + [((5 - i) * a0 + i * a1) // 5 for i in range(1, 5)] + [a0 * 0, a0 * 0 + 255]
    return np.where((a0 > a1)[:, None], np.stack(eight, axis=1), np.stack(six, axis=1))


def _to_blocks(image):
    """(blocks, 16, 4), edge texels repeated up to a multiple of 4."""
    height, width = image.shape[:2]
    padded = np.pad(image, ((0, -height % 4), (0, -width % 4), (0, 0)), mode="edge")
    rows, cols = padded.shape[0] // 4, padded.shape[1] // 4
    return padded.reshape(rows, 4, cols, 4, 4).swapaxes(1, 2).reshape(rows * cols, 16, 4)


def _from_blocks(blocks, width, height):
    cols, rows = (width + 3) // 4, (height + 3) // 4
    image = blocks.reshape(rows, cols, 4, 4, 4).swapaxes(1, 2).reshape(rows * 4, cols * 4, 4)
    return image[:height, :width]


def _unpack_indices(packed, bits):
    """16 indices of `bits` bits each from one little-endian integer per block."""
    shifts = np.arange(16, dtype=np.uint64) * np.uint64(bits)
    return ((packed[:, None] >> shifts) & np.uint64((1 << bits) - 1)).astype(np.intp)


def _pack_indices(indices, bits):
    shifts = np.arange(16, dtype=np.uint64) * np.uint64(bits)
    return np.bitwise_or.reduce(indices.astype(np.uint64) << shifts, axis=1)


def _little(raw):
    """(blocks, n) bytes -> one unsigned integer per block."""
    shifts = np.arange(raw.shape[1], dtype=np.uint64) * np.uint64(8)
    return np.bitwise_or.reduce(raw.astype(np.uint64) << shifts, axis=1)


def _bytes_of(values, count):
    shifts = np.arange(count, dtype=np.uint64) * np.uint64(8)
    return ((values[:, None] >> shifts) & np.uint64(0xFF)).astype(np.uint8)


def decode(data, width, height, fmt):
    """Linear level bytes -> image."""
    if fmt == xenos.A8R8G8B8:
        return np.frombuffer(data, np.uint8, width * height * 4).reshape(height, width, 4).copy()
    count = ((width + 3) // 4) * ((height + 3) // 4)
    raw = np.frombuffer(data, np.uint8, count * fmt.bytes_per_block).reshape(count, fmt.bytes_per_block)
    colour = raw[:, -8:]
    c0 = _little(colour[:, 0:2]).astype(np.int32)
    c1 = _little(colour[:, 2:4]).astype(np.int32)
    indices = _unpack_indices(_little(colour[:, 4:8]), 2)
    three = (c0 <= c1) if fmt == xenos.DXT1 else np.zeros(count, bool)
    out = np.empty((count, 16, 4), np.uint8)
    out[..., :3] = np.take_along_axis(_palette(c0, c1, three), indices[..., None], axis=1)
    if fmt == xenos.DXT1:
        out[..., 3] = np.where(three[:, None] & (indices == 3), 0, 255)
    elif fmt == xenos.DXT3:
        out[..., 3] = _unpack_indices(_little(raw[:, 0:8]), 4) * 17
    else:
        palette = _alpha_palette(raw[:, 0].astype(np.int32), raw[:, 1].astype(np.int32))
        out[..., 3] = np.take_along_axis(palette, _unpack_indices(_little(raw[:, 2:8]), 3), axis=1)
    return _from_blocks(out, width, height)


def _endpoints(colours, used):
    """The two ends of each block's colours along their main axis, over the used texels."""
    weight = used[..., None].astype(np.float64)
    mean = (colours * weight).sum(axis=1) / np.maximum(weight.sum(axis=1), 1)
    centred = (colours - mean[:, None]) * weight
    covariance = np.einsum("bti,btj->bij", centred, centred)
    # Power iteration, started on the channel that varies most so it cannot start orthogonal.
    widest = np.argmax(np.einsum("bii->bi", covariance), axis=1)
    axis = covariance[np.arange(len(colours)), widest]
    for _ in range(AXIS_ITERATIONS):
        axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-9)
        axis = np.einsum("bij,bj->bi", covariance, axis)
    axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-9)
    along = np.einsum("bti,bi->bt", centred, axis)
    low = np.where(used, along, 0).min(axis=1)
    high = np.where(used, along, 0).max(axis=1)
    return mean + high[:, None] * axis, mean + low[:, None] * axis


def _colour_blocks(blocks, punch_through):
    """(blocks, 8) bytes. punch_through (DXT1 only) keeps texels under the cutoff transparent."""
    colours = blocks[..., :3].astype(np.int32)
    opaque = blocks[..., 3] >= ALPHA_CUTOFF if punch_through else np.ones(blocks.shape[:2], bool)
    three = ~opaque.all(axis=1)
    first, second = _endpoints(colours, opaque)
    a, b = _pack565(first), _pack565(second)
    # The endpoint order selects the mode: c0 > c1 is four colours, c0 <= c1 three.
    c0 = np.where(three, np.minimum(a, b), np.maximum(a, b))
    c1 = np.where(three, np.maximum(a, b), np.minimum(a, b))
    palette = _palette(c0, c1, three)
    error = ((colours[:, :, None] - palette[:, None]) ** 2).sum(axis=-1)
    error[three, :, 3] = np.iinfo(error.dtype).max  # index 3 is transparent there
    indices = np.where(opaque, error.argmin(axis=-1), 3)
    if not punch_through:
        indices[c0 == c1] = 0  # equal endpoints read as three colours in DXT1
    out = np.empty((len(blocks), 8), np.uint8)
    out[:, 0:2] = _bytes_of(c0.astype(np.uint64), 2)
    out[:, 2:4] = _bytes_of(c1.astype(np.uint64), 2)
    out[:, 4:8] = _bytes_of(_pack_indices(indices, 2), 4)
    return out


def _dxt5_alpha(alpha):
    a0, a1 = alpha.max(axis=1), alpha.min(axis=1)
    indices = np.abs(alpha[:, :, None] - _alpha_palette(a0, a1)[:, None]).argmin(axis=-1)
    indices[a0 == a1] = 0
    out = np.empty((len(alpha), 8), np.uint8)
    out[:, 0], out[:, 1] = a0, a1
    out[:, 2:8] = _bytes_of(_pack_indices(indices, 3), 6)
    return out


def encode(image, fmt):
    """Image -> linear level bytes. DXT1 uses its transparent mode where alpha is under half."""
    if fmt == xenos.A8R8G8B8:
        return image.tobytes()
    if fmt not in FORMATS:
        raise ValueError(f"cannot encode 360 format {fmt.xenos_id}")
    blocks = _to_blocks(image)
    if fmt == xenos.DXT1:
        return _colour_blocks(blocks, True).tobytes()
    alpha = blocks[..., 3].astype(np.int32)
    if fmt == xenos.DXT3:
        first = _bytes_of(_pack_indices((alpha * 15 + 127) // 255, 4), 8)
    else:
        first = _dxt5_alpha(alpha)
    return np.concatenate((first, _colour_blocks(blocks, False)), axis=1).tobytes()


def halve(image):
    """Box filter to half size (a side of 1 stays 1)."""
    wide = image.astype(np.uint16)
    if wide.shape[0] > 1:
        even = wide.shape[0] // 2 * 2
        wide = (wide[0:even:2] + wide[1:even:2] + 1) // 2
    if wide.shape[1] > 1:
        even = wide.shape[1] // 2 * 2
        wide = (wide[:, 0:even:2] + wide[:, 1:even:2] + 1) // 2
    return wide.astype(np.uint8)
