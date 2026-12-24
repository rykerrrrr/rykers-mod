"""goldmdl: .mdl version 10 (with its ...T.mdl pictures and ...01.mdl moves) -> the people files of r10\\people\\FORMAT.md: <name>.glb (ordinary skinned glTF + chunk
"RYPL") and <name>.people.txt. Also a posed still of a model for props. Written from the public description of the format; numpy only; reads, never writes, game files.
  python -I goldmdl.py <game key> <models/x.mdl> <out folder> [--seqs a,b] [--all]"""
import json, os, struct, sys, zlib
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.path.insert(2, os.path.join(os.path.dirname(HERE), "goldmount"))
U = .0254
GTA = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.0]]); GL = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0.0]])
CHROME, FULLBRIGHT, ADDITIVE, MASKED = 2, 4, 0x20, 0x40
ACT = {n + 1: "ACT_" + a for n, a in enumerate("""IDLE GUARD WALK RUN FLY SWIM HOP LEAP FALL LAND STRAFE_LEFT STRAFE_RIGHT ROLL_LEFT ROLL_RIGHT TURN_LEFT TURN_RIGHT CROUCH CROUCHIDLE STAND USE SIGNAL1 SIGNAL2 SIGNAL3 TWITCH COWER
SMALL_FLINCH BIG_FLINCH RANGE_ATTACK1 RANGE_ATTACK2 MELEE_ATTACK1 MELEE_ATTACK2 RELOAD ARM DISARM EAT DIESIMPLE DIEBACKWARD DIEFORWARD DIEVIOLENT BARNACLE_HIT BARNACLE_PULL BARNACLE_CHOMP BARNACLE_CHEW SLEEP INSPECT_FLOOR INSPECT_WALL
IDLE_ANGRY WALK_HURT RUN_HURT HOVER GLIDE FLY_LEFT FLY_RIGHT DETECT_SCENT SNIFF BITE THREAT_DISPLAY FEAR_DISPLAY EXCITED SPECIAL_ATTACK1 SPECIAL_ATTACK2 COMBAT_IDLE WALK_SCARED RUN_SCARED VICTORY_DANCE DIE_HEADSHOT DIE_CHESTSHOT
DIE_GUTSHOT DIE_BACKSHOT FLINCH_HEAD FLINCH_CHEST FLINCH_STOMACH FLINCH_LEFTARM FLINCH_RIGHTARM FLINCH_LEFTLEG FLINCH_RIGHTLEG""".split())}
WANT = ("ACT_IDLE", "ACT_WALK", "ACT_RUN", "ACT_CROUCHIDLE", "ACT_FLY", "ACT_SWIM", "ACT_HOVER", "ACT_TWITCH")


def txt(b): return b.split(b"\0")[0].decode("latin-1")


def quats(a):
    """Euler angles in radians (roll, pitch, yaw), turned in that order -> x y z w"""
    h = np.asarray(a, float) / 2; s, c = np.sin(h), np.cos(h); sr, sp, sy, cr, cp, cy = s[..., 0], s[..., 1], s[..., 2], c[..., 0], c[..., 1], c[..., 2]
    return np.stack([sr * cp * cy - cr * sp * sy, cr * sp * cy + sr * cp * sy, cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy], -1)


def mats(p, q):
    x, y, z, w = (q[..., i] for i in range(4)); m = np.empty(q.shape[:-1] + (3, 4))
    m[..., 0, 0] = 1 - 2 * (y * y + z * z); m[..., 0, 1] = 2 * (x * y - z * w); m[..., 0, 2] = 2 * (x * z + y * w); m[..., 1, 0] = 2 * (x * y + z * w); m[..., 1, 1] = 1 - 2 * (x * x + z * z); m[..., 1, 2] = 2 * (y * z - x * w)
    m[..., 2, 0] = 2 * (x * z - y * w); m[..., 2, 1] = 2 * (y * z + x * w); m[..., 2, 2] = 1 - 2 * (x * x + y * y); m[..., :, 3] = p; return m


