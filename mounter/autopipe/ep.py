"""hl2ep: one Episode One / Two map -> the mounter's mount\\out\\<ep1|ep2>\\<map>\\ (the HL2 + Workshop pipeline, hl2ws\\ws.py, with the
episode's own search order: the BSP's PAK lump, then the episode's folder (loose files, then its VPKs), then what it builds on
(Ep2: ep2, episodic, hl2; Ep1: episodic, hl2), like the game's gameinfo.txt). Steam files are only read.
  python -I ep.py <ep1|ep2> <map> [steps]      steps (default all): convert finish place build fix preview info
Each step is its own process in a job object (memory cap EP_PY_MB), below-normal priority."""
import sys, os, json, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, HERE)
import jobrun, mapsglb, spots, epgames
from hl2mount.convert import OUT_ROOT, inside
from bspmount_ws.bsp import BSP

AG = os.path.dirname(HERE)
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
PY = sys.executable
INCH = 0.0254
FLOOR_Z = 4.4
LOGS = os.path.join(jobrun.work(HERE), "logs")
PY_MB = int(os.environ.get("EP_PY_MB", "6144"))


def gameargs(g):   # autopipe: a Workshop map: --workshop <item folder> (searched right after the PAK lump), then the games
    item = epgames.workshop_item(g)
    dirs = epgames.game_dirs(g)
    a = ["--workshop", dirs[0]] if item else []
    for d in (dirs[1:] if item else dirs):
        a += ["--game", d]
    return a


def map_arg(g, name):   # the converter takes a .bsp file, or a map name it finds in the --workshop VPK
    return epgames.bsp_path(g, name) or name


def step_convert(g, name, root, d, lg):
    rc = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "bspmount_ws"), map_arg(g, name), root, "--nosky", "--propcap", "1000",
                     "--propdir", os.path.join(root, "_models")] + gameargs(g), lg("convert"), PY_MB, cwd=HERE,
                    env={"AUTOPIPE_PROPTEX": os.environ.get("AUTOPIPE_BM_PROPTEX") or "512"} if epgames.is_bm(g) else None)
    # Black Mesa props: 2048 px textures -> 512 (256 when automount tries a map again because it was over 700 MB)
    if rc[0] == 0:
        from bspmount_ws.fs import find_map
        data, where = find_map(name, epgames.game_dirs(g))
        json.dump(BSP(data, name).load().entities(), open(os.path.join(d, "_ents.json"), "w"))
    return rc


def step_finish(g, name, root, d, lg):
    return jobrun.run([PY, "-I", "-B", os.path.join(HERE, "finish_ws.py"), d, epgames.bsp_arg(g, name), os.path.join(root, "_textures")],
                      lg("finish"), PY_MB, env={"HL2MAPS_LIMIT": "40000000"}, cwd=HERE)


def player_start(g, d):
    """summary.json's player start. Black Mesa (automount): its maps often hold several info_player_start (one marked master,
    spawnflags 1, sometimes on a moving tram); the master is kept if the walk test found a floor under it, else the first one that has
    a floor (finish's walk seeds: the info_player_starts in entity order, then the landmarks). Other games: unchanged."""
    S = json.load(open(os.path.join(d, "summary.json")))
    st = S.get("player_start")
    if not epgames.is_bm(g):
        return st
    try:
        ents = json.load(open(os.path.join(d, "_ents.json")))
        seeds = json.load(open(os.path.join(d, "numbers.json")))["walk"]["seeds"]
    except (OSError, KeyError, ValueError):
        return st
    starts = [e for e in ents if e.get("classname") == "info_player_start"]
    ok = [e for e, sd in zip(starts, seeds) if sd.get("found_floor")]
    pick = next((e for e in ok if int(e.get("spawnflags") or 0) & 1), ok[0] if ok else None)
    if not pick:
        return st
    return {"classname": "info_player_start", "origin_src": [float(x) for x in pick.get("origin", "0 0 0").split()],
            "angles_src": [float(x) for x in (pick.get("angles") or "0 0 0").split()], "picked": "Black Mesa start rule"}


