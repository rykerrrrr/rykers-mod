"""Cut sky brushwork where it would sit inside the map's playable air (hl2sky).

Source draws the 3D skybox first and the world over it, so skybox ground that (after scaling) lies on or above the
map's own floors never shows. Vodka draws both in one pass with a depth test, so such pieces would show or flicker
(z-fight) on the map's streets. Each sky triangle is pushed down the map's BSP tree (node planes, as leaf_of does) and
split at every plane it crosses; a piece is dropped when its leaf is empty and in a playable area AND the map draws
something of its own in that column (a drawn map face reaching within BELOW units under the piece, on a CELL grid,
3 x 3 cells around the piece's centre). Without the second test, sky ground seen through an opening in the map's
own sky floor (where the map draws nothing, e.g. Lost Coast's sea beyond the map's water) would be cut and leave a
hole. The leaf test is made LIFT units above the piece (a sky floor lying exactly on a map floor plane counts as
above it). The pieces are convex
polygons, fanned back into triangles; UVs and normals are interpolated from the original triangle."""
import numpy as np

LIFT = 4.0      # Source units
CELL = 64.0     # Source units
BELOW = 128.0   # Source units (3.25 m)
EPS = 0.01


def map_grid(bsp, keep, face_ok):
    """zmax per CELL x CELL column of every drawn map face (world model faces face_ok(fi) accepts, + displacements
    not in a dropped area), Source units."""
    lo, hi = bsp.models[0]["mins"].astype(float), bsp.models[0]["maxs"].astype(float)
    x0, y0 = lo[0] - CELL, lo[1] - CELL
    nx, ny = int((hi[0] - x0) // CELL) + 2, int((hi[1] - y0) // CELL) + 2
    gz = np.full((nx, ny), -np.inf)

    def put(P):
        a = ((P[:, :2].min(0) - [x0, y0]) // CELL).astype(int); b = ((P[:, :2].max(0) - [x0, y0]) // CELL).astype(int)
        a = np.clip(a, 0, [nx - 1, ny - 1]); b = np.clip(b, 0, [nx - 1, ny - 1])
        w = gz[a[0]:b[0] + 1, a[1]:b[1] + 1]
        np.maximum(w, P[:, 2].max(), out=w)
    m0 = bsp.models[0]
    n = 0
    for fi in range(m0["firstface"], m0["firstface"] + m0["numfaces"]):
        if face_ok(fi):
            put(bsp.face_points(fi)); n += 1
    return (x0, y0, gz), n


def split(poly, n, d):
    """poly (k,3) -> (front part or None, back part or None) by plane n.p = d (front: n.p - d >= 0)."""
    s = poly @ n - d
    if (s >= -EPS).all():
        return poly, None
    if (s <= EPS).all():
        return None, poly
    f, b = [], []
    k = len(poly)
    for i in range(k):
        p, q, sp, sq = poly[i], poly[(i + 1) % k], s[i], s[(i + 1) % k]
        if sp >= -EPS:
            f.append(p)
        if sp <= EPS:
            b.append(p)
        if (sp > EPS and sq < -EPS) or (sp < -EPS and sq > EPS):
            x = p + (q - p) * (sp / (sp - sq))
            f.append(x); b.append(x)
    return (np.array(f) if len(f) >= 3 else None), (np.array(b) if len(b) >= 3 else None)


class Clipper:
    def __init__(self, bsp, keep, grid):
        """grid: (x0, y0, zmax (nx, ny)) of the map's own drawn faces, Source units (-inf = nothing drawn)."""
        self.b, self.k = bsp, keep
        self.gx0, self.gy0, self.gz = grid
        self.n = [(np.asarray(bsp.planes[nd["plane"]]["n"], float), float(bsp.planes[nd["plane"]]["d"]), int(nd["children"][0]),
                   int(nd["children"][1])) for nd in bsp.nodes]
        empty = (bsp.leafs["contents"] & 1) == 0
        self.drop_leaf = empty & np.isin(keep.area, sorted(keep.play_areas))
        self.stats = {"triangles_in": 0, "triangles_untouched": 0, "triangles_dropped_whole": 0, "triangles_cut": 0,
                      "pieces_kept": 0, "area_in_m2": 0.0, "area_dropped_m2": 0.0,
                      "pieces_in_playable_air_kept_nothing_drawn_below": 0}

    def keep_parts(self, poly):
        """poly in Source units -> list of kept convex pieces (Source units)."""
        out, stack = [], [(poly, int(self.b.models[0]["headnode"]))]
        lift = np.array([0, 0, LIFT])
        while stack:
            p, node = stack.pop()
            if node < 0:
                if not self.drop_leaf[-1 - node]:
                    out.append(p)
                elif not self.map_below(p):
                    out.append(p); self.stats["pieces_in_playable_air_kept_nothing_drawn_below"] += 1
                continue
            n, d, c0, c1 = self.n[node]
            f, b = split(p + lift, n, d)
            if f is not None:
                stack.append((f - lift, c0))
            if b is not None:
                stack.append((b - lift, c1))
        return out

    def map_below(self, p):
        c = p.mean(0)
        i, j = int((c[0] - self.gx0) // CELL), int((c[1] - self.gy0) // CELL)
        nx, ny = self.gz.shape
        win = self.gz[max(i - 1, 0):min(i + 2, nx), max(j - 1, 0):min(j + 2, ny)]
        return win.size > 0 and float(win.max()) >= float(p[:, 2].min()) - BELOW

    def clip(self, P, N, UV, T):
        """One primitive: P (n,3) Source units, N (n,3), UV (n,2), T (m,3) -> same, with the playable-air parts cut."""
        oP, oN, oU, oT = [], [], [], []
        base = 0
        for tri in T:
            A = P[tri]
            self.stats["triangles_in"] += 1
            area = 0.5 * np.linalg.norm(np.cross(A[1] - A[0], A[2] - A[0])) * 0.0254 ** 2
            self.stats["area_in_m2"] += area
            parts = self.keep_parts(A)
            if len(parts) == 1 and len(parts[0]) == 3 and np.allclose(parts[0], A, atol=1e-3):
                oP.append(A); oN.append(N[tri]); oU.append(UV[tri]); oT.append(np.array([[base, base + 1, base + 2]])); base += 3
                self.stats["triangles_untouched"] += 1
                continue
            if not parts:
                self.stats["triangles_dropped_whole"] += 1
                self.stats["area_dropped_m2"] += area
                continue
            self.stats["triangles_cut"] += 1
            # barycentric coordinates of the piece corners in the original triangle
            e1, e2 = A[1] - A[0], A[2] - A[0]
            G = np.array([[e1 @ e1, e1 @ e2], [e1 @ e2, e2 @ e2]])
            if abs(np.linalg.det(G)) < 1e-9 * max(G[0, 0] * G[1, 1], 1e-12):
                self.stats["triangles_dropped_whole"] += 1   # zero-area triangle: nothing to draw
                continue
            Gi = np.linalg.inv(G)
            kept = 0.0
            for q in parts:
                r = q - A[0]
                uv = (Gi @ np.stack([r @ e1, r @ e2])).T
                w = np.column_stack([1 - uv.sum(1), uv])
                nn = w @ N[tri]; nn /= np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-12)
                oP.append(q); oN.append(nn); oU.append(w @ UV[tri])
                k = len(q)
                oT.append(np.column_stack([np.full(k - 2, base), np.arange(base + 1, base + k - 1), np.arange(base + 2, base + k)]))
                base += k
                kept += 0.5 * np.linalg.norm(np.cross(q[1:-1] - q[0], q[2:] - q[0]), axis=1).sum() * 0.0254 ** 2
                self.stats["pieces_kept"] += 1
            self.stats["area_dropped_m2"] += max(area - kept, 0.0)
        if not oT:
            return None
        return np.concatenate(oP), np.concatenate(oN), np.concatenate(oU), np.concatenate(oT)
