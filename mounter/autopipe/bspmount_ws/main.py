"""bspmount: a Source map (BSP) from the player's own install -> look (.glb), props, collision, entity counts.
Everything stays on this PC in the out folder. The game folders are only read."""
from .nums import floats
from .starts import starts as find_starts
import json, os, sys, time
from .bsp import BSP
from .fs import FileSystem, default_games, find_map, mapped
from . import world, collision, props, nosky, things

USAGE = """bspmount - a Source map you own -> .glb + props + collision + entities (local only, read only)
  python -I bspmount <map.bsp | map name> <out folder> [--game DIR]... [--maxtex 512] [--propcap 60] [--noprops]
A map name (d1_canals_01) is searched as maps\\<name>.bsp in the game folders, loose or inside their VPKs."""

# how entity classes could map to the sandbox (a plan, not code)
SANDBOX_IDEA = [
    ("info_player_start", "spawn point"), ("info_player_deathmatch", "spawn point"), ("info_player_", "spawn point"),
    ("prop_physics", "our physics props (mounted model on a stock prop)"),
    ("prop_door_rotating", "door: maybe (needs our own hinge code)"), ("func_door", "door: maybe"),
    ("func_button", "no (map scripting)"), ("func_breakable", "maybe: breakable prop"),
    ("prop_dynamic", "static look only (no animation)"), ("prop_ragdoll", "pose only"),
    ("npc_", "GTA people wearing mounted models, later; no HL2 brains"),
    ("trigger_", "no (map scripting)"), ("logic_", "no (map scripting)"), ("point_", "no (map scripting)"),
    ("ai_", "no"), ("info_node", "no (HL2 AI nodes)"), ("path_", "no"), ("light", "light: maybe as a GTA light"),
    ("env_", "mostly no (effects, fog, sun, sprites)"), ("func_", "brush entity: look only or no"),
    ("weapon_", "maybe: our weapons"), ("item_", "maybe: pickups"), ("worldspawn", "the map itself"),
]


def idea(cls):
    for pre, txt in SANDBOX_IDEA:
        if cls == pre or cls.startswith(pre):
            return txt
    return "no"


