"""refresh.py: old maps get what a newer converter adds, a piece at a time. Only what is missing or from an older tool is made.
  python -I refresh.py [--only a,b] [--max N] [--dry-run]     the small files beside each listed glb (.ents.json, .sounds.json, .env.json, .nav.json):
                                                              seconds a map; a list, a glb, a floor or a light file is never touched
  python -I refresh.py --glb [--only ..] [--max N]            also a new glb (doors the right way, moving parts) under a free name beside the old one
  python -I refresh.py --grass N [--only a,b]                 also a glb with N of a hundred tufts of grass (0: none) beside the old one, from the old one: 3 s a map
  python -I refresh.py --cutouts [--only a,b]                 also a glb whose trees, fences and roofs are no glass (cutouts.py), from the old one: 2 to 15 s a map
                                                              --cutouts --undo: the glb from before is the one that --switch lists; the repaired one stays on the disk
  python -I refresh.py --switch [--only ..]                   maps.txt draws the new glbs that are ready. A dated copy of the list is made first; on
                                                              each line only the glb's name and its MB change: places, starts and headings stay byte for byte.
                                                              Its new floor and the solids of its moving parts go in with it; the old floor is kept as <map>.rfloor.bak-refresh-<date>
<map>.living.json beside the glb says what was made by which tool. A file that is there without being named in it is the player's: left alone.
<map>.env.txt is never read, written or deleted."""
import argparse, json, math, os, shutil, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import automount as A
sys.path.insert(2, A.AP)
import glbparts, living

LAST = {}


class RefreshMM:
    """What automount.convert expects of the map Manager (no queue, no cancel, no progress window here)."""
    stop, child, now = False, None, ""

    def __init__(self):
        import jobrun
        me = self
        self.stop, self.child, self.children = False, None, []

        class Sub:   # jobrun starts its programs through this: the GoldSource watchdog and a cancel can see/end the one that runs
            STDOUT, PIPE, DEVNULL = subprocess.STDOUT, subprocess.PIPE, subprocess.DEVNULL
            TimeoutExpired = subprocess.TimeoutExpired

            @staticmethod
            def Popen(*x, **k):
                p = subprocess.Popen(*x, **k)
                me.children = [q for q in me.children if q.poll() is None]
                me.children.append(p)   # several steps run at the same time, each started by a thread of its own
                me.child = p
                if me.stop:
                    p.kill()
                return p
        jobrun.subprocess = Sub

    def halt(self):
        """Ends every program of ours that runs."""
        for p in list(self.children):
            if p.poll() is None:
                try:
                    p.kill()
                except OSError:
                    pass
        self.children = [p for p in self.children if p.poll() is None]

    def check(self): pass

    def priority(self): pass

    def status(self, *a, **kw): pass

    def seconds(self, steps): return {k: 5 for k in steps}

    def left(self, *a): return ""

    def weights(self, steps):
        steps = list(steps)
        return {k: int(100.0 * i / max(1, len(steps))) for i, k in enumerate(steps)}


def src_key(draw):
    p = draw.split("/")
    if p[0] == "auto":
        return "/".join(p[:3])
    if p[0] == "workshop":
        return "auto/ws%s/x" % p[2]
    return "auto/%s/x" % {"lostcoast": "lc", "fixed": p[1]}.get(p[0], p[0])


def env_of(S, draw, rec):
    """The folders this map is read from, as automount sets them. -> why not, or None"""
    s = src_key(draw).split("/")[1]
    if s.startswith("gw"):
        d = rec.get("gma_dir")
        if not d or not os.path.isdir(d):
            return "its unpacked addon is gone"
        os.environ["AUTOPIPE_GMA_" + s[2:]] = d
    if s.startswith("bw") and rec.get("bsp_copy"):
        os.environ["AUTOPIPE_BMWS_" + s[2:]] = os.path.dirname(os.path.dirname(rec["bsp_copy"]))
    return None


def has_parts(glb):
    return "rykers_parts" in (glbparts.head(glb)[0].get("extras") or {})


def child(args, log, mb):
    import jobrun
    return jobrun.run([living.PY, "-I", "-B"] + args, log, mb, cwd=A.AP)


