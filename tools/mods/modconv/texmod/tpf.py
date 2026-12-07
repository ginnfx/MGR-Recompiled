"""TexMod .tpf packs.

A pack is a normal ZIP with every byte pair XORed with a4 3f (so "PK" reads f4 74).
Entries are encrypted with ZipCrypto, but the "password" is a fixed 42-byte key
rather than text, so zipfile cannot open them. Decrypting the 12-byte header and
the deflate stream by hand gives the DDS payload.
"""
import io
import os
import struct
import zipfile
import zlib
from dataclasses import dataclass

XOR_KEY = b"\xa4\x3f"
MAX_ENTRY_BYTES = 512 << 20  # one unpacked texture; a DDS this size does not fit the 360 game anyway
MAX_PACK_BYTES = 2 << 30
# TexMod's fixed ZipCrypto key (opentpf / SaltTPF), not a text password.
ZIPCRYPTO_KEY = bytes([
    0x73, 0x2A, 0x63, 0x7D, 0x5F, 0x0A, 0xA6, 0xBD,
    0x7D, 0x65, 0x7E, 0x67, 0x61, 0x2A, 0x7F, 0x7F,
    0x74, 0x61, 0x67, 0x5B, 0x60, 0x70, 0x45, 0x74,
    0x5C, 0x22, 0x74, 0x5D, 0x6E, 0x6A, 0x73, 0x41,
    0x77, 0x6E, 0x46, 0x47, 0x77, 0x49, 0x0C, 0x4B,
    0x46, 0x6F,
])


class PackError(ValueError):
    """The pack is damaged or an entry cannot be read."""


@dataclass(frozen=True)
class Entry:
    name: str
    hash_value: int    # 0x... from the entry name, or None for texmod.def
    dds: bytes


def _crc_table():
    table = []
    for value in range(256):
        crc = value
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if crc & 1 else 0)
        table.append(crc)
    return table


_TABLE = _crc_table()


def _crc_byte(crc, byte):
    return ((crc >> 8) ^ _TABLE[(crc ^ byte) & 0xFF]) & 0xFFFFFFFF


def _de_xor(data):
    # numpy is already required by the converter and makes a 100 MB pack quick.
    import numpy
    out = numpy.frombuffer(data, dtype=numpy.uint8).copy()
    out[0::2] ^= XOR_KEY[0]
    out[1::2] ^= XOR_KEY[1]
    return out.tobytes()


def _new_keys():
    keys = [305419896, 591751049, 878082192]
    for byte in ZIPCRYPTO_KEY:
        _update_keys(keys, byte)
    return keys


def _update_keys(keys, byte):
    keys[0] = _crc_byte(keys[0], byte)
    keys[1] = (keys[1] + (keys[0] & 0xFF)) & 0xFFFFFFFF
    keys[1] = (keys[1] * 134775813 + 1) & 0xFFFFFFFF
    keys[2] = _crc_byte(keys[2], (keys[1] >> 24) & 0xFF)


def _decrypt(data):
    keys = _new_keys()
    out = bytearray(data)
    for index, byte in enumerate(out):
        temp = (keys[2] & 0xFFFF) | 2
        out[index] = byte ^ (((temp * (temp ^ 1)) >> 8) & 0xFF)
        _update_keys(keys, out[index])
    return bytes(out)


def _hash_from_name(name):
    stem = name.rsplit("_0x", 1)[-1].rsplit(".", 1)[0]
    try:
        return int(stem, 16)
    except ValueError:
        return None


LOCAL_HEADER_SIGNATURE = b"PK\x03\x04"
LOCAL_HEADER_SIZE = 30
LOCAL_NAME_LEN_OFFSET = 26


def _entry_bytes(archive, raw, info):
    head = info.header_offset
    if raw[head:head + 4] != LOCAL_HEADER_SIGNATURE:
        raise PackError(f"{archive}: {info.filename} has a bad local header")
    name_len, extra_len = struct.unpack_from("<HH", raw, head + LOCAL_NAME_LEN_OFFSET)
    start = head + LOCAL_HEADER_SIZE + name_len + extra_len
    if start + info.compress_size > len(raw):
        raise PackError(f"{archive}: {info.filename} runs past the end of the pack")
    return raw[start:start + info.compress_size]


def _inflate(path, info, payload, limit):
    """Raw-deflate payload, never producing more than limit bytes (the size the entry declares)."""
    inflater = zlib.decompressobj(-15)
    try:
        out = inflater.decompress(payload, limit + 1)
    except zlib.error as err:
        raise PackError(f"{path}: {info.filename} is damaged ({err})") from err
    if len(out) > limit:
        raise PackError(f"{path}: {info.filename} expands past its declared size ({limit} bytes)")
    return out


def read_pack(path):
    """All texture entries of a .tpf, DDS payload decrypted. texmod.def is skipped."""
    if os.path.getsize(path) > MAX_PACK_BYTES:
        raise PackError(f"{path}: pack is too large")
    with open(path, "rb") as handle:
        raw = _de_xor(handle.read())
    try:
        bundle = zipfile.ZipFile(io.BytesIO(raw))
    except zipfile.BadZipFile as err:
        raise PackError(f"{path}: not a TexMod pack ({err})") from err
    entries = []
    with bundle:
        for info in bundle.infolist():
            if info.is_dir() or info.filename.lower().endswith(".def"):
                continue
            limit = min(info.file_size, MAX_ENTRY_BYTES)
            if info.file_size > MAX_ENTRY_BYTES:
                raise PackError(f"{path}: {info.filename} is too large ({info.file_size} bytes)")
            payload = _entry_bytes(path, raw, info)
            if info.flag_bits & 0x1:
                payload = _decrypt(payload)[12:]
            if info.compress_type == zipfile.ZIP_DEFLATED:
                payload = _inflate(path, info, payload, limit)
            elif info.compress_type != zipfile.ZIP_STORED:
                raise PackError(f"{path}: {info.filename} uses compression {info.compress_type}")
            if payload[:4] != b"DDS ":
                raise PackError(f"{path}: {info.filename} is not a DDS")
            entries.append(Entry(info.filename, _hash_from_name(info.filename), payload))
    return entries
