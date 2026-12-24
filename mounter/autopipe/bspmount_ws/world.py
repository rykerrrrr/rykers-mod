"""Brushwork faces + displacements -> one .glb (one mesh per material, split into primitives of < 65536 vertices)."""
from .nums import floats
import copy, hashlib, os, struct
import numpy as np
from hl2mount import gltf, vmt
from hl2mount.vtf import KEEP, VTF, kept, png_bytes, pool
from .bsp import SURF
from . import panels, parts, render

INCH = 0.0254
C = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], np.float64)  # glTF (X,Y,Z) = Source (y,z,x), same as hl2mount
SKIP_FLAGS = SURF["SKY"] | SURF["SKY2D"] | SURF["NODRAW"] | SURF["SKIP"] | SURF["HINT"] | SURF["TRIGGER"]
MAXV = 65535


def to_gl(p):
    return (np.asarray(p, np.float64) @ C.T) * INCH


def angle_matrix(pitch, yaw, roll):
    """Source QAngle (degrees) -> 3x3 rotation, as AngleMatrix: Rz(yaw) Ry(pitch) Rx(roll)."""
    p, y, r = np.radians([pitch, yaw, roll])
    cp, sp, cy, sy, cr, sr = np.cos(p), np.sin(p), np.cos(y), np.sin(y), np.cos(r), np.sin(r)
    Rz = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
    Ry = np.array([[cp, 0, sp], [0, 1, 0], [-sp, 0, cp]])
    Rx = np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])
    return Rz @ Ry @ Rx


def downscale(rgba, maxsize):
    while max(rgba.shape[0], rgba.shape[1]) > maxsize and rgba.shape[0] > 1 and rgba.shape[1] > 1:
        h, w = rgba.shape[0] // 2 * 2, rgba.shape[1] // 2 * 2
        a = rgba[:h, :w].astype(np.uint16)
        rgba = ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return rgba


class Materials:
    def __init__(self, fs, log, maxtex):
        self.fs, self.log, self.maxtex = fs, log, maxtex
        self.info = {}
        self._png, self.soon = {}, {}

    def ahead(self, names):
        """The pictures of these materials, made by the step's threads; png() waits for the one it wants."""
        p, quiet = pool(), copy.copy(self.fs)
        quiet.hits = {}   # what is read here is counted when png() asks for it
        seen = set()
        for name in names if p else ():
            m = vmt.load(quiet, "materials/%s.vmt" % name.lower().replace("\\", "/"), lambda s: None)
            tp = "materials/" + ((m and m.keys.get("$basetexture")) or "").replace("\\", "/").strip("/").lower()
            tp = tp if tp.endswith(".vtf") else tp + ".vtf"
            if m and tp not in seen:
                seen.add(tp); self.soon[tp] = p.submit(self.picture, quiet, tp)

    def picture(self, fs, tp):
        d = fs.read(tp)
        return None if d is None else self.packed(d)

    def packed(self, d):
        """A texture file -> (png, width, height, format), kept for the build step and the next map: unpacking it takes as long as packing it again."""
        def make():
            v = VTF(d)
            rgba = downscale(v.rgba, self.maxtex)
            if rgba.ndim == 3 and rgba.shape[2] == 4 and rgba[..., 3].min() == 255:
                rgba = rgba[..., :3]
            return struct.pack("<II24s", v.width, v.height, v.format_name.encode()) + png_bytes(np.ascontiguousarray(rgba), False)
        b = kept("w1%d_" % self.maxtex + hashlib.blake2b(d, digest_size=20).hexdigest(), make) if KEEP else make()
        w, h, f = struct.unpack_from("<II24s", b)
        return b[32:], w, h, f.rstrip(b"\0").decode()

    def get(self, name, refl):
        key = name.lower()
        if key in self.info:
            return self.info[key]
        path = "materials/%s.vmt" % key.replace("\\", "/")
        m = vmt.load(self.fs, path, lambda s: None)
        inf = {"name": name, "vmt": path if m else None, "shader": m.shader if m else None, "texture": None,
               "texture_found": False, "alpha": "OPAQUE", "reflectivity": [round(float(x), 3) for x in refl]}
        if m:
            inf["alpha"] = m.alpha_mode
            bt = m.keys.get("$basetexture")
            if m.shader in ("worldvertextransition", "lightmapped_4wayblend") and m.keys.get("$basetexture2"):
                inf["blend_second_texture"] = m.keys.get("$basetexture2")
            if m.shader == "water" or "$abovewater" in m.keys:
                inf["water"] = True; inf["alpha"] = "BLEND"
            if m.keys.get("$nocull", "0") not in ("0", ""):
                inf["double_sided"] = True
            if any(m.keys.get(k, "0") not in ("0", "") for k in ("$basealphaenvmapmask", "$selfillum")):
                inf["alpha_is_mask"] = True   # the picture's alpha says where it shines, not where one sees through
            if m.keys.get("$additive", "0") not in ("0", ""):   # hl2fix: added light (god rays, glows) -> effects, not the look
                if (bt or "").replace("\\", "/").strip("/").lower().startswith("_rt_"):
                    # hl2fix critic: a live render-target screen (Breencast monitors dev/dev_combinemonitor_*, $basetexture
                    # _rt_Camera) is the monitor's screen surface; it stays in the look as before (a plain black screen),
                    # else the monitor frames are empty.
                    inf["additive_rt_kept"] = True
                else:
                    inf["additive"] = True
            if key.split("/")[-1] == "waterfog":   # hl2fix: the dark walls at the underwater edge of the map
                inf["waterfog"] = True
            if bt:
                tp = "materials/" + bt.replace("\\", "/").strip("/").lower()
                if not tp.endswith(".vtf"):
                    tp += ".vtf"
                inf["texture"] = tp
                inf["texture_found"] = self.png(tp) is not None
        else:
            self.log("  MISSING material %s -> its average colour" % path)
        self.info[key] = inf
        return inf

    def png(self, tp, whole=False):
        """whole: without its alpha"""
        if whole:
            if (tp, 1) not in self._png:
                got = self.png(tp)
                self._png[tp, 1] = got and (png_bytes(np.ascontiguousarray(downscale(VTF(self.fs.read(tp)).rgba, self.maxtex)[..., :3])),) + got[1:]
            return self._png[tp, 1]
        if tp in self._png:
            return self._png[tp]
        res = None
        d = self.fs.read(tp)
        if d is None:
            self.log("  MISSING texture %s -> average colour" % tp)
        else:
            try:
                soon = self.soon.pop(tp, None)
                res = soon.result() if soon else self.packed(d)
            except Exception as e:
                self.log("  texture %s could not be read (%s)" % (tp, e))
        self._png[tp] = res
        return res