def new_glb(S, name, draw, rec, folder, state):
    """The map converted again in a folder of its own; only the finished glb comes over. Nothing listed changes."""
    if not A.safe_rel(draw, ".glb") or not A.safe_name(name):
        raise RuntimeError("bad map path")
    if not rec:
        rec = {"name": name, "src": src_key(draw).split("/")[1], "size": 0}
    r = dict(json.loads(json.dumps(rec)), name=name, src=src_key(draw).split("/")[1], status="refresh")
    if r["src"].startswith("gw") and not r.get("gma"):
        raise RuntimeError("the mounter has no record of its addon")
    line = A.convert(S, r, "v3" + (rec.get("sha") or "hand" + name)[:8]); glb = os.path.join(A.OUT, *r["outputs"]["glb"].split("/"))
    try:
        same = overlap(os.path.join(A.OUT, *draw.split("/")), glb)
        if not math.isfinite(same) or same < 0.7:   # turned props cost 4-15%; a frame only 3 cm off scores 42% at best (measured on two maps)
            raise RuntimeError("the new glb doesn't lie on the old one (%.0f%% the same): kept out" % (100 * same))
        k, to = 0, os.path.join(folder, name + "_full_v3.glb")
        while os.path.exists(to):
            k += 1; to = os.path.join(folder, "%s_full_v3%s.glb" % (name, chr(97 + k)))
        shutil.copyfile(glb, to + ".tmp"); os.replace(to + ".tmp", to)
        root = os.path.join(A.OUT, *r["outputs"]["root"].split("/"))
        for e in FLOORS:   # they wait beside the old ones until --switch
            f = next((os.path.join(p, name + e) for p in (os.path.dirname(glb), root) if os.path.isfile(os.path.join(p, name + e))), None)
            if f:
                shutil.copyfile(f, os.path.join(folder, name + e + ".v3"))
        state["ready"] = {"glb": os.path.basename(to), "gpu_mb": round(r["outputs"]["gpu_mb"], 1), "same": round(same, 3), "at": A.now()}
    finally:
        d = os.path.join(A.OUT, *r["outputs"]["root"].split("/"))   # this run's own folder
        if os.path.basename(d).startswith("v3"):
            shutil.rmtree(d, ignore_errors=True)
    return line


def grass_glb(name, draw, folder, share, state, mb):
    """The same map with more or less grass, under a free name; the listed file stays. Moving parts, floor and places are untouched. -> what happened"""
    import grass
    glb = os.path.join(folder, draw.split("/")[-1]); had = grass.share_of(glb)
    if had == share or (had is None and not share):
        return "as wished"
    k, to = 0, os.path.join(folder, name + "_full_v5.glb")
    while os.path.exists(to):
        k += 1; to = os.path.join(folder, "%s_full_v5%s.glb" % (name, chr(96 + k) if k < 27 else "_%d" % k))
    import jobrun; lg = os.path.join(jobrun.work(A.AP), "logs", "refresh_grass_%s.txt" % name); os.makedirs(os.path.dirname(lg), exist_ok=True)
    rc = child([os.path.join(A.AP, "grass.py"), src_key(draw), name, "--glb", glb, "--dst", to, "--share", str(share), "--anywhere"], lg, 4096)
    last = open(lg, encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:300]
    if rc[0]:
        raise RuntimeError(last)
    if not os.path.isfile(to):
        return "has none"
    sys.path.insert(2, os.path.join(A.AG, "hl2sky")); import glbtools
    state["ready"] = {"glb": os.path.basename(to), "gpu_mb": round(mb + glbtools.vodka_numbers(to)["gpu_mb_vodka"] - glbtools.vodka_numbers(glb)["gpu_mb_vodka"], 1), "same": 1.0, "at": A.now()}
    e = state.get("files", {}).get("ents")
    if e and e.get("glb") == os.path.basename(glb): e["glb"] = os.path.basename(to)   # its parts are the same: no need to make that file again
    return "%s is ready; --switch lists it: %s" % (os.path.basename(to), last)


