"""Read entries from CRI CPK archives (360 and PC use the same big-endian @UTF tables)."""
import os
import sys

from . import crilayla

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "assets"))
import mgr_cpk  # noqa: E402


class CpkArchive:
    """Lazy reader for one CPK. Paths use forward slashes, lower case keys."""

    def __init__(self, path):
        self.path = path
        toc = mgr_cpk.read_toc(path)
        self._base = toc["base"]
        self._entries = {}
        for row in toc["files"]:
            name = (row["DirName"] + "/" if row["DirName"] else "") + row["FileName"]
            self._entries[name.lower()] = row

    def names(self):
        return list(self._entries)

    def __contains__(self, name):
        return name.lower() in self._entries

    def read(self, name):
        row = self._entries[name.lower()]
        with open(self.path, "rb") as f:
            f.seek(row["FileOffset"] + self._base)
            raw = f.read(row["FileSize"])
        if len(raw) != row["FileSize"]:
            raise ValueError(f"{self.path}: {name} is cut short ({len(raw)} of {row['FileSize']} bytes)")
        if raw[:8] == b"CRILAYLA":
            return crilayla.decompress(raw)
        return raw


class CpkSet:
    """Several CPKs searched in order; a later archive wins (patch data over base data)."""

    def __init__(self, paths):
        self.archives = [CpkArchive(p) for p in paths if os.path.exists(p)]

    def find(self, name):
        for archive in reversed(self.archives):
            if name in archive:
                return archive
        return None

    def read(self, name):
        archive = self.find(name)
        if archive is None:
            raise KeyError(name)
        return archive.read(name)

    def names(self):
        seen = {}
        for archive in self.archives:
            for n in archive.names():
                seen[n] = True
        return list(seen)
