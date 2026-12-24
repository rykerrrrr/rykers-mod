"""A Source model with a skeleton -> one .glb: an ordinary glTF skin (any viewer opens it) and one more chunk, "RYPL", with the
packed sequences, body groups and skins Vodka draws with (other readers skip chunks they don't know). FORMAT.md says it all.
  python -I people.py <game folder with *_dir.vpk> <models/x.mdl> <out folder> [--seqs a,b,ACT_C] [--all] [--side 1024]
Reads the player's own install, read only; what it writes stays on this PC."""
import os, sys, struct, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE)
import srcanim as A
from hl2mount import gltf, vmt
from hl2mount.mdl import MDL, VVD, VTX, strip_group_triangles
from hl2mount.vtf import VTF, png_bytes

INCH = .0254
G = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1.0]])      # Source -> GTA axes: forward X -> +Y, left Y -> -X, up stays
GL = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0.0]])      # Source -> glTF axes (GTA = -x, z, y of it)
VERSION, SEQ_LOOP, SEQ_LAYER, SEQ_AFTER, SEQ_SOME = 1, 1, 2, 4, 8   # scenes: moves laid over another one (SCENES-FORMAT.md 7)
WANT = ("ACT_IDLE", "ACT_WALK", "ACT_RUN", "ACT_JUMP", "ACT_GLIDE", "ACT_LAND", "ACT_CROUCHIDLE", "ACT_WALK_CROUCH", "ACT_BUSY_SIT_CHAIR", "ACT_IDLE_ANGRY")
BY_NAME = (("ACT_IDLE", "idle"), ("ACT_WALK", "walk"), ("ACT_RUN", "run"))


def norm(p): return p.replace("\\", "/").strip("/").lower()


def choose(m, asked, every):
    """The sequences to pack: the everyday ones by activity (or by name when a model has no activities) and what the map asked for."""
    out, not_there = {}, []
    def take(s, act): out.setdefault(s.name.lower(), (s, act))
    for act in WANT:
        for s in m.byact.get(act, [])[:3]:
            if not s.flags & A.DELTA: take(s, act)
    for act, word in BY_NAME:
        if not any(a == act for _s, a in out.values()):
            s = next((s for n, s in sorted(m.seqs.items()) if n.startswith(word) and not s.flags & A.DELTA), None)
            if s: take(s, act)
    for a in asked:
        s = m.seqs.get(a.lower()); hit = [s] if s else m.byact.get(a.upper(), [])
        if not hit: not_there.append(a)
        for s in hit: take(s, a.upper() if a.upper().startswith("ACT_") else s.activity)
    if every or not out:
        for s in m.seqs.values():
            if not s.flags & A.DELTA: take(s, s.activity)
    return list(out.values()), not_there


def laid(m, s):
    """is this a move to lay over another one: a difference, or one that leaves joints of its own skeleton alone"""
    mp = m._map(s.rig); return bool(s.flags & A.DELTA) or bool((s.weights[mp[mp >= 0]] < .999).any())


def line(t, k, tol=.01):
    """a curve with only the points it needs"""
    keep = {0, len(t) - 1}; todo = [(0, len(t) - 1)]
    while todo:
        a, b = todo.pop()
        if b - a < 2: continue
        e = np.abs(k[a:b + 1] - np.interp(t[a:b + 1], [t[a], t[b]], [k[a], k[b]])); i = int(e.argmax())
        if e[i] > tol: keep.add(a + i); todo += [(a, a + i), (a + i, b)]
    return [[round(float(t[i]), 4), round(float(k[i]), 3)] for i in sorted(keep)]


