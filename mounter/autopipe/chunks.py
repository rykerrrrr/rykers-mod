"""chunks.py: one converted map .glb -> cells that load by distance (LIVING-MAPS.md 8.2).
  python -I chunks.py <map.glb> <out folder> <map name> [--cell 128] [--tris 60000] [--floor map.rfloor --at x,y,z]
Writes <out>\\<map>.chunks.json, <out>\\chunks\\<map>_<cx>_<cy>[_n].glb (near), ..._far.glb, <out>\\chunks\\tex\\<sha1>[_128].png and, with
a floor, <out>\\chunks\\<map>_<cx>_<cy>.rfloor. All positions stay in the map glb's own frame, so every cell is drawn at the map's `at`.
Rules:
- A thing (one placed primitive) smaller than half a cell goes whole to the cell of its middle; anything larger is dealt out triangle by
  triangle, each to the cell of its middle. No triangle is cut, so there are no new seams. The index holds each cell's real box: the
  distance to load by is the distance to that box, never to the square.
- A triangle with a corner that isn't a number, or without area, is left out. Normals are made unit length again.
- Per cell the triangles are joined by material: a cell is one draw per material, not one per prop.
- Pictures are files of their own, named by their content, once each however many cells use them.
- Far copy: things under 1.5 m left out, dense things thinned by joining corners on a grid until about a quarter is left, 128 px pictures.
- "grass:" meshes (grass.py) are left out of the far files. "sky:" meshes (the 3D skybox) go to one file that is always drawn; nodes named part:<n> (doors and such) to one "parts" file."""
import sys, os, json, struct, hashlib, mmap, zlib, copy
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
import numpy as np
JSON, BIN = 0x4E4F534A, 0x004E4942
CT = {5126: "<f4", 5121: "u1", 5123: "<u2", 5125: "<u4"}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
FAR_SMALL, FAR_TEX = 1.5, 128


class Glb:
    def __init__(self, path):
        self.f = open(path, "rb"); self.m = mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)
        jl, = struct.unpack_from("<I", self.m, 12)
        self.j = json.loads(self.m[20:20 + jl]); self.base = 28 + jl

    def close(self):
        self.m.close(); self.f.close()

    def view(self, i):
        v = self.j["bufferViews"][i]; o = self.base + v.get("byteOffset", 0)
        return self.m[o:o + v["byteLength"]]

    def acc(self, i):
        a = self.j["accessors"][i]; v = self.j["bufferViews"][a["bufferView"]]; n = NC[a["type"]]; dt = np.dtype(CT[a["componentType"]])
        o = self.base + v.get("byteOffset", 0) + a.get("byteOffset", 0); st = v.get("byteStride") or dt.itemsize * n
        if st == dt.itemsize * n:
            r = np.frombuffer(self.m, dt, a["count"] * n, o).reshape(-1, n)
        else:
            r = np.stack([np.frombuffer(self.m[o + k * st:o + k * st + dt.itemsize * n], dt) for k in range(a["count"])])
        r = r.copy()   # nothing points into the mapped file, so it can be closed
        return r.astype(np.float32) / np.iinfo(dt).max if a.get("normalized") else r


