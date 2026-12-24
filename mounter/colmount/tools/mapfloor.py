"""mapfloor.py: a Source map (.bsp) -> <name>.rfloor, the hidden floor's input for the sandbox's mounted maps (mounted.h).

    python -I mapfloor.py <map name | path\\to\\map.bsp> [--out DIR] [--game DIR]...
    python -I mapfloor.py --tiny [--out DIR]            the generated test map (40 x 40 m floor, walls, ramp, stairs, a gap)
    python -I mapfloor.py --check <file.rfloor>          read one back and print what it holds

Only the SOLID collision goes in, as the game has it: every world brush the player bumps into (contents SOLID, WINDOW, GRATE, PLAYERCLIP,
MOVEABLE), cut into triangles, the displacement terrain, the sides of the sky shell (they keep you in the map; flag 16, invisible), static props
(their own .phy hulls, or their box), and brush entities and fixed props that never move. Left out: brushes that don't stop the player (triggers,
hint, skip, area portals, NPC-only clip, water), the 3D skybox room, and brush faces buried inside another brush.
What moves or can break (doors, lifts, buttons, breakables...: solids.is_part, or the parts of <map>.ents.json) is not in it: with an .ents.json
it goes to <map>.rparts (write_parts), so a moved door leaves no invisible one behind.
Nothing of the look. The map's files are only read (Steam folders are never written to).
Output goes to --out (default: ..\\maps beside this tools folder). The files are the user's own: never in a repo, pack or online.

FILE FORMAT "RYKERS MOUNTFLOOR 1" (all numbers little-endian; metres; GTA axes: x east, y north, z up, which are Source's axes):
  20 bytes  the text line "RYKERS MOUNTFLOOR 1\\n"
  160 bytes header:
            char[32] game ("hl2", "garrysmod", "test"; NUL-padded ASCII)
            char[64] map  (file name without .bsp; NUL-padded ASCII [A-Za-z0-9_.-])
            uint32   bsp_crc32 (zlib CRC-32 of the whole .bsp file: the "checksum" friends compare)
            uint32   bsp_bytes
            float[3] lo, float[3] hi   (bounds of all triangles, map frame)
            float[3] shift             (map frame = Source position in metres + shift: x/y centred, lowest walkable floor at z 0)
            uint32   n_spawns, n_verts, n_faces, n_tris, flags (0)
  n_spawns x {float x, y, z, yaw}       player starts (feet), yaw in degrees counter-clockwise from +x (Source's yaw)
  n_verts  x {float x, y, z}
  n_faces  x {float nx, ny, nz, d; uint32 flags}   a flat face: n.p = d on it, n points out of the solid (a brush side, or a
                                                   flat patch of terrain within 3 cm)
  n_tris   x {uint32 a, b, c; uint32 face | flags << 24}   counter-clockwise seen from the front (the face's normal side)
  uint32   CRC-32 of every byte before it
  Flags (face and triangle): 1 walkable (n.z >= 0.7, Source's 45.6 degrees), 2 wall (-0.7 < n.z < 0.7), 4 ceiling (n.z <= -0.7),
  8 terrain (displacement), 16 player clip (invisible, no SOLID), 32 see-through (WINDOW or GRATE).
  Limits (here and in the mod): at most 400,000 triangles, 1,200,000 vertices, 64 spawns, coordinates within 16,384 m.
"""
import os, sys, struct, zlib, math, time, argparse
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80

HERE = os.path.dirname(os.path.abspath(__file__))
W = os.environ.get("MAPFLOOR_OUT") or HERE   # nothing is written outside it from the command line
AG = os.path.dirname(os.path.dirname(HERE))
MOUNTMAPS = os.path.join(AG, "mountmaps")
if not os.path.isdir(os.path.join(MOUNTMAPS, "bspmount")):  # not in the mod's own folder: hl2sky's reader has the same functions
    MOUNTMAPS = os.path.join(AG, "hl2sky")
sys.dont_write_bytecode = True          # never a __pycache__ in bspmount / hl2mount (not ours)
sys.path.insert(2, os.environ.get("AUTOPIPE") or os.path.join(AG, "autopipe"))   # bspmount_ws, hl2mount, epgames
sys.path.insert(3, HERE)
import numpy as np                        # noqa: E402

MAGIC = b"RYKERS MOUNTFLOOR 1\n"
HEAD = struct.Struct("<32s64sII3f3f3f5I")
MAX_TRIS, MAX_VERTS, MAX_SPAWNS, MAX_COORD = 400_000, 1_200_000, 64, 16384.0
INCH = 0.0254
WALK, WALL, CEIL, TERRAIN, CLIP, SEE = 1, 2, 4, 8, 16, 32
SOLID, WINDOW, GRATE, MOVEABLE, PLAYERCLIP = 0x1, 0x2, 0x8, 0x4000, 0x10000
PLAYER_SOLID = SOLID | WINDOW | GRATE | PLAYERCLIP | MOVEABLE