def join(a, b):
    o = np.empty(np.broadcast_shapes(a.shape, b.shape)); o[..., :3] = a[..., :3] @ b[..., :3]; o[..., 3] = (a[..., :3] @ b[..., 3:])[..., 0] + a[..., 3]; return o


def inv(m):
    o = np.empty_like(m); r = np.swapaxes(m[..., :3], -1, -2); o[..., :3] = r; o[..., 3] = -(r @ m[..., 3:])[..., 0]; return o


def png(px):
    h, w = px.shape[:2]; raw = b"".join(b"\0" + px[y].tobytes() for y in range(h)); ch = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    return b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">2I5B", w, h, 8, {3: 2, 4: 6}[px.shape[2]], 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b"")


class Seq: pass


class Model:
    def __init__(s, path, read):
        s.path = path = path.replace("\\", "/").lower(); s.read = read; b = s.b = read(path)
        if b is None: raise ValueError("no such file")
        if len(b) < 244 or b[:4] != b"IDST" or struct.unpack_from("<i", b, 4)[0] != 10: raise ValueError("not a version 10 model")
        i = lambda o: struct.unpack_from("<i", b, o)[0]
        s.flags, s.nb = i(136), i(140); at = i(144)
        s.eyes = struct.unpack_from("<3f", b, 76); s.bones = []; s.parent = []; V = []; K = []
        if not 0 < s.nb <= 256: raise ValueError("%d bones" % s.nb)
        for k in range(s.nb):
            o = at + 112 * k; s.bones.append(txt(b[o:o + 32])); s.parent.append(i(o + 32)); V.append(struct.unpack_from("<6f", b, o + 64)); K.append(struct.unpack_from("<6f", b, o + 88))
        s.value, s.scale = np.array(V), np.array(K)
        if any(p >= k for k, p in enumerate(s.parent)): raise ValueError("a bone before its parent")
        s.bind = s.world(mats(s.value[:, :3], quats(s.value[:, 3:])))
        s.groups = [txt(b[i(176) + 104 * k + 32:i(176) + 104 * k + 96]) for k in range(i(172))]; s.seqs = []; s._g = {}
        for k in range(i(164)):
            o = i(168) + 176 * k; q = Seq(); q.no = k; q.name = txt(b[o:o + 32]).lower(); q.fps, = struct.unpack_from("<f", b, o + 32); q.flags, q.act, q.weight, ne, eo, q.n = struct.unpack_from("<6i", b, o + 36)
            q.motion, q.mbone = struct.unpack_from("<2i", b, o + 68); q.move = np.array(struct.unpack_from("<3f", b, o + 76)); q.blends, q.anim = struct.unpack_from("<2i", b, o + 120)
            q.bstart, = struct.unpack_from("<f", b, o + 136); q.bend, = struct.unpack_from("<f", b, o + 144); q.group, = struct.unpack_from("<i", b, o + 156); q.loop = bool(q.flags & 1); q.n = max(1, q.n)
            q.fps = q.fps if np.isfinite(q.fps) and q.fps > 0 else 10.0; q.events = [(struct.unpack_from("<2i", b, eo + 76 * j) + (txt(b[eo + 76 * j + 12:eo + 76 * j + 76]),)) for j in range(max(0, min(ne, 256))) if eo + 76 * j + 76 <= len(b)]
            q.activity = ACT.get(q.act, "ACT_%d" % q.act if q.act else ""); s.seqs.append(q)
        s.skins_, s.tex = None, None

    def seconds(s, q): return max(q.n - 1, 1) / q.fps
    def speed(s, q): return float(np.linalg.norm(q.move)) * U / s.seconds(q) if q.motion or np.any(q.move) else 0.0
    def seq(s, name):
        n = str(name).strip().lower(); return next((q for q in s.seqs if q.name == n), None)

    def world(s, L):
        W = np.empty_like(L)
        for k, p in enumerate(s.parent): W[..., k, :, :] = L[..., k, :, :] if p < 0 else join(W[..., p, :, :], L[..., k, :, :])
        return W

    def data(s, q):
        if q.group == 0: return s.b
        if q.group not in s._g:
            d = s.read(s.path[:-4] + "%02d.mdl" % q.group); s._g[q.group] = d if d and d[:4] == b"IDSQ" else None
        if s._g[q.group] is None: raise ValueError("its file of moves %02d is missing" % q.group)
        return s._g[q.group]

    def track(s, d, at, n):
        """One run-length track: (how many are written, how many they cover), then the written ones; the last holds"""
        out = np.empty(n); k = 0; v = 0
        while k < n:
            if at + 2 > len(d): raise ValueError("a move that ends too early")
            valid, total = d[at], d[at + 1]
            if not total: out[k:] = v; break
            a = np.frombuffer(d, "<i2", valid, at + 2) if at + 2 + 2 * valid <= len(d) else None
            if a is None: raise ValueError("a move that ends too early")
            t = min(total, n - k); w = min(valid, t); out[k:k + w] = a[:w]; v = a[-1] if valid else v
            if t > w: out[k + w:k + t] = v
            k += t; at += 2 + 2 * valid
        return out

    def raw(s, q):
        """(frames, bones, 3) places and angles of every blend, mixed at the pose straight ahead"""
        d = s.data(q); res = []
        for bl in range(max(1, min(q.blends, 2))):
            A = np.repeat(s.value[None], q.n, 0).copy(); base = q.anim + (bl if bl == 0 else max(q.blends - 1, 0)) * 12 * s.nb
            for k in range(s.nb):
                o = base + 12 * k
                if o + 12 > len(d): raise ValueError("a move outside the file")
                for j, off in enumerate(struct.unpack_from("<6H", d, o)):
                    if off: A[:, k, j] += s.track(d, o + off, q.n) * s.scale[k, j]
            res.append((A[..., :3], quats(A[..., 3:])))
        P, Q = res[0]
        if len(res) == 2 and q.bend != q.bstart:
            t = min(1.0, max(0.0, -q.bstart / (q.bend - q.bstart))); P1, Q1 = res[1]; Q1 = np.where((Q * Q1).sum(-1, keepdims=True) < 0, -Q1, Q1); Q = Q * (1 - t) + Q1 * t; Q /= np.linalg.norm(Q, axis=-1, keepdims=True); P = P * (1 - t) + P1 * t
        if 0 <= q.mbone < s.nb:
            for j in range(3):
                if q.motion & (1 << j): P = P.copy(); P[:, q.mbone, j] = 0
        if not (np.isfinite(P).all() and np.isfinite(Q).all()): raise ValueError("a pose that is not a number")
        return P, Q

    # ---- pictures and meshes
    def textures(s):
        if s.tex is None:
            b = s.b; n, = struct.unpack_from("<i", b, 180)
            if not n:
                b = s.read(s.path[:-4] + "t.mdl")
                if not b or b[:4] != b"IDST": s.tex, s.skins_ = [], np.zeros((1, 1), int); return s.tex
                n, = struct.unpack_from("<i", b, 180)
            at, _, nr, nf, so = struct.unpack_from("<5i", b, 184); s.tex = []
            for k in range(max(0, min(n, 512))):
                o = at + 80 * k; fl, w, h, ix = struct.unpack_from("<4i", b, o + 64); t = {"name": txt(b[o:o + 64]).lower(), "flags": fl, "w": max(w, 1), "h": max(h, 1), "px": None}
                if 0 < w <= 4096 and 0 < h <= 4096 and 0 < ix and ix + w * h + 768 <= len(b):
                    px = np.frombuffer(b, np.uint8, w * h, ix).reshape(h, w); pal = np.frombuffer(b, np.uint8, 768, ix + w * h).reshape(256, 3); a = np.full((h, w, 4), 255, np.uint8); a[..., :3] = pal[px]
                    if fl & MASKED:
                        hole = px == 255; a[hole] = 0
                        if (~hole).any(): a[hole, :3] = a[~hole][:, :3].mean(0).astype(np.uint8)
                    t["px"] = a
                s.tex.append(t)
            nr, nf = max(1, nr), max(1, min(nf, 100)); s.skins_ = np.frombuffer(b, "<i2", nr * nf, so).reshape(nf, nr).astype(int) if so and so + 2 * nr * nf <= len(b) else np.arange(nr)[None]
        return s.tex

    def bodies(s):
        """[(name, base, [mesh, ...])]; a mesh = [(skin reference, places, normals, corner -> (vertex, normal, s, t), triangles)], in the bone's own space"""
        b = s.b; n, at = struct.unpack_from("<2i", b, 204); out = []
        for k in range(n):
            o = at + 76 * k; nm, base, mi = struct.unpack_from("<3i", b, o + 64); L = []
            for j in range(nm):
                p = mi + 112 * j; nmesh, mo, nv, vi, vo, nn, ni, no = struct.unpack_from("<8i", b, p + 72)
                V = np.frombuffer(b, "<f4", nv * 3, vo).reshape(-1, 3).astype(float); VB = np.frombuffer(b, np.uint8, nv, vi).astype(int); N = np.frombuffer(b, "<f4", nn * 3, no).reshape(-1, 3).astype(float); NB = np.frombuffer(b, np.uint8, nn, ni).astype(int); M = []
                for h in range(nmesh):
                    _, ti, ref = struct.unpack_from("<3i", b, mo + 20 * h); C, T = [], []
                    while True:
                        c, = struct.unpack_from("<h", b, ti); ti += 2
                        if not c: break
                        a = np.frombuffer(b, "<i2", abs(c) * 4, ti).reshape(-1, 4); ti += 8 * abs(c); g = len(C); C += [tuple(x) for x in a.tolist()]
                        T += [(g, g + x, g + x + 1) for x in range(1, -c - 1)] if c < 0 else [(g + x, g + x + 1, g + x + 2) if x % 2 == 0 else (g + x + 1, g + x, g + x + 2) for x in range(c - 2)]
                    if T: M.append((ref, np.array(C), np.array(T)))
                L.append((txt(b[p:p + 64]), V, VB, N, NB, M))
            out.append((txt(b[o:o + 64]) or "body%d" % k, max(1, base), L))
        return out

    def corners(s, part, mesh, W):
        """A mesh laid on the bones W: places, normals, uv, bone of each different corner, and the triangles (map axes, map units)"""
        _, V, VB, N, NB, _ = part; ref, C, T = mesh; u, back = np.unique(C, axis=0, return_inverse=True); vi, ni = u[:, 0], u[:, 1]
        if len(u) and (vi.max() >= len(V) or ni.max() >= len(N) or min(vi.min(), ni.min()) < 0 or VB[vi].max() >= s.nb): raise ValueError("a triangle past the vertices")
        P = (W[VB[vi], :, :3] @ V[vi][..., None])[..., 0] + W[VB[vi], :, 3]; Q = (W[NB[ni] if len(NB) and NB.max() < s.nb else VB[vi], :, :3] @ N[ni][..., None])[..., 0]; Q = Q / np.maximum(np.linalg.norm(Q, axis=1, keepdims=True), 1e-9)
        t = s.textures(); k = s.skins_[0][ref] if ref < s.skins_.shape[1] else ref; w, h, fl = (t[k]["w"], t[k]["h"], t[k]["flags"]) if 0 <= k < len(t) else (1, 1, 0)
        uv = np.stack([u[:, 2] / w, u[:, 3] / h], 1)
        if fl & CHROME: uv = np.stack([Q[:, 1] * .5 + .5, .5 - Q[:, 2] * .5], 1)       # it mirrors: a picture laid by the way each corner looks
        return P, Q, uv, VB[vi], back.reshape(-1)[T]