def matrix(n):
    if "matrix" in n:
        return np.array(n["matrix"], float).reshape(4, 4).T
    x, y, z, w = n.get("rotation", (0, 0, 0, 1)); M = np.eye(4)
    M[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(n.get("scale", (1, 1, 1)), float)
    M[:3, 3] = n.get("translation", (0, 0, 0))
    return M


def placed(j):
    """(mesh, matrix, part number or 0) of every placed mesh."""
    nodes = j.get("nodes", []); sc = j.get("scenes")
    if sc:
        roots = sc[j.get("scene", 0)].get("nodes", [])
    else:
        kids = {c for n in nodes for c in n.get("children", [])}; roots = [i for i in range(len(nodes)) if i not in kids]
    todo = [(r, np.eye(4), 0) for r in roots]
    while todo:
        i, P, part = todo.pop(); n = nodes[i]; M = P @ matrix(n); nm = n.get("name", "")
        if nm.startswith("part:"):
            part = int(nm[5:].split(":")[0] or 0) if nm[5:].split(":")[0].isdigit() else part
        if "mesh" in n:
            yield n["mesh"], M, part
        todo += [(c, M, part) for c in n.get("children", [])]


def tex_refs(mat):
    """Every {"index": n} of a texture in a material: glTF's own, and rykers_blend's."""
    out = []

    def walk(o, key=""):
        if isinstance(o, dict):
            if "index" in o and key.lower().endswith("texture"):   # RYKERS_detail calls its own "texture"
                out.append(o)
            for k, v in o.items():
                walk(v, k)
        elif isinstance(o, list):
            for v in o:
                walk(v, key)
    walk(mat)
    return out


class Out:
    """One cell's geometry, by (material)."""

    def __init__(self):
        self.g = {}; self.tris = 0

    def add(self, mat, P, N, U, C, T):
        used, inv = np.unique(T.ravel(), return_inverse=True)
        self.g.setdefault((mat, C is not None), []).append((P[used], N[used], U[used], None if C is None else C[used], inv.reshape(-1, 3)))
        self.tris += len(T)


def write_glb(path, src, cell, names, far, sky=False):
    j = {"asset": {"version": "2.0", "generator": "rykers chunks (local only)"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
         "meshes": [{"name": "sky:" if sky else "cell", "primitives": []}], "materials": [], "images": [], "textures": [], "accessors": [], "bufferViews": []}
    bin_ = bytearray(); img = {}; lo = np.full(3, np.inf); hi = -lo; nv = 0; texs = set()

    def put(a, typ, norm=False, mm=False):
        a = np.ascontiguousarray(a); d = a.tobytes()
        j["bufferViews"].append({"buffer": 0, "byteOffset": len(bin_), "byteLength": len(d)}); bin_.extend(d + b"\0" * (-len(d) % 4))
        c = {"bufferView": len(j["bufferViews"]) - 1, "componentType": {"f": 5126, "u": 5125}[a.dtype.kind] if a.dtype.itemsize == 4 else 5121, "count": len(a), "type": typ}
        if norm:
            c["normalized"] = True
        if mm:
            c["min"], c["max"] = [float(x) for x in a.min(0)], [float(x) for x in a.max(0)]
        j["accessors"].append(c); return len(j["accessors"]) - 1
    for (mi, hasc), parts in sorted(cell.g.items(), key=lambda kv: (kv[0][0] is None, kv[0][0] or 0, kv[0][1])):
        base = np.cumsum([0] + [len(p[0]) for p in parts]); P = np.concatenate([p[0] for p in parts])
        pr = {"attributes": {"POSITION": put(P.astype("<f4"), "VEC3", mm=True), "NORMAL": put(np.concatenate([p[1] for p in parts]).astype("<f4"), "VEC3"),
                             "TEXCOORD_0": put(np.concatenate([p[2] for p in parts]).astype("<f4"), "VEC2")},
              "indices": put(np.concatenate([p[4] + b for p, b in zip(parts, base)]).astype("<u4").reshape(-1, 1), "SCALAR")}
        if hasc:
            pr["attributes"]["COLOR_0"] = put(np.clip(np.concatenate([p[3] for p in parts]) * 255 + .5, 0, 255).astype("u1"), "VEC4", norm=True)
        if mi is not None:
            m = copy.deepcopy(src.j["materials"][mi])
            for r in tex_refs(m):
                h = names[src.j["textures"][r["index"]]["source"]]
                if h not in img:
                    img[h] = len(j["images"]); j["images"].append({"name": h, "mimeType": "image/png", "extras": {"rykers_tex": h + ("_%d" % FAR_TEX if far else "")}}); j["textures"].append({"source": img[h]})
                r["index"] = img[h]; texs.add(h)
            j["materials"].append(m); pr["material"] = len(j["materials"]) - 1
        j["meshes"][0]["primitives"].append(pr); nv += len(P); lo = np.minimum(lo, P.min(0)); hi = np.maximum(hi, P.max(0))
    j["buffers"] = [{"byteLength": len(bin_)}]
    for k in ("materials", "images", "textures"):
        if not j[k]:
            del j[k]
    js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(bin_)) + struct.pack("<II", len(js), JSON) + js + struct.pack("<II", len(bin_), BIN) + bin_)
    # GTA axes of the glb's frame: (-X, Z, Y), as Vodka turns it
    box = [round(float(v), 2) for v in (-hi[0], lo[2], lo[1], -lo[0], hi[2], hi[1])]
    return {"tris": cell.tris, "geo_mb": round((nv * 32 + cell.tris * 12) / 1048576, 2), "box": box, "tex": sorted(texs)}