def kind_of(nz):
    return WALK if nz >= 0.7 else CEIL if nz <= -0.7 else WALL


# ---------------------------------------------------------------- convex brushes -> faces
def polytope(n, d, eps=1e-4):
    """Corners of {p: n.p <= d} (metres). Brute force over plane triples; brushes have few planes."""
    import itertools
    k = len(n)
    if k < 4:
        return np.zeros((0, 3))
    tr = np.array(list(itertools.combinations(range(k), 3)))
    A, B = n[tr], d[tr]
    det = np.linalg.det(A)
    ok = np.abs(det) > 1e-9
    A, B = A[ok], B[ok]
    if not len(A):
        return np.zeros((0, 3))
    P = np.linalg.solve(A, B[..., None])[..., 0]
    P = P[(P @ n.T <= d + 2e-3).all(1)]
    if not len(P):
        return P
    return np.unique(np.round(P, 4), axis=0)


def brush_faces(n, d):
    """Real faces of a convex brush: [(normal, d, ordered corners)], corners counter-clockwise seen from outside."""
    P = polytope(n, d)
    if len(P) < 4 or np.ptp(P, axis=0).min() < 1e-3:
        return []
    out = []
    for i in range(len(n)):
        on = np.where(np.abs(P @ n[i] - d[i]) < 2e-3)[0]
        if len(on) < 3:
            continue
        Q = P[on]
        c = Q.mean(0)
        u = Q[0] - c
        if np.linalg.norm(u) < 1e-9:
            continue
        u /= np.linalg.norm(u)
        v = np.cross(n[i], u)
        Q = Q[np.argsort(np.arctan2((Q - c) @ v, (Q - c) @ u))]
        area = 0.5 * np.linalg.norm(np.cross(Q - Q[0], np.roll(Q, -1, 0) - Q[0]).sum(0))
        if area > 1e-4:
            out.append((n[i], float(d[i]), Q))
    return out


class Brushes:
    """For culling faces buried in another brush: a 4 m grid of brush boxes."""
    def __init__(self, items, cell=4.0):
        self.items, self.cell, self.grid, self.box = items, cell, {}, {}
        for bi, (n, d, lo, hi) in enumerate(items):
            a, z = np.floor(lo / cell).astype(int), np.floor(hi / cell).astype(int)
            for ix in range(a[0], z[0] + 1):
                for iy in range(a[1], z[1] + 1):
                    for iz in range(a[2], z[2] + 1):
                        self.grid.setdefault((ix, iy, iz), []).append(bi)

    def inside_other(self, p, me, margin=0.004):
        for bi in self.grid.get(tuple(np.floor(p / self.cell).astype(int)), ()):
            if bi == me:
                continue
            n, d, lo, hi = self.items[bi]
            if (p >= lo - 1e-3).all() and (p <= hi + 1e-3).all() and (n @ p - d < -margin).all():
                return True
        return False

    def all_inside(self, S, me, margin=0.004):
        """inside_other() for many points of one face at once: is every one of them in another brush?"""
        C = np.floor(S / self.cell).astype(int)
        left = np.arange(len(S))
        while len(left):   # a cell of the grid at a time: a face touches few
            here = (C[left] == C[left[0]]).all(1)
            ids, left = left[here], left[~here]
            key = tuple(C[ids[0]])
            box = self.box.get(key)
            if box is None:
                bs = self.grid.get(key, ())
                box = self.box[key] = (bs, np.array([self.items[b][2] - 1e-3 for b in bs]).reshape(-1, 3), np.array([self.items[b][3] + 1e-3 for b in bs]).reshape(-1, 3))
            bs, lo, hi = box
            Q = S[ids]
            near = np.where((lo <= Q.max(0)).all(1) & (hi >= Q.min(0)).all(1))[0]
            for i in near:
                if bs[i] == me:
                    continue
                n, d, _, _ = self.items[bs[i]]
                m = np.where((Q >= lo[i]).all(1) & (Q <= hi[i]).all(1))[0]
                if not len(m):
                    continue
                v = (Q[m] @ n.T - d).max(1)
                hit = v < -margin
                for k in np.where(np.abs(v + margin) < 1e-9)[0]:   # on the edge of the rounding: as one point alone says
                    hit[k] = (n @ Q[m[k]] - d < -margin).all()
                if hit.any():
                    keep = np.ones(len(Q), bool)
                    keep[m[hit]] = False
                    Q = Q[keep]
                    if not len(Q):
                        break
            if len(Q):
                return False
        return True


