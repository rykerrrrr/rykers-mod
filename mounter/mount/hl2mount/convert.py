"""MDL+VVD+VTX+VMT+VTF from the player's own VPKs -> one .glb. Output stays on this PC."""
import os, sys, time, json
import numpy as np
from .vpk import FileSystem
from .mdl import MDL, VVD, VTX, strip_group_triangles
from .vtf import VTF, png_bytes
from . import vmt, gltf

DEFAULT_GAME = os.path.join(os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2", "hl2")
INCH = 0.0254
# Source: X forward, Y left, Z up (inches). glTF: Y up, +Z is the model's front, +X its left (metres).
# So glTF (X, Y, Z) = Source (y, z, x) * 0.0254. A cyclic swap: a proper rotation, handedness kept.
C = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], np.float64)


def quat_to_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def mat_to_quat(m):
    t = np.trace(m)
    if t > 0:
        s = np.sqrt(t + 1) * 2
        q = [(m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, s / 4]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = np.sqrt(1 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        q = [s / 4, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s]
    elif m[1, 1] > m[2, 2]:
        s = np.sqrt(1 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        q = [(m[0, 1] + m[1, 0]) / s, s / 4, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s]
    else:
        s = np.sqrt(1 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
        q = [(m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, s / 4, (m[1, 0] - m[0, 1]) / s]
    q = np.array(q); return q / np.linalg.norm(q)


def turn_y(deg):
    a = np.radians(deg); c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def to_gltf_matrix(m, Ct=C):
    """Source 4x4 rigid transform (inches) -> glTF space (metres)."""
    out = np.eye(4)
    out[:3, :3] = Ct @ m[:3, :3] @ Ct.T
    out[:3, 3] = Ct @ m[:3, 3] * INCH
    return out


def norm_path(p):
    return p.replace("\\", "/").strip("/").lower()


# HL2-derived files must stay on this PC, in the mount folder's "out" folder (next to this package).
OUT_ROOT = os.environ.get("RYKERS_MAPS_OUT") or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "out")


def inside(path, root):
    # realpath leaves its \\?\ in front of a path that isn't there yet when another thread makes the folder above it meanwhile
    path, root = [os.path.normcase(p[4:] if p.startswith("\\\\?\\") and p[5:6] == ":" else p) for p in map(os.path.realpath, (path, root))]
    return path == root or path.startswith(root.rstrip("\\/") + os.sep)


def safe_name(n):
    """A file name with no folder, drive or odd characters (a texture name comes from a VMT text file)."""
    n = "".join(c if c.isalnum() or c in "-_." else "_" for c in n).strip(".")
    return n or "unnamed"


def rest_pose(mdl):
    """World (model space, inches) 4x4 matrix of every bone in the reference pose."""
    world = []
    for bn in mdl.bones:
        L = np.eye(4); L[:3, :3] = quat_to_mat(bn.quat); L[:3, 3] = bn.pos
        if bn.parent >= len(world):
            raise ValueError("bone %s comes before its parent" % bn.name)
        world.append(world[bn.parent] @ L if bn.parent >= 0 else L)
    return world


def iris_uv(eye, world, P):
    """Source's eye shader projects the iris flat along the eyeball's forward axis; the texture is
    1 / iris_scale units wide, centred on the eyeball. P: (n, 3) model-space positions. Returns (n, 2) UVs."""
    B = world[eye.bone]
    org = B[:3, :3] @ eye.org + B[:3, 3]
    f = B[:3, :3] @ eye.forward
    f /= np.linalg.norm(f)
    if np.dot(P.mean(0) - org, f) < 0:  # the stored sign differs between models: point it out of the face
        f = -f
    u = B[:3, :3] @ eye.up
    u -= f * np.dot(u, f); u /= np.linalg.norm(u)
    r = np.cross(u, f)                    # the viewer's right when looking into the eye
    d = P - org
    return np.stack([0.5 + d @ r * eye.iris_scale, 0.5 - d @ u * eye.iris_scale], 1)


def iris_over_sclera(iris_rgba, sclera_rgb):
    a = iris_rgba[..., 3:4].astype(np.float32) / 255
    out = np.empty_like(iris_rgba)
    out[..., :3] = (iris_rgba[..., :3] * a + np.asarray(sclera_rgb, np.float32) * (1 - a) + 0.5).astype(np.uint8)
    out[..., 3] = 255
    out[0, :, :3] = out[-1, :, :3] = out[:, 0, :3] = out[:, -1, :3] = sclera_rgb  # clamp-to-edge shows sclera
    return out


class Converter:
    def __init__(self, game_dir=DEFAULT_GAME):
        self.lines = []
        t = time.perf_counter()
        self.fs = FileSystem(game_dir)
        self.log("opened %d VPKs in %s (%.2fs, read only)" % (len(self.fs.vpks), game_dir, time.perf_counter() - t))
        self._tex_cache = {}

    def log(self, s):
        self.lines.append(s)
        print(s, flush=True)

    def need(self, path):
        d = self.fs.read(path)
        if d is None:
            raise FileNotFoundError(path + " is not in the VPKs")
        return d

    def find_material(self, mdl, tex):
        t = norm_path(tex)
        cands = ["materials/%s/%s.vmt" % (norm_path(cd), t) if norm_path(cd) else "materials/%s.vmt" % t
                 for cd in mdl.cdtextures] + ["materials/%s.vmt" % t]
        for c in cands:
            c = c.replace("//", "/")
            if self.fs.has(c):
                return vmt.load(self.fs, c, self.log)
        self.log("  MISSING material %r (tried %s)" % (tex, ", ".join(cands)))
        return None

    def texture_png(self, path):
        if path in self._tex_cache:
            return self._tex_cache[path]
        res = None
        d = self.fs.read(path)
        if d is None:
            self.log("  MISSING texture %s -> flat grey" % path)
        else:
            try:
                v = VTF(d)
                res = (png_bytes(v.rgba), v)
                self.log("  texture %s: VTF %d.%d %s %dx%d, %d mips" % (path, v.version[0], v.version[1],
                         v.format_name, v.width, v.height, v.mips))
            except Exception as e:
                self.log("  texture %s could not be read (%s) -> flat grey" % (path, e))
        self._tex_cache[path] = res
        return res

    def convert(self, model_path, out_dir, skin=0, turn="auto", out_anywhere=False):
        T = {}
        t0 = time.perf_counter()
        mp = norm_path(model_path)
        if not mp.endswith(".mdl"):
            mp += ".mdl"
        base = mp[:-4]
        name = safe_name(os.path.basename(base))
        if not out_anywhere and not inside(out_dir, OUT_ROOT):
            raise ValueError("refusing to write HL2-derived files outside %s (got %s)" % (OUT_ROOT, out_dir))
        os.makedirs(out_dir, exist_ok=True)
        mdl = MDL(self.need(mp))
        vvd = VVD(self.need(base + ".vvd"))
        vtx = VTX(self.need(base + ".dx90.vtx"), mdl)
        T["read"] = time.perf_counter() - t0
        self.log("model %s: MDL v%d, %d bones, %d body parts, %d textures, %d skin families, cd paths %s"
                 % (mp, mdl.version, len(mdl.bones), len(mdl.bodyparts), len(mdl.textures),
                    mdl.numskinfamilies, mdl.cdtextures))
        self.log("  VVD: %d LOD0 vertices, %d fixups; checksums MDL %d VVD %d VTX %d"
                 % (len(vvd.verts), vvd.num_fixups, mdl.checksum, vvd.checksum, vtx.checksum))
        if not (mdl.checksum == vvd.checksum == vtx.checksum):
            self.log("  WARNING: checksums differ, files may not belong together")

        if not 0 <= skin < len(mdl.skins):
            raise ValueError("skin %d does not exist (the model has %d)" % (skin, len(mdl.skins)))
        # ---- gather triangles per material, as VVD vertex ids
        t1 = time.perf_counter()
        per_mat = {}
        eye_mesh = {}      # material -> [(eyeball, first vvd id, count)]
        plain_mats = set()
        skipped = []
        for bpi, bp in enumerate(mdl.bodyparts):
            if not bp.models:
                continue
            if len(bp.models) > 1:
                skipped.append("%s (%d choices, using choice 0)" % (bp.name, len(bp.models)))
            md = bp.models[0]
            vbase = md.vertexindex // 48
            for mi, mesh in enumerate(md.meshes):
                groups = vtx.bodyparts[bpi][0][mi]
                ids = []
                for sg in groups:
                    tri = strip_group_triangles(sg)
                    ids.append(vbase + mesh.vertexoffset + sg.verts[tri])
                if not ids:
                    continue
                tri = np.concatenate(ids)
                if len(tri) and (tri.min() < 0 or tri.max() >= len(vvd.verts)):
                    raise ValueError("mesh %d of %s points past the %d VVD vertices" % (mi, bp.name, len(vvd.verts)))
                mat = int(mdl.skins[skin][mesh.material]) if mdl.skins.size else mesh.material
                per_mat.setdefault(mat, []).append(tri)
                if mesh.materialtype == 1 and 0 <= mesh.materialparam < len(md.eyeballs):
                    eye_mesh.setdefault(mat, []).append((md.eyeballs[mesh.materialparam], vbase + mesh.vertexoffset,
                                                         mesh.numvertices))
                else:
                    plain_mats.add(mat)
        if skipped:
            self.log("  body groups with several choices: " + "; ".join(skipped))
        if any(md.numeyeballs for bp in mdl.bodyparts for md in bp.models[:1]):
            self.log("  model has eyeballs: the iris is baked flat onto the eye (no eye shader, no glint, no looking around)")

        # Props face Source +X, which lands on glTF +Z (front) already. Biped characters (ValveBiped skeleton) are
        # stored facing Source -Y in their reference pose (their animations turn them); turn them 90 deg to face +Z.
        if turn == "auto":
            turn = 90.0 if any(bn.name.lower().startswith("valvebiped.") for bn in mdl.bones) else 0.0
        turn = float(turn)
        Ct = turn_y(turn) @ C
        self.log("  axes: glTF (X,Y,Z) = Source (y,z,x) * 0.0254 (inches to metres, Z-up to Y-up)%s"
                 % (", then turned %g deg around up so the front faces +Z" % turn if turn else ""))
        V = vvd.verts
        pos = (V["pos"].astype(np.float64) @ Ct.T * INCH).astype(np.float32)
        nrm = V["nrm"].astype(np.float64) @ Ct.T
        nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-12)
        nrm = nrm.astype(np.float32)
        uv = V["uv"].astype(np.float32)
        world = rest_pose(mdl)
        iris_mats = set()
        for mat, eyes in eye_mesh.items():
            if mat in plain_mats:
                continue  # the material is also used by an ordinary mesh: keep its own UVs
            for eye, first, cnt in eyes:
                if eye.iris_scale <= 0 or not 0 <= eye.bone < len(mdl.bones):
                    break
                uv[first:first + cnt] = iris_uv(eye, world, V["pos"][first:first + cnt].astype(np.float64))
            else:
                iris_mats.add(mat)

        skinned = len(mdl.bones) > 1
        # winding: compare face normals with the stored vertex normals, flip if most disagree
        all_t = np.concatenate([np.concatenate(v) for v in per_mat.values()]) if per_mat else np.zeros((0, 3), int)
        if len(all_t):
            fn = np.cross(pos[all_t[:, 1]] - pos[all_t[:, 0]], pos[all_t[:, 2]] - pos[all_t[:, 0]])
            vn = nrm[all_t].sum(1)
            agree = float(((fn * vn).sum(1) > 0).mean())
            flip = agree < 0.5
            self.log("  winding: %.1f%% of triangles agree with vertex normals as stored -> %s"
                     % (agree * 100, "reversed to counter-clockwise" if flip else "kept"))
        else:
            flip = False
        T["mesh"] = time.perf_counter() - t1

        # ---- glTF
        t2 = time.perf_counter()
        b = gltf.Builder()
        j = b.j
        tex_dir = os.path.join(out_dir, name + "_textures")
        prims = []
        ntex = 0
        tri_total = vert_total = 0
        for mat in sorted(per_mat):
            tri = np.concatenate(per_mat[mat])
            if flip:
                tri = tri[:, ::-1]
            used, inv = np.unique(tri.ravel(), return_inverse=True)
            idx = inv.reshape(-1, 3)
            prim = {"attributes": {
                "POSITION": b.accessor(pos[used], "VEC3", 34962, minmax=True),
                "NORMAL": b.accessor(nrm[used], "VEC3", 34962),
                "TEXCOORD_0": b.accessor(uv[used], "VEC2", 34962)}}
            if skinned:
                w = V["w"][used].astype(np.float32).copy()
                jn = V["b"][used].astype(np.uint8).copy()
                nb = V["nb"][used]
                for k in range(3):
                    w[nb <= k, k] = 0; jn[nb <= k, k] = 0
                s = w.sum(1, keepdims=True)
                w = np.where(s > 0, w / np.where(s > 0, s, 1), [1, 0, 0])
                j4 = np.zeros((len(used), 4), np.uint8); j4[:, :3] = jn
                w4 = np.zeros((len(used), 4), np.float32); w4[:, :3] = w
                prim["attributes"]["JOINTS_0"] = b.accessor(j4, "VEC4", 34962)
                prim["attributes"]["WEIGHTS_0"] = b.accessor(w4, "VEC4", 34962)
            itype = np.uint16 if len(used) < 65536 else np.uint32
            prim["indices"] = b.accessor(idx.astype(itype).ravel(), "SCALAR", 34963)
            tri_total += len(idx); vert_total += len(used)

            texname = mdl.textures[mat] if mat < len(mdl.textures) else "material%d" % mat
            m = self.find_material(mdl, texname)
            gm = {"name": texname, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.8}}
            tex_path = None
            if m:
                bt = m.texture()
                self.log("  material %s: %s shader %s, base texture %s, alpha %s"
                         % (texname, m.path, m.shader, bt, m.alpha_mode))
                if bt:
                    tex_path = "materials/" + norm_path(bt)
                    if not tex_path.endswith(".vtf"):
                        tex_path += ".vtf"
                if m.alpha_mode != "OPAQUE":
                    gm["alphaMode"] = m.alpha_mode
                    if m.alpha_mode == "MASK":
                        gm["alphaCutoff"] = float(m.keys.get("$alphatestreference", 0.5))
                if m.keys.get("$nocull", "0") not in ("0", ""):
                    gm["doubleSided"] = True
            got = self.texture_png(tex_path) if tex_path else None
            clamp = False
            if mat in iris_mats and m and m.iris():
                ip = "materials/" + norm_path(m.iris())
                ip = ip if ip.endswith(".vtf") else ip + ".vtf"
                ig = self.texture_png(ip)
                if ig:
                    sclera = (235, 228, 220)  # GUESS for eyerefract, which has no white-of-the-eye texture
                    if got and ip != tex_path:
                        c = got[1].rgba; h, w = c.shape[:2]
                        sclera = tuple(int(x) for x in c[h // 4:3 * h // 4, w // 4:3 * w // 4, :3].reshape(-1, 3).mean(0))
                    comp = iris_over_sclera(ig[1].rgba, sclera)
                    got = (png_bytes(comp), ig[1]); tex_path = ip[:-4] + "_projected.vtf"; clamp = True
                    self.log("  material %s: iris %s projected along the eyeball's forward axis over sclera colour %s"
                             % (texname, ip, sclera))
            if got:
                png, v = got
                os.makedirs(tex_dir, exist_ok=True)
                fn = os.path.join(tex_dir, safe_name(os.path.basename(tex_path)[:-4]) + ".png")
                with open(fn, "wb") as f:
                    f.write(png)
                gm["pbrMetallicRoughness"]["baseColorTexture"] = {"index": b.image(png, os.path.basename(fn), clamp)}
                ntex += 1
            else:
                if m is None or not tex_path:
                    self.log("  material %s: no base texture -> flat grey" % texname)
                gm["pbrMetallicRoughness"]["baseColorFactor"] = [0.5, 0.5, 0.5, 1.0]
            j["materials"].append(gm)
            prim["material"] = len(j["materials"]) - 1
            prims.append(prim)
        j["meshes"].append({"name": name, "primitives": prims})
        j["nodes"].append({"name": name, "mesh": 0})
        j["scenes"][0]["nodes"].append(0)

        if skinned:
            dev = max(float(np.abs(world[i] @ bn.pose_to_bone - np.eye(4)).max()) for i, bn in enumerate(mdl.bones))
            self.log("  skeleton: %d bones; rest pose (pos+quat chain) times poseToBone differs from identity by at most %.2e"
                     % (len(mdl.bones), dev))
            first = len(j["nodes"])
            gw = [to_gltf_matrix(w, Ct) for w in world]
            for i, bn in enumerate(mdl.bones):
                local = np.linalg.inv(gw[bn.parent]) @ gw[i] if bn.parent >= 0 else gw[i]
                node = {"name": bn.name, "translation": [float(x) for x in local[:3, 3]],
                        "rotation": [float(x) for x in mat_to_quat(local[:3, :3])]}
                kids = [first + k for k, c in enumerate(mdl.bones) if c.parent == i]
                if kids:
                    node["children"] = kids
                j["nodes"].append(node)
                if bn.parent < 0:
                    j["scenes"][0]["nodes"].append(first + i)
            ibm = np.stack([to_gltf_matrix(bn.pose_to_bone, Ct).T.ravel() for bn in mdl.bones]).astype(np.float32)
            j["skins"] = [{"name": name + "_skeleton", "joints": list(range(first, first + len(mdl.bones))),
                           "inverseBindMatrices": b.accessor(ibm, "MAT4")}]
            j["nodes"][0]["skin"] = 0
        T["build"] = time.perf_counter() - t2

        t3 = time.perf_counter()
        out = os.path.join(out_dir, name + ".glb")
        size = b.write(out)
        T["write"] = time.perf_counter() - t3
        summ, probs = gltf.validate(out)
        T["validate"] = time.perf_counter() - t3 - T["write"]
        T["total"] = time.perf_counter() - t0
        lo, hi = pos.min(0), pos.max(0)
        self.log("  size in metres (glTF X left, Y up, Z front): %.3f x %.3f x %.3f"
                 % tuple(hi - lo))
        self.log("  wrote %s (%d bytes): %d triangles, %d vertices, %d materials, %d textures, %d joints"
                 % (out, size, tri_total, vert_total, len(prims), ntex, len(mdl.bones) if skinned else 0))
        self.log("  validator: %s; problems: %s" % (json.dumps(summ), probs or "none"))
        self.log("  timings (s): " + ", ".join("%s %.3f" % kv for kv in T.items()))
        res = {"model": mp, "turn_deg": turn, "glb": out, "ok": not probs, "problems": probs, "timings": T,
               "size_m": [float(x) for x in hi - lo], **summ}
        with open(os.path.join(out_dir, name + ".log"), "w") as f:
            f.write("\n".join(self.lines) + "\n")
        with open(os.path.join(out_dir, name + ".json"), "w") as f:
            json.dump(res, f, indent=1)
        return res


USAGE = """hl2mount - turn a Half-Life 2 model from YOUR install into a .glb on this PC (read only)
  python -I hl2mount <model path inside the VPKs> <out folder> [--skin N] [--turn auto|DEG] [--game DIR]
     <out folder> must be inside the mount folder's out\ folder (HL2 files stay on this PC);
     --out-anywhere lifts that check
  python -I hl2mount --list <prefix> [--game DIR]
  python -I hl2mount --validate <file.glb>"""


def main(argv):
    game = DEFAULT_GAME
    if "--game" in argv:
        i = argv.index("--game"); game = argv[i + 1]; del argv[i:i + 2]
    skin = 0
    if "--skin" in argv:
        i = argv.index("--skin"); skin = int(argv[i + 1]); del argv[i:i + 2]
    turn = "auto"
    anywhere = "--out-anywhere" in argv
    if anywhere:
        argv.remove("--out-anywhere")
    if "--turn" in argv:
        i = argv.index("--turn"); turn = argv[i + 1]; del argv[i:i + 2]
    if len(argv) == 2 and argv[0] == "--validate":
        s, p = gltf.validate(argv[1])
        print(json.dumps(s)); print("problems:", p or "none")
        return 1 if p else 0
    if len(argv) == 2 and argv[0] == "--list":
        for k in FileSystem(game).list(argv[1]):
            print(k)
        return 0
    if len(argv) != 2:
        print(USAGE); return 2
    r = Converter(game).convert(argv[0], argv[1], skin, turn, anywhere)
    return 0 if r["ok"] else 1
