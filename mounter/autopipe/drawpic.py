"""drawpic: the menu's pictures, drawn from the .glb files themselves with numpy alone (no Blender, no graphics card).
  python -I drawpic.py map <folder of the made map> [<glb in it, else <map>_full.glb>]     -> preview_topdown.png and preview_256.png in it
  python -I drawpic.py prop <file.glb> <picture.png> [side]                               -> see-through picture, 128 x 128
Map: straight from above, Source north (+y) up, 8 points per metre, 2048 at most; the 256 one is turned so that GTA's north is up.
Every triangle goes into one buffer of (nearness, number); textures are only opened for what is seen, one at a time, so a map with
millions of triangles needs little memory. Surfaces seen from behind (ceilings) count only where nothing else is."""
import json, math, mmap, os, struct, sys, zlib
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")   # else numpy sets 30 MB aside for every core
import numpy as np

BACK = (38, 42, 48)            # where the map has nothing (goldview.py's)
DT = {5126: "<f4", 5123: "<u2", 5125: "<u4", 5121: "u1", 5122: "<i2", 5120: "i1"}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
ONE = np.uint64(32)


def png(a, level=6):
    a = np.ascontiguousarray(a, np.uint8); h, w, c = a.shape
    raw = np.zeros((h, w * c + 1), np.uint8); raw[:, 1:] = a.reshape(h, w * c)
    ch = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, {4: 6, 3: 2}[c], 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw.tobytes(), level)) + ch(b"IEND", b"")


def unpng(b):
    """8-bit PNG -> (h, w, 1..4 bytes), or None for a kind that isn't read here. The converters write rows without a filter: those are quick."""
    if bytes(b[:8]) != b"\x89PNG\r\n\x1a\n": return None
    p, d, pal = 8, [], None
    while p + 8 <= len(b):
        n, k = struct.unpack_from(">I4s", b, p); x = b[p + 8:p + 8 + n]; p += 12 + n
        if k == b"IHDR": w, h, bits, kind, _, _, lace = struct.unpack(">IIBBBBB", x)
        elif k == b"IDAT": d.append(x)
        elif k == b"PLTE": pal = np.frombuffer(x, np.uint8).reshape(-1, 3)
    c = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(kind)
    if bits != 8 or lace or not c or not 0 < w * h <= 1 << 26: return None
    raw = np.frombuffer(zlib.decompress(b"".join(d)), np.uint8)
    if raw.size < (w * c + 1) * h: return None
    raw = raw[:(w * c + 1) * h].reshape(h, -1); f, a = raw[:, 0], raw[:, 1:]
    if f.any():
        a = a.copy(); up = np.zeros(w * c, np.uint8)
        for y in range(h):
            r = a[y]
            if f[y] == 1: r[:] = np.cumsum(r.reshape(w, c), 0, dtype=np.uint8).ravel()
            elif f[y] == 2: r += up
            elif f[y] > 2:
                q, u = r.tolist(), up.tolist()
                for i in range(w * c):
                    l, o, ul = (q[i - c] if i >= c else 0), u[i], (u[i - c] if i >= c else 0)
                    if f[y] == 3: g = (l + o) >> 1
                    else:
                        e = l + o - ul; pa, pb, pc = abs(e - l), abs(e - o), abs(e - ul); g = l if pa <= pb and pa <= pc else o if pb <= pc else ul
                    q[i] = (q[i] + g) & 255
                r[:] = q
            up = r
    a = a.reshape(h, w, c)
    return pal[np.minimum(a[..., 0], len(pal) - 1)] if kind == 3 and pal is not None else a


