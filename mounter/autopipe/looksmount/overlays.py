"""Pictures laid over surfaces: a map's overlays (lump 45) and its projected decals -> thin quads cut to the faces under them."""
import numpy as np

REC = np.dtype([("id", "<i4"), ("tex", "<i2"), ("count", "<u2"), ("faces", "<i4", 64), ("u", "<f4", 2), ("v", "<f4", 2), ("q", "<f4", (4, 3)), ("o", "<f4", 3), ("n", "<f4", 3)])
LIFT = 0.12      # inches off the face


def cut(poly, a, b, inside):
    """A flat polygon (k, 2) cut by the line a-b, the side `inside` lies on kept."""
    d = b - a; side = lambda p: d[0] * (p[1] - a[1]) - d[1] * (p[0] - a[0]); s = np.sign(side(inside)) or 1.0
    out = []
    for i, p in enumerate(poly):
        q = poly[(i + 1) % len(poly)]; x, y = side(p) * s, side(q) * s
        if x >= 0: out.append(p)
        if (x < 0) != (y < 0): out.append(p + (q - p) * (x / (x - y)))
    return out


def on_face(face, n, o, U, V, quad, uv):
    """One face polygon (k, 3) under a quad (4, 2) in the plane frame (o, U, V) -> (points, uv) or None.
    The picture's places come from the quad's own corners (a straight-sided stretch)."""
    along = np.cross(U, V); lean = float(along @ n)
    if abs(lean) < 0.2: return None
    flat = [np.array([(p - o) @ U, (p - o) @ V]) for p in face]; mid = quad.mean(0)
    for i in range(4):
        a, b = quad[i].tolist(), quad[(i + 1) % 4].tolist()
        if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 1 and np.allclose(quad[i], quad[(i + 1) % 4]): continue
        flat = cut(flat, quad[i], quad[(i + 1) % 4], mid)
        if len(flat) < 3: return None
    flat = np.array(flat)
    x, y = flat[:, 0], flat[:, 1]
    if abs((x * np.roll(y, -1) - np.roll(x, -1) * y).sum()) < 0.5: return None
    M, *_ = np.linalg.lstsq(np.c_[quad, np.ones(4)], uv, rcond=None)
    p = o + flat[:, :1] * U + flat[:, 1:] * V
    p = p + along * (((face[0] - p) @ n) / lean)[:, None] + n * LIFT
    return p, np.c_[flat, np.ones(len(flat))] @ M


def fan(p, uv, n):
    k = len(p); t = np.stack([np.zeros(k - 2, int), np.arange(1, k - 1), np.arange(2, k)], 1)
    if np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]).sum(0) @ n < 0: t = t[:, ::-1]
    return p, uv, np.tile(n, (k, 1)), t


def overlays(bsp, log):
    """[(texture name, face index, (points, uv, normals, triangles))]"""
    raw = bsp.raw(45) or b""; out = []
    for r in np.frombuffer(raw, REC, len(raw) // REC.itemsize):
        if not 0 <= r["tex"] < len(bsp.texinfo) or not all(np.isfinite(r[k]).all() for k in ("q", "o", "n", "u", "v")): continue
        n, q, o = r["n"].astype(float), r["q"].astype(float), r["o"].astype(float)
        U = q[:3, 2]; l = np.linalg.norm(U)
        if l < 1e-3 or np.linalg.norm(n) < 1e-3: continue
        U = U / l; V = np.cross(n, U) * (-1.0 if q[3, 2] == 1.0 else 1.0); u, v = r["u"], r["v"]
        uv = np.array([[u[0], v[0]], [u[0], v[1]], [u[1], v[1]], [u[1], v[0]]], float)
        for fi in r["faces"][:min(int(r["count"]) & 0x3FFF, 64)]:
            if not 0 <= fi < len(bsp.faces) or bsp.faces[fi]["dispinfo"] >= 0: continue
            fn = bsp.planes[bsp.faces[fi]["plane"]]["n"].astype(float)
            g = on_face(bsp.face_points(fi).astype(float), fn, o, U, V, q[:, :2], uv)
            if g: out.append((bsp.texname(bsp.texinfo[r["tex"]]["texdata"]), int(fi), fan(*g, fn)))
    return out


def decal_way(n):
    """Which way a decal's picture lies on a face with the normal n: (its right, its down). Upright on walls, along the map's x on floors and ceilings, never
    mirrored. The face's own picture has no say: that is often turned or mirrored, and posters on such a wall then read backwards."""
    if abs(n[2]) > 0.70710678: V = np.cross((1.0, 0.0, 0.0), n)
    else: V = np.array([0.0, 0.0, -1.0]); V = V - n * (V @ n)
    V = V / np.linalg.norm(V); return np.cross(n, V), V


def decals(bsp, ents, size_of, skip=0):
    """infodecal entities on the world's flat faces; size_of(texture) -> (w, h) in units or None."""
    m = bsp.models[0]; ids = np.arange(m["firstface"], m["firstface"] + m["numfaces"]); ids = ids[(bsp.faces["dispinfo"][ids] < 0) & (bsp.faces["texinfo"][ids] >= 0)]
    ids = ids[(bsp.texinfo["flags"][bsp.faces["texinfo"][ids]] & skip) == 0]
    pl = bsp.planes[bsp.faces["plane"][ids]]; N, D = pl["n"].astype(float), pl["d"].astype(float); out = []; box = None
    for e in ents:
        if e.get("classname") != "infodecal" or not e.get("texture"): continue
        try: o = np.array([float(x) for x in e.get("origin", "").split()])
        except ValueError: continue
        size = size_of(e["texture"]) if o.shape == (3,) and np.isfinite(o).all() else None
        if not size: continue
        off = N @ o - D; near = np.abs(off) < 8
        if min(size) > 1:   # a face whose box lies farther off than the picture's corners: nothing of it would be left
            if box is None: box = [np.array([f(p, 0) if len(p) else np.full(3, np.nan) for i in ids for p in (np.asarray(bsp.face_points(i), float),)]).reshape(-1, 3) for f in (np.min, np.max)]
            c = o - N * off[:, None]; far = np.linalg.norm(np.maximum(np.maximum(box[0] - c, c - box[1]), 0), axis=1); near &= ~(far > np.hypot(*size) / 2 + 2)
        for k in np.nonzero(near)[0]:
            n, P = N[k], bsp.face_points(ids[k]).astype(float); U, V = decal_way(n)
            w, h = size[0] / 2, size[1] / 2; q = np.array([[-w, -h], [-w, h], [w, h], [w, -h]], float)
            g = on_face(P, n, o - n * off[k], U, V, q, np.array([[0, 0], [0, 1], [1, 1], [1, 0]], float))
            if g: out.append((e["texture"], int(ids[k]), fan(*g, n)))
    return out
