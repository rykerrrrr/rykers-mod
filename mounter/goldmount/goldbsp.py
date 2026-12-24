"""goldbsp: GoldSource games, files, BSP version 30 maps, WAD3 textures (read only). See GOLD-FORMAT.md section 2.
Written from the public descriptions of the file formats. Works by file format and entity class; the only names read are the ones in
liblist.gam and in the map itself. Only numpy is needed."""
import math, os, re, struct, zlib
import numpy as np

UNIT = 0.0254
BASE = "valve"        # the engine's own base folder: searched last when liblist.gam names no other
EMPTY, SOLID, WATER, SLIME, LAVA, SKY = -1, -2, -3, -4, -5, -6
MOST_PARTS = 4095

# ---------------------------------------------------------------- numbers and axes
_NUM = re.compile(r"\s*([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)")


def atof(s):
    m = _NUM.match(str(s or ""))
    if not m:
        return 0.0
    v = float(m.group(1))
    return v if math.isfinite(v) else 0.0


def num(e, k, d=0.0):
    v = e.get(k)
    return atof(v) if v not in (None, "") else d


def vec(s, n=3):
    p = str(s or "").replace(",", " ").split()
    return [atof(x) for x in p[:n]] + [0.0] * max(0, n - len(p))


def angles(e):
    """(pitch, yaw, roll). The old one-number key: -1 straight up, -2 straight down, else the yaw."""
    a = e.get("angles")
    if a not in (None, ""):
        return tuple(vec(a))
    a = num(e, "angle")
    return (-90.0, 0.0, 0.0) if a == -1 else (90.0, 0.0, 0.0) if a == -2 else (0.0, a, 0.0)


def forward(pitch, yaw):
    p, y = math.radians(pitch), math.radians(yaw)
    return [math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), -math.sin(p)]


def r(v, n=4):
    return [round(float(x) + 0.0, n) + 0.0 for x in v]


def xyz(p, n=4):
    return r((-p[1] * UNIT, p[0] * UNIT, p[2] * UNIT), n)


def turn(v, n=5):
    return r((-v[1], v[0], v[2]), n)


def gl(P):
    P = np.asarray(P, np.float64).reshape(-1, 3)
    return P[:, [1, 2, 0]] * UNIT


def gl_dir(P):
    return np.asarray(P, np.float64).reshape(-1, 3)[:, [1, 2, 0]]


def matrix(pitch, yaw, roll):
    p, y, o = (math.radians(a) for a in (pitch, yaw, roll))
    cp, sp, cy, sy, cr, sr = math.cos(p), math.sin(p), math.cos(y), math.sin(y), math.cos(o), math.sin(o)
    return np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1.0]]) @ np.array([[cp, 0, sp], [0, 1.0, 0], [-sp, 0, cp]]) @ np.array([[1.0, 0, 0], [0, cr, -sr], [0, sr, cr]])


