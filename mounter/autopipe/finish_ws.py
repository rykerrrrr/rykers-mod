"""hl2maps: finish.py (hl2room) made general for every HL2 map.
After bspmount --nosky:
 (1) the map's textures go into ONE shared pool  out\\hl2\\_textures\\<sha1>.png  (deduplicated by content across all maps),
     the map keeps a list of the hashes it uses (textures.json);
 (2) one combined .glb (map + every prop placed), images embedded (Vodka's glb reader refuses external uris);
 (3) the numbers, incl. what Vodka puts on the GPU (vertices x 32 B + indices x 4 B + RGBA8 with every mip);
 (4) a walk test from the player start and the landmarks -> walkable floors, walls, boxes at coarse / medium / full;
 (5) top-down pictures of the walk test.
Run:  python -I finish_map.py <out\\hl2\\<map>> <map.bsp> <out\\hl2\\_textures>
hl2ws copy (finish_ws.py): imports bspmount_ws and hl2ws\\hl2mount; <map.bsp> may also be "<Workshop id>::<map name>": the BSP
is then read from inside that item's workshop_dir.vpk (read only, never copied out)
Writes only inside the mounter's mount\\out (hl2mount's guarded folder; checked with hl2mount's own inside())."""
import sys, os, json, struct, hashlib, time
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, here)   # hl2ws: our hl2mount copy and bspmount_ws live here; the mounter's mount is not on the path
import numpy as np
from hl2mount import gltf
from hl2mount.convert import OUT_ROOT, inside
from hl2mount.vtf import png_bytes
from bspmount_ws.bsp import BSP
from bspmount_ws.nums import floats
from bspmount_ws.starts import starts as find_starts
from bspmount_ws.nosky import Keep
from bspmount_ws import collision as col
from bspmount_ws.world import INCH, C, angle_matrix, disp_geometry
from bspmount_ws.fs import find_map, mapped
from hl2mount.vpk import workshop_vpks


def bsp_bytes(m):   # hl2ws: a .bsp file, or "<Workshop id>::<map>" read from inside the item's VPK
    if "::" in m and not os.path.isfile(m):
        item, mp = m.split("::", 1)
        if os.pathsep in item or not os.path.isfile(os.path.join(item, "workshop_dir.vpk")):   # Black Mesa: game folders
            d, where = find_map(mp, [x for x in item.split(os.pathsep) if x])
        else:
            d, where = find_map(mp, [], workshop_vpks(item))
        if d is None:
            sys.exit("map %s is not in Workshop item %s" % (mp, item))
        return d
    return mapped(m)

out = os.path.abspath(sys.argv[1])
MAP = sys.argv[2]
POOL = os.path.abspath(sys.argv[3])
for p in (out, POOL):
    if not inside(p, OUT_ROOT):
        sys.exit("refusing to write outside %s (got %s)" % (OUT_ROOT, p))
os.makedirs(POOL, exist_ok=True)
name = os.path.basename(out)
T0 = time.perf_counter()
R = {}   # everything for numbers.json
TIMES = {}


def lap(k):
    TIMES[k] = round(time.perf_counter() - T0 - sum(TIMES.values()), 2)


def read_glb(path):
    d = open(path, "rb").read()
    jl, = struct.unpack_from("<I", d, 12)
    j = json.loads(d[20:20 + jl])
    p = 20 + jl
    bl, = struct.unpack_from("<I", d, p)
    return j, d[p + 8:p + 8 + bl]


