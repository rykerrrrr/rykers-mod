"""Read-only helpers for maps.txt (index.py) and its checker (check_maps.py).

glb_numbers(path): what Vodka's glb reader puts on the card (same count as hl2fix gpu_mb.py and the converter's
  vodka_gpu_mb: every placed node's vertices 32 B, indices 4 B, every image RGBA8 with a full mip chain to 1x1), and the
  bounds of everything placed, turned into GTA-local metres (meshdraw 'at' frame, heading 0). The bounds are a safe
  outer box: each mesh's accessor box corners are moved by the node transforms.
  Axes (PROVEN by summary.json bounds_gltf_m vs bounds_gta_local_m): GTA x = -glTF x, GTA y = glTF z, GTA z = glTF y.
Floors: walk_floors_walls.json boxes are in Source axes (metres); GTA local = (-Source y, Source x, z).
"""
import json, struct, math, os

MIB = float(1 << 20)


def _read_json(f):
    h = f.read(20)
    if len(h) < 20 or h[:4] != b"glTF":
        raise ValueError("not a glb")
    jl, = struct.unpack_from("<I", h, 12)
    j = json.loads(f.read(jl))
    hb = f.read(8)
    bl, = struct.unpack_from("<I", hb, 0)
    return j, 20 + jl + 8, bl


def _img_size(f, bin_off, j, im):
    v = j["bufferViews"][im["bufferView"]]
    f.seek(bin_off + v.get("byteOffset", 0))
    head = f.read(min(v["byteLength"], 65536))
    if head[:8] == b"\x89PNG\r\n\x1a\n":
        return struct.unpack(">II", head[16:24])
    if head[:2] == b"\xff\xd8":  # JPEG: find a SOF marker
        p = 2
        while p + 9 < len(head):
            if head[p] != 0xFF:
                p += 1
                continue
            mk = head[p + 1]
            ln, = struct.unpack(">H", head[p + 2:p + 4])
            if mk in (0xC0, 0xC1, 0xC2):
                h, w = struct.unpack(">HH", head[p + 5:p + 9])
                return w, h
            p += 2 + ln
    raise ValueError("image %s: unknown format" % im.get("name"))


def _qmat(q):
    x, y, z, w = q
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]


def _node_m(n):
    """4x4 (row major, column vectors) of a node."""
    if "matrix" in n:
        m = n["matrix"]  # column major
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = n.get("translation", [0, 0, 0])
    r = _qmat(n.get("rotation", [0, 0, 0, 1]))
    s = n.get("scale", [1, 1, 1])
    return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]


def _mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def glb_numbers(path):
    with open(path, "rb") as f:
        j, bin_off, bin_len = _read_json(f)
        tex = 0
        side = 0
        for im in j.get("images", []):
            w, h = _img_size(f, bin_off, j, im)
            side = max(side, w, h)
            while True:
                tex += w * h * 4
                if w == 1 and h == 1:
                    break
                w, h = max(1, w // 2), max(1, h // 2)
    eye = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]
    stack = [(i, eye) for i in j["scenes"][j.get("scene", 0)]["nodes"]]
    verts = idx = draws = 0
    lo = [math.inf] * 3
    hi = [-math.inf] * 3
    while stack:
        ni, pm = stack.pop()
        n = j["nodes"][ni]
        m = _mul(pm, _node_m(n))
        stack.extend((c, m) for c in n.get("children", []))
        if "mesh" not in n:
            continue
        for p in j["meshes"][n["mesh"]]["primitives"]:
            a = j["accessors"][p["attributes"]["POSITION"]]
            verts += a["count"]
            idx += j["accessors"][p["indices"]]["count"] if "indices" in p else a["count"]
            draws += 1
            mn, mx = a["min"], a["max"]
            for cx in (mn[0], mx[0]):
                for cy in (mn[1], mx[1]):
                    for cz in (mn[2], mx[2]):
                        for r in range(3):
                            v = m[r][0] * cx + m[r][1] * cy + m[r][2] * cz + m[r][3]
                            lo[r] = min(lo[r], v)
                            hi[r] = max(hi[r], v)
    geo = verts * 32 + idx * 4
    # glTF -> GTA local: (-x, z, y)
    gta_lo = [-hi[0], lo[2], lo[1]]
    gta_hi = [-lo[0], hi[2], hi[1]]
    return {"gpu_mib": (tex + geo) / MIB, "texture_mib": tex / MIB, "geometry_mib": geo / MIB, "draws": draws,
            "triangles": idx // 3, "vertices": verts, "images": len(j.get("images", [])), "largest_px": side,
            "bounds_gta_local_m": [gta_lo, gta_hi]}


# ---------- walked floors and the ground under a point ----------

def _walk_sets(w):
    """hl2maps' walk_floors_walls.json has 'walk' and 'walk_jump'; Lost Coast's has the walk's lists at the top."""
    walk = w.get("walk", w)
    return walk, w.get("walk_jump", {"main_floors": []})


def walked_floors(walk_json_path):
    """Floor boxes the walk stood on (Source axes, metres): walk main + small floors, else the jump walk's.
    Returns ([(min, max, top, kind)], which walk)."""
    walk, jump = _walk_sets(json.load(open(walk_json_path)))
    fl, src = walk["main_floors"] + walk.get("steps_small_floors", []), "walk"
    if not walk["main_floors"]:
        fl, src = jump["main_floors"] + jump.get("steps_small_floors", []), "walk_jump"
    return [(f["min_m"], f["max_m"], f["top_m"], f.get("kind", "")) for f in fl if f.get("floor_cells", 1) > 0], src