def quat(pitch, yaw, roll):
    T = np.array([[0, -1.0, 0], [1.0, 0, 0], [0, 0, 1.0]]); m = T @ matrix(pitch, yaw, roll) @ T.T
    w = math.sqrt(max(0.0, 1 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    if w > 1e-4:
        return r(((m[2, 1] - m[1, 2]) / (4 * w), (m[0, 2] - m[2, 0]) / (4 * w), (m[1, 0] - m[0, 1]) / (4 * w), w), 6)
    k = int(np.argmax([m[0, 0], m[1, 1], m[2, 2]])); q = [0.0] * 4
    s = math.sqrt(max(1e-12, 1 + 2 * m[k, k] - np.trace(m))) * 2; q[k] = s / 4
    for j in range(3):
        if j != k: q[j] = (m[j, k] + m[k, j]) / s
    a, b = [(2, 1), (0, 2), (1, 0)][k]; q[3] = (m[a, b] - m[b, a]) / s
    return r(q, 6)


# ---------------------------------------------------------------- games
def safe(m):
    """A map's name as a file name the mod takes."""
    return re.sub(r"[^a-z0-9_-]", "_", m.lower())


def slug(s):
    return re.sub(r"[^a-z0-9]+", "_", s.lower()).strip("_")


def liblist(path):
    out = {}
    for ln in open(path, "rb").read().decode("latin-1").splitlines():
        ln = ln.strip()
        m = re.match(r'"?([A-Za-z_]\w*)"?\s+(?:"([^"]*)"|(\S+))', ln)
        if m and not ln.startswith("//"):
            out.setdefault(m.group(1).lower(), m.group(2) if m.group(2) is not None else m.group(3))
    return out


class Game:
    def __init__(self, d):
        self.dir = os.path.abspath(d); root = os.path.dirname(self.dir); me = os.path.basename(self.dir)
        self.lib = liblist(os.path.join(self.dir, "liblist.gam"))
        self.key = slug(os.path.basename(root)) + "_" + slug(me)
        self.title = self.lib.get("game") or me
        want = [me + "_addon", me, me + "_downloads", me + "_hd"]
        for k in ("fallback_dir", "gamedir", "basedir"):
            if self.lib.get(k): want += [self.lib[k] + x for x in ("_addon", "", "_downloads", "_hd")]
        want += [BASE + x for x in ("_addon", "", "_downloads", "_hd")]
        self.dirs = []
        for w in want:
            p = os.path.normpath(os.path.join(root, w.replace("\\", "/")))
            if os.path.dirname(p) == root and os.path.isdir(p) and p.lower() not in [x.lower() for x in self.dirs]:
                self.dirs.append(p)

    def listed(self, m):
        """The map's name in the game's own list of maps: [a-z0-9_], at most 64."""
        n = self.key + "_" + slug(m)
        if len(n) > 64: n = n[:55] + "_%08x" % (zlib.crc32(n.encode()) & 0xFFFFFFFF)
        return n

    def maps(self):
        d = os.path.join(self.dir, "maps")
        return {f[:-4].lower(): os.path.join(d, f) for f in sorted(os.listdir(d)) if f.lower().endswith(".bsp")} if os.path.isdir(d) else {}


def libraries():
    """Steam's folders with games: of the Steam that automount.py found (it may stand anywhere), else of the one in the usual place"""
    roots = [os.path.join(p, "Steam") for p in (os.environ.get("ProgramFiles(x86)", ""), os.environ.get("ProgramFiles", "")) if p]
    out = []
    for p in [os.environ["RYKERS_STEAM"]] if os.environ.get("RYKERS_STEAM") else roots:
        f = os.path.join(p, "steamapps", "libraryfolders.vdf")
        if not os.path.isfile(f): continue
        for q in [p] + [m.replace("\\\\", "\\") for m in re.findall(r'"path"\s+"([^"]+)"', open(f, encoding="utf-8", errors="replace").read())]:
            c = os.path.join(q, "steamapps", "common")
            if os.path.isdir(c) and os.path.normcase(c) not in [os.path.normcase(x) for x in out]: out.append(c)
    return out


def games(roots=None):
    """Every mod folder (holds liblist.gam and at least one map) one level under an install folder."""
    out = []
    for c in roots or libraries():
        for a in sorted(os.listdir(c)):
            pa = os.path.join(c, a)
            if not os.path.isdir(pa): continue
            try: subs = sorted(os.listdir(pa))
            except OSError: continue
            for b in subs:
                p = os.path.join(pa, b)
                if os.path.isfile(os.path.join(p, "liblist.gam")):
                    g = Game(p)
                    if g.maps(): out.append(g)
    return out


def game(key, roots=None):
    for g in games(roots):
        if g.key == key: return g
    raise ValueError("no such game: %s" % key)


class Files:
    """Case-insensitive files of a game, first folder wins; .pak files after the loose files of their folder. Read only."""

    def __init__(self, g):
        self.dirs = g.dirs if isinstance(g, Game) else list(g); self.idx = {}; self.paks = []
        for d in self.dirs:
            n = len(d) + 1
            for a, ds, fs in os.walk(d):
                ds[:] = [x for x in ds if x.lower() != "save"]
                for f in fs: self.idx.setdefault(os.path.join(a, f)[n:].replace("\\", "/").lower(), os.path.join(a, f))
            for f in sorted(os.listdir(d)):
                if f.lower().endswith(".pak"): self._pak(os.path.join(d, f))

    def _pak(self, p):
        with open(p, "rb") as f:
            h = f.read(12)
            if len(h) < 12 or h[:4] != b"PACK": return
            at, n = struct.unpack("<2i", h[4:]); f.seek(at); t = f.read(n)
        for i in range(0, len(t) - 63, 64):
            nm = t[i:i + 56].split(b"\0")[0].decode("latin-1").replace("\\", "/").lower(); self.idx.setdefault(nm, (p,) + struct.unpack_from("<2i", t, i + 56))

    def path(self, n):
        p = self.idx.get(n.replace("\\", "/").lstrip("/").lower()); return p if isinstance(p, str) else None

    def read(self, n):
        p = self.idx.get(n.replace("\\", "/").lstrip("/").lower())
        if p is None: return None
        if isinstance(p, str):
            with open(p, "rb") as f: return f.read()
        with open(p[0], "rb") as f: f.seek(p[1]); return f.read(p[2])

    def list(self, pre="", end=""):
        return sorted(k for k in self.idx if k.startswith(pre) and k.endswith(end))


# ---------------------------------------------------------------- entities
def entities(raw):
    """[dict]: keys lower case; a key given twice keeps its first value, every pair is in _more. Broken quotes end the pair, not the map."""
    s = raw.split(b"\0")[0].decode("latin-1"); out, cur, key = [], None, None
    for m in re.finditer(r'"([^"]*)"|([{}])|//[^\n]*', s):
        t = m.group(2)
        if t == "{": cur, key = [], None
        elif t == "}":
            if cur is not None:
                e = {}
                for k, v in cur: e.setdefault(k, v)
                if len(e) != len(cur): e["_more"] = cur
                out.append(e)
            cur = None
        elif m.group(1) is not None and cur is not None:
            if key is None: key = m.group(1).strip().lower()
            else: cur.append((key, m.group(1))); key = None
    return out


def model_of(e):
    m = e.get("model", "")
    return int(m[1:]) if m.startswith("*") and m[1:].isdigit() else 0


ALWAYS = {"func_door", "func_door_rotating", "func_water", "func_button", "func_rot_button", "momentary_rot_button", "momentary_door", "func_rotating", "func_pendulum",
          "func_train", "func_tracktrain", "func_plat", "func_platrot", "func_trackchange", "func_trackautochange", "func_breakable", "func_pushable", "func_guntarget",
          "func_conveyor", "func_wall_toggle"}
ALWAYS_PRE = ("func_tank", "func_vehicle", "func_trackvehicle")
NOT_DRAWN = ("trigger_", "func_ladder", "func_monsterclip", "func_traincontrols", "func_tankcontrols", "func_tracktraincontrols", "func_friction", "func_mortar_field",
             "func_op4mortarcontroller", "func_recharge_zone", "func_clip", "func_vehiclecontrols", "func_trackvehiclecontrols",
             "func_bomb_target", "func_buyzone", "func_escapezone", "func_hostage_rescue", "func_vip_safetyzone", "func_grencatch", "env_", "game_", "player_")
NOT_TARGETS = {"classname", "targetname", "model", "origin", "angles", "angle", "spawnflags", "_more", "message", "netname", "wad", "globalname"}


def draws(c):
    return not c.startswith(NOT_DRAWN) and c != "worldspawn"


def target_names(ents):
    """Every name some entity may switch, move or remove: target-like values, and a multi_manager's keys (it names its targets as keys)."""
    names = {e["targetname"].lower() for e in ents if e.get("targetname")}; hit = set()
    for e in ents:
        mm = e.get("classname", "").lower().startswith("multi_manager")
        for k, v in e.get("_more") or e.items():
            if k in NOT_TARGETS: continue
            if isinstance(v, str) and v.lower() in names: hit.add(v.lower())
            if mm and k.split("#")[0] in names: hit.add(k.split("#")[0])
    return hit


def part_ids(ents):
    """{entity index: part id}: brush entities drawn and moved on their own."""
    hit, need = target_names(ents), []
    for i, e in enumerate(ents):
        c = e.get("classname", "").lower()
        if not model_of(e) or not draws(c): continue
        if c in ALWAYS or c.startswith(ALWAYS_PRE) or e.get("targetname", "").lower() in hit: need.append(i)
    return {i: k + 1 for k, i in enumerate(need[:MOST_PARTS])}


def part_name(i):
    return "part:%d" % i


# ---------------------------------------------------------------- convex pieces
def split_poly(P, ds, eps):
    """One convex polygon (list of points) by a plane -> (front, back) lists; ds: the points' distances."""
    f, b = [], []; k = len(P)
    for i in range(k):
        p, q, dp, dq = P[i], P[(i + 1) % k], ds[i], ds[(i + 1) % k]
        if dp >= -eps: f.append(p)
        if dp <= eps: b.append(p)
        if (dp > eps and dq < -eps) or (dp < -eps and dq > eps):
            t = dp / (dp - dq); m = (p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]), p[2] + t * (q[2] - p[2])); f.append(m); b.append(m)
    return f, b