def main(argv):
    games = []
    items = []   # hl2ws: --workshop <id or folder>: an HL2 Workshop item; its VPK is searched right after the map's PAK lump
    while "--workshop" in argv:
        i = argv.index("--workshop"); items.append(argv[i + 1]); del argv[i:i + 2]
    while "--game" in argv:
        i = argv.index("--game"); games.append(argv[i + 1]); del argv[i:i + 2]
    maxtex = 512
    if "--maxtex" in argv:
        i = argv.index("--maxtex"); maxtex = int(argv[i + 1]); del argv[i:i + 2]
    cap = 60
    if "--propcap" in argv:
        i = argv.index("--propcap"); cap = int(argv[i + 1]); del argv[i:i + 2]
    nosk = "--nosky" in argv
    if nosk:
        argv.remove("--nosky")
    propdir = None
    if "--propdir" in argv:
        i = argv.index("--propdir"); propdir = os.path.abspath(argv[i + 1]); del argv[i:i + 2]
    water = None   # hl2fix: water rule (world.water_decide)
    if "--water-auto" in argv:   # --water-auto: the sea (if any) left out and put on GTA sea level, water at/below it too
        argv.remove("--water-auto"); water = {"mode": "auto", "min_m2": 2000.0}
    if "--inland-at-z" in argv:   # the map's placement height (meshdraw at z, metres) when it has no sea
        i = argv.index("--inland-at-z"); (water or {})["inland_at_z_m"] = float(argv[i + 1]); del argv[i:i + 2]
    if "--no-sea" in argv:   # per-map exception: no body is treated as the sea (placement stays --inland-at-z)
        argv.remove("--no-sea"); (water or {})["no_sea"] = True
    if "--dropwater" in argv:   # Lost Coast rule: --dropwater MIN_M2 (large = >= MIN m2 or reaches the edge)
        i = argv.index("--dropwater"); water = {"mode": "lostcoast", "min_m2": float(argv[i + 1]), "sealevel": True}; del argv[i:i + 2]
    if "--keep-sealevel-water" in argv:
        argv.remove("--keep-sealevel-water")
        if water:
            water["sealevel"] = False
    noprops = "--noprops" in argv
    if noprops:
        argv.remove("--noprops")
    if len(argv) != 2:
        print(USAGE); return 2
    src, out_root = argv
    T = {}
    t0 = time.perf_counter()
    lines = []

    def log(s):
        lines.append(s); print(s, flush=True)

    games = games or default_games(src)
    from hl2mount.vpk import workshop_vpks
    ws_vpks = [v for it in items for v in workshop_vpks(it)]
    if os.path.isfile(src):
        data = mapped(src)
        where = os.path.abspath(src)
    else:
        data, where = find_map(src, games, ws_vpks)
        if data is None:
            log("map %s not found in: %s" % (src, "; ".join(games))); return 1
    name = os.path.splitext(os.path.basename(where.split("::")[-1].strip()))[0]
    out = os.path.abspath(os.path.join(out_root, name))
    if not props.inside(out, props.MOUNTMAPS_OUT):   # hl2mount's own guarded folder, the mounter's mount\out
        log("refusing to write map-derived files outside %s (got %s)" % (props.MOUNTMAPS_OUT, out)); return 1
    os.makedirs(out, exist_ok=True)
    bsp = BSP(data, name).load()
    T["read"] = time.perf_counter() - t0
    log("map %s from %s: VBSP v%d, revision %d, %.1f MB, LZMA lumps %s" % (name, where, bsp.version, bsp.revision,
        len(data) / 1e6, bsp.compressed or "none"))

    fs = FileSystem(log)
    pak = bsp.pak()
    fs.add_zip(pak, "PAK lump of " + name)
    if pak is not None:
        log("PAK lump: %d files (%s)" % (len(pak.namelist()), ", ".join(sorted({n.split("/")[0].lower() for n in pak.namelist()}))))
    for it in items:   # hl2ws: search order = PAK lump, the item's VPK, then the games (HL2, Episode One, Episode Two)
        fs.add_workshop(it)
    for g in games:
        fs.add_game(g)
    log("search path: " + " | ".join(fs.describe()))
    ents = things.dress(bsp, fs)

    # entities by class
    by_class = {}
    for e in ents:
        c = e.get("classname", "?")
        by_class[c] = by_class.get(c, 0) + 1
    groups = {}
    for c, n in by_class.items():
        g = idea(c)
        groups[g] = groups.get(g, 0) + n
    starts = find_starts(ents)
    start = None
    if starts:
        e = starts[0]
        start = {"classname": e["classname"], "origin_src": floats(e.get("origin")),
                 "angles_src": floats(e.get("angles"))}
    with open(os.path.join(out, "entities.json"), "w") as f:
        json.dump({"total": len(ents), "by_class": dict(sorted(by_class.items(), key=lambda kv: (-kv[1], kv[0]))),
                   "sandbox_idea_totals": dict(sorted(groups.items(), key=lambda kv: -kv[1])),
                   "sandbox_idea_by_class": {c: idea(c) for c in sorted(by_class)}, "player_start": start}, f, indent=1)
    T["entities"] = time.perf_counter() - t0 - sum(T.values())

    # displacement orientation: try both, keep the one whose seams meet (proof in the log)
    tr = False
    if len(bsp.dispinfo) > 1:
        res = {}
        for t in (False, True):
            disps = []
            for di in range(len(bsp.dispinfo)):
                g = world.disp_geometry(bsp, di, lambda s: None, t)
                if g:
                    disps.append((g[0], g[4], g[7]))
            res[t] = world.seam_check(disps)
        log("displacement seams, rows along corner0->corner1: %s" % res[False])
        log("displacement seams, rows along corner0->corner3: %s" % res[True])
        if res[False] and res[True] and res[True]["edges_matching_within_0.1in"] > res[False]["edges_matching_within_0.1in"]:
            tr = True
        log("  -> using rows along corner0->%s" % ("corner3" if tr else "corner1"))
    T["disp_check"] = time.perf_counter() - t0 - sum(T.values())

    keep = nosky.Keep(bsp, ents, log) if nosk else None
    if keep:
        log("no-sky: sky_camera in area %s; playable areas (joined by area portals to the player start) %s; dropped areas %s; "
            "playable leafs touching a dropped box %s" % (keep.sky_area, sorted(keep.play_areas), keep.drop_areas, keep.overlap))
    st, matinfo = world.build(bsp, ents, fs, os.path.join(out, name + ".glb"), log, maxtex, tr, keep, water)
    drawn = set(st.pop("_drawn_faces", []))
    left_out = set(st.pop("_left_out_faces", []))   # hl2fix: left out on purpose (water, additive): not "missing"
    st["faces_left_out_on_purpose"] = len(left_out)
    if keep:
        # proof the playable part is whole: every drawable face that a playable-area leaf lists is drawn
        from .world import SKIP_FLAGS
        per = {}
        for fi, fa in keep.face_areas.items():
            f = bsp.faces[fi]
            if not (fa & keep.play_areas) or f["texinfo"] < 0 or f["dispinfo"] >= 0:
                continue
            ti = bsp.texinfo[f["texinfo"]]
            ln = bsp.texname(ti["texdata"]).lower()
            if ti["flags"] & SKIP_FLAGS or (ln.startswith("tools/") and ln != "tools/toolsblack"):
                continue
            if not (bsp.models[0]["firstface"] <= fi < bsp.models[0]["firstface"] + bsp.models[0]["numfaces"]):
                continue
            k = per.setdefault(min(fa & keep.play_areas), [0, 0])
            if fi in left_out:   # hl2fix: counted apart (playable_area_faces_left_out_on_purpose)
                keep.stats["playable_area_faces_left_out_on_purpose"] = keep.stats.get("playable_area_faces_left_out_on_purpose", 0) + 1
                continue
            k[0] += 1; k[1] += fi in drawn
        keep.stats["playable_area_faces_drawable_vs_drawn"] = {str(a): v for a, v in sorted(per.items())}
        miss = sum(v[0] - v[1] for v in per.values())
        log("no-sky: playable-area faces drawable %d, drawn %d, missing %d; face check (box vs leaf list) disagrees on %d"
            % (sum(v[0] for v in per.values()), sum(v[1] for v in per.values()), miss, keep.stats["face_check_disagree"]))
    st["disp_rows_along"] = "corner0->corner3" if tr else "corner0->corner1"
    with open(os.path.join(out, "materials.json"), "w") as f:
        json.dump(matinfo, f, indent=1)
    miss_m = sum(1 for m in matinfo.values() if not m["vmt"])
    miss_t = sum(1 for m in matinfo.values() if m["texture"] and not m["texture_found"])
    log("world: %d of %d faces drawn, %d displacements, %d triangles, %d vertices, %d materials (%d no VMT, %d no texture), "
        "%.1f MB glb" % (st["faces_drawn"], st["faces_in_lump"], st["displacements"], st["triangles"], st["vertices"],
                         st["materials"], miss_m, miss_t, st["glb_bytes"] / 1e6))
    T["world"] = time.perf_counter() - t0 - sum(T.values())

    cst = collision.build(bsp, ents, os.path.join(out, "collision.json"), os.path.join(out, "collision.glb"), log, tr, keep)
    log("collision: %d brushes, %d player-solid world brushes = %d boxes + %d turned boxes + %d other convex; %d displacements"
        % (cst["brushes_in_lump"], cst["player_solid_world"], cst["box"], cst["turned_box"], cst["convex"],
           cst["displacements"]))
    T["collision"] = time.perf_counter() - t0 - sum(T.values())

    plist, sinfo, glumps = props.gather(bsp, ents)
    dropped_props = []
    if keep:
        kept = []
        for p_ in plist:
            why = keep.point(p_["origin_src"])
            (dropped_props if why else kept).append(dict(p_, dropped_because=why) if why else p_)
        plist = kept
        keep.stats["prop_instances_dropped"] = len(dropped_props)
        keep.stats["prop_instances_dropped_models"] = sorted({p_["model"] for p_ in dropped_props})
        ents_dropped = {}
        for e in ents:
            if "origin" in e and keep.point(keep._org(e)):
                ents_dropped[e.get("classname", "?")] = ents_dropped.get(e.get("classname", "?"), 0) + 1
        keep.stats["entities_inside_dropped_boxes"] = ents_dropped
        log("no-sky: dropped %d prop instances (%s); entities inside dropped boxes %s" % (len(dropped_props),
            ", ".join(keep.stats["prop_instances_dropped_models"]), ents_dropped))
        with open(os.path.join(out, "nosky.json"), "w") as f:
            json.dump(dict(keep.report(), dropped_prop_instances=dropped_props), f, indent=1)
    pres, dropped = ({}, []) if noprops else props.convert_models(plist, fs, propdir or os.path.join(out, "props"), log, cap, out)
    with open(os.path.join(out, "props.json"), "w") as f:
        json.dump({"sprp": sinfo, "detail_props_dprp": bsp.detail_props(), "game_lumps": glumps, "models": pres, "dropped_over_cap": dropped,
                   "note": "gltf_translation (metres) and gltf_rotation_xyzw place the model's .glb in the map .glb space",
                   "instances": plist}, f, indent=1)
    T["props"] = time.perf_counter() - t0 - sum(T.values())
    T["total"] = time.perf_counter() - t0

    distinct = len({p["model"] for p in plist})
    summary = {"map": name, "source": where, "bsp_version": bsp.version, "world": st, "collision": cst,
               "static_props": sum(1 for p in plist if p["kind"] == "static"),
               "entity_props": sum(1 for p in plist if p["kind"] != "static"),
               "detail_props_grass": (bsp.detail_props() or {}).get("count", 0), "distinct_prop_models": distinct,
               "prop_models_converted_ok": sum(1 for r in pres.values() if r["ok"]),
               "prop_models_failed": sorted(m for m, r in pres.items() if not r.get("glb")),
               "prop_models_with_validator_warning": {m: r["validator_problems"] for m, r in pres.items()
                                                      if r.get("glb") and not r["ok"]},
               "prop_models_dropped": len(dropped), "entities_total": len(ents),
               "entities_top": dict(sorted(by_class.items(), key=lambda kv: -kv[1])[:25]), "player_start": start,
               "files_from": fs.hits, "timings_s": {k: round(v, 2) for k, v in T.items()}}
    with open(os.path.join(out, "summary.json"), "w") as f:
        json.dump(summary, f, indent=1)
    summary["props_seconds"] = round(T["props"], 2)
    log("timings (s): " + ", ".join("%s %.2f" % kv for kv in T.items()))
    with open(os.path.join(out, "log.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