def main_floor_tops(walk_json_path):
    """The place.py rule's floors: walk main floors, else the jump walk's (tops only)."""
    walk, jump = _walk_sets(json.load(open(walk_json_path)))
    return [f["top_m"] for f in (walk["main_floors"] or jump["main_floors"])]


def gta_to_src(p):
    return (p[1], -p[0], p[2])


def src_to_gta(p):
    return (-p[1], p[0], p[2])


class Ground:
    """What you can stand on, in GTA-local metres: the up-facing triangles of the map's collision.glb (world brushes and
    displacements, no props) plus the walked floor boxes of props (flat at their box top, as the walk used them)."""

    def __init__(self, folder):
        import numpy as np
        self.np = np
        d = open(os.path.join(folder, "collision.glb"), "rb").read()
        jl, = struct.unpack_from("<I", d, 12)
        j = json.loads(d[20:20 + jl])
        b = d[20 + jl + 8:]
        ct = {5123: np.uint16, 5125: np.uint32, 5126: np.float32}
        def acc(i):
            a = j["accessors"][i]
            v = j["bufferViews"][a["bufferView"]]
            n = {"SCALAR": 1, "VEC3": 3}[a["type"]]
            return np.frombuffer(b, ct[a["componentType"]], a["count"] * n, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, n)
        tris = []
        for node in j["nodes"]:
            assert not any(k in node for k in ("matrix", "translation", "rotation", "scale", "children")), "collision node with a transform"
            if "mesh" not in node:
                continue
            for p in j["meshes"][node["mesh"]]["primitives"]:
                pos = acc(p["attributes"]["POSITION"]).astype(np.float64)
                pos = np.stack([-pos[:, 0], pos[:, 2], pos[:, 1]], 1)      # glTF -> GTA local
                ix = acc(p["indices"]).reshape(-1, 3) if "indices" in p else np.arange(len(pos)).reshape(-1, 3)
                tris.append(pos[ix])
        t = np.concatenate(tris)
        n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        ln = np.linalg.norm(n, axis=1)
        ok = ln > 1e-9
        t, n, ln = t[ok], n[ok], ln[ok]
        up = np.abs(n[:, 2]) / ln > 0.5          # floors and ramps (either winding), not walls
        self.t = t[up]
        self.lo = self.t[:, :, :2].min(1)
        self.hi = self.t[:, :, :2].max(1)
        fl, self.walk_from = walked_floors(os.path.join(folder, "walk_floors_walls.json"))
        self.floors = fl
        self.props = [(mn, mx, top) for mn, mx, top, kind in fl if kind.startswith("prop")]

    def heights(self, x, y):
        """Every ground height at GTA-local (x, y): collision triangles + prop floor boxes."""
        np = self.np
        m = (self.lo[:, 0] <= x) & (x <= self.hi[:, 0]) & (self.lo[:, 1] <= y) & (y <= self.hi[:, 1])
        out = []
        for a, b, c in self.t[m]:
            d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(d) < 1e-12:
                continue
            l1 = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / d
            l2 = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / d
            l3 = 1 - l1 - l2
            if min(l1, l2, l3) >= -1e-6:
                out.append(float(l1 * a[2] + l2 * b[2] + l3 * c[2]))
        sx, sy, _ = gta_to_src((x, y, 0))
        for mn, mx, top in self.props:
            if mn[0] <= sx <= mx[0] and mn[1] <= sy <= mx[1]:
                out.append(top)
        return out

    def below(self, x, y, z, reach=0.5):
        """The highest ground at (x, y) that is at most `reach` m above z, or None."""
        hs = [h for h in self.heights(x, y) if h <= z + reach]
        return max(hs) if hs else None

    def on_walked_floor(self, x, y, margin=0.5):
        sx, sy, _ = gta_to_src((x, y, 0))
        return any(mn[0] - margin <= sx <= mx[0] + margin and mn[1] - margin <= sy <= mx[1] + margin for mn, mx, _, _ in self.floors)

    def spot(self, p):
        """A teleport spot (feet) for a GTA-local point p. Returns (spot, how, metres moved).
        'stands': ground within 0.6 m under p (HL2's own spot, z set onto the ground).
        'drop':   the first ground under p, further down (the start was in the air).
        'nearest': no ground under p: the nearest walked floor box (3D to its top), 0.3 m inside it, z on the ground there."""
        x, y, z = p
        g = self.below(x, y, z)
        if g is not None:
            return (x, y, g), ("stands" if z - g <= 0.6 else "drop"), abs(z - g)
        sx, sy, sz = gta_to_src(p)
        best = None
        for mn, mx, top, _ in self.floors:
            def inside(v, a, b):
                return (a + b) / 2 if b - a <= 0.6 else min(max(v, a + 0.3), b - 0.3)
            q = (inside(sx, mn[0], mx[0]), inside(sy, mn[1], mx[1]), top)
            dd = math.dist((sx, sy, sz), q)
            if best is None or dd < best[0]:
                best = (dd, q)
        if best is None:
            return tuple(p), "raw (no floors)", 0.0
        gx, gy, top = src_to_gta(best[1])
        g = self.below(gx, gy, top, reach=0.05)
        gz = g if g is not None else top
        return (gx, gy, gz), "nearest", math.dist(p, (gx, gy, gz))