# ---------------------------------------------------------------- terrain -> flat patches
def patches(pos, tri, tol=0.03, cos_tol=math.cos(math.radians(6))):
    """Split a displacement's triangles into flat patches: neighbours (sharing an edge) whose corners lie within `tol` of the
    seed's plane and whose normal is within 6 degrees. Returns [(normal, d, [triangle indices])]."""
    tn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
    ln = np.linalg.norm(tn, axis=1)
    good = ln > 1e-9
    tn[good] /= ln[good, None]
    edges = {}
    for t, (a, b, c) in enumerate(tri):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault((min(e), max(e)), []).append(t)
    nb = [[] for _ in range(len(tri))]
    for ts in edges.values():
        for x in ts:
            nb[x].extend(y for y in ts if y != x)
    done = np.zeros(len(tri), bool)
    done[~good] = True
    out = []
    for s in range(len(tri)):
        if done[s]:
            continue
        n0 = tn[s]
        d0 = float(n0 @ pos[tri[s, 0]])
        group, stack = [], [s]
        done[s] = True
        while stack:
            t = stack.pop()
            group.append(t)
            for u in nb[t]:
                if done[u] or tn[u] @ n0 < cos_tol:
                    continue
                if np.abs(pos[tri[u]] @ n0 - d0).max() > tol:
                    continue
                done[u] = True
                stack.append(u)
        out.append((n0, d0, group))
    return out