def step_place(g, name, root, d, lg):
    w = json.load(open(os.path.join(d, "walk_floors_walls.json")))
    fl = w["walk"]["main_floors"] or w["walk_jump"]["main_floors"]
    ps = player_start(g, d)
    st = ps["origin_src"] if ps else None
    st_local = [round(-st[1] * INCH, 2), round(st[0] * INCH, 2), round(st[2] * INCH, 2)] if st else None
    tops = [f["top_m"] for f in fl] or ([st_local[2]] if st_local else [0.0])
    nb = mapsglb.glb_numbers(os.path.join(d, name + "_full.glb"))
    lo, hi = nb["bounds_gta_local_m"]
    z = round(FLOOR_Z - min(tops), 2)
    shared = [round(450 - (lo[0] + hi[0]) / 2, 1), round(7760 - (lo[1] + hi[1]) / 2, 1), z]
    try:   # a map made again keeps the place it has (AUTOPIPE_SAME_PLACE: its earlier ws_place.json)
        was = json.load(open(os.environ["AUTOPIPE_SAME_PLACE"], encoding="utf-8")); was = was if was.get("map") == name and len(was["design_at"]) == 3 else None
    except (KeyError, OSError, ValueError, TypeError):
        was = None
    own = was.get("own_spot") or {"at": None} if was else spots.find(g, name, lo, hi)
    P = {"map": name, "game": g, "bounds_gta_local_m": [[round(v, 2) for v in lo], [round(v, 2) for v in hi]],
         "size_m": [round(hi[k] - lo[k], 1) for k in range(3)], "lowest_walked_floor_local_m": min(tops),
         "floors_from": "walk" if w["walk"]["main_floors"] else "walk_jump" if fl else "player start (no walked floor)",
         "player_start_gta_local_m": st_local, "shared_spot_at": shared,
         "shared_spot_rule": "DESIGN-MAPS 3.1, as all HL2 maps: map middle at (450, 7760), lowest walked floor at GTA z 4.4",
         "own_spot": own, "design_at": own["at"] + [z] if own.get("at") else shared,
         "design_at_from": "own spot (spots.py)" if own.get("at") else "shared HL2 spot (no own spot fits: see own_spot.why)"}
    if was:
        P["design_at"], P["design_at_from"] = was["design_at"], was.get("design_at_from", "") + (", as before" if "as before" not in was.get("design_at_from", "") else "")
        P["player_start_gta_local_m"] = was.get("player_start_gta_local_m") or st_local
        for k in ("place", "raised_m"):
            if k in was: P[k] = was[k]
        json.dump(P, open(os.path.join(d, "ws_place.json"), "w"), indent=1)
        print(json.dumps({k: P[k] for k in ("size_m", "design_at", "design_at_from")}))
        return 0, 0, 0
    if not own.get("at"):   # taken by other maps (only one is shown at a time), or too wide for the box: place.py's rules
        import place
        r = P["place"] = place.choose(lo, hi, st_local, place.land(spots), floor=min(tops))
        if r["at"]:
            P["design_at"] = r["at"]; P["design_at_from"] = "place.py: " + r["mode"]
        if r.get("start") and st_local and "outside the map" in r["why"]:
            P["player_start_gta_local_m"] = [round(r["start"][k] - r["at"][k], 2) for k in range(3)]
    # nothing drawn under the game's sea (cellars, canals, pits); a map with a sea of its own gets its height in the fix step instead
    up = min(FLOOR_Z - lo[2], 499 - (P["player_start_gta_local_m"] or [0, 0, hi[2]])[2])
    if up > P["design_at"][2] + .5:
        P["raised_m"] = round(up - P["design_at"][2], 2); P["design_at"] = P["design_at"][:2] + [round(up, 2)]
    json.dump(P, open(os.path.join(d, "ws_place.json"), "w"), indent=1)
    print(json.dumps({k: P[k] for k in ("size_m", "design_at", "design_at_from")}))
    return 0, 0, 0