def face_geometry(bsp, fi, offset=None, rot=None):
    """One brush face -> (positions Source, uv, normal Source, triangles) or None. Fan triangulation (faces are convex),
    turned so each triangle's right-hand normal matches the face plane's normal. The front is plane[planenum].n whatever
    the 'side' byte says: PROVEN on d1_canals_01, the stored lighting normals (lumps 30/31) agree with it for all 5569
    faces, side 0 and side 1. Stored winding is clockwise seen from the front, so nearly every face gets reversed."""
    f = bsp.faces[fi]
    P = bsp.face_points(fi)
    if len(P) < 3:
        return None
    pl = bsp.planes[f["plane"]]
    n = pl["n"].astype(np.float64)
    ti = bsp.texinfo[f["texinfo"]]
    td = bsp.texdata[ti["texdata"]]
    tv = ti["tv"].astype(np.float64)
    u = (P @ tv[0, :3] + tv[0, 3]) / max(td["w"], 1)
    v = (P @ tv[1, :3] + tv[1, 3]) / max(td["h"], 1)
    k = len(P)
    tri = np.stack([np.zeros(k - 2, int), np.arange(1, k - 1), np.arange(2, k)], 1)
    newell = np.cross(P[tri[:, 1]] - P[tri[:, 0]], P[tri[:, 2]] - P[tri[:, 0]]).sum(0)
    flipped = float(newell @ n) < 0
    if flipped:
        tri = tri[:, ::-1]
    if rot is not None:
        P = P @ rot.T; n = rot @ n
    if offset is not None:
        P = P + offset
    return P, np.stack([u, v], 1), np.tile(n, (k, 1)), tri, flipped


def disp_geometry(bsp, di, log, transpose=False):
    """One displacement -> grid of (2^p+1)^2 vertices. Corner 0 is the base-face corner nearest the stored start
    position; rows go from corner 0 towards corner 1, columns from that edge towards the 3-2 edge."""
    d = bsp.dispinfo[di]
    fi = int(d["mapface"])
    f = bsp.faces[fi]
    P = bsp.face_points(fi)
    if len(P) != 4:
        log("  displacement %d: base face has %d corners, skipped" % (di, len(P)))
        return None
    start = d["start"].astype(np.float64)
    c0 = int(np.argmin(np.linalg.norm(P - start, axis=1)))
    P = np.roll(P, -c0, axis=0)
    n = (1 << int(d["power"])) + 1
    V = bsp.dispverts[d["vertstart"]:d["vertstart"] + n * n]
    t = np.linspace(0, 1, n)
    left = P[0][None] + (P[1] - P[0])[None] * t[:, None]     # along rows
    right = P[3][None] + (P[2] - P[3])[None] * t[:, None]
    base = left[:, None, :] + (right - left)[:, None, :] * t[None, :, None]   # [row, col]
    if transpose:
        base = base.transpose(1, 0, 2)
    base = base.reshape(-1, 3)
    pos = base + V["vec"].astype(np.float64) * V["dist"].astype(np.float64)[:, None]
    ti = bsp.texinfo[f["texinfo"]]
    td = bsp.texdata[ti["texdata"]]
    tv = ti["tv"].astype(np.float64)
    uv = np.stack([(base @ tv[0, :3] + tv[0, 3]) / max(td["w"], 1), (base @ tv[1, :3] + tv[1, 3]) / max(td["h"], 1)], 1)
    ii, jj = np.meshgrid(np.arange(n - 1), np.arange(n - 1), indexing="ij")
    a = (ii * n + jj).ravel(); b = a + 1; c = a + n; e = a + n + 1
    odd = ((ii + jj) % 2).ravel().astype(bool)   # alternate the diagonal like Source does
    t1 = np.where(odd[:, None], np.stack([a, c, b], 1), np.stack([a, c, e], 1))
    t2 = np.where(odd[:, None], np.stack([b, c, e], 1), np.stack([a, e, b], 1))
    tri = np.concatenate([t1, t2])
    pl = bsp.planes[f["plane"]]
    fn = pl["n"].astype(np.float64)
    tn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
    if (tn @ fn).sum() < 0:
        tri = tri[:, ::-1]; tn = -tn
    vn = np.zeros_like(pos)
    for k in range(3):
        np.add.at(vn, tri[:, k], tn)
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-9)
    return pos, uv, vn, tri, int(d["power"]), fi, V["alpha"], base


