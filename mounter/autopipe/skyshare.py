"""How much of a map lies under open sky or has it in plain sight: measured on the map's own faces and terrain, numpy only, a few seconds. Places are spread
evenly by area over the floors a player fits on; from each one rays go up and out, and what a ray meets first is sky or it isn't (panes and water are looked
through). Big scenery nobody walks on would count too much, so the same is asked near the things the map's maker put there for the player (starts, items,
people, their paths, doors) and, on a map for many, round the places they start at (a house whose players all start in its yard); the biggest share is the
map's: a map is indoor only when all of them say so.
  of(bsp, ents)     a Source map (bspmount_ws.bsp.BSP, loaded)     gold(bsp)     a GoldSource map (goldbsp.BSP)
Both -> {"share", "all", "near": 0..1, "places": how many, "start": 0..1 on a map for many} or None when it can't be told."""
import re
import numpy as np
from bspmount_ws.nums import floats

PLACES, EYE, HEAD = 2500, 56.0, 72.0   # units: where the eyes are over the floor, how much room a player needs
RINGS = ((90, 1), (68, 6), (45, 8), (25, 10), (10, 10))   # degrees over the horizon, rays
SEES = 0.05                            # a place has the sky in sight when this much of the half ball over it is sky
FAR, HIGH = 350.0, 160.0               # units: "near" a thing
PLAY = re.compile(r"item_|weapon_|ammo_|npc_|monster_|info_player|info_landmark|info_node|info_hint|prop_physics|prop_door|func_button|ai_goal|scripted_seq|path_corner")
MANY = 8                               # starts: from so many on it is a map for many
NO_FLOOR = re.compile(r"(^|/)(tools/|black$)", re.I)   # black boxes: rooms of a story scene or the end of the map, not a place to be
NO_WALL = re.compile(r"trigger|func_(door|movelinear|tracktrain|train|plat|areaportal|occluder|dustcloud|dustmotes|smokevolume|precipitation|water|ladder|illusionary$|button|rot_button|rotating|tank|physbox|useableladder|clip|vehicleclip|buyzone|bomb|hostage)|env_|momentary")


def rays():
    """Directions, and how much of the half ball each stands for"""
    D, W = [], []; e = [np.sin(np.radians(x)) for x, _ in RINGS]
    edge = [1.0] + [(a + b) / 2 for a, b in zip(e, e[1:])] + [0.0]
    for k, (el, n) in enumerate(RINGS):
        a = np.arange(n) * 2 * np.pi / n + k * 0.4; c = np.cos(np.radians(el))
        D.append(np.stack([np.cos(a) * c, np.sin(a) * c, np.full(n, e[k])], 1)); W += [(edge[k] - edge[k + 1]) / n] * n
    return np.concatenate(D), np.array(W)


def first(P, T, d):
    """For every point the first triangle along d (d goes up): (its index or -1, how far up). Slanted so that d is straight up, then it is a flat problem."""
    s = d[:2] / d[2]; W, H = np.full(len(P), -1), np.full(len(P), np.inf)
    q = P[:, :2] - P[:, 2:] * s; t = T[:, :, :2] - T[:, :, 2:] * s; lo, hi = t.min(1), t.max(1); low = T[:, :, 2].max(1) > P[:, 2].min()
    cr = lambda e, f: e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]
    for mine in np.array_split(np.argsort(q[:, 1], kind="stable"), 12):   # in strips, so that few points are asked about each triangle
        if not len(mine): continue
        mine = mine[np.argsort(q[mine, 0], kind="stable")]; x0 = q[mine]; z = P[mine, 2]
        tri = np.flatnonzero(low & (hi[:, 1] >= x0[:, 1].min()) & (lo[:, 1] <= x0[:, 1].max()))
        a = np.searchsorted(x0[:, 0], lo[tri, 0], "left"); n = np.searchsorted(x0[:, 0], hi[tri, 0], "right") - a
        k = n > 0; tri, a, n = tri[k], a[k], n[k]; c = np.cumsum(n); i = 0
        while i < len(tri):   # in blocks of a million pairs
            k = max(i + 1, int(np.searchsorted(c, (c[i - 1] if i else 0) + 1000000, "right"))); m = n[i:k]
            tr = np.repeat(tri[i:k], m); pt = np.arange(len(tr)) - np.repeat(np.cumsum(m) - m, m) + np.repeat(a[i:k], m); i = k
            v = x0[pt, 1]; m = (v >= lo[tr, 1]) & (v <= hi[tr, 1]); tr, pt = tr[m], pt[m]
            A, B, C = t[tr, 0], t[tr, 1], t[tr, 2]; x = x0[pt]
            det = cr(B - A, C - A); ok = np.abs(det) > 1e-6; det = np.where(ok, det, 1)
            w1 = cr(x - A, C - A) / det; w2 = cr(B - A, x - A) / det
            h = T[tr, 0, 2] * (1 - w1 - w2) + T[tr, 1, 2] * w1 + T[tr, 2, 2] * w2 - z[pt]
            ok &= (w1 >= -1e-6) & (w2 >= -1e-6) & (w1 + w2 <= 1 + 1e-6) & (h > 0.01); tr, pt, h = tr[ok], mine[pt[ok]], h[ok]
            o = np.lexsort((h, pt)); tr, pt, h = tr[o], pt[o], h[o]; o = np.r_[True, pt[1:] != pt[:-1]][:len(pt)]; tr, pt, h = tr[o], pt[o], h[o]
            m = h < H[pt]; H[pt[m]] = h[m]; W[pt[m]] = tr[m]
    return W, H