def pack(s, q):
    """The moves of one sequence as FORMAT.md keeps them: (frames, fps, bytes)"""
    P, Q = s.raw(q); n = min(len(P), 4096); p = P[:n] @ GTA.T * U; r = np.concatenate([Q[:n, :, :3] @ GTA.T, Q[:n, :, 3:]], -1)
    for f in range(1, n): r[f] = np.where((r[f] * r[f - 1]).sum(-1, keepdims=True) < 0, -r[f], r[f])
    ri = np.clip(np.rint(r * 32767), -32767, 32767).astype("<i2"); fl, body = [], []
    for k in range(s.nb):
        turns = bool((np.abs(ri[:, k].astype(int) - ri[0, k]) > 2).any()); lo, hi = p[:, k].min(0), p[:, k].max(0); goes = bool((hi - lo > 2e-4).any()); fl.append(turns | goes << 1); body.append((ri[:, k] if turns else ri[:1, k]).tobytes())
        if goes: d = np.maximum(hi - lo, 1e-9); body.append(struct.pack("<6f", *lo, *d) + np.rint((p[:, k] - lo) / d * 65535).astype("<u2").tobytes() + b"\0" * (n * 6 % 4))
        else: body.append(struct.pack("<3f", *p[0, k]))
    f = bytes(fl); return n, q.fps, f + b"\0" * (-len(f) % 4) + b"".join(body)