def seam_check(disps):
    """How well neighbouring displacements meet. Two displacements that share a base edge (same two corner points)
    must have the same displaced points all along it. disps = [(pos, power, base)]. Wrong grid orientation tears them."""
    edges = {}
    for k, (pos, power, base) in enumerate(disps):
        n = (1 << power) + 1
        g, bg = pos.reshape(n, n, 3), base.reshape(n, n, 3)
        for sl in ((0, slice(None)), (-1, slice(None)), (slice(None), 0), (slice(None), -1)):
            be, de = bg[sl], g[sl]
            a, z = tuple(np.round(be[0], 1)), tuple(np.round(be[-1], 1))
            if z < a:
                a, z, de = z, a, de[::-1]
            edges.setdefault((a, z, n), []).append((k, de))
    gaps = []
    for lst in edges.values():
        for i in range(len(lst)):
            for j in range(i + 1, len(lst)):
                if lst[i][0] != lst[j][0]:
                    gaps.append(float(np.abs(lst[i][1] - lst[j][1]).max()))
    if not gaps:
        return None
    g = np.array(gaps)
    return {"shared_edges": int(len(g)), "edges_matching_within_0.1in": round(float((g < 0.1).mean()), 4),
            "median_max_gap_in": round(float(np.median(g)), 3), "worst_gap_in": round(float(g.max()), 2)}


def brush_entity_models(ents):
    """Brush entities that are drawn (func_door, func_brush, func_breakable...) -> (model number, origin, angles, class)."""
    out = []
    for ei, e in enumerate(ents):
        m = e.get("model", "")
        cls = e.get("classname", "")
        if not m.startswith("*") or not m[1:].isdigit() or cls.startswith("trigger_") or cls in ("func_areaportal", "func_areaportalwindow",
                                                                         "func_occluder", "func_viscluster",
                                                                         "func_clip_vphysics", "func_vehicleclip"):
            continue
        org = np.array(floats(e.get("origin")))
        ang = floats(e.get("angles"))
        out.append((int(m[1:]), org, ang[:3], cls, ei))
    return out


# ---------------------------------------------------------------------------------------------------------------------
# hl2fix: water rule, after the Lost Coast test in the game ("larger water bodies need to be removed": HL2's
# flat sea sheet covered GTA's real ocean). Top water faces (normal up) are joined into BODIES (same height, 2D grid of
# WATER_GRID units, 8 neighbours). For each body: area, height, whether it reaches the map edge (within WATER_EDGE units
# of the box of everything else drawn) and its open width (the widest square that fits inside it).
#   policy "auto" (all HL2 maps):
#     - the SEA = the biggest body that is >= min_m2 and open (a square of open_m fits inside it; canals are narrower).
#       A map with a sea is placed so the sea lies on GTA's sea level (at z = -sea height); the sea is left out (GTA's
#       ocean shows instead). policy no_sea=True turns this off for one map (exception list).
#     - every body that then lies at or below GTA's sea level (+ tol_m) is left out too (GTA's water is there anyway;
#       it would flicker on it or lie under it). The placement of a map without a sea is given (inland_at_z_m).
#     - every other body is KEPT, also large ones (canals, rivers, lakes above sea level): GTA has no water there, so
#       leaving them out would show an empty dry canal. They are listed as exceptions.
#   policy "lostcoast" (--dropwater MIN): large (>= MIN m2 or reaches the edge) left out, small at sea level too.
#   Underside faces ($bottommaterial, normal down) over left-out cells and, when the sea is left out, all 'waterfog'
#   walls (they only close off the sea under water) go with them.
WATER_GRID, WATER_EDGE = 32.0, 64.0
WATER_OPEN_M, WATER_TOL_M = 150.0, 0.3
WATER_FLOOD_MAX_FRAC = 0.10   # dry ground that may end up under GTA's water, as a part of the sea's own area
WATER_CANDIDATE_OPEN_M = 40.0   # bodies at least this open get a flood report (could they be the sea?)


def water_top_raster(per_mat):
    """Highest up-facing drawn surface (not water) per 32-unit cell, from points sampled across every up-facing triangle
    (so a hidden flat floor under terrain does not count: only what is on top). -> (x0, y0, array of top z, -inf = none)."""
    G = WATER_GRID
    tris = []
    for parts in per_mat.values():
        for P, uv, nn, tri in parts:
            if not len(tri):
                continue
            a3 = P[tri[:, 0]]; b3 = P[tri[:, 1]]; c3 = P[tri[:, 2]]
            cr = np.cross(b3 - a3, c3 - a3); ln = np.linalg.norm(cr, axis=1)
            up = cr[:, 2] > 0.7 * np.maximum(ln, 1e-9)
            if up.any():
                tris.append(np.stack([a3[up], b3[up], c3[up]], 1))
    if not tris:
        return 0, 0, np.full((1, 1), -np.inf)
    T = np.concatenate(tris)                               # (n, 3 corners, xyz)
    lo = T[:, :, :2].reshape(-1, 2).min(0); hi = T[:, :, :2].reshape(-1, 2).max(0)
    x0, y0 = int(np.floor(lo[0] / G)), int(np.floor(lo[1] / G))
    top = np.full((int(np.floor(hi[0] / G)) - x0 + 1, int(np.floor(hi[1] / G)) - y0 + 1), -np.inf)
    edge = np.max([np.linalg.norm(T[:, k, :2] - T[:, (k + 1) % 3, :2], axis=1) for k in range(3)], 0)
    nsub = np.clip(np.ceil(edge / (G * 0.5)).astype(int), 1, 400)
    for n in np.unique(nsub):
        S = T[nsub == n]
        ii, jj = np.meshgrid(np.arange(n + 1), np.arange(n + 1), indexing="ij")
        ok = ii + jj <= n
        u = (ii[ok] / n)[None, :, None]; v = (jj[ok] / n)[None, :, None]
        Q = S[:, None, 0] * (1 - u - v) + S[:, None, 1] * u + S[:, None, 2] * v   # (m, k, 3)
        Q = Q.reshape(-1, 3)
        gx = np.floor(Q[:, 0] / G).astype(np.int64) - x0; gy = np.floor(Q[:, 1] / G).astype(np.int64) - y0
        np.maximum.at(top, (gx, gy), Q[:, 2])
    return x0, y0, top