def pack_seq(m, s):
    """[(name, flag bits, frames, fps, bytes)] of a sequence: one record for a move of the whole body; a laid one is a part (joints with a share),
    a difference, or both (the second one's name ends in #add). Notes on it in m.notes[name]."""
    n, fps = m.frames(s); n = min(max(n, 1), 4096); c = np.linspace(0, 1, n) if n > 1 else np.zeros(1); nm = s.name
    if not laid(m, s): return [(nm, 0, n, fps, pack(*m.pose(s, c)))]
    x = A.Split(m.main, n); m.lay(s, c, np.ones(n), x); out = []; note = {}; env = x.W.max(1)
    if env.max() > .002:
        big = np.maximum(env, 1e-9)[:, None]; sh = (x.W * (env > .02)[:, None] / big).max(0); lost = float(np.abs(x.W - sh * env[:, None]).max())
        if env.min() < .995: note["env"] = line(c, env)
        if lost > .02: note["env_off"] = round(lost, 3)        # joints that fade at different times: one curve can't say it all
        out.append((nm, SEQ_SOME, n, fps, pack(x.P, x.Q) + (np.rint(sh * 255).astype("u1").tobytes() + b"\0" * 3)[:(len(sh) + 3) // 4 * 4]))
    if np.abs(x.dP).max() > 2e-3 or np.abs(x.dQ[..., :3]).max() > 5e-4:
        after = x.posts != {False}; out.append((nm + "#add" * bool(out), SEQ_LAYER | SEQ_AFTER * after, n, fps, pack(x.dP, x.dQ)))
        if len(x.posts) > 1: note["mixed"] = True
    if not out: out.append((nm, SEQ_LAYER | SEQ_AFTER, 1, fps, pack(np.zeros((1,) + x.dP.shape[1:]), x.dQ[:1] * 0 + [0, 0, 0, 1.0]))); note["nothing"] = True
    m.notes[nm.lower()] = note; return out


def pack(P, Q):
    """rotations as 4 x i16, places as 3 x u16 in a box per joint; a joint that keeps still has one key"""
    n = len(P); p = (P @ G.T) * INCH; q = np.concatenate([Q[..., :3] @ G.T, Q[..., 3:]], -1)
    for f in range(1, n): q[f] = np.where((q[f] * q[f - 1]).sum(-1, keepdims=True) < 0, -q[f], q[f])
    if not (np.isfinite(p).all() and np.isfinite(q).all()): raise ValueError("a pose that is not a number")
    qi = np.clip(np.rint(q * 32767), -32767, 32767).astype("<i2"); flags, body = [], []
    for b in range(p.shape[1]):
        r = bool((np.abs(qi[:, b].astype(int) - qi[0, b]) > 2).any()); lo, hi = p[:, b].min(0), p[:, b].max(0); t = bool((hi - lo > 2e-4).any())
        flags.append(r | t << 1); body.append((qi[:, b] if r else qi[:1, b]).tobytes())
        if t:
            d = np.maximum(hi - lo, 1e-9); k = np.rint((p[:, b] - lo) / d * 65535).astype("<u2")
            body.append(struct.pack("<6f", *lo, *d) + k.tobytes() + b"\0" * (n * 6 % 4))
        else: body.append(struct.pack("<3f", *p[0, b]))
    fl = bytes(flags); return fl + b"\0" * (-len(fl) % 4) + b"".join(body)


def shrink(px, side):
    while max(px.shape[:2]) > side and min(px.shape[:2]) > 1:
        h, w = px.shape[0] // 2 * 2, px.shape[1] // 2 * 2; x = px[:h, :w].astype(np.uint16)
        px = ((x[0::2, 0::2] + x[1::2, 0::2] + x[0::2, 1::2] + x[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return px


def convert(read, has, path, out_dir, asked=(), every=False, side=1024, log=print, picks=None, name=None, most_skins=64, eyes=False):
    """most_skins: only the first ones. eyes: irises painted on, no see-through pieces: for a drawer without shaders of its own"""
    t0 = time.perf_counter(); path = norm(path); base = path[:-4]; name = name or "".join(c if c.isalnum() or c in "_-" else "_" for c in os.path.basename(base)) or "model"
    m = A.Model(path, read); m.notes = {}; mdl = MDL(read(path)); vv = VVD(read(base + ".vvd")); vx = VTX(read(base + ".dx90.vtx"), mdl)
    if not mdl.checksum == vv.checksum == vx.checksum: raise ValueError("the model's files don't belong together")
    nb = len(m.main.names); V = vv.verts; b = gltf.Builder(); j = b.j; j["asset"]["generator"] = "Rykers mod people converter (local only)"
    pos, nrm = V["pos"] @ GL.T * INCH, V["nrm"] @ GL.T; nrm = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    w = V["w"].astype(np.float64).copy(); jn = V["b"].copy()
    for k in range(3): w[V["nb"] <= k, k] = 0; jn[V["nb"] <= k, k] = 0
    s = w.sum(1, keepdims=True); w = np.where(s > 0, w / np.where(s > 0, s, 1), [1, 0, 0])
    if len(jn) and jn.max() >= nb: raise ValueError("a vertex on a bone that isn't there")
    mats, pics, lost = {}, {}, []
    def look(t):
        if t in mats: return mats[t]
        tn = norm(mdl.textures[t]) if t < len(mdl.textures) else ""; mat = None
        for cd in list(mdl.cdtextures) + [""]:
            p = ("materials/%s/%s.vmt" % (norm(cd), tn)).replace("//", "/")
            if has(p): mat = material(read, p); break
        gm = {"name": tn, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": .8}}; bt = mat.texture() if mat else None
        if mat and mat.alpha_mode != "OPAQUE": gm["alphaMode"] = mat.alpha_mode
        if mat and mat.alpha_mode == "MASK": gm["alphaCutoff"] = .5
        if mat and mat.keys.get("$nocull", "0") not in ("0", ""): gm["doubleSided"] = True
        if bt:
            tp = "materials/" + norm(bt); tp += "" if tp.endswith(".vtf") else ".vtf"
            if tp not in pics:
                try: pics[tp] = b.image(png_bytes(shrink(VTF(read(tp)).rgba, side)), os.path.basename(tp))
                except Exception as e: pics[tp] = None; lost.append("%s (%s)" % (tp, e))
            if pics[tp] is not None: gm["pbrMetallicRoughness"]["baseColorTexture"] = {"index": pics[tp]}
        else: lost.append(tn)
        if "baseColorTexture" not in gm["pbrMetallicRoughness"]: gm["pbrMetallicRoughness"]["baseColorFactor"] = [.5, .5, .5, 1]
        j["materials"].append(gm); mats[t] = len(j["materials"]) - 1; return mats[t]
    def eye(t, mt, px):
        k = (t, "eye")
        if k not in mats: j["materials"].append({"name": norm(mdl.textures[t]), "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": .4, "baseColorTexture": {"index": b.image(png_bytes(px), norm(mdl.textures[t]))}}}); mats[k] = len(j["materials"]) - 1
        return mats[k]
    def thin(t):
        i = look(t); return j["materials"][i].get("alphaMode") == "BLEND"
    prims, tris, verts, agree = [], 0, 0, []; E = Eyes(m, read, has) if eyes else None
    for bi, bp in enumerate(mdl.bodyparts):
        for ci, md in enumerate(bp.models):
            gp = []
            for mi, mesh in enumerate(md.meshes):
                t = [md.vertexindex // 48 + mesh.vertexoffset + g.verts[strip_group_triangles(g)] for g in vx.bodyparts[bi][ci][mi]]; t = np.concatenate(t) if t else np.zeros((0, 3), int)
                if not len(t): continue
                if t.min() < 0 or t.max() >= len(V): raise ValueError("a triangle past the vertices")
                fn = np.cross(pos[t[:, 1]] - pos[t[:, 0]], pos[t[:, 2]] - pos[t[:, 0]]); agree.append(((fn * nrm[t].sum(1)).sum(1) > 0).mean())
                if agree[-1] < .5: t = t[:, ::-1]
                used, inv = np.unique(t.ravel(), return_inverse=True); j4 = np.zeros((len(used), 4), np.uint8); j4[:, :3] = jn[used]; w4 = np.zeros((len(used), 4), np.float32); w4[:, :3] = w[used]
                fams = [int(f[mesh.material]) for f in mdl.skins[:most_skins]] if mdl.skins.size else [mesh.material]; uv = V["uv"][used]; painted = E.at(mesh_place(m.main.d, bi, ci, mi)[0], bi, ci, fams[0], mdl, V["pos"][used]) if E else None
                if painted: fams = fams[:1]; uv = painted[0]
                elif E and thin(fams[0]): continue
                gp.append({"attributes": {"POSITION": b.accessor(pos[used].astype(np.float32), "VEC3", 34962, minmax=True), "NORMAL": b.accessor(nrm[used].astype(np.float32), "VEC3", 34962),
                           "TEXCOORD_0": b.accessor(uv.astype(np.float32), "VEC2", 34962), "JOINTS_0": b.accessor(j4, "VEC4", 34962), "WEIGHTS_0": b.accessor(w4, "VEC4", 34962)},
                           "indices": b.accessor(inv.astype(np.uint16 if len(used) < 65536 else np.uint32).ravel(), "SCALAR", 34963), "material": eye(fams[0], mesh, painted[1]) if painted else look(fams[0])})
                prims.append((bi, ci, [eye(fams[0], mesh, painted[1])] if painted else [look(f) for f in fams])); tris += len(t); verts += len(used)
            if gp:
                j["meshes"].append({"name": "%s/%d" % (bp.name, ci), "primitives": gp}); j["nodes"].append({"name": "%s/%d" % (bp.name, ci), "mesh": len(j["meshes"]) - 1, "skin": 0}); j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
    if not prims: raise ValueError("no triangles")
    first = len(j["nodes"])                                                      # the skeleton, for ordinary viewers
    for i, n in enumerate(m.main.names):
        q = m.main.quat[i]; node = {"name": n, "translation": [float(x) for x in GL @ m.main.pos[i] * INCH], "rotation": [float(x) for x in list(GL @ q[:3]) + [q[3]]]}
        kids = [first + k for k, p in enumerate(m.main.parent) if p == i]
        if kids: node["children"] = kids
        j["nodes"].append(node)
        if m.main.parent[i] < 0: j["scenes"][0]["nodes"].append(first + i)
    def moved(ax):
        o = np.zeros((nb, 3, 4)); o[:, :, :3] = ax @ m.main.bind[:, :, :3] @ ax.T; o[:, :, 3] = m.main.bind[:, :, 3] @ ax.T * INCH; return o
    ib = np.tile(np.eye(4), (nb, 1, 1)); ib[:, :3] = moved(GL)
    j["skins"] = [{"joints": list(range(first, first + nb)), "inverseBindMatrices": b.accessor(ib.transpose(0, 2, 1).reshape(nb, 16).astype(np.float32), "MAT4")}]
    picked, not_there = choose(m, asked, every) if picks is None else (picks(m), []); recs, blob, lines, bad, layers = b"", b"", [], [], []
    for s, act in picked:
        try: packed = pack_seq(m, s)
        except ValueError as e: bad.append("%s (%s)" % (s.name, e)); continue
        loop = bool(s.flags & A.LOOPING); sp = m.speed(s)
        for nm, fl, n, fps, data in packed:
            recs += struct.pack("<40sHHffIII", nm.encode("ascii", "replace")[:39], n, SEQ_LOOP * loop | fl, fps, sp, len(blob), len(data), 0); blob += data
            lines.append("seq %d %s %s %d %.3f %d %.3f" % (len(lines), nm.replace(" ", "_") or "-", act or "-", n, fps, loop, sp))
            if fl: layers.append("layer %d %d %d" % (len(lines) - 1, bool(fl & SEQ_LAYER), bool(fl & SEQ_AFTER)))
    nfam = max(len(p[2]) for p in prims); body = struct.pack("<4s6I", b"RYPL", VERSION, nb, len(lines), len(prims), nfam, len(blob))
    par = struct.pack("<%dh" % nb, *m.main.parent); body += par + b"\0" * (-len(par) % 4) + moved(G).astype("<f4").tobytes()
    body += b"".join(struct.pack("<2BH", p[0], p[1], 0) for p in prims); fam = np.array([[p[2][min(f, len(p[2]) - 1)] for p in prims] for f in range(nfam)], "<u2").tobytes(); body += fam + b"\0" * (-len(fam) % 4) + recs + blob
    os.makedirs(out_dir, exist_ok=True); out = os.path.join(out_dir, name + ".glb"); b.write(out)
    with open(out, "r+b") as f:
        f.seek(0, 2); f.write(struct.pack("<I4s", len(body), b"RYPL") + body)
        size = f.tell(); f.seek(8); f.write(struct.pack("<I", size))
    with open(os.path.join(out_dir, name + ".people.txt"), "w", newline="\n") as f:
        f.write("people 1\nmesh %s.glb\njoints %d\nskins %d\n" % (name, nb, nfam) + "".join("group %d %s %d\n" % (i, p.name.replace(" ", "_") or "-", len(p.models)) for i, p in enumerate(mdl.bodyparts)) + "\n".join(lines + layers) + "\n")
    r = dict(glb=out, bytes=size, moves_bytes=len(body), joints=nb, triangles=tris, vertices=verts, sequences=len(lines), skins=nfam, not_there=not_there, missing_includes=len(m.missing), lost_textures=len(lost), bad=bad, notes=m.notes, seconds=round(time.perf_counter() - t0, 2))
    log(r); return r


class Eyes:
    """The game paints an iris on the eyeball by a rule of its own (an eye looks at things). Here it looks straight ahead: the picture for that, and where each vertex is on it."""

    def __init__(self, m, read, has): self.m, self.read, self.has = m, read, has

    def pixels(self, t):
        tp = "materials/" + norm(t); tp += "" if tp.endswith(".vtf") else ".vtf"; return shrink(VTF(self.read(tp)).rgba, 128).astype(np.float32)

    def at(self, mesh, bi, ci, tex, mdl, pos):
        """(uv, picture) of an eyeball's mesh; None: it isn't one, or can't be read"""
        d = self.m.main.d
        try:
            if A.i4(d, mesh + 24) != 1: return None
            o = A.i4(d, 236) + 16 * bi; o += A.i4(d, o + 12) + 148 * ci; n = A.i4(d, mesh + 28)
            if not 0 <= n < A.i4(d, o + 100): return None
            e = o + A.i4(d, o + 104) + 172 * n; bone = A.i4(d, e + 4); org, z, up, fw, sc = np.array(A.u("<3f", d, e + 8)), *A.u("<f", d, e + 20), np.array(A.u("<3f", d, e + 28)), np.array(A.u("<3f", d, e + 40)), A.u("<f", d, e + 60)[0]
            B = np.vstack([self.m.main.bind[bone], [0, 0, 0, 1]]); W = np.linalg.inv(B); org = W[:3, :3] @ org + W[:3, 3]; up, fw = W[:3, :3] @ up, W[:3, :3] @ fw
            fw /= np.linalg.norm(fw); rt = np.cross(fw, up); rt /= np.linalg.norm(rt); fw = fw + z * rt; fw /= np.linalg.norm(fw); rt = np.cross(fw, up); rt /= np.linalg.norm(rt); up = np.cross(rt, fw)
            uv = np.stack([.5 - sc * ((pos - org) @ rt), .5 - sc * ((pos - org) @ up)], 1); mat = None
            for cd in list(mdl.cdtextures) + [""]:
                p = ("materials/%s/%s.vmt" % (norm(cd), norm(mdl.textures[tex]))).replace("//", "/")
                if self.has(p): mat = material(self.read, p); break
            iris = mat.keys.get("$iris"); I = self.pixels(iris)
            if not np.isfinite(uv).all(): return None
            if "$corneatexture" in mat.keys: return np.clip(uv * .5 + .25, .01, .99), np.dstack([I[..., :3], np.full(I.shape[:2], 255.0)]).astype("u1")   # this picture holds the white as well, over twice the width
            S = 192; base = self.pixels(mat.keys["$basetexture"])[..., :3].reshape(-1, 3); white = np.sort(base, 0)[len(base) // 2:].mean(0); g = (np.arange(S) + .5) / S * 3 - 1; x, y = np.meshgrid(g, g); r2 = ((x - .5) ** 2 + (y - .5) ** 2) / 2.25
            out = white * (1 - .45 * np.clip(r2, 0, 1))[..., None]; inn = (x > 0) & (x < 1) & (y > 0) & (y < 1); px = I[(np.clip(y, 0, .999) * I.shape[0]).astype(int), (np.clip(x, 0, .999) * I.shape[1]).astype(int)]; a = (px[..., 3:] / 255 * inn[..., None])
            out = out * (1 - a) + px[..., :3] * a; return np.clip((uv + 1) / 3, .002, .998), np.dstack([out, np.full((S, S), 255.0)]).astype("u1")
        except (AttributeError, IndexError, KeyError, TypeError, ValueError, struct.error, np.linalg.LinAlgError, FileNotFoundError): return None


def mesh_place(d, bi, ci, mi):
    """(offset of a mesh's header in the MDL, its vertex count)"""
    o = A.i4(d, 236) + 16 * bi; o += A.i4(d, o + 12) + 148 * ci; o += A.i4(d, o + 76) + 116 * mi; return o, A.i4(d, o + 8)


class FS:
    def __init__(self, read): self.read = read


def material(read, p):
    """a material as a card of today has it: some name their picture only in a block for these (">=dx90_20b"), as the soldiers' do"""
    mat = vmt.load(FS(read), p, lambda _x: None)
    for k, b in list(mat.keys.items()) if mat else ():
        if isinstance(b, dict) and k.startswith(">") and "dx" in k: mat.keys.update({n: v for n, v in b.items() if not isinstance(v, dict)})
    return mat


def main(a):
    from hl2mount.vpk import VPK
    every = "--all" in a; a = [x for x in a if x != "--all"]; asked, side = (), 1024
    if "--seqs" in a: i = a.index("--seqs"); asked = [x for x in a[i + 1].split(",") if x]; del a[i:i + 2]
    if "--side" in a: i = a.index("--side"); side = int(a[i + 1]); del a[i:i + 2]
    if len(a) != 3: print(__doc__); return 2
    V = [VPK(os.path.join(a[0], f)) for f in sorted(os.listdir(a[0])) if f.endswith("_dir.vpk") and "sound" not in f]
    read = lambda p: next((d for d in (v.read(p) for v in V) if d is not None), None)
    convert(read, lambda p: any(v.has(p) for v in V), a[1], a[2], asked, every, side); return 0


if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
