"""goldfloor: what you stand on and bump into -> <map>.rfloor and <map>.rparts, in mapfloor.py's own formats (its writer is used as it is).
World and brush entities: their exact faces (a map file has no brushes, but its faces are exactly the edge between solid and air).
Clip brushes and faceless walls: only the engine's walking hull knows them. That hull is the solid grown by half a person's box, so a piece of it
with nothing solid behind it is cut out, shrunk back by the same box, and marked as player clip."""
import math, re
import numpy as np
import goldbsp as gb, mapfloor
from goldworld import is_sky, is_liquid, look_of

HALF = np.array([16.0, 16.0, 36.0])
NOT_SOLID = {"func_illusionary", "func_illusionary_toggle", "func_water", "func_ladder", "func_friction", "func_monsterclip", "func_clip", "trigger_cameratarget"}
PASSABLE = {"func_door": 8, "func_door_rotating": 8, "momentary_door": 8, "func_train": 8, "func_tracktrain": 8, "func_pendulum": 8, "func_rotating": 64, "func_rot_button": 1, "func_conveyor": 2, "momentary_rot_button": 0}


def solid_ent(e):
    c = e.get("classname", "").lower()
    if not gb.draws(c) or c in NOT_SOLID: return False
    if int(gb.num(e, "skin")) in (gb.EMPTY, gb.WATER, gb.SLIME, gb.LAVA, -16) and c in ("func_door", "func_wall", "func_train", "func_conveyor") and int(gb.num(e, "skin")) != gb.EMPTY: return False
    return not int(gb.num(e, "spawnflags")) & PASSABLE.get(c, 0)


class Floor(mapfloor.Floor):
    def poly(self, n, Q, extra=0):
        """One flat convex side: corners in metres (map axes), counter-clockwise from outside"""
        n = np.asarray(n, float); fl = mapfloor.kind_of(n[2]) | extra; ids = []
        for q in Q:
            i = self.vert(q)
            if not ids or i != ids[-1]: ids.append(i)
        if len(ids) > 1 and ids[0] == ids[-1]: ids.pop()
        if len(ids) < 3: return
        self.faces.append((n, float(n @ np.asarray(Q[0])), fl)); f = len(self.faces) - 1; V = self.verts; k = 0
        for t in range(1, len(ids) - 1):
            a, b, c = ids[0], ids[t], ids[t + 1]
            if len({a, b, c}) == 3 and np.linalg.norm(np.cross(np.subtract(V[b], V[a]), np.subtract(V[c], V[a]))) > 2e-6: self.tris.append((a, b, c, f, fl)); k += 1
        if not k: self.faces.pop()


def sides(b, first, count, off):
    """[(normal, corners in metres)] of faces that stop you"""
    out = []
    for fi in range(first, min(first + count, len(b.faces))):
        n = b.texname(fi)
        if b.bad_faces[fi] or is_sky(n) or is_liquid(n): continue
        out.append((b.normal(fi), ((b.points(fi) + off) * gb.UNIT)[::-1]))
    return out


def push(b, k, n, Q, out):
    """The pieces of a flat polygon that have solid just behind them (n = into the solid)"""
    todo = [(k, Q)]
    while todo:
        k, Q = todo.pop()
        if k < 0:
            if int(b.leafs[-1 - k]["contents"]) == gb.SOLID: out.append(Q)
            continue
        a = b.planes[int(b.nodes[k]["plane"])]; N, D = a["n"].astype(float), float(a["d"]); s = Q @ N - D
        if np.abs(s).max() < 0.05: todo.append((int(b.nkids[k][0 if n @ N > 0 else 1]), Q)); continue
        for side in (0, 1):
            t = s if side == 0 else -s
            if t.max() <= 0.05: continue
            if t.min() >= -0.05: todo.append((int(b.nkids[k][side]), Q)); continue
            P = []
            for i in range(len(Q)):
                j = (i + 1) % len(Q)
                if t[i] >= 0: P.append(Q[i])
                if (t[i] > 0 > t[j]) or (t[i] < 0 < t[j]): P.append(Q[i] + (Q[j] - Q[i]) * (t[i] / (t[i] - t[j])))
            if len(P) > 2: todo.append((int(b.nkids[k][side]), np.array(P)))


class Faces:
    """Is there a face of the map at this place? (faces of a flat plane, looked up by the plane)"""
    def __init__(self, b, first, count):
        self.by = {}
        for fi in range(first, min(first + count, len(b.faces))):
            if b.bad_faces[fi] or is_sky(b.texname(fi)) or is_liquid(b.texname(fi)): continue      # these are not in the collision: solid behind them still is
            n = b.normal(fi); P = b.points(fi); d = float(n @ P[0]); e = np.roll(P, -1, 0) - P; m = np.cross(n, e); l = np.linalg.norm(m, axis=1); ok = l > 1e-6; m = m[ok] / l[ok, None]; k = (m * P[ok]).sum(1); c = P.mean(0)
            s = np.sign(m @ c - k); s[s == 0] = 1; self.by.setdefault(self.key(n, d), []).append((n, d, m * s[:, None], k * s))

    @staticmethod
    def key(n, d):
        i = int(np.argmax(np.abs(n) > 0.35)); s = 1 if n[i] > 0 else -1; return (*(np.round(n * s, 1) + 0.0), round(d * s / 4))

    def at(self, n, p):
        d = float(n @ p); q = self.key(n, d); s = d if n[int(np.argmax(np.abs(n) > 0.35))] > 0 else -d
        for k in {round((s + x) / 4) for x in (-0.5, 0, 0.5)}:
            for N, D, m, e in self.by.get((*q[:3], k), ()):
                if abs(N @ p - D) < 0.6 and abs(N @ n) > 0.999 and (m @ p - e > -0.3).all(): return True
        return False


