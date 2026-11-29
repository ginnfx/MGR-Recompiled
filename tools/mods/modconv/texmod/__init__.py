"""TexMod / HD texture packs: read the pack, map its hashes to PC textures, apply the DDS."""
from .tpf import Entry, PackError, read_pack

__all__ = ["Entry", "PackError", "read_pack"]
