"""The living-map files of one converted map, each on its own: python -I living.py <key> <map> [parts ents sounds env nav water steps scenes] [--glb FILE] [--out DIR]
Writes <map>.ents.json, .sounds.json, .env.json, .nav.json, .water.json, .steps.json (and .rsteps), .scenes.json (its people: mappeople.py) beside the drawn glb. A step that fails writes nothing and says why; the others go on."""
import glob, hashlib, json, os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import numpy as np
import breaks, epgames, entsjson, glbparts, mapenv, mapnav, mapsounds, mapwater, skyshare, jobrun
from bspmount_ws import parts, things
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, find_map
from bspmount_ws.nums import floats
from hl2mount.convert import OUT_ROOT, inside
AG = os.path.dirname(HERE)
PY = sys.executable
TOOL = {"ents": 3, "sounds": 2, "env": 2, "nav": 1, "water": 1, "steps": 2, "scenes": 1}   # one more when a file's content rule changes: refresh.py makes the older ones again


def state(d, name):
    p = os.path.join(d, name + ".living.json")
    try:
        return json.load(open(p, encoding="utf-8"))
    except (OSError, ValueError):
        return {"files": {}}


class Alone:
    """living.json is read, changed and written by several steps, which may run at the same time: one after the other here."""

    def __init__(self, name):
        import msvcrt
        d = jobrun.work(HERE); os.makedirs(d, exist_ok=True)
        self.p, self.m = os.path.join(d, name + ".living.lock"), msvcrt

    def __enter__(self):
        self.f = open(self.p, "a+b"); self.f.seek(0)
        for i in range(6):   # each try waits 10 seconds
            try:
                self.m.locking(self.f.fileno(), self.m.LK_LOCK, 1); break
            except OSError:
                pass

    def __exit__(self, *x):
        self.f.close()   # lets go of it


ORDER = ("ents", "sounds", "env", "water", "nav", "steps")   # as they were made one by one: the same file whoever comes first


def save_state(d, name, st):
    st = {k: st[k] for k in sorted(st, key=lambda k: ("files", "bsp_sha", "props").index(k) if k in ("files", "bsp_sha", "props") else 9)}
    f = st.get("files", {}); st["files"] = {k: f[k] for k in sorted(f, key=lambda k: ORDER.index(k) if k in ORDER else 9)}
    entsjson.write(os.path.join(d, name + ".living.json"), st)


def missing(d, name, glb):
    """Which small files this map still needs. A file that is there but not in living.json is the player's own: not ours to make."""
    st = state(d, name); f = st.get("files", {}); out = []
    for k in TOOL:
        there = os.path.isfile(os.path.join(d, "%s.%s.json" % (name, k)))
        if there and k not in f:
            continue
        if f.get(k, {}).get("tool") != TOOL[k] or (not there and not f[k].get("failed")) or (k == "ents" and f[k].get("glb") != glb) or (k == "steps" and f[k].get("floor") != floor_mark(d, name)):
            out.append(k)
    if "steps" in out and not floor_mark(d, name):
        out.remove("steps")   # nothing to walk on
    if "scenes" in out and not people_on():
        out.remove("scenes")
    return out


def people_on():
    return os.environ.get("RYKERS_PEOPLE", "1").strip() != "0"


def floor_mark(d, name):
    """The last 4 bytes of the map's floor (its checksum): what .rsteps was made for. None: no floor"""
    try:
        with open(os.path.join(d, name + ".rfloor"), "rb") as f:
            f.seek(-4, 2); return f.read(4).hex()
    except OSError:
        return None


def light_lines(path, name, E):
    """{entity index: line}: from the note lights.py leaves beside its file; a map lit before that note existed: the lines are worked out
    again and used only when they are the ones in its file (one edited by hand keeps its lights and has none tied)"""
    p = path + ".ents"
    if os.path.isfile(p):
        return {int(k): v for k, v in json.load(open(p)).items()}
    if not os.path.isfile(path):
        return {}
    import importlib.util
    s = importlib.util.spec_from_file_location("lights", os.path.join(AG, "maplights", "lights.py")); L = importlib.util.module_from_spec(s); s.loader.exec_module(L)
    L.map_folder = lambda n, r: (os.path.dirname(path), None); L.entities = lambda n, f, i: (E, "x")
    mine = [l.split() for l in open(path, encoding="ascii", errors="replace") if l.startswith(("point ", "spot "))]
    for boxes in (L.dropped_boxes, lambda f: []):
        L.dropped_boxes = boxes
        try:
            c, text = L.one_map(name, "x/x.glb")
        except (OSError, ValueError, KeyError):
            continue
        if [l.split() for l in text.split("\n") if l.startswith(("point ", "spot "))] == mine:
            return c["whose"]
    return {}


