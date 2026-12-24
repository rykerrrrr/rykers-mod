"""Search path for a map: its own PAK lump, then the game folders (loose files and VPKs). Read only.
Sound VPKs are never opened."""
import os
from hl2mount.vpk import VPK

HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"


def norm(p):
    return p.replace("\\", "/").strip("/").lower()


class Source:
    """One place to look: a zip (PAK lump), a VPK, or a loose game folder."""

    def __init__(self, kind, label, obj):
        self.kind, self.label, self.obj = kind, label, obj
        if kind == "zip":
            self.names = {n.lower().replace("\\", "/"): n for n in obj.namelist()}

    def has(self, p):
        if self.kind == "zip":
            return p in self.names
        if self.kind == "vpk":
            return self.obj.has(p)
        return os.path.isfile(os.path.join(self.obj, p))

    def read(self, p):
        if self.kind == "zip":
            n = self.names.get(p)
            return self.obj.read(n) if n else None
        if self.kind == "vpk":
            return self.obj.read(p)
        fn = os.path.join(self.obj, p)
        if os.path.isfile(fn) and os.path.getsize(fn) > 0:   # hl2sky: an empty loose bsp (d2_coast_02 is 0 bytes) falls through to the VPKs
            with open(fn, "rb") as f:
                return f.read()
        return None

    def list(self, prefix):
        if self.kind == "zip":
            return [k for k in self.names if k.startswith(prefix)]
        if self.kind == "vpk":
            return self.obj.list(prefix)
        return []


def game_vpks(game_dir):
    out = []
    if not os.path.isdir(game_dir):
        return out
    for fn in sorted(os.listdir(game_dir)):
        if fn.lower().endswith("_dir.vpk") and "sound" not in fn.lower():
            try:
                out.append(VPK(os.path.join(game_dir, fn)))
            except Exception:
                pass
    return out


class FileSystem:
    def __init__(self, log=print):
        self.sources = []
        self.log = log
        self.hits = {}

    def add_zip(self, z, label):
        if z is not None:
            self.sources.append(Source("zip", label, z))

    def add_game(self, game_dir, loose=True):
        """Loose files first (like a Source game's own folder), then its VPKs (not sound)."""
        if not os.path.isdir(game_dir):
            return
        if loose:
            self.sources.append(Source("dir", game_dir, game_dir))
        for v in game_vpks(game_dir):
            self.sources.append(Source("vpk", os.path.basename(v.dir_path), v))

    def read(self, path):
        p = norm(path)
        for s in self.sources:
            d = s.read(p)
            if d is not None:
                self.hits[s.label] = self.hits.get(s.label, 0) + 1
                return d
        return None

    def has(self, path):
        p = norm(path)
        return any(s.has(p) for s in self.sources)

    def list(self, prefix=""):
        out = set()
        for s in self.sources:
            out.update(s.list(norm(prefix)))
        return sorted(out)

    def describe(self):
        return ["%s %s" % (s.kind, s.label) for s in self.sources]


def default_games(map_path):
    """The map's own game folder (if it sits in <game>\\maps), then Half-Life 2, Episode One, Episode Two."""
    games = []
    if map_path and os.path.isfile(map_path):
        d = os.path.dirname(os.path.abspath(map_path))
        if os.path.basename(d).lower() == "maps":
            games.append(os.path.dirname(d))
    for g in ("hl2", "episodic", "ep2"):
        p = os.path.join(HL2, g)
        if p.lower() not in (x.lower() for x in games):
            games.append(p)
    return games


def find_map(name, games):
    """A loose maps\\<name>.bsp in any game folder, or maps/<name>.bsp inside one of their VPKs.
    Returns (bytes, where) or (None, None)."""
    n = norm(name)
    if not n.endswith(".bsp"):
        n += ".bsp"
    if not n.startswith("maps/"):
        n = "maps/" + n
    for g in games:
        fn = os.path.join(g, n)
        if os.path.isfile(fn) and os.path.getsize(fn) > 0:   # hl2sky: an empty loose bsp (d2_coast_02 is 0 bytes) falls through to the VPKs
            with open(fn, "rb") as f:
                return f.read(), fn
    for g in games:
        for v in game_vpks(g):
            if v.has(n):
                return v.read(n), v.dir_path + " :: " + n
    return None, None
