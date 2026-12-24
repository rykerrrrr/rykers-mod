"""hl2ws copy of hl2fix's fix_all.py, for HL2 Workshop maps:
  python -I fix_ws.py <Workshop id> <map> [--again]
  in = out\\workshop\\220\\<id>\\<map> (pass 1: map + props, finish_ws), build = out\\workshop\\220\\<id>\\_build\\<map> (pass 2: the
  hl2fix rules), out = the same out\\workshop\\220\\<id>\\<map> folder. VMTs are read with the Workshop search order (PAK lump, the
  item's VPK, HL2, Episode One, Episode Two). The design placement comes from ws_place.json (ws.py). <map>_full_v2.glb is
  always written (also when nothing changed), so every Workshop map has the same draw file name.
Original text:
hl2fix: the Lost Coast fix for every converted HL2 map. New files only, in a new folder:
  python -I fix_all.py <map>          (hl2maps' map: in = out\\hl2\\<map>, out = out\\fixed\\hl2\\<map>)
  python -I fix_all.py d1_trainstation_02@old   (in = out\\d1_trainstation_02, out = out\\fixed\\d1_trainstation_02)
In: the patched converter's map glb (out\\fixed\\_build[_old]\\<map>: water rule, $additive faces and rendermode-10 brush
entities left out; <map>_effects_world.glb = the $additive faces), the all-maps job's props.json + prop glbs (read only),
the props' VMTs (read from HL2: $additive), _ents.json (rendermode of entity props).
Out: <map>_v2.glb (map only), <map>_full_v2.glb (map + props, no additive effects), <map>_effects.glb + effects.json (only if
there are effects), water.json (every water body: left out / kept, areas, placement), fix.json (numbers before/after).
Maps where nothing changes get only water.json + fix.json ("unchanged": use the old files).
Writes only inside the mounter's mount\\out (hl2mount's guard); refuses to overwrite unless --again."""
import sys, os, json, struct, hashlib, shutil, re, ctypes, time, glob
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, here)   # hl2ws: our hl2mount copy and bspmount_ws
import numpy as np
from hl2mount import gltf, vmt
from hl2mount.convert import OUT_ROOT, inside
from bspmount_ws import render
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, default_games, find_map
from hl2mount.vpk import workshop_vpks
ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)   # below normal
T0 = time.perf_counter()
INCH = 0.0254
AG = os.path.dirname(here)
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
HL2MAPS = os.path.join(os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2", "hl2", "maps")
ITEM, arg = sys.argv[1], sys.argv[2]
import epgames
assert epgames.valid(ITEM), "first argument: an autopipe key (epgames.py)"
name = arg
OLD = False
src = os.path.join(OUT, ITEM, name)
build = os.path.join(OUT, ITEM, "_build", name)
dst = src
os.makedirs(dst, exist_ok=True)
F = {k: os.path.join(dst, v) for k, v in {"map_v2": name + "_v2.glb", "full_v2": name + "_full_v2.glb", "fx": name + "_effects.glb",
                                           "fxj": "effects.json", "water": "water.json", "fix": "fix.json"}.items()}
for p in F.values():
    if not inside(p, OUT_ROOT):
        sys.exit("refusing to write outside %s (got %s)" % (OUT_ROOT, p))
    if os.path.exists(p) and "--again" not in sys.argv:
        sys.exit("refusing to overwrite %s (new names only; --again replaces this script's own files)" % p)
log_lines = []


def log(s):
    log_lines.append(s); print(s, flush=True)


def read_glb(path):
    d = open(path, "rb").read()
    jl, = struct.unpack_from("<I", d, 12)
    j = json.loads(d[20:20 + jl]); p = 20 + jl
    bl, = struct.unpack_from("<I", d, p)
    return j, memoryview(d)[p + 8:p + 8 + bl]   # hl2ws: no copy (mimp1, 150 MB, went over the 1 GB cap)


def view_bytes(j, binc, vi):
    v = j["bufferViews"][vi]
    return binc[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


def acc_array(j, binc, ai):
    a = j["accessors"][ai]; v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    dt = {5126: "<f4", 5121: "u1", 5123: "<u2", 5125: "<u4"}[a["componentType"]]
    return np.frombuffer(binc, dt, a["count"] * n, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(a["count"], n)


# ---------------------------------------------------------------- 1. what the converter left out
bsum = json.load(open(os.path.join(build, "summary.json")))
w = bsum["world"]
W = w.get("water") or {}
props_j = json.load(open(os.path.join(src, "props.json")))
osum = json.load(open(os.path.join(src, "summary.json")))
ov = osum.get("overview", {})

# ---------------------------------------------------------------- 2. prop materials with $additive (read the VMTs from HL2)
bspdata, _where = find_map(name, epgames.game_dirs(ITEM))
fs = FileSystem(lambda s: None)
fs.add_zip(BSP(bspdata, name).load().pak(), "pak")
for g in epgames.game_dirs(ITEM):
    fs.add_game(g)
additive, vmt_cache = {}, {}
for m, r in props_j["models"].items():
    if not r.get("glb"):
        continue
    lg = os.path.normpath(os.path.join(src, r["glb"]))[:-4] + ".log"
    if not os.path.isfile(lg):
        continue
    for ln in open(lg, encoding="utf-8", errors="replace"):
        mm = re.match(r"\s+material (\S+): (\S+\.vmt)", ln)
        if not mm:
            continue
        path = mm.group(2).lower()
        if path not in vmt_cache:
            v = vmt.load(fs, path, lambda s: None)
            vmt_cache[path] = (v.shader, {k: v.keys[k] for k in ("$additive", "$nocull", "$translucent", "$basetexture") if k in v.keys}) if v else None
        got = vmt_cache[path]
        if got and got[1].get("$additive", "0") not in ("0", ""):
            additive[(m, mm.group(1))] = dict(vmt=path, shader=got[0], keys=got[1])
log("additive prop materials: %s" % sorted("%s | %s" % k for k in additive))

# entity props with rendermode 10 (never drawn in the game)
ents = json.load(open(os.path.join(src, "_ents.json"))) if os.path.isfile(os.path.join(src, "_ents.json")) else \
    BSP(bspdata, name).load().entities()
rm10 = set()
for e in ents:
    if e.get("rendermode", "0").strip() == "10" and e.get("model", "").lower().endswith(".mdl"):
        o = tuple(round(float(x)) for x in e.get("origin", "0 0 0").split()[:3])
        rm10.add((e["model"].lower().replace("\\", "/"), o))


def inst_rm10(inst):
    if inst["kind"] == "static":
        return False
    return (inst["model"].lower(), tuple(round(float(x)) for x in inst["origin_src"])) in rm10


# ---------------------------------------------------------------- 3. combine (as finish_map.py section 2), two builders
class Out:
    def __init__(self):
        self.b = gltf.Builder(); self.J = self.b.j
        self.tex_of, self.mat_of, self.mesh_of = {}, {}, {}
        self.st = {"draws": 0, "triangles": 0, "vertices": 0, "nodes_placed": 0}


glbs = {"world": read_glb(os.path.join(build, name + ".glb"))}
fxw = os.path.join(build, name + "_effects_world.glb")
if os.path.isfile(fxw):
    glbs["fx_world"] = read_glb(fxw)
for m, r in props_j["models"].items():
    if r.get("glb"):
        glbs[m] = read_glb(os.path.normpath(os.path.join(src, r["glb"])))


def copy_mesh(o, label, mi, want, lk=None):
    """lk: how see-through and in which colour this one thing is (render.py): materials of its own"""
    lk = lk and (lk[0], tuple(lk[1])); key = (label, mi, lk)
    if key in o.mesh_of:
        return o.mesh_of[key]
    j, binc = glbs[label]
    m = j["meshes"][mi]
    prims, tris, verts = [], 0, 0
    for p in m["primitives"]:
        mname = j["materials"][p["material"]]["name"] if "material" in p else ""
        if not want(mname):
            continue
        at = {}
        for k in ("POSITION", "NORMAL", "TEXCOORD_0"):
            if k in p["attributes"]:
                a = acc_array(j, binc, p["attributes"][k]).astype(np.float32)
                at[k] = o.b.accessor(a, {1: "SCALAR", 2: "VEC2", 3: "VEC3"}[a.shape[1]], 34962, minmax=(k == "POSITION"))
                if k == "POSITION":
                    verts += len(a)
        idx = acc_array(j, binc, p["indices"]).ravel()
        tris += len(idx) // 3
        idx = idx.astype(np.uint16 if idx.max() < 65535 else np.uint32)
        pr = {"attributes": at, "indices": o.b.accessor(idx, "SCALAR", 34963)}
        if "material" in p:
            mk = (label, p["material"], lk)
            if mk not in o.mat_of:
                gm = json.loads(json.dumps(j["materials"][p["material"]]))
                bt = gm.get("pbrMetallicRoughness", {}).get("baseColorTexture")
                if bt is not None:
                    im = j["images"][j["textures"][bt["index"]]["source"]]
                    by = bytes(view_bytes(j, binc, im["bufferView"]))
                    h = hashlib.sha1(by).hexdigest()
                    if h not in o.tex_of:
                        o.tex_of[h] = o.b.image(by, im.get("name", "tex"))
                    bt["index"] = o.tex_of[h]
                fx = additive.get((label, gm.get("name")))
                if fx:   # the effects file: say how it must be drawn (glTF has no additive mode; Vodka ignores extras)
                    gm["doubleSided"] = fx["keys"].get("$nocull", "0") not in ("0", "")
                    gm.pop("alphaMode", None); gm.pop("alphaCutoff", None)
                    gm["extras"] = {"blend": "additive", "unlit": fx["shader"] == "unlitgeneric", "source_vmt": fx["vmt"],
                                    "source_shader": fx["shader"], "source_keys": fx["keys"]}
                if lk:
                    render.apply(gm, lk)
                o.J["materials"].append(gm)
                o.mat_of[mk] = len(o.J["materials"]) - 1
            pr["material"] = o.mat_of[mk]
        prims.append(pr)
    if not prims:
        o.mesh_of[key] = None
        return None
    o.J["meshes"].append({"name": m.get("name", label), "primitives": prims})
    o.mesh_of[key] = (len(o.J["meshes"]) - 1, len(prims), tris, verts)
    return o.mesh_of[key]


def add_world(o, label, root_name):
    wj = glbs[label][0]
    for mi in range(len(wj["meshes"])):
        r = copy_mesh(o, label, mi, lambda n: True)
        o.J["nodes"].append({"name": wj["meshes"][mi]["name"], "mesh": r[0]}); o.J["scenes"][0]["nodes"].append(len(o.J["nodes"]) - 1)
        o.st["draws"] += r[1]; o.st["triangles"] += r[2]; o.st["vertices"] += r[3]


full, fx = Out(), Out()
add_world(full, "world", "world")
if "fx_world" in glbs:
    add_world(fx, "fx_world", "effects_world")
roots = {}
for o in (full, fx):
    o.J["nodes"].append({"name": "props" if o is full else "effects_props", "children": []}); o.J["scenes"][0]["nodes"].append(len(o.J["nodes"]) - 1)
    roots[id(o)] = o.J["nodes"][-1]
fx_list, rm10_list, gone_list, placed = [], [], [], 0
for inst in props_j["instances"]:
    r = props_j["models"].get(inst["look"])
    if not r or not r.get("glb"):
        continue
    if inst_rm10(inst):
        rm10_list.append({"model": inst["model"], "kind": inst["kind"], "origin_src": inst["origin_src"]}); continue
    if inst.get("render") == "gone":   # see-through all the way: solid, not drawn
        gone_list.append({"model": inst["model"], "kind": inst["kind"], "origin_src": inst["origin_src"]}); continue
    for o, lk, skin in [(full, inst["look"], None), (fx, inst["look"], None)] + [(full, l, s) for s, l in inst.get("skin_looks", {}).items()
                                                                               if l != inst["look"] and l in glbs]:
        j = glbs[lk][0]
        is_fx = o is fx
        want = (lambda n, m=lk: (m, n) in additive) if is_fx else (lambda n, m=lk: (m, n) not in additive)
        kids = []
        for nd in j["nodes"]:
            if "mesh" not in nd:
                continue
            res = copy_mesh(o, lk, nd["mesh"], want, inst.get("render"))
            if res is None:
                continue
            n = {"mesh": res[0]}
            if "skin" not in nd and any(x in nd for x in ("translation", "rotation", "matrix", "scale")):
                n.update({x: nd[x] for x in ("translation", "rotation", "matrix", "scale") if x in nd})
            o.J["nodes"].append(n); kids.append(len(o.J["nodes"]) - 1)
            o.st["draws"] += res[1]; o.st["triangles"] += res[2]; o.st["vertices"] += res[3]
        if kids:
            o.J["nodes"].append({"name": inst["model"].split("/")[-1][:-4], "translation": inst["gltf_translation"],
                                 "rotation": inst["gltf_rotation_xyzw"], **({"scale": [inst["scale"]] * 3} if inst.get("scale") else {}), "children": kids})
            if not is_fx and inst.get("part"):   # its own node, no transform of its own (LIVING-MAPS 2.1); other skins: glbparts.py hides them
                o.J["nodes"].append({"name": "part:%d" % inst["part"] if skin is None else "variant:%d:%s" % (inst["part"], skin),
                                     "children": [len(o.J["nodes"]) - 1]})
                o.J["scenes"][0]["nodes"].append(len(o.J["nodes"]) - 1)
            else:
                roots[id(o)]["children"].append(len(o.J["nodes"]) - 1)
            o.st["nodes_placed"] += 1
            if is_fx:
                fx_list.append(inst)

water_left = W.get("all_area_left_out_m2", 0) or 0
changed = bool(w.get("additive_faces_left_out") or w.get("brush_entities_not_rendered") or water_left or fx_list or rm10_list or gone_list or w.get("brush_entities_gone") or w.get("brush_entities_with_a_look"))


# ---------------------------------------------------------------- 4. numbers (gpu_mb.py's count, as glb.rs uploads)
def numbers(path):
    j, b = read_glb(path)
    tex, side = 0, 0
    for im in j.get("images", []):
        v = j["bufferViews"][im["bufferView"]]; o = v.get("byteOffset", 0)
        wd, h = struct.unpack(">II", b[o + 16:o + 24]); side = max(side, wd, h)
        while True:
            tex += wd * h * 4
            if wd == 1 and h == 1:
                break
            wd, h = max(1, wd // 2), max(1, h // 2)
    verts = idx = draws = 0
    lo, hi = np.full(3, np.inf), np.full(3, -np.inf)

    def trs(n):
        M = np.eye(4)
        if "matrix" in n:
            return np.array(n["matrix"], float).reshape(4, 4).T
        x, y, z, w_ = n.get("rotation", [0, 0, 0, 1])
        R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w_), 2 * (x * z + y * w_)],
                      [2 * (x * y + z * w_), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w_)],
                      [2 * (x * z - y * w_), 2 * (y * z + x * w_), 1 - 2 * (x * x + y * y)]])
        M[:3, :3] = R * np.array(n.get("scale", [1, 1, 1]))[None, :]
        M[:3, 3] = n.get("translation", [0, 0, 0])
        return M
    stack = [(i, np.eye(4)) for i in j["scenes"][0]["nodes"]]
    while stack:
        ni, P = stack.pop(); n = j["nodes"][ni]; M = P @ trs(n)
        stack.extend((c, M) for c in n.get("children", []))
        if "mesh" in n:
            for p in j["meshes"][n["mesh"]]["primitives"]:
                pos = acc_array(j, b, p["attributes"]["POSITION"]).astype(np.float64)
                q = pos @ M[:3, :3].T + M[:3, 3]
                lo = np.minimum(lo, q.min(0)); hi = np.maximum(hi, q.max(0))
                verts += len(pos); idx += j["accessors"][p["indices"]]["count"]; draws += 1
    return {"file_mb": round(os.path.getsize(path) / 1e6, 2), "triangles": idx // 3, "vertices": verts, "draws": draws,
            "textures": len(j.get("images", [])), "largest_texture_px": side,
            "vodka_gpu_mib": {"texture": round(tex / 2 ** 20, 1), "vertex": round(verts * 32 / 2 ** 20, 1),
                              "index": round(idx * 4 / 2 ** 20, 1), "total": round((tex + verts * 32 + idx * 4) / 2 ** 20, 1)},
            "bounds_gltf_m": [[round(float(x), 2) for x in lo], [round(float(x), 2) for x in hi]]}