def step_build(g, name, root, d, lg):
    z = json.load(open(os.path.join(d, "ws_place.json")))["design_at"][2]
    return jobrun.run([PY, "-I", "-B", os.path.join(HERE, "bspmount_ws"), map_arg(g, name), os.path.join(root, "_build"), "--nosky",
                       "--noprops", "--water-auto", "--inland-at-z", str(z)] + gameargs(g), lg("build"), PY_MB, cwd=HERE)


def step_fix(g, name, root, d, lg):
    return jobrun.run([PY, "-I", "-B", os.path.join(HERE, "fix_ws.py"), g, name], lg("fix"), PY_MB, cwd=HERE)


def plain_preview(d, name, r):
    """drawpic.py made no picture: a plain grey one. The map is listed all the same."""
    import numpy as np
    from hl2mount.vtf import png_bytes
    a = np.full((256, 256, 3), 70, np.uint8); a[96:160, 96:160] = 110
    open(os.path.join(d, "preview_256.png"), "wb").write(png_bytes(np.ascontiguousarray(a)))
    open(os.path.join(d, "preview_left_out.txt"), "w").write("drawpic rc %s, peak %s MB\n" % (r[0], r[2]))
    return 0, r[1], r[2]


def step_preview(g, name, root, d, lg, glb=None):
    glb = glb or name + "_full_v2.glb"
    r = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "drawpic.py"), "map", d, glb], lg("preview"), PY_MB, cwd=HERE, cpu_s=300)
    return plain_preview(d, name, r) if r[0] else r


def step_ground(g, name, root, d, lg):
    """A map whose addon makes its ground by code: endless ground of our own round its start area (ground.py). Others: nothing."""
    import ground
    item = epgames.game_dirs(g)[0]
    files = [os.path.relpath(os.path.join(a, f), item) for a, _, fs in os.walk(os.path.join(item, "lua")) for f in fs] if epgames.gmod_item(g) else []
    if not ground.is_endless(files):
        return 0, 0, 0
    t = time.time(); P = json.load(open(os.path.join(d, "ws_place.json"))); w, h = P["size_m"][:2]
    ground.write(d, name, (min(max(w, 60), 200), min(max(h, 60), 200)))   # flat: 60 m at least to arrive on, 200 m at most (hills begin in the first tile)
    P["endless"] = {"tile": 256.0, "period": 4, "ground": name + ".rground", "empty": max(w, h) < 20}; json.dump(P, open(os.path.join(d, "ws_place.json"), "w"), indent=1)
    print(name, "endless ground written")
    return 0, round(time.time() - t, 1), 0


