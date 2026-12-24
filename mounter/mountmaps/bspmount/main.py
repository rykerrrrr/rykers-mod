"""bspmount: a Source map (BSP) from the player's own install -> look (.glb), props, collision, entity counts.
Everything stays on this PC in the out folder. The game folders are only read."""
from .nums import floats
import json, os, sys, time
from .bsp import BSP
from .fs import FileSystem, default_games, find_map
from . import world, collision, props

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
    while "--game" in argv:
        i = argv.index("--game"); games.append(argv[i + 1]); del argv[i:i + 2]
    maxtex = 512
    if "--maxtex" in argv:
        i = argv.index("--maxtex"); maxtex = int(argv[i + 1]); del argv[i:i + 2]
    cap = 60
    if "--propcap" in argv:
        i = argv.index("--propcap"); cap = int(argv[i + 1]); del argv[i:i + 2]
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
    if os.path.isfile(src):
        with open(src, "rb") as f:
            data = f.read()
        where = os.path.abspath(src)
    else:
        data, where = find_map(src, games)
        if data is None:
            log("map %s not found in: %s" % (src, "; ".join(games))); return 1
    name = os.path.splitext(os.path.basename(where.split("::")[-1].strip()))[0]
    out = os.path.join(out_root, name)
    if not props.inside(out, props.MOUNTMAPS_OUT):
        log("refusing to write map-derived files outside %s (got %s)" % (props.MOUNTMAPS_OUT, out)); return 1
    os.makedirs(out, exist_ok=True)
    bsp = BSP(data, name).load()
    T["read"] = time.perf_counter() - t0
    log("map %s from %s: VBSP v%d, revision %d, %.1f MB, LZMA lumps %s" % (name, where, bsp.version, bsp.revision,
        len(data) / 1e6, bsp.compressed or "none"))

    fs = FileSystem(log)
    fs.add_zip(bsp.pak(), "PAK lump of " + name)
    for g in games:
        fs.add_game(g)
    log("search path: " + " | ".join(fs.describe()))
    ents = bsp.entities()

    # entities by class
    by_class = {}
    for e in ents:
        c = e.get("classname", "?")
        by_class[c] = by_class.get(c, 0) + 1
    groups = {}
    for c, n in by_class.items():
        g = idea(c)
        groups[g] = groups.get(g, 0) + n
    starts = [e for e in ents if e.get("classname") in ("info_player_start", "info_player_deathmatch",
                                                       "info_player_combine", "info_player_rebel")]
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

    st, matinfo = world.build(bsp, ents, fs, os.path.join(out, name + ".glb"), log, maxtex, tr)
    st["disp_rows_along"] = "corner0->corner3" if tr else "corner0->corner1"
    with open(os.path.join(out, "materials.json"), "w") as f:
        json.dump(matinfo, f, indent=1)
    miss_m = sum(1 for m in matinfo.values() if not m["vmt"])
    miss_t = sum(1 for m in matinfo.values() if m["texture"] and not m["texture_found"])
    log("world: %d of %d faces drawn, %d displacements, %d triangles, %d vertices, %d materials (%d no VMT, %d no texture), "
        "%.1f MB glb" % (st["faces_drawn"], st["faces_in_lump"], st["displacements"], st["triangles"], st["vertices"],
                         st["materials"], miss_m, miss_t, st["glb_bytes"] / 1e6))
    T["world"] = time.perf_counter() - t0 - sum(T.values())

    cst = collision.build(bsp, ents, os.path.join(out, "collision.json"), os.path.join(out, "collision.glb"), log, tr)
    log("collision: %d brushes, %d player-solid world brushes = %d boxes + %d turned boxes + %d other convex; %d displacements"
        % (cst["brushes_in_lump"], cst["player_solid_world"], cst["box"], cst["turned_box"], cst["convex"],
           cst["displacements"]))
    T["collision"] = time.perf_counter() - t0 - sum(T.values())

    plist, sinfo, glumps = props.gather(bsp, ents)
    pres, dropped = ({}, []) if noprops else props.convert_models(plist, fs, os.path.join(out, "props"), log, cap)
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
    log("timings (s): " + ", ".join("%s %.2f" % kv for kv in T.items()))
    with open(os.path.join(out, "log.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
