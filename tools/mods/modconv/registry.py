"""Format registry: each format the converter knows declares how to detect, convert and verify it.

A Format handles one file at a time. A PairFormat handles two files that only convert together
(a WTA texture table and its WTP texture data). The pipeline looks formats up here instead of
branching on file extensions.
"""
from dataclasses import dataclass
from typing import Callable, Optional

# How a format is handled.
CONVERT = "convert"          # converted by convert(), checked by verify()
SAME = "same"                # byte-identical on PC and 360, copied as is
UNSUPPORTED = "unsupported"  # known format that cannot be converted (reason says why)
SKIP = "skip"                # not game data (readmes, previews)
CONTAINER = "container"      # DAT/DTT archive, walked child by child

DEFAULT_ALIGN = 16  # child alignment inside a 360 archive


class ConvertError(ValueError):
    """A file that cannot be converted; the message says which and why."""


class VerifyError(ConvertError):
    """A converted file failed its check, so it is not written."""


@dataclass(frozen=True)
class Piece:
    """One file to convert plus the vanilla copies of it (None when the game has no such file)."""
    name: str
    data: bytes
    pc_original: Optional[bytes] = None
    x360_original: Optional[bytes] = None


@dataclass(frozen=True)
class Format:
    name: str
    exts: tuple
    handling: str
    fail_kind: str = ""
    reason: str = ""
    detect: Optional[Callable[[bytes], bool]] = None
    convert: Optional[Callable[[Piece], bytes]] = None
    verify: Optional[Callable[[Piece, bytes], None]] = None  # raises VerifyError
    align: int = DEFAULT_ALIGN


@dataclass(frozen=True)
class PairFormat:
    """Two files converted together: exts = (first, second); homes = archive suffixes to look in."""
    name: str
    exts: tuple
    homes: tuple
    fail_kind: str
    convert: Callable[[Piece, Piece], tuple]
    verify: Callable[[Piece, Piece, bytes, bytes], None]
    align: int = DEFAULT_ALIGN

    handling = CONVERT


class Registry:
    def __init__(self, formats):
        self.formats = tuple(formats)
        self._by_ext = {}
        for fmt in self.formats:
            for ext in fmt.exts:
                if ext in self._by_ext:
                    raise ValueError(f"two formats claim .{ext}")
                self._by_ext[ext] = fmt

    def by_ext(self, ext):
        return self._by_ext.get(ext.lower())

    def for_file(self, name, data=b""):
        """The format of a file: content detection first (magic), then the extension."""
        for fmt in self.formats:
            detect = getattr(fmt, "detect", None)
            if detect is not None and data and detect(data):
                return fmt
        return self.by_ext(extension(name))

    def align_for(self, ext):
        fmt = self.by_ext(ext)
        return fmt.align if fmt is not None else DEFAULT_ALIGN

    def pair_member(self, ext):
        fmt = self.by_ext(ext)
        return fmt if isinstance(fmt, PairFormat) else None


def extension(name):
    base = name.replace("\\", "/").rsplit("/", 1)[-1]
    return base.rsplit(".", 1)[-1].lower() if "." in base else ""