def look(T, sky, floor, good, ents):
    """T: triangles (n, 3, 3), corners any way round; sky, floor: which are sky, which can be stood on; good(points): which are in the map proper"""
    if not sky.any():
        return {"share": 0.0, "all": 0.0, "near": 0.0, "places": 0}
    a = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1) / 2 * floor
    if not a.sum() > 0:
        return None
    rng = np.random.default_rng(1); c = np.cumsum(a); got = []
    for _ in range(6):   # until there are enough that a player fits in: under a big box or inside a wall nobody stands
        f = np.searchsorted(c, (np.arange(PLACES) + rng.random(PLACES)) / PLACES * c[-1], "right").clip(0, len(T) - 1)
        r = rng.random((PLACES, 2)); r = np.where(r.sum(1, keepdims=True) > 1, 1 - r, r)
        P = T[f, 0] + (T[f, 1] - T[f, 0]) * r[:, :1] + (T[f, 2] - T[f, 0]) * r[:, 1:]
        P[:, 2] += 1; P = P[good(P + [0, 0, 8])]
        if len(P):
            who, h = first(P, T, np.array([0, 0, 1.0])); got.append(P[(h > HEAD) & (who >= 0)])
        if sum(map(len, got)) >= PLACES / 2: break
    P = np.concatenate(got) if got else np.zeros((0, 3))
    if len(P) < 100:
        return None
    near = np.zeros(len(P), bool); start = near.copy(); starts = 0
    for e in ents:
        if e.get("origin") and PLAY.match(e.get("classname", "").lower()):
            q = np.array(floats(e["origin"])); here = (np.abs(P[:, 2] - q[2]) < HIGH) & (((P[:, :2] - q[:2]) ** 2).sum(1) < FAR * FAR); near |= here
            if e["classname"].lower().startswith("info_player"): start |= here; starts += 1
    P = P + [0, 0, EYE]; D, W = rays(); part = np.zeros(len(P))
    for d, w in zip(D, W):
        who, _ = first(P, T, d); part += w * (sky[who] & (who >= 0))
    out = part >= SEES; every = float(out.mean()); close = float(out[near].mean()) if near.sum() >= 50 else every
    if PEEK is not None: PEEK.update(P=P, part=part, near=near)
    r = {"share": round(max(every, close), 3), "all": round(every, 3), "near": round(close, 3), "places": len(P)}
    if starts >= MANY and start.sum() >= 30:
        r["start"] = round(float(out[start].mean()), 3); r["share"] = max(r["share"], r["start"])
    return r


PEEK = None   # a dict here gets the places, for plans and tests


def faces_of(first_edge, count, corner):
    """Fans: (face of each triangle, corner numbers)"""
    n = np.maximum(count - 2, 0); f = np.repeat(np.arange(len(n)), n); k = np.arange(len(f)) - np.repeat(np.cumsum(n) - n, n)
    b = first_edge[f]
    return f, np.stack([corner[b], corner[b + k + 1], corner[b + k + 2]], 1)