def places(P): c = P.mean(0); return [c, *(c + (P - c) * 0.8)]


def bare(b):
    """[(normal, corners in map units)]: solid sides of the world that no face shows (newer compilers leave the faces of see-nothing textures out)"""
    m = b.models[0]; S = [(np.array(n, float), np.array(P, float)) for _, _, c in b.cells(0, 0, lambda c: c not in (gb.SOLID, gb.SKY)) for n, _, P in c]
    if not S: return []
    pts = [places(P) for _, P in S]; own = np.repeat(np.arange(len(S)), [len(x) for x in pts]); X = np.concatenate([np.array(x) for x in pts]); N = np.array([n for n, _ in S])[own]; hit = b.contents_many(X + N * 0.4) == gb.SOLID; F = Faces(b, m.firstface, m.numfaces); out = []
    todo = {int(i) for i, p, n in zip(own[hit], X[hit], N[hit]) if not F.at(n, p)}
    for i in sorted(todo):
        n, P = S[i]; got = []; push(b, int(m.headnode[0]), n, P, got)
        for Q in got:
            q = places(Q); free = sum(not F.at(n, x) for x in q)
            if free: out.append((-n, Q[::-1]))
    return out


def bare_ent(b, mi, F):
    """The same for a brush entity: sides of its solid pieces without a face"""
    out = []
    for _, _, c in b.cells(mi, 0, lambda c: c == gb.SOLID):
        for n, _, P in c:
            n, P = np.array(n, float), np.array(P, float); q = np.array(places(P))
            if (b.contents_many(q + n * 0.4, 0, mi) == gb.SOLID).all(): continue
            if sum(F.at(n, x) for x in q) < len(q): out.append((n, P))
    return out


def clips(b, most=60000):
    """[(normal, corners in map units)] of walls that only the walking hull has"""
    m = b.models[0]; C = b.cells(0, 1, box=(m.mins - 40, m.maxs + 40), most=most); F = [(ci, k) for ci, (_, _, c) in enumerate(C) for k in range(len(c))]
    if not F: return [], 0
    N = np.array([C[c][2][k][0] for c, k in F]); mid = []; pts = []; own = []
    for i, (c, k) in enumerate(F):
        P = np.array(C[c][2][k][2]); o = P.mean(0); mid.append(o)
        for q in (o, *(o + (P - o) * 0.6)): pts.append(q); own.append(i)
    pts, own = np.array(pts), np.array(own); bare = b.contents_many(pts + N[own] * 0.6, 1); open_ = (bare != gb.SOLID) & (bare != gb.SKY)
    pts, own = pts[open_], own[open_]; known = np.zeros(len(pts), bool)
    g = [np.linspace(-1, 1, k) for k in (5, 5, 7)]; L = np.stack(np.meshgrid(*g, indexing="ij"), -1).reshape(-1, 3) * (HALF + 0.5)
    key = np.round(N[own], 3); u, inv = np.unique(key, axis=0, return_inverse=True); inv = inv.ravel()
    for j, n in enumerate(u):
        sel = np.nonzero(inv == j)[0]; s = L @ n; near = L[s <= s.min() * 0.72 if s.min() < 0 else s <= 0]
        for a in range(0, len(sel), 4000):
            q = sel[a:a + 4000]; hit = np.zeros(len(q), bool)
            for deep in (1.5, 5.0, 11.0):
                if hit.all(): break
                r = ~hit; X = (pts[q][r][:, None] + near[None] - n * deep).reshape(-1, 3); c = b.contents_many(X); hit[r] |= ((c == gb.SOLID) | (c == gb.SKY)).reshape(r.sum(), -1).any(1)
            known[q] = hit
    bad = np.zeros(len(F), int); np.add.at(bad, own[~known], 1); seen = np.bincount(own, minlength=len(F)); lone = {i for i in np.nonzero((bad > 0) & (bad * 2 >= seen))[0]}; bare_faces = set(own.tolist())
    by, first = {}, {}
    for i, (c, k) in enumerate(F): first.setdefault(c, i)
    for i in lone: by.setdefault(F[i][0], []).append(i)
    out = []
    for c, fs in by.items():
        cell = C[c][2]; small = cell
        for k in range(len(cell)):
            if first[c] + k in bare_faces and small:
                n, d, _ = cell[k]; small = gb.cut(small, n, d - float(np.abs(n) @ HALF))[1]
        if not small: continue
        want = [cell[F[i][1]] for i in fs]
        for n, d, P in small:
            if any(np.dot(n, w[0]) > 0.999 and abs(d - (w[1] - float(np.abs(w[0]) @ HALF))) < 0.05 for w in want): out.append((np.array(n), np.array(P)))
    return out, len(C)