def uncut(draw, folder, state):
    """The glb from before the cut-outs is ready again. -> what happened"""
    w = state.get("uncut") or {}
    if w and (state.get("ready") or {}).get("glb") == w["new"] != draw.split("/")[-1]:   # made, but never listed
        del state["ready"], state["uncut"]; e = state.get("files", {}).get("ents")
        if e and e.get("glb") == w["new"]: e["glb"] = w["glb"]
        return "%s isn't listed and won't be" % w["new"]
    if w.get("new") != draw.split("/")[-1] or not os.path.isfile(os.path.join(folder, w["glb"])):
        return "nothing to undo"
    state["ready"] = {"glb": w["glb"], "gpu_mb": w["gpu_mb"], "same": 1.0, "at": A.now()}; e = state.get("files", {}).get("ents")
    if e and e.get("glb") == w["new"]: e["glb"] = w["glb"]
    return "%s is ready again; --switch lists it" % w["glb"]


def cut_glb(name, draw, folder, state, mb):
    """The same map with its cut-out pictures drawn with the walls (cutouts.py), under a free name; the listed file stays. -> what happened"""
    import cutouts
    glb = os.path.join(folder, draw.split("/")[-1]); k, base = 0, cutouts.new_name(glb)[:-4]; to = base + ".glb"
    if "rykers_cutouts" in (glbparts.head(glb)[0].get("extras") or {}):
        return "as wished"
    r = state.get("ready") or {}
    if r and r["glb"] != os.path.basename(glb) and os.path.isfile(os.path.join(folder, r["glb"])):
        if (state.get("uncut") or {}).get("new") == r["glb"] and state["uncut"]["glb"] == os.path.basename(glb):
            return "%s is ready already; --switch lists it" % r["glb"]
        raise RuntimeError("another new file waits (%s): --switch first, then this again" % r["glb"])
    if A.free_bytes(folder) < A.MIN_FREE:
        raise RuntimeError(A.LOW)
    while os.path.exists(to):
        k += 1; to = "%s%d.glb" % (base, k)
    r = cutouts.fix(glb, to)
    if not r["written"]:
        return r["note"]
    sys.path.insert(2, os.path.join(A.AG, "hl2sky")); import glbtools
    state["ready"] = {"glb": os.path.basename(to), "gpu_mb": round(mb + glbtools.vodka_numbers(to)["gpu_mb_vodka"] - glbtools.vodka_numbers(glb)["gpu_mb_vodka"], 1), "same": 1.0, "at": A.now()}
    state["uncut"] = {"new": os.path.basename(to), "glb": os.path.basename(glb), "gpu_mb": mb}; e = state.get("files", {}).get("ents")
    if e and e.get("glb") == os.path.basename(glb): e["glb"] = os.path.basename(to)
    return "%s is ready; --switch lists it: %d cut, %d solid, %d split, %d frames with panes" % (os.path.basename(to), len(r["cut"]), len(r["solid"]), len(r["split"]), len(r["both"]))


FLOORS = (".rfloor", ".rparts")


def floors_in(d, name, stamp):
    """The floor made with the new glb takes the old one's place; the old one is kept. -> how many files"""
    n = 0
    if not os.path.isfile(os.path.join(d, name + ".rfloor.v3")):
        return 0
    for e in FLOORS:
        p = os.path.join(d, name + e)
        if os.path.isfile(p + ".v3"):
            if os.path.isfile(p):
                os.replace(p, p + stamp)
            os.replace(p + ".v3", p); n += 1
    return n


def overlap(old, new, n=1500):
    """Share of the old glb's points that are in the new one too (1 cm): the same map in the same frame?"""
    import numpy as np
    sys.path.insert(2, os.path.join(A.AG, "maplights", "walk"))
    import floors
    P, Q = [np.asarray(floors.glb_points(p)[0], float) for p in (old, new)]
    if len(P) == 0 or len(Q) == 0:
        return 0.0
    if not (np.isfinite(P).all() and np.isfinite(Q).all()):
        return 0.0
    rng = np.random.default_rng(1); P = P[rng.choice(len(P), min(n, len(P)), False)]
    key = lambda X: X[:, 0] * 73856093 + X[:, 1] * 19349663 + X[:, 2] * 83492791
    q = np.unique(key(np.floor(Q / .02).astype(np.int64))); hit = np.zeros(len(P), bool)
    for o in np.array(np.meshgrid([-.01, .01], [-.01, .01], [-.01, .01])).T.reshape(-1, 3):
        hit |= np.isin(key(np.floor((P + o) / .02).astype(np.int64)), q)
    v = float(hit.mean())
    return v if math.isfinite(v) else 0.0