# ---------------------------------------------------------------- the floor
class Floor:
    def __init__(self):
        self.verts, self.vindex = [], {}
        self.faces, self.tris = [], []          # faces: (n, d, flags); tris: (a, b, c, face, flags)
        self.spawns = []
        self.stats = {"brushes": 0, "faces": 0, "faces_buried": 0, "brush_tris": 0, "terrain_tris": 0, "terrain_patches": 0}

    def vert(self, p):
        k = tuple(np.round(p, 4))
        i = self.vindex.get(k)
        if i is None:
            i = self.vindex[k] = len(self.verts)
            self.verts.append(k)
        return i

    def add_hull(self, P, T, extra=0):
        """One convex hull (corners in metres, triangles counter-clockwise from outside): flat triangles share a face."""
        N = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
        ln = np.linalg.norm(N, axis=1)
        faces = []
        for i in np.where(ln > 1e-7)[0]:
            n = N[i] / ln[i]
            d = float(n @ P[T[i, 0]])
            f = next((f for m, e, f in faces if m @ n > .9998 and abs(e - d) < .004), None)
            if f is None:
                f = len(self.faces)
                self.faces.append((n, d, kind_of(n[2]) | extra))
                faces.append((n, d, f))
            ids = [self.vert(P[k]) for k in T[i]]
            if len(set(ids)) == 3:
                self.tris.append((*ids, f, self.faces[f][2]))

    def add_brushes(self, items):
        """items: [(n (k,3), d (k,), contents)] in metres. Faces of one brush buried in another are left out."""
        geo = []
        for n, d, c in items:
            fs = brush_faces(n, d)
            if not fs:
                continue
            P = np.concatenate([q for _, _, q in fs])
            geo.append((n, d, c, fs, P.min(0), P.max(0)))
        grid = Brushes([(n, d, lo, hi) for n, d, c, fs, lo, hi in geo])
        for bi, (n, d, c, fs, lo, hi) in enumerate(geo):
            self.stats["brushes"] += 1
            extra = (CLIP if (c & PLAYERCLIP) and not (c & SOLID) else 0) | (SEE if c & (WINDOW | GRATE) else 0)
            for fn, fd, Q in fs:
                ctr = Q.mean(0)
                buried = grid.inside_other(ctr + fn * 0.02, bi) and all(grid.inside_other(ctr + (q - ctr) * 0.85 + fn * 0.02, bi) for q in Q)
                size = float(np.ptp(Q, axis=0).max())
                if buried and size > 1.0:   # a big face may be buried at its corners only (a floor under four pillars): a point every 0.5 m or so
                    k = min(int(size / 0.5) + 1, 24)
                    a = np.linspace(.02, .96, k)
                    a, b = np.repeat(a, k), np.tile(a, k)
                    few = a + b < .98
                    a, b = a[few, None], b[few, None]
                    buried = all(grid.all_inside(Q[0] + (Q[t] - Q[0]) * a + (Q[t + 1] - Q[0]) * b + fn * 0.02, bi) for t in range(1, len(Q) - 1))
                if buried:
                    self.stats["faces_buried"] += 1
                    continue
                fl = kind_of(fn[2]) | extra
                fi = len(self.faces)
                self.faces.append((fn, fd, fl))
                self.stats["faces"] += 1
                ids = [self.vert(q) for q in Q]
                for t in range(1, len(ids) - 1):
                    if len({ids[0], ids[t], ids[t + 1]}) == 3:
                        self.tris.append((ids[0], ids[t], ids[t + 1], fi, fl))
                        self.stats["brush_tris"] += 1

    def add_terrain(self, pos, tri):
        for n0, d0, group in patches(pos, tri):
            fl = kind_of(n0[2]) | TERRAIN
            fi = len(self.faces)
            self.faces.append((n0, d0, fl))
            self.stats["terrain_patches"] += 1
            for t in group:
                a, b, c = (self.vert(pos[k]) for k in tri[t])
                if len({a, b, c}) == 3:
                    self.tris.append((a, b, c, fi, fl))
                    self.stats["terrain_tris"] += 1

    def thin(self):
        """A little over the limit: the smallest ceiling triangles go. Nobody stands on those, so no hole can open under a foot."""
        C = np.array([i for i, t in enumerate(self.tris) if t[4] & CEIL and not t[4] & WALK], int); over = len(self.tris) - MAX_TRIS
        if len(C) < over:
            return
        T = np.array([self.tris[i][:3] for i in C]); V = np.array(self.verts, np.float64)
        a = np.linalg.norm(np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]), axis=1) / 2; o = np.argsort(a, kind="stable")[:over]
        gone = set(C[o].tolist()); self.stats.update(ceilings_left_out=over, ceilings_left_out_m2=round(float(a[o].sum()), 1), ceiling_m2=round(float(a.sum()), 1))
        self.tris = [t for i, t in enumerate(self.tris) if i not in gone]

    def write(self, path, game, name, bsp_crc, bsp_bytes):
        if len(self.tris) > MAX_TRIS:
            self.thin()
        if len(self.tris) > MAX_TRIS:
            raise SystemExit("refused: %d triangles, the most is %d" % (len(self.tris), MAX_TRIS))
        if len(self.verts) > MAX_VERTS:
            raise SystemExit("refused: %d vertices, the most is %d" % (len(self.verts), MAX_VERTS))
        if not self.tris:
            raise SystemExit("refused: no solid triangles")
        V = np.array(self.verts, np.float64)
        walk = [t for t in self.tris if t[4] & WALK]
        low = min(V[[t[0] for t in walk] + [t[1] for t in walk] + [t[2] for t in walk], 2]) if walk else V[:, 2].min()
        lo0, hi0 = V.min(0), V.max(0)
        shift = np.array([-(lo0[0] + hi0[0]) / 2, -(lo0[1] + hi0[1]) / 2, -low])
        V = V + shift
        lo, hi = V.min(0), V.max(0)
        if np.abs(V).max() > MAX_COORD:
            raise SystemExit("refused: the map reaches %.0f m from its middle, the most is %.0f" % (np.abs(V).max(), MAX_COORD))
        spawns = [(x + shift[0], y + shift[1], z + shift[2], yaw) for x, y, z, yaw in self.spawns[:MAX_SPAWNS]]
        if not spawns:  # none: the middle of the lowest walkable triangle nearest the middle
            best = min(walk or self.tris, key=lambda t: float(np.linalg.norm(V[[t[0], t[1], t[2]]].mean(0)[:2])))
            c = V[[best[0], best[1], best[2]]].mean(0)
            spawns = [(c[0], c[1], c[2], 0.0)]
        game_b, name_b = game.encode("ascii")[:31], name.encode("ascii")[:63]
        b = bytearray(MAGIC)
        b += HEAD.pack(game_b, name_b, bsp_crc & 0xFFFFFFFF, bsp_bytes, *lo, *hi, *shift, len(spawns), len(V), len(self.faces), len(self.tris), 0)
        for s in spawns:
            b += struct.pack("<4f", *s)
        b += V.astype("<f4").tobytes()
        for n, d, fl in self.faces:
            b += struct.pack("<4fI", n[0], n[1], n[2], d + float(np.dot(n, shift)), fl)
        T = np.array([(a, bb, c, f | fl << 24) for a, bb, c, f, fl in self.tris], dtype="<u4")
        b += T.tobytes()
        b += struct.pack("<I", zlib.crc32(bytes(b)) & 0xFFFFFFFF)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(b)
        return {"bytes": len(b), "tris": len(self.tris), "verts": len(V), "faces": len(self.faces), "spawns": len(spawns),
                "lo": [round(float(x), 2) for x in lo], "hi": [round(float(x), 2) for x in hi], "lowest_src_z_m": round(float(low), 3),
                "walkable": sum(1 for t in self.tris if t[4] & WALK), "wall": sum(1 for t in self.tris if t[4] & WALL),
                "ceiling": sum(1 for t in self.tris if t[4] & CEIL), "clip": sum(1 for t in self.tris if t[4] & CLIP)}