def pick(s, asked, every):
    out, lost = {}, []; take = lambda q: out.setdefault(q.no, q)
    for a in WANT:
        for q in [q for q in s.seqs if q.activity == a][:3]: take(q)
    for a in asked:
        q = s.seq(a) or (s.seqs[int(a)] if str(a).isdigit() and int(a) < len(s.seqs) else None); l = [q] if q else [q for q in s.seqs if q.activity == str(a).upper()]
        if not l: lost.append(a)
        for q in l: take(q)
    if every or not out:
        for q in (s.seqs if every else s.seqs[:4]): take(q)
    return [out[k] for k in sorted(out)], lost


def material(B, t, cache, k, side=1024):
    if k in cache: return cache[k]
    g = {"name": t["name"] if t else "missing", "pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": .9}}; fl = t["flags"] if t else 0
    if t and t["px"] is not None:
        px = t["px"]
        while max(px.shape[:2]) > side: px = px[::2, ::2]
        g["pbrMetallicRoughness"]["baseColorTexture"] = {"index": B.image(png(px if fl & MASKED else px[..., :3]), t["name"])}
    else: g["pbrMetallicRoughness"]["baseColorFactor"] = [.5, .5, .5, 1]
    if fl & MASKED: g["alphaMode"] = "MASK"; g["alphaCutoff"] = .5; g["doubleSided"] = True
    if fl & ADDITIVE: g["alphaMode"] = "BLEND"; g["extras"] = {"additive": True, "rykers_look": {"kind": "light"}}
    if fl & CHROME: g.setdefault("extras", {})["rykers_look"] = {"kind": "chrome"}; g["pbrMetallicRoughness"]["roughnessFactor"] = .25
    if fl & FULLBRIGHT and "baseColorTexture" in g["pbrMetallicRoughness"]: g["emissiveTexture"] = dict(g["pbrMetallicRoughness"]["baseColorTexture"]); g["emissiveFactor"] = [1, 1, 1]
    B.j["materials"].append(g); cache[k] = len(B.j["materials"]) - 1; return cache[k]