def step_info(g, name, root, d, lg):
    P = json.load(open(os.path.join(d, "ws_place.json")))
    fix = json.load(open(os.path.join(d, "fix.json")))
    S = json.load(open(os.path.join(d, "summary.json")))
    B = json.load(open(os.path.join(root, "_build", name, "summary.json")))
    mats = json.load(open(os.path.join(root, "_build", name, "materials.json")))
    props = json.load(open(os.path.join(d, "props.json")))
    draw = os.path.join(d, name + "_full_v2.glb")
    nb = mapsglb.glb_numbers(draw)
    at = fix["use"]["at"][:3]
    lo, hi = nb["bounds_gta_local_m"]
    gr = mapsglb.Ground(d)
    st = P["player_start_gta_local_m"]
    spot = how = moved = None
    if st:
        (sx, sy, sz), how, moved = gr.spot(st)
        spot = [round(at[0] + sx, 2), round(at[1] + sy, 2), round(at[2] + sz, 2)]
    heading = (player_start(g, d) or {}).get("angles_src", [0, 0, 0])[1] % 360
    if (P.get("endless") or {}).get("empty"):   # nothing but an invisible box, its spawn anywhere in it: you start in the middle of the ground
        at = [-150.4, 7756.4, FLOOR_Z]; spot, how, moved = list(at), "the middle of the endless ground", 0.0
    miss_vmt = sorted(m["vmt"] or "materials/%s.vmt" % m["name"].lower() for m in mats.values() if not m["vmt"])
    miss_tex = sorted(m["texture"] for m in mats.values() if m["texture"] and not m["texture_found"])
    prop_fail = {m: r.get("error") for m, r in props["models"].items() if not r.get("glb")}
    rel = lambda p: os.path.relpath(p, OUT).replace(os.sep, "/")
    I = {"map": name, "game": g, "made": time.strftime("%d %b %H:%M"), "source": S["source"],
         "search_order": "PAK lump, " + ", ".join(epgames.search_names(g)) + " (loose files, then VPKs; read only)",
         "files_from_pass1": S["files_from"], "files_from_build": B["files_from"],
         "draw": rel(draw), "picture": rel(os.path.join(d, "preview_256.png")),
         "gpu_mb": round(nb["gpu_mib"], 1), "budget_700_ok": nb["gpu_mib"] < 700,
         "numbers": {k: (round(v, 2) if isinstance(v, float) else v) for k, v in nb.items() if k != "bounds_gta_local_m"},
         "file_mb": round(os.path.getsize(draw) / 1e6, 1),
         "at": at, "at_from": P["design_at_from"] + ("; z: hl2fix sea rule" if fix["placement"].get("changed") else ""),
         "shared_spot_at": P["shared_spot_at"], "own_spot": P["own_spot"],
         "drawn_box_gta_world_m": [[round(at[k] + lo[k], 1) for k in range(3)], [round(at[k] + hi[k], 1) for k in range(3)]],
         "size_m": [round(hi[k] - lo[k]) for k in range(3)],
         "start": spot + [round(heading, 1)] if spot else None, "start_how": how, "start_moved_m": round(moved, 2) if moved is not None else None,
         "fix": {"unchanged": fix["unchanged"], "left_out": fix["left_out"]},
         "missing": {"materials_without_vmt": miss_vmt, "textures_not_found": miss_tex, "prop_models_failed": prop_fail}}
    json.dump(I, open(os.path.join(d, name + ".ep.json"), "w"), indent=1)
    print(json.dumps({k: I[k] for k in ("gpu_mb", "file_mb", "at", "start", "start_how", "size_m")}))
    return 0, 0, 0


STEPS = [("convert", step_convert), ("finish", step_finish), ("place", step_place), ("build", step_build), ("fix", step_fix), ("ground", step_ground),
         ("preview", step_preview), ("info", step_info)]

if __name__ == "__main__":
    g, name = sys.argv[1], sys.argv[2]
    assert epgames.valid(g)
    want = sys.argv[3:] or [k for k, _ in STEPS]
    root = os.path.join(OUT, g)
    d = os.path.join(root, name)
    assert inside(d, OUT_ROOT) and inside(root, OUT_ROOT)
    os.makedirs(LOGS, exist_ok=True)
    lg = lambda k: os.path.join(LOGS, "%s.%s.txt" % (name, k))
    t = os.path.join(d, "ep_times.json")
    times = {}
    for k, f in STEPS:
        if k not in want:
            continue
        rc, s, peak = f(g, name, root, d, lg)
        times[k] = {"rc": rc, "s": s, "peak_mb": peak}
        print("%s %s: rc %s, %s s, peak %s MB" % (name, k, rc, s, peak), flush=True)
        if rc:
            break
    old = json.load(open(t)) if os.path.isfile(t) else {}
    old.update(times)
    if os.path.isdir(d):
        json.dump(old, open(t, "w"), indent=1)
    sys.exit(1 if any(v["rc"] for v in times.values()) else 0)
