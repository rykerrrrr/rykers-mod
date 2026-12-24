"""<map>.nav.json (LIVING-MAPS.md 7.1): walk points and links, from the best thing there is: the map's .nav, its .ain, its info_node points, else its floor."""
import struct
import numpy as np
from bspmount_ws import parts
from bspmount_ws.nums import floats

INCH, MOST = 0.0254, 20000
WALK, JUMP, CLIMB, DROP = 0, 1, 2, 3


class In:
    def __init__(self, d):
        self.d, self.p = d, 0

    def u(self, f):
        v = struct.unpack_from("<" + f, self.d, self.p); self.p += struct.calcsize("<" + f)
        return v[0] if len(v) == 1 else v

    def skip(self, n):
        if n < 0 or self.p + n > len(self.d):
            raise ValueError("ends too early")
        self.p += n


def P(x, y, z):
    return [-y * INCH, x * INCH, z * INCH]


def kind(dz):
    return JUMP if dz > 0.46 else DROP if dz < -0.46 else WALK


def from_nav(d):
    f = In(d)
    if f.u("I") != 0xFEEDFACE:
        raise ValueError("not a .nav file")
    v = f.u("I")
    if not 9 <= v <= 16:
        raise ValueError(".nav version %d" % v)
    if v >= 10: f.skip(4)
    f.skip(4)
    if v >= 14: f.skip(1)
    for _ in range(f.u("H")): f.skip(f.u("H"))
    if v >= 12: f.skip(1)
    A, L = {}, []
    for _ in range(f.u("I")):
        i = f.u("I"); f.skip(4 if v >= 13 else 2)
        q, s, ne, sw = f.u("3f"), f.u("3f"), f.u("f"), f.u("f")
        A[i] = (q, s, ne, sw)
        for _k in range(4):
            for _c in range(f.u("I")): L.append((i, f.u("I")))
        f.skip(17 * f.u("B"))
        if v < 15: f.skip(14 * f.u("B"))
        for _c in range(f.u("I")): f.skip(10); f.skip(5 * f.u("B"))
        f.skip(2)
        for _k in range(2): f.skip(4 * f.u("I"))
        f.skip(8)
        if v >= 11: f.skip(16)
        if v >= 16: f.skip(5 * f.u("I")); f.skip(4)

    def z(a, x, y):
        q, s, ne, sw = a
        u = (x - q[0]) / ((s[0] - q[0]) or 1); w = (y - q[1]) / ((s[1] - q[1]) or 1)
        return (q[2] * (1 - u) + ne * u) * (1 - w) + (sw * (1 - u) + s[2] * u) * w
    pts, at, links = [], {}, []
    for i, a in A.items():
        q, s = a[0], a[1]; x, y = (q[0] + s[0]) / 2, (q[1] + s[1]) / 2
        at[i] = len(pts); pts.append(P(x, y, z(a, x, y)) + [min(abs(s[0] - q[0]), abs(s[1] - q[1])) * INCH])
    both, done = set(L), set()
    for a, b in L:   # a point on the shared edge, so a path goes through the opening and not over the corner
        if a not in A or b not in A or a == b or (a, b) in done:
            continue
        two = (b, a) in both; done.add((a, b))
        if two: done.add((b, a))
        (q, s), (t, w) = A[a][:2], A[b][:2]
        x = (max(min(q[0], s[0]), min(t[0], w[0])) + min(max(q[0], s[0]), max(t[0], w[0]))) / 2
        y = (max(min(q[1], s[1]), min(t[1], w[1])) + min(max(q[1], s[1]), max(t[1], w[1]))) / 2
        za, zb = z(A[a], x, y), z(A[b], x, y); k = kind((zb - za) * INCH)
        wide = max(min(max(q[0], s[0]), max(t[0], w[0])) - max(min(q[0], s[0]), min(t[0], w[0])), min(max(q[1], s[1]), max(t[1], w[1])) - max(min(q[1], s[1]), min(t[1], w[1])))
        e = len(pts); pts.append(P(x, y, za) + [max(0.0, wide) * INCH]); links.append((at[a], e, WALK))
        links.append((e, at[b], k if two and k == WALK else (k if k != WALK else DROP)))
    return pts, links