def switch(S, a, mesh_root, only):
    old = open(a.maps_txt, encoding="ascii", newline="").read(); lines = old.split("\n"); n = 0; go = []
    for i, l in enumerate(lines):
        f = l.split("|")
        if not l.startswith("map ") or len(f) != 11 or (only and f[0][4:] not in only):
            continue
        name = f[0][4:]
        if not A.safe_name(name) or not A.safe_rel(f[2], ".glb"):
            continue
        d = os.path.join(mesh_root, *f[2].split("/")[:-1])
        if not A.inside(mesh_root, d):
            continue
        st = living.state(d, name); r = st.get("ready")
        if not isinstance(r, dict):
            continue
        glb = r.get("glb")
        if not isinstance(glb, str) or os.path.basename(glb) != glb or not A.safe_rel(glb, ".glb"):
            continue
        newglb = os.path.join(d, glb)
        if not A.inside(d, newglb) or not os.path.isfile(newglb) or f[2].endswith("/" + glb):
            continue
        g = f[:]; g[2] = f[2].rsplit("/", 1)[0] + "/" + glb
        if not A.safe_rel(g[2], ".glb"):
            continue
        try:
            gpu = float(r["gpu_mb"])
        except (KeyError, TypeError, ValueError):
            continue
        if not math.isfinite(gpu):
            continue
        g[5] = "%.1f" % gpu; lines[i] = "|".join(g); n += 1; go.append((d, name))
        assert g[:2] + g[3:5] + g[6:] == f[:2] + f[3:5] + f[6:]
    if not n:
        S.log("switch: nothing is ready"); return 0
    stamp = time.strftime(".bak-refresh-%Y%m%d-%H%M%S"); b = a.maps_txt + stamp
    if not S.dry:
        with open(b, "xb") as f: f.write(open(a.maps_txt, "rb").read())
    ok = A.write_list(S, a.maps_txt, "\n".join(lines), mesh_root, "refresh: %d maps draw their new glb" % n)
    if ok and not S.dry:
        S.log("switch: %d floor files with them" % sum(floors_in(d, m, stamp) for d, m in go))
    S.log("switch: %d maps%s; the list before is %s" % (n, "" if ok else " NOT done", b)); return 0 if ok else 1