def view_bytes(j, binc, vi):
    v = j["bufferViews"][vi]
    return binc[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


def acc_array(j, binc, ai):
    a = j["accessors"][ai]
    v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    dt = {5126: "<f4", 5121: "u1", 5123: "<u2", 5125: "<u4"}[a["componentType"]]
    return np.frombuffer(binc, dt, a["count"] * n, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(a["count"], n)


def png_size(b):
    return struct.unpack(">II", b[16:24])


def vodka_texture_bytes(w, h):
    """Vodka's glb.rs mips(): RGBA8, levels halved (min 1) down to 1x1, every level kept."""
    t = 0
    while True:
        t += w * h * 4
        if w == 1 and h == 1:
            return t
        w, h = max(1, w // 2), max(1, h // 2)


def trs(nd):
    if "matrix" in nd:
        return np.array(nd["matrix"], float).reshape(4, 4).T
    M = np.eye(4)
    if "scale" in nd:
        M = np.diag(list(nd["scale"]) + [1.0]) @ M
    if "rotation" in nd:
        x, y, z, w = nd["rotation"]
        Rq = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                       [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                       [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        R4 = np.eye(4); R4[:3, :3] = Rq; M = R4 @ M
    if "translation" in nd:
        T4 = np.eye(4); T4[:3, 3] = nd["translation"]; M = T4 @ M
    return M


# ------------------------------------------------------------------ 1. textures -> the shared pool
props_j = json.load(open(os.path.join(out, "props.json")))
world_glb = os.path.join(out, name + ".glb")
sources = [("world", world_glb)] + [(m, os.path.normpath(os.path.join(out, r["glb"])))
                                    for m, r in sorted(props_j["models"].items()) if r.get("glb")]
uniq = {}           # sha1 -> info
img_refs = 0
glbs = {}
new_in_pool = 0
for label, path in sources:
    j, binc = read_glb(path)
    glbs[label] = (j, binc)
    for im in j.get("images", []):
        b = bytes(view_bytes(j, binc, im["bufferView"]))
        h = hashlib.sha1(b).hexdigest()
        img_refs += 1
        if h not in uniq:
            w, hh = png_size(b)
            fn = h + ".png"
            dst = os.path.join(POOL, fn)
            if not os.path.isfile(dst):
                tmp = dst + ".%d.tmp" % os.getpid()
                with open(tmp, "wb") as f:
                    f.write(b)
                try:
                    os.replace(tmp, dst); new_in_pool += 1
                except OSError:
                    os.remove(tmp)
            uniq[h] = {"file": "../_textures/" + fn, "name": im.get("name", "tex"), "w": w, "h": hh, "png_bytes": len(b),
                       "used_by": []}
        if label not in uniq[h]["used_by"]:
            uniq[h]["used_by"].append(label)
lap("textures_pool")

# ------------------------------------------------------------------ 2. one combined glb: map + props placed
b = gltf.Builder(); J = b.j
tex_of = {}   # sha1 -> texture index in the combined file
mat_of = {}   # (label, material index) -> combined material index
mesh_of = {}  # (label, mesh index) -> combined mesh index
pos_of = {}   # combined mesh index -> [positions per primitive] (for the exact bounds)
stats = {"draw_primitives_world": 0, "draw_primitives_props": 0, "triangles_world": 0, "triangles_props": 0,
         "vertices_world": 0, "vertices_props": 0, "prop_instances_placed": 0, "prop_instances_without_model": 0}
used_hash = set()


def copy_mesh(label, mi):
    if (label, mi) in mesh_of:
        return mesh_of[(label, mi)]
    j, binc = glbs[label]
    m = j["meshes"][mi]
    prims, tris, verts, P = [], 0, 0, []
    for p in m["primitives"]:
        at = {}
        for k in ("POSITION", "NORMAL", "TEXCOORD_0"):
            if k in p["attributes"]:
                a = acc_array(j, binc, p["attributes"][k]).astype(np.float32)
                at[k] = b.accessor(a, {1: "SCALAR", 2: "VEC2", 3: "VEC3"}[a.shape[1]], 34962, minmax=(k == "POSITION"))
                if k == "POSITION":
                    verts += len(a); P.append(a)
        idx = acc_array(j, binc, p["indices"]).ravel()
        tris += len(idx) // 3
        idx = idx.astype(np.uint16 if idx.max() < 65535 else np.uint32)
        pr = {"attributes": at, "indices": b.accessor(idx, "SCALAR", 34963)}
        if "material" in p:
            key = (label, p["material"])
            if key not in mat_of:
                gm = json.loads(json.dumps(j["materials"][p["material"]]))
                bt = gm.get("pbrMetallicRoughness", {}).get("baseColorTexture")
                if bt is not None:
                    src = j["textures"][bt["index"]]["source"]
                    im = j["images"][src]
                    by = bytes(view_bytes(j, binc, im["bufferView"]))
                    h = hashlib.sha1(by).hexdigest()
                    if h not in tex_of:
                        tex_of[h] = b.image(by, im.get("name", "tex"))
                    used_hash.add(h)
                    bt["index"] = tex_of[h]
                J["materials"].append(gm)
                mat_of[key] = len(J["materials"]) - 1
            pr["material"] = mat_of[key]
        prims.append(pr)
    J["meshes"].append({"name": m.get("name", label), "primitives": prims})
    k = len(J["meshes"]) - 1
    pos_of[k] = np.concatenate(P) if P else np.zeros((0, 3), np.float32)
    mesh_of[(label, mi)] = (k, len(prims), tris, verts)
    return mesh_of[(label, mi)]


lo_g, hi_g = np.full(3, np.inf), np.full(3, -np.inf)


def grow(P, M=None):
    global lo_g, hi_g
    if not len(P):
        return
    Q = P if M is None else P @ M[:3, :3].T + M[:3, 3]
    lo_g = np.minimum(lo_g, Q.min(0)); hi_g = np.maximum(hi_g, Q.max(0))


wj = glbs["world"][0]
lo_w, hi_w = None, None
for mi in range(len(wj["meshes"])):
    k, np_, t, v = copy_mesh("world", mi)
    J["nodes"].append({"name": wj["meshes"][mi]["name"], "mesh": k}); J["scenes"][0]["nodes"].append(len(J["nodes"]) - 1)
    stats["draw_primitives_world"] += np_; stats["triangles_world"] += t; stats["vertices_world"] += v
    grow(pos_of[k])
lo_w, hi_w = lo_g.copy(), hi_g.copy()
root_props = {"name": "props", "children": []}
J["nodes"].append(root_props); J["scenes"][0]["nodes"].append(len(J["nodes"]) - 1)
for inst in props_j["instances"]:
    r = props_j["models"].get(inst["look"])
    if not r or not r.get("glb"):
        stats["prop_instances_without_model"] += 1; continue
    j = glbs[inst["look"]][0]
    kids = []
    size = {"scale": [inst["scale"]] * 3} if inst.get("scale") else {}
    Mi = trs({"translation": inst["gltf_translation"], "rotation": inst["gltf_rotation_xyzw"], **size})
    for ni, nd in enumerate(j["nodes"]):
        if "mesh" not in nd:
            continue
        k, np_, t, v = copy_mesh(inst["look"], nd["mesh"])
        n = {"mesh": k}
        if "skin" not in nd and any(x in nd for x in ("translation", "rotation", "matrix", "scale")):
            n.update({x: nd[x] for x in ("translation", "rotation", "matrix", "scale") if x in nd})
        J["nodes"].append(n); kids.append(len(J["nodes"]) - 1)
        stats["draw_primitives_props"] += np_; stats["triangles_props"] += t; stats["vertices_props"] += v
        grow(pos_of[k], Mi @ trs(n))
    J["nodes"].append({"name": inst["model"].split("/")[-1][:-4], "translation": inst["gltf_translation"],
                       "rotation": inst["gltf_rotation_xyzw"], **size, "children": kids})
    root_props["children"].append(len(J["nodes"]) - 1)
    stats["prop_instances_placed"] += 1
full = os.path.join(out, name + "_full.glb")
stats["full_glb_mb"] = round(b.write(full) / 1e6, 1)
stats["materials_in_full_glb"] = len(J["materials"]); stats["textures_in_full_glb"] = len(J.get("images", []))
stats["distinct_meshes_in_full_glb"] = len(J["meshes"])
summ, probs = gltf.validate(full)
stats["full_glb_validator_problems"] = probs[:10]
# what Vodka (meshdraw/glb.rs) puts on the GPU: every placed primitive's vertices (32 B) and indices (u32), and each
# image a material uses once, RGBA8 with every mip
V = stats["vertices_world"] + stats["vertices_props"]; Tn = stats["triangles_world"] + stats["triangles_props"]
tex_b = sum(vodka_texture_bytes(uniq[h]["w"], uniq[h]["h"]) for h in used_hash)
stats["vodka_gpu"] = {"vertex_mb": round(V * 32 / 2**20, 1), "index_mb": round(Tn * 12 / 2**20, 1),
                      "texture_mb": round(tex_b / 2**20, 1), "total_mb": round((V * 32 + Tn * 12 + tex_b) / 2**20, 1),
                      "textures": len(used_hash), "draws_submeshes": stats["draw_primitives_world"] + stats["draw_primitives_props"],
                      "largest_texture": max(("%dx%d" % (uniq[h]["w"], uniq[h]["h"]) for h in used_hash),
                                             key=lambda s: int(s.split("x")[0]) * int(s.split("x")[1]), default=None)}
lim = {"file_bytes": 512 << 20, "vertices": 4_000_000, "indices": 12_000_000, "textures": 1024, "texture_side": 4096,
       "texture_bytes": 1 << 30}
stats["vodka_limits"] = {
    "file_ok": os.path.getsize(full) <= lim["file_bytes"], "vertices_ok": V <= lim["vertices"],
    "indices_ok": Tn * 3 <= lim["indices"], "textures_ok": len(used_hash) <= lim["textures"],
    "texture_side_ok": all(max(uniq[h]["w"], uniq[h]["h"]) <= lim["texture_side"] for h in used_hash),
    "texture_bytes_ok": sum(uniq[h]["w"] * uniq[h]["h"] * 4 * 4 // 3 + 4 for h in used_hash) <= lim["texture_bytes"]}
stats["vodka_limits"]["all_ok"] = all(stats["vodka_limits"].values())
# exact bounds of everything drawn (glTF metres) -> Source metres and GTA local metres (GTA = glTF (-x, z, y))
stats["bounds_gltf_m"] = [lo_g.round(2).tolist(), hi_g.round(2).tolist()]
stats["bounds_world_only_gltf_m"] = [lo_w.round(2).tolist(), hi_w.round(2).tolist()]
R["combined_glb"] = stats
tj = {"pool": "../_textures", "note": "sha1 of the PNG bytes; the same file is shared by every map that uses it",
      "textures": {h: dict(uniq[h], in_full_glb=h in used_hash) for h in sorted(uniq)}}
with open(os.path.join(out, "textures.json"), "w") as f:
    json.dump(tj, f, indent=1)
R["textures"] = {"images_in_all_glbs": img_refs, "unique_png": len(uniq), "used_in_full_glb": len(used_hash),
                 "new_in_pool": new_in_pool, "png_mb": round(sum(u["png_bytes"] for u in uniq.values()) / 1e6, 1)}
print("combined:", {k: v for k, v in stats.items() if k != "full_glb_validator_problems"}, flush=True)
lap("combine")
# hl2ws: let go of the combine stage (every source glb + the built file) before the walk grid: mimp1/mimp2 (1.3 M prop
# triangles) went over the 1 GB cap without this
glbs = {_k: (_v[0], None) for _k, _v in glbs.items()}   # the prop boxes below need only the JSON part
for _n in ("b", "J", "j", "binc", "pos_of", "mesh_of", "tex_of", "mat_of"):
    globals().pop(_n, None)
import gc; gc.collect()

# ------------------------------------------------------------------ 3/4. walk test on a voxel grid
bsp = BSP(bsp_bytes(MAP), name).load()
ents = bsp.entities()
keep = Keep(bsp, ents, lambda s: None)
lo_play, hi_play = keep.play_box
SKY = 0x4 | 0x2   # SURF_SKY | SURF_SKY2D
PLAYER_SOLID = col.PLAYER_SOLID
items = []        # (normals, d, points, owner id): everything solid, marked once the grid is chosen
brush_info = {}   # oid -> dict
ztop_cand = []    # tops of solid things that are not sky brushes: nothing to stand on above them
world_b = col.model_brushes(bsp, 0)
for bi in sorted(world_b):
    c = int(bsp.brushes[bi]["contents"])
    if not c & PLAYER_SOLID:
        continue
    n, d, bev = col.brush_planes(bsp, bi)
    rn, rd = n[~bev], d[~bev]
    P = col.polytope(rn, rd)
    if len(P) < 4 or keep.brush(P):
        continue
    sk = col.brush_side_kinds(bsp, bi)
    kind = col.classify(n, bev)
    brush_info[bi] = {"kind": kind, "P": P, "n": rn, "d": rd, "src": "world", "contents": col.contents_names(c),
                      "mats": sorted({m for m, fl in sk})}
    items.append((rn, rd, P, bi))
    if not any(fl & SKY for m, fl in sk):
        ztop_cand.append(P[:, 2].max())
door_ids = set()   # doors: shut for the strict walk, open for the loose one
SOLID_ENT = ("func_door", "func_door_rotating", "func_breakable", "func_button", "func_monitor", "func_wall", "func_movelinear")
ent_count = {}
for e in ents:
    m, cls = e.get("model", ""), e.get("classname", "")
    if not m.startswith("*") or not m[1:].isdigit():
        continue
    if not (cls in SOLID_ENT or (cls == "func_brush" and e.get("solidity", "0") != "1")):
        continue
    mi = int(m[1:])
    if not 0 < mi < len(bsp.models):
        continue
    org = np.array(floats(e.get("origin")))
    ang = floats(e.get("angles"))
    Rm = angle_matrix(*ang)
    if keep.entmodel(mi, org):
        continue
    for bi in col.model_brushes(bsp, mi):
        c = int(bsp.brushes[bi]["contents"])
        if not c & PLAYER_SOLID:
            continue
        n, d, bev = col.brush_planes(bsp, bi)
        rn, rd = n[~bev] @ Rm.T, d[~bev]
        rd = rd + rn @ org
        P = col.polytope(rn, rd)
        if len(P) < 4:
            continue
        oid = 100000 + bi
        brush_info[oid] = {"kind": col.classify(rn, np.zeros(len(rn), bool)), "P": P, "n": rn, "d": rd, "src": cls,
                           "contents": col.contents_names(c), "mats": []}
        items.append((rn, rd, P, oid)); ztop_cand.append(P[:, 2].max())
        ent_count[cls] = ent_count.get(cls, 0) + 1
        if cls in ("func_door", "func_door_rotating"):
            door_ids.add(oid)
disp_tris = {}
disp_pts = []
transpose = json.load(open(os.path.join(out, "summary.json")))["world"].get("disp_rows_along") == "corner0->corner3"
for di in range(len(bsp.dispinfo)):
    if keep.disp(di):
        continue
    g = disp_geometry(bsp, di, lambda s: None, transpose)
    if not g:
        continue
    pos, tri = g[0], g[3]
    disp_tris[300000 + di] = len(tri)
    A, B_, Cc = pos[tri[:, 0]], pos[tri[:, 1]], pos[tri[:, 2]]
    s_ = np.linspace(0, 1, 9)
    U, Vv = np.meshgrid(s_, s_); m_ = (U + Vv) <= 1; U, Vv = U[m_], Vv[m_]
    pts = (A[:, None] + (B_ - A)[:, None] * U[None, :, None] + (Cc - A)[:, None] * Vv[None, :, None]).reshape(-1, 3)
    disp_pts.append((pts, 300000 + di)); ztop_cand.append(pos[:, 2].max())
    brush_info[300000 + di] = {"kind": "displacement", "P": pos, "src": "displacement", "contents": [], "mats": []}
prop_boxes = 0
for pi, inst in enumerate(props_j["instances"]):
    if inst["kind"] == "static" and not inst.get("solid"):
        continue
    if inst["kind"] in ("prop_physics", "prop_physics_multiplayer", "prop_physics_override", "prop_ragdoll", "item_item_crate") or inst.get("thing") == "pickup":
        continue   # loose objects the player pushes
    if inst["model"].startswith("models/effects/"):
        continue   # light shafts and other effects: seen, not solid
    r = props_j["models"].get(inst["look"])
    if not r or not r.get("glb"):
        continue
    j = glbs[inst["look"]][0]
    mins = np.min([j["accessors"][p["attributes"]["POSITION"]]["min"] for m in j["meshes"] for p in m["primitives"]], 0)
    maxs = np.max([j["accessors"][p["attributes"]["POSITION"]]["max"] for m in j["meshes"] for p in m["primitives"]], 0)
    mins, maxs = mins * inst.get("scale", 1), maxs * inst.get("scale", 1)
    smin, smax = (C.T @ mins) / INCH, (C.T @ maxs) / INCH   # glTF -> Source local
    lo_, hi_ = np.minimum(smin, smax), np.maximum(smax, smin)
    if "props_foliage" in inst["model"]:   # trees: the trunk only
        lo_ = np.array([-12, -12, lo_[2]]); hi_ = np.array([12, 12, min(hi_[2], 128)])
    Rm = angle_matrix(*inst["angles_src"])
    o = np.asarray(inst["origin_src"], float)
    nl = np.array([[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]], float)
    dl = np.array([hi_[0], -lo_[0], hi_[1], -lo_[1], hi_[2], -lo_[2]])
    nw = nl @ Rm.T
    dw = dl + nw @ o
    corners = np.array([[x, y, z] for x in (lo_[0], hi_[0]) for y in (lo_[1], hi_[1]) for z in (lo_[2], hi_[2])]) @ Rm.T + o
    oid = 200000 + pi
    brush_info[oid] = {"kind": "prop", "P": corners, "src": inst["model"], "contents": [], "mats": []}
    if inst["kind"] == "prop_door_rotating":
        door_ids.add(oid)
    items.append((nw, dw, corners, oid)); prop_boxes += 1; ztop_cand.append(corners[:, 2].max())

# the grid: the playable areas' box, but its top cut to the highest solid thing that is not a sky brush (+ a player
# height): open sky above the highest roof holds nothing to stand on
g0 = lo_play - 64.0
g1 = hi_play + 64.0
ztop = (max(ztop_cand) if ztop_cand else g1[2]) + 96.0
z_cut = bool(ztop < g1[2])
g1[2] = min(g1[2], ztop)
LIMIT, LIMIT_BIG = 450_000_000, 450_000_000   # voxels; at 16x16x8 about 5.5 GB peak
if os.environ.get("HL2MAPS_LIMIT"):
    LIMIT = LIMIT_BIG = int(os.environ["HL2MAPS_LIMIT"])
for VX, lim_ in (([16.0, 16.0, 8.0], LIMIT), ([32.0, 32.0, 8.0], LIMIT_BIG), ([32.0, 32.0, 16.0], LIMIT_BIG),
                 ([64.0, 64.0, 16.0], LIMIT_BIG), ([128.0, 128.0, 32.0], LIMIT_BIG)):
    VX = np.array(VX)
    NX, NY, NZ = [int(np.ceil((g1[i] - g0[i]) / VX[i])) for i in range(3)]
    if NX * NY * NZ <= lim_:
        break
FP = max(1, int(round(32.0 / VX[0])))          # player footprint: 32 units wide
H = int(np.ceil(72.0 / VX[2]))                 # 72 units tall
STEP = max(1, int(round(16.0 / VX[2])))        # steps up to 16 units (HL2: 18)
solid = np.zeros((NX, NY, NZ), bool)
owner = np.full((NX, NY, NZ), -1, np.int32)
cx = g0[0] + (np.arange(NX) + 0.5) * VX[0]; cy = g0[1] + (np.arange(NY) + 0.5) * VX[1]; cz = g0[2] + (np.arange(NZ) + 0.5) * VX[2]
print("grid", NX, NY, NZ, "=", NX * NY * NZ, "voxels of", VX.tolist(), "units; footprint", FP, "H", H, "step", STEP,
      "top cut" if z_cut else "", flush=True)


def mark_planes(n, d, P, oid):
    """Conservative: a voxel is solid when its box reaches inside every plane (minus a hair, so touching is not inside)."""
    if len(P) < 4:
        return 0
    lo, hi = P.min(0), P.max(0)
    i0 = np.clip(np.floor((lo - g0) / VX).astype(int), 0, [NX, NY, NZ]); i1 = np.clip(np.ceil((hi - g0) / VX).astype(int), 0, [NX, NY, NZ])
    if (i1 <= i0).any():
        return 0
    X = cx[i0[0]:i1[0]].astype(np.float32)[:, None, None]; Y = cy[i0[1]:i1[1]].astype(np.float32)[None, :, None]
    Z = cz[i0[2]:i1[2]].astype(np.float32)[None, None, :]
    ok = np.ones((len(X), Y.shape[1], Z.shape[2]), bool)
    for k in range(len(n)):
        r = 0.5 * (abs(n[k, 0]) * VX[0] + abs(n[k, 1]) * VX[1] + abs(n[k, 2]) * VX[2]) - 0.01
        ok &= (X * n[k, 0] + Y * n[k, 1] + Z * n[k, 2] - d[k]) < r
    sl = (slice(i0[0], i1[0]), slice(i0[1], i1[1]), slice(i0[2], i1[2]))
    solid[sl] |= ok
    owner[sl][ok] = oid
    if oid in door_ids:
        door_vox.append(np.argwhere(ok) + i0)
    return int(ok.sum())


door_vox = []
for n_, d_, P_, oid in items:
    mark_planes(n_, d_, P_, oid)
for pts, oid in disp_pts:
    for dz in (0, -8, -16):
        q = pts + [0, 0, dz]
        ii = np.floor((q - g0) / VX).astype(int)
        okk = ((ii >= 0) & (ii < [NX, NY, NZ])).all(1); ii = ii[okk]
        solid[ii[:, 0], ii[:, 1], ii[:, 2]] = True
        owner[ii[:, 0], ii[:, 1], ii[:, 2]] = oid
del items, disp_pts
R["walk_grid"] = {"voxel_units": VX.tolist(), "dims": [NX, NY, NZ], "origin_src": g0.tolist(), "solid_voxels": int(solid.sum()),
                  "top_cut_to_highest_non_sky_solid_src": float(g1[2]) if z_cut else None,
                  "player_footprint_cells": FP, "player_height_cells": H, "step_cells": STEP,
                  "exact_like_trainstation_02": bool(VX[0] == 16 and VX[2] == 8),
                  "world_brushes_marked": sum(1 for k in brush_info if k < 100000),
                  "entity_brushes_marked": ent_count, "prop_boxes_marked": prop_boxes, "displacements": len(disp_tris)}
print("walk grid:", R["walk_grid"], "%.1fs" % (time.perf_counter() - T0), flush=True)
lap("grid")

csd = np.int16 if NZ < 32000 else np.int32


def prep():
    """Column sums and support for the current solid grid."""
    global cs, cs2, support, occ
    cs = np.concatenate([np.zeros((NX, NY, 1), csd), np.cumsum(solid, 2, dtype=csd)], 2)
    s2 = solid.copy()
    for ax in range(FP):
        for ay in range(FP):
            if ax or ay:
                s2[:NX - ax, :NY - ay] |= solid[ax:, ay:]
    cs2 = np.concatenate([np.zeros((NX, NY, 1), csd), np.cumsum(s2, 2, dtype=csd)], 2)
    support = np.zeros_like(solid)
    support[:, :, 1:] = s2[:, :, :-1]
    occ = solid.any(2)


cs = np.concatenate([np.zeros((NX, NY, 1), csd), np.cumsum(solid, 2, dtype=csd)], 2)
solid2 = solid.copy()   # solid anywhere under the FPxFP footprint
for ax in range(FP):
    for ay in range(FP):
        if ax or ay:
            solid2[:NX - ax, :NY - ay] |= solid[ax:, ay:]
cs2 = np.concatenate([np.zeros((NX, NY, 1), csd), np.cumsum(solid2, 2, dtype=csd)], 2)
support = np.zeros_like(solid)
support[:, :, 1:] = solid2[:, :, :-1]
del solid2


def standable(Hc):
    """Cells with support under the footprint and Hc voxels free over all of it -> {(x, y): [z...]}"""
    free2 = np.zeros_like(solid)
    if NZ >= Hc:
        free2[:, :, :NZ - Hc + 1] = (cs2[:, :, Hc:] - cs2[:, :, :NZ - Hc + 1]) == 0
    S_ = free2 & support
    del free2
    cz_ = {}
    xs, ys, zs_ = np.nonzero(S_)
    for x, y, z in zip(xs.tolist(), ys.tolist(), zs_.tolist()):
        cz_.setdefault((x, y), []).append(z)
    return cz_


def free(x, y, a, b_):   # voxels a..b_ in column (x,y) all empty (centre column)
    if a > b_:
        return True
    a = max(a, 0); b_ = min(b_, NZ - 1)
    return int(cs[x, y, b_ + 1]) - int(cs[x, y, a]) == 0


def start_cell(o, col_z):
    ix, iy = int((o[0] - g0[0]) // VX[0]), int((o[1] - g0[1]) // VX[1]); iz = int((o[2] + 4 - g0[2]) // VX[2])
    best = None
    rr = max(1, int(48 // VX[0]))
    for dx in range(-rr, rr + 1):
        for dy in range(-rr, rr + 1):
            for z in col_z.get((ix + dx, iy + dy), []):
                dd = abs(z - iz) * VX[2] + (abs(dx) + abs(dy)) * VX[0]
                if z <= iz + int(np.ceil(24 / VX[2])) and z >= iz - int(np.ceil(96 / VX[2])) and (best is None or dd < best[0]):
                    best = (dd, (ix + dx, iy + dy, z))
    return best[1] if best else None


seeds = find_starts(ents) + \
        [e for e in ents if e.get("classname") == "info_landmark"]
cell_m2 = VX[0] * VX[1] * INCH * INCH
# thresholds in area, so a coarser grid keeps the same meaning (16 cells of 16x16 units; 24 faces of 16x8 units)
MAIN_FLOOR = max(1, int(round(16 * 256 / (VX[0] * VX[1]))))
MAIN_WALL = max(1, int(round(24 * 128 / (VX[0] * VX[2]))))
ring = [(-1, j) for j in range(FP)] + [(FP, j) for j in range(FP)] + [(j, -1) for j in range(FP)] + [(j, FP) for j in range(FP)]
foot = [(ax, ay) for ax in range(FP) for ay in range(FP)]


def hull_tris(o, known={}):   # asked for six times: the same brushes in every level and walk
    if o not in known:
        known[o] = hull_tris_(o)
    return known[o]


def hull_tris_(o):
    bi = brush_info[o]
    if bi["kind"] == "displacement":
        return disp_tris[o]
    if bi["kind"] == "prop":
        return 12
    return len(col.hull_faces(bi["P"], bi["n"], bi["d"]))


def merge_boxes(boxes):
    """Greedy: join two axis boxes when they match on two axes and touch/overlap on the third. Repeat until stable."""
    bx = [tuple(np.round(b_, 2).ravel()) for b_ in boxes]
    changed = True
    while changed:
        changed = False
        for ax in range(3):
            o1, o2 = [a for a in range(3) if a != ax]
            bx.sort(key=lambda t: (t[o1], t[o1 + 3], t[o2], t[o2 + 3], t[ax]))
            outl = []
            for t in bx:
                if outl:
                    p = outl[-1]
                    if (p[o1], p[o1 + 3], p[o2], p[o2 + 3]) == (t[o1], t[o1 + 3], t[o2], t[o2 + 3]) and t[ax] <= p[ax + 3] + 0.01:
                        q = list(p); q[ax + 3] = max(p[ax + 3], t[ax + 3]); outl[-1] = tuple(q); changed = True
                        continue
                outl.append(t)
            bx = outl
    return bx


def level(sel, tris_too=True):
    sel = sorted(sel)
    k = {"brushes": 0, "displacements": 0, "prop_boxes": 0, "box": 0, "turned_box": 0, "convex": 0}
    tris = 0
    axis = []
    for o in sel:
        bi = brush_info[o]
        if bi["kind"] == "displacement":
            k["displacements"] += 1
        elif bi["kind"] == "prop":
            k["prop_boxes"] += 1
        else:
            k["brushes"] += 1; k[bi["kind"]] += 1
        if tris_too:
            tris += hull_tris(o)
        if bi["kind"] == "box":
            axis.append([bi["P"].min(0), bi["P"].max(0)])
    merged = len(merge_boxes(axis)) if axis else 0
    k["boxes_needed_raw"] = k["box"] + k["turned_box"] + k["convex"] + k["prop_boxes"]
    k["axis_boxes_after_merge"] = merged
    k["boxes_needed_merged"] = merged + k["turned_box"] + k["convex"] + k["prop_boxes"]
    k["triangles_exact"] = tris if tris_too else None
    k["of_which_displacement_triangles"] = sum(disp_tris[o] for o in sel if o in disp_tris)
    k["invisible_clip_brushes"] = sum(1 for o in sel if "PLAYERCLIP" in brush_info[o]["contents"] and "SOLID" not in brush_info[o]["contents"])
    return k


def describe(o, floor_cells, wall_faces):
    bi = brush_info[o]
    P = bi["P"]; lo_, hi_ = P.min(0), P.max(0)
    return {"id": (o if o < 100000 else ("ent_brush_%d" % (o - 100000) if o < 200000 else ("prop_%d" % (o - 200000) if o < 300000 else "disp_%d" % (o - 300000)))),
            "from": bi["src"], "kind": bi["kind"], "contents": bi["contents"], "materials": bi["mats"][:4],
            "min_m": [round(float(x) * INCH, 2) for x in lo_], "max_m": [round(float(x) * INCH, 2) for x in hi_],
            "top_m": round(float(hi_[2]) * INCH, 2), "floor_cells": floor_cells.get(o, 0), "wall_faces": wall_faces.get(o, 0)}


def pictures(RC, sets, suffix):
    main_floors, steps, main_walls, walls = sets
    sc_ = 2 if max(NX, NY) <= 1500 else 1
    img = np.zeros((NY, NX, 3), np.uint8) + 25
    hz = np.full((NX, NY), -1)
    np.maximum.at(hz, (RC[:, 0], RC[:, 1]), RC[:, 2])
    img[occ.T] = (70, 70, 70)
    m_ = hz >= 0
    zn = (hz - RC[:, 2].min()) / max(1, RC[:, 2].max() - RC[:, 2].min())
    colr = np.stack([60 + 195 * zn, 200 - 80 * zn, 255 - 200 * zn], -1).clip(0, 255).astype(np.uint8)
    img[m_.T] = colr.transpose(1, 0, 2)[m_.T]
    kind_img = np.zeros((NY, NX, 3), np.uint8) + 25
    kind_img[occ.T] = (60, 60, 60)
    ow_top = np.full((NX, NY), -1)
    zz = np.maximum(RC[:, 2] - 1, 0)
    ow_top[RC[:, 0], RC[:, 1]] = owner[RC[:, 0], RC[:, 1], zz]
    for o_set, colour in ((walls - main_walls, (230, 140, 40)), (main_walls, (220, 40, 40))):
        if o_set:
            hit = np.isin(owner, np.array(sorted(o_set))).any(2)
            kind_img[hit.T] = colour
    kind_img[(np.isin(ow_top, sorted(main_floors))).T] = (60, 190, 80)
    kind_img[(np.isin(ow_top, sorted(steps))).T] = (240, 220, 60)
    for e in seeds:
        o = Keep._org(e); ix, iy = int((o[0] - g0[0]) // VX[0]), int((o[1] - g0[1]) // VX[1])
        for im_ in (img, kind_img):
            im_[max(0, iy - 3):max(0, iy + 4), max(0, ix - 3):max(0, ix + 4)] = (255, 255, 255)
    for im_, fn in ((img, "walk_topdown%s.png" % suffix), (kind_img, "walk_floors_walls%s.png" % suffix)):
        big = np.repeat(np.repeat(im_[::-1], sc_, 0), sc_, 1)     # north (+y) up
        with open(os.path.join(out, fn), "wb") as f:
            f.write(png_bytes(np.ascontiguousarray(big)))


occ = solid.any(2)


def do_walk(tag, body_u, climb_u, doors="shut"):
    """Walk from the player start and every landmark: body_u units tall, up steps of climb_u units, any drop."""
    Hc = int(np.ceil(body_u / VX[2])); STEPc = max(1, int(round(climb_u / VX[2])))
    col_z = standable(Hc)
    reach = {}
    seed_report = []
    for si, e in enumerate(seeds):
        s0 = start_cell(Keep._org(e), col_z)
        seed_report.append({"classname": e["classname"], "targetname": e.get("targetname"), "found_floor": s0 is not None})
        if s0 is None or s0 in reach:
            continue
        reach[s0] = si
        todo = [s0]
        while todo:
            x, y, z = todo.pop()
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx_, ny_ = x + dx, y + dy
                zs = col_z.get((nx_, ny_))
                if not zs:
                    continue
                best = None
                for z2 in zs:
                    if z2 > z + STEPc:
                        continue
                    if z2 >= z:
                        if not free(x, y, z + Hc, z2 + Hc - 1):
                            continue
                    else:
                        if not free(nx_, ny_, z2, z + Hc - 1):
                            continue
                    if best is None or z2 > best:
                        best = z2
                if best is not None and (nx_, ny_, best) not in reach:
                    reach[(nx_, ny_, best)] = si; todo.append((nx_, ny_, best))
    del col_z
    walk = {"rule": "body %d units tall, climbs %d units, any drop, doors %s" % (body_u, climb_u, doors),
            "body_cells": Hc, "climb_cells": STEPc, "seeds": seed_report, "reachable_cells": len(reach)}
    RC = np.array(list(reach.keys()), int).reshape(-1, 3)
    if len(RC):
        cols = {(x, y) for x, y, z in RC.tolist()}
        lo_r = g0 + RC.min(0) * VX; hi_r = g0 + (RC.max(0) + 1) * VX
        hi_r[2] = g0[2] + RC[:, 2].max() * VX[2]; lo_r[2] = g0[2] + RC[:, 2].min() * VX[2]
        walk.update({"reachable_columns": len(cols),
                     "floor_area_m2_top_view": round(len(cols) * cell_m2, 0),
                     "floor_area_m2_all_levels": round(len(RC) * cell_m2, 0),
                     "bounds_src_units": [lo_r.tolist(), hi_r.tolist()],
                     "bounds_m": {"x": round((hi_r[0] - lo_r[0]) * INCH, 1), "y": round((hi_r[1] - lo_r[1]) * INCH, 1),
                                  "floor_height_range": round((hi_r[2] - lo_r[2]) * INCH, 1)},
                     "per_seed_cells": {str(i): n for i, n in sorted({v: sum(1 for w in reach.values() if w == v) for v in set(reach.values())}.items())}})
    print(tag, {k: v for k, v in walk.items() if k != "seeds"}, flush=True)
    floor_cells, wall_faces = {}, {}
    for x, y, z in RC.tolist():
        seen = set()
        for ax, ay in foot:
            if x + ax < NX and y + ay < NY and z > 0 and solid[x + ax, y + ay, z - 1]:
                o = int(owner[x + ax, y + ay, z - 1])
                if o >= 0 and o not in seen:
                    seen.add(o); floor_cells[o] = floor_cells.get(o, 0) + 1
        for ax, ay in ring:
            X_, Y_ = x + ax, y + ay
            if 0 <= X_ < NX and 0 <= Y_ < NY:
                col_ = solid[X_, Y_, z:min(z + Hc, NZ)]
                if col_.any():
                    for o in owner[X_, Y_, z:min(z + Hc, NZ)][col_].tolist():
                        if o >= 0:
                            wall_faces[o] = wall_faces.get(o, 0) + 1
    floors = set(floor_cells)
    main_floors = {o for o in floors if floor_cells[o] >= MAIN_FLOOR}
    steps = floors - main_floors
    walls = set(wall_faces) - floors
    main_walls = {o for o in walls if wall_faces[o] >= MAIN_WALL}
    levels = {"coarse": level(main_floors), "medium": level(floors | main_walls), "full": level(floors | walls)}
    parts = {"main_floors": len(main_floors), "steps_small_floors": len(steps), "main_walls": len(main_walls),
             "small_walls": len(walls - main_walls), "thresholds": {"main_floor_cells": MAIN_FLOOR, "main_wall_faces": MAIN_WALL}}
    for k_, v in levels.items():
        print(" ", tag, k_, v, flush=True)
    lists = {"main_floors": sorted((describe(o, floor_cells, wall_faces) for o in main_floors), key=lambda r: -r["floor_cells"]),
             "steps_small_floors": sorted((describe(o, floor_cells, wall_faces) for o in steps), key=lambda r: -r["floor_cells"]),
             "main_walls": sorted((describe(o, floor_cells, wall_faces) for o in main_walls), key=lambda r: -r["wall_faces"]),
             "small_walls": sorted((describe(o, floor_cells, wall_faces) for o in walls - main_walls), key=lambda r: -r["wall_faces"])}
    if len(RC) and os.environ.get("RYKERS_WALK_PICTURES") == "1":   # only for looking at by hand: nothing reads them
        pictures(RC, (main_floors, steps, main_walls, walls), "" if tag == "walk" else "_" + tag.split("_", 1)[1])
    return walk, levels, parts, lists


# strict (like d1_trainstation_02): standing 72 units, steps of 16; and a looser one closer to what a GTA player can do:
# crouched 36 units (vents), climbs 48 units (HL2 crouch-jump is about 56)
R["walk"], R["collision_levels"], R["collision_parts"], L1 = do_walk("walk", 72.0, 16.0)
lap("walk")
# the loose walk with every door open (func_door, func_door_rotating, prop_door_rotating left out of the grid)
del cs, cs2, support
if door_vox:
    dv = np.concatenate(door_vox)
    solid[dv[:, 0], dv[:, 1], dv[:, 2]] = False
    owner[dv[:, 0], dv[:, 1], dv[:, 2]] = -1
prep()
R["walk_jump"], R["collision_levels_jump"], R["collision_parts_jump"], L2 = do_walk("walk_jump", 36.0, 48.0, "open (%d door pieces)" % len(door_ids))
lap("walk_jump")
allmap = {o for o in brush_info if o < 100000 or o >= 300000}
R["collision_levels"]["whole_map_reference"] = level(allmap, tris_too=len(allmap) < 30000)
lap("collision_levels")
with open(os.path.join(out, "walk_floors_walls.json"), "w") as f:
    json.dump({"walk": L1, "walk_jump": L2,
               "note": "Source axes in metres (x, y, z up; 1 unit = 1 inch = 0.0254 m). min/max = the brush's bounds. "
                       "floor_cells: grid cells the walk stood on it; wall_faces: cell faces the walking body touched "
                       "(cell size in numbers.json walk_grid)."}, f, indent=1)
R["seconds"] = round(time.perf_counter() - T0, 1)
R["timings_s"] = TIMES
R["nosky"] = {"play_areas": sorted(keep.play_areas), "dropped_areas": {str(a): w for a, w in keep.drop_areas.items()},
              "fallback": keep.fallback}
with open(os.path.join(out, "numbers.json"), "w") as f:
    json.dump(R, f, indent=1, default=lambda x: x.tolist() if hasattr(x, "tolist") else str(x))
print("done %.1fs" % R["seconds"])
