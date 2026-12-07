"""Start-up check for the frozen converter: load every format (numpy), load the CRILAYLA helper and
convert one synthetic texture. Run as `mgr-modconv --self-test`; exits non-zero with the reason."""
import struct

from . import formats
from .cri import crilayla
from .formats import texture, xenos

DDS_HEADER_FLAGS = 0x1007
SIDE = 32
MIPS = 6


def _synthetic_wtb():
    levels = b"".join(b"\x11" * xenos.linear_level_size(SIDE, SIDE, xenos.DXT1, level) for level in range(MIPS))
    header = bytearray(texture.DDS_HEADER_SIZE)
    struct.pack_into("<4sIIIIIII", header, 0, b"DDS ", 124, DDS_HEADER_FLAGS, SIDE, SIDE, 0, 0, MIPS)
    header[84:88] = b"DXT1"
    dds = bytes(header) + levels
    probe = texture.build_wta(texture.WtaTable((0,), (len(dds),), (0x20000022,), (1,), ()), "<", False)
    table = texture.WtaTable((len(probe),), (len(dds),), (0x20000022,), (1,), ())
    return texture.build_wta(table, "<", False) + dds


def run():
    """Returns None when everything works, else a message."""
    registry = formats.registry()
    if registry.by_ext("wtb") is None or registry.by_ext("wmb") is None:
        return "the format registry is incomplete"
    if crilayla._load() is None:
        return "the CRILAYLA helper cannot be loaded"
    bundled = crilayla.bundled_library_path()
    if bundled is not None and crilayla._library_path() != bundled:
        return "the bundled CRILAYLA helper is missing"
    out = texture.convert_wtb(_synthetic_wtb(), "selftest.wtb")
    if texture.parse_wta(out, ">").sizes[0] == 0:
        return "the synthetic texture did not convert"
    return None
