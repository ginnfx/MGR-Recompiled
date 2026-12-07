"""CRILAYLA decompression: C helper (prebuilt in the mod tools download, else built on first use)
with the Python fallback from mgr_cpk."""
import ctypes
import hashlib
import os
import subprocess
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
_SOURCE = os.path.join(_HERE, "crilayla.c")
_CACHE = os.path.join(os.path.expanduser("~"), ".cache", "mgr-modconv")
_PREFIX_SIZE = 0x100
_lib = None


_BUNDLED_NAME = "crilayla.so"  # prebuilt by scripts/package-modtools.sh


def bundled_library_path():
    """The prebuilt helper inside the mod tools download (a frozen build), else None."""
    bundle = getattr(sys, "_MEIPASS", None) if getattr(sys, "frozen", False) else None
    return os.path.join(bundle, _BUNDLED_NAME) if bundle else None


def _library_path():
    bundled = bundled_library_path()
    if bundled and os.path.exists(bundled):
        return bundled
    with open(_SOURCE, "rb") as f:
        digest = hashlib.sha1(f.read()).hexdigest()[:12]
    return os.path.join(_CACHE, f"crilayla-{digest}.so")


def _build(path):
    """Compile the helper to a private temp name, then move it into place (atomic)."""
    os.makedirs(_CACHE, exist_ok=True)
    temp = f"{path}.{os.getpid()}.tmp"
    try:
        subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-o", temp, _SOURCE], check=True, capture_output=True)
        os.replace(temp, path)
    finally:
        if os.path.exists(temp):
            os.remove(temp)


def _open(path):
    lib = ctypes.CDLL(path)
    lib.crilayla_decompress.restype = ctypes.c_long
    lib.crilayla_decompress.argtypes = [ctypes.c_char_p, ctypes.c_size_t,
                                        ctypes.c_char_p, ctypes.c_size_t]
    return lib


def _load():
    global _lib
    if _lib is not None:
        return _lib or None
    path = _library_path()
    try:
        if not os.path.exists(path):
            _build(path)
        try:
            _lib = _open(path)
        except OSError:  # a damaged cached file: rebuild it once
            if path == bundled_library_path():
                raise
            os.remove(path)
            _build(path)
            _lib = _open(path)
    except (OSError, subprocess.CalledProcessError) as err:
        print(f"modconv: C CRILAYLA helper unavailable ({err}); using the slow Python decoder",
              file=sys.stderr)
        _lib = False
    return _lib or None


def decompress(src):
    """Return the decompressed payload (prefix + body) of a CRILAYLA blob."""
    lib = _load()
    if lib is None:
        sys.path.insert(0, os.path.join(_HERE, "..", "..", "..", "assets"))
        import mgr_cpk  # noqa: E402  (fallback only)
        return mgr_cpk.crilayla(src)
    usize = int.from_bytes(src[8:12], "little")
    out = ctypes.create_string_buffer(usize + _PREFIX_SIZE)
    written = lib.crilayla_decompress(src, len(src), out, len(out))
    if written < 0:
        raise ValueError(f"CRILAYLA stream is damaged (error {written})")
    return out.raw[:written]