def thin(P, N, U, C, T, want):
    """Corners joined on a grid, coarser until at most `want` triangles are left."""
    g = 0.15
    while len(T) > want and g < 12:
        k = np.concatenate([np.round(P / g).astype(np.int64), np.round(N).astype(np.int64)], 1)
        _, first, inv = np.unique(k, axis=0, return_index=True, return_inverse=True)
        t = inv.ravel()[T]; t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
        if len(t) <= want or g * 1.6 >= 12:
            return P[first], N[first], U[first], None if C is None else C[first], t
        g *= 1.6
    return P, N, U, C, T


def cut(glb, out, name, cell=128.0, most=60000, log=print):
    S = Glb(glb); j = S.j; os.makedirs(os.path.join(out, "chunks", "tex"), exist_ok=True)
    names, sizes = {}, {}
    for i, im in enumerate(j.get("images", [])):
        b = S.view(im["bufferView"]); names[i] = h = hashlib.sha1(b).hexdigest()
        p = os.path.join(out, "chunks", "tex", h + ".png")
        if not os.path.isfile(p):
            open(p, "wb").write(b)
        w, ht = struct.unpack(">II", b[16:24]); sizes[h] = [w, ht]
        small_png(b, os.path.join(out, "chunks", "tex", "%s_%d.png" % (h, FAR_TEX)))
    near, far, sky, parts = {}, {}, Out(), Out(); st = {"bad": 0, "whole": 0, "dealt": 0}
    for mi, M, part in placed(j):
        me = j["meshes"][mi]; issky = me.get("name", "").strip().lower().startswith("sky:"); R = np.linalg.inv(M[:3, :3]).T if abs(np.linalg.det(M[:3, :3])) > 1e-12 else np.eye(3)
        for pr in me["primitives"]:
            at = pr["attributes"]
            if pr.get("mode", 4) != 4 or "POSITION" not in at:
                continue
            P = S.acc(at["POSITION"]).astype(np.float64) @ M[:3, :3].T + M[:3, 3]; n = len(P)
            T = S.acc(pr["indices"]).astype(np.int64).reshape(-1, 3) if "indices" in pr else np.arange(n).reshape(-1, 3)
            T = T[(T < n).all(1)]
            if np.linalg.det(M[:3, :3]) < 0:
                T = T[:, [0, 2, 1]]
            with np.errstate(all="ignore"):
                A = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); ok = np.isfinite(P[T]).all((1, 2)) & (np.linalg.norm(A, axis=1) > 1e-10)
            st["bad"] += int((~ok).sum()); T = T[ok]; A = A[ok]
            if not len(T):
                continue
            N = np.nan_to_num(S.acc(at["NORMAL"]).astype(np.float64) @ R.T) if "NORMAL" in at else np.zeros((n, 3)); l = np.linalg.norm(N, axis=1); low = l < 1e-6
            if low.any():   # no usable normal: the triangles' own
                X = np.zeros((n, 3)); [np.add.at(X, T[:, k], A) for k in range(3)]; N[low] = X[low]; l = np.linalg.norm(N, axis=1)
            N = np.where(l[:, None] > 1e-9, N / np.maximum(l, 1e-9)[:, None], [0, 1, 0])
            U = np.nan_to_num(S.acc(at["TEXCOORD_0"]).astype(np.float64)) if "TEXCOORD_0" in at else np.zeros((n, 2)); C = S.acc(at["COLOR_0"]) if "COLOR_0" in at else None
            P = np.where(np.isfinite(P), P, 0); m = pr.get("material")
            if issky or part:
                (sky if issky else parts).add(m, P, N, U, C, T); continue
            q = P[T]; lo, hi = q.min((0, 1)), q.max((0, 1)); ext = hi - lo
            if max(ext[0], ext[2]) < cell / 2:
                c = np.floor(np.array([-(lo[0] + hi[0]) / 2, (lo[2] + hi[2]) / 2]) / cell).astype(int); groups = [((int(c[0]), int(c[1])), T)]; st["whole"] += 1
            else:
                mid = (q.min(1) + q.max(1)) / 2; c = np.floor(np.stack([-mid[:, 0], mid[:, 2]], 1) / cell).astype(int); st["dealt"] += 1
                u, inv = np.unique(c, axis=0, return_inverse=True); inv = inv.ravel(); groups = [((int(a[0]), int(a[1])), T[inv == k]) for k, a in enumerate(u)]
            for key, t in groups:
                near.setdefault(key, [Out()])
                o = near[key][-1]
                if o.tris and o.tris + len(t) > most:
                    near[key].append(Out()); o = near[key][-1]
                for a in range(0, len(t), most):   # one thing over the limit: several files
                    if a:
                        near[key].append(Out()); o = near[key][-1]
                    o.add(m, P, N, U, C, t[a:a + most])
                if ext.max() >= FAR_SMALL and not me.get("name", "").startswith("grass:"):   # grass only near by
                    used, inv = np.unique(t.ravel(), return_inverse=True); t2 = inv.reshape(-1, 3)
                    f = (P[used], N[used], U[used], None if C is None else C[used], t2)
                    if len(t2) > 200 and C is None:
                        f = thin(*f, len(t2) // 4)
                    if len(f[4]):
                        far.setdefault(key, Out()).add(m, f[0], f[1], f[2], f[3], f[4])
    idx = {"version": 1, "map": name, "cell": cell, "axes": "GTA metres, the map glb's frame: draw every file at the map's own `at`", "textures": {}, "cells": []}
    rel = lambda f: "chunks/" + f
    for key in sorted(near):
        e = {"c": list(key), "near": []}; box = None
        for k, o in enumerate(near[key]):
            fn = "%s_%d_%d%s.glb" % (name, key[0], key[1], "_%d" % k if k else ""); r = write_glb(os.path.join(out, "chunks", fn), S, o, names, False); r["glb"] = rel(fn); e["near"].append(r)
            b = r["box"]; box = b if box is None else [min(x, y) for x, y in zip(box[:3], b[:3])] + [max(x, y) for x, y in zip(box[3:], b[3:])]
        if key in far:
            fn = "%s_%d_%d_far.glb" % (name, *key); r = write_glb(os.path.join(out, "chunks", fn), S, far[key], names, True); r["glb"] = rel(fn); e["far"] = r
        e["box"] = box; idx["cells"].append(e)
    for k, o in (("sky", sky), ("parts", parts)):
        if o.tris:
            fn = "%s_%s.glb" % (name, k); r = write_glb(os.path.join(out, "chunks", fn), S, o, names, False, k == "sky"); r["glb"] = rel(fn); idx[k] = r
    S.close()
    idx["textures"] = sizes; idx["left_out"] = st["bad"]
    p = os.path.join(out, name + ".chunks.json")
    json.dump(idx, open(p + ".new", "w"), separators=(",", ":")); os.replace(p + ".new", p)
    return idx, st


# ---------------------------------------------------------------- pictures: a small PNG reader and writer, for the far copies
def unpng(b):
    at, idat, pal, tr = 8, [], None, None
    while at < len(b):
        ln, = struct.unpack_from(">I", b, at); k = b[at + 4:at + 8]; d = b[at + 8:at + 8 + ln]; at += 12 + ln
        if k == b"IHDR":
            w, h, dep, col, _, _, inter = struct.unpack(">IIBBBBB", d)
        elif k == b"PLTE":
            pal = np.frombuffer(d, np.uint8).reshape(-1, 3)
        elif k == b"tRNS":
            tr = np.frombuffer(d, np.uint8)
        elif k == b"IDAT":
            idat.append(d)
    if dep != 8 or inter:
        raise ValueError("png kind")
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[col]; raw = np.frombuffer(zlib.decompress(b"".join(idat)), np.uint8).reshape(h, w * ch + 1)
    a = np.zeros((h, w * ch), np.uint8); prev = np.zeros(w * ch, np.int32)
    for y in range(h):
        f, r = raw[y, 0], raw[y, 1:].astype(np.int32)
        if f == 1:
            r = np.cumsum(r.reshape(w, ch), 0).ravel()
        elif f == 2:
            r = r + prev
        elif f in (3, 4):
            o = [0] * (w * ch); rl, pl = r.tolist(), prev.tolist()
            for x in range(w * ch):
                a0 = o[x - ch] if x >= ch else 0
                if f == 3:
                    pr = (a0 + pl[x]) >> 1
                else:
                    c0 = pl[x - ch] if x >= ch else 0; p0 = a0 + pl[x] - c0; da, db, dc = abs(p0 - a0), abs(p0 - pl[x]), abs(p0 - c0); pr = a0 if da <= db and da <= dc else pl[x] if db <= dc else c0
                o[x] = (rl[x] + pr) & 255
            r = np.array(o, np.int32)
        prev = r & 255; a[y] = prev
    a = a.reshape(h, w, ch)
    if col == 3:
        t = np.full(len(pal), 255, np.uint8); t[:len(tr) if tr is not None else 0] = tr if tr is not None else []
        a = np.concatenate([pal, t[:, None]], 1)[a[:, :, 0]]
    elif ch < 3:
        a = np.concatenate([a[:, :, :1]] * 3 + ([a[:, :, 1:]] if ch == 2 else []), 2)
    return a


def png(a):
    h, w, ch = a.shape; raw = np.concatenate([np.zeros((h, 1), np.uint8), a.reshape(h, -1)], 1).tobytes()
    ck = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    return b"\x89PNG\r\n\x1a\n" + ck(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, {3: 2, 4: 6}[ch], 0, 0, 0)) + ck(b"IDAT", zlib.compress(raw, 6)) + ck(b"IEND", b"")


