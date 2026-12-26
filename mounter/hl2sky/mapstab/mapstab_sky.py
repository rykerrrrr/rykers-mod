"""mapstab_sky: put each map's 3D skybox into the glb the Maps tab loads.

  python -I mapstab_sky.py [--list <maps.txt or maps.txt.v3>] [--only m1,m2] [--write]

For every 'map' line of the list that has a sky (the mounter's mount\\out\\sky\\{hl2,lostcoast}\\<map>\\<map>_sky.glb):
  1. checks the sky with the hl2fix rules: $additive materials (read from HL2's VMTs; brushwork and sky props),
     rendermode-10 brush entities, water (a sky water sheet that is 2,000 m2 or more, or lies at or below GTA z +0.3 m
     where the map is placed, is left out: it would lie as a flat sheet over GTA's sea), fog/beneath/2D-sky leftovers;
  2. checks that the map glb the list points to is in the sky's frame (same vertices as the glb the sky was made for);
  3. merges map + sky (without the dropped parts) in memory (hl2sky\\glbtools.Merger: textures stored once by content)
     and counts it like Vodka (glbtools.vodka_numbers' walk);
  4. --write only: writes <same folder>\\<same name>_sky.glb (never overwrites; keeps the disk above 10 GB free), re-reads and
     validates it, and writes <list>.sky = the list with those lines pointing to the _sky files and their MB updated.
     Lines whose merge is 700 MB or more on the card keep their old glb.
Without --write nothing is written under mount\\out; the report goes to hl2sky\\mapstab\\report_<list name>.json."""
import sys, os, json, struct, ctypes, time, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
HS = os.path.dirname(HERE)                       # the mounter's hl2sky
AG = os.path.dirname(HS)
sys.path.insert(2, HS); sys.path.insert(3, os.path.join(AG, "mount"))
ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)   # below normal
import numpy as np
import glbtools as G
from hl2mount import gltf, vmt
from hl2mount.mdl import MDL
from bspmount.nums import floats
from bspmount.bsp import BSP
from bspmount.fs import FileSystem, find_map

OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"
MIN_FREE = 10e9          # what stays free on the disk, as in mount/automount.py
LIMIT_MB = 700.0         # Vodka budget_mb 768: stay under 700
BIG_WATER_M2 = 2000.0    # hl2fix rule 3/6
SEA_Z = 0.3              # hl2fix rule 6: water at or below GTA z +0.3 m is left out
ROUND = 0.01             # frame check: positions to 1 cm


def safe_rel(n, end=None):
    if not isinstance(n, str) or len(n) < 5 or len(n) >= 192 or n.startswith("/") or "\\" in n or ":" in n:
        return False
    if end is not None and not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def safe_name(n):
    return isinstance(n, str) and 0 < len(n) <= 64 and all(c in "abcdefghijklmnopqrstuvwxyz0123456789_" for c in n)


def inside(root, path):
    try:
        r, p = os.path.normcase(os.path.realpath(root)), os.path.normcase(os.path.realpath(path))
    except (OSError, ValueError):
        return False
    return p == r or p.startswith(r + os.sep)


def log(s):
    print(s, flush=True)


# ---------------------------------------------------------------- Vodka's count from an in-memory glb (same walk as G.vodka_numbers)
def numbers_jb(j, binc, file_bytes):
    verts = idx = draws = 0
    imgs = set()
    lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
    for mi, M in G.placed(j):
        for p in j["meshes"][mi]["primitives"]:
            if p.get("mode", 4) != 4 or "POSITION" not in p["attributes"]:
                continue
            P = G.acc_array(j, binc, p["attributes"]["POSITION"]).astype(np.float64)
            W = P @ M[:3, :3].T + M[:3, 3]
            I = G.acc_array(j, binc, p["indices"]).ravel() if "indices" in p else np.arange(len(P))
            verts += len(P); idx += len(I)
            if len(I):
                draws += 1
            lo = np.minimum(lo, W.min(0)); hi = np.maximum(hi, W.max(0))
            if "material" in p:
                bt = j["materials"][p["material"]].get("pbrMetallicRoughness", {}).get("baseColorTexture")
                if bt is not None:
                    imgs.add(j["textures"][bt["index"]]["source"])
    tex = 0
    for i in imgs:
        w, h = G.png_size(bytes(G.view_bytes(j, binc, j["images"][i]["bufferView"])))
        tex += G.mip_bytes(w, h)
    return {"vertices": verts, "triangles": idx // 3, "draws": draws, "textures": len(imgs),
            "texture_mb": round(tex / 1048576, 1), "geometry_mb": round((verts * 32 + idx * 4) / 1048576, 1),
            "gpu_mb_vodka": round((verts * 32 + idx * 4 + tex) / 1048576, 1),
            "bounds_gltf_m": [[round(float(x), 2) for x in lo], [round(float(x), 2) for x in hi]],
            "file_mb": round(file_bytes / 1e6, 1)}


