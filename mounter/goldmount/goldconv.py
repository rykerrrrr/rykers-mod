"""goldconv: one GoldSource map -> the files a mounted Source map has (GOLD-FORMAT.md). Steam folders are only read.
  python -I goldconv.py <game key> <map> [--out DIR] [--anim] [--no-clip] [--no-preview] [--spots]
  python -I goldconv.py --list                      every game found, with its maps
DIR (default ..\\out) is the folder the mesh loader reads from; files go to DIR\\gold\\<game key>\\<map>\\. The last line printed is one JSON object."""
import ctypes, hashlib, json, math, os, sys, time, zlib
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import numpy as np
import goldbsp as gb, goldfloor, goldlamps, goldworld, gltf, pics
VERSION, FLOOR_Z = 1, 4.4
SIDES = ("rt", "bk", "lf", "ft", "up", "dn")


def put(path, data):
    with open(path + ".new", "wb") as f: f.write(data)
    os.replace(path + ".new", path)


def sky(b, F, folder, log):
    n = next((e.get("skyname", "") for e in b.ents if e.get("classname") == "worldspawn"), "").strip() or "desert"; n = os.path.basename(n.replace("\\", "/")).lower(); out = {"name": n, "files": {}, "missing": []}
    if not any(goldworld.is_sky(t["name"]) for t in b.tex): return {"name": None, "files": {}, "missing": []}
    os.makedirs(folder, exist_ok=True)
    for s in SIDES:
        f = "%s_%s.png" % (gb.safe(n), s); p = os.path.join(folder, f)
        if not os.path.isfile(p):
            for ext, rd in ((".tga", pics.tga), (".bmp", pics.bmp)):
                d = F.read("gfx/env/" + n + s + ext)
                if d is None: continue
                try: put(p, pics.png(pics.shrink(rd(d), 1024))); break
                except Exception as e: log("sky %s%s%s: %s" % (n, s, ext, e))
        if os.path.isfile(p): out["files"][s] = "../_sky/" + f
        else: out["missing"].append(s)
    return out


def waters(b):
    """The world's own water: convex pieces, boxes side by side joined"""
    L = []
    for con, leaf, c in b.cells(0, 0, lambda c: c in goldworld.LIQUID):
        P = np.array([p for _, _, q in c for p in q]); lo, hi = P.min(0), P.max(0); box = all(max(abs(x) for x in n) > 0.9999 for n, _, _ in c); L.append([con, box, lo, hi, c])
    go = True
    while go and len(L) < 1500:
        go = False
        for i in range(len(L)):
            if L[i] is None or not L[i][1]: continue
            for k in range(i + 1, len(L)):
                if L[k] is None or not L[k][1] or L[i][0] != L[k][0]: continue
                a, z, u, v = L[i][2], L[i][3], L[k][2], L[k][3]; same = (np.abs(a - u) < 0.1) & (np.abs(z - v) < 0.1); ax = np.nonzero(~same)[0]
                if len(ax) == 1 and (abs(z[ax[0]] - u[ax[0]]) < 0.1 or abs(v[ax[0]] - a[ax[0]]) < 0.1): lo, hi = np.minimum(a, u), np.maximum(z, v); L[i] = [L[i][0], True, lo, hi, gb.box_cell(lo, hi)]; L[k] = None; go = True
        L = [x for x in L if x is not None]
    out = {}
    for con, _, lo, hi, c in L:
        s = gb.shape(c)
        if s: x = out.setdefault((con, round(float(hi[2]))), {"what": goldworld.LIQUID[con], "id": None, "top": round(float(hi[2]) * gb.UNIT, 3), "vol": []}); x["vol"].append(s)
    return list(out.values())


def sea(b, W, floors):
    """The map's own low water on the game's sea, if that floods nothing: (height in map units or None, why). floors: up-facing triangles (GTA metres)"""
    tops = {}
    for fi, con in W.liquid:
        if con != gb.WATER or b.normal(fi)[2] < 0.9: continue
        P = b.points(fi); a = np.linalg.norm(np.cross(P - P[0], np.roll(P, -1, 0) - P[0]).sum(0)) / 2 * gb.UNIT ** 2; z = round(float(P[:, 2].mean())); tops[z] = tops.get(z, 0) + a
    if not tops: return None, "no water of its own"
    z = min(tops); a = tops[z]
    if a < 150: return None, "its lowest water is only %.0f m2" % a
    low = min(float(m) for m in b.models[0].mins[2:3]); c = floors.mean(1); area = np.linalg.norm(np.cross(floors[:, 1] - floors[:, 0], floors[:, 2] - floors[:, 0]), axis=1) / 2; under = c[:, 2] < z * gb.UNIT - 0.3
    if under.any():
        q = np.stack([c[under][:, 1], -c[under][:, 0], c[under][:, 2]], 1) / gb.UNIT + [0, 0, 2]; dry = ~np.isin(b.contents_many(q), list(goldworld.LIQUID)); wet = float(area[under][dry].sum())
        if wet > max(4.0, 0.02 * a): return None, "%.0f m2 of dry floor lies under its water's height" % wet
    return z, "its own water (%.0f m2) lies on the sea" % a