def main(argv):
    p = argparse.ArgumentParser(); p.add_argument("--maps-txt", default=os.path.join(A.OUT, "hl2", "maps.txt")); p.add_argument("--state-dir", default=A.OUT)
    p.add_argument("--only", default=""); p.add_argument("--max", type=int, default=0); p.add_argument("--grass", type=int, default=None)
    for k in ("--dry-run", "--glb", "--cutouts", "--undo", "--switch", "--idle"): p.add_argument(k, action="store_true")
    a = p.parse_args(argv); a.maps_txt = os.path.abspath(a.maps_txt); mesh_root = os.path.dirname(os.path.dirname(a.maps_txt)); only = set(filter(None, a.only.split(",")))
    A.K32.SetPriorityClass(A.K32.GetCurrentProcess(), 0x40 if a.idle else 0x4000)
    if a.idle: os.environ["AUTOPIPE_IDLE"] = "1"
    A.dirs_env(a); S = A.State(a); S.MM = RefreshMM(); S.adding_text = lambda n: "Making the doors of %s move" % n; S.n_new = S.n_added = 0
    if a.glb and not S.dry:   # the map keeps the place it has: the converter's own idea of a spot goes in a throwaway registry
        import jobrun, spots; r = os.path.join(jobrun.work(A.AP), "logs", "refresh_spots.json"); os.makedirs(os.path.dirname(r), exist_ok=True)
        src = os.environ.get("AUTOPIPE_SPOTS") or os.path.join(jobrun.work(A.AP), "spots.json")
        if not os.path.isfile(src) and os.path.isfile(os.path.join(A.AP, "spots.json")):
            src = os.path.join(A.AP, "spots.json")   # 0.10.1 kept the registry in autopipe: read it for the throwaway copy too
        if os.path.isfile(src):
            spots.REG = src
            try:
                reg = spots.registry()   # same validation as placement; a broken old registry gets .broken and is not replaced by {}
            except spots.RegistryError as e:
                S.log("refresh: %s" % e)
                return 1
            with open(r, "w", encoding="utf-8") as f:
                json.dump(reg, f, indent=1)
        else:
            with open(r, "w", encoding="utf-8") as f:
                f.write("{}\n")
        os.environ["AUTOPIPE_SPOTS"] = r
        if "spots" in sys.modules:
            sys.modules["spots"].REG = r
    if not S.dry and not A.take_lock(S.lock_path):
        print("the map mounter is busy: try again later"); return 3
    try:
        if a.switch:
            return switch(S, a, mesh_root, only)
        by = {r.get("outputs", {}).get("glb"): r for r in S.man["maps"].values() if r.get("outputs", {}).get("glb")}
        rows, maps = A.parse(open(a.maps_txt, encoding="ascii").read()); n = bad = 0; t0 = time.time()
        for name, L in maps.items():
            if (only and name not in only) or (a.max and n >= a.max):
                continue
            draw = L["draw"]
            if not A.safe_name(name) or not A.safe_rel(draw, ".glb"):
                bad += 1; S.log("refresh: a maps.txt line has a bad path or name, left out"); continue
            glb = os.path.join(mesh_root, *draw.split("/")); d = os.path.dirname(glb)
            if not A.inside(mesh_root, glb) or not A.inside(mesh_root, d):
                bad += 1; S.log("refresh %s: its path leaves the mesh folder, left out" % name); continue
            if not os.path.isfile(glb):
                continue
            st = living.state(d, name); want = living.missing(d, name, os.path.basename(glb)); g = a.glb and not has_parts(glb) and not st.get("ready")
            if a.grass is not None and not S.dry and not env_of(S, draw, by.get(draw) or {}):
                n += 1; mb = float(rows[L["i"]].split("|")[5])
                try:
                    S.log("refresh %s: grass: %s" % (name, grass_glb(name, draw, d, min(100, max(0, a.grass)), st, mb))); living.save_state(d, name, st)
                except Exception as e:
                    bad += 1; S.log("refresh %s: no grass: %s" % (name, str(e)[:300]))
                continue
            if a.cutouts:
                n += 1
                try:
                    S.log("refresh %s: cut-outs: %s" % (name, "would look" if S.dry else uncut(draw, d, st) if a.undo else cut_glb(name, draw, d, st, float(rows[L["i"]].split("|")[5]))))
                    if not S.dry: living.save_state(d, name, st)
                except Exception as e:
                    bad += 1; S.log("refresh %s: its cut-outs stay glass: %s" % (name, str(e)[:300]))
                continue
            if not want and not g:
                continue
            n += 1; rec = by.get(draw) or {}; why = env_of(S, draw, rec)
            if S.dry or why:
                S.log("refresh %s: %s" % (name, why or "needs " + " ".join(want + (["glb"] if g else [])))); bad += bool(why); continue
            if A.free_bytes(A.OUT) < A.MIN_FREE:
                S.log("refresh stopped: " + A.LOW); break
            if want:
                import jobrun; lg = os.path.join(jobrun.work(A.AP), "logs", "refresh_%s.txt" % name); os.makedirs(os.path.dirname(lg), exist_ok=True)
                try:
                    rc, s, peak = child([os.path.join(A.AP, "living.py"), src_key(draw), name, *want, "--glb", glb], lg, 6144)[:3]
                except Exception as e:
                    bad += 1; S.log("refresh %s: %s failed: %s" % (name, " ".join(want), str(e)[:300]))
                else:
                    bad += rc != 0; S.log("refresh %s: %s, rc %d, %.1f s" % (name, " ".join(want), rc, s))
            if g:
                try:
                    new_glb(S, name, draw, rec, d, st := living.state(d, name)); living.save_state(d, name, st)
                    S.log("refresh %s: %s is ready (%.1f MB, %.0f%% of the old points in it); --switch lists it" % (name, st["ready"]["glb"], st["ready"]["gpu_mb"], 100 * st["ready"]["same"]))
                except Exception as e:
                    bad += 1; S.log("refresh %s: no new glb: %s" % (name, str(e)[:300]))
        S.log("refresh: %d maps in %.0f s, %d with a problem" % (n, time.time() - t0, bad)); return 0
    finally:
        if not S.dry and os.path.isfile(S.lock_path) and open(S.lock_path).read().split()[0] == str(os.getpid()):
            os.remove(S.lock_path)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