def water_flood(body, bodies, raster):
    """If body were put on GTA's sea level: (dry ground m2 that would then be under GTA's water, water m2 of other bodies
    that would be drowned). Dry ground = a 32-unit cell whose highest drawn up-facing surface lies more than 16 units under
    the sea level and over which no water at the sea's height lies (+-1 cell). Water more than 20 units under the sea level
    is 'drowned'. (Rooms under a roof are not seen by this: GUESS-level; the fix step adds the walk test's floors.)"""
    z0 = body["z_src"]
    x0, y0, top = raster
    wet = np.zeros(top.shape, bool)
    for b in bodies:
        if abs(b["z_src"] - z0) < 20:
            for c in b["cells"]:
                gx, gy = c[1] - x0, c[2] - y0
                if 0 <= gx < top.shape[0] and 0 <= gy < top.shape[1]:
                    wet[gx, gy] = True
    dry = np.isfinite(top) & (top < z0 - 16) & ~wet
    drowned = sum(b["area_m2"] for b in bodies if b["z_src"] < z0 - 20)
    c2 = (WATER_GRID * INCH) ** 2
    deep = {"over_%gm" % d: round(float((dry & (top < z0 - d / INCH)).sum()) * c2, 1) for d in (1, 2, 4)}
    # the other choice: lift the map (GTA's water this much under the HL2 sea line) until under 1 % of the sea's area floods
    land = np.isfinite(top) & ~wet
    deep["lift_m_for_under_1pct"] = next((L for L in np.arange(0, 3.01, 0.25)
                                          if float((land & (top < z0 - L / INCH - 16)).sum()) * c2 <= 0.01 * body["area_m2"]), None)
    if deep["lift_m_for_under_1pct"] is not None:
        deep["lift_m_for_under_1pct"] = float(deep["lift_m_for_under_1pct"])
    return round(float(dry.sum()) * c2, 1), round(drowned, 1), deep


def _water_cells(P, z):
    G = WATER_GRID
    (x0, y0), (x1, y1) = P[:, :2].min(0), P[:, :2].max(0)
    return [(z, gx, gy) for gx in range(int(np.floor(x0 / G)), int(np.ceil(x1 / G)) + 1)
            for gy in range(int(np.floor(y0 / G)), int(np.ceil(y1 / G)) + 1)]


def _open_width_m(cells):
    """Side of the biggest square of cells that fits inside the body (integral image + binary search), in metres."""
    xs = np.array([c[1] for c in cells]); ys = np.array([c[2] for c in cells])
    R = np.zeros((xs.max() - xs.min() + 1, ys.max() - ys.min() + 1), np.int64)
    R[xs - xs.min(), ys - ys.min()] = 1
    I = np.zeros((R.shape[0] + 1, R.shape[1] + 1), np.int64)
    I[1:, 1:] = R.cumsum(0).cumsum(1)

    def fits(s):
        W = I[s:, s:] - I[:-s, s:] - I[s:, :-s] + I[:-s, :-s]
        return bool((W == s * s).any())
    lo, hi = 1, min(R.shape)
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if fits(mid):
            lo = mid
        else:
            hi = mid - 1
    return round(lo * WATER_GRID * INCH, 1)


def water_bodies(wat, box):
    """wat: list of dicts (fi, name, kind 'top'/'under'/'fog'/'other', P Source points, area m2).
    -> bodies (biggest first): faces (indices into wat), area_m2, z_src, z_m, reaches_map_edge, open_width_m, cells."""
    tops = [k for k, w in enumerate(wat) if w["kind"] == "top"]
    cells = {}
    par = {k: k for k in tops}

    def find(a):
        while par[a] != a:
            par[a] = par[par[a]]; a = par[a]
        return a
    for k in tops:
        wat[k]["cells"] = _water_cells(wat[k]["P"], int(round(wat[k]["P"][:, 2].mean())))
        for c in wat[k]["cells"]:
            cells.setdefault(c, []).append(k)
    for (z, gx, gy), ks in list(cells.items()):
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for k2 in cells.get((z, gx + dx, gy + dy), []):
                    a, b_ = find(ks[0]), find(k2)
                    if a != b_:
                        par[a] = b_
    groups = {}
    for k in tops:
        groups.setdefault(find(k), []).append(k)
    out = []
    for ks in groups.values():
        P = np.concatenate([wat[k]["P"] for k in ks])
        cs = sorted({c for k in ks for c in wat[k]["cells"]})
        z = float(P[:, 2].mean())
        out.append({"faces": ks, "area_m2": round(sum(wat[k]["area"] for k in ks), 1), "z_src": round(z, 1),
                    "z_m": round(z * INCH, 4),
                    "reaches_map_edge": bool(P[:, 0].min() <= box[0][0] + WATER_EDGE or P[:, 0].max() >= box[1][0] - WATER_EDGE or
                                             P[:, 1].min() <= box[0][1] + WATER_EDGE or P[:, 1].max() >= box[1][1] - WATER_EDGE),
                    "open_width_m": _open_width_m(cs), "cells": set(cs),
                    "src_x": [round(float(P[:, 0].min())), round(float(P[:, 0].max()))],
                    "src_y": [round(float(P[:, 1].min())), round(float(P[:, 1].max()))],
                    "materials": sorted({wat[k]["name"] for k in ks})})
    out.sort(key=lambda b: -b["area_m2"])
    return out


