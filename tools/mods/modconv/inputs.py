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
MAX_ZIP_MEMBER_BYTES = 1 << 30   # one unpacked file
MAX_ZIP_TOTAL_BYTES = 4 << 30    # everything a ZIP unpacks to
MAX_ZIP_ENTRIES = 100_000
COPY_CHUNK = 1 << 20
UNSAFE_PATH = "unsafe_path"


class InputError(RuntimeError):
    """The input cannot be read; the message says why."""


@dataclass(frozen=True)
class ModInput:
    kind: str
    name: str     # default name for the output mod folder
    files: dict   # {archive path: host path}
    skipped: tuple = ()  # ((name, reason)) of entries left out because their path is unsafe


def _is_container(path):
    """True when the file starts like an archive or pack, whatever its size or name."""
    head = _read_head(path)
    if head.startswith(ZIP_MAGIC) or any(head.startswith(magic) for magic in OTHER_ARCHIVES):
        return True
    if head.startswith(TPF_MAGIC) and path.lower().endswith(".tpf"):
        return True
    return dat.is_dat(head + b"\0" * dat.HEADER_SIZE)


def is_save(path):
    """A PC MGR.sav: named like one or exactly its size, and not an archive that happens to match."""
    if os.path.isdir(path):
        return False
    named = os.path.basename(path).lower() == PC_SAVE_NAME
    return (named or os.path.getsize(path) == PC_SAVE_SIZE) and not _is_container(path)


def _is_save_bundle(names):
    """A ZIP holds a save bundle when it has one save and only readme documents beside it."""
    names = [n for n in names if not n.endswith("/") and
             os.path.basename(n).lower() not in SKIP_NAMES and not os.path.basename(n).startswith(".")]
    saves = [n for n in names if os.path.basename(n).lower() == PC_SAVE_NAME]
    documents = {".txt", ".md", ".nfo"}
    return len(saves) == 1 and all(
        n == saves[0] or os.path.splitext(n)[1].lower() in documents for n in names)


def save_member_in_zip(path):
    """Path of the save inside a save-only ZIP, or None when the file is not one."""
    if not path.lower().endswith(".zip") or not os.path.isfile(path):
        return None
    try:
        with zipfile.ZipFile(path) as archive:
            names = archive.namelist()
    except (zipfile.BadZipFile, OSError):
        return None
    if any(_unsafe_name(n) for n in names) or not _is_save_bundle(names):
        return None
    return next(n for n in names if os.path.basename(n).lower() == PC_SAVE_NAME)


def _read_head(path):
    with open(path, "rb") as f:
        return f.read(HEAD_SIZE)


def archive_path(rel, top_folders):
    """Archive path for a file inside a mod folder, or None for files outside the game tree."""
    parts = [p for p in rel.replace("\\", "/").split("/") if p]
    if ".." in parts:
        return None
    lower = [p.lower() for p in parts]
    if "gamedata" in lower:
        parts = parts[len(lower) - lower[::-1].index("gamedata"):]
    elif len(parts) > 2 and lower[0] not in top_folders and lower[1] in top_folders:
        parts = parts[1:]  # one wrapper folder around the game tree
    return "/".join(parts) if parts else None


def folder_files(root, top_folders, skipped=None):
    """{archive path: host path}; skipped (a list) collects (name, reason) of unsafe names."""
    out = {}
    for folder, dirs, names in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not d.startswith("."))
        for name in sorted(names):
            if name.lower() in SKIP_NAMES or name.startswith("."):
                continue
            full = os.path.join(folder, name)
            relative = os.path.relpath(full, root)
            rel = archive_path(relative, top_folders)
            if rel:
                out[rel] = full
            elif skipped is not None and ".." in relative.replace("\\", "/").split("/"):
                skipped.append((relative, "its path climbs out of the mod folder"))
    return out


def _unsafe_name(name):
    parts = name.replace("\\", "/").split("/")
    return name.replace("\\", "/").startswith("/") or ".." in parts


def _check_zip_sizes(path, infos):
    base = os.path.basename(path)
    if len(infos) > MAX_ZIP_ENTRIES:
        raise InputError(f"{base}: too large to unpack ({len(infos)} entries)")
    total = 0
    for info in infos:
        if info.file_size > MAX_ZIP_MEMBER_BYTES:
            raise InputError(f"{base}: {info.filename} is too large to unpack ({info.file_size} bytes)")
        total += info.file_size
    if total > MAX_ZIP_TOTAL_BYTES:
        raise InputError(f"{base}: too large to unpack ({total} bytes in all)")


def _unpack_zip(path, dest):
    """Extract a ZIP into dest, skipping absolute paths and '..' and refusing encrypted or oversized
    entries. Returns ((name, reason)) for the skipped entries."""
    skipped = []
    try:
        with zipfile.ZipFile(path) as archive:
            infos = [i for i in archive.infolist() if not i.is_dir()]
            _check_zip_sizes(path, infos)
            for info in infos:
                name = info.filename.replace("\\", "/")
                if _unsafe_name(info.filename):
                    skipped.append((info.filename, "its path leaves the mod folder"))
                    continue
                if info.flag_bits & 0x1:
                    raise InputError(f"{os.path.basename(path)}: {name} is password protected")
                target = os.path.join(dest, *name.split("/"))
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with archive.open(info) as src, open(target, "wb") as out:
                    while chunk := src.read(COPY_CHUNK):
                        out.write(chunk)
    except zipfile.BadZipFile as err:
        raise InputError(f"{os.path.basename(path)}: damaged ZIP ({err})") from err
    except OSError as err:
        raise InputError(f"{os.path.basename(path)}: cannot unpack ({err})") from err
    return tuple(skipped)


def _stem(path):
    return os.path.splitext(os.path.basename(os.path.normpath(path)))[0]


@contextlib.contextmanager
def open_input(path, sources):
    """Yield the ModInput for path; temporary files (unpacked ZIPs) live until the block ends."""
    if not os.path.exists(path):
        raise InputError(f"{path} does not exist")
    if os.path.isdir(path):
        skipped = []
        files = folder_files(path, sources.top_folders(), skipped)
        yield ModInput(MOD_FOLDER, _stem(path), files, tuple(skipped))
        return
    head = _read_head(path)
    base = os.path.basename(path)
    for magic, kind in OTHER_ARCHIVES.items():
        if head.startswith(magic):
            raise InputError(f"{base}: {kind} archives are not read here; unpack it and pass the folder")
    if head.startswith(ZIP_MAGIC):
        member = save_member_in_zip(path)
        with tempfile.TemporaryDirectory(prefix="modconv-") as tmp:
            skipped = list(_unpack_zip(path, tmp))
            if member is not None:
                yield ModInput(SAVE, _stem(path), {member: os.path.join(tmp, *member.split("/"))})
                return
            files = folder_files(tmp, sources.top_folders(), skipped)
            yield ModInput(ZIP, _stem(path), files, tuple(skipped))
        return
    if head.startswith(TPF_MAGIC) and base.lower().endswith(".tpf"):
        yield ModInput(TEXMOD, _stem(path), {base: path})
        return
    if is_save(path):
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