N = {}
old_full = os.path.join(src, name + "_full.glb")
N["full_old"] = {"file_mb": round(os.path.getsize(old_full) / 1e6, 2),
                 "vodka_gpu_mib_total": (ov.get("vodka_gpu_mb") or {}).get("total_mb"),
                 "triangles": ov.get("triangles"), "draws": ov.get("draws")}
if True:   # hl2ws: always (the same draw file name for every Workshop map; "unchanged" is still reported)
    shutil.copyfile(os.path.join(build, name + ".glb"), F["map_v2"])
    full.b.write(F["full_v2"])
    full.st["validator_problems"] = gltf.validate(F["full_v2"])[1][:10]
    N["map_v2"] = numbers(F["map_v2"]); N["full_v2"] = numbers(F["full_v2"])
    if fx.st["draws"]:
        fx.b.write(F["fx"])
        fx.st["validator_problems"] = gltf.validate(F["fx"])[1][:10]
        N["effects"] = numbers(F["fx"])
    log("full_v2 %s; effects %s" % (full.st, fx.st))

# ---------------------------------------------------------------- 5. placement
if OLD:
    design_at = [400.0, 8024.0, 6.0, 0.0]   # the in-game test placement of out\d1_trainstation_02
else:
    design_at = json.load(open(os.path.join(src, "ws_place.json")))["design_at"][:3] + [0.0]   # hl2ws: ws.py's spot