def _cap(pts, n):
    """The points on the cutting plane, put in order round their middle, twins left out."""
    c = [sum(p[i] for p in pts) / len(pts) for i in range(3)]
    a = (0.0, 0.0, 1.0) if abs(n[2]) < 0.9 else (1.0, 0.0, 0.0)
    u = (n[1] * a[2] - n[2] * a[1], n[2] * a[0] - n[0] * a[2], n[0] * a[1] - n[1] * a[0]); v = (n[1] * u[2] - n[2] * u[1], n[2] * u[0] - n[0] * u[2], n[0] * u[1] - n[1] * u[0])
    k = sorted(pts, key=lambda p: math.atan2(sum((p[i] - c[i]) * v[i] for i in range(3)), sum((p[i] - c[i]) * u[i] for i in range(3)))); out = []
    for p in k:
        if not out or max(abs(p[i] - out[-1][i]) for i in range(3)) > 0.02: out.append(p)
    if len(out) > 1 and max(abs(out[0][i] - out[-1][i]) for i in range(3)) <= 0.02: out.pop()
    return out


def cut(cell, n, d, eps=0.01):
    """cell = [((nx, ny, nz), dist, points)], inside = n.p <= dist. -> (part in front of the plane, part behind it), each None when empty."""
    F, B, on, up, dn = [], [], [], 0.0, 0.0
    for fn, fd, P in cell:
        ds = [p[0] * n[0] + p[1] * n[1] + p[2] * n[2] - d for p in P]
        hi, lo = max(ds), min(ds); up, dn = max(up, hi), min(dn, lo)
        if hi <= eps and lo >= -eps:          # a side lying in the plane: it belongs to the half it bounds
            (B if fn[0] * n[0] + fn[1] * n[1] + fn[2] * n[2] > 0 else F).append((fn, fd, P)); continue
        if lo >= -eps: F.append((fn, fd, P)); on += [p for p, x in zip(P, ds) if x <= eps]; continue
        if hi <= eps: B.append((fn, fd, P)); on += [p for p, x in zip(P, ds) if x >= -eps]; continue
        f, b = split_poly(P, ds, eps)
        if len(f) > 2: F.append((fn, fd, f))
        if len(b) > 2: B.append((fn, fd, b))
        on += [p for p in f if abs(p[0] * n[0] + p[1] * n[1] + p[2] * n[2] - d) <= eps * 1.5]
    if up <= eps: return None, cell
    if dn >= -eps: return cell, None
    if len(on) >= 3:
        c = _cap(on, n)
        if len(c) >= 3:
            m = (-n[0], -n[1], -n[2]); F.append((m, -d, c[::-1])); B.append((n, d, c))
    return (F if len(F) > 3 else None), (B if len(B) > 3 else None)


