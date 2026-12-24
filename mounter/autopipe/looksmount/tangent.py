"""Per-vertex tangents in glTF's convention (MikkTSpace-like, without MikkTSpace's vertex splitting).

glTF: TANGENT = (xyz, w); bitangent = cross(normal, tangent.xyz) * w must point to where the normal map's green
points, i.e. UP the image = towards smaller glTF v (glTF's v runs down the image). The tangent points to larger u.
Per triangle: dP/du and dP/dv from the UV gradients; summed per vertex weighted by triangle area; tangent made
perpendicular to the vertex normal (Gram-Schmidt); w = +1 when cross(n, t) agrees with -dP/dv, else -1."""
import numpy as np


def tangents(pos, nrm, uv, tri):
    """pos, nrm (n,3), uv (n,2), tri (m,3) int -> (n,4) float32. Works in any right-handed space (same as pos)."""
    pos = np.asarray(pos, np.float64); nrm = np.asarray(nrm, np.float64); uv = np.asarray(uv, np.float64)
    tri = np.asarray(tri, np.int64).reshape(-1, 3)
    n = len(pos)
    t_acc = np.zeros((n, 3)); b_acc = np.zeros((n, 3))
    if len(tri):
        p0, p1, p2 = pos[tri[:, 0]], pos[tri[:, 1]], pos[tri[:, 2]]
        w0, w1, w2 = uv[tri[:, 0]], uv[tri[:, 1]], uv[tri[:, 2]]
        e1, e2 = p1 - p0, p2 - p0
        d1, d2 = w1 - w0, w2 - w0
        r = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
        ok = np.abs(r) > 1e-12
        rs = np.where(ok, 1.0 / np.where(ok, r, 1.0), 0.0)
        sdir = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) * rs[:, None]      # dP/du
        tdir = (e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) * rs[:, None]      # dP/dv
        area = 0.5 * np.linalg.norm(np.cross(e1, e2), axis=1)
        for v in (sdir, tdir):
            v /= np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-20)
        sdir *= area[:, None]; tdir *= area[:, None]
        for c in range(3):
            np.add.at(t_acc, tri[:, c], sdir)
            np.add.at(b_acc, tri[:, c], tdir)
    t = t_acc - nrm * (t_acc * nrm).sum(1, keepdims=True)
    l = np.linalg.norm(t, axis=1)
    bad = l < 1e-9
    if bad.any():   # no UV gradient here: any direction across the normal
        a = np.where(np.abs(nrm[bad, 0:1]) < 0.9, [[1.0, 0, 0]], [[0, 1.0, 0]])
        tb = a - nrm[bad] * (a * nrm[bad]).sum(1, keepdims=True)
        t[bad] = tb; l[bad] = np.linalg.norm(tb, axis=1)
    t /= np.maximum(l, 1e-12)[:, None]
    w = np.where((np.cross(nrm, t) * -b_acc).sum(1) < 0, -1.0, 1.0)
    return np.concatenate([t, w[:, None]], 1).astype(np.float32)


def check(pos, nrm, uv, tri, tan):
    """Share of triangles whose own (dP/du, -dP/dv) agree with the stored tangent frame (both dot > 0)."""
    tri = np.asarray(tri, np.int64).reshape(-1, 3)
    if not len(tri):
        return None
    p0, p1, p2 = pos[tri[:, 0]], pos[tri[:, 1]], pos[tri[:, 2]]
    w0, w1, w2 = uv[tri[:, 0]], uv[tri[:, 1]], uv[tri[:, 2]]
    e1, e2, d1, d2 = p1 - p0, p2 - p0, w1 - w0, w2 - w0
    r = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    ok = np.abs(r) > 1e-12
    sdir = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) / np.where(ok, r, 1)[:, None]
    tdir = (e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) / np.where(ok, r, 1)[:, None]
    T = tan[tri[:, 0], :3]; N = nrm[tri[:, 0]]
    B = np.cross(N, T) * tan[tri[:, 0], 3:4]
    good = ((sdir * T).sum(1) > 0) & ((-tdir * B).sum(1) > 0)
    return float(good[ok].mean()) if ok.any() else None
