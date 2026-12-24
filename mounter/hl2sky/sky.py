"""hl2sky: a Source map's 3D skybox -> one .glb already scaled up and placed in the map's own space.

  python -I sky.py <map name> <out folder (under the mounter's mount\\out\\sky\\<game>)> --game DIR [--game DIR]... [--maxtex 512]
         [--withsky <the map's _full.glb>] [--noclip]

What it does:
  1. finds the sky_camera (origin o, scale s, sky fog) and the 3D skybox = the area that holds it (nosky.Keep, the same
     rule and box the --nosky map conversion used to cut it out, so map + sky = the whole map minus the 2D sky);
  2. writes the skybox's own faces, displacements and brush entities with every position moved by (P - o) * s
     (Source's rule: the sky view origin = player origin / s + o, so a skybox point P is seen where (P - o) * s is);
     faces with the SKY / SKY2D flag (tools/toolsskybox: the 2D sky) are dropped like every other tool face;
  3. converts the skybox's static props and places them at (origin - o) * s, turned as in the map, scaled by s;
  4. merges both into <map>_sky.glb (textures stored once, by content);
  5. counts what Vodka would load (vertices, triangles, draws, textures, GPU MB with mips, like meshdraw/glb.rs),
     how far the sky is from the playable part, and how many sky triangles would land inside the playable space
     (Source never shows those: the world is drawn over the sky; our one-pass draw would show them);
  6. optional: merges the map's _full.glb and the sky into <map>_full_withsky.glb (Vodka's test reads one file).
Writes only under the mounter's mount\\out (hl2mount's own guard, inside())."""
import sys, os, json, time, ctypes, hashlib
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, here); sys.path.insert(3, os.path.join(os.path.dirname(here), "mount"))
ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)   # below normal
import numpy as np
from hl2mount.convert import OUT_ROOT, inside
from bspmount.bsp import BSP
from bspmount.fs import FileSystem, find_map
from bspmount.nosky import Keep
from bspmount import world, props
from bspmount.world import C, INCH
import glbtools as G
from clip import Clipper, map_grid, LIFT as CLIP_LIFT

SKY_OUT = os.path.join(OUT_ROOT, "sky")


class SkyOnly:
    """The inverse of nosky.Keep's filters: keep only what lies wholly inside the 3D skybox's box."""

    def __init__(self, keep):
        self.k, self.a = keep, keep.sky_area

    def _r(self, a):
        return None if a == self.a else "not in the 3D skybox"

    def face(self, fi):
        return self._r(self.k.in_box(self.k.b.face_points(fi)))

    def disp(self, di):
        return self._r(self.k.in_box(self.k.b.face_points(int(self.k.b.dispinfo[di]["mapface"]))))

    def entmodel(self, mi, org):
        m = self.k.b.models[mi]
        return self._r(self.k.in_box(np.array([m["mins"], m["maxs"]], float) + np.asarray(org, float)))

    def point(self, p):
        return self.k.in_box(np.asarray(p, float)[None]) == self.a


def fnum(s, d=0.0):
    try:
        return float(s)
    except (TypeError, ValueError):
        return d