def from_ain(d):
    f = In(d); v = f.u("i")
    if v not in (37, 38):
        raise ValueError(".ain version %d" % v)
    f.skip(4 if v == 37 else 8); n = f.u("i"); base = f.p   # 38: Black Mesa's, one more number in the head and more hulls
    if not 0 < n <= 8192:
        raise ValueError(".ain node count")
    # a node: place, yaw, a height per hull, type, info, zone; a link: two nodes and a move byte per hull; then the nodes' editor ids.
    # Hulls and the info's size differ between games: the layout that uses up the file exactly is the right one
    for h, info in ((10, 2), (15, 2), (10, 4), (15, 4)):
        size, ls = 16 + 4 * h + 3 + info, 4 + h
        g = In(d); g.p = base + n * size
        if g.p + 4 > len(d):
            continue
        m = g.u("i")
        if not 0 <= m <= 400000 or g.p + m * ls + 4 * n != len(d):
            continue
        L = [struct.unpack_from("<HH%dB" % h, d, g.p + ls * k) for k in range(m)]
        if any(a >= n or b >= n for a, b, *_ in L):
            continue
        nodes = [struct.unpack_from("<%df" % (4 + h), d, base + k * size) for k in range(n)]
        pts = [P(x[0], x[1], x[2] + (x[4] if abs(x[4]) < 256 else 0)) + [0.8] for x in nodes]
        if not all(np.isfinite(p).all() for p in map(np.array, pts)):
            break
        links = []
        for a, b, *mv in L:
            t = 0
            for x in mv: t |= x
            if t:
                links.append((a, b, WALK if t & 1 else JUMP if t & 2 else CLIMB if t & 8 else WALK))
        return pts, links
    raise ValueError(".ain layout not known")


class Ground:
    """Up-facing floor triangles in 2 m squares: the heights under a place, and whether a straight walk between two points stays on them."""

    def __init__(self, V, T, fl):
        self.A = V[T[:, :3]]; n = np.cross(self.A[:, 1] - self.A[:, 0], self.A[:, 2] - self.A[:, 0]); ln = np.maximum(np.linalg.norm(n, axis=1), 1e-12)
        self.up = n[:, 2] / ln > 0.7
        self.cell = {}
        lo, hi = np.floor(self.A[:, :, :2].min(1) / 2).astype(int), np.floor(self.A[:, :, :2].max(1) / 2).astype(int)
        for i in np.nonzero(np.abs(n[:, 2]) / ln > 0.05)[0]:
            for x in range(lo[i, 0], hi[i, 0] + 1):
                for y in range(lo[i, 1], hi[i, 1] + 1):
                    self.cell.setdefault((x, y), []).append(i)
        self.memo = {}

    def hits(self, x, y):
        """[(z, may stand here)] low to high"""
        k = (round(x, 2), round(y, 2))
        if k not in self.memo:
            I = np.array(self.cell.get((int(np.floor(x / 2)), int(np.floor(y / 2))), []), int); out = []
            if len(I):
                A = self.A[I]; a, b, c = A[:, 0], A[:, 1], A[:, 2]
                d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1]); ok = np.abs(d) > 1e-9; dd = np.where(ok, d, 1)
                u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / dd; v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / dd
                m = ok & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6); z = u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2]
                out = sorted((float(p), bool(q)) for p, q in zip(z[m], self.up[I][m]))
            self.memo[k] = out
        return self.memo[k]

    def stand(self, x, y):
        h = self.hits(x, y)
        return [z for i, (z, up) in enumerate(h) if up and not any(z + 0.05 < q < z + 1.9 for q, _ in h[i + 1:])]

    def line(self, a, b):
        """Can you walk straight from a to b (steps of at most 0.45 m, every 0.4 m)?"""
        n = max(1, int(np.ceil(np.hypot(b[0] - a[0], b[1] - a[1]) / 0.4))); z = a[2]
        for k in range(1, n + 1):
            t = k / n; near = [q for q in self.stand(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t) if abs(q - z) <= 0.45]
            if not near:
                return False
            z = min(near, key=lambda q: abs(q - z))
        return abs(z - b[2]) <= 0.6