# ---------------------------------------------------------------- reading it back (the same checks as the mod's loader)
def read(path):
    b = open(path, "rb").read()
    if len(b) < len(MAGIC) + HEAD.size + 4 or b[:len(MAGIC)] != MAGIC:
        raise ValueError("not a RYKERS MOUNTFLOOR 1 file")
    if zlib.crc32(b[:-4]) & 0xFFFFFFFF != struct.unpack_from("<I", b, len(b) - 4)[0]:
        raise ValueError("its checksum is wrong")
    h = HEAD.unpack_from(b, len(MAGIC))
    game, name, crc, size = h[0].split(b"\0")[0].decode(), h[1].split(b"\0")[0].decode(), h[2], h[3]
    ns, nv, nf, nt = h[13:17]
    if not (1 <= ns <= MAX_SPAWNS and 3 <= nv <= MAX_VERTS and 1 <= nt <= MAX_TRIS and 1 <= nf <= nt):
        raise ValueError("counts out of range")
    if len(b) != len(MAGIC) + HEAD.size + 16 * ns + 12 * nv + 20 * nf + 16 * nt + 4:
        raise ValueError("its length doesn't fit its counts")
    o = len(MAGIC) + HEAD.size
    S = np.frombuffer(b, "<f4", ns * 4, o).reshape(-1, 4); o += 16 * ns
    V = np.frombuffer(b, "<f4", nv * 3, o).reshape(-1, 3); o += 12 * nv
    F = np.frombuffer(b, np.dtype([("p", "<f4", 4), ("fl", "<u4")]), nf, o); o += 20 * nf
    T = np.frombuffer(b, "<u4", nt * 4, o).reshape(-1, 4)
    if not np.isfinite(V).all() or np.abs(V).max() > MAX_COORD or (T[:, :3] >= nv).any() or ((T[:, 3] & 0xFFFFFF) >= nf).any():
        raise ValueError("bad numbers or indices")
    return {"game": game, "map": name, "crc": crc, "bsp_bytes": size, "lo": h[4:7], "hi": h[7:10], "shift": h[10:13],
            "spawns": S, "verts": V, "faces": F, "tris": T}


# ---------------------------------------------------------------- things: static props, brush entities, and the parts that move
PARTS_MAGIC = b"RYKERS PARTFLOOR 1\n"
MAX_PART_TRIS = 200_000