new_at = list(design_at)
if W.get("has_sea"):
    new_at[2] = round(-W["sea_level_m"], 2) + 0.0
start = (ov.get("player_start") or {}).get("gta_local_m") or ((osum.get("player_start") or {}).get("origin_src") and
                                                              [round(-osum["player_start"]["origin_src"][1] * INCH, 2),
                                                               round(osum["player_start"]["origin_src"][0] * INCH, 2),
                                                               round(osum["player_start"]["origin_src"][2] * INCH, 2)])
place = {"design_at": design_at, "new_at": new_at, "changed": new_at != design_at,
         "rule": ("the HL2 sea is put on GTA's sea level: at z = -(HL2 sea level in m)" if W.get("has_sea") else
                  "no sea: the design placement stays (ws.py: its own spot, lowest walked floor at GTA z 4.4)"),
         "player_start_gta_world": [round(new_at[0] + start[0], 2), round(new_at[1] + start[1], 2), round(new_at[2] + start[2], 2)] if start else None}
try:
    wf = json.load(open(os.path.join(src, "walk_floors_walls.json")))
    tops = [f["top_m"] for f in (wf["walk"]["main_floors"] or wf["walk_jump"]["main_floors"])]
    place["lowest_walked_floor_gta_z"] = round(new_at[2] + min(tops), 2)
    place["walked_floors_under_gta_sea_level"] = sum(1 for t in tops if new_at[2] + t < -0.4)