def from_nodes(ents, g):
    pts = []
    for e in ents:
        if e.get("classname", "").lower() in ("info_node", "info_node_hint"):
            x, y, z = P(*floats(e.get("origin")))
            h = [q for q in g.stand(x, y) if -3 < q - z < 0.6]
            if h:
                pts.append([x, y, max(h), 0.8])
    links = []
    A = np.array(pts, float).reshape(-1, 4)
    for i in range(len(A)):
        d = np.linalg.norm(A[:, :3] - A[i, :3], axis=1)
        for j in np.argsort(d)[1:9]:
            if j > i and d[j] < 15 and g.line(A[i], A[j]):
                links.append((i, int(j), WALK))
    return pts, links


def from_floor(g, starts, step=1.0):
    """A grid flooded from the places people start at, thinned to MOST points."""
    pts, at, links = [], {}, []
    key = lambda x, y, z: (round(x / step), round(y / step), round(z / 0.5))
    todo = []

    def add(x, y, z):
        k = key(x, y, z)
        for q in (k, (k[0], k[1], k[2] - 1), (k[0], k[1], k[2] + 1)):
            if q in at and abs(pts[at[q]][2] - z) < 0.4:
                return at[q], False
        at[k] = len(pts); pts.append([x, y, z, step]); return at[k], True
    for s in starts:
        x, y = round(s[0] / step) * step, round(s[1] / step) * step
        h = [z for z in g.stand(x, y) if -3 < z - s[2] < 1]
        if h:
            i, new = add(x, y, max(h))
            if new: todo.append(i)
    while todo and len(pts) < MOST:
        i = todo.pop(0); a = pts[i]
        for dx, dy in ((step, 0), (0, step), (-step, 0), (0, -step)):
            for z in g.stand(a[0] + dx, a[1] + dy):
                b = [a[0] + dx, a[1] + dy, z]
                if abs(z - a[2]) < 1.2 and g.line(a, b):
                    j, new = add(*b)
                    if new: todo.append(j)
                    if new or j > i: links.append((i, j, WALK))
    return pts, links


def build(name, ents, read, floor, starts):
    """read(path) -> bytes or None (the map's search path); floor: (verts, tris, flags) in the drawn map's frame or None"""
    why = []
    for p, f, w in (("maps/%s.nav" % name, from_nav, "nav"), ("maps/graphs/%s.ain" % name, from_ain, "ain")):
        d = read(p)
        if d:
            try:
                pts, ln = f(d)
                if pts and ln:
                    break
            except (ValueError, struct.error) as e:
                why.append("%s: %s" % (w, e))
    else:
        w, pts, ln = "none", [], []
        if floor is not None:
            g = Ground(*floor)
            if sum(e.get("classname", "").lower() in ("info_node", "info_node_hint") for e in ents) >= 8:
                w = "nodes"; pts, ln = from_nodes(ents, g)
            if len(ln) < 8:
                w = "floor"; pts, ln = from_floor(g, starts, 1.0)
    if len(pts) > MOST:   # the first ones: whole areas are written in the file's order
        why.append("%d of %d points kept" % (MOST, len(pts))); pts = pts[:MOST]; ln = [l for l in ln if l[0] < MOST and l[1] < MOST]
    return {"format": "RYKERS NAV", "version": 1, "from": w, "points": [[round(float(x), 2) for x in p] for p in pts], "links": [list(map(int, l)) for l in ln]}, why