def place(lo, hi, start, sea_z, use_spots):
    """Where it stands: the lowest drawn point above the waves, or its water on the sea; the free spot nearest the usual one"""
    if use_spots:
        import place as pl
        ag = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
        class S: AG = ag
        try: land = pl.land(S)
        except Exception: land = []      # not on this machine: only the box round the map is used
        r = pl.choose(lo, hi, start, land, own_sea=sea_z is not None, floor=FLOOR_Z + sea_z if sea_z is not None else None)
        if r["at"]: return r["at"], r["mode"]
    return [round(450 - (lo[0] + hi[0]) / 2, 1), round(7760 - (lo[1] + hi[1]) / 2, 1), round((-sea_z if sea_z is not None else FLOOR_Z - lo[2]), 2)], "middle"


def start_of(b, G, lo, hi):
    """Feet, heading, class: the first start that has a floor; else the biggest floor"""
    order = ["info_player_start", "info_player_coop", "info_player_deathmatch", "info_player_dm2", "info_ctfspawn", "info_landmark"]; got = None
    for c in order:
        for e in b.ents:
            if e.get("classname") != c or not e.get("origin"): continue
            p = gb.xyz(gb.vec(e["origin"])); f = G.under(p[0], p[1], p[2]); h = round(gb.angles(e)[1] % 360, 1)
            if f is not None and p[2] - f < 40: return {"pos": gb.r([p[0], p[1], f], 3), "heading": h, "class": c, "how": "on its floor"}
            got = got or {"pos": gb.r([p[0], p[1], p[2] - 0.91], 3), "heading": h, "class": c, "how": "no floor under it"}
    if got: return got
    t = G.t; a = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1); p = t[int(np.argmax(a))].mean(0) if len(t) else (np.array(lo) + hi) / 2
    return {"pos": gb.r(p, 3), "heading": 0, "class": None, "how": "the biggest floor"}