def convert(s, out, name, asked=(), every=False):
    """Writes <out>\\<name>.glb and .people.txt; {what was made}"""
    import goldgltf as gltf
    B = gltf.Builder(); j = B.j; j["asset"]["generator"] = "Rykers mod people converter (local only)"; T = s.textures(); cache, prims, tris, verts, flipped = {}, [], 0, 0, 0; groups = s.bodies(); F32 = np.float32
    for gi, (gn, _, L) in enumerate(groups):
        for ci, part in enumerate(L):
            gp = []
            for mesh in part[5]:
                P, N, uv, bn, t = s.corners(part, mesh, s.bind); pos, nrm = P @ GL.T * U, N @ GL.T
                fn = np.cross(pos[t[:, 1]] - pos[t[:, 0]], pos[t[:, 2]] - pos[t[:, 0]]); ok = np.linalg.norm(fn, axis=1) > 1e-12; t, fn = t[ok], fn[ok]
                if not len(t): continue
                if ((fn * nrm[t].sum(1)).sum(1) > 0).mean() < .5: t = t[:, ::-1]; flipped += 1
                bad = np.linalg.norm(nrm, axis=1) < .5; nrm[bad] = [0, 1, 0]; J = np.zeros((len(P), 4), np.uint8); J[:, 0] = bn; W = np.zeros((len(P), 4), F32); W[:, 0] = 1
                fams = [int(f[mesh[0]]) if mesh[0] < len(f) else mesh[0] for f in s.skins_]; look = [material(B, T[f] if 0 <= f < len(T) else None, cache, f) for f in fams]
                gp.append({"attributes": {"POSITION": B.accessor(pos.astype(F32), "VEC3", 34962, minmax=True), "NORMAL": B.accessor(nrm.astype(F32), "VEC3", 34962), "TEXCOORD_0": B.accessor(uv.astype(F32), "VEC2", 34962), "JOINTS_0": B.accessor(J, "VEC4", 34962),
                           "WEIGHTS_0": B.accessor(W, "VEC4", 34962)}, "indices": B.accessor(t.astype(np.uint16 if len(P) < 65536 else np.uint32).ravel(), "SCALAR", 34963), "material": look[0]}); prims.append((gi, ci, look)); tris += len(t); verts += len(P)
            if gp: j["meshes"].append({"name": "%s/%d" % (gn, ci), "primitives": gp}); j["nodes"].append({"name": "%s/%d" % (gn, ci), "mesh": len(j["meshes"]) - 1, "skin": 0}); j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
    if not prims: raise ValueError("no triangles")
    first = len(j["nodes"]); q0 = quats(s.value[:, 3:])
    for k, n in enumerate(s.bones):
        node = {"name": n or "bone%d" % k, "translation": [float(x) for x in GL @ s.value[k, :3] * U], "rotation": [float(x) for x in list(GL @ q0[k, :3]) + [q0[k, 3]]]}; kids = [first + c for c, p in enumerate(s.parent) if p == k]
        if kids: node["children"] = kids
        j["nodes"].append(node)
        if s.parent[k] < 0: j["scenes"][0]["nodes"].append(first + k)
    def back(ax):
        w = np.zeros((s.nb, 3, 4)); w[:, :, :3] = ax @ s.bind[:, :, :3] @ ax.T; w[:, :, 3] = s.bind[:, :, 3] @ ax.T * U; return inv(w)
    ib = np.tile(np.eye(4), (s.nb, 1, 1)); ib[:, :3] = back(GL); j["skins"] = [{"joints": list(range(first, first + s.nb)), "inverseBindMatrices": B.accessor(ib.transpose(0, 2, 1).reshape(s.nb, 16).astype(F32), "MAT4")}]
    picked, lost = pick(s, asked, every); recs, blob, lines, bad, moves = b"", b"", [], [], {}
    for q in picked:
        try: n, fps, d = pack(s, q)
        except ValueError as e: bad.append("%s (%s)" % (q.name, e)); continue
        nm = q.name.replace(" ", "_") or "move%d" % q.no; sp = s.speed(q); recs += struct.pack("<40sHHffIII", nm.encode("ascii", "replace")[:39], n, int(q.loop), fps, sp, len(blob), len(d), 0); blob += d
        moves[nm] = s.about(q, len(lines)); lines.append("seq %d %s %s %d %.3f %d %.3f" % (len(lines), nm, q.activity or "-", n, fps, q.loop, sp))
    nf = max(len(p[2]) for p in prims); body = struct.pack("<4s6I", b"RYPL", 1, s.nb, len(lines), len(prims), nf, len(blob)); par = struct.pack("<%dh" % s.nb, *[p if p >= 0 else -1 for p in s.parent])
    body += par + b"\0" * (-len(par) % 4) + back(GTA).astype("<f4").tobytes() + b"".join(struct.pack("<2BH", p[0], p[1], 0) for p in prims); fam = np.array([[p[2][f] for p in prims] for f in range(nf)], "<u2").tobytes(); body += fam + b"\0" * (-len(fam) % 4) + recs + blob
    os.makedirs(out, exist_ok=True); g = os.path.join(out, name + ".glb"); B.write(g)
    with open(g, "r+b") as f: f.seek(0, 2); f.write(struct.pack("<I4s", len(body), b"RYPL") + body); size = f.tell(); f.seek(8); f.write(struct.pack("<I", size))
    with open(os.path.join(out, name + ".people.txt"), "w", newline="\n") as f:
        f.write("people 1\nmesh %s.glb\njoints %d\nskins %d\n" % (name, s.nb, nf) + "".join("group %d %s %d\n" % (k, n.replace(" ", "_") or "-", len(L)) for k, (n, _, L) in enumerate(groups)) + "\n".join(lines) + "\n")
    return {"glb": g, "bytes": size, "joints": s.nb, "triangles": tris, "vertices": verts, "sequences": len(lines), "of": len(s.seqs), "skins": nf, "groups": [len(L) for _, _, L in groups], "bases": [x[1] for x in groups], "pictures": len(T), "lost pictures": sum(t["px"] is None for t in T),
            "not there": lost, "bad": bad, "moves": moves, "turned": flipped}