except Exception as e:
    place["lowest_walked_floor_gta_z"] = None

# ---------------------------------------------------------------- 6. water.json, effects.json, fix.json
bodies = [{k: v for k, v in b.items() if k != "face_ids"} for b in W.get("bodies", [])]
water = {"map": name, "what": "HL2 water bodies (joined top faces) and what the fix did with each",
         "rule": W.get("rule"), "has_sea": W.get("has_sea"), "sea_level_src": W.get("sea_level_src"), "sea_level_m": W.get("sea_level_m"),
         "placement": place, "sea_candidates": W.get("sea_candidates"),
         "top_area_left_out_m2": W.get("top_area_left_out_m2", 0), "top_area_kept_m2": W.get("top_area_kept_m2", 0),
         "underside_faces_left_out": W.get("underside_left_out", 0), "underside_faces": W.get("underside_faces", 0),
         "waterfog_walls_left_out": W.get("waterfog_left_out", 0), "waterfog_walls": W.get("waterfog_faces", 0),
         "other_water_faces_kept": W.get("other_water_faces_kept", 0),
         "exceptions_kept_large": [b for b in bodies if not b["left_out"] and b["large"]],
         "bodies": bodies}
json.dump(water, open(F["water"], "w"), indent=1)
if changed and (fx_list or "fx_world" in glbs):
    fxj = {"what": "HL2 surfaces drawn with ADDED light ($additive 1): light shafts, glows, Combine force fields, monitor overlays, "
                   "sprites. Black texels add nothing in HL2; Vodka draws everything opaque, so they would be dark slabs. "
                   "Left out of %s and kept here for a later additive pass." % os.path.basename(F["full_v2"]),
           "do_not_load_in_current_vodka": "Vodka has no additive draw yet: loading this file brings the dark slabs back.",
           "vodka_design_note": "blend ONE+ONE, depth test on, depth write off, no cull when doubleSided, unlit, after the opaque "
                                "meshes; pick it per material from extras.blend == 'additive' (see the mounter's hl2fix\\FIX.md)",
           "placement_at": new_at, "world_faces": w.get("additive_faces_left_out"),
           "prop_materials": {"%s | %s" % k: v for k, v in additive.items()},
           "prop_instances": [{"model": i["model"], "kind": i["kind"], "origin_src": i["origin_src"], "angles_src": i["angles_src"],
                               "gltf_translation": i["gltf_translation"], "gltf_rotation_xyzw": i["gltf_rotation_xyzw"]} for i in fx_list],
           "numbers": N.get("effects")}
    json.dump(fxj, open(F["fxj"], "w"), indent=1)