def box_cell(lo, hi):
    x, y, z = zip(lo, hi); p = lambda i, j, k: (float(x[i]), float(y[j]), float(z[k]))
    return [((1.0, 0.0, 0.0), float(hi[0]), [p(1, 0, 0), p(1, 1, 0), p(1, 1, 1), p(1, 0, 1)]), ((-1.0, 0.0, 0.0), -float(lo[0]), [p(0, 1, 0), p(0, 0, 0), p(0, 0, 1), p(0, 1, 1)]),
            ((0.0, 1.0, 0.0), float(hi[1]), [p(1, 1, 0), p(0, 1, 0), p(0, 1, 1), p(1, 1, 1)]), ((0.0, -1.0, 0.0), -float(lo[1]), [p(0, 0, 0), p(1, 0, 0), p(1, 0, 1), p(0, 0, 1)]),
            ((0.0, 0.0, 1.0), float(hi[2]), [p(0, 0, 1), p(1, 0, 1), p(1, 1, 1), p(0, 1, 1)]), ((0.0, 0.0, -1.0), -float(lo[2]), [p(0, 1, 0), p(1, 1, 0), p(1, 0, 0), p(0, 0, 0)])]


# ---------------------------------------------------------------- the map
LUMPS = "entities planes textures vertices visibility nodes texinfo faces lighting clipnodes leafs marksurfaces edges surfedges models".split()
DT = {"planes": [("n", "<f4", 3), ("d", "<f4"), ("type", "<i4")],
      "nodes": [("plane", "<i4"), ("children", "<u2", 2), ("mins", "<i2", 3), ("maxs", "<i2", 3), ("firstface", "<u2"), ("numfaces", "<u2")],
      "texinfo": [("s", "<f4", 4), ("t", "<f4", 4), ("tex", "<i4"), ("flags", "<i4")],
      "faces": [("plane", "<u2"), ("side", "<u2"), ("firstedge", "<i4"), ("numedges", "<u2"), ("texinfo", "<u2"), ("styles", "u1", 4), ("lightofs", "<i4")],
      "clipnodes": [("plane", "<i4"), ("children", "<u2", 2)],
      "leafs": [("contents", "<i4"), ("visofs", "<i4"), ("mins", "<i2", 3), ("maxs", "<i2", 3), ("firstmark", "<u2"), ("nummark", "<u2"), ("ambient", "u1", 4)],
      "models": [("mins", "<f4", 3), ("maxs", "<f4", 3), ("origin", "<f4", 3), ("headnode", "<i4", 4), ("visleafs", "<i4"), ("firstface", "<i4"), ("numfaces", "<i4")],
      "vertices": [("p", "<f4", 3)], "edges": [("v", "<u2", 2)], "surfedges": [("e", "<i4")], "marksurfaces": [("f", "<u2")]}