# ---------------------------------------------------------------- merge with some sky primitives left out
class FilteredMerger(G.Merger):
    def __init__(self, drop):
        super().__init__()
        self.drop = drop          # {label: set of source material indices to leave out}

    def copy_mesh(self, label, mi, bake=None):
        key = (label, mi)
        if key in self.mesh_of:
            return self.mesh_of[key]
        j, binc = self.src[label]
        m = j["meshes"][mi]
        prims = []
        for p in m["primitives"]:
            if p.get("material") in self.drop.get(label, ()):
                continue
            at = {}
            for k in ("POSITION", "NORMAL", "TEXCOORD_0"):
                if k in p["attributes"]:
                    a = G.acc_array(j, binc, p["attributes"][k]).astype(np.float32)
                    if k == "NORMAL":   # scaled sky parts had normals that weren't unit length (validator) -> normalise; zero ones point up
                        n = np.linalg.norm(a, axis=1, keepdims=True)
                        a = np.where(n > 1e-8, a / np.maximum(n, 1e-8), np.array([0, 0, 1], np.float32)).astype(np.float32)
                    at[k] = self.b.accessor(a, {2: "VEC2", 3: "VEC3"}[a.shape[1]], 34962, minmax=(k == "POSITION"))
            idx = G.acc_array(j, binc, p["indices"]).ravel()
            idx = np.ascontiguousarray(idx.astype(np.uint16 if idx.max() < 65535 else np.uint32))
            pr = {"attributes": at, "indices": self.b.accessor(idx, "SCALAR", 34963)}
            if "material" in p:
                pr["material"] = self.material(label, p["material"])
            prims.append(pr)
        if not prims:
            self.mesh_of[key] = None
            return None
        self.J["meshes"].append({"name": m.get("name", label), "primitives": prims})
        self.mesh_of[key] = len(self.J["meshes"]) - 1
        return self.mesh_of[key]

    def copy_scene(self, label, parent=None, root_trs=None, name=None):
        j, _ = self.src[label]
        top = self.node(dict({"name": name or label}, **(root_trs or {})), parent)

        def walk(n, par):
            nd = j["nodes"][n]
            new = {k: nd[k] for k in ("name", "translation", "rotation", "scale", "matrix") if k in nd and ("skin" not in nd or k == "name")}
            if "mesh" in nd:
                mm = self.copy_mesh(label, nd["mesh"])
                if mm is not None:
                    new["mesh"] = mm
            k = self.node(new, par)
            for c in nd.get("children", []):
                walk(c, k)
        for r in j["scenes"][j.get("scene", 0)]["nodes"]:
            walk(r, top)
        return top

    def to_bytes(self):
        b = self.b
        while len(b.bin) % 4:
            b.bin.append(0)
        b.j["buffers"] = [{"byteLength": len(b.bin)}]
        js = json.dumps(b.j, separators=(",", ":")).encode()
        js += b" " * (-len(js) % 4)
        return 12 + 8 + len(js) + 8 + len(b.bin)


# ---------------------------------------------------------------- where things are
def sky_of(name):
    for sub in ("hl2", "lostcoast"):
        p = os.path.join(OUT, "sky", sub, name, name + "_sky.glb")
        if os.path.isfile(p):
            return sub, p
    return None, None


def made_for(name, sub):
    """The map glb the sky job worked against (same converter frame)."""
    c = [os.path.join(OUT, "hl2", name, name + "_full.glb"), os.path.join(OUT, name, name + "_full.glb"),
         os.path.join(OUT, "lostcoast", name, name + "_full.glb")]
    for p in c:
        if os.path.isfile(p):
            return p
    return None


def games_of(sub):
    return [os.path.join(HL2, "lostcoast"), os.path.join(HL2, "hl2")] if sub == "lostcoast" else [os.path.join(HL2, "hl2")]