fix = {"map": name, "made": "18 Dec, hl2ep (hl2fix's rules for all maps, on an Episode map)", "game": ITEM, "unchanged": not changed,
       "use": {"mesh_file": os.path.relpath(F["full_v2"], OUT).replace(os.sep, "/"), "at": new_at},
       "left_out": {"additive_world_faces": w.get("additive_faces_left_out"), "additive_prop_instances": len(fx_list),
                    "additive_prop_materials": sorted("%s | %s" % k for k in additive),
                    "brush_entities_rendermode_10": w.get("brush_entities_not_rendered"),
                    "entity_props_rendermode_10": rm10_list, "brush_entities_gone": w.get("brush_entities_gone"), "entity_props_gone": gone_list,
                    "water_area_m2": water_left, "water_top_area_m2": W.get("top_area_left_out_m2", 0)},
       "placement": place, "numbers": N, "full_v2_stats": full.st if changed else None, "effects_stats": fx.st if fx.st["draws"] else None,
       "converter": "the mounter's hl2ep\\bspmount_ws --game <%s game folders> --nosky --noprops --water-auto --inland-at-z <design at z>" % ITEM + (" --no-sea" if (W.get("rule") or {}).get("no_sea_exception") else ""),
       "seconds": round(time.perf_counter() - T0, 1), "log": log_lines}
json.dump(fix, open(F["fix"], "w"), indent=1)
print(json.dumps({"map": arg, "changed": changed, "fx_props": len(fx_list), "rm10_props": len(rm10_list),
                  "water_left_m2": water_left, "s": fix["seconds"]}), flush=True)
