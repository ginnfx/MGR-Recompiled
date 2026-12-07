"""Vanilla game data the converter compares against: the 360 CPKs (required) and PC GameData (optional)."""
import glob
import os

from .cri import cpk
from .formats import dat

DATA_ROOT = os.path.expanduser("~/Library/Application Support/MGR-Recompiled")
DEFAULT_MEDIA = os.path.join(DATA_ROOT, "game", "media")
DEFAULT_MODS = os.path.join(DATA_ROOT, "mods")
DEFAULT_PC = os.path.expanduser("~/Library/Application Support/Steam/steamapps/common/"
                                "METAL GEAR RISING REVENGEANCE/GameData")
CPK_NAMES = ("data000.cpk", "data001.cpk")
PC_CPK_NAMES = CPK_NAMES + ("data002.cpk", "data003.cpk", "data004.cpk", "data005.cpk", "data006.cpk",
                             "data104.cpk", "data105.cpk", "data106.cpk", "data107.cpk", "data108.cpk")


TITLE_ID = "4B4E080A"
DLC_CONTENT = "00000002"           # Xbox content type of DLC packages
TITLE_UPDATE_GAME_DIR = "game-tu4"  # src/mgr_title_update.h
TITLE_UPDATE_DATA_DIR = "update"


def installed_extra_cpks(media_dir):
    """CPKs the game reads after data000/001 when they are installed in the app's data folder:
    the title update 4 patch data, then DLC packages (<data root>/game/media is media_dir)."""
    root = glob.escape(os.path.dirname(os.path.dirname(os.path.abspath(media_dir))))
    patch = glob.glob(os.path.join(root, TITLE_UPDATE_GAME_DIR, TITLE_UPDATE_DATA_DIR, "patch_data", "*.cpk"))
    dlc = glob.glob(os.path.join(root, "user", "*", TITLE_ID, DLC_CONTENT, "*", "data*.cpk"))
    return sorted(patch) + sorted(dlc, key=os.path.basename)


class SourceError(RuntimeError):
    """The 360 game data needed for every conversion is missing."""


def default_pc_dir():
    return DEFAULT_PC if os.path.isdir(DEFAULT_PC) else None


class Sources:
    """x360 and pc are CpkSets (pc may be None). Parsed vanilla archives are cached per path."""

    def __init__(self, x360, pc, media_dir=None, sound=None):
        self.x360 = x360
        self.pc = pc
        self.media_dir = media_dir
        self.sound = sound  # CpkSet of the 360 streamed sound CPKs (media/sound/*.cpk), or None
        self._archives = {}

    def x360_with_extras(self):
        """The 360 data plus installed title update and DLC CPKs (later ones win, like the game)."""
        extras = installed_extra_cpks(self.media_dir) if self.media_dir else []
        if not extras:
            return self.x360
        return cpk.CpkSet([os.path.join(self.media_dir, n) for n in CPK_NAMES] + extras)

    @property
    def has_pc(self):
        return self.pc is not None

    def archive(self, which, path):
        """Parsed vanilla archive ('x360' or 'pc') at path, or None when that game has no such archive."""
        key = (which, path.lower())
        if key not in self._archives:
            source = self.x360 if which == "x360" else self.pc
            data = source.read(path) if source is not None and source.find(path.lower()) else None
            self._archives[key] = dat.parse(data) if data and dat.is_dat(data) else None
        return self._archives[key]

    def child(self, which, path, name):
        archive = self.archive(which, path)
        return archive.child(name) if archive else None

    def loose(self, path):
        """Vanilla 360 bytes of a file outside any archive (data CPKs, then streamed sounds), or None."""
        for source in (self.x360, self.sound):
            if source is not None and source.find(path.lower()):
                return source.read(path.lower())
        return None

    def top_folders(self):
        return {n.split("/", 1)[0] for n in self.x360.names() if "/" in n}

    def path_of(self, basename):
        """Archive path ('pl/pl0010.dat') of a file name, when the 360 game has exactly one."""
        matches = [n for n in self.x360.names() if n.rsplit("/", 1)[-1] == basename.lower()]
        return matches[0] if len(matches) == 1 else None


def open_sources(media_dir, pc_dir):
    missing = [n for n in CPK_NAMES if not os.path.exists(os.path.join(media_dir, n))]
    if missing and len(missing) < len(CPK_NAMES):
        raise SourceError(f"{', '.join(missing)} is missing from {media_dir}")
    x360 = cpk.CpkSet([os.path.join(media_dir, n) for n in CPK_NAMES])
    if not x360.archives:
        raise SourceError(f"no 360 game data in {media_dir} (pass --game-media)")
    pc = cpk.CpkSet([os.path.join(pc_dir, n) for n in PC_CPK_NAMES]) if pc_dir else None
    sound = cpk.CpkSet(sorted(glob.glob(os.path.join(glob.escape(media_dir), "sound", "stream*.cpk"))))
    return Sources(x360, pc if pc is not None and pc.archives else None, media_dir, sound if sound.archives else None)