def pos_keys(path, limit=None):
    j, binc = G.read_glb(path)
    out = []
    for mi, M in G.placed(j):
        for p in j["meshes"][mi]["primitives"]:
            P = G.acc_array(j, binc, p["attributes"]["POSITION"]).astype(np.float64)
            out.append(P @ M[:3, :3].T + M[:3, 3])
    W = np.concatenate(out)
    q = np.round(W / ROUND).astype(np.int64) + (1 << 20)
    return np.unique((q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2])


def frame_check(cur, ref):
    if ref is None:
        return {"ref": None, "note": "no reference glb found"}
    if os.path.normcase(cur) == os.path.normcase(ref):
        return {"ref": ref, "same_file": True, "share_of_ref_vertices_found": 1.0}
    a, b = pos_keys(cur), pos_keys(ref)
    share = float(np.isin(b, a, assume_unique=True).mean())
    return {"ref": ref, "share_of_ref_vertices_found": round(share, 4), "ref_unique_vertices": int(len(b)),
            "cur_unique_vertices": int(len(a))}


# ---------------------------------------------------------------- the sky's materials (hl2fix rules)
def sky_rules(name, sub, sky_path, at_z):
    sj = json.load(open(os.path.join(os.path.dirname(sky_path), "sky.json")))
    j, binc = G.read_glb(sky_path)
    msgs = []
    fs = FileSystem(lambda s: None)
    data, where = find_map(name, games_of(sub))
    bsp = BSP(data, name).load()
    fs.add_zip(bsp.pak(), "pak")
    for g in games_of(sub):
        fs.add_game(g)
    # brushwork materials: their names are the VMT paths
    keys_of = {}
    for mn in sj.get("materials", {}):
        v = vmt.load(fs, "materials/%s.vmt" % mn.lower(), lambda s: None)
        keys_of[mn.lower()] = (v.shader, {k: v.keys[k] for k in ("$additive", "$basetexture", "$translucent") if k in v.keys}) if v else None
    # sky props: their glb materials are named after the model's textures
    prop_add, prop_checked = {}, [0, 0]
    for model in sj.get("skybox_content", {}).get("prop_models", []):
        d = fs.read(model)
        if d is None:
            msgs.append("prop model not found: " + model); continue
        md = MDL(d)
        for t in md.textures:
            tn = t.replace("\\", "/").lower()
            cands = ["materials/%s%s.vmt" % ((cd.replace("\\", "/").lower().strip("/") + "/") if cd.strip("/\\") else "", tn) for cd in md.cdtextures]
            v = None
            for c in cands + ["materials/%s.vmt" % tn]:
                if fs.has(c):
                    v = vmt.load(fs, c, lambda s: None); break
            prop_checked[0 if v is not None else 1] += 1
            if v is None:
                msgs.append("prop material VMT not found: %s %s" % (model, t))
            if v is not None and v.keys.get("$additive", "0") not in ("0", ""):
                prop_add[os.path.basename(tn)] = (model, v.shader)
    # brush entities in the skybox box that are never drawn (rendermode 10)
    lo, hi = np.array(sj["skybox_box_src"][0], float), np.array(sj["skybox_box_src"][1], float)
    rm10 = []
    for e in bsp.entities():
        mdl = e.get("model", "")
        if mdl.startswith("*") and str(e.get("rendermode", "0")).strip() == "10":
            m = bsp.models[int(mdl[1:])]
            org = np.array(floats(e.get("origin")))
            a, b = np.array(m["mins"], float) + org, np.array(m["maxs"], float) + org
            if (a >= lo).all() and (b <= hi).all():
                rm10.append("%s %s" % (e.get("classname"), mdl))
    # area and height of each sky material (placed triangles, glTF metres; GTA z = at_z + glTF Y)
    area, ylo, yhi, ntri = {}, {}, {}, {}
    for mi, M in G.placed(j):
        for p in j["meshes"][mi]["primitives"]:
            P = G.acc_array(j, binc, p["attributes"]["POSITION"]).astype(np.float64)
            W = P @ M[:3, :3].T + M[:3, 3]
            T = W[G.acc_array(j, binc, p["indices"]).reshape(-1, 3)]
            k = p.get("material")
            ar = 0.5 * np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1).sum()
            area[k] = area.get(k, 0) + ar; ntri[k] = ntri.get(k, 0) + len(T)
            ylo[k] = min(ylo.get(k, np.inf), T[:, :, 1].min()); yhi[k] = max(yhi.get(k, -np.inf), T[:, :, 1].max())
    drop, mats = {}, []
    for k, gm in enumerate(j.get("materials", [])):
        n = gm.get("name", ""); nl = n.lower()
        base = nl
        for suf in ("_opaque", "_blend", "_mask"):
            if base.endswith(suf):
                base = base[:-len(suf)]
        why = None
        kv = keys_of.get(nl)
        shader = kv[0] if kv else None
        if any(s in nl for s in ("toolsskybox", "_beneath", "effects/fog", "fogcard")):
            why = "fog / beneath / 2D sky leftover"
        elif kv and kv[1].get("$additive", "0") not in ("0", "") and not kv[1].get("$basetexture", "").lower().startswith("_rt_"):
            why = "$additive brush material (god ray / glow slab)"
        elif base in prop_add:
            why = "$additive prop material (%s)" % prop_add[base][0]
        elif shader == "water" or "water" in nl:
            top_gta = at_z + yhi.get(k, 0.0)
            if area.get(k, 0) >= BIG_WATER_M2:
                why = "big water sheet (%.0f m2, GTA z %.1f..%.1f m)" % (area[k], at_z + ylo[k], top_gta)
            elif top_gta <= SEA_Z:
                why = "water at GTA sea level (GTA z %.1f m)" % top_gta
        row = {"material": n, "shader": shader, "triangles": ntri.get(k, 0), "area_m2": round(area.get(k, 0), 1),
               "gta_z": [round(at_z + ylo.get(k, 0), 2), round(at_z + yhi.get(k, 0), 2)] if k in ylo else None, "dropped": why}
        mats.append(row)
        if why:
            drop[k] = why
    return {"drop": drop, "materials": mats, "prop_vmts_found_missing": prop_checked,
            "brush_vmts_found": sum(1 for v in keys_of.values() if v), "brush_vmts_missing": [k for k, v in keys_of.items() if not v], "rendermode10_in_skybox": rm10, "messages": msgs,
            "prop_additive": {k: v[0] for k, v in prop_add.items()}}


