"""HL2 baked light, read from the BSP (read only): face lightmaps (LDR lump 8 or HDR lump 53), leaf ambient cubes
(lumps 52/56 LDR, 51/55 HDR), the sun (light_environment), point-in-leaf and a sun-visibility ray through the BSP tree.
Our own code from the public format description (Valve Developer Community). Nothing here writes a file."""
import math
import numpy as np
from bspmount_ws.bsp import CONTENTS, SURF

LIGHTING, LIGHTING_HDR = 8, 53
LEAF_AMBIENT_INDEX_HDR, LEAF_AMBIENT_INDEX, LEAF_AMBIENT_HDR, LEAF_AMBIENT = 51, 52, 55, 56
SURF_BUMPLIGHT = 0x800
SKY_FLAGS = SURF["SKY"] | SURF["SKY2D"]


def rgbexp(b):
    """ColorRGBExp32 bytes (n, 4) -> linear float RGB (n, 3): c * 2^exp / 255 (exp is a signed byte)."""
    b = np.asarray(b, np.uint8).reshape(-1, 4)
    e = b[:, 3].view(np.int8).astype(np.float64)
    return b[:, :3].astype(np.float64) * np.exp2(e)[:, None] / 255.0


class Light:
    def __init__(self, bsp, hdr=False):
        self.bsp = bsp
        self.hdr = hdr
        self.lm = bsp.raw(LIGHTING_HDR if hdr else LIGHTING)
        if not self.lm:
            raise ValueError("map has no %s lightmap lump" % ("HDR" if hdr else "LDR"))
        f = bsp.faces
        self.faces = f
        # Per-face lightmaps use the same face table offsets in both lumps (FACES_HDR is a copy here: same lightofs).
        self._leaf_amb = None

    # ---------------------------------------------------------------- lightmaps
    def face_lightmap(self, fi):
        """(h+1, w+1, 3) linear RGB of style 0, the flat page (page 0 of a bump-lit face), or None if unlit."""
        f = self.faces[fi]
        ofs = int(f["lightofs"])
        if ofs < 0 or f["styles"][0] == 255:
            return None
        w, h = int(f["lmsize"][0]) + 1, int(f["lmsize"][1]) + 1
        n = w * h
        if ofs + 4 * n > len(self.lm):
            raise ValueError("face %d: lightmap past the end of the lump" % fi)
        return rgbexp(np.frombuffer(self.lm, np.uint8, 4 * n, ofs)).reshape(h, w, 3)

    def face_st(self, fi, P):
        """Points P (Source, in the brush model's own space) -> lightmap luxel coordinates (s, t) of face fi:
        luxel (i, j) of face_lightmap sits exactly at s = i, t = j."""
        f = self.faces[fi]
        lv = self.bsp.texinfo[f["texinfo"]]["lv"].astype(np.float64)
        s = P @ lv[0, :3] + lv[0, 3] - float(f["lmmins"][0])
        t = P @ lv[1, :3] + lv[1, 3] - float(f["lmmins"][1])
        return np.stack([s, t], 1)

    @staticmethod
    def bilinear(lm, st):
        """Sample (h+1, w+1, 3) at luxel coordinates st (n, 2), clamped to the grid."""
        h, w = lm.shape[:2]
        s = np.clip(st[:, 0], 0, w - 1); t = np.clip(st[:, 1], 0, h - 1)
        i0 = np.minimum(np.floor(s).astype(int), max(w - 2, 0)); j0 = np.minimum(np.floor(t).astype(int), max(h - 2, 0))
        i1 = np.minimum(i0 + 1, w - 1); j1 = np.minimum(j0 + 1, h - 1)
        fs = (s - i0)[:, None]; ft = (t - j0)[:, None]
        return (lm[j0, i0] * (1 - fs) * (1 - ft) + lm[j0, i1] * fs * (1 - ft) + lm[j1, i0] * (1 - fs) * ft
                + lm[j1, i1] * fs * ft)

    # ---------------------------------------------------------------- BSP tree
    def leaf_of(self, p):
        b = self.bsp
        node = int(b.models[0]["headnode"])
        while node >= 0:
            nd = b.nodes[node]
            pl = b.planes[nd["plane"]]
            d = float(pl["n"][0]) * p[0] + float(pl["n"][1]) * p[1] + float(pl["n"][2]) * p[2] - float(pl["d"])
            node = int(nd["children"][0] if d >= 0 else nd["children"][1])
        return -1 - node

    def _prepare_trace(self):
        if hasattr(self, "_pn"):
            return
        b = self.bsp
        self._pn = b.planes["n"].astype(np.float64).tolist()
        self._pd = b.planes["d"].astype(np.float64).tolist()
        self._np = b.nodes["plane"].tolist()
        self._nc = b.nodes["children"].tolist()
        solid = (b.leafs["contents"] & CONTENTS["SOLID"]) != 0
        # Brushes: each as its side planes. Sky brushes (a side with the SKY flag) mean "open sky" when hit first.
        # Only opaque solid brushes block (CONTENTS_SOLID; glass/grates are WINDOW/GRATE and let the sun through).
        self._brush = []
        sky_brush = np.zeros(len(b.brushes), bool)
        for bi, br in enumerate(b.brushes):
            sides = b.brushsides[br["firstside"]:br["firstside"] + br["numsides"]]
            ti = sides["texinfo"]
            ti = ti[ti >= 0]
            sky_brush[bi] = bool(len(ti) and (b.texinfo["flags"][ti] & SKY_FLAGS).any())
            blocks = bool(br["contents"] & CONTENTS["SOLID"])
            planes = [(self._pn[int(k)], self._pd[int(k)]) for k in sides["plane"]]
            self._brush.append((blocks or sky_brush[bi], bool(sky_brush[bi]), planes))
        self.leaf_sky = np.zeros(len(b.leafs), bool)
        for li in np.nonzero(solid)[0]:
            lf = b.leafs[li]
            lb = b.leafbrushes[lf["firstleafbrush"]:lf["firstleafbrush"] + lf["numleafbrushes"]]
            if len(lb) and sky_brush[lb].any():
                self.leaf_sky[li] = True
        self._solid = solid.tolist()
        self._sky = self.leaf_sky.tolist()
        lf = b.leafs
        self._lb = [b.leafbrushes[int(lf[i]["firstleafbrush"]):int(lf[i]["firstleafbrush"]) + int(lf[i]["numleafbrushes"])].tolist()
                    for i in range(len(lf))]

    def _brush_hit(self, bi, a, c):
        """Entry fraction of segment a->c into brush bi, or None."""
        enter, leave = -1.0, 1.0
        for n, d in self._brush[bi][2]:
            d1 = n[0] * a[0] + n[1] * a[1] + n[2] * a[2] - d
            d2 = n[0] * c[0] + n[1] * c[1] + n[2] * c[2] - d
            if d1 > 0 and d2 > 0:
                return None
            if d1 <= 0 and d2 <= 0:
                continue
            f = d1 / (d1 - d2)
            if d1 > 0:
                if f > enter:
                    enter = f
            elif f < leave:
                leave = f
            if enter > leave:
                return None
        return max(enter, 0.0)

    def trace(self, p1, p2):
        """Segment p1 -> p2 through the world: structural solid leafs and every brush (detail brushes too: they do
        not make solid leafs) of the leafs passed. Returns 'sky' (the first thing hit is the sky shell), 'solid'
        (a world brush is in the way) or 'open' (nothing hit). Brush entities, props and displacements are not tested."""
        self._prepare_trace()
        pn, pd, npl, nc, solid, sky, lb, brush = self._pn, self._pd, self._np, self._nc, self._solid, self._sky, self._lb, self._brush
        a0, c0 = tuple(p1), tuple(p2)
        best, kind = 2.0, "open"
        seen = set()
        stack = [(int(self.bsp.models[0]["headnode"]), 0.0, 1.0)]
        while stack:
            node, f1, f2 = stack.pop()
            if f1 >= best:
                continue
            if node < 0:
                lf = -1 - node
                if solid[lf]:
                    best, kind = f1, ("sky" if sky[lf] else "solid")
                    continue
                for bi in lb[lf]:
                    if bi in seen:
                        continue
                    seen.add(bi)
                    br = brush[bi]
                    if not br[0]:
                        continue
                    f = self._brush_hit(bi, a0, c0)
                    if f is not None and f < best:
                        best, kind = f, ("sky" if br[1] else "solid")
                continue
            k = npl[node]
            n = pn[k]
            a = (a0[0] + f1 * (c0[0] - a0[0]), a0[1] + f1 * (c0[1] - a0[1]), a0[2] + f1 * (c0[2] - a0[2]))
            c = (a0[0] + f2 * (c0[0] - a0[0]), a0[1] + f2 * (c0[1] - a0[1]), a0[2] + f2 * (c0[2] - a0[2]))
            d1 = n[0] * a[0] + n[1] * a[1] + n[2] * a[2] - pd[k]
            d2 = n[0] * c[0] + n[1] * c[1] + n[2] * c[2] - pd[k]
            ch = nc[node]
            if d1 >= -0.03125 and d2 >= -0.03125:
                stack.append((ch[0], f1, f2)); continue
            if d1 < 0.03125 and d2 < 0.03125:
                stack.append((ch[1], f1, f2)); continue
            fm = f1 + (f2 - f1) * (d1 / (d1 - d2))
            near, far = (ch[0], ch[1]) if d1 >= 0 else (ch[1], ch[0])
            stack.append((far, fm, f2)); stack.append((near, f1, fm))
        return kind

    def sun_visible(self, p, to_sun, length=16384.0):
        r = self.trace(p, (p[0] + to_sun[0] * length, p[1] + to_sun[1] * length, p[2] + to_sun[2] * length))
        return r != "solid"

    # ---------------------------------------------------------------- leaf ambient cubes
    def leaf_ambient(self):
        """Every ambient sample: positions (n, 3) Source units, cubes (n, 6, 3) linear RGB (+X -X +Y -Y +Z -Z),
        leaf of each sample (n,)."""
        if self._leaf_amb is not None:
            return self._leaf_amb
        b = self.bsp
        idx = b.raw(LEAF_AMBIENT_INDEX_HDR if self.hdr else LEAF_AMBIENT_INDEX)
        amb = b.raw(LEAF_AMBIENT_HDR if self.hdr else LEAF_AMBIENT)
        ix = np.frombuffer(idx, np.dtype([("count", "<u2"), ("first", "<u2")]))
        if len(ix) != len(b.leafs):
            raise ValueError("leaf ambient index has %d entries for %d leafs" % (len(ix), len(b.leafs)))
        dt = np.dtype([("cube", "u1", (6, 4)), ("x", "u1"), ("y", "u1"), ("z", "u1"), ("pad", "u1")])
        s = np.frombuffer(amb, dt)
        pos = np.zeros((len(s), 3)); leaf = np.full(len(s), -1, int)
        for li in range(len(ix)):
            c, f0 = int(ix[li]["count"]), int(ix[li]["first"])
            if not c:
                continue
            if f0 + c > len(s):
                raise ValueError("leaf %d: ambient samples past the end" % li)
            lf = b.leafs[li]
            lo = lf["mins"].astype(np.float64); hi = lf["maxs"].astype(np.float64)
            fr = np.stack([s["x"][f0:f0 + c], s["y"][f0:f0 + c], s["z"][f0:f0 + c]], 1).astype(np.float64) / 255.0
            pos[f0:f0 + c] = lo + fr * (hi - lo)
            leaf[f0:f0 + c] = li
        # The cubes are stored 255x smaller than the lightmaps (c * 2^exp, without the /255): PROVEN by
        # tools/cube_scale_check.py (shaded floor luxel / cube +Z side right above it: median 259, 1,850 pairs).
        cubes = rgbexp(s["cube"].reshape(-1, 4)).reshape(len(s), 6, 3) * 255.0
        self._leaf_amb = (pos, cubes, leaf, ix)
        return self._leaf_amb

    def ambient_cube_at(self, p):
        """The ambient cube nearest to p inside p's own leaf; else the nearest sample anywhere (GUESS fallback)."""
        pos, cubes, leaf, ix = self.leaf_ambient()
        li = self.leaf_of(p)
        c, f0 = int(ix[li]["count"]), int(ix[li]["first"])
        if c:
            k = f0 + int(np.argmin(((pos[f0:f0 + c] - p) ** 2).sum(1)))
            return cubes[k], "leaf"
        ok = leaf >= 0
        k = np.nonzero(ok)[0][int(np.argmin(((pos[ok] - p) ** 2).sum(1)))]
        return cubes[k], "nearest"

    @staticmethod
    def eval_cube(cube, n):
        """Source's ambient cube lookup: sum over axes of n_axis^2 * the cube side the normal points to. n (k, 3)."""
        n = np.asarray(n, np.float64)
        n2 = n * n
        out = np.zeros((len(n), 3))
        for a in range(3):
            side = np.where(n[:, a] >= 0, 2 * a, 2 * a + 1)
            out += n2[:, a:a + 1] * cube[side]
        return out


def light_environment(ents):
    """The sun: direction TO the sun (Source axes) and its colour/brightness string, from light_environment
    (vrad: z = sin(pitch), x = cos(yaw) cos(pitch), y = sin(yaw) cos(pitch) is the way the light travels)."""
    for e in ents:
        if e.get("classname") == "light_environment":
            ang = [float(x) for x in (e.get("angles", "0 0 0").split() + ["0", "0", "0"])[:3]]
            pitch = float(e.get("pitch", "0") or 0) or ang[0]
            yaw = ang[1]
            p, y = math.radians(pitch), math.radians(yaw)
            travel = (math.cos(y) * math.cos(p), math.sin(y) * math.cos(p), math.sin(p))
            return {"to_sun": tuple(-v for v in travel), "pitch": pitch, "yaw": yaw, "light": e.get("_light"),
                    "ambient": e.get("_ambient"), "light_hdr": e.get("_lighthdr"), "ambient_hdr": e.get("_ambienthdr")}
    return None


def luminance(rgb):
    rgb = np.asarray(rgb, np.float64)
    return rgb @ np.array([0.2126, 0.7152, 0.0722])