def of(bsp, ents):
    from bspmount_ws.world import disp_geometry
    F = bsp.faces; se = bsp.surfedges; V = bsp.verts.astype(float)
    corner = np.where(se >= 0, bsp.edges[np.abs(se), 0], bsp.edges[np.abs(se), 1]).astype(np.int64)
    fl = np.where(F["texinfo"] >= 0, bsp.texinfo["flags"][F["texinfo"]], 0x80)
    move = np.zeros((len(F), 3)); have = np.zeros(len(F), bool); wall = {0: (0, 0, 0)}
    for e in ents:
        m = str(e.get("model", ""))
        if m[:1] == "*" and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models) and not NO_WALL.search(e.get("classname", "").lower()):
            wall[int(m[1:])] = floats(e.get("origin"))
    for m, o in wall.items():
        q = bsp.models[m]; s = slice(int(q["firstface"]), int(q["firstface"]) + int(q["numfaces"])); have[s] = True; move[s] = o
    have &= ((fl & 0x3D0) == 0) | ((fl & 6) > 0)   # see-through, not drawn, hint, skip and trigger are no wall
    have &= (fl & 8) == 0                          # nor is water
    f, c = faces_of(F["firstedge"].astype(np.int64), F["numedges"].astype(np.int64), corner)
    ok = have[f] & (F["dispinfo"][f] < 0); f, c = f[ok], c[ok]
    T = V[c] + move[f][:, None]; sky = (fl[f] & 6) > 0
    up = bsp.planes["n"][F["plane"][f], 2]   # here "side" says nothing about the way a face looks (GoldSource: it does)
    dark = np.array([bool(NO_FLOOR.search(x)) for x in bsp.texnames])
    floor = (up >= 0.7) & ~sky & ~dark[bsp.texdata["name"][bsp.texinfo["texdata"][F["texinfo"][f]]]]
    more = []
    for di in range(len(bsp.dispinfo)):
        fi = int(bsp.dispinfo[di]["mapface"])
        g = disp_geometry(bsp, di, lambda s: None) if have[fi] else None
        if g is not None: more.append(g[0][g[3]])
    if more:
        M = np.concatenate(more); n = np.cross(M[:, 1] - M[:, 0], M[:, 2] - M[:, 0]); n = n[:, 2] / np.maximum(np.linalg.norm(n, axis=1), 1e-9)
        T = np.concatenate([T, M]); sky = np.r_[sky, np.zeros(len(M), bool)]; floor = np.r_[floor, n >= 0.7]
    area = bsp.leafs["areaflags"].astype(int) & 0x1FF
    cam = [e for e in ents if e.get("classname") == "sky_camera" and e.get("origin")]
    leaf = lambda P: walk(P, bsp.nodes["children"].astype(np.int64), bsp.planes["n"].astype(float)[bsp.nodes["plane"]], bsp.planes["d"].astype(float)[bsp.nodes["plane"]], int(bsp.models[0]["headnode"]))
    small = {int(x) for x in area[leaf(np.array([floats(e["origin"]) for e in cam]))]} - {0} if cam else set()   # the small far-away scenery round the sky camera
    home = [floats(e["origin"]) for e in ents if e.get("classname", "").lower().startswith("info_player") and e.get("origin")]
    if small and home: small -= {int(x) for x in area[leaf(np.array(home) + [0, 0, 8])]}   # a camera left behind in the map proper hides nothing

    def good(P):
        l = leaf(P); return ((bsp.leafs["contents"][l] & 1) == 0) & ~np.isin(area[l], list(small))
    return look(T, sky, floor, good, ents)


def walk(P, kids, n, d, head):
    """The leaf each point is in"""
    k = np.full(len(P), head, np.int64)
    while (k >= 0).any():
        i = np.flatnonzero(k >= 0); j = k[i]; k[i] = kids[j, np.where((P[i] * n[j]).sum(1) >= d[j], 0, 1)]
    return -1 - k


def gold(b):
    names = np.array([t["name"].lower() for t in b.tex] + [""]); F = b.faces; have = np.zeros(len(F), bool); move = np.zeros((len(F), 3)); wall = {0: (0, 0, 0)}
    for e in b.ents:
        m = str(e.get("model", ""))
        if m[:1] == "*" and m[1:].isdigit() and 0 < int(m[1:]) < len(b.models) and not NO_WALL.search(e.get("classname", "").lower()) and str(e.get("rendermode", "0")).strip() in ("", "0", "4"):
            wall[int(m[1:])] = floats(e.get("origin"))
    for m, o in wall.items():
        q = b.models[m]; s = slice(q.firstface, q.firstface + q.numfaces); have[s] = True; move[s] = o
    have &= ~b.bad_faces; fc = np.where(b.bad_faces, 0, F["texinfo"]); tx = b.texinfo["tex"][fc]; tx = np.where((tx >= 0) & (tx < len(b.tex)), tx, len(b.tex)); nm = names[tx]
    isky = nm == "sky"; have &= ~(np.char.startswith(nm, "!") | np.char.startswith(nm, "*") | np.isin(nm, ["aaatrigger", "clip", "null", "origin", "hint", "skip"]))
    f, c = faces_of(F["firstedge"].astype(np.int64), np.where(have, F["numedges"], 0).astype(np.int64), b._v)
    T = b.vertices.astype(float)[c] + move[f][:, None]; sky = isky[f]
    up = b.planes["n"][F["plane"][f], 2] * np.where(F["side"][f] > 0, -1, 1)
    pl = b.nodes["plane"]; leaf = lambda P: walk(P, b.nkids, b.planes["n"].astype(float)[pl], b.planes["d"].astype(float)[pl], b.models[0].headnode[0])
    return look(T, sky, (up >= 0.7) & ~sky & ~(nm == "black")[f], lambda P: ~np.isin(b.leafs["contents"][leaf(P)], (-2, -6)), b.ents)