# ---------------------------------------------------------------- main
def main(argv):
    global OUT
    if "--out" in argv:     # test only: another out folder
        i = argv.index("--out"); OUT = os.path.abspath(argv[i + 1]); del argv[i:i + 2]
        if "--test-min-free-gb" in argv:    # test only (a few MB in a test folder)
            global MIN_FREE
            i = argv.index("--test-min-free-gb"); MIN_FREE = float(argv[i + 1]) * 1e9; del argv[i:i + 2]
    lst = os.path.join(OUT, "hl2", "maps.txt")
    if "--list" in argv:
        i = argv.index("--list"); lst = os.path.abspath(argv[i + 1]); del argv[i:i + 2]
    only = None
    if "--only" in argv:
        i = argv.index("--only"); only = set(argv[i + 1].split(",")); del argv[i:i + 2]
    write = "--write" in argv
    lines = open(lst, encoding="utf-8").read().split("\n")
    rep_path = os.path.join(HERE, "report_%s%s.json" % ("TEST_" if __name__ == "__main__" and OUT != (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out")) else "", os.path.basename(lst).replace(".", "_")))
    report = {"list": lst, "write": write, "started": time.strftime("%Y-%m-%d %H:%M:%S"), "maps": {}}
    new_lines = list(lines)
    wrote_any = False
    for li, ln in enumerate(lines):
        if not ln.startswith("map "):
            continue
        f = ln.split("|")
        if len(f) != 11:
            continue
        name = f[0][4:].strip()
        if only and name not in only:
            continue
        if not safe_name(name) or not safe_rel(f[2], ".glb"):
            log("%s: bad name or path in the list, left out" % name[:40]); continue
        sub, skyp = sky_of(name)
        r = report["maps"][name] = {"line": li + 1, "glb": f[2], "mb_in_list": f[5]}
        if not skyp:
            r["result"] = "no sky (the map has no 3D skybox)"; log("%s: no sky" % name); continue
        t0 = time.perf_counter()
        cur = os.path.normpath(os.path.join(OUT, f[2]))
        if not inside(OUT, cur):
            r["result"] = "its path is outside the mesh folder"; log("%s: its path is outside the mesh folder" % name); continue
        at_z = float(f[6].split()[2])
        r["sky"] = skyp
        r["map_alone"] = G.vodka_numbers(cur)
        r["frame"] = frame_check(cur, made_for(name, sub))
        rules = sky_rules(name, sub, skyp, at_z)
        r["sky_rules"] = {k: v for k, v in rules.items() if k != "drop"}
        r["sky_alone"] = G.vodka_numbers(skyp)
        W = FilteredMerger({"sky": set(rules["drop"])})
        W.add_source("map", cur); W.add_source("sky", skyp)
        W.copy_scene("map", name="map (%s)" % os.path.basename(cur))
        W.copy_scene("sky", name="3D skybox")
        total = W.to_bytes()
        r["merged_predicted"] = numbers_jb(W.J, bytes(W.b.bin), total)
        mb = r["merged_predicted"]["gpu_mb_vodka"]
        dst = os.path.join(os.path.dirname(cur), os.path.splitext(os.path.basename(cur))[0] + "_sky.glb")
        if not inside(OUT, dst):
            r["result"] = "its new file would be outside the mesh folder"; continue
        r["new_glb"] = os.path.relpath(dst, OUT).replace("\\", "/")
        sky_kept = r["merged_predicted"]["triangles"] - r["map_alone"]["triangles"]
        r["sky_triangles_kept"] = sky_kept
        if sky_kept <= 0:
            r["result"] = "nothing of the sky is left after the fixes (it was only sea): keeps its old line"
        elif mb >= LIMIT_MB:
            r["result"] = "over %d MB on the card (%.1f): keeps its old line" % (LIMIT_MB, mb)
        elif r["frame"].get("share_of_ref_vertices_found", 0) < 0.5:
            r["result"] = "frame check failed: keeps its old line"
        elif not write:
            r["result"] = "ok (dry run: not written)"
        else:
            free = shutil.disk_usage(os.path.splitdrive(dst)[0] + "\\").free
            r["free_gb_before"] = round(free / 1e9, 1)
            reuse = os.path.exists(dst) and os.path.getsize(dst) == total    # this script's own file from an earlier run
            if (os.path.exists(dst) and not reuse) or os.path.exists(dst + ".part"):
                r["result"] = "not written: %s already exists (never overwritten)" % dst
            elif not reuse and free - total < MIN_FREE:
                r["result"] = "not written: the disk would go under %d GB free (%.1f GB free)" % (MIN_FREE / 1e9, free / 1e9)
            else:
                if not reuse:
                    W.b.write(dst + ".part")
                    os.rename(dst + ".part", dst)
                r["reused_earlier_file"] = reuse
                got = G.vodka_numbers(dst)
                summ, probs = gltf.validate(dst)
                r["merged_written"] = got
                r["validator_problems"] = probs[:5]
                if got["gpu_mb_vodka"] < LIMIT_MB and not probs:
                    f2 = list(f); f2[2] = r["new_glb"]; f2[5] = "%.1f" % got["gpu_mb_vodka"]
                    new_lines[li] = "|".join(f2); wrote_any = True
                    r["result"] = "ok (written)"
                else:
                    r["result"] = "written but NOT put in the list (validator: %s, MB %.1f)" % (probs[:2], got["gpu_mb_vodka"])
        del W
        r["seconds"] = round(time.perf_counter() - t0, 1)
        log("%s: %s | map %.1f + sky %.1f -> %.1f MB | dropped %s | frame %s" % (
            name, r["result"], r["map_alone"]["gpu_mb_vodka"], r["sky_alone"]["gpu_mb_vodka"], mb,
            sorted(set(rules["drop"].values())) or "-", r["frame"].get("share_of_ref_vertices_found")))
        json.dump(report, open(rep_path, "w"), indent=1)
    if write and wrote_any:
        outl = lst + ".sky"
        if os.path.exists(outl):
            outl = lst + ".sky." + time.strftime("%H%M%S")
        open(outl, "w", encoding="utf-8", newline="").write("\n".join(new_lines))
        report["new_list"] = outl
        log("wrote " + outl)
    report["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
    json.dump(report, open(rep_path, "w"), indent=1)
    log("report " + rep_path)


if __name__ == "__main__":
    main(sys.argv[1:])