def add_things(fl, bsp, ents, keep, games, out_dir, name):
    import json, solids
    from bspmount_ws.fs import FileSystem
    from bspmount_ws.world import angle_matrix
    from bspmount_ws.collision import model_brushes, brush_planes
    fs = FileSystem(lambda s: None)
    try:
        fs.add_zip(bsp.pak(), "pak")
    except Exception as e:
        print("mapfloor: %s: its packed files can't be read (%s)" % (name, e))
    for g in games:
        fs.add_game(g)
    models = solids.Models(fs)
    from bspmount_ws import things
    ents = things.dress(bsp, fs)
    tg = solids.targets(ents)
    ej, part_of = os.path.join(out_dir, name + ".ents.json"), None
    if os.path.isfile(ej):
        try:
            j = json.load(open(ej, encoding="utf-8"))
            if j.get("format") == "RYKERS ENTS" and j.get("version") == 1:
                part_of = {int(e["id"]): int(e["part"]) for e in j["ents"] if 0 < int(e.get("part") or 0) < 4096}
        except (ValueError, KeyError, TypeError) as e:
            print("mapfloor: %s: ents.json isn't good (%s): no parts" % (name, e))
    st = {"static_props_solid": 0, "static_props_none": 0, "fixed_ents": 0, "part_ents_left_out": 0, "parts": 0, "part_tris": 0, "prop_tris": 0}

    def hull_of(P, T, org, R):
        return (P @ R.T + org) * INCH, T

    def brush_hulls(mi, org, R):
        out = []
        for bi in sorted(model_brushes(bsp, mi)):
            c = int(bsp.brushes[bi]["contents"])
            if not c & PLAYER_SOLID:
                continue
            n, d, bev = brush_planes(bsp, bi)
            for fn, fd, Q in brush_faces(n[~bev].astype(float), d[~bev].astype(float) * INCH):
                out.append((Q @ R.T + org * INCH, np.array([[0, t, t + 1] for t in range(1, len(Q) - 1)])))
        return out

    wanted, parts = [], {}      # wanted: (size, hulls) of props, the biggest first when there is too much
    for p in bsp.static_props()[0]:
        if p["solid"] == 0 or not all(math.isfinite(x) for x in p["origin"] + p["angles"]) or (keep and keep.point(p["origin"])):
            continue
        h = models.hulls(p["model"], p["solid"] != 6)
        if not h:
            st["static_props_none"] += 1
            continue
        wanted.append([hull_of(P, T, np.array(p["origin"]), angle_matrix(*p["angles"])) for P, T in h])
        st["static_props_solid"] += 1
    for i, e in enumerate(ents):
        c, m = e.get("classname", "").lower(), solids.model_of(e)
        org, ang = solids.vec3(e.get("origin", "")), solids.vec3(e.get("angles", ""))
        R = angle_matrix(*ang)
        moves = (part_of or {}).get(i, 0) if part_of is not None else int(solids.is_part(e, tg))
        if m.startswith("*") and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models):
            if not solids.solid_brush_entity(e) and not (moves and c in ("func_brush", "func_wall_toggle")):
                continue
            hs = brush_hulls(int(m[1:]), org, R)
        elif (e.get("_thing") == "solid" or (c.startswith("prop_") and not e.get("_thing"))) and m.lower().endswith(".mdl") and c not in ("prop_ragdoll", "prop_detail") and not e.get("_unseen"):
            s = int(solids.fnum(e.get("solid", "6")))
            if s == 0 or (c.startswith("prop_dynamic") and int(solids.fnum(e.get("spawnflags", "0"))) & 256 and not moves):   # not solid at the start
                continue
            h = models.hulls(m, s == 2)
            hs = [hull_of(P * things.scale(e), T, org, R) for P, T in h] if h else []
        else:
            continue
        if not hs or (keep and keep.point(org) and not m.startswith("*")):
            continue
        if m.startswith("*") and keep and keep.boxes and keep.brush(np.concatenate([P for P, T in hs]) / INCH):   # in the 3D sky room
            continue
        if moves:
            st["part_ents_left_out"] += 1
            if part_of is not None:
                parts.setdefault(moves, []).extend(hs)
        else:
            st["fixed_ents"] += 1
            wanted.append(hs)
    room = MAX_TRIS - len(fl.tris) - 2000
    size = [max(float(np.ptp(np.concatenate([P for P, T in h]), axis=0).max()) for h in [hs]) for hs in wanted]
    big = sorted(range(len(wanted)), key=lambda k: -size[k])
    for k in big:
        hs = wanted[k]
        n = sum(len(T) for P, T in hs)
        if size[k] < 0.2:
            continue
        if n > 60 and (n > room / 8 or n * 3 > room):   # too much detail for what is left: its box
            A = np.concatenate([P for P, T in hs])
            hs = [solids.box_hull(A.min(0), A.max(0))]
            n = 12
            st["props_as_boxes"] = st.get("props_as_boxes", 0) + 1
        if n > room:
            st["props_no_room"] = st.get("props_no_room", 0) + 1
            continue
        was = len(fl.tris)
        for P, T in hs:
            fl.add_hull(P, T)
        room -= len(fl.tris) - was
        st["prop_tris"] += len(fl.tris) - was
    st.update({"model_" + k: v for k, v in models.stats.items()})
    if part_of is not None:
        st.update(write_parts(os.path.join(out_dir, name + ".rparts"), parts))
    return st


def write_parts(path, parts):
    """<map>.rparts: RYKERS PARTFLOOR 1, u32 parts, u32 triangles; per part u32 part, first, count, f32 lo[3], hi[3]; f32[9] a triangle; u32 crc32.
    Frame: the glb's as drawn (map-local GTA metres: -y, x, z of Source), at the part's rest place. Counter-clockwise from outside."""
    head, tris = b"", []
    total = 0
    for pid in sorted(parts):
        A = [np.stack([-P[T][..., 1], P[T][..., 0], P[T][..., 2]], -1) for P, T in parts[pid]]
        A = np.concatenate(A).astype("<f4")
        ok = np.isfinite(A).all((1, 2)) & (np.linalg.norm(np.cross(A[:, 1] - A[:, 0], A[:, 2] - A[:, 0]), axis=1) > 1e-7)
        A = A[ok]
        if not len(A) or total + len(A) > MAX_PART_TRIS:
            continue
        head += struct.pack("<3I6f", pid, total, len(A), *A.min((0, 1)), *A.max((0, 1)))
        tris.append(A)
        total += len(A)
    b = PARTS_MAGIC + struct.pack("<2I", len(tris), total) + head + (np.concatenate(tris).tobytes() if tris else b"")
    with open(path + ".new", "wb") as f:
        f.write(b + struct.pack("<I", zlib.crc32(b) & 0xFFFFFFFF))
    os.replace(path + ".new", path)
    return {"parts": len(tris), "part_tris": total}


