"""How much sky reaches a place: a voxel grid of a finished mesh, and the map's own lightmaps on top of it.
The game lights a mounted map as if it stood in the open; the runner turns the light from all round down by this shade (the sun and
lamps are left alone). Works without any baked light, so a map with none is not evenly bright inside."""
import numpy as np
from hl2mount.vtf import pool

FLOOR = 0.04      # never quite black
SPILL = 0.80      # light handed on from one free cell to the next (a room by a door)
LAMPLIT = 0.30    # the most a lamp-lit place without sky gives back


class Grid:
    """Solid cells from triangles (glTF metres, y up); `open` = share of the sky a free cell sees, plus what spills in."""

    def __init__(self, tris, cells=24e6, least=0.25, spill=24):
        tris = np.asarray(tris, np.float64).reshape(-1, 3, 3)
        tris = tris[np.isfinite(tris).all((1, 2))]
        if not len(tris):
            raise ValueError("no triangles")
        lo, hi = tris.min((0, 1)), tris.max((0, 1))
        self.h = max(least, float(np.prod(hi - lo + 2) / cells) ** (1 / 3))
        self.lo = lo - 2 * self.h
        self.n = np.maximum(np.ceil((hi - self.lo) / self.h).astype(int) + 3, 4)
        self.solid = np.zeros(self.n, bool)
        self._fill(tris)
        self.open = self._sky(spill)

    def _fill(self, t):
        e = np.maximum(np.linalg.norm(t[:, 1] - t[:, 0], axis=1), np.maximum(np.linalg.norm(t[:, 2] - t[:, 0], axis=1), np.linalg.norm(t[:, 2] - t[:, 1], axis=1)))
        k = np.clip(np.ceil(e / (self.h * 0.6)).astype(int), 1, 4096)
        for step in np.unique(k):
            i, j = np.meshgrid(np.arange(step + 1), np.arange(step + 1), indexing="ij")
            m = i + j <= step; u, v = i[m] / step, j[m] / step
            sel = t[k == step]; room = max(1, 2_000_000 // len(u))
            for a in range(0, len(sel), room):
                s = sel[a:a + room]
                p = s[:, None, 0] + u[None, :, None] * (s[:, 1] - s[:, 0])[:, None] + v[None, :, None] * (s[:, 2] - s[:, 0])[:, None]
                c = ((p.reshape(-1, 3) - self.lo) / self.h).astype(int)
                self.solid[c[:, 0], c[:, 1], c[:, 2]] = True

    @staticmethod
    def _shift(a, dx, dz):
        """a moved by whole cells; what comes in from outside is open sky."""
        out = np.ones_like(a); w, d = a.shape
        out[max(dx, 0):w + min(dx, 0), max(dz, 0):d + min(dz, 0)] = a[max(-dx, 0):w + min(-dx, 0), max(-dz, 0):d + min(-dz, 0)]
        return out

    def _sky(self, spill):
        rays = [(0, 0, 1.0)] + [(np.cos(a) * r, np.sin(a) * r, w) for r, w, k in ((0.58, .87, 6), (1.7, .5, 8)) for a in np.arange(k) * 2 * np.pi / k]
        total = np.zeros(self.n, np.float32); weight = sum(r[2] for r in rays)
        for dx, dz, w in rays:
            seen = np.ones((self.n[0], self.n[2]), bool); at = [0.0, 0.0]
            for y in range(self.n[1] - 1, -1, -1):
                if y < self.n[1] - 1:
                    # move by the whole cells passed since the last layer, a cell at a time so thin walls stop the ray
                    at[0] += dx; at[1] += dz
                    while round(at[0]) or round(at[1]):
                        sx, sz = int(np.sign(round(at[0]))), int(np.sign(round(at[1])))
                        seen = self._shift(seen, sx, sz) & ~self.solid[:, y]; at[0] -= sx; at[1] -= sz
                seen = seen & ~self.solid[:, y]
                total[:, y] += seen * np.float32(w)
        o = total / np.float32(weight)
        # a few layers at a time (they stay in the processor's own memory), by as many threads as the step has
        n = self.n[0]; parts = [(a, min(a + 6, n)) for a in range(0, n, 6)]; s, m = np.empty_like(o), np.empty_like(o); most = np.float32(SPILL)
        p = pool(); each = lambda f: list(p.map(f, parts)) if p else [f(x) for x in parts]
        for _ in range(spill):
            each(lambda x: np.multiply(o[x[0]:x[1]], most, out=s[x[0]:x[1]]) is None)

            def spread(x):
                a, b = x; r, t, u = m[a:b], s[a:b], o[a:b]; r[...] = u; c, d = max(a, 1), min(b, n - 1)
                np.maximum(m[c:b], s[c - 1:b - 1], out=m[c:b]); np.maximum(m[a:d], s[a + 1:d + 1], out=m[a:d])
                np.maximum(r[:, 1:], t[:, :-1], out=r[:, 1:]); np.maximum(r[:, :-1], t[:, 1:], out=r[:, :-1])
                np.maximum(r[:, :, 1:], t[:, :, :-1], out=r[:, :, 1:]); np.maximum(r[:, :, :-1], t[:, :, 1:], out=r[:, :, :-1])
                r[self.solid[a:b]] = 0
                return np.abs(r - u).max()
            if max(each(spread)) < 0.004:
                break
            o, m = m, o
        return o

    def at(self, p, n):
        """The openness just off a surface: points and normals (k, 3) -> (k,), free cells only, smoothed between cells."""
        p, n = np.asarray(p, np.float64), np.asarray(n, np.float64)
        best = np.zeros(len(p)); got = np.zeros(len(p))
        for off in (1.0, 1.8):
            q = (p + n * self.h * off - self.lo) / self.h - 0.5
            c = np.floor(q).astype(int); f = q - c
            val = np.zeros(len(p)); w = np.zeros(len(p))
            for k in range(8):
                d = np.array([k & 1, k >> 1 & 1, k >> 2]); i = np.clip(c + d, 0, self.n - 1)
                ww = np.prod(np.where(d, f, 1 - f), 1) * ~self.solid[i[:, 0], i[:, 1], i[:, 2]]
                val += ww * self.open[i[:, 0], i[:, 1], i[:, 2]]; w += ww
            use = (got < 0.25) & (w > got)
            best[use] = val[use] / w[use]; got = np.maximum(got, w)
        return np.where(got > 1e-3, best, 0.0)


def cross(a, b):
    """np.cross of two single directions, without its long way round."""
    (x, y, z), (u, v, w) = a.tolist(), b.tolist()
    return np.array([y * w - z * v, z * u - x * w, x * v - y * u])


def edges(face, n, d):
    """inset()'s part that only the face says: per edge (a corner on it, the way in, how far)."""
    face = np.asarray(face, np.float64); n = np.asarray(n, np.float64); mid = face.mean(0); out = []
    for a, b in zip(face, np.roll(face, -1, 0)):
        w = cross(n, b - a); l = np.linalg.norm(w)
        if l < 1e-9: continue
        w = w / l * (np.sign((mid - a) @ w) or 1.0); wide = float(((face - a) @ w).max())
        out.append((a, w, min(d, wide / 2)))
    return out


def inset(q, face, n, d, known=None):
    """Points on a flat convex face moved at least d inside its edges (half its width where it is narrower), so the cells asked
    for lie on the face's own side of the walls it meets."""
    q = np.array(q, np.float64); known = edges(face, n, d) if known is None else known
    for _ in range(3):
        for a, w, far in known:
            q += np.maximum(far - (q - a) @ w, 0)[:, None] * w
    return q


def combine(open_, baked=None, ref=1.0):
    """The shade 0..1 from the openness and, where there is one, the lightmap's brightness against `ref` (the map's own sky light)."""
    o = np.clip(np.asarray(open_, np.float64) * 1.6, 0, 1) ** 0.8
    if baked is None:
        return np.maximum(o, FLOOR)
    b = np.clip(np.asarray(baked, np.float64) / max(ref, 1e-6), 0, 4)
    return np.clip(np.maximum(o * (0.35 + 0.65 * np.minimum(b, 1) ** 0.5), LAMPLIT * (1 - np.exp(-b))), FLOOR, 1)


class Atlas:
    """Lightmap pages side by side in one picture, each with an edge of one texel of its own around it."""

    def __init__(self, side=4096):
        self.most, self.charts = side, []

    def add(self, img):
        self.charts.append(np.asarray(img, np.float32)); return len(self.charts) - 1

    @staticmethod
    def half(a):
        """Half the luxels; the corners stay on the corners."""
        for ax in (0, 1):
            n = a.shape[ax]
            if n > 2:
                m = max(2, (n + 1) // 2); x = np.linspace(0, n - 1, m); i = np.minimum(x.astype(int), n - 2); f = (x - i).astype(np.float32)
                f = f[:, None] if ax == 0 else f[None]
                a = np.take(a, i, ax) * (1 - f) + np.take(a, i + 1, ax) * f
        return a

    def pack(self):
        """(picture uint8, [(x, y, w, h)]): place (s, t) in 0..1 of a chart is texel centre x + s * (w - 1), y + t * (h - 1)."""
        ch = self.charts
        while True:
            area = sum((c.shape[0] + 2) * (c.shape[1] + 2) for c in ch); side = 64
            while side * side < area * 1.08: side *= 2
            for s in (side, side * 2):
                if s > self.most: break
                out, places = np.full((s, s), 255, np.uint8), [None] * len(ch); x = y = tall = 0
                for i in sorted(range(len(ch)), key=lambda i: -ch[i].shape[0]):
                    h, w = ch[i].shape
                    if x + w + 2 > s: x, y, tall = 0, y + tall, 0
                    if y + h + 2 > s or w + 2 > s: break
                    out[y:y + h + 2, x:x + w + 2] = np.pad(np.clip(np.round(ch[i] * 255), 0, 255).astype(np.uint8), 1, "edge")
                    places[i] = (x + 1, y + 1, w, h); x += w + 2; tall = max(tall, h + 2)
                else:
                    return out, places
            smaller = [self.half(c) for c in ch]
            if sum(c.size for c in smaller) == sum(c.size for c in ch): raise ValueError("too many faces for one picture")
            ch = smaller