def convert(g, name, out, anim=False, clip=True, preview=True, spots=False, F=None, log=print):
    T0 = time.perf_counter(); sec = {}; t = [T0]
    def lap(k): n = time.perf_counter(); sec[k] = round(n - t[0], 2); t[0] = n
    path = g.maps()[name.lower()]; data = open(path, "rb").read(); b = gb.BSP(data, name.lower()); F = F or gb.Files(g); m = gb.safe(name); d = os.path.join(out, "gold", g.key, m); os.makedirs(d, exist_ok=True); base = os.path.join(d, m); lap("read")
    W = goldworld.World(b, F, log, anim); W.gather(); lap("faces")
    crc = zlib.crc32(data) & 0xFFFFFFFF; col = goldfloor.build(b, g.key, base + ".rfloor", base + ".rparts", crc, len(data), log, clip); G = goldfloor.Ground(base + ".rfloor", base + ".rparts"); lap("collision")
    wt = waters(b); up = G.world; n = np.cross(up[:, 1] - up[:, 0], up[:, 2] - up[:, 0]); up = up[n[:, 2] > 0.6 * np.linalg.norm(n, axis=1)]; sz, why = sea(b, W, up); gone = W.add_water([] if sz is None else [sz]); lap("water")
    W.bake(); lap("light"); st = W.write(base + "_full_v3.glb"); lap("glb"); lamps, whose = goldlamps.write(b, W.T, F, base + ".lights.txt"); put(base + ".lights.txt.ents", json.dumps(whose).encode()); lap("lamps")
    lo, hi = W.box; start = start_of(b, G, lo, hi); at, how = place(list(lo), list(hi), start["pos"], None if sz is None else sz * gb.UNIT, spots)
    be = []
    for i, e in enumerate(b.ents):
        mi = gb.model_of(e)
        if not 0 < mi < len(b.models): continue
        M = b.models[mi]; o = np.array(gb.vec(e.get("origin"))); A, Z = (M.mins + o) * gb.UNIT, (M.maxs + o) * gb.UNIT; pid = W.parts.get(i)
        be.append({"id": i, "class": e.get("classname", "").lower(), "model": mi, "part": pid, "drawn": gb.draws(e.get("classname", "").lower()) and i not in W.hidden and (pid is None or any(W.moving.get(pid, {}).values())),
                   "lo": gb.r([-Z[1], A[0], A[2]], 3), "hi": gb.r([-A[1], Z[0], Z[2]], 3), "origin": gb.xyz(o), "render": {"mode": int(gb.num(e, "rendermode")), "amt": int(gb.num(e, "renderamt")), "color": [int(c) for c in gb.vec(e.get("rendercolor"))], "fx": int(gb.num(e, "renderfx"))},
                   "solid": goldfloor.solid_ent(e), "skins": 1 + ((pid, 1) in W.var)})
    for i, e in enumerate(b.ents):
        s = int(gb.num(e, "skin")); mi = gb.model_of(e)
        if 0 < mi < len(b.models) and s in goldworld.LIQUID and e.get("classname", "").lower() != "func_illusionary": v = b.model_shapes(mi, gb.vec(e.get("origin"))); wt.append({"what": goldworld.LIQUID[s], "id": i, "top": max((x["hi"][2] for x in v), default=0), "vol": v})
    lad = [{"id": i, "vol": b.model_shapes(gb.model_of(e), gb.vec(e.get("origin")))} for i, e in enumerate(b.ents) if 0 < gb.model_of(e) < len(b.models) and (e.get("classname", "").lower() == "func_ladder" or gb.num(e, "skin") == -16)]
    tx = {}
    for k, v in W.info.items():
        w, h = next(((x["w"], x["h"]) for x in b.tex if x["name"].lower() == k.lower()), (0, 0)); fr = W.frames(k); tx[k] = {"from": W.T.where(k) or "missing", "size": [w, h], "kind": v["kind"], "frames": len(fr), **({"names": fr} if len(fr) > 1 else {}), "alt": len(W.frames(k, True)) if W.frames(k, True) != fr else 0}
    size = [round(float(x)) for x in hi - lo]; rel = "gold/%s/%s/" % (g.key, m); s = start["pos"]
    line = "map %s|%s|%s|-|%s|%.1f|%.1f %.1f %.2f|%.2f %.2f %.2f %g|-|0|%d %d %d" % (g.listed(name), g.key.replace("_", ""), rel + m + "_full_v3.glb", rel + "preview_256.png", max(st["gpu_mb"], 0.1), *at, *(round(at[k] + s[k], 2) for k in range(3)), start["heading"], *size)
    J = {"format": "RYKERS GOLD WORLD", "version": VERSION, "map": m, "listed": g.listed(name), "game": g.key, "title": g.title, "bsp_sha": hashlib.sha256(data).hexdigest(), "glb": m + "_full_v3.glb", "place": {"at": at, "why": why, "spot": how, "water_left_out": gone}, "start": start, "size_m": size, "line": line,
         "sky": sky(b, F, os.path.join(out, "gold", g.key, "_sky"), log), "sun": goldlamps.sun(b), "brush_ents": be, "water": wt, "ladders": lad, "textures": tx, "light": st.pop("light", {}), "lamps": lamps, "collision": col, "counts": st, "notes": b.notes, "seconds": sec}
    if preview:
        import goldview
        put(os.path.join(d, "preview_256.png"), pics.png(goldview.Scene(base + "_full_v3.glb").top(256))); lap("preview")
    J["light"]["pages"] = W.check_pages(); lap("check"); sec["all"] = round(time.perf_counter() - T0, 2); put(base + ".world.json", json.dumps(J, separators=(",", ":")).encode()); return J, d


def main(a):
    ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x40)
    if "--list" in a: print(json.dumps([{"key": g.key, "title": g.title, "dir": g.dir, "maps": len(g.maps()), "startmap": g.lib.get("startmap")} for g in gb.games()], indent=1)); return 0
    out = os.path.abspath(a[a.index("--out") + 1]) if "--out" in a else os.path.join(os.path.dirname(HERE), "out")
    low = os.path.normcase(os.path.realpath(out))
    if "steamapps" in low: sys.exit("refusing to write into a Steam folder")
    g = gb.game(a[0]); J, d = convert(g, a[1], out, "--anim" in a, "--no-clip" not in a, "--no-preview" not in a, "--spots" in a)
    s, bad = gltf.validate(os.path.join(d, J["glb"])); files = sum(os.path.getsize(os.path.join(d, f)) for f in os.listdir(d))
    print(json.dumps({"map": J["map"], "dir": d, "mb": round(files / 1e6, 1), "counts": J["counts"], "light": J["light"], "collision": J["collision"], "place": J["place"], "start": J["start"], "lamps": J["lamps"], "sky": J["sky"]["name"], "sky_missing": J["sky"]["missing"], "missing_textures": [k for k, v in J["textures"].items() if v["from"] == "missing"], "bad": bad[:5], "seconds": J["seconds"]}))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