def small_png(b, path):
    if os.path.isfile(path):
        return
    w, h = struct.unpack(">II", b[16:24])
    if max(w, h) > FAR_TEX:
        a = unpng(b).astype(np.float32)
        while max(a.shape[:2]) > FAR_TEX:
            if a.shape[0] > 1:
                a = (a[:a.shape[0] // 2 * 2:2] + a[1:a.shape[0] // 2 * 2:2]) / 2
            if a.shape[1] > 1:
                a = (a[:, :a.shape[1] // 2 * 2:2] + a[:, 1:a.shape[1] // 2 * 2:2]) / 2
        b = png(np.clip(a + .5, 0, 255).astype(np.uint8))
    open(path, "wb").write(b)


# ---------------------------------------------------------------- the hidden floor
def cut_floor(rfloor, out, name, idx, turn=True):
    """The map's .rfloor dealt out over the same cells. Floor file frame -> glb frame (floors.py): src = p - shift, glb = (-src.y, src.x, src.z).
    Every triangle goes to every cell its box touches (one corner of a floor is in two files, never in none); same header and shift, so a cell's
    file is read by the mod exactly as a whole one."""
    d = open(rfloor, "rb").read(); M = b"RYKERS MOUNTFLOOR 1\n"; H = struct.Struct("<32s64sII3f3f3f5I")
    assert d[:20] == M and zlib.crc32(d[:-4]) == struct.unpack("<I", d[-4:])[0], "not a good .rfloor"
    h = list(H.unpack_from(d, 20)); ns, nv, nf, nt = h[13:17]; p = 180
    S = d[p:p + 16 * ns]; p += 16 * ns; V = np.frombuffer(d, "<f4", nv * 3, p).reshape(-1, 3); p += 12 * nv
    F = np.frombuffer(d, np.dtype([("n", "<f4", 4), ("f", "<u4")]), nf, p); p += 20 * nf; T = np.frombuffer(d, "<u4", nt * 4, p).reshape(-1, 4)
    s = V - np.array(h[10:13], np.float32); g = np.stack([-s[:, 1], s[:, 0]], 1); q = g[T[:, :3].astype(np.int64)]; c = idx["cell"]
    a, b = np.floor((q.min(1) - .05) / c).astype(int), np.floor((q.max(1) + .05) / c).astype(int); keys = {}
    for x in range(a[:, 0].min(), b[:, 0].max() + 1):
        for y in range(a[:, 1].min(), b[:, 1].max() + 1):
            m = (a[:, 0] <= x) & (b[:, 0] >= x) & (a[:, 1] <= y) & (b[:, 1] >= y)
            if m.any():
                keys[(x, y)] = np.where(m)[0]
    res, cells = {}, {tuple(e["c"]): e for e in idx["cells"]}
    for key, ti in keys.items():
        t = T[ti].copy(); vi, inv = np.unique(t[:, :3].ravel(), return_inverse=True); fi, finv = np.unique(t[:, 3] & 0xFFFFFF, return_inverse=True)
        t[:, :3] = inv.reshape(-1, 3); t[:, 3] = finv.astype(np.uint32) | (t[:, 3] & 0xFF000000); v = V[vi]
        hh = h[:]; hh[4:7], hh[7:10] = [float(x) for x in v.min(0)], [float(x) for x in v.max(0)]; hh[13:17] = ns, len(v), len(fi), len(t)
        o = M + H.pack(*hh) + S + v.tobytes() + F[fi].tobytes() + t.tobytes(); o += struct.pack("<I", zlib.crc32(o)); fn = "%s_%d_%d.rfloor" % (name, *key)
        open(os.path.join(out, "chunks", fn), "wb").write(o); res[key] = len(t)
        e = cells.get(key)
        if e is None:   # a floor with nothing drawn over it (a clip brush): still a cell
            e = {"c": list(key), "near": [], "box": None}; cells[key] = e; idx["cells"].append(e)
        e["floor"] = "chunks/" + fn; e["floor_tris"] = len(t)
    json.dump(idx, open(os.path.join(out, name + ".chunks.json"), "w"), separators=(",", ":"))
    return {"tris": int(nt), "cells": len(res), "most": max(res.values()), "sum": sum(res.values())}


def cells_txt(idx, out, name):
    """<map>.cells.txt: the same as chunks.json, one line each, for the mod (cells_core.h)."""
    num = {h: i for i, h in enumerate(sorted(idx["textures"]))}; L = ["RYKERS CELLS 1", "map %s|%g" % (name, idx["cell"])] + ["tex %d %d" % tuple(idx["textures"][h]) for h in sorted(num)]
    f = lambda k, r: "%s %s|%.2f|%s" % (k, r["glb"], r["geo_mb"], " ".join(str(num[h]) for h in r["tex"]))
    L += [f("always", idx[k]) for k in ("sky", "parts") if k in idx]
    for e in idx["cells"]:
        c = idx["cell"]; b = e["box"] or [e["c"][0] * c, e["c"][1] * c, 0, (e["c"][0] + 1) * c, (e["c"][1] + 1) * c, 0]
        L.append("cell %d %d|%s|%s" % (*e["c"], " ".join("%.2f" % v for v in b), e.get("floor", "-"))); L += [f("near", r) for r in e["near"]] + ([f("far", e["far"])] if "far" in e else [])
    open(os.path.join(out, name + ".cells.txt"), "w", encoding="ascii", newline="\n").write("\n".join(L) + "\n")


if __name__ == "__main__":
    a = sys.argv[1:]; o = {}
    while "--" in " ".join(x[:2] for x in a):
        k = next(i for i, x in enumerate(a) if x.startswith("--")); o[a[k][2:]] = a[k + 1]; del a[k:k + 2]
    idx, st = cut(a[0], a[1], a[2], float(o.get("cell", 128)), int(o.get("tris", 60000)))
    if "floor" in o:
        st["floor"] = cut_floor(o["floor"], a[1], a[2], idx)
    cells_txt(idx, a[1], a[2])
    print(json.dumps({"map": a[2], "cells": len(idx["cells"]), "files": sum(len(e["near"]) for e in idx["cells"]), **st}))