def main(key, name, want, glb, out):
    dirs = epgames.game_dirs(key)
    data, where = find_map(name, dirs)
    if data is None:
        sys.exit("map not found")
    if not inside(out, OUT_ROOT):
        sys.exit("refusing to write outside " + OUT_ROOT)
    bsp = BSP(data, name).load(); E = bsp.entities()
    h = hashlib.sha256()
    for i in range(0, len(data), 1 << 24): h.update(data[i:i + (1 << 24)])
    fs = FileSystem(lambda s: None); fs.add_zip(bsp.pak(), "pak")
    for d in dirs: fs.add_game(d)
    E = things.dress(bsp, fs)
    res, bad = {}, 0
    seen = []

    def broken():
        """what breaks; None when its data can't be read: the map then goes on without breaking"""
        if not seen:
            try:
                seen.append(breaks.Scan(bsp, E, fs))
            except Exception as e:
                seen.append(None); print("breaks: %s: %s" % (type(e).__name__, e))
        return seen[0]
    base = os.path.join(out, name)

    def step(k, f):
        nonlocal bad
        if want and k not in want: return
        t = time.perf_counter()
        try:
            res[k] = f()
        except Exception as e:
            bad += 1; res[k] = {"failed": "%s: %s" % (type(e).__name__, str(e)[:300])}
        res[k]["s"] = round(time.perf_counter() - t, 1)

    def ents():
        j = glbparts.head(glb)[0] if glb else {}
        drawn = set(glbparts.part_ids(j, True)) if "rykers_parts" in (j.get("extras") or {}) else None
        doc = entsjson.build(bsp, name, h.hexdigest(), drawn, light_lines(base + ".lights.txt", name, E), broken(), breaks.have(j))
        b = doc.get("breaks") or {"kinds": [], "pieces": []}; n = {"breakable": sum(e.get("brk", {}).get("hp", 0) > 0 for e in doc["ents"]), "kinds": len(b["kinds"]), "pieces": len(b["pieces"]), "drawn": sum(p["part"] > 0 for p in b["pieces"])}
        return dict(doc["counts"], breaks=n, bytes=entsjson.write(base + ".ents.json", doc))

    said = []   # what the unpacker of packed sounds said

    def finish(M, doc):
        lst = M.leftovers(os.path.join(jobrun.work(HERE), "logs", "aud_%s_%d" % (name, os.getpid())))
        if lst:
            jobrun.run([PY, "-I", "-B", os.path.join(HERE, "mapsounds_dec.py"), lst], lst[:-5] + ".log", 2048)
            said[:] = [l.strip() for l in open(lst[:-5] + ".log", encoding="utf-8", errors="replace") if l.startswith(("SOUNDS done", "This Windows", "stopped:"))]
            for p in glob.glob(os.path.join(glob.escape(os.path.dirname(lst)), "*")):
                if not p.endswith(".log"): os.remove(p)
        return mapsounds.drop_missing(doc, M.dir)

    def sounds():
        n = mapsounds.add_sound_vpks(fs, dirs)
        M = mapsounds.Maker(fs, name, OUT_ROOT); doc = M.all(E, broken().sounds() if broken() else ()); gone = finish(M, doc)
        entsjson.write(base + ".sounds.json", doc); mapsounds.trim(M.dir)
        return {"sound_vpks": n, "sounds": len(doc["sounds"]), "scapes": len(doc["scapes"]), "packed": len(M.todo), "unpack": said, "not_read": gone, "not_found": len(M.miss), "first_not_found": sorted(M.miss)[:12]}

    def env():
        sky = any(int(t["flags"]) & 6 for t in bsp.texinfo[np.unique(bsp.faces["texinfo"][bsp.faces["texinfo"] >= 0])])
        inf = {"cell": 254} if any(os.path.isdir(os.path.join(d, "lua", "infmap")) for d in dirs) else None
        seen, xen = None, False
        try:   # only for the hour: without it the map is as good as before
            xen = mapenv.is_xen(bsp); seen = skyshare.of(bsp, E)
        except Exception as e:
            print("open sky: not measured: %s: %s" % (type(e).__name__, e))
        doc = mapenv.build(E, bool(sky), inf, seen, xen)
        entsjson.write(base + ".env.json", doc)
        return {k: doc[k] for k in ("weather", "hour", "minute", "why", "open_sky") if k in doc}

    def nav():
        sys.path.insert(2, os.path.join(AG, "colmount", "tools"))
        floor, fp = None, base + ".rfloor"
        if os.path.isfile(fp):
            import mapfloor
            r = mapfloor.read(fp); V = np.asarray(r["verts"], float) - np.array(r["shift"], float)
            floor = (np.stack([-V[:, 1], V[:, 0], V[:, 2]], 1), r["tris"].astype(np.int64), None)
        st = [mapnav.P(*floats(e.get("origin"))) for e in E if e.get("classname", "").startswith(("info_player_", "info_landmark", "info_teleport_dest"))]
        doc, why = mapnav.build(name, E, fs.read, floor, st)
        if len(doc["points"]) < 2:
            raise ValueError("no walk points: " + "; ".join(why + ["the map has none and its floor gave none"]))
        entsjson.write(base + ".nav.json", doc)
        return {"from": doc["from"], "points": len(doc["points"]), "links": len(doc["links"]), "notes": why}

    def water():
        doc = mapwater.build(bsp, name, h.hexdigest(), os.path.dirname(glb) if glb else out)
        return dict(doc["counts"], bytes=entsjson.write(base + ".water.json", doc))

    def steps():   # after the floor
        sys.path.insert(2, os.path.join(AG, "colmount", "tools"))
        import mapsteps
        mapsounds.add_sound_vpks(fs, dirs)
        M = mapsounds.Maker(fs, name, OUT_ROOT)
        b, doc, st = mapsteps.build(fs, bsp, E, base, M, mapsounds.blocks, mapsounds.text); gone = finish(M, doc)
        mapsteps.write(base + ".rsteps", b); entsjson.write(base + ".steps.json", doc); mapsounds.trim(M.dir)
        fl = {f for s in doc["sounds"].values() for f in s["files"]}
        return dict(st, sounds=len(doc["sounds"]), files=len(fl), sound_mb=round(sum(os.path.getsize(os.path.join(M.dir, f)) for f in fl) / 1048576, 2), not_read=gone, not_found=len(M.miss), first_not_found=sorted(M.miss)[:8])

    def scenes():
        import mappeople   # here: whatever is wrong with it, only the people stay away
        return mappeople.make(E, fs, dirs, name, h.hexdigest(), base + ".scenes.json")
    v3 = base + "_full_v3.glb"   # always a new file: a glb that maps.txt lists already is never touched

    def part_nodes():
        r = glbparts.finish(glb, v3, parts.assign(E).values())
        t = time.perf_counter()
        try:   # the pieces of what breaks: without them the map is as good as before
            r["breaks"] = breaks.put(v3, breaks.models(broken(), fs, key, os.path.dirname(out))) if broken() else {}
        except Exception as e:
            r["breaks"] = {"failed": "%s: %s" % (type(e).__name__, str(e)[:300])}
        r["breaks"]["s"] = round(time.perf_counter() - t, 1)
        return r
    step("parts", part_nodes)
    for k, f in (("ents", ents), ("sounds", sounds), ("env", env), ("nav", nav), ("water", water), ("steps", steps), ("scenes", scenes)):
        if k != "scenes" or people_on(): step(k, f)
    new = {}
    for k in TOOL:
        if k in res:
            new[k] = {"tool": TOOL[k], "at": time.strftime("%Y-%m-%d %H:%M"), **({"glb": os.path.basename(glb or "")} if k == "ents" else {"floor": floor_mark(out, name)} if k == "steps" else {}), **({"failed": res[k]["failed"]} if "failed" in res[k] else {})}
    pj, lost = os.path.join(out, "props.json"), None
    if os.path.isfile(pj):   # props whose model isn't in anything this PC has mounted: the map page can say so
        p = json.load(open(pj, encoding="utf-8")); I = p.get("instances", [])
        gone = [i["model"] for i in I if not p["models"].get(i.get("look") or i["model"], {}).get("glb")]   # as finish_ws.py draws them: "ok" is false for a normal of length 0.98, too
        lost = {"all": len(I), "missing": len(gone), "missing_models": len(set(gone))}; res["props"] = lost
    with Alone("%s_%s" % (hashlib.sha1(os.path.abspath(out).encode()).hexdigest()[:10], name)):
        st = state(out, name); st.setdefault("files", {}).update(new); st["bsp_sha"] = h.hexdigest()
        if lost is not None: st["props"] = lost
        save_state(out, name, st)
    print(json.dumps(res)); return bad


if __name__ == "__main__":
    a = sys.argv[1:]; o = {}
    for k in ("--glb", "--out"):
        if k in a: i = a.index(k); o[k] = os.path.abspath(a[i + 1]); del a[i:i + 2]
    assert epgames.valid(a[0])
    d = o.get("--out") or (os.path.dirname(o["--glb"]) if "--glb" in o else os.path.join(OUT_ROOT, a[0], a[1]))
    sys.exit(1 if main(a[0], a[1], a[2:], o.get("--glb"), d) else 0)