# ---------------------------------------------------------------- Source maps
def convert_bsp(src, out_dir, games):
    from bspmount_ws.bsp import BSP
    from bspmount_ws.fs import default_games, find_map
    from bspmount_ws.collision import model_brushes, brush_planes, brush_side_kinds
    from bspmount_ws.world import disp_geometry
    from bspmount_ws.nosky import Keep
    t0 = time.perf_counter()
    games = games or default_games(src)
    if os.path.isfile(src):
        data, where = open(src, "rb").read(), os.path.abspath(src)
    else:
        data, where = find_map(src, games)
        if data is None:
            raise SystemExit("map %s not found in: %s" % (src, "; ".join(games)))
    name = os.path.splitext(os.path.basename(where.split("::")[-1].strip()))[0]
    game = "hl2"
    parts = os.path.normpath(where.split("::")[0]).lower().split(os.sep)
    if "garrysmod" in parts:
        game = "garrysmod"
    elif "maps" in parts:
        game = parts[parts.index("maps") - 1] if parts.index("maps") > 0 else "hl2"
    bsp = BSP(data, name).load()
    try:
        bsp.validate()
    except ValueError as e:   # a bad index nothing uses must not cost the whole floor; what does use one is skipped below
        print("mapfloor: %s: %s (going on)" % (name, e))
    ents = bsp.entities()
    keep = None
    try:
        keep = Keep(bsp, ents, lambda s: None)
    except Exception as e:
        print("mapfloor: %s: the 3D sky room stays in (%s)" % (name, e))
    world = model_brushes(bsp, 0)
    items, sky, notsolid, hidden = [], 0, 0, 0
    for bi in sorted(world):
        c = int(bsp.brushes[bi]["contents"])
        if not c & PLAYER_SOLID:
            notsolid += 1
            continue
        sk = brush_side_kinds(bsp, bi)
        if bool(sk) and sum(1 for nm, fl in sk if fl & 0x6 or "toolsskybox" in nm) * 2 >= len(sk):
            sky += 1
            c = PLAYERCLIP
        n, d, bev = brush_planes(bsp, bi)
        n, d = n[~bev].astype(np.float64), d[~bev].astype(np.float64) * INCH
        if keep and keep.boxes:
            P = polytope(n, d) / INCH
            if len(P) and keep.brush(P):
                hidden += 1
                continue
        items.append((n, d, c))
    fl = Floor()
    fl.add_brushes(items)
    nd = 0
    for di in range(len(bsp.dispinfo)):
        c = int(bsp.dispinfo[di]["contents"])
        if c and not c & PLAYER_SOLID:
            continue
        if keep and keep.disp(di):
            hidden += 1
            continue
        g = disp_geometry(bsp, di, lambda s: None)
        if g is None:
            continue
        pos, tri = g[0] * INCH, g[3]
        fl.add_terrain(pos, tri)
        nd += 1
    extra = add_things(fl, bsp, ents, keep, games, out_dir, name)
    starts = [e for e in ents if e.get("classname") == "info_player_start"]
    starts += [e for e in ents if e.get("classname", "").startswith("info_player_") and e.get("classname") != "info_player_start"]
    for e in starts:
        try:
            o = [float(x) * INCH for x in e.get("origin", "").split()[:3]]
            a = [float(x) for x in (e.get("angles", "0 0 0").split() + ["0", "0", "0"])[:3]]
        except ValueError:
            continue
        if len(o) == 3 and all(math.isfinite(x) for x in o + a):
            fl.spawns.append((o[0], o[1], o[2], a[1]))
    path = os.path.join(out_dir, name + ".rfloor")
    st = fl.write(path, game, name, zlib.crc32(data), len(data))
    st.update(fl.stats)
    st.update(extra)
    st.update({"hidden_room_solids": hidden, "map": name, "game": game, "source": where, "bsp_crc32": "%08X" % (zlib.crc32(data) & 0xFFFFFFFF),
               "sky_shell_brushes": sky, "not_player_solid_world_brushes": notsolid, "displacements": nd,
               "spawn_entities": len(starts), "seconds": round(time.perf_counter() - t0, 1), "file": path})
    cj = os.path.join(MOUNTMAPS, "out", name, "collision.json")
    if os.path.isfile(cj):  # cross-check against bspmount's own count (read only)
        import json
        cc = json.load(open(cj))["counts"]
        st["bspmount_player_solid_world"] = cc.get("player_solid_world")
        st["bspmount_sky_shell"] = cc.get("sky_shell", 0)
        st["bspmount_displacements"] = cc.get("displacements")
    return st


# ---------------------------------------------------------------- the generated test map
def box(x0, x1, y0, y1, z0, z1, c=SOLID):
    n = np.array([[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]], np.float64)
    return n, np.array([x1, -x0, y1, -y0, z1, -z0], np.float64), c


