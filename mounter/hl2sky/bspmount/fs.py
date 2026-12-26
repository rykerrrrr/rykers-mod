"""Search path for a map: its own PAK lump, then the game folders (loose files and VPKs). Read only.
Sound VPKs are never opened."""
import os
from hl2mount.vpk import VPK

HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"

ZIP_MAX_ENTRY = 32 << 20   # one file in a map's PAK/zip may unpack to this at most
ZIP_MAX_TOTAL = 256 << 20  # all unpacked bytes read from one PAK/zip together, repeated entries included
ZIP_MAX_RATIO = 256        # unpacked/packed ratio limit for entries over 1 MB


def norm(p):
    """Relative path inside a game/container; None for traversal, absolute, drive/UNC or stream (:) paths."""
    if not isinstance(p, str):
        return None
    p = p.replace("\\", "/")
    if "\x00" in p or ":" in p or p.startswith("/"):
        return None
    while p.startswith("./"):
        p = p[2:].lstrip("/")
    parts = []
    for part in p.split("/"):
        if part in ("", "."):
            continue
        if part == "..":
            return None
        parts.append(part)
    return "/".join(parts).lower() if parts else None


def safe_file(root, p):
    """The real path of p under root, or None if it would leave root."""
    p = norm(p)
    if not p:
        return None
    try:
        base = os.path.realpath(root)
        fn = os.path.realpath(os.path.join(base, p))
    except (OSError, ValueError):
        return None
    return fn if os.path.normcase(fn).startswith(os.path.normcase(base) + os.sep) else None


def _zip_read(z, info, remaining):
    if info.file_size > ZIP_MAX_ENTRY:
        raise ValueError("ZIP entry %s is too large (%d bytes unpacked; %d at most)" % (info.filename, info.file_size, ZIP_MAX_ENTRY))
    if info.compress_size and info.file_size > (1 << 20) and info.file_size > ZIP_MAX_RATIO * info.compress_size:
        raise ValueError("ZIP entry %s is too compressed (%d -> %d bytes)" % (info.filename, info.compress_size, info.file_size))
    limit = ZIP_MAX_ENTRY if remaining is None else min(ZIP_MAX_ENTRY, max(0, remaining))
    if info.file_size > limit:
        raise ValueError("ZIP entries read exceed the %d byte budget" % ZIP_MAX_TOTAL)
    out = bytearray()
    with z.open(info) as f:   # stream it: a header may lie about the size
        while len(out) <= limit:
            b = f.read(min(1 << 20, limit + 1 - len(out)))
            if not b:
                break
            out += b
    if len(out) > limit:
        if limit < ZIP_MAX_ENTRY:
            raise ValueError("ZIP entries read exceed the %d byte budget" % ZIP_MAX_TOTAL)
        raise ValueError("ZIP entry %s unpacks to more than %d bytes" % (info.filename, limit))
    return bytes(out)


class Source:
    """One place to look: a zip (PAK lump), a VPK, or a loose game folder."""

    def __init__(self, kind, label, obj):
        self.kind, self.label, self.obj = kind, label, obj
        self.zip_used = 0
        if kind == "zip":
            self.names = {}
            for n in obj.namelist():
                q = norm(n)
                if q and q not in self.names:
                    self.names[q] = n

    def has(self, p):
        p = norm(p)
        if not p:
            return False
        if self.kind == "zip":
            return p in self.names
        if self.kind == "vpk":
            return self.obj.has(p)
        fn = safe_file(self.obj, p)
        return bool(fn and os.path.isfile(fn))

    def read(self, p):
        p = norm(p)
        if not p:
            return None
        if self.kind == "zip":
            n = self.names.get(p)
            if not n:
                return None
            data = _zip_read(self.obj, self.obj.getinfo(n), ZIP_MAX_TOTAL - self.zip_used)
            self.zip_used += len(data)   # repeated reads count too: the budget limits total unpack work
            return data
        if self.kind == "vpk":
            return self.obj.read(p)
        fn = safe_file(self.obj, p)
        if fn and os.path.isfile(fn) and os.path.getsize(fn) > 0:   # hl2sky: an empty loose bsp (d2_coast_02 is 0 bytes) falls through to the VPKs
            with open(fn, "rb") as f:
                return f.read()
        return None

    def list(self, prefix):
        q = "" if prefix == "" else norm(prefix)
        if q is None:
            return []
        if self.kind == "zip":
            return [k for k in self.names if k.startswith(q)]
        if self.kind == "vpk":
            return self.obj.list(q)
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
        if not p:
            return None
        for s in self.sources:
            d = s.read(p)
            if d is not None:
                self.hits[s.label] = self.hits.get(s.label, 0) + 1
                return d
        return None

    def has(self, path):
        p = norm(path)
        if not p:
            return False
        return any(s.has(p) for s in self.sources)

    def list(self, prefix=""):
        p = "" if prefix == "" else norm(prefix)
        if p is None:
            return []
        out = set()
        for s in self.sources:
            out.update(s.list(p))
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
    if not n:
        return None, None
    if not n.endswith(".bsp"):
        n += ".bsp"
    if not n.startswith("maps/"):
        n = "maps/" + n
    for g in games:
        fn = safe_file(g, n)
        if fn and os.path.isfile(fn) and os.path.getsize(fn) > 0:   # hl2sky: an empty loose bsp (d2_coast_02 is 0 bytes) falls through to the VPKs
            with open(fn, "rb") as f:
                return f.read(), fn
    for g in games:
        for v in game_vpks(g):
            if v.has(n):
                return v.read(n), v.dir_path + " :: " + n
    return None, None