def build(b, game, rfloor, rparts, crc, size, log=print, clip=True):
    fl = Floor(); st = {}
    m = b.models[0]
    for n, Q in sides(b, m.firstface, m.numfaces, 0.0): fl.poly(n, Q)
    st["world_tris"] = len(fl.tris); st["entity_tris_without_faces"] = 0
    for n, P in bare(b): fl.poly(n, P * gb.UNIT, mapfloor.SEE)
    st["world_tris_without_faces"] = len(fl.tris) - st["world_tris"]; pid = gb.part_ids(b.ents); parts = {}; fixed = 0
    for i, e in enumerate(b.ents):
        mi = gb.model_of(e)
        if not 0 < mi < len(b.models) or not solid_ent(e): continue
        M = b.models[mi]; S = sides(b, M.firstface, M.numfaces, np.array(gb.vec(e.get("origin"))))
        for n, P in bare_ent(b, mi, Faces(b, M.firstface, M.numfaces)): S.append((n, (P + np.array(gb.vec(e.get("origin")))) * gb.UNIT)); st["entity_tris_without_faces"] += len(P) - 2
        if not S: continue
        if i in pid: parts.setdefault(pid[i], []).extend((Q, np.array([[0, t, t + 1] for t in range(1, len(Q) - 1)])) for _, Q in S)
        else:
            fixed += 1; see = mapfloor.SEE if look_of(e)[0] in ("glass", "light", "hidden") else 0
            for n, Q in S: fl.poly(n, Q, see)
    st["fixed_ents"], st["ent_tris"] = fixed, len(fl.tris) - st["world_tris"] - st["world_tris_without_faces"]
    if clip:
        try:
            k = len(fl.tris); C, cells = clips(b)
            for n, P in C:
                area = np.linalg.norm(np.cross(P - P[0], np.roll(P, -1, 0) - P[0]).sum(0)) / 2 * gb.UNIT ** 2
                if area > 0.02: fl.poly(n, P * gb.UNIT, mapfloor.CLIP)
            st["clip_tris"], st["hull_pieces"] = len(fl.tris) - k, cells
        except ValueError as e: st["clip_tris"], st["clip_left_out"] = 0, str(e)
    starts = [e for e in b.ents if e.get("classname") == "info_player_start"] + [e for e in b.ents if e.get("classname", "").startswith("info_player_") and e.get("classname") != "info_player_start"]
    for e in starts:
        o = gb.vec(e.get("origin")); fl.spawns.append((o[0] * gb.UNIT, o[1] * gb.UNIT, (o[2] - 36) * gb.UNIT, gb.angles(e)[1]))
    st.update(fl.write(rfloor, game[:31], b.name if re.fullmatch(r"[A-Za-z0-9_.-]+", b.name) else gb.safe(b.name), crc, size)); st.update(mapfloor.write_parts(rparts, parts)); return st


class Ground:
    """Triangles to stand on, map-local GTA metres: from the two files' own content"""
    def __init__(self, rfloor, rparts):
        import struct
        r = mapfloor.read(rfloor); V = r["verts"].astype(float) - np.array(r["shift"], float); T = r["tris"]; t = V[T[:, :3]]; t = np.stack([-t[..., 1], t[..., 0], t[..., 2]], -1); fl = T[:, 3] >> 24
        d = open(rparts, "rb").read(); at = len(mapfloor.PARTS_MAGIC); n, k = struct.unpack_from("<2I", d, at); p = np.frombuffer(d, "<f4", k * 9, at + 8 + 36 * n).reshape(-1, 3, 3).astype(float)
        self.world = t[(fl & mapfloor.CLIP) == 0]; self.parts = p; a = np.concatenate([self.world, p]); n = np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]); n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12); self.t = a[n[:, 2] > 0.6]

    def under(self, x, y, z, up=0.5):
        t = self.t; m = (t[:, :, 0].min(1) <= x) & (t[:, :, 0].max(1) >= x) & (t[:, :, 1].min(1) <= y) & (t[:, :, 1].max(1) >= y); best = None
        for a, b, c in t[m]:
            d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(d) < 1e-12: continue
            u = ((b[1] - c[1]) * (x - c[0]) + (c[0] - b[0]) * (y - c[1])) / d; v = ((c[1] - a[1]) * (x - c[0]) + (a[0] - c[0]) * (y - c[1])) / d
            if min(u, v, 1 - u - v) < -1e-4: continue
            h = u * a[2] + v * b[2] + (1 - u - v) * c[2]
            if h <= z + up and (best is None or h > best): best = float(h)
        return best