def _children(a):
    """Signed children; more than 32767 nodes (some large co-op maps) are written as unsigned numbers."""
    c = a["children"].astype(np.int64); return np.where((c >= 32768) & (c >= len(a)), c - 65536, c)


class Model:
    def __init__(self, m):
        self.mins, self.maxs, self.origin = (m[k].astype(float) for k in ("mins", "maxs", "origin"))
        self.headnode = [int(x) for x in m["headnode"]]; self.firstface, self.numfaces = int(m["firstface"]), int(m["numfaces"])


class BSP:
    def __init__(self, src, name=None):
        if isinstance(src, (str, os.PathLike)):
            name = name or os.path.splitext(os.path.basename(src))[0]
            with open(src, "rb") as f: src = f.read()
        self.data, self.name = src, (name or "map").lower()
        if len(src) < 124: raise ValueError("not a map file: too short")
        self.version, = struct.unpack_from("<i", src, 0)
        if self.version != 30: raise ValueError("BSP version %d, only 30 is read" % self.version)
        self.dir = [struct.unpack_from("<2i", src, 4 + 8 * i) for i in range(15)]; self.notes = []
        for i, (o, n) in enumerate(self.dir):
            if o < 0 or n < 0 or o + n > len(src): raise ValueError("lump %s lies outside the file" % LUMPS[i])
        text = lambda b: b[:4096].lstrip(b" \t\r\n\0\xef\xbb\xbf").startswith((b"{", b"//")) and b"classname" in b
        self.swapped = not text(self.raw(0)) and text(self.raw(1))
        self.ents = entities(self.raw(1 if self.swapped else 0))
        for k, dt in DT.items():
            i = LUMPS.index(k); b = self.raw(0 if k == "planes" and self.swapped else i); t = np.dtype(dt)
            if len(b) % t.itemsize: self.notes.append("%s: %d bytes left over" % (k, len(b) % t.itemsize))
            setattr(self, k if k != "models" else "_models", np.frombuffer(b, t, len(b) // t.itemsize))
        self.vertices = self.vertices["p"]; self.edges = self.edges["v"]; self.surfedges = self.surfedges["e"]; self.marksurfaces = self.marksurfaces["f"].astype(np.int64)
        self.lighting = np.frombuffer(self.raw(8), np.uint8); self.nkids, self.ckids = _children(self.nodes), _children(self.clipnodes)
        self.models = [Model(m) for m in self._models]
        if not self.models or not len(self.faces): raise ValueError("no world in it")
        self._textures(); self._corners()

    def raw(self, i):
        o, n = self.dir[i]; return self.data[o:o + n]

    def _textures(self):
        """Names and sizes; pictures stay in the file until asked for."""
        b = self.raw(2); self.tex = []
        n = struct.unpack_from("<i", b, 0)[0] if len(b) >= 4 else 0
        n = min(max(n, 0), max(0, (len(b) - 4) // 4))
        for i in range(n):
            o, = struct.unpack_from("<i", b, 4 + 4 * i)
            if o < 0 or o + 40 > len(b): self.tex.append({"name": "", "w": 16, "h": 16, "at": None}); continue
            nm = b[o:o + 16].split(b"\0")[0].decode("latin-1").strip(); w, h, m0 = struct.unpack_from("<3I", b, o + 16)
            good = 0 < w <= 4096 and 0 < h <= 4096
            self.tex.append({"name": nm, "w": w if good else 16, "h": h if good else 16, "at": o if good and m0 else None})

    def texname(self, fi):
        ti = self.faces[fi]["texinfo"]
        if ti >= len(self.texinfo): return ""
        k = int(self.texinfo[ti]["tex"]); return self.tex[k]["name"] if 0 <= k < len(self.tex) else ""

    def _corners(self):
        """Corner points of every face, all in one go; faces with a bad index are noted and never drawn."""
        f = self.faces; n = f["numedges"].astype(np.int64); a = f["firstedge"].astype(np.int64)
        bad = (a < 0) | (a + n > len(self.surfedges)) | (n < 3) | (f["texinfo"] >= len(self.texinfo)) | (f["plane"] >= len(self.planes))
        e = self.surfedges.astype(np.int64); k = np.abs(e); ok = k < len(self.edges)
        ed = self.edges[np.where(ok, k, 0)] if len(self.edges) else np.zeros((len(e), 2), int)
        v = np.where(e >= 0, ed[:, 0], ed[:, 1]).astype(np.int64); ok &= v < len(self.vertices); self._v = np.where(ok, v, 0)
        fin = np.isfinite(self.vertices).all(1) & (np.abs(self.vertices) < 131072).all(1) if len(self.vertices) else np.zeros(0, bool)
        ok &= fin[self._v]; self._bad = np.r_[0, np.cumsum(~ok)]
        w = ~bad; bad[w] = self._bad[a[w] + n[w]] > self._bad[a[w]]
        self.bad_faces = bad
        if bad.any(): self.notes.append("%d faces with bad numbers left out" % bad.sum())

    def points(self, fi):
        f = self.faces[fi]; a = int(f["firstedge"]); return self.vertices[self._v[a:a + int(f["numedges"])]].astype(np.float64)

    def normal(self, fi):
        """Out of the solid, into the room."""
        f = self.faces[fi]; n = self.planes[f["plane"]]["n"].astype(float); return -n if f["side"] else n

    # ---- the tree
    def leaf_at(self, p, model=0):
        k = self.models[model].headnode[0]
        while k >= 0:
            pl = self.planes[self.nodes[k]["plane"]]; k = int(self.nkids[k][0 if float(pl["n"][0]) * p[0] + float(pl["n"][1]) * p[1] + float(pl["n"][2]) * p[2] >= pl["d"] else 1])
        return -1 - k

    def contents_at(self, p, model=0):
        return int(self.leafs[self.leaf_at(p, model)]["contents"])

    def hull_at(self, p, hull=1, model=0):
        """Contents for something as big as the hull with its middle at p (hull 1 = a person standing, 32 x 32 x 72 units)."""
        k = self.models[model].headnode[hull]
        while k >= 0:
            pl = self.planes[self.clipnodes[k]["plane"]]; k = int(self.ckids[k][0 if float(pl["n"] @ np.asarray(p, np.float32)) >= pl["d"] else 1])
        return k

    def contents_many(self, P, hull=0, model=0):
        """Contents at many points at once (the hulls 1..3: for the middle of a box that big)."""
        P = np.asarray(P, np.float64).reshape(-1, 3); out = np.full(len(P), SOLID, np.int64); at = np.full(len(P), self.models[model].headnode[hull], np.int64); live = np.arange(len(P))
        pl = (self.nodes if hull == 0 else self.clipnodes)["plane"].astype(np.int64); kids = self.nkids if hull == 0 else self.ckids; N, D = self.planes["n"].astype(np.float64), self.planes["d"].astype(np.float64)
        for _ in range(2000):
            k = at[live]; end = (k < 0) | (k >= len(pl))
            if end.any(): out[live[end]] = np.where(k[end] < 0, k[end], SOLID); live = live[~end]; k = k[~end]
            if not len(live): break
            q = pl[k]; side = (np.einsum("ij,ij->i", N[q], P[live]) < D[q]).astype(np.int64); at[live] = kids[k, side]
        if hull == 0:
            c = self.leafs["contents"].astype(np.int64); i = -1 - out; return np.where((i >= 0) & (i < len(c)), c[np.clip(i, 0, len(c) - 1)], SOLID)
        return out

    def _worth(self, head, hull, want):
        """Nodes with a wanted leaf somewhere under them."""
        kids = self.nkids if hull == 0 else self.ckids; order, todo, seen = [], [head], set()
        while todo:
            k = todo.pop()
            if k < 0 or k >= len(kids) or k in seen: continue
            seen.add(k); order.append(k); todo += [int(kids[k][0]), int(kids[k][1])]
        ok = lambda k: k in good if k >= 0 else want(int(self.leafs[-1 - k]["contents"]) if hull == 0 and -1 - k < len(self.leafs) else k)
        good = set()
        for k in reversed(order):
            if ok(int(kids[k][0])) or ok(int(kids[k][1])): good.add(k)
        return good

    def sees_from(self, p):
        li = self.leaf_at(p); n = int(self._models[0]["visleafs"]); at = int(self.leafs[li]["visofs"]); v = self.raw(4)
        if at < 0 or at >= len(v): return set(range(1, n + 1))
        out, k = set(), 0
        while k < n and at < len(v):
            c = v[at]; at += 1
            if c == 0:
                if at >= len(v): break
                k += 8 * v[at]; at += 1; continue
            out.update(k + j + 1 for j in range(8) if c >> j & 1 and k + j < n); k += 8
        return out

    def cells(self, model=0, hull=0, want=lambda c: c == SOLID, box=None, most=200000):
        """Convex pieces of a model's tree whose contents are wanted: [(contents, leaf or None, cell)], map units, the model's own frame."""
        m = self.models[model]; head = m.headnode[hull]
        lo, hi = box or (m.mins - 1, m.maxs + 1)
        if not (np.isfinite(lo).all() and np.isfinite(hi).all()) or (np.asarray(hi) <= np.asarray(lo)).any(): return []
        pl = self.nodes["plane"] if hull == 0 else self.clipnodes["plane"]; kids = self.nkids if hull == 0 else self.ckids; out = []
        N, D = self.planes["n"], self.planes["d"]; todo = [(head, box_cell(lo, hi), 0)]; good = self._worth(head, hull, want)
        while todo:
            k, c, deep = todo.pop()
            if k < 0:
                con = int(self.leafs[-1 - k]["contents"]) if hull == 0 and -1 - k < len(self.leafs) else k
                if want(con): out.append((con, -1 - k if hull == 0 else None, c))
                if len(out) > most: raise ValueError("more than %d pieces" % most)
                continue
            if k not in good or k >= len(pl) or deep > 2000 or not 0 <= pl[k] < len(N): continue
            n = N[pl[k]]; f, b = cut(c, (float(n[0]), float(n[1]), float(n[2])), float(D[pl[k]]))
            if f: todo.append((int(kids[k][0]), f, deep + 1))
            if b: todo.append((int(kids[k][1]), b, deep + 1))
        return out

    def model_shapes(self, i, offset=(0, 0, 0), want=None):
        """Brush model -> the convex pieces of its inside, map frame, metres: inside = n.p <= d for all planes."""
        out = []
        for con, _, c in self.cells(i, 0, want or (lambda c: c not in (EMPTY, SKY))):
            s = shape(c, offset)
            if s: out.append(s)
        if not out and 0 <= i < len(self.models):    # a tree without an inside (rare): its box
            s = shape(box_cell(self.models[i].mins, self.models[i].maxs), offset)
            if s: out.append(s)
        return out


def shape(cell, offset=(0, 0, 0)):
    P = np.array([p for _, _, q in cell for p in q], float).reshape(-1, 3)
    if len(P) < 4 or np.ptp(P, axis=0).min() < 0.05: return None
    o = np.asarray(offset, float); G = (P + o)[:, [1, 0, 2]] * [-UNIT, UNIT, UNIT]
    return {"lo": r(G.min(0), 3), "hi": r(G.max(0), 3), "planes": [turn(n) + [round((d + float(np.dot(n, o))) * UNIT, 4)] for n, d, _ in cell]}


# ---------------------------------------------------------------- textures
def miptex(b, o, w, h):
    """An 8-bit picture with its own palette -> (h, w) indices, (256, 3) palette"""
    m = struct.unpack_from("<4I", b, o + 24); a = o + m[0]; e = o + m[3] + (w // 8) * (h // 8)
    if m[0] < 40 or a + w * h > len(b): raise ValueError("picture outside the file")
    pal = np.zeros((256, 3), np.uint8); pal[:] = np.arange(256)[:, None]
    if e + 2 <= len(b):
        n = min(struct.unpack_from("<H", b, e)[0], 256, (len(b) - e - 2) // 3)
        if n: pal[:n] = np.frombuffer(b, np.uint8, n * 3, e + 2).reshape(-1, 3)
    return np.frombuffer(b, np.uint8, w * h, a).reshape(h, w), pal


class Wad:
    def __init__(self, path):
        self.path, self.idx = path, {}
        with open(path, "rb") as f:
            h = f.read(12)
            if len(h) < 12 or h[:4] not in (b"WAD3", b"WAD2"): return
            n, at = struct.unpack("<2i", h[4:])
            if n < 0 or at < 0: return
            f.seek(at); t = f.read(32 * n)
        for i in range(len(t) // 32):
            pos, disk, size, typ, comp, _, nm = struct.unpack_from("<3i2bh16s", t, 32 * i)
            if typ == 0x43 and not comp: self.idx.setdefault(nm.split(b"\0")[0].decode("latin-1").lower(), (pos, disk))

    def get(self, name):
        with open(self.path, "rb") as f: f.seek(self.idx[name][0]); b = f.read(self.idx[name][1])
        w, h = struct.unpack_from("<2I", b, 16)
        if not (0 < w <= 4096 and 0 < h <= 4096): raise ValueError("bad size")
        return miptex(b, 0, w, h)


_wads = {}


class Textures:
    """A map's textures: in the map itself, else in the .wad files its worldspawn names, else in any other .wad of the game."""

    def __init__(self, b, files, log=lambda s: None):
        self.b, self.log, self.got, self.from_ = b, log, {}, {}
        named = [os.path.basename(p.replace("\\", "/")).lower() for p in str(next((e.get("wad", "") for e in b.ents if e.get("classname") == "worldspawn"), "")).split(";") if p.strip()]
        every = {}
        for k in files.list("", ".wad"):
            if "/" not in k and files.path(k): every[k] = files.path(k)
        self.no_wad = [n for n in named if n not in every]; self.order = [n for n in named if n in every] + [n for n in every if n not in named]; self.paths = every
        self.by = {}
        for t in b.tex:
            k = t["name"].lower()
            if k not in self.by or (self.by[k]["at"] is None and t["at"] is not None): self.by[k] = t

    def _find(self, k):
        t = self.by.get(k)
        if t and t["at"] is not None:
            try: self.from_[k] = "map"; return miptex(self.b.raw(2), t["at"], t["w"], t["h"])
            except (ValueError, struct.error): self.log("texture %s in the map is broken" % k)
        for n in self.order:
            if k in self.wad(n).idx:
                try: self.from_[k] = n; return self.wad(n).get(k)
                except (ValueError, struct.error, OSError): self.log("texture %s in %s is broken" % (k, n))
        self.from_[k] = None; return None

    def wad(self, n):
        p = self.paths[n]
        if p not in _wads: _wads[p] = Wad(p)
        return _wads[p]

    def has(self, name):
        """Whether it is there at all, without reading the picture."""
        t = self.by.get(name.lower()); return bool(t and t["at"] is not None) or any(name.lower() in self.wad(n).idx for n in self.order)

    def indexed(self, name):
        k = name.lower()
        if k not in self.got: self.got[k] = self._find(k)
        return self.got[k]

    def where(self, name):
        self.indexed(name); return self.from_.get(name.lower())

    def rgba(self, name):
        g = self.indexed(name)
        if g is None: return None
        i, pal = g; out = np.full(i.shape + (4,), 255, np.uint8); out[..., :3] = pal[i]
        if name.startswith("{"):
            hole = i == 255; out[hole] = 0
            if hole.any() and not hole.all():      # the colour of the nearest seen texels under the holes, so no blue edge shows
                c = out[..., :3].astype(np.int32); have = ~hole
                for _ in range(4):
                    s = np.zeros_like(c); n = np.zeros(i.shape, np.int32)
                    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)): h = np.roll(have, (dy, dx), (0, 1)); s += np.roll(c, (dy, dx), (0, 1)) * h[..., None]; n += h
                    new = ~have & (n > 0); c[new] = s[new] // n[new][:, None]; have |= new
                out[..., :3] = c
        return out
