"""grass.py: Source's detail props (game lump 'dprp': grass, reeds, twigs) as plain cut-out triangles in the finished glb, so whatever draws the map draws them.
  python -I grass.py <key> <map> [--glb FILE] [--dst FILE] [--share 0..100]
<map>_full_v3.glb -> <map>_full_v5.glb: the old file as it is, with the grass added. A map without grass gets no v5.
- A sprite that turns to the viewer in Source (every one of Valve's own maps) becomes two crossed upright cards, turned by the record's own angles. Fixed
  sprites, crosses and triangles keep their form. Models are the prop converter's.
- Every corner has the ground's normal, so the game's sun lights the tuft as the ground under it, both sides alike. The cards lean with the ground.
  Tufts that can be seen from under their ground (rock edges, crests), and those higher than a low camera, have a card for each side instead, else the
  drawers would light what is over the camera from below: black.
- The sprites a map uses go into one picture with room round each, made twice as big and their soft edges ready for a cut at 0.5 (cut_ready).
- A glb with the new look (looksmount) has a shade for light from all round: a tuft gets the one of the ground at its foot (Shade), or it glows in the dark.
- Cells: one mesh "grass:<x>_<y>" each. Both drawers leave out a mesh that isn't in view; none leaves out a far one inside a glb, so the number of
  triangles is kept low instead (4 a tuft, 8 for one with a card for each side, MOST in all). A map cut into cells (chunks.py) has no grass in its far copies.
- A glb that has grass already loses it first (it is all at the end of the file), so more, less or none can be made from a finished map: --share 0.
- Nothing is random: thinned out, the same tufts stay each time. RYKERS_GRASS or --share: how many of a hundred, 0 = none."""
import json, os, shutil, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import numpy as np
import chunks, epgames, glbparts
from cutouts import cut_ready, twice_as_big  # the tests ask for both here
from bspmount_ws import props
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, find_map
from bspmount_ws.nosky import Keep
from bspmount_ws.world import C, INCH, SKIP_FLAGS, angle_matrix, disp_geometry, downscale, face_geometry, seam_check
from hl2mount import vmt
from hl2mount.convert import OUT_ROOT, inside
from hl2mount.vtf import VTF, png_bytes

DEFAULT = "detail/detailsprites"
MODEL, SPRITE, CROSS, TRI = range(4)   # the record's type
FIXED, FACES, FACES_UPRIGHT = range(3)   # its orientation
MOST = 400_000        # triangles of grass at most; more is thinned out
CELL, CELLS = (32., 48., 64., 96., 128., 192., 256., 384., 512., 1024.), 96   # the smallest cell (m) that gives at most this many meshes
CUT, PAD, SIDE = 0.5, 16, 256   # the alpha test; room round a sprite in the picture; its longest side there
SLANT, TALL, APART = 0.7, 0.35, 0.02   # a card made twice: each normal leans to its own side by this much (on an edge; only for being high: less, so its sides are lit more alike); how far from the middle each stands (Source units, half a mm: more shows the hidden one as a dark rim, less and they flicker into each other far off)
EDGE = 3              # of the 40 places tried round a tuft: seen from below from this many, it is one on an edge
LOW = 0.6             # m: the game's camera comes down to this when a player looks up or crouches; a higher tuft is over it
STEEP = 1.0           # the cards follow the ground up to 45 degrees


def asked():
    try:
        return min(100, max(0, int(float(os.environ.get("RYKERS_GRASS") or 100))))
    except ValueError:
        return 100