class Pic:
    """A texture with its smaller copies (each half as big) behind each other in one list, so that every point picks its own size."""
    def __init__(self, a, cut):
        c = a.shape[2]
        if c < 3: a = np.concatenate([a[..., :1]] * 3 + ([a[..., 1:]] if c == 2 else []), 2)
        if cut and a.shape[2] == 3: a = np.concatenate([a, np.full(a.shape[:2] + (1,), 255, np.uint8)], 2)
        if not cut: a = a[..., :3]
        L = [a]; four = lambda q: q[0::2, 0::2] + q[1::2, 0::2] + q[0::2, 1::2] + q[1::2, 1::2]
        while max(a.shape[:2]) > 1:
            if a.shape[0] == 1: a = np.repeat(a, 2, 0)
            if a.shape[1] == 1: a = np.repeat(a, 2, 1)
            q = a[:a.shape[0] // 2 * 2, :a.shape[1] // 2 * 2].astype(np.uint32 if cut else np.uint16)
            if cut:   # see-through points don't darken the leaves beside them
                w = q[..., 3:] + 1; k = four(w); a = np.concatenate([four(q[..., :3] * w) // k, (k - 4) >> 2], 2).astype(np.uint8)
            else: a = ((four(q) + 2) >> 2).astype(np.uint8)
            L.append(a)
        self.h, self.w = np.array([x.shape[0] for x in L]), np.array([x.shape[1] for x in L])
        self.at = np.cumsum([0] + [x.shape[0] * x.shape[1] for x in L[:-1]]); self.v = np.concatenate([x.reshape(-1, x.shape[2]) for x in L])
        self.area = float(self.h[0] * self.w[0])

    def __call__(self, uv, lod):
        l = np.clip(np.rint(lod), 0, len(self.h) - 1).astype(np.intp); w, h = self.w[l], self.h[l]; uv = uv - np.floor(uv)
        return self.v[self.at[l] + np.minimum((uv[:, 1] * h).astype(np.intp), h - 1) * w + np.minimum((uv[:, 0] * w).astype(np.intp), w - 1)]


class Glb:
    def __init__(self, path):
        with open(path, "rb") as f: self.b = memoryview(f.read() if os.path.getsize(path) < 1 << 24 else mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ))   # a small one is free again at once
        n, = struct.unpack_from("<I", self.b, 12); j = self.j = json.loads(bytes(self.b[20:20 + n])); self.bin = self.b[28 + n:]
        self.mats = j.get("materials", []) + [{}]; self.parts = []; self.pic = (None, None)
        nodes = j.get("nodes", []); sc = j.get("scenes", [{}])[j.get("scene", 0)].get("nodes", range(len(nodes)))
        todo = [(i, np.eye(4), 0) for i in reversed(sc)]
        while todo:
            i, M, deep = todo.pop(); nd = nodes[i]; M = M @ self.turn(nd)
            if str(nd.get("name")).startswith("3D skybox"): continue   # sixteen times as big as the map
            if "mesh" in nd: self.parts += [(p, M) for p in j["meshes"][nd["mesh"]]["primitives"] if p.get("mode", 4) == 4 and "POSITION" in p["attributes"]]
            if deep < 64: todo += [(k, M, deep + 1) for k in nd.get("children", [])]
        good = {}
        for p, _ in self.parts:
            if id(p) not in good: good[id(p)] = self.fine(p)
        self.parts = [x for x in self.parts if good[id(x[0])]]

    def fine(self, p):
        """a damaged part is left out, the rest of the picture stays"""
        try:
            n = len(self.acc(p["attributes"]["POSITION"])); t = self.tris(p)
            return len(t) > 0 and int(t.max()) < n and int(t.min()) >= 0 and all(len(self.acc(p["attributes"][k])) == n for k in ("NORMAL", "TEXCOORD_0") if k in p["attributes"]) and -2 < self.image(self.mats[p.get("material", -1)])[0] < len(self.j.get("images", []))
        except (KeyError, IndexError, ValueError, TypeError): return False

    @staticmethod
    def turn(nd):
        if "matrix" in nd: return np.array(nd["matrix"], float).reshape(4, 4).T
        M = np.eye(4); x, y, z, w = nd.get("rotation", (0, 0, 0, 1))
        M[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                              [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(nd.get("scale", (1, 1, 1)))
        M[:3, 3] = nd.get("translation", (0, 0, 0)); return M

    def acc(self, i):
        a = self.j["accessors"][i]; v = self.j["bufferViews"][a["bufferView"]]; t = np.dtype(DT[a["componentType"]]); c = NC[a["type"]]
        at = v.get("byteOffset", 0) + a.get("byteOffset", 0); s = v.get("byteStride") or t.itemsize * c
        if s == t.itemsize * c: x = np.frombuffer(self.bin, t, a["count"] * c, at).reshape(-1, c)
        else: x = np.ndarray((a["count"], c), t, self.bin, at, (s, t.itemsize))
        return x / np.float32(np.iinfo(t).max) if a.get("normalized") else x

    def tris(self, p):
        t = self.acc(p["indices"]).ravel().astype(np.intp) if "indices" in p else np.arange(self.j["accessors"][p["attributes"]["POSITION"]]["count"])
        return t[:len(t) // 3 * 3].reshape(-1, 3)

    def bounds(self):
        lo, hi = np.full(3, np.inf), np.full(3, -np.inf); seen = {}
        for p, M in self.parts:
            k = p["attributes"]["POSITION"]; q = seen.get(k)
            if q is None: q = seen[k] = self.acc(k)
            if not len(q): continue
            q = q @ M[:3, :3].T.astype(np.float32) + M[:3, 3].astype(np.float32); a, b = q.min(0), q.max(0)
            if not (np.isfinite(a).all() and np.isfinite(b).all()):
                q = q[np.isfinite(q).all(1)]
                if not len(q): continue
                a, b = q.min(0), q.max(0)
            lo, hi = np.minimum(lo, a), np.maximum(hi, b)
        if not (np.isfinite(lo).all() and (hi - lo).max() > 0): raise ValueError("nothing to draw")
        return lo, hi

    def image(self, m):
        """-> (number of the picture of a material or -1, cut out by its see-through points?)"""
        t = m.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        return (self.j["textures"][t["index"]].get("source", -1) if t and t.get("texCoord", 0) == 0 else -1), m.get("alphaMode", "OPAQUE") != "OPAQUE"

    def open(self, k):
        if self.pic[0] != k:
            self.pic = (k, None); im = self.j["images"][k[0]]
            if "bufferView" in im:
                v = self.j["bufferViews"][im["bufferView"]]; at = v.get("byteOffset", 0)
                try: a = unpng(self.bin[at:at + v["byteLength"]])
                except (zlib.error, struct.error, ValueError, UnboundLocalError): a = None
                if a is not None: self.pic = (k, Pic(a, k[1]))
        return self.pic[1]


def fragments(X, W, H, most=1 << 20):
    """X: triangles (n, 3, 3) in points of the picture, z 0..1 with 1 nearest -> pieces of (triangle, x, y, z) for every point whose middle is inside"""
    x, y = X[..., 0], X[..., 1]
    y0 = np.maximum(np.ceil(y.min(1) - .5), 0).astype(np.int32); y1 = np.minimum(np.floor(y.max(1) - .5), H - 1).astype(np.int32)
    ok = (y1 >= y0) & (np.ceil(x.min(1) - .5) <= np.floor(x.max(1) - .5)) & (x.max(1) > 0) & (x.min(1) < W)
    A = (x[:, 1] - x[:, 0]) * (y[:, 2] - y[:, 0]) - (x[:, 2] - x[:, 0]) * (y[:, 1] - y[:, 0])
    I = np.nonzero(ok & (np.abs(A) > 1e-9))[0]
    if not len(I): return
    X = X[I].astype(np.float64); x, y, z, A, y0 = X[..., 0], X[..., 1], X[..., 2], A[I].astype(np.float64), y0[I]; rows = y1[I] - y0 + 1; s = np.sign(A)
    ea = np.stack([(y[:, k] - y[:, (k + 1) % 3]) * s for k in range(3)]); eb = np.stack([(x[:, (k + 1) % 3] - x[:, k]) * s for k in range(3)])   # inside: ea x + eb y + ec >= 0
    ec = np.stack([-(ea[k] * x[:, k] + eb[k] * y[:, k]) for k in range(3)])
    dz1, dz2 = z[:, 1] - z[:, 0], z[:, 2] - z[:, 0]; ux, uy, vx, vy = x[:, 1] - x[:, 0], y[:, 1] - y[:, 0], x[:, 2] - x[:, 0], y[:, 2] - y[:, 0]
    zx, zy = (dz1 * vy - dz2 * uy) / A, (dz2 * ux - dz1 * vx) / A; z0 = z[:, 0] - zx * x[:, 0] - zy * y[:, 0]; zl, zh = z.min(1), z.max(1)
    end = np.cumsum(rows); a = 0
    while a < len(I):
        b = max(a + 1, int(np.searchsorted(end, (end[a - 1] if a else 0) + (most >> 1), "right"))); r = rows[a:b]; n = int(r.sum())
        T = np.repeat(np.arange(a, b), r); yy = np.arange(n) - np.repeat(np.cumsum(r) - r, r) + y0[T]; yc = yy + .5
        l, h = np.full(n, -.5), np.full(n, W + .5)
        for k in range(3):
            e = ea[k][T]; g = eb[k][T] * yc + ec[k][T]
            with np.errstate(divide="ignore", invalid="ignore"): q = -g / e
            l = np.where(e > 0, np.maximum(l, q), l); h = np.where(e < 0, np.minimum(h, q), np.where((e == 0) & (g < 0), -9, h))
        l = np.maximum(np.ceil(l - .5 - 1e-4), 0).astype(np.int64); m = np.minimum(np.floor(h - .5 + 1e-4), W - 1).astype(np.int64) - l + 1
        k = np.nonzero(m > 0)[0]; T, yy, l, m = T[k], yy[k], l[k], m[k]; e2 = np.cumsum(m); c = 0
        while c < len(T):
            d = max(c + 1, int(np.searchsorted(e2, (e2[c - 1] if c else 0) + most, "right"))); mm = m[c:d]; t = T[c:d]
            t2 = np.repeat(t, mm); xx = np.arange(int(mm.sum())) + np.repeat(l[c:d] - (np.cumsum(mm) - mm), mm); y2 = np.repeat(yy[c:d], mm)
            zz = np.repeat(z0[t] + zy[t] * (yy[c:d] + .5) + zx[t] * .5, mm) + np.repeat(zx[t], mm) * xx
            yield I[t2], xx, y2, np.clip(zz, np.repeat(zl[t], mm), np.repeat(zh[t], mm)); c = d
        a = b


class View:
    """R: rows right, down, towards the eye. A place p is drawn at (R p) * scale + off; depth lo..hi along the third row."""
    def __init__(self, glb, R, scale, off, near, W, H, cull=True):
        self.g, self.R, self.s, self.off, self.near, self.W, self.H, self.cull = glb, np.asarray(R, float), scale, off, near, W, H, cull
        self.first = []; n = 0
        for p, M in glb.parts:
            self.first.append(n); n += glb.j["accessors"][p["indices"] if "indices" in p else p["attributes"]["POSITION"]]["count"] // 3
        self.first = np.array(self.first + [n]); self.solid = np.zeros(W * H, np.uint64); self.glass = np.zeros(0, np.uint64)

    def place(self, i, only=None):
        """triangles of part i (or some of them) in points of the picture"""
        p, M = self.g.parts[i]; t = self.g.tris(p); t = t if only is None else t[only]
        A = self.R @ M[:3, :3]; b = self.R @ M[:3, 3]; k = np.array([self.s, self.s, 1 / (self.near[1] - self.near[0])])
        q = self.g.acc(p["attributes"]["POSITION"])[:, :3]; o = np.array([*self.off, -self.near[0] * k[2]])
        if only is None and len(q) < 3 * len(t): X = (q @ (A.T * k).astype(np.float32) + (b * k + o).astype(np.float32))[t]
        else: X = q[t] @ (A.T * k).astype(np.float32) + (b * k + o).astype(np.float32)
        return p, M, t, X

    def put(self, buf, X, ids, two, cut=None):
        """X into buf; cut: (picture, uv, smallest alpha) for surfaces with holes"""
        fr = (X[:, 1, 0] - X[:, 0, 0]) * (X[:, 2, 1] - X[:, 0, 1]) - (X[:, 2, 0] - X[:, 0, 0]) * (X[:, 1, 1] - X[:, 0, 1]) < 0   # y runs down: the front is the other way round
        fr |= two
        for T, x, y, z in fragments(X, self.W, self.H):
            at = y * self.W + x
            if cut:
                pic, uv, least = cut; w = bary(X, T, x, y); a = pic(np.einsum("nk,nkc->nc", w, uv[T]), lod(X, uv, pic)[T])[:, 3]
                ok = a > least(x, y, T) if callable(least) else a > least
                T, at, z = T[ok], at[ok], z[ok]
            key = ((np.clip(z, 0, 1) * 2147483000).astype(np.uint64) | (fr[T].astype(np.uint64) << np.uint64(31))) << ONE | (ids[T] + 1).astype(np.uint64)
            np.maximum.at(buf, at, key)

    def draw(self):
        g = self.g; wait, n, late = [], 0, []
        def flush():
            nonlocal wait, n
            if wait: self.put(self.solid, np.concatenate([w[0] for w in wait]), np.concatenate([w[1] for w in wait]), np.concatenate([w[2] for w in wait]))
            wait, n = [], 0
        for i, (p, M) in enumerate(g.parts):
            m = g.mats[p.get("material", -1)]; k = g.image(m); mode = m.get("alphaMode", "OPAQUE")
            if mode == "BLEND" or (mode == "MASK" and k[0] >= 0 and "TEXCOORD_0" in p["attributes"]): late.append((mode == "BLEND", k, i)); continue
            _, _, _, X = self.place(i); ok = self.seen(X); ids = np.nonzero(ok)[0]
            if not len(ids): continue
            wait.append((X[ids], ids + self.first[i], np.full(len(ids), bool(m.get("doubleSided")) or not self.cull))); n += len(ids)
            if n > 150000: flush()
        flush(); late.sort()
        if any(x[0] for x in late): self.glass = np.zeros(self.W * self.H, np.uint64)
        for blend, k, i in late:
            p, _, t, X = self.place(i); m = g.mats[p.get("material", -1)]; ids = np.nonzero(self.seen(X))[0]; X = X[ids]
            if not len(ids): continue
            pic = g.open(k) if k[0] >= 0 and "TEXCOORD_0" in p["attributes"] else None
            cut = (pic, g.acc(p["attributes"]["TEXCOORD_0"])[t[ids]].astype(np.float32), 16 if blend else holes) if pic else None
            self.put(self.glass if blend else self.solid, X, ids + self.first[i], np.full(len(ids), bool(m.get("doubleSided")) or blend or not self.cull), cut)
        if len(self.glass): self.glass[self.glass < self.solid] = 0
        return self

    def seen(self, X):
        """could it cover the middle of a point of the picture? (most triangles of a big map are smaller than one)"""
        lo, hi = X[..., :2].min(1), X[..., :2].max(1)
        with np.errstate(invalid="ignore"): return (np.ceil(lo - .5) <= np.floor(hi - .5)).all(1) & (hi > 0).all(1) & (lo[:, 0] < self.W) & (lo[:, 1] < self.H) & np.isfinite(X).all((1, 2))

    def depth(self, buf=None):
        """how near every point is, in metres along the view, and which have anything"""
        b = self.solid if buf is None else buf
        z = ((b >> ONE) & np.uint64(0x7FFFFFFF)).astype(np.float32) / 2147483000 * (self.near[1] - self.near[0]) + self.near[0]
        return z, b != 0

    def colours(self, buf):
        """-> colour (n, 4) 0..1, normal in the view (n, 3) for the points of buf that have something, own light (n), seen from behind (n)"""
        at = np.nonzero(buf)[0]; ids = (buf[at] & np.uint64(0xFFFFFFFF)).astype(np.int64) - 1; part = np.searchsorted(self.first, ids, "right") - 1
        g = self.g; C = np.ones((len(at), 4), np.float32); N = np.zeros((len(at), 3), np.float32); glow = np.zeros(len(at), np.float32)
        o = np.argsort(part, kind="stable"); u, s = np.unique(part[o], return_index=True); e = np.append(s[1:], len(o)); most = 1 << 18
        if len(o) and (e - s).max() > most:   # a floor over the whole picture: in pieces
            c = [(k, a, min(a + most, e[k])) for k in range(len(u)) for a in range(s[k], e[k], most)]; u, s, e = u[[x[0] for x in c]], [x[1] for x in c], [x[2] for x in c]
        for q in sorted(range(len(u)), key=lambda q: g.image(g.mats[g.parts[u[q]][0].get("material", -1)])):
            i = u[q]; J = o[s[q]:e[q]]; T, back = np.unique(ids[J] - self.first[i], return_inverse=True)
            p, M, t, X = self.place(i, T); m = g.mats[p.get("material", -1)]; k = g.image(m); y, x = np.divmod(at[J], self.W); w = bary(X, back, x, y)
            pb = m.get("pbrMetallicRoughness", {}); f = np.maximum(pb.get("baseColorFactor", (1, 1, 1, 1)), 0) ** np.array((1 / 2.2,) * 3 + (1,)); c = np.tile(f.astype(np.float32), (len(J), 1))
            if k[0] >= 0 and "TEXCOORD_0" in p["attributes"]:
                pic = g.open(k)
                if pic: uv = g.acc(p["attributes"]["TEXCOORD_0"])[t].astype(np.float32); v = pic(np.einsum("nk,nkc->nc", w, uv[back]), lod(X, uv, pic)[back]); c[:, :v.shape[1]] *= v / np.float32(255)
                else: c[:, :3] *= .5
            C[J] = c; R = self.R @ M[:3, :3]
            if "NORMAL" in p["attributes"]: v = np.einsum("nk,nkc->nc", w, g.acc(p["attributes"]["NORMAL"])[t][back].astype(np.float32)) @ R.T.astype(np.float32)
            else: D = X / np.array([self.s, self.s, 1 / (self.near[1] - self.near[0])], np.float32); v = -np.cross(D[:, 1] - D[:, 0], D[:, 2] - D[:, 0])[back]
            N[J] = v; ef = m.get("emissiveFactor"); glow[J] = max(ef) if ef else 0
        N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9); behind = (buf[at] >> np.uint64(63)) == 0
        N[N[:, 2] < 0] *= -1; return at, C, N, glow, behind


def bary(X, T, x, y):
    q = X[T].astype(np.float64); px, py = x + .5 - q[:, 2, 0], y + .5 - q[:, 2, 1]
    a, b, c, d = q[:, 0, 0] - q[:, 2, 0], q[:, 1, 0] - q[:, 2, 0], q[:, 0, 1] - q[:, 2, 1], q[:, 1, 1] - q[:, 2, 1]; e = a * d - b * c; e = np.where(np.abs(e) < 1e-12, 1e-12, e)
    u, v = np.clip((px * d - b * py) / e, 0, 1), np.clip((a * py - px * c) / e, 0, 1); return np.stack([u, v, np.maximum(1 - u - v, 0)], 1).astype(np.float32)


def lod(X, uv, pic):
    """how many times a triangle's texture must be halved to fit the points of the picture"""
    ar = lambda q: np.abs((q[:, 1, 0] - q[:, 0, 0]) * (q[:, 2, 1] - q[:, 0, 1]) - (q[:, 2, 0] - q[:, 0, 0]) * (q[:, 1, 1] - q[:, 0, 1]))
    return .5 * np.log2(np.maximum(ar(uv) * pic.area, 1e-9) / np.maximum(ar(X), 1e-6))


def holes(x, y, T):
    """leaves and fences smaller than a point: a share of the points as big as the share that is there (the same ones each time)"""
    return 50 + ((x * 73856093 ^ y * 19349663 ^ T * 83492791) >> 4) % 140


def moved(a, dx, dy, fill):
    """b[y, x] = a[y + dy, x + dx]"""
    h, w = a.shape; b = np.full_like(a, fill)
    if abs(dx) < w and abs(dy) < h: b[max(-dy, 0):h - max(dy, 0), max(-dx, 0):w - max(dx, 0)] = a[max(dy, 0):h + min(dy, 0), max(dx, 0):w + min(dx, 0)]
    return b


def hollow(z, r, cap):
    """0..1: how much of the sky round a point is hidden by what stands beside it. z: height in points, r: how far to look"""
    s = np.zeros_like(z); n = 0
    for k, q in enumerate((r / 6, r / 2.4, r)):
        for i in range(8):
            a = (i + k * .33) * math.pi / 4; dx, dy = round(math.cos(a) * q), round(math.sin(a) * q)
            if dx or dy: s += np.clip((moved(z, dx, dy, -1e9) - z) / (1.5 * q), 0, cap); n += 1
    return s / max(n, 1)


def shadow(z, to, slope, tall):
    """0..1: how much of the sun is hidden. z: height in points, to: towards the sun in the picture, slope: its height per point of way, tall: things count as this high at most"""
    s = np.zeros_like(z); far = tall / slope; d = 1.0
    while d < far:
        o = np.minimum(moved(z, round(to[0] * d), round(to[1] * d), -1e9) - z, tall); np.maximum(s, np.clip((o - d * slope) / (.35 * d + .5), 0, 1), out=s); d += max(1, d * .06)
    return s


def smooth(a, n=1):
    for _ in range(n):
        p = np.pad(a, 1, mode="edge"); a = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:] + 2 * a) / 6
    return a


def shrink(a, h, w):
    """the plain average of what each point of the smaller picture covers"""
    for ax, n in ((0, h), (1, w)):
        m = a.shape[ax]
        if m == n: continue
        if m % n == 0: a = a.reshape(a.shape[:ax] + (n, m // n) + a.shape[ax + 1:]).mean(ax + 1); continue
        s = np.concatenate([np.zeros_like(a.take([0], ax), np.float64), np.cumsum(a, ax, dtype=np.float64)], ax); e = np.arange(n + 1) * (m / n); i = np.minimum(e.astype(int), m - 1)
        f = (e - i).reshape((-1, 1, 1) if ax == 0 else (1, -1, 1)); v = s.take(i, ax) * (1 - f) + s.take(i + 1, ax) * f; a = (np.diff(v, axis=ax) * (n / m)).astype(np.float32)
    return a


def over(V, C, lit, glass=None):
    """the see-through layer on top of the solid one, with the light of its own place"""
    if len(V.glass):
        at, c, n, glow, _ = V.colours(V.glass); a = np.clip(c[:, 3:], 0, .92); C[at] = C[at] * (1 - a) + c[:, :3] * np.maximum(lit.ravel()[at] ** .5, glow)[:, None] * a
    return C


def top(path):
    """-> the map from above (h, w, 3), Source north up"""
    g = Glb(path); lo, hi = g.bounds(); wide, high = np.float32(hi[2]) - np.float32(lo[2]), np.float32(hi[0]) - np.float32(lo[0])   # the file: x = Source north, y = up, z = Source east
    ppm = min(8.0, 2048.0 / max(wide, high)); W, H = max(16, int(wide * ppm)), max(16, int(high * ppm)); ppm = float(ppm)
    ss = max(1, min(3, int(2048 / max(W, H)))); s = ppm * ss; w, h = W * ss, H * ss
    V = View(g, [[0, 0, 1], [-1, 0, 0], [0, 1, 0]], s, (w / 2 - (lo[2] + hi[2]) / 2 * s, h / 2 + (lo[0] + hi[0]) / 2 * s), (float(lo[1]) - .01, float(hi[1]) + .01), w, h).draw()
    z, there = V.depth(); z = (z * s).reshape(h, w); z[~there.reshape(h, w)] = -1e9
    q = 2 if max(w, h) > 1100 else 1; zs = z[:h // q * q, :w // q * q].reshape(h // q, q, w // q, q).max((1, 3)) / q; size = max(zs.shape)   # the shade is soft: half the size is enough
    to = np.array([.6, -.8]); slope = 1.15; tall = max(4 * s / q, size * .012)   # sun: from the upper left of the turned picture
    sh = smooth(shadow(zs, to, slope, tall)); ao = smooth(hollow(zs, max(1.5 * s / q, size * .008), 1), 2)
    full = lambda a: np.pad(np.repeat(np.repeat(a, q, 0), q, 1), ((0, h - a.shape[0] * q), (0, w - a.shape[1] * q)), mode="edge")
    sh, ao = full(sh), full(ao); at, c, n, glow, behind = V.colours(V.solid); L = np.array([to[0], to[1], slope]); L /= np.linalg.norm(L)
    lit = np.ones(w * h, np.float32); a = ao.ravel()[at]
    lit[at] = np.maximum((.5 * (1 - .75 * a) + .68 * np.maximum(n @ L, 0) * (1 - .72 * sh.ravel()[at])) * np.where(behind, .6, 1), glow)
    C = np.zeros((w * h, 3), np.float32); C[at] = c[:, :3] * lit[at][:, None]; there[at[c[:, :3].max(1) < .015]] = False   # black boxes behind the scenes: like nothing
    C = over(V, C, lit); there = there | (V.glass != 0) if len(V.glass) else there; C *= gain(C[there], .42, 2.1); C = np.where(C > .7, .7 + .3 * np.tanh((C - .7) / .3), C); C[~there] = np.array(BACK) / 255
    return shrink(C.reshape(h, w, 3), H, W), "%.1f x %.1f m, %.2f points per metre, %d triangles" % (wide, high, ppm, V.first[-1])


def small(a, side=256):
    """GTA's north up (the first picture has Source's), the longer side 256 at most"""
    a = np.rot90(a, 1); h, w = a.shape[:2]; s = side / max(w, h)
    return a if s >= 1 else shrink(a, max(1, round(h * s)), max(1, round(w * s)))


def prop(path, side=128):
    """-> a prop from the front right, a bit from above, RGBA, on nothing"""
    g = Glb(path); ss = 4; S = side * ss; yaw, pitch = .7, .35
    eye = np.array([math.sin(yaw) * math.cos(pitch), math.sin(pitch), math.cos(yaw) * math.cos(pitch)]); right = np.cross([0, 1, 0], eye); right /= np.linalg.norm(right); up = np.cross(eye, right)
    sun = np.array([-.25, .85, .6]); sun = (right * -.55 + up * .75 + eye * .6); sun /= np.linalg.norm(sun)

    def view(R, S, fill):
        lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
        for p, M in g.parts:
            t = g.tris(p)
            if len(t): q = (g.acc(p["attributes"]["POSITION"])[np.unique(t)] @ M[:3, :3].T + M[:3, 3]) @ np.asarray(R).T; lo, hi = np.minimum(lo, q.min(0)), np.maximum(hi, q.max(0))
        if not (np.isfinite(lo).all() and np.isfinite(hi).all() and (hi - lo).max() > 0): raise ValueError("nothing to draw")
        s = S * fill / max(hi[0] - lo[0], hi[1] - lo[1]); d = (hi[2] - lo[2]) * .01 + 1e-4
        return View(g, R, s, (S / 2 - (lo[0] + hi[0]) / 2 * s, S / 2 - (lo[1] + hi[1]) / 2 * s), (float(lo[2] - d), float(hi[2] + d)), S, S, cull=False).draw()
    V = view([right, -up, eye], S, .94); at, c, n, glow, _ = V.colours(V.solid); z, there = V.depth()
    r = np.cross([0, 1, 0], sun); r /= np.linalg.norm(r); Q = view([r, -np.cross(sun, r), sun], S, .98); qz, _ = Q.depth()   # what the sun sees
    y, x = np.divmod(at, S); P = np.stack([(x + .5 - V.off[0]) / V.s, (y + .5 - V.off[1]) / V.s, z[at]], 1) @ V.R; q = P @ Q.R.T; far = Q.near[1] - Q.near[0]
    sh = np.zeros(len(at), np.float32); px, py = q[:, 0] * Q.s + Q.off[0], q[:, 1] * Q.s + Q.off[1]; slack = 3.5 / Q.s + .004 * far
    for i in range(16):
        a, d = i * 2.4, 1.6 * math.sqrt(i + .5); u, v = np.clip(px + math.cos(a) * d, 0, S - 1).astype(int), np.clip(py + math.sin(a) * d, 0, S - 1).astype(int); sh += qz[v * S + u] > q[:, 2] + slack * (1 + d / 4)
    zz = (z * V.s).reshape(S, S); zz[~there.reshape(S, S)] = -1e9; ao = smooth(hollow(zz, S * .05, 1), 2).ravel()[at]; f = np.maximum(n @ (V.R @ sun), 0)
    lit = np.ones(S * S, np.float32); lit[at] = np.maximum((.5 + .14 * np.maximum(-n[:, 1], 0)) * (1 - .7 * ao) + .68 * f * (1 - .8 * sh / 16), glow)
    C = np.zeros((S * S, 3), np.float32); C[at] = c[:, :3] * lit[at][:, None]; A = there.astype(np.float32)
    if len(V.glass):
        i, k, _, _, _ = V.colours(V.glass); a = np.clip(k[:, 3], .15, .92); o = a + A[i] * (1 - a); C[i] = (k[:, :3] * a[:, None] + C[i] * (A[i] * (1 - a))[:, None]) / o[:, None]; A[i] = o
    C *= gain(C[A > 0], .4, 1.9)   # dark things stay readable on the menu's dark ground
    C = np.where(C > .7, .7 + .3 * np.tanh((C - .7) / .3), C); a = shrink(np.concatenate([C * A[:, None], A[:, None]], 1).reshape(S, S, 4), side, side)
    a[..., :3] /= np.maximum(a[..., 3:], 1e-4); return byte(a)


def gain(c, want, most):
    """how much brighter a dark picture may get; its light places stay below white"""
    if not len(c): return 1
    b = c @ np.array([.3, .59, .11], np.float32); m, l = np.percentile(b, (65, 95)); return min(max(min(want / max(m, .01), .85 / max(l, .01)), 1), most)


def byte(a): return (np.clip(a, 0, 1) * 255 + .5).astype(np.uint8)


def write(path, b):
    t = "%s.%d.tmp" % (path, os.getpid())
    try:
        with open(t, "wb") as f: f.write(b)
        os.replace(t, path)
    finally:
        if os.path.exists(t): os.remove(t)


def map_pictures(folder, glb=None):
    a, line = top(os.path.join(folder, os.path.basename(glb or os.path.basename(folder) + "_full.glb")))
    write(os.path.join(folder, "preview_256.png"), png(byte(small(a)))); write(os.path.join(folder, "preview_topdown.png"), png(byte(a), 3)); return a.shape[1], a.shape[0], line


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["map"] and len(a) in (2, 3):
        d = os.path.abspath(a[1]); root = os.environ.get("RYKERS_MAPS_OUT") or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "mount", "out"); n = lambda p: os.path.normcase(os.path.realpath(p))
        if not n(d).startswith(n(root) + os.sep): sys.exit("refusing to write outside %s (got %s)" % (root, d))
        print("PREVIEW", *map_pictures(d, *a[2:]))
    elif a[:1] == ["prop"] and len(a) in (3, 4): write(a[2], png(prop(a[1], int(a[3]) if len(a) > 3 else 128)))
    else: sys.exit(__doc__)