def tiny(out_dir):
    """40 x 40 m floor (top z 0) with walls 3 m high round it; a ramp (8 m, up 2 m) to a platform P1; a 1.5 m gap to P2 (top 2 m);
    stairs (8 steps of 0.25 x 0.35 m) from P2 up to P3 (top 4 m); a pillar; a low kerb (0.15 m) to drive over. Spawn: (-15, -15), facing +x."""
    items = [box(-20, 20, -20, 20, -1, 0)]
    items += [box(-20, 20, 19.5, 20, 0, 3), box(-20, 20, -20, -19.5, 0, 3), box(19.5, 20, -19.5, 19.5, 0, 3), box(-20, -19.5, -19.5, 19.5, 0, 3)]
    s = np.array([0, -2.0, 8.0]) / math.hypot(2, 8)  # the ramp: from y -10 (z 0) to y -2 (z 2), x 2..6
    items.append((np.array([[0, 0, -1], [-1, 0, 0], [1, 0, 0], [0, 1, 0], s], np.float64), np.array([0, -2, 6, -2, float(s @ [0, -10, 0])]), SOLID))
    items.append(box(2, 6, -2, 2, 0, 2))           # P1
    items.append(box(7.5, 11.5, -2, 2, 0, 2))      # P2, 1.5 m on: the gap to jump
    for k in range(8):                             # stairs up from P2 to P3
        items.append(box(7.5, 11.5, 2 + 0.35 * k, 2 + 0.35 * (k + 1), 0, 2 + 0.25 * (k + 1)))
    items.append(box(7.5, 11.5, 4.8, 8.8, 0, 4))   # P3
    items.append(box(-6, -5, 4, 5, 0, 3))           # a pillar
    items.append(box(-18, 18, 12, 12.5, 0, 0.15))  # a kerb across the drive
    fl = Floor()
    fl.add_brushes(items)
    fl.spawns.append((-15.0, -15.0, 0.0, 0.0))
    desc = repr([(n.tolist(), d.tolist()) for n, d, c in items]).encode()
    path = os.path.join(out_dir, "tiny_test.rfloor")
    st = fl.write(path, "test", "tiny_test", zlib.crc32(desc), len(desc))
    st.update(fl.stats)
    st["file"] = path
    return st


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("map", nargs="?")
    ap.add_argument("--out", default=os.path.join(W, "maps"))
    ap.add_argument("--game", action="append", default=[])
    ap.add_argument("--tiny", action="store_true")
    ap.add_argument("--check")
    ap.add_argument("--key", action="append", default=[], help="maps by automount.json key (hl2:name, gm:name...): new files go to --out")
    a = ap.parse_args(argv)
    if a.check:
        r = read(a.check)
        T = r["tris"]
        print("%s/%s: crc %08X, %d spawns, %d verts, %d faces, %d tris (walkable %d, wall %d, ceiling %d, terrain %d, clip %d), lo %s hi %s" % (
            r["game"], r["map"], r["crc"], len(r["spawns"]), len(r["verts"]), len(r["faces"]), len(T),
            ((T[:, 3] >> 24) & WALK > 0).sum(), ((T[:, 3] >> 24) & WALL > 0).sum(), ((T[:, 3] >> 24) & CEIL > 0).sum(),
            ((T[:, 3] >> 24) & TERRAIN > 0).sum(), ((T[:, 3] >> 24) & CLIP > 0).sum(),
            [round(x, 1) for x in r["lo"]], [round(x, 1) for x in r["hi"]]))
        print("spawns:", [[round(float(x), 2) for x in s] for s in r["spawns"]])
        return 0
    out = os.path.abspath(a.out)
    if os.path.commonpath([out, W]) != W:
        raise SystemExit("refusing to write outside %s" % W)
    if a.key:
        import json
        import epgames
        A = json.load(open(os.path.join((os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out")), "automount.json")))["maps"]
        for key in a.key:
            r = A[key]
            if r.get("gma_dir"):
                os.environ["AUTOPIPE_GMA_" + str(r.get("item"))] = r["gma_dir"]
            gd = r["source"].split(" :: ")[0]
            k = r.get("key") or r["src"]
            games = epgames.game_dirs(k if k in epgames.SRC or "/" in k else "auto/%s/0" % k)
            if r["src"] == "gm" and not epgames.GMOD:
                games = [os.path.dirname(os.path.dirname(gd))] + games
            src = r["source"] if os.path.isfile(r["source"]) else r["name"]
            st = convert_bsp(src, out, games)
            json.dump(st, open(os.path.join(out, r["name"] + ".floor.json"), "w"), indent=1, default=str)
            print(key, {x: st[x] for x in ("tris", "brush_tris", "terrain_tris", "prop_tris", "static_props_solid", "static_props_none", "model_missing", "fixed_ents", "part_ents_left_out", "parts", "sky_shell_brushes", "hidden_room_solids", "seconds")})
        return 0
    st = tiny(out) if a.tiny else convert_bsp(a.map, out, a.game)
    for k, v in st.items():
        print("%s: %s" % (k, v))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