def about(s, q, i=None):
    """What a scene needs to know of a move: seconds, loops, where it walks to (right, forward, up), its events"""
    n = max(q.n - 1, 1); o = {**({"i": i} if i is not None else {}), "s": round(s.seconds(q), 3), "loop": q.loop, "events": [[round(min(1.0, max(0.0, f / n)), 4), ev, opt] for f, ev, opt in q.events]}
    if np.any(np.abs(q.move) > .5): o["walks"] = [round(float(x), 3) for x in GTA @ q.move * U]
    return o
Model.about = about


def still(s, seq=None, body=0, skin=0, scale=1.0, frame=0):
    """A posed model as plain triangles for props: [(texture number, places in metres (GTA axes, its own place), normals, uv, triangles)]"""
    q = s.seqs[seq] if isinstance(seq, int) and 0 <= seq < len(s.seqs) else s.seq(seq) if seq else (s.seqs[0] if s.seqs else None)
    try: P, Q = s.raw(q) if q else (None, None); W = s.world(mats(P[min(frame, len(P) - 1)], Q[min(frame, len(Q) - 1)])) if q else s.bind
    except ValueError: W = s.bind
    s.textures(); out = []
    for _, base, L in s.bodies():
        if not L: continue
        part = L[(max(0, body) // base) % len(L)]
        for mesh in part[5]:
            P, N, uv, _, t = s.corners(part, mesh, W); f = s.skins_[skin if 0 <= skin < len(s.skins_) else 0]; g, h = P @ GTA.T * U * scale, N @ GTA.T; fn = np.cross(g[t[:, 1]] - g[t[:, 0]], g[t[:, 2]] - g[t[:, 0]])
            if len(t) and ((fn * h[t].sum(1)).sum(1) > 0).mean() < .5: t = t[:, ::-1]
            out.append((int(f[mesh[0]]) if mesh[0] < len(f) else mesh[0], g, h, uv, t))
    return out


def main(a):
    import goldbsp as G
    every = "--all" in a; a = [x for x in a if x != "--all"]; asked = ()
    if "--seqs" in a: k = a.index("--seqs"); asked = a[k + 1].split(","); del a[k:k + 2]
    if len(a) != 3: print(__doc__); return 2
    F = G.Files(G.game(a[0])); r = convert(Model(a[1], F.read), a[2], os.path.basename(a[1])[:-4].lower(), asked, every); r.pop("moves"); print(r); return 0


if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
