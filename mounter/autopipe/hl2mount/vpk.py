"""VPK reader (Valve Pak, versions 1 and 2). Read only: files are opened 'rb' and never written."""
import os, re, struct

SIG = 0x55AA1234
IN_DIR = 0x7FFF  # archive index meaning "data is inside the _dir.vpk itself"


class Entry:
    __slots__ = ("path", "crc", "preload", "archive", "offset", "length")

    def __init__(self, path, crc, preload, archive, offset, length):
        self.path, self.crc, self.preload = path, crc, preload
        self.archive, self.offset, self.length = archive, offset, length

    @property
    def size(self):
        return len(self.preload) + self.length


def _cstr(buf, pos):
    end = buf.index(b"\0", pos)
    return buf[pos:end].decode("latin-1"), end + 1


class VPK:
    def __init__(self, dir_path):
        low = dir_path.lower()
        if not low.endswith(".vpk") or re.search(r"_\d{3}\.vpk$", low):
            raise ValueError("need a *_dir.vpk file (or a single-file .vpk): " + dir_path)
        self.dir_path = dir_path
        # Black Mesa Workshop (automount): a single-file VPK ("oar_20.vpk") keeps all its data in itself (archive 0x7FFF)
        self.base = dir_path[:-len("_dir.vpk")] if low.endswith("_dir.vpk") else dir_path[:-len(".vpk")]
        with open(dir_path, "rb") as f:
            head = f.read(28)
            sig, self.version, tree_size = struct.unpack_from("<III", head, 0)
            if sig != SIG:
                raise ValueError("not a VPK: " + dir_path)
            if self.version == 1:
                self.header_size = 12
            elif self.version == 2:
                self.header_size = 28
            else:
                raise ValueError("VPK version %d not supported" % self.version)
            f.seek(self.header_size)
            tree = f.read(tree_size)
        self.tree_size = tree_size
        self.entries = {}
        self._parse(tree)

    def _parse(self, t):
        p = 0
        while True:
            ext, p = _cstr(t, p)
            if not ext:
                break
            while True:
                path, p = _cstr(t, p)
                if not path:
                    break
                while True:
                    name, p = _cstr(t, p)
                    if not name:
                        break
                    crc, npre, arc, off, ln, term = struct.unpack_from("<IHHIIH", t, p)
                    p += 18
                    if term != 0xFFFF:
                        raise ValueError("bad VPK entry terminator at %d" % p)
                    pre = bytes(t[p:p + npre])
                    p += npre
                    full = name + ("." + ext if ext != " " else "")
                    if path != " ":
                        full = path + "/" + full
                    self.entries[full.lower()] = Entry(full, crc, pre, arc, off, ln)

    def list(self, prefix=""):
        prefix = prefix.lower().replace("\\", "/")
        return sorted(k for k in self.entries if k.startswith(prefix))

    def has(self, path):
        return path.lower().replace("\\", "/") in self.entries

    def read(self, path):
        e = self.entries.get(path.lower().replace("\\", "/"))
        if e is None:
            return None
        data = e.preload
        if e.length:
            if e.archive == IN_DIR:
                fn, off = self.dir_path, self.header_size + self.tree_size + e.offset
            else:
                fn, off = "%s_%03d.vpk" % (self.base, e.archive), e.offset
            with open(fn, "rb") as f:
                f.seek(off)
                body = f.read(e.length)
            if len(body) != e.length:
                raise IOError("short read in %s" % fn)
            data += body
        return data


# hl2ws: HL2 Workshop items (app 220). Steam keeps each one as <WORKSHOP_220>\<id>\workshop_dir.vpk plus numbered
# parts workshop_000.vpk ... (the same VPK v1/v2 format; the parts are found by VPK.read as for HL2's own VPKs). Read only.
WORKSHOP_220 = os.environ.get("AUTOPIPE_WS220") or r"C:\Program Files (x86)\Steam\steamapps\workshop\content\220"   # autopipe: automount --steam-root


def workshop_dir(item):
    """An item id ("3467260234") or its folder -> the folder (it must hold workshop_dir.vpk)."""
    d = os.path.join(WORKSHOP_220, item) if str(item).isdigit() else item
    if not os.path.isfile(os.path.join(d, "workshop_dir.vpk")):
        raise FileNotFoundError("no workshop_dir.vpk in " + d)
    return d


def workshop_vpks(item):
    """The item's own VPKs (normally one *_dir.vpk), in name order. Sound-only VPKs are skipped, as for HL2."""
    d = workshop_dir(item)
    return [VPK(os.path.join(d, f)) for f in sorted(os.listdir(d))
            if f.lower().endswith("_dir.vpk") and "sound" not in f.lower()]


def workshop_items():
    """Every installed HL2 Workshop item: [(id, folder)] for folders that hold a workshop_dir.vpk."""
    if not os.path.isdir(WORKSHOP_220):
        return []
    return [(n, os.path.join(WORKSHOP_220, n)) for n in sorted(os.listdir(WORKSHOP_220))
            if os.path.isfile(os.path.join(WORKSHOP_220, n, "workshop_dir.vpk"))]


class FileSystem:
    """Search several VPKs in order (like a Source game's search paths). Models and textures only.
    hl2ws: `first` = VPKs searched before the game's own (a Workshop item's content wins over HL2's, as in the game)."""

    def __init__(self, game_dir, names=("hl2_misc", "hl2_textures", "hl2_pak"), first=()):
        self.vpks = list(first)
        for n in names:
            fn = os.path.join(game_dir, n + "_dir.vpk")
            if os.path.isfile(fn):
                self.vpks.append(VPK(fn))

    def read(self, path):
        for v in self.vpks:
            d = v.read(path)
            if d is not None:
                return d
        return None

    def has(self, path):
        return any(v.has(path) for v in self.vpks)

    def list(self, prefix=""):
        out = set()
        for v in self.vpks:
            out.update(v.list(prefix))
        return sorted(out)
