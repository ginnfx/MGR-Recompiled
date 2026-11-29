"""Work out what a PC input is and list its game files.

Kinds: mod_folder, zip (unpacked to a temporary folder, then read like a mod folder), archive
(a single .dat/.dtt), texmod (.tpf pack), save (PC MGR.sav), file (any other single file).
Files are listed as {archive path: host path}; archive paths drop a GameData/ prefix and one
wrapper folder (ModName/pl/... -> pl/...).
"""
import contextlib
import os
import tempfile
import zipfile
from dataclasses import dataclass

from .formats import dat

MOD_FOLDER, ZIP, ARCHIVE, TEXMOD, SAVE, FILE = "mod_folder", "zip", "archive", "texmod", "save", "file"
SKIP_NAMES = {".ds_store", "thumbs.db", "desktop.ini"}
ZIP_MAGIC = b"PK\x03\x04"
# TPF = ZIP with every byte pair XORed with a4 3f, so "PK" reads as f4 74.
TPF_MAGIC = bytes([ZIP_MAGIC[0] ^ 0xA4, ZIP_MAGIC[1] ^ 0x3F])
PC_SAVE_NAME = "mgr.sav"
PC_SAVE_SIZE = 109728
OTHER_ARCHIVES = {b"7z\xbc\xaf": "7-Zip", b"Rar!": "RAR"}
HEAD_SIZE = 8


class InputError(RuntimeError):
    """The input cannot be read; the message says why."""


@dataclass(frozen=True)
class ModInput:
    kind: str
    name: str     # default name for the output mod folder
    files: dict   # {archive path: host path}


def _read_head(path):
    with open(path, "rb") as f:
        return f.read(HEAD_SIZE)


def archive_path(rel, top_folders):
    """Archive path for a file inside a mod folder, or None for files outside the game tree."""
    parts = [p for p in rel.replace("\\", "/").split("/") if p]
    lower = [p.lower() for p in parts]
    if "gamedata" in lower:
        parts = parts[len(lower) - lower[::-1].index("gamedata"):]
    elif len(parts) > 2 and lower[0] not in top_folders and lower[1] in top_folders:
        parts = parts[1:]  # one wrapper folder around the game tree
    return "/".join(parts) if parts else None


def folder_files(root, top_folders):
    out = {}
    for folder, dirs, names in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not d.startswith("."))
        for name in sorted(names):
            if name.lower() in SKIP_NAMES or name.startswith("."):
                continue
            full = os.path.join(folder, name)
            rel = archive_path(os.path.relpath(full, root), top_folders)
            if rel:
                out[rel] = full
    return out


def _unpack_zip(path, dest):
    """Extract a ZIP into dest, refusing absolute paths, '..' and encrypted entries."""
    try:
        with zipfile.ZipFile(path) as archive:
            for info in archive.infolist():
                name = info.filename.replace("\\", "/")
                if info.is_dir() or name.startswith("/") or ".." in name.split("/"):
                    continue
                if info.flag_bits & 0x1:
                    raise InputError(f"{os.path.basename(path)}: {name} is password protected")
                target = os.path.join(dest, *name.split("/"))
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with archive.open(info) as src, open(target, "wb") as out:
                    while chunk := src.read(1 << 20):
                        out.write(chunk)
    except zipfile.BadZipFile as err:
        raise InputError(f"{os.path.basename(path)}: damaged ZIP ({err})") from err


def _stem(path):
    return os.path.splitext(os.path.basename(os.path.normpath(path)))[0]


@contextlib.contextmanager
def open_input(path, sources):
    """Yield the ModInput for path; temporary files (unpacked ZIPs) live until the block ends."""
    if not os.path.exists(path):
        raise InputError(f"{path} does not exist")
    top = sources.top_folders()
    if os.path.isdir(path):
        yield ModInput(MOD_FOLDER, _stem(path), folder_files(path, top))
        return
    head = _read_head(path)
    base = os.path.basename(path)
    for magic, kind in OTHER_ARCHIVES.items():
        if head.startswith(magic):
            raise InputError(f"{base}: {kind} archives are not read here; unpack it and pass the folder")
    if head.startswith(ZIP_MAGIC):
        with tempfile.TemporaryDirectory(prefix="modconv-") as tmp:
            _unpack_zip(path, tmp)
            yield ModInput(ZIP, _stem(path), folder_files(tmp, top))
        return
    if head.startswith(TPF_MAGIC) and base.lower().endswith(".tpf"):
        yield ModInput(TEXMOD, _stem(path), {base: path})
        return
    if base.lower() == PC_SAVE_NAME or os.path.getsize(path) == PC_SAVE_SIZE:
        yield ModInput(SAVE, _stem(path), {base: path})
        return
    if dat.is_dat(head + b"\0" * dat.HEADER_SIZE):
        rel = sources.path_of(base)
        if rel is None:
            raise InputError(f"{base}: the game has no archive of that name; put it in a folder that "
                             "mirrors the game's paths (pl/, ui/, ...)")
        yield ModInput(ARCHIVE, _stem(path), {rel: path})
        return
    yield ModInput(FILE, _stem(path), {base: path})