def water_decide(wat, bodies, policy, log, floors=None):  # floors = water_top_raster()
    """-> (set of left-out indices into wat, report). policy: see the comment above WATER_GRID."""
    mode = policy.get("mode", "auto")
    min_m2 = policy.get("min_m2", 2000.0)
    sea = None
    cand = []
    if mode == "lostcoast":
        sea = bodies[0] if bodies and (bodies[0]["area_m2"] >= min_m2 or bodies[0]["reaches_map_edge"]) else None
    else:
        # The sea: big (>= min_m2), open (open_m: wider than any HL2 canal or reservoir) and putting it on GTA's sea level
        # floods little dry ground (at most flood_max_frac of the sea's area: low dunes and ditches on HL2's coast maps lie
        # under its sea level, PROVEN pictures) and drowns no other water. The map edge is not asked for: on HL2's coast
        # maps cliffs and far terrain lie outside the sea (PROVEN d2_coast_03).
        for b in bodies:
            if b["area_m2"] >= min_m2 and b["open_width_m"] >= WATER_CANDIDATE_OPEN_M and floors is not None:
                dry, drowned, deep = water_flood(b, bodies, floors)
                ok_open = b["open_width_m"] >= policy.get("open_m", WATER_OPEN_M)
                ok_flood = dry <= policy.get("flood_max_frac", WATER_FLOOD_MAX_FRAC) * b["area_m2"] and drowned == 0
                cand.append({"body": bodies.index(b), "area_m2": b["area_m2"], "z_src": b["z_src"], "open_width_m": b["open_width_m"],
                             "dry_floor_flooded_m2": dry, "dry_floor_flooded_deeper_m2": deep, "other_water_drowned_m2": drowned,
                             "open_enough": ok_open,
                             "floods_little": ok_flood, "is_the_sea": False})
                if sea is None and ok_open and ok_flood and not policy.get("no_sea"):
                    sea = b; cand[-1]["is_the_sea"] = True
    at_z = -sea["z_m"] if sea else policy.get("inland_at_z_m")
    tol = policy.get("tol_m", WATER_TOL_M)
    drop, drop_cells, rep = set(), set(), []
    for bi, b in enumerate(bodies):
        large = b["area_m2"] >= min_m2 or (mode == "lostcoast" and b["reaches_map_edge"])   # auto: area only (edge reported)
        gz = None if at_z is None else round(at_z + b["z_m"], 2)
        if b is sea:
            why = "the sea (%.0f m2, %.0f m open%s): GTA's ocean shows instead" % (
                b["area_m2"], b["open_width_m"], ", reaches the map edge" if b["reaches_map_edge"] else "")
        elif mode == "lostcoast":
            why = ("large (%.0f m2%s)" % (b["area_m2"], ", reaches the map edge" if b["reaches_map_edge"] else "")) if large else \
                  ("small, but at sea level (would sit on GTA's water)" if (sea and policy.get("sealevel", True) and
                                                                            abs(b["z_src"] - sea["z_src"]) < 20) else None)
        else:
            why = ("at GTA z %.2f with this placement: at or below GTA's sea level, GTA's water is there" % gz) \
                if (gz is not None and gz <= tol) else None
        keep_note = None
        if not why:
            keep_note = ("EXCEPTION: large (%.0f m2%s) but %s: kept until Vodka/GTA has a water for it" % (
                b["area_m2"], ", reaches the map edge" if b["reaches_map_edge"] else "",
                "above GTA's sea level (GTA z %.2f)" % gz if gz is not None else "placement unknown")) if large else "small: kept"
        if why:
            drop.update(b["faces"]); drop_cells |= b["cells"]
        rep.append({"body": bi, "faces": len(b["faces"]), "area_m2": b["area_m2"], "z_src": b["z_src"], "z_m": b["z_m"],
                    "gta_z_m": gz, "reaches_map_edge": b["reaches_map_edge"], "open_width_m": b["open_width_m"], "large": large,
                    "src_x": b["src_x"], "src_y": b["src_y"], "materials": b["materials"],
                    "left_out": why or False, "kept": keep_note, "face_ids": [wat[k]["fi"] for k in b["faces"]]})
    n_under = n_fog = 0
    for k, w in enumerate(wat):
        if w["kind"] == "under":
            if any(c in drop_cells for c in _water_cells(w["P"], int(round(w["P"][:, 2].mean())))):
                drop.add(k); n_under += 1
        elif w["kind"] == "fog" and sea is not None:
            drop.add(k); n_fog += 1
    area = lambda sel: round(sum(w["area"] for k, w in enumerate(wat) if sel(k) and w["kind"] == "top"), 1)
    log("water: %d bodies; sea %s; left out %s; underside faces left out %d of %d; waterfog walls left out %d of %d" % (
        len(rep), None if sea is None else (sea["area_m2"], sea["z_src"]), [(r["area_m2"], r["z_src"]) for r in rep if r["left_out"]],
        n_under, sum(w["kind"] == "under" for w in wat), n_fog, sum(w["kind"] == "fog" for w in wat)))
    return drop, {"rule": {"policy": mode, "grid_units": WATER_GRID, "edge_units": WATER_EDGE, "large_if_area_m2_at_least": min_m2,
                           "or_reaches_map_edge": True, "sea_needs_open_width_m": policy.get("open_m", WATER_OPEN_M),
                           "left_out_if_gta_z_at_most_m": tol, "inland_at_z_m": policy.get("inland_at_z_m"),
                           "sea_flood_max_part_of_sea_area": policy.get("flood_max_frac", WATER_FLOOD_MAX_FRAC), "no_sea_exception": bool(policy.get("no_sea"))},
                  "has_sea": sea is not None, "sea_candidates": cand,
                  "sea_level_src": None if sea is None else sea["z_src"], "sea_level_m": None if sea is None else sea["z_m"],
                  "placement_at_z_m": None if at_z is None else round(at_z, 2),
                  "bodies": rep, "underside_left_out": n_under, "waterfog_left_out": n_fog,
                  "underside_faces": sum(w["kind"] == "under" for w in wat), "waterfog_faces": sum(w["kind"] == "fog" for w in wat),
                  "other_water_faces_kept": sum(w["kind"] == "other" for w in wat),
                  "top_area_left_out_m2": area(lambda k: k in drop), "top_area_kept_m2": area(lambda k: k not in drop),
                  "all_area_left_out_m2": round(sum(w["area"] for k, w in enumerate(wat) if k in drop), 1)}