def main(argv):
    games = []
    while "--game" in argv:
        i = argv.index("--game"); games.append(argv[i + 1]); del argv[i:i + 2]
    maxtex = 512
    if "--maxtex" in argv:
        i = argv.index("--maxtex"); maxtex = int(argv[i + 1]); del argv[i:i + 2]
    withsky = None
    noclip = "--noclip" in argv
    if noclip:
        argv.remove("--noclip")
    if "--withsky" in argv:
        i = argv.index("--withsky"); withsky = os.path.abspath(argv[i + 1]); del argv[i:i + 2]
    mapname, out_root = argv
    out = os.path.abspath(os.path.join(out_root, mapname))
    if not inside(out, SKY_OUT):
        print("refusing to write outside %s (got %s)" % (SKY_OUT, out)); return 1
    os.makedirs(out, exist_ok=True)
    lines = []

    def log(s):
        lines.append(str(s)); print(s, flush=True)
    t0 = time.perf_counter()
    data, where = find_map(mapname, games)
    if data is None:
        log("map not found"); return 1
    bsp = BSP(data, mapname).load()
    ents = bsp.entities()
    fs = FileSystem(log)
    fs.add_zip(bsp.pak(), "PAK lump of " + mapname)
    for g in games:
        fs.add_game(g)
    log("map %s from %s; search path: %s" % (mapname, where, " | ".join(fs.describe())))

    cams = [e for e in ents if e.get("classname") == "sky_camera"]
    if not cams:
        log("no sky_camera: this map has no 3D skybox"); return 1
    cam = cams[0]
    o = np.array([fnum(x) for x in cam.get("origin", "0 0 0").split()[:3]])
    s = fnum(cam.get("scale"), 16.0) or 16.0
    fog = {k: cam.get(k) for k in ("fogenable", "fogcolor", "fogcolor2", "fogstart", "fogend", "fogmaxdensity", "fogblend",
                                   "fogdir", "use_angles", "angles") if k in cam}
    log("sky_camera origin %s scale %g, keyvalues %s" % (o.tolist(), s, fog))
    if len(cams) > 1:
        log("NOTE: %d sky_cameras; the first one is used (Source uses the one the player's area names)" % len(cams))

    keep = Keep(bsp, ents, log)
    if keep.sky_area is None or keep.sky_area not in keep.boxes:
        log("the sky_camera's area is not a sealed area: cannot cut the skybox out"); return 1
    lo, hi = keep.boxes[keep.sky_area]
    log("3D skybox = area %d, box (Source units, padded %g) %s..%s; playable areas %s; playable leafs touching it %s"
        % (keep.sky_area, 64, lo.tolist(), hi.tolist(), sorted(keep.play_areas), keep.overlap))
    sky = SkyOnly(keep)
    pre = lambda P: (np.asarray(P, np.float64) - o) * s

    # displacement grid orientation: as main.py (seams must meet)
    tr = False
    if len(bsp.dispinfo) > 1:
        res = {}
        for t in (False, True):
            ds = []
            for di in range(len(bsp.dispinfo)):
                g = world.disp_geometry(bsp, di, lambda x: None, t)
                if g:
                    ds.append((g[0], g[4], g[7]))
            res[t] = world.seam_check(ds)
        tr = bool(res[False] and res[True] and res[True]["edges_matching_within_0.1in"] > res[False]["edges_matching_within_0.1in"])

    # leave out: the underside of the cheap sky water (only seen from under water) and fog cards (translucent
    # sheets drawn as hard 0.5 alpha masks by Vodka: they would look like walls)
    import re

    def drop_mat(ln):   # also map-patched copies: maps/<map>/effects/fog_x_<x>_<y>_<z> (fix, all-maps run)
        b = re.sub(r"(_-?\d+){3}$", "", re.sub(r"^maps/[^/]+/", "", ln))
        return "beneath" in b or b.startswith("effects/fog")
    world_glb = os.path.join(out, "_sky_world.glb")
    st, matinfo = world.build(bsp, ents, fs, world_glb, log, maxtex, tr, sky, pre, drop_mat)
    st.pop("_drawn_faces", None)
    log("sky brushwork: %d faces, %d displacements, %d triangles, skipped %s" % (st["faces_drawn"], st["displacements"],
        st["triangles"], {k: v for k, v in st["skipped"].items() if k != "not in the 3D skybox"}))

    # props in the skybox
    plist, sinfo, _ = props.gather(bsp, ents)
    sp = [p for p in plist if sky.point(p["origin_src"])]
    pres = props.convert_models(sp, fs, os.path.join(out, "props"), log, 1000) if sp else {}
    if isinstance(pres, tuple):
        pres = pres[0]
    log("sky props: %d instances, %d models" % (len(sp), len({p["model"] for p in sp})))

    # merge: brushwork (already in map space) + props (placed at (origin - o) * s, scale s)
    M = G.Merger()
    M.add_source("world", world_glb)
    wj = M.src["world"][0]
    root = M.node({"name": "3D skybox x%g (Source origin %s)" % (s, " ".join("%g" % x for x in o))})
    wnode = M.node({"name": "brushwork"}, root)
    clipper = None
    if not noclip:
        from bspmount.world import SKIP_FLAGS

        def face_ok(fi):   # a face the map conversion draws (not sky, not a tool face, not in the skybox / hidden rooms)
            f = bsp.faces[fi]
            if f["texinfo"] < 0:
                return False
            ti = bsp.texinfo[f["texinfo"]]
            ln = bsp.texname(ti["texdata"]).lower()
            if ti["flags"] & SKIP_FLAGS or (ln.startswith("tools/") and ln != "tools/toolsblack"):
                return False
            return keep.in_box(bsp.face_points(fi)) is None
        grid, ngrid = map_grid(bsp, keep, face_ok)
        for di in range(len(bsp.dispinfo)):   # displacements of the map (their base faces are flagged/skipped above)
            if keep.disp(di) is None:
                g = world.disp_geometry(bsp, di, lambda x: None, tr)
                if g is not None:
                    P = g[0]
                    a = ((P[:, :2].min(0) - grid[:2]) // 64.0).astype(int); b2 = ((P[:, :2].max(0) - grid[:2]) // 64.0).astype(int)
                    w = grid[2][max(a[0], 0):b2[0] + 1, max(a[1], 0):b2[1] + 1]
                    np.maximum(w, P[:, 2].max(), out=w)
        log("map grid of drawn faces: %d faces + displacements, %d x %d cells of 64 units" % (ngrid, grid[2].shape[0], grid[2].shape[1]))
        clipper = Clipper(bsp, keep, grid)
    wb = M.src["world"][1]
    for mi in range(len(wj["meshes"])):
        if clipper is None:
            M.node({"name": wj["meshes"][mi]["name"], "mesh": M.copy_mesh("world", mi)}, wnode); continue
        prims = []
        for p in wj["meshes"][mi]["primitives"]:
            a = p["attributes"]
            P = (G.acc_array(wj, wb, a["POSITION"]).astype(np.float64) @ C) / INCH     # glTF m -> map Source units
            N = G.acc_array(wj, wb, a["NORMAL"]).astype(np.float64) @ C
            UV = G.acc_array(wj, wb, a["TEXCOORD_0"]).astype(np.float64)
            T = G.acc_array(wj, wb, p["indices"]).reshape(-1, 3)
            r = clipper.clip(P, N, UV, T)
            if r is not None:
                prims.append(("world", p.get("material"), (r[0] @ C.T) * INCH, r[1] @ C.T, r[2], r[3]))
        k = M.mesh_from_arrays(wj["meshes"][mi]["name"], prims)
        if k is not None:
            M.node({"name": wj["meshes"][mi]["name"], "mesh": k}, wnode)
    if clipper is not None:
        cs = {k: (round(v, 1) if isinstance(v, float) else v) for k, v in clipper.stats.items()}
        log("sky brushwork cut where it lies in the map's playable air (LIFT %g units): %s" % (CLIP_LIFT, cs))
    pnode = M.node({"name": "props"}, root)
    placed_props = []
    for p in sp:
        r = pres.get(p["model"])
        if not r or not r.get("glb"):
            continue
        path = os.path.join(out, r["glb"])
        if p["model"] not in M.src:
            M.add_source(p["model"], path)
        j = M.src[p["model"]][0]
        kids = []
        for nd in j["nodes"]:
            if "mesh" not in nd:
                continue
            n = {"mesh": M.copy_mesh(p["model"], nd["mesh"])}
            if "skin" not in nd:
                n.update({x: nd[x] for x in ("translation", "rotation", "matrix", "scale") if x in nd})
            kids.append(n)
        t = (C @ pre(np.asarray(p["origin_src"], float))) * INCH
        inst = M.node({"name": p["model"].split("/")[-1][:-4], "translation": [round(float(x), 4) for x in t],
                       "rotation": p["gltf_rotation_xyzw"], "scale": [s, s, s]}, pnode)
        for n in kids:
            M.node(n, inst)
        placed_props.append({"model": p["model"], "origin_src_skybox": p["origin_src"], "angles_src": p["angles_src"],
                             "origin_src_map": [round(float(x), 1) for x in pre(np.asarray(p["origin_src"], float))],
                             "gltf_translation_m": [round(float(x), 2) for x in t]})
    sky_glb = os.path.join(out, mapname + "_sky.glb")
    M.write(sky_glb)
    summ, probs = G.gltf.validate(sky_glb)
    num, tris, labels = G.vodka_numbers(sky_glb, want_tris=True)
    log("sky glb: %s; validator problems %s" % (num, probs[:5]))

    # ---- where the sky lands against the map (Source units of the map)
    Cinv = C.T   # Source = C^T @ glTF / INCH
    allc = np.concatenate([t.mean(1) for t in tris]) if tris else np.zeros((0, 3))
    allv = np.concatenate([t.reshape(-1, 3) for t in tris]) if tris else np.zeros((0, 3))
    cen_src = (allc @ Cinv.T) / INCH
    v_src = (allv @ Cinv.T) / INCH
    pl_lo, pl_hi = keep.play_box
    m0 = bsp.models[0]

    def dist_to_box(P, blo, bhi):   # horizontal distance (x, y) from points to a box; 0 inside
        d = np.maximum(np.maximum(blo[:2] - P[:, :2], P[:, :2] - bhi[:2]), 0)
        return np.linalg.norm(d, axis=1)
    # the drawn map's own bounds (no sky): the map glb next to it, if there
    lab_of_tri = np.concatenate([np.full(n, k) for k, (_, _, n) in enumerate(labels)]) if labels else np.zeros(0, int)
    # inside the playable space? the leaf the centroid falls in is empty and in a playable area
    inside_play = np.zeros(len(cen_src), bool)
    for i, pt in enumerate(cen_src):
        li = keep.leaf_of(pt)
        L = bsp.leafs[li]
        inside_play[i] = (not (L["contents"] & 1)) and int(keep.area[li]) in keep.play_areas
    by_mat = {}
    for i in np.where(inside_play)[0]:
        k = labels[lab_of_tri[i]][1]
        by_mat[k] = by_mat.get(k, 0) + 1
    log("sky triangles whose centre lands inside the map's playable space (Source hides them, we would not): %d of %d %s"
        % (int(inside_play.sum()), len(cen_src), by_mat))
    d_play = dist_to_box(v_src, pl_lo, pl_hi) * INCH
    info = {
        "map": mapname, "source": where,
        "rule": "skybox point P (Source units) is drawn at (P - sky_camera.origin) * scale in the map's space; the camera "
                "origin maps to the map origin; no rotation (sky_camera angles are not used for this). GUESS from memory "
                "of the Source SDK 2013 client code (viewrender.cpp, CSkyboxView: origin = player origin / scale + sky origin); "
                "the previews check it.",
        "sky_camera": {"origin_src": o.tolist(), "scale": s, "keyvalues": fog},
        "sky_fog": {"enable": cam.get("fogenable") == "1", "colour_rgb": cam.get("fogcolor"),
                    "start_units": fnum(cam.get("fogstart")), "end_units": fnum(cam.get("fogend")),
                    "start_m": round(fnum(cam.get("fogstart")) * INCH, 1), "end_m": round(fnum(cam.get("fogend")) * INCH, 1),
                    "max_density": fnum(cam.get("fogmaxdensity"), 1.0),
                    "note": "GUESS: Source divides the sky fog distances by the scale while drawing the skybox (Enable3dSkyboxFog), "
                            "so start/end are distances in the full-size map (metres above). Vodka draws no fog: not applied."},
        "skybox_area": keep.sky_area, "skybox_box_src": [lo.tolist(), hi.tolist()],
        "skybox_content": {"brush_faces": st["faces_drawn"], "displacements": st["displacements"],
                           "skipped": {k: v for k, v in st["skipped"].items() if k != "not in the 3D skybox"},
                           "static_props": len(sp), "prop_models": sorted({p["model"] for p in sp}),
                           "detail_sprites": "not converted (the map conversion leaves them out too)"},
        "props_placed": placed_props,
        "brushwork_cut_in_playable_air": dict(clipper.stats, lift_units=CLIP_LIFT, rule=__import__("clip").__doc__.strip()) if clipper is not None else "off (--noclip)",
        "vodka": num,
        "bounds_m_gltf_after_scaling": num["bounds_gltf_m"],
        "bounds_m_source_axes_after_scaling": {"x_east": [round(float(v_src[:, 0].min() * INCH), 1), round(float(v_src[:, 0].max() * INCH), 1)],
                                               "y_north": [round(float(v_src[:, 1].min() * INCH), 1), round(float(v_src[:, 1].max() * INCH), 1)],
                                               "z_up": [round(float(v_src[:, 2].min() * INCH), 1), round(float(v_src[:, 2].max() * INCH), 1)]},
        "size_m_after_scaling": [round(float((v_src[:, k].max() - v_src[:, k].min()) * INCH), 1) for k in range(3)],
        "playable_leaf_box_src": [pl_lo.tolist(), pl_hi.tolist()],
        "world_model_box_src": [m0["mins"].tolist(), m0["maxs"].tolist()],
        "distance_m_from_playable_box_xy": {"nearest_vertex": round(float(d_play.min()), 1), "farthest_vertex": round(float(d_play.max()), 1),
                                            "median_vertex": round(float(np.median(d_play)), 1),
                                            "share_of_vertices_over_the_box": round(float((d_play == 0).mean()), 3)},
        "triangles_inside_playable_space": {"count": int(inside_play.sum()), "of": int(len(cen_src)), "by_material": by_mat},
        "materials": {k: {kk: v[kk] for kk in ("texture", "texture_found", "alpha", "shader")} for k, v in matinfo.items()},
        "maxtex": maxtex,
    }
    starts = [e for e in ents if e.get("classname") == "info_player_start"]
    if starts:
        ps = Keep._org(starts[0])
        dd = np.linalg.norm((v_src - ps)[:, :2], axis=1) * INCH
        info["distance_m_from_player_start_0_xy"] = {"start_src": ps.tolist(), "nearest_vertex": round(float(dd.min()), 1),
                                                     "farthest_vertex": round(float(dd.max()), 1)}
        far3 = np.linalg.norm(v_src - ps, axis=1).max() * INCH
        info["farthest_sky_vertex_3d_m_from_start_0"] = round(float(far3), 1)

    # ---- textures shared with the map?
    if withsky and os.path.isfile(withsky):
        mj, mb = G.read_glb(withsky)
        sj, sb = G.read_glb(sky_glb)
        hm = {hashlib.sha1(bytes(G.view_bytes(mj, mb, im["bufferView"]))).hexdigest() for im in mj.get("images", [])}
        hs = [hashlib.sha1(bytes(G.view_bytes(sj, sb, im["bufferView"]))).hexdigest() for im in sj.get("images", [])]
        shared = sum(1 for h in hs if h in hm)
        info["textures_shared_with_map"] = {"sky_textures": len(hs), "also_in_map_full_glb": shared}
        # one file for today's Vodka: map + sky
        W = G.Merger()
        W.add_source("map", withsky); W.add_source("sky", sky_glb)
        W.copy_scene("map", name="map (%s)" % os.path.basename(withsky))
        W.copy_scene("sky", name="3D skybox")
        ws = os.path.join(out, os.path.splitext(os.path.basename(withsky))[0] + "_withsky.glb")
        W.write(ws)
        _, p2 = G.gltf.validate(ws)
        info["withsky"] = dict(G.vodka_numbers(ws), file=ws, validator_problems=p2[:5])
        info["map_alone"] = G.vodka_numbers(withsky)
        log("withsky: %s" % info["withsky"])
    info["seconds"] = round(time.perf_counter() - t0, 1)
    with open(os.path.join(out, "sky.json"), "w") as f:
        json.dump(info, f, indent=1)
    with open(os.path.join(out, "log.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    os.remove(world_glb)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