class Ground:
    """What is drawn and faces up (world faces and displacements), for looking straight down from a point. Source units."""
    BIN = 128.0

    def __init__(self, bsp, keep=None):
        P, N = [], []

        def add(p, n, t):
            P.append(p[t]); N.append(n[t])
        m0 = bsp.models[0]; self.names = []
        for fi in range(m0["firstface"], m0["firstface"] + m0["numfaces"]):
            f = bsp.faces[fi]
            if f["texinfo"] < 0 or f["dispinfo"] >= 0 or bsp.planes[f["plane"]]["n"][2] < 0.05:
                continue
            ti = bsp.texinfo[f["texinfo"]]; name = bsp.texname(ti["texdata"]).lower()
            if ti["flags"] & (SKIP_FLAGS | 8) or name.startswith("tools/") or (keep and keep.face(fi)):   # 8: water, seen through
                continue
            g = face_geometry(bsp, fi)
            if g:
                add(g[0], g[2], g[3])
        res = {}
        for tr in (False, True):
            ds = [g for g in (disp_geometry(bsp, i, lambda s: None, tr) for i in range(len(bsp.dispinfo)) if not (keep and keep.disp(i))) if g]
            res[tr] = ds, seam_check([(g[0], g[4], g[7]) for g in ds]) if len(ds) > 1 else None
        k = "edges_matching_within_0.1in"; tr = bool(res[False][1] and res[True][1] and res[True][1][k] > res[False][1][k])   # as main.py
        for g in res[tr][0]:
            add(g[0], g[2], g[3])
        self.P = np.concatenate(P) if P else np.zeros((0, 3, 3)); self.N = np.concatenate(N) if N else np.zeros((0, 3, 3))
        self.sort()

    def sort(self):
        lo, hi = np.floor(self.P[:, :, :2].min(1) / self.BIN).astype(int), np.floor(self.P[:, :, :2].max(1) / self.BIN).astype(int)
        self.bins = {}
        for i, (a, b) in enumerate(zip(lo, hi)):
            for x in range(a[0], b[0] + 1):
                for y in range(a[1], b[1] + 1):
                    self.bins.setdefault((x, y), []).append(i)

    def top(self, xy):
        """The highest surface over or under each place (nan: none)"""
        return self.below(np.concatenate([xy, np.full((len(xy), 1), 1e5)], 1), 0, np.inf)[0]

    def below(self, Q, up=24.0, down=96.0):
        """-> height of the nearest surface to each point's own height, from `up` over it to `down` under it (nan: none), its normal"""
        z, t, w = self.hits(Q, up, down); n = np.tile([0., 0., 1.], (len(Q), 1)); i = np.where(t >= 0)[0]
        m = (self.N[t[i]] * w[i][..., None]).sum(1); n[i] = m / np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9); return z, n

    def hits(self, Q, up=24.0, down=96.0):
        """-> that height, the triangle (-1: none), how much each of its corners counts there"""
        z, tri, W = np.full(len(Q), np.nan), np.full(len(Q), -1), np.zeros((len(Q), 3))
        key = np.floor(Q[:, :2] / self.BIN).astype(int); u, inv = np.unique(key, axis=0, return_inverse=True); inv = inv.ravel(); order = np.argsort(inv, kind="stable")
        for k, qi in zip(u, np.split(order, np.cumsum(np.bincount(inv))[:-1])):
            ti = np.array(self.bins.get(tuple(k), ()), int)
            if not len(ti):
                continue
            a, b, c = (self.P[ti, j] for j in range(3)); q = Q[qi][:, None]
            d = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
            with np.errstate(all="ignore"):
                v = ((q[..., 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (q[..., 1] - a[:, 1]) * (c[:, 0] - a[:, 0])) / d
                w = ((b[:, 0] - a[:, 0]) * (q[..., 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (q[..., 0] - a[:, 0])) / d
                h = a[:, 2] + v * (b[:, 2] - a[:, 2]) + w * (c[:, 2] - a[:, 2]) - q[..., 2]
                ok = (v >= -1e-4) & (w >= -1e-4) & (v + w <= 1.0002) & (h <= up) & (h >= -down)
            h = np.where(ok, h, np.inf); j = np.abs(h).argmin(1); r = np.arange(len(qi)); hit = np.isfinite(h[r, j])
            r, j, i = r[hit], j[hit], qi[hit]; z[i] = Q[i, 2] + h[r, j]; tri[i] = ti[j]; v, w = v[r, j], w[r, j]; W[i] = np.stack([1 - v - w, v, w], 1)
        return z, tri, W


class Shade(Ground):
    """The shade (0..1) the new look gave the ground in a glb: a number at each corner (_SHADE), a place in a picture (occlusionTexture), or both."""

    def __init__(self, glb):
        G = chunks.Glb(glb); pics = {}; P, S, U, K = [np.zeros((0, 3, 3))], [np.zeros((0, 3))], [np.zeros((0, 3, 2))], [np.zeros(0, int)]; self.pics = []
        for mi, M, _ in chunks.placed(G.j):
            for p in G.j["meshes"][mi]["primitives"] if not G.j["meshes"][mi].get("name", "").startswith("grass:") else ():
                at = p["attributes"]; m = G.j["materials"][p["material"]] if p.get("material") is not None else {}; occ = m.get("occlusionTexture") if "TEXCOORD_1" in at else None
                if "_SHADE" not in at and not occ:
                    continue
                v = (G.acc(at["POSITION"]).astype(float) @ M[:3, :3].T + M[:3, 3]) @ C / INCH; t = G.acc(p["indices"]).astype(np.int64).reshape(-1, 3)
                q = v[t]; f = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]); t = t[np.abs(f[:, 2]) > 0.05 * np.maximum(np.linalg.norm(f, axis=1), 1e-9)]; k = -1
                if occ:
                    im = G.j["textures"][occ["index"]]["source"]
                    if im not in pics:
                        pics[im] = len(self.pics); self.pics.append(chunks.unpng(bytes(G.view(G.j["images"][im]["bufferView"]))))
                    k = pics[im]
                P.append(v[t]); S.append(G.acc(at["_SHADE"]).astype(float).ravel()[t] if "_SHADE" in at else np.ones(t.shape))
                U.append(G.acc(at["TEXCOORD_1"]).astype(float)[t] if occ else np.zeros(t.shape + (2,))); K.append(np.full(len(t), k))
        G.close(); self.P, self.S, self.U, self.K = map(np.concatenate, (P, S, U, K)); self.sort()

    def at(self, Q):
        z, t, w = self.hits(Q, 8.0, 8.0); s = np.ones(len(Q)); i = np.where(t >= 0)[0]; s[i] = (self.S[t[i]] * w[i]).sum(1); uv = (self.U[t[i]] * w[i][..., None]).sum(1)
        for k, a in enumerate(self.pics):
            on = self.K[t[i]] == k; h, wd = a.shape[:2]; x, y = np.clip(uv[on, 0] * wd - .5, 0, wd - 1), np.clip(uv[on, 1] * h - .5, 0, h - 1); x0, y0 = x.astype(int), y.astype(int); x1, y1 = np.minimum(x0 + 1, wd - 1), np.minimum(y0 + 1, h - 1)
            r = a[..., 0].astype(np.float32) if a.ndim == 3 else a; fx, fy = x - x0, y - y0
            s[i[on]] *= ((r[y0, x0] * (1 - fx) + r[y0, x1] * fx) * (1 - fy) + (r[y1, x0] * (1 - fx) + r[y1, x1] * fx) * fy) / 255
        return s.clip(0, 1)


# ---------------------------------------------------------------- the picture
class Atlas:
    """The used sprites side by side. at[i] = (box of the card in Source units, its picture part) for each dictionary entry."""

    def __init__(self, img, S, used):
        H, W = img.shape[:2]; tall = max(1, W / H); tiles, self.at, self.gain = {}, {}, {}
        for i in used:
            s = S[i]; u0, u1 = sorted((float(s["tul"][0]), float(s["tlr"][0]))); v0, v1 = sorted((float(s["tul"][1]) * tall, float(s["tlr"][1]) * tall))   # the map compiler divides both by the sheet's width
            x0, x1 = int(np.clip(round(u0 * W), 0, W - 1)), int(np.clip(round(u1 * W), 1, W)); y0, y1 = int(np.clip(round(v0 * H), 0, H - 1)), int(np.clip(round(v1 * H), 1, H))
            if x1 <= x0 or y1 <= y0:
                continue
            k = (x0, y0, x1, y1)
            if k not in tiles:
                t = downscale(img[y0:y1, x0:x1], SIDE); t, self.gain[k] = cut_ready(t, max(t.shape[:2]) * 2 <= SIDE); on = t[..., 3] >= 128
                if not on.any():
                    continue
                r, c = np.where(on.any(1))[0], np.where(on.any(0))[0]
                tiles[k] = t, (max(c[0] - 1, 0), max(r[0] - 1, 0), min(c[-1] + 2, t.shape[1]), r[-1] + 1)   # the part with anything on it
            self.at[i] = k
        self.png = None
        if not tiles:
            return
        order = sorted(tiles, key=lambda k: (-tiles[k][0].shape[0], k)); wide = 256
        while True:   # shelves
            x = y = row = 0; put = {}
            for k in order:
                h, w = (n + 2 * PAD + -n % 8 for n in tiles[k][0].shape[:2])
                if x and x + w > wide:
                    x, y, row = 0, y + row, 0
                put[k] = x, y; x += w; row = max(row, h)
            if (y + row <= wide and all(p[0] + tiles[k][0].shape[1] + 2 * PAD <= wide for k, p in put.items())) or wide >= 4096:
                break
            wide *= 2
        high = wide
        while high // 2 >= y + row:
            high //= 2
        big = np.zeros((high, wide, 4), np.uint8)
        for k in order:
            t, (cx0, cy0, cx1, cy1) = tiles[k]; x, y = put[k]
            e = np.pad(t, ((PAD, PAD), (PAD, PAD), (0, 0)), "edge"); big[y:y + e.shape[0], x:x + e.shape[1]] = e
            h, w = t.shape[:2]; tiles[k] = (cx0 / w, cy0 / h, cx1 / w, cy1 / h), ((x + PAD + cx0) / wide, (y + PAD + cy0) / high, (x + PAD + cx1) / wide, (y + PAD + cy1) / high)
        self.size = wide, high; self.png = png_bytes(np.ascontiguousarray(big))
        for i, k in list(self.at.items()):
            (a, b, c, d), uv = tiles[k]; s = S[i]; ul, lr = s["ul"].astype(float), s["lr"].astype(float); w, h = lr - ul
            low = min(1 - d, 0.1) * h   # the soft foot is cut away: the card comes down by as much
            self.at[i] = (ul[0] + a * w, ul[1] + b * h + low, ul[0] + c * w, ul[1] + d * h + low), uv


# ---------------------------------------------------------------- the cards
def axes(ang):
    """Source angles (n, 3) -> forward, left, up (n, 3 each), as AngleMatrix"""
    p, y, r = np.radians(ang.astype(np.float64)).T; cp, sp, cy, sy, cr, sr = np.cos(p), np.sin(p), np.cos(y), np.sin(y), np.cos(r), np.sin(r)
    return (np.stack([cp * cy, cp * sy, -sp], 1), np.stack([sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp], 1),
            np.stack([cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp], 1))


def cards(O, S, at, normal, flip, lit=None, twice=None):
    """-> corners (n, 4, 3) in Source units, their picture places (n, 4, 2), normals (n, 3), the object each card is of. Upper left, lower left, lower right,
    upper right. lit: the normals to use, if other than
    the ground's. twice: over 0, these tufts get each card two times, a hair apart, one for each side, its normal leaning there by so much (see edges)."""
    out = []; lit = normal if lit is None else lit; twice = np.zeros(len(O)) if twice is None else twice

    def quads(sel, right, up, base, mirror, lean, whole=False):
        i = np.where(sel)[0]
        if not len(i):
            return
        box = np.array([at[m][0] for m in O["model"][i]]); uv = np.array([at[m][1] for m in O["model"][i]]); sc = O["scale"][i].astype(float)[:, None]
        if whole:   # crosses and triangles stand on their middle
            mid = np.array([(S[m]["ul"][0] + S[m]["lr"][0]) / 2 for m in O["model"][i]], float); box = box - np.stack([mid, 0 * mid, mid, 0 * mid], 1)
        x0, y0, x1, y1 = (box * sc).T; m = mirror[i]; u0, v0, u1, v1 = uv.T
        x0, x1 = np.where(m, -x1, x0), np.where(m, -x0, x1); u0, u1 = np.where(m, u1, u0), np.where(m, u0, u1)
        X = np.stack([x0, x0, x1, x1], 1)[..., None]; Y = np.stack([y0, y1, y1, y0], 1)[..., None]
        P = X * right[i][:, None] + Y * up[i][:, None]
        if lean:   # the foot lies on the slope, the blades stay upright
            n = normal[i]; g = -n[:, :2] / np.maximum(n[:, 2:], 1e-3); l = np.linalg.norm(g, axis=1, keepdims=True); g = g * np.minimum(1, STEEP / np.maximum(l, 1e-9))
            P[..., 2] += (P[..., :2] * g[:, None]).sum(-1)
        P = P + base[i][:, None]; UV = np.stack([np.stack([u0, u0, u1, u1], 1), np.stack([v0, v1, v1, v0], 1)], -1); b = twice[i] > 0
        out.append((P[~b], UV[~b], lit[i][~b], i[~b]))
        for s in (-1, 1) if b.any() else ():
            h = s * np.cross(right[i][b], up[i][b]); n = h * twice[i][b][:, None] + [0., 0., 1.]
            out.append((P[b] + h[:, None] * APART, UV[b], n / np.linalg.norm(n, axis=1, keepdims=True), i[b]))
    F, L, U = axes(O["angles"]); org = O["origin"].astype(np.float64); t, o = O["type"], O["orient"]; Z = np.tile([0., 0., 1.], (len(O), 1))
    turn = (t == SPRITE) & (o != FIXED)
    flat = np.stack([F[:, 0], F[:, 1], 0 * F[:, 0]], 1); l = np.linalg.norm(flat, axis=1, keepdims=True); flat = np.where(l > 1e-3, flat / np.maximum(l, 1e-9), [1., 0., 0.])
    side = np.stack([-flat[:, 1], flat[:, 0], 0 * flat[:, 0]], 1)
    quads(turn, -side, Z, org, flip, True); quads(turn, flat, Z, org, ~flip, True)
    quads((t == SPRITE) & (o == FIXED), -L, U, org, flip, False)
    quads(t == CROSS, -L, U, org, flip, False, True); quads(t == CROSS, F, U, org, ~flip, False, True)
    for k in range(3) if (t == TRI).any() else ():   # three sheets, pushed out from the middle and leaning
        fw, le, up = (np.stack([(np.stack([F, L, U], 2)[i] @ d[i]) for i in range(len(O))]) for d in axes(np.stack([O["shape_angle"].astype(float), np.full(len(O), 120. * k), np.zeros(len(O))], 1)))
        quads(t == TRI, -le, up, org + fw * (O["shape_size"].astype(float) * np.nan_to_num(O["scale"]))[:, None], flip, False, True)
    if not out:
        return np.zeros((0, 4, 3)), np.zeros((0, 4, 2)), np.zeros((0, 3)), np.zeros(0, int)
    return tuple(np.concatenate([x[k] for x in out]) for k in range(4))


def edges(Q, normal, G):
    """Somebody on the ground can see a tuft (foot Q) from under the plane it stands on: on the edge of a rock, behind a crest. Both drawers turn a normal that
    looks away from the camera, so it would be lit from below there: black. Tried from eight sides, 3 to 40 m away. -> the normals, straightened up where
    that helps; the tufts nothing helps (they get a card for each side)"""
    M = 1 / INCH; dist = np.array([3, 6, 12, 24, 40]) * M; step = 1.5 * M; pts = G.P.reshape(-1, 3)
    lo = np.floor(pts[:, :2].min(0) / step).astype(int); w = np.floor(pts[:, :2].max(0) / step).astype(int) - lo + 1
    if w.prod() > 40_000_000:
        return normal, np.zeros(len(Q), bool)
    gx, gy = np.meshgrid(*(np.arange(n) for n in w), indexing="ij"); H = G.top(np.stack([(gx.ravel() + lo[0] + .5) * step, (gy.ravel() + lo[1] + .5) * step], 1)).reshape(w)
    tries = [normal]
    for k in (.5, 1):
        n = normal * (1 - k) + np.array([0., 0., k]); tries.append(n / np.linalg.norm(n, axis=1, keepdims=True))
    off = np.zeros((3, len(Q))); z = Q[:, 2] + 12   # the middle of the blades
    for a in np.arange(8) * np.pi / 4:
        d = np.array([np.cos(a), np.sin(a)]); h = []
        for j, r in enumerate(dist):
            k = np.floor((Q[:, :2] + d * r) / step).astype(int) - lo; ok = ((k >= 0) & (k < w)).all(1); k = np.clip(k, 0, w - 1); h.append(np.where(ok, H[k[:, 0], k[:, 1]], np.nan))
            e = h[j] + 1.65 * M; clear = np.isfinite(e)
            for i in range(j):
                clear &= ~(h[i] > z + (e - z) * dist[i] / r)
            for t, n in enumerate(tries):
                off[t] += clear & (r * (n[:, :2] @ d) + (e - z) * n[:, 2] < 0)
    best = off.argmin(0); return np.stack(tries, 1)[np.arange(len(Q)), best], off.min(0) >= EDGE


def thin_out(n, share):
    """Which of n things in a row stay: evenly over the row, the same ones each time, and a smaller share is a part of a larger one."""
    return (np.arange(n) * 0.6180339887498949) % 1 < share


# ---------------------------------------------------------------- into the glb
LISTS = ("bufferViews", "accessors", "meshes", "nodes", "materials", "images", "textures", "samplers")


def share_of(glb):
    """How much grass a glb was made with (percent), None: it has none"""
    return ((glbparts.head(glb)[0].get("extras") or {}).get("rykers_grass") or {}).get("share")


class Add:
    """New views, accessors, meshes and pictures at the end of a glb; what is in it stays byte for byte."""

    def __init__(self, src):
        self.src = src; self.j, at = glbparts.head(src); self.at = at + 8; self.old = (self.j.get("buffers") or [{"byteLength": 0}])[0]["byteLength"]
        for k in LISTS:
            self.j.setdefault(k, [])
        g = (self.j.get("extras") or {}).get("rykers_grass"); self.had = bool(g)
        if g:   # its own grass is the last of everything
            if [len(self.j[k]) for k in LISTS] != g["now"]:
                raise ValueError("this glb was changed after its grass was put in: make the map anew")
            for k, n in zip(LISTS, g["was"]): del self.j[k][n:]
            self.old = g["bytes"]; s = self.j["scenes"][self.j.get("scene", 0)]; s["nodes"] = [n for n in s["nodes"] if n < len(self.j["nodes"])]
            del self.j["extras"]["rykers_grass"]
            if not self.j["extras"]: del self.j["extras"]
        self.was = [len(self.j[k]) for k in LISTS]; self.pad = -self.old % 4; self.new = bytearray()

    def view(self, b, target=None):
        self.new += b"\0" * (-len(self.new) % 4)
        self.j["bufferViews"].append({"buffer": 0, "byteOffset": self.old + self.pad + len(self.new), "byteLength": len(b), **({"target": target} if target else {})})
        self.new += b; return len(self.j["bufferViews"]) - 1

    def acc(self, a, typ, target):
        d = {"bufferView": self.view(a.tobytes(), target), "componentType": {"f4": 5126, "u2": 5123, "u4": 5125}[a.dtype.str[1:]], "count": len(a), "type": typ}
        if typ == "VEC3":
            d["min"], d["max"] = [float(x) for x in a.min(0)], [float(x) for x in a.max(0)]
        self.j["accessors"].append(d); return len(self.j["accessors"]) - 1

    def image(self, png, name):
        S = self.j["samplers"]; want = {"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}
        if want not in S:
            S.append(want)
        self.j["images"].append({"name": name, "mimeType": "image/png", "bufferView": self.view(png)})
        self.j["textures"].append({"sampler": S.index(want), "source": len(self.j["images"]) - 1}); return len(self.j["textures"]) - 1

    def material(self, m):
        self.j["materials"].append(m); return len(self.j["materials"]) - 1

    def prim(self, P, N, U, T, mat, S=None):
        return {"attributes": {**({"_SHADE": self.acc(S.astype("<f4"), "SCALAR", 34962)} if S is not None else {}), "POSITION": self.acc(P.astype("<f4"), "VEC3", 34962), "NORMAL": self.acc(N.astype("<f4"), "VEC3", 34962), "TEXCOORD_0": self.acc(U.astype("<f4"), "VEC2", 34962)},
                "indices": self.acc(T.ravel().astype("<u2" if len(P) < 65536 else "<u4"), "SCALAR", 34963), "material": mat}

    def write(self, dst):
        j = {k: v for k, v in self.j.items() if v != []}; self.new += b"\0" * (-len(self.new) % 4); n = self.old + self.pad + len(self.new); j["buffers"] = [{"byteLength": n}]
        js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4); tmp = dst + ".tmp"
        with open(self.src, "rb") as f, open(tmp, "wb") as o:
            o.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + n) + struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", n, b"BIN\0"))
            f.seek(self.at); left = self.old
            while left:
                b = f.read(min(left, 1 << 22))
                if not b:
                    raise ValueError("the glb ends too soon")
                o.write(b); left -= len(b)
            o.write(b"\0" * self.pad + self.new)
        os.replace(tmp, dst); return 28 + len(js) + n


def model_parts(glb, A, mats):
    """A converted model's triangles, by material, its materials and pictures copied into A -> [(P, N, U, T, material)] in the model's own frame"""
    G = chunks.Glb(glb); out = []
    for mi, M, _ in chunks.placed(G.j):
        for p in G.j["meshes"][mi]["primitives"]:
            at = p["attributes"]; P = G.acc(at["POSITION"]).astype(float) @ M[:3, :3].T + M[:3, 3]; N = G.acc(at["NORMAL"]).astype(float) @ np.linalg.inv(M[:3, :3])
            U = G.acc(at["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in at else np.zeros((len(P), 2)); T = G.acc(p["indices"]).astype(np.int64).reshape(-1, 3); m = p.get("material")
            if (glb, m) not in mats:
                d = json.loads(json.dumps(G.j["materials"][m])) if m is not None else {"name": "grass"}
                d = {k: v for k, v in d.items() if k in ("name", "pbrMetallicRoughness", "alphaMode", "alphaCutoff", "doubleSided")}
                d["pbrMetallicRoughness"] = {k: v for k, v in d.get("pbrMetallicRoughness", {}).items() if k in ("baseColorTexture", "baseColorFactor", "metallicFactor", "roughnessFactor")}
                if d.get("alphaMode") == "BLEND":
                    d.update(alphaMode="MASK", alphaCutoff=CUT)
                t = d["pbrMetallicRoughness"].get("baseColorTexture")
                if t:
                    im = G.j["images"][G.j["textures"][t["index"]]["source"]]; b = bytes(G.view(im["bufferView"]))
                    if b not in mats:
                        mats[b] = A.image(b, im.get("name", "grass"))
                    d["pbrMetallicRoughness"]["baseColorTexture"] = {"index": mats[b]}
                mats[glb, m] = A.material(d)
            out.append((P, N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9), U, T, mats[glb, m]))
    G.close(); return out


def picture(bsp, ents, fs, log):
    """-> the sheet of sprites (RGBA), its name: worldspawn's detailmaterial, else Source's own"""
    name = (next((e for e in ents if e.get("classname") == "worldspawn"), {}).get("detailmaterial") or DEFAULT).replace("\\", "/").strip("/").lower()
    for n in dict.fromkeys((name, DEFAULT)):
        m = vmt.load(fs, "materials/%s.vmt" % n, lambda s: None); t = (m.texture() if m else None) or n; t = "materials/" + t.replace("\\", "/").strip("/").lower()
        d = fs.read(t if t.endswith(".vtf") else t + ".vtf")
        if d is not None:
            return VTF(d).rgba, n
        log("grass: no picture for %s" % n)
    return None, name


def build(key, name, src, dst, share=100, log=print):
    """-> what was done (counts). dst is written only when there is grass to draw."""
    t0 = time.perf_counter(); dirs = epgames.game_dirs(key); data, where = find_map(name, dirs)
    if data is None:
        raise ValueError("map not found")
    bsp = BSP(data, name).load(); D = bsp.detail_objects(); st = {"in_map": 0 if D is None else len(D[2]), "share": share}
    A = Add(src)
    if D is None or not len(D[2]) or share <= 0:
        if A.had: st["bytes"] = A.write(dst)
        return st
    names, S, O = D; ents = bsp.entities(); keep = Keep(bsp, ents, lambda s: None)
    fs = FileSystem(lambda s: None); fs.add_zip(bsp.pak(), "pak")
    for d in dirs: fs.add_game(d)
    ispic = O["type"] != MODEL; num = np.arange(len(O))
    area = np.where(O["leaf"] < len(bsp.leafs), keep.area[np.minimum(O["leaf"], len(bsp.leafs) - 1)], 0); away = np.isin(area, list(keep.drop_areas))
    with np.errstate(all="ignore"):
        bad = ~np.isfinite(O["origin"]).all(1) | ~np.isfinite(O["angles"]).all(1) | (O["type"] > TRI) | (O["model"] >= np.where(ispic, len(S), len(names)))
        bad |= ispic & ~(O["scale"] > 0.05)   # too small to see (a few of each map), or no number; a model's scale isn't stored
    st.update(sprites=int(ispic.sum()), models=int((~ispic).sum()), in_skybox_or_sealed=int((away & ~bad).sum()), bad_or_tiny=int(bad.sum()))
    good = ~away & ~bad; img = None; at = {}; mats = {}
    if (good & ispic).any():
        img, st["material"] = picture(bsp, ents, fs, log)
        if img is not None:
            pic = Atlas(img, S, np.unique(O["model"][good & ispic]).tolist()); at = pic.at if pic.png else {}
            if at: st["picture"] = list(pic.size)
    known = np.isin(O["model"], list(at)) if at else np.zeros(len(O), bool)
    st["no_picture"] = int((good & ispic & ~known).sum()); good &= ~ispic | known
    shapes = {}
    if (good & ~ispic).any():
        used = sorted({names[m] for m in O["model"][good & ~ispic]}); out = os.path.dirname(dst); tmp = dst + ".models"   # they go into the grass itself: not kept
        pl = [{"kind": "static", "model": m, "skin": 0, "look": "%s#s0" % m} for m in used]
        res, _ = props.convert_models(pl, fs, tmp, lambda s: None, len(pl) + 1, out)
        for i, m in enumerate(names):
            r = res.get("%s#s0" % m)
            if r and r.get("glb"): shapes[i] = model_parts(os.path.normpath(os.path.join(out, r["glb"])), A, mats)
        shutil.rmtree(tmp, ignore_errors=True)
        miss = good & ~ispic & ~np.isin(O["model"], list(shapes)); st["no_model"] = int(miss.sum()); good &= ~miss
    i = np.where(good)[0]; o = O[i]; G = Ground(bsp, keep); z, normal = G.below(o["origin"].astype(float)); own = axes(o["angles"])[2]
    lost = np.isnan(z); normal[lost] = own[lost]   # nothing under it: the way it leans in the record is the ground's
    normal[normal[:, 2] < 0.2] = 0., 0., 1.   # never down, a tuft on a cliff neither
    twice = np.zeros(len(o)); lit = normal.copy(); k = np.where(o["type"] != MODEL)[0]
    if len(k):
        lit[k], edge = edges(o["origin"][k].astype(float), normal[k], G)
        twice[k] = np.where(edge, SLANT, np.where(np.array([at[m][0][1] for m in o["model"][k]]) * o["scale"][k] * INCH > LOW, TALL, 0))
    cost = np.where(o["type"] == TRI, 6, np.where((o["type"] == SPRITE) & (o["orient"] == FIXED), 2, 4)).astype(np.int64) * np.where(twice > 0, 2, 1)
    for m, ps in shapes.items():
        cost[(o["type"] == MODEL) & (o["model"] == m)] = sum(len(p[3]) for p in ps)
    room = min(MOST, max(0, 3_600_000 - sum(x["count"] for x in A.j["accessors"] if x["type"] == "VEC3") // 2)); whole = int(cost.sum())
    part = min(1.0, share / 100, room / max(whole, 1)); stay = thin_out(len(i), part) if part < 1 else np.ones(len(i), bool)
    while cost[stay].sum() > room: part *= 0.97; stay = thin_out(len(i), part)
    i, o, normal, lit, twice, lost = (x[stay] for x in (i, o, normal, lit, twice, lost))
    st.update(drawn=len(i), thinned_out=int(good.sum()) - len(i))
    if not len(i):
        if A.had: st["bytes"] = A.write(dst)
        return st
    flip = num[i] % 2 == 0; st["no_ground_near"] = int(lost.sum()); st["both_sides"] = int((twice > 0).sum())
    dark = Shade(src).at(o["origin"].astype(float)) if "rykers_looks" in (A.j.get("extras") or {}) else None
    if dark is not None: st["shade"] = [round(float(x), 2) for x in np.percentile(dark, [5, 50, 95])]
    q = np.stack([-o["origin"][:, 1], o["origin"][:, 0]], 1).astype(float) * INCH   # the map's own metres, GTA axes
    for size in CELL:
        cell = np.floor(q / size).astype(int); ids, which = np.unique(cell, axis=0, return_inverse=True); which = which.ravel()
        if len(ids) <= CELLS: break
    P, U, N, whose = cards(o, S, at, normal, flip, lit, twice) if at else (np.zeros((0, 4, 3)), np.zeros((0, 4, 2)), np.zeros((0, 3)), np.zeros(0, int))
    P = (P @ C.T) * INCH; N = np.repeat((N @ C.T)[:, None], 4, 1); square = np.array([[0, 1, 2], [0, 2, 3]])
    mat = A.material({"name": "rykers grass", "pbrMetallicRoughness": {"baseColorTexture": {"index": A.image(pic.png, "grass")}, "metallicFactor": 0.0, "roughnessFactor": 0.95},
                      "alphaMode": "MASK", "alphaCutoff": CUT, "doubleSided": True}) if len(P) else None
    kids = []; tris = verts = 0; J = A.j
    for c, cid in enumerate(ids):
        prims = []; s = which[whose] == c
        if s.any():
            n = int(s.sum()); prims.append(A.prim(P[s].reshape(-1, 3), N[s].reshape(-1, 3), U[s].reshape(-1, 2), (np.arange(n)[:, None, None] * 4 + square).reshape(-1, 3), mat, None if dark is None else np.repeat(dark[whose[s]], 4))); tris += 2 * n; verts += 4 * n
        by = {}
        for k in np.where((which == c) & (o["type"] == MODEL))[0]:
            M = C @ angle_matrix(*o["angles"][k]) @ C.T; t = (C @ o["origin"][k].astype(float)) * INCH
            for p, nn, uv, tt, m in shapes[o["model"][k]]:
                by.setdefault(m, []).append((p @ M.T + t, nn @ M.T, uv, tt, np.full(len(p), 1. if dark is None else dark[k])))
        for m, ps in sorted(by.items()):
            b = np.cumsum([0] + [len(p[0]) for p in ps]); T = np.concatenate([p[3] + x for p, x in zip(ps, b)])
            prims.append(A.prim(*(np.concatenate([p[k] for p in ps]) for k in range(3)), T, m, None if dark is None else np.concatenate([p[4] for p in ps]))); tris += len(T); verts += int(b[-1])
        J["meshes"].append({"name": "grass:%d_%d" % tuple(cid), "primitives": prims}); J["nodes"].append({"name": "grass:%d_%d" % tuple(cid), "mesh": len(J["meshes"]) - 1}); kids.append(len(J["nodes"]) - 1)
    J["nodes"].append({"name": "grass", "children": kids}); J["scenes"][J.get("scene", 0)]["nodes"].append(len(J["nodes"]) - 1)
    st.update(cell_m=size, cells=len(ids), triangles=tris, vertices=verts); J.setdefault("extras", {})["rykers_grass"] = {"version": 1, "share": share, "was": A.was, "now": [len(J[k]) for k in LISTS], "bytes": A.old, **{k: st[k] for k in ("in_map", "drawn", "cells", "cell_m", "triangles")}}
    st["bytes"] = A.write(dst); st["s"] = round(time.perf_counter() - t0, 1); return st


def main(a):
    o = {}
    free = "--anywhere" in a; a = [x for x in a if x != "--anywhere"]   # refresh.py: the player's own mesh folder
    for k in ("--glb", "--dst", "--share"):
        if k in a: i = a.index(k); o[k] = a[i + 1]; del a[i:i + 2]
    key, name = a; assert epgames.valid(key)
    src = os.path.abspath(o.get("--glb") or os.path.join(OUT_ROOT, *key.split("/"), name, name + "_full_v3.glb"))
    dst = os.path.abspath(o.get("--dst") or os.path.join(os.path.dirname(src), name + "_full_v5.glb"))
    if not (inside(dst, OUT_ROOT) or free) or os.path.normcase(src) == os.path.normcase(dst):
        sys.exit("refusing to write %s" % dst)
    r = build(key, name, src, dst, int(o["--share"]) if "--share" in o else asked()); print(json.dumps(r)); return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