def build(bsp, ents, fs, out_path, log, maxtex=512, transpose=False, keep=None, water=None):
    """keep (optional): object with face(fi), disp(di), entmodel(mi, org) -> None to keep or a reason string to drop
    (used to leave out the 3D skybox and sealed hidden rooms).
    water (optional, hl2fix): policy dict for water_decide (None = draw all water as before).
    hl2fix: $additive faces and brush entities with rendermode 10 are always left out of the look."""
    mats = Materials(fs, log, maxtex)
    per_mat = {}   # name -> list of (P, uv, n, tri)
    pid = parts.assign(ents)
    fade, faded = panels.find(ents)   # black or white panels that only close a window from afar: not drawn (collision keeps its own list)
    seen = render.looks(ents, props=False)   # brush entities drawn see-through, in a colour, or not at all (rendermode, renderamt, rendercolor)
    per_part = {}  # part id -> the same as per_mat, for brush entities that move (LIVING-MAPS 2.1)
    wat = []       # hl2fix: water faces, decided after all faces are known
    per_fx = {}    # hl2fix: $additive faces -> <map>_effects_world.glb
    st = {"faces_in_lump": int(len(bsp.faces)), "faces_lump": bsp.faces_lump, "faces_drawn": 0, "skipped": {},
          "displacements": 0, "disp_by_power": {}, "brush_entity_models_drawn": 0, "flipped_to_ccw": 0}

    if pool():
        used = np.unique(bsp.texinfo["texdata"][[i for i in np.unique(bsp.faces["texinfo"]) if i >= 0 and not bsp.texinfo["flags"][i] & SKIP_FLAGS]])
        mats.ahead([n for n in (bsp.texname(int(t)) for t in used) if not n.lower().startswith("tools/")])

    def skip(why):
        st["skipped"][why] = st["skipped"].get(why, 0) + 1

    def add_face(fi, offset=None, rot=None, into=None, panel=False, own=()):
        f = bsp.faces[fi]
        if f["texinfo"] < 0:
            return skip("no texinfo")
        ti = bsp.texinfo[f["texinfo"]]
        if ti["flags"] & SKIP_FLAGS:
            fl = int(ti["flags"])
            for nm in ("SKY", "SKY2D", "NODRAW", "SKIP", "HINT", "TRIGGER"):
                if fl & SURF[nm]:
                    return skip("flag " + nm)
        name = bsp.texname(ti["texdata"])
        ln = name.lower()
        if ln.startswith("tools/") and ln != "tools/toolsblack":
            st.setdefault("tool_materials_skipped", {})
            st["tool_materials_skipped"][ln] = st["tool_materials_skipped"].get(ln, 0) + 1
            return skip("tool material")
        if keep is not None and offset is None:
            why = keep.face(fi)
            if why:
                return skip(why)
        if f["dispinfo"] >= 0:
            return skip("displacement base face (drawn as displacement)")
        g = face_geometry(bsp, fi, offset, rot)
        if g is None:
            return skip("degenerate")
        inf = mats.get(name, bsp.texdata[int(ti["texdata"])]["refl"])
        if panel and not panels.see_through(inf):
            return skip("fade panel of a func_areaportalwindow")
        if inf.get("additive"):   # hl2fix: added light is black where it adds nothing; Vodka has no additive draw yet
            st.setdefault("additive_faces_left_out", {})
            st["additive_faces_left_out"][name] = st["additive_faces_left_out"].get(name, 0) + 1
            if offset is None:
                st.setdefault("_left_out_faces", []).append(fi)
            per_fx.setdefault((name, int(ti["texdata"])) + own, []).append(g[:4])
            return skip("additive material (effects pass)")
        if water is not None and offset is None and (inf.get("water") or inf.get("waterfog")):
            nz = float(bsp.planes[f["plane"]]["n"][2])
            kind = "fog" if inf.get("waterfog") else ("top" if nz > 0.9 and "beneath" not in name.lower() else
                                                       "under" if nz < -0.9 else "other")
            P = g[0]
            area = 0.5 * float(np.linalg.norm(np.cross(P[g[3][:, 1]] - P[g[3][:, 0]], P[g[3][:, 2]] - P[g[3][:, 0]]), axis=1).sum()) * INCH * INCH
            wat.append({"fi": fi, "name": name, "key": (name, int(ti["texdata"])), "g": g[:4], "kind": kind, "P": P, "area": area})
        else:
            (per_mat if into is None else into).setdefault((name, int(ti["texdata"])) + own, []).append(g[:4])
        st["faces_drawn"] += 1
        if offset is None:
            st.setdefault("_drawn_faces", []).append(fi)
        st["flipped_to_ccw"] += g[4]

    m0 = bsp.models[0]
    for fi in range(m0["firstface"], m0["firstface"] + m0["numfaces"]):
        add_face(fi)
    for mi, org, ang, cls, ei in brush_entity_models(ents):
        if mi <= 0 or mi >= len(bsp.models):
            continue
        m = bsp.models[mi]
        if keep is not None:
            why = keep.entmodel(mi, org)
            if why:
                st["brush_entity_models_dropped"] = st.get("brush_entity_models_dropped", 0) + 1
                skip(why + " (brush entity %s)" % cls); continue
        ent = ents[ei]
        if ent.get("rendermode", "0").strip() == "10":   # hl2fix: kRenderNone, never drawn in the game (collision only)
            st.setdefault("brush_entities_not_rendered", []).append({"model": "*%d" % mi, "class": cls,
                "targetname": ent.get("targetname"), "faces": int(m["numfaces"])})
            skip("brush entity with rendermode 10 (not drawn in game)"); continue
        lk = seen.get(ei)
        if lk == "gone":   # see-through all the way: as mode 10, and as solid as before
            st.setdefault("brush_entities_gone", []).append({"model": "*%d" % mi, "class": cls, "targetname": ent.get("targetname"), "faces": int(m["numfaces"])})
            skip("brush entity at renderamt 0 (not drawn in game)"); continue
        if lk: st["brush_entities_with_a_look"] = st.get("brush_entities_with_a_look", 0) + 1
        rot = angle_matrix(*ang) if any(ang) else None
        for fi in range(m["firstface"], m["firstface"] + m["numfaces"]):
            add_face(fi, org, rot, per_part.setdefault(pid[ei], {}) if ei in pid else None, ei in fade, (None, lk, ei) if lk else ())   # its own draw, so the drawer can lay far ones before near ones
        st["brush_entity_models_drawn"] += 1

    if fade or faded:
        st["fade_panels"] = {"not_drawn": len(fade), "drawn_all_the_same": [[ents[w].get("target"), why] for _, w, why in faded]}
        log("fade panels: %d not drawn, %d drawn all the same %s" % (len(fade), len(faded), sorted({why for _, _, why in faded}) or ""))

    disp_list = []
    alpha_used = 0
    for di in range(len(bsp.dispinfo)):
        if keep is not None and keep.disp(di):
            skip(keep.disp(di) + " (displacement)"); continue
        g = disp_geometry(bsp, di, log, transpose)
        if g is None:
            continue
        pos, uv, vn, tri, power, fi, alpha, base = g
        ti = bsp.texinfo[bsp.faces[fi]["texinfo"]]
        name = bsp.texname(ti["texdata"])
        tdi = int(ti["texdata"])
        inf = mats.get(name, bsp.texdata[tdi]["refl"])
        if inf.get("blend_second_texture") and (alpha > 0).any():
            # blended terrain (WorldVertexTransition): alpha 0 = $basetexture, 255 = $basetexture2. glTF has no
            # two-texture blend, so each triangle takes the texture its corners mostly ask for (hard edges, GUESS-level
            # look, but the right texture in the right place instead of only the first one).
            second = np.asarray(alpha, np.float64)[tri].mean(1) > 127.5
            if second.any():
                per_mat.setdefault((name, tdi, 2), []).append((pos, uv, vn, tri[second]))
            if (~second).any():
                per_mat.setdefault((name, tdi), []).append((pos, uv, vn, tri[~second]))
            st["blend_triangles_texture2"] = st.get("blend_triangles_texture2", 0) + int(second.sum())
        else:
            per_mat.setdefault((name, tdi), []).append((pos, uv, vn, tri))
        disp_list.append((pos, power, base))
        st["displacements"] += 1
        st["disp_by_power"][str(power)] = st["disp_by_power"].get(str(power), 0) + 1
        alpha_used += int((alpha > 0).any())
    st["disp_with_blend_alpha"] = alpha_used
    st["disp_seams"] = seam_check(disp_list)
    if water is not None:   # hl2fix: decide the water now that the box of everything else drawn is known
        pts = [p[0] for parts in per_mat.values() for p in parts]
        A = np.concatenate([q[:, :2] for q in pts]) if pts else np.zeros((1, 2))
        bodies = water_bodies(wat, (A.min(0), A.max(0)))
        floors = water_top_raster(per_mat)   # for the flood check
        drop, st["water"] = water_decide(wat, bodies, water, log, floors)
        st["water"]["map_box_src_xy"] = [[round(float(v)) for v in A.min(0)], [round(float(v)) for v in A.max(0)]]
        for k, w in enumerate(wat):
            if k in drop:
                skip("water left out (%s)" % w["kind"])
                st["faces_drawn"] -= 1
                st["_drawn_faces"].remove(w["fi"])
                st.setdefault("_left_out_faces", []).append(w["fi"])
            else:
                per_mat.setdefault(w["key"], []).append(w["g"])

    # ---- glTF (hl2fix: one writer for the look and for the effects file)
    def emit(per_mat, out_path, fx=False, per_part={}):
        b = gltf.Builder()
        j = b.j
        tex_index = {}
        tri_total = vert_total = prims_total = 0
        lo = np.full(3, np.inf); hi = np.full(3, -np.inf)
        mat_ids = {}

        def material(key):
            nonlocal tex_index
            lk = key[3] if len(key) > 3 else None; key = key[:4]
            if key in mat_ids:
                return mat_ids[key]
            name, tdi, second = key[0], key[1], len(key) == 3
            inf = mats.get(name, bsp.texdata[tdi]["refl"])
            gm = {"name": name + (" [blend texture 2]" if second else ""),
                  "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.9}}
            tp = inf["texture"]
            if second:
                tp = "materials/" + inf["blend_second_texture"].replace("\\", "/").strip("/").lower()
                if not tp.endswith(".vtf"):
                    tp += ".vtf"
            whole = bool(lk and inf.get("alpha_is_mask") and inf["alpha"] == "OPAQUE" and render.through(gm, lk[0], inf.get("shader") in render.UNLIT))
            got = mats.png(tp, whole) if tp else None
            if got:
                tk = (tp, 1) if whole else tp
                if tk not in tex_index:
                    tex_index[tk] = b.image(got[0], os.path.basename(tp)[:-4] + ".png")
                gm["pbrMetallicRoughness"]["baseColorTexture"] = {"index": tex_index[tk]}
            else:
                r = inf["reflectivity"]
                gm["pbrMetallicRoughness"]["baseColorFactor"] = [r[0], r[1], r[2], 1.0]
            if inf.get("water"):
                gm["pbrMetallicRoughness"]["baseColorFactor"] = [0.12, 0.2, 0.22, 0.6]
                gm["pbrMetallicRoughness"].pop("baseColorTexture", None)
                gm["alphaMode"] = "BLEND"
            elif inf["alpha"] != "OPAQUE":
                gm["alphaMode"] = inf["alpha"]
                if inf["alpha"] == "MASK":
                    gm["alphaCutoff"] = 0.5
            if inf.get("double_sided"):
                gm["doubleSided"] = True
            if fx:   # hl2fix: effects file: glTF has no additive mode, so say it in extras (Vodka ignores extras today)
                gm["extras"] = {"blend": "additive", "unlit": inf.get("shader") == "unlitgeneric", "source_vmt": inf.get("vmt"),
                                "source_shader": inf.get("shader")}
                gm.pop("alphaMode", None); gm.pop("alphaCutoff", None)
            if lk and not inf.get("water"):
                render.apply(gm, lk, inf.get("shader") in render.UNLIT)
            j["materials"].append(gm)
            mat_ids[key] = len(j["materials"]) - 1
            return mat_ids[key]

        def primitives(key, parts):
            nonlocal tri_total, vert_total, prims_total, lo, hi
            mat_id = material(key)
            prims = []
            # pack parts into chunks of at most MAXV vertices
            chunk = []; cv = 0
            groups = []
            for part in parts:
                nv = len(part[0])
                if cv + nv > MAXV and chunk:
                    groups.append(chunk); chunk = []; cv = 0
                chunk.append(part); cv += nv
            if chunk:
                groups.append(chunk)
            for grp in groups:
                P = np.concatenate([g[0] for g in grp]); UV = np.concatenate([g[1] for g in grp])
                N = np.concatenate([g[2] for g in grp])
                offs = np.cumsum([0] + [len(g[0]) for g in grp])[:-1]
                T = np.concatenate([g[3] + o for g, o in zip(grp, offs)])
                pos = to_gl(P).astype(np.float32)
                ok = np.isfinite(pos).all(1)
                if not ok.all():   # a corner that isn't a number: its triangles go, the map stays
                    T = T[ok[T].all(1)]; pos[~ok] = pos[ok][0] if ok.any() else 0
                    if not len(T): continue
                nrm = (N @ C.T); nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
                lo = np.minimum(lo, pos.min(0)); hi = np.maximum(hi, pos.max(0))
                itype = np.uint16 if len(pos) <= 65535 else np.uint32
                prims.append({"attributes": {"POSITION": b.accessor(pos, "VEC3", 34962, minmax=True),
                                             "NORMAL": b.accessor(nrm.astype(np.float32), "VEC3", 34962),
                                             "TEXCOORD_0": b.accessor(UV.astype(np.float32), "VEC2", 34962)},
                              "indices": b.accessor(T.astype(itype).ravel(), "SCALAR", 34963), "material": mat_id})
                tri_total += len(T); vert_total += len(pos)
            prims_total += len(prims)
            return prims
        order = lambda pm: sorted(pm.items(), key=lambda kv: (kv[0][0].lower(), len(kv[0]), kv[0][4:]))
        groups_ = [(None, [kv]) for kv in order(per_mat)] + [("part:%d" % k, order(pm)) for k, pm in sorted(per_part.items()) if pm]
        for node, kvs in groups_:
            prims = [p for key, ps in kvs for p in primitives(key, ps)]
            nm = node or j["materials"][prims[0]["material"]]["name"]
            j["meshes"].append({"name": nm, "primitives": prims})
            j["nodes"].append({"name": nm, "mesh": len(j["meshes"]) - 1})
            j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
        size = b.write(out_path)
        return size, tri_total, vert_total, prims_total, tex_index, lo, hi

    if per_fx:   # hl2fix: the $additive faces, for a later additive pass (never loaded by today's Vodka)
        fxs = emit(per_fx, out_path[:-4] + "_effects_world.glb", True)
        st["effects_world_glb"] = {"file": os.path.basename(out_path[:-4] + "_effects_world.glb"), "bytes": fxs[0],
                                   "triangles": fxs[1], "draws": fxs[3]}
    size, tri_total, vert_total, prims_total, tex_index, lo, hi = emit(per_mat, out_path, per_part=per_part)
    st["parts_drawn"] = sorted(k for k, pm in per_part.items() if pm)
    st.update({"triangles": tri_total, "vertices": vert_total, "materials": len({k[:2] for pm in [per_mat, *per_part.values()] for k in pm}),
               "material_slots_incl_blend_texture2": len(per_mat), "primitives": prims_total,
               "textures_embedded": len(tex_index), "glb_bytes": size,
               "bounds_m_gltf": [[round(float(x), 2) for x in lo], [round(float(x), 2) for x in hi]]})
    return st, mats.info
