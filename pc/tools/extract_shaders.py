#!/usr/bin/env python3
"""Writes every D3D9 shader in MGR's shader archives (GameData/shader*.dat, PlatinumGames DAT files of .vso/.pso
entries) as <vs|ps>_<hash>.bin, the dump format of the framework's runtime, for `make shaders SHADER_SRC=...`.
The hash is sm3_hash (runtime/sm3msl.h): FNV-1a 32 of the bytecode up to and including the end token.

usage: extract_shaders.py GAMEDATA_DIR OUT_DIR
"""
import os
import struct
import sys

ARCHIVES = ("shader.dat", "shader2.dat", "shadereff.dat")
END_TOKEN = 0x0000FFFF
VERTEX_VERSION = 0xFFFE
PIXEL_VERSION = 0xFFFF


def dat_entries(path):
    """(name, bytes) of each entry of a PlatinumGames DAT archive."""
    data = open(path, "rb").read()
    magic, count, offsets, _extensions, names, sizes = struct.unpack_from("<4sIIIII", data, 0)
    if magic != b"DAT\0":
        raise ValueError("%s: not a DAT archive" % path)
    name_length = struct.unpack_from("<I", data, names)[0]
    for index in range(count):
        offset = struct.unpack_from("<I", data, offsets + 4 * index)[0]
        size = struct.unpack_from("<I", data, sizes + 4 * index)[0]
        start = names + 4 + index * name_length
        name = data[start:start + name_length].split(b"\0")[0].decode("ascii", "replace")
        yield name, data[offset:offset + size]


def shader_tokens(blob):
    """The bytecode up to and including the end token (comments skipped by length), or None if it isn't SM2+."""
    if len(blob) < 8 or len(blob) % 4:
        return None
    tokens = struct.unpack("<%dI" % (len(blob) // 4), blob)
    if tokens[0] >> 16 not in (VERTEX_VERSION, PIXEL_VERSION) or (tokens[0] >> 8 & 0xFF) < 2:
        return None
    index = 1
    while index < len(tokens) and tokens[index] != END_TOKEN:
        token = tokens[index]
        if token & 0xFFFF == 0xFFFE:
            index += 1 + (token >> 16)   # a comment: its length in the high word
        else:
            index += 1 + (token >> 24 & 0x0F)   # an instruction: its length in bits 24-27
    if index >= len(tokens):
        return None
    return blob[:4 * (index + 1)]


def fnv1a(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    game_data, out_dir = sys.argv[1], sys.argv[2]
    os.makedirs(out_dir, exist_ok=True)
    written = skipped = 0
    for archive in ARCHIVES:
        path = os.path.join(game_data, archive)
        if not os.path.exists(path):
            print("extract_shaders: %s missing, skipped" % archive)
            continue
        for name, blob in dat_entries(path):
            tokens = shader_tokens(blob)
            if tokens is None:
                print("extract_shaders: %s/%s is not SM2+ bytecode, skipped" % (archive, name))
                skipped += 1
                continue
            stage = "vs" if struct.unpack_from("<I", tokens)[0] >> 16 == VERTEX_VERSION else "ps"
            out_path = os.path.join(out_dir, "%s_%08x.bin" % (stage, fnv1a(tokens)))
            if not os.path.exists(out_path):
                with open(out_path, "wb") as out:
                    out.write(tokens)
                written += 1
    print("extract_shaders: %d shaders written to %s (%d skipped)" % (written, out_dir, skipped))


if __name__ == "__main__":
    main()
