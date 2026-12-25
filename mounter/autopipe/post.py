"""hl2ep post steps for one Episode map, after ep.py (the same tools as the HL2 maps, pointed at the episode's folders):
  python -I post.py <ep1|ep2> <map> [steps]     steps (default all): sky ropes ropemerge skymerge lights floor check
  sky       hl2sky\\sky.py -> out\\sky\\<g>\\<map>\\<map>_sky.glb (3D skybox; none if the map has no sky_camera)
  ropes     hl2ropes\\ropebake -> out\\ropes\\<g>\\<map>\\<map>_ropes.glb
  ropemerge hl2ropes\\merge.py: <map>_full_v2.glb + ropes -> <map>_full_v2_ropes.glb (as Lost Coast)
  skymerge  hl2sky\\mapstab\\mapstab_sky.py (its sky rules + frame check + merge) on a one-line list -> <draw>_sky.glb
  look      looksmount: bumps, shine, glass, water, blended ground, decals and the shade indoors -> <map>_full_v4.glb (drawn by the runner with materials = on)
  grass     grass.py: detail props (grass) -> <map>_full_v5.glb; RYKERS_GRASS=0..100 thins it out
  lights    maplights\\lights.py -> <final glb stem>.lights.txt + <map>.lights.txt next to the final glb
  floor     maplights\\walk\\floors.py (colmount mapfloor.py) -> <map>.rfloor next to the final glb, plus its frame check
  check     hl2mount gltf validator + hl2sky glbtools.vodka_numbers + vcheck.py (Vodka's reader rules) on the final glb
Child steps run as their own below-normal process in a job object (jobrun). Result: out\\<g>\\<map>\\<map>.post.json."""
import sys, os, json, time, importlib.util
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, HERE)
sys.dont_write_bytecode = True
import jobrun, epgames
AG = os.path.dirname(HERE)
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
PY = sys.executable
WORK = jobrun.work(HERE); LOGS = os.path.join(WORK, "logs")
MB = int(os.environ.get("EP_POST_MB", "2048"))


def load(name, path, extra_path=()):
    for p in extra_path:
        if p not in sys.path:
            sys.path.insert(2, p)
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def gameargs(g):
    a = []
    for d in epgames.game_dirs(g):
        a += ["--game", d]
    return a


def P(g, name):
    d = os.path.join(OUT, g, name)
    pj = os.path.join(d, name + ".post.json")
    return d, pj, (json.load(open(pj)) if os.path.isfile(pj) else {})


def rel(p):
    return os.path.relpath(p, OUT).replace(os.sep, "/")


def draw_before_sky(g, name):
    d = os.path.join(OUT, g, name)
    for r in (name + "_full_v2_ropes_nonan.glb", name + "_full_v2_ropes.glb", name + "_full_v2.glb"):
        if os.path.isfile(os.path.join(d, r)):
            return os.path.join(d, r)


def final_glb(g, name):
    """the finished glb: with its moving parts as nodes of their own (_full_v3.glb), then with its look (_full_v4.glb, looksmount), then with grass
    (_full_v5.glb), when that is made from the newest one"""
    b = merged_glb(g, name)
    for v in (os.path.join(OUT, *g.split("/"), name, name + "_full_v%d.glb" % n) for n in (3, 4, 5)):
        if os.path.isfile(v) and (b is None or os.path.getmtime(v) >= os.path.getmtime(b)): b = v
    return b


SOON = False   # automount runs steps side by side: the lamps, the parts' numbers and the floor go by _full_v3.glb while the look and the grass are still
#                being made from it (they add nothing these read); settle() puts the finished file's name in afterwards


def drawn_glb(g, name):
    v3 = os.path.join(OUT, *g.split("/"), name, name + "_full_v3.glb")
    return v3 if (SOON or os.environ.get("AUTOPIPE_SOON")) and os.path.isfile(v3) else final_glb(g, name)


def settle(g, name):
    """The files that are named after the finished glb, or say its name, when they were made before it was there."""
    was, fin, d = drawn_glb(g, name), final_glb(g, name), os.path.join(OUT, *g.split("/"), name)
    if was == fin:
        return
    if os.path.isfile(was[:-4] + ".lights.txt"):
        os.replace(was[:-4] + ".lights.txt", fin[:-4] + ".lights.txt")
    import living, entsjson
    st = living.state(d, name)
    if "ents" in st.get("files", {}):
        st["files"]["ents"]["glb"] = os.path.basename(fin); living.save_state(d, name, st)


def merged_glb(g, name):
    b = draw_before_sky(g, name)
    if b is None:   # automount tidied the glb before the sky merge: the merged one is the final one
        d = os.path.join(OUT, g, name)
        for r in (name + "_full_v2_ropes_nonan_sky.glb", name + "_full_v2_ropes_sky.glb", name + "_full_v2_sky.glb"):
            if os.path.isfile(os.path.join(d, r)):
                return os.path.join(d, r)
        return None
    s = b[:-4] + "_sky.glb"
    return s if os.path.isfile(s) else b


# ---------------------------------------------------------------- child processes
def st_sky(g, name, lg):
    rc = jobrun.run([PY, "-I", "-B", os.path.join(AG, "hl2sky", "sky.py"), name, os.path.join(OUT, "sky", g)] + gameargs(g),
                    lg("sky"), MB, cwd=os.path.join(AG, "hl2sky"))
    p = os.path.join(OUT, "sky", g, name, name + "_sky.glb")
    txt = open(lg("sky"), encoding="utf-8", errors="replace").read()
    if rc[0] and not os.path.isfile(p) and "sky_camera" in txt:
        return 0, rc[1], rc[2], "no 3D skybox (no sky_camera)"
    if rc[0] and "sky glb: {'vertices': 0," in txt:   # automount (Black Mesa bm_c2a2b): an empty 3D sky (sky.py wrote it, then stopped)
        if os.path.isfile(p):
            os.replace(p, p[:-4] + "_empty.glb")   # kept under another name, so skymerge finds no sky to merge
        return 0, rc[1], rc[2], "no 3D skybox (its sky_camera area draws nothing)"
    return rc + (("sky " + rel(p)) if os.path.isfile(p) else "no sky file",)


def st_ropes(g, name, lg):   # autopipe: ropebake inside a child of ours, so it searches this key's own game folders (Workshop VPK too)
    rc = jobrun.run([PY, "-I", "-B", os.path.abspath(__file__), g, name, "_ropes"], lg("ropes"), MB, cwd=os.path.join(AG, "hl2ropes"))
    p = os.path.join(OUT, "ropes", g, name, name + "_ropes.glb")
    return rc + (("ropes " + rel(p)) if os.path.isfile(p) else "no ropes",)


def st_ropemerge(g, name, lg):
    d = os.path.join(OUT, g, name)
    r = os.path.join(OUT, "ropes", g, name, name + "_ropes.glb")
    dst = os.path.join(d, name + "_full_v2_ropes.glb")
    if os.path.isfile(r[:-4] + "_nonan.glb"):   # ropes_nonan.py's repaired copy (a rope with NaN vertices): a new name
        r, dst = r[:-4] + "_nonan.glb", dst[:-4] + "_nonan.glb"
    if not os.path.isfile(r):
        return 0, 0, 0, "no ropes: nothing to merge"
    if os.path.exists(dst):
        return 0, 0, 0, "already there"
    rc = jobrun.run([PY, "-I", "-B", os.path.join(AG, "hl2ropes", "merge.py"), dst, os.path.join(d, name + "_full_v2.glb"), r],
                    lg("ropemerge"), MB, cwd=os.path.join(AG, "hl2ropes"))
    return rc + (rel(dst),)


def st_child(step):
    def f(g, name, lg):
        rc = jobrun.run([PY, "-I", "-B", os.path.abspath(__file__), g, name, "_" + step], lg(step), MB, cwd=HERE, env={"AUTOPIPE_SOON": "1"} if SOON else None)
        return rc + (open(lg(step), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:300],)
    return f


# ---------------------------------------------------------------- in-process parts (run inside a child)
def c_skymerge(g, name):
    MS = load("mapstab_sky", os.path.join(AG, "hl2sky", "mapstab", "mapstab_sky.py"), [os.path.join(AG, "hl2sky")])

    def sky_of(n):
        p = os.path.join(OUT, "sky", g, n, n + "_sky.glb")
        return (g, p) if os.path.isfile(p) else (None, None)
    MS.sky_of = sky_of
    MS.made_for = lambda n, sub: os.path.join(OUT, g, n, n + "_full.glb")
    MS.games_of = lambda sub: epgames.game_dirs(g)
    MS.HERE = os.path.join(WORK, "sky")
    os.makedirs(MS.HERE, exist_ok=True)
    line = json.load(open(os.path.join(OUT, g, name, name + ".post.json")))["line_before_sky"]
    lst = os.path.join(WORK, "lists", name + ".txt")
    os.makedirs(os.path.dirname(lst), exist_ok=True)
    open(lst, "w", encoding="ascii", newline="").write("RYKERS MAPS 1\n" + line + "\n")
    MS.main(["--list", lst, "--only", name, "--write"])
    rep = json.load(open(os.path.join(MS.HERE, "report_%s.json" % os.path.basename(lst).replace(".", "_"))))
    print("RESULT", rep["maps"][name].get("result"))


def c_lights(g, name):
    L = load("lights", os.path.join(AG, "maplights", "lights.py"))
    fin = drawn_glb(g, name)
    L.maps_list = lambda: [(name, rel(fin))]
    L.map_folder = lambda n, r: (os.path.join(OUT, g, n), None)
    L.HERE = os.path.join(WORK, "lights", name)
    L.STAGED = os.path.join(L.HERE, "staged")
    os.makedirs(L.HERE, exist_ok=True)
    sys.argv = [sys.argv[0], "--write"]
    L.main()


def c_floor(g, name):
    F = load("floors", os.path.join(AG, "maplights", "walk", "floors.py"))
    fin = drawn_glb(g, name)
    I = json.load(open(os.path.join(OUT, g, name, name + ".ep.json")))
    m = {"name": name, "chap": g, "glb": rel(fin), "at": I["at"], "start": I["start"]}
    F.maps = lambda: [m]
    F.games_of = lambda mm: epgames.game_dirs(g)
    F.RES, F.LOGS = os.path.join(WORK, "walk", "res"), os.path.join(WORK, "walk", "logs")
    F.one(name)


def c_check(g, name):
    sys.path.insert(2, os.path.join(AG, "hl2sky"))
    import glbtools
    from hl2mount import gltf
    fin = final_glb(g, name)
    summ, probs = gltf.validate(fin)
    vn = glbtools.vodka_numbers(fin)
    print(json.dumps({"glb": rel(fin), "validator_problems": probs[:10], "vodka": vn}))


def c_ropes(g, name):
    sys.path[2:2] = [os.path.join(AG, "hl2ropes"), os.path.join(AG, "mount")]
    sys.modules.pop("hl2mount", None)   # ropebake uses mount\\hl2mount (its own import path), not ours
    for k in [k for k in sys.modules if k.startswith("hl2mount.")]:
        sys.modules.pop(k)
    import ropebake.main as RB
    dirs = epgames.game_dirs(g)
    RB.default_games = lambda src: list(dirs)
    rc = RB.main([name, g])
    if rc:
        sys.exit(rc)


CHILD = {"_ropes": c_ropes, "_skymerge": c_skymerge, "_lights": c_lights, "_floor": c_floor, "_check": c_check}


def st_check(g, name, lg):
    rc = st_child("check")(g, name, lg)
    rc2 = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "vcheck.py"), "--budget", "700", final_glb(g, name)], lg("vcheck"), MB, cwd=HERE)
    return (rc[0] or rc2[0], rc[1] + rc2[1], max(rc[2], rc2[2]),
            rc[3] + " | vcheck: " + open(lg("vcheck"), encoding="utf-8", errors="replace").read().strip().replace("\n", " ")[:300])


def st_living(*want):
    """living.py's files: extras. One that fails leaves its file out (that feature is off for the map); the map itself goes on."""
    def f(g, name, lg):
        rc = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "living.py"), g, name, *want] + (["--out", os.path.join(OUT, *g.split("/"), name)] if want[0] in ("sounds", "scenes") else ["--glb", merged_glb(g, name) if want[0] == "parts" else drawn_glb(g, name)]), lg(want[0]), MB, cwd=HERE)
        last = open(lg(want[0]), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:600]
        return (rc[0] if want[0] == "parts" else 0, rc[1], rc[2], ("" if rc[0] == 0 else "PARTLY: ") + last)
    return f


def st_cutouts(g, name, lg):
    """Trees, fences and roofs that a material file calls see-through are drawn with the walls (cutouts.py): in the finished file itself, before the look and the grass."""
    d = os.path.join(OUT, *g.split("/"), name)
    for k in (4, 5):   # of an earlier try
        if os.path.isfile(os.path.join(d, "%s_full_v%d.glb" % (name, k))): os.remove(os.path.join(d, "%s_full_v%d.glb" % (name, k)))
    rc = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "cutouts.py"), "--in-place", final_glb(g, name)], lg("cutouts"), MB, cwd=HERE)
    return rc + (open(lg("cutouts"), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:900],)


def st_look(g, name, lg):
    """The look of the finished map (looksmount) into a new file, <map>_full_v4.glb, from the one with the moving parts. After the parts, before the grass."""
    d = os.path.join(OUT, *g.split("/"), name)
    for k in (4, 5):   # of an earlier try: they hold the earlier parts
        if os.path.isfile(os.path.join(d, "%s_full_v%d.glb" % (name, k))): os.remove(os.path.join(d, "%s_full_v%d.glb" % (name, k)))
    new = os.path.join(d, name + "_full_v4.glb"); tmp = new + ".tmp.glb"
    if os.path.isfile(tmp): os.remove(tmp)
    rc = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "looksmount"), HERE, g, name, final_glb(g, name), tmp], lg("look"), max(MB, 6144), cwd=HERE)
    if rc[0] == 0 and os.path.isfile(tmp): os.replace(tmp, new)
    return rc + (open(lg("look"), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:900],)


def st_grass(g, name, lg):
    """Source's detail props into a new file, <map>_full_v5.glb (grass.py). RYKERS_GRASS=0, or a map without any: no such file."""
    d = os.path.join(OUT, *g.split("/"), name); old = os.path.join(d, name + "_full_v5.glb")
    if os.path.isfile(old): os.remove(old)   # of an earlier try: it holds the earlier parts
    rc = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "grass.py"), g, name, "--glb", final_glb(g, name), "--dst", old], lg("grass"), MB, cwd=HERE)
    return rc + (open(lg("grass"), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:400],)


def st_chunks(g, name, lg):
    """Only for a map over what Vodka holds in one file: the rest cut into cells (chunks.py), the moving parts whole in <map>_parts.glb"""
    import glbparts
    fin = final_glb(g, name); d = os.path.dirname(fin)
    sys.path.insert(2, os.path.join(AG, "hl2sky")); import glbtools
    v = glbtools.vodka_numbers(fin)   # as Vodka counts: every placed copy
    import drawlimits
    n = drawlimits.of(fin); less = ""
    if n["textures"] > drawlimits.MANY:   # very many pictures: fewer, as far as nobody sees it
        r = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "drawlimits.py"), "--slim", fin], lg("slim"), max(MB, 4096), cwd=HERE); n = drawlimits.of(fin)
        less = "; pictures: " + (open(lg("slim"), encoding="utf-8", errors="replace").read().strip().split("\n")[0][:200] if r[0] == 0 else "as they were (rc %s)" % r[0])
    if not os.environ.get("EP_CHUNKS") and not drawlimits.refused(n) and v["gpu_mb_vodka"] < 700:
        return 0, 0, 0, "not needed (%d vertices, %d triangles)%s" % (v["vertices"], v["triangles"], less)
    fl = os.path.join(d, name + ".rfloor")
    r = jobrun.run([PY, "-I", "-B", os.path.join(HERE, "chunks.py"), fin, d, name] + (["--floor", fl] if os.path.isfile(fl) else []), lg("chunks"), 6144, cwd=HERE)
    if r[0] == 0:
        n = glbparts.only_parts(fin, os.path.join(d, name + "_parts.glb")); p = os.path.join(d, name + ".chunks.json"); I = json.load(open(p))
        f = (I.get("parts") or {}).get("glb"); I["parts"] = {"glb": name + "_parts.glb", "parts": n["parts"], "geo_mb": round(n["bytes"] / 1048576, 2), "tex": []}   # its pictures are inside it
        json.dump(I, open(p + ".new", "w"), separators=(",", ":")); os.replace(p + ".new", p)
        import chunks; chunks.cells_txt(I, d, name)   # the same for the mod: it named the joined file
        if f and os.path.isfile(os.path.join(d, *f.split("/"))): os.remove(os.path.join(d, *f.split("/")))   # the joined copy: its parts could not move
    return r[0], r[1], r[2], open(lg("chunks"), encoding="utf-8", errors="replace").read().strip().split("\n")[-1][:400]


def optional(f, what, half=""):
    """A step a map can do without: when it fails the map is listed without it, and the note says so."""
    def g_(g, name, lg):
        try:
            r = f(g, name, lg)
        except Exception as e:
            r = (1, 0, 0, repr(e)[:200])
        if r[0] and half:   # a half-written merge must not be taken for the finished glb
            for n in os.listdir(os.path.join(OUT, *g.split("/"), name)):
                if n.endswith(half): os.remove(os.path.join(OUT, *g.split("/"), name, n))
        return (0, r[1], r[2], "LEFT OUT (%s): %s" % (what, str(r[3])[:200])) if r[0] else r
    return g_


STEPS = [("sky", optional(st_sky, "3D sky")), ("ropes", st_ropes), ("ropemerge", st_ropemerge), ("skymerge", optional(st_child("skymerge"), "3D sky", "_sky.glb")), ("parts", st_living("parts")), ("cutouts", optional(st_cutouts, "cut-outs")), ("look", optional(st_look, "look", ".tmp.glb")), ("grass", optional(st_grass, "grass", "_full_v5.glb")),
         ("lights", st_child("lights")), ("sounds", st_living("sounds", "env")), ("living", st_living("ents", "water")), ("floor", st_child("floor")), ("nav", st_living("nav")), ("steps", st_living("steps")), ("people", st_living("scenes")),   # the floor needs the parts' numbers (ents), the path mesh and the steps the floor
         ("chunks", optional(st_chunks, "cells")), ("check", st_check)]


def line_before_sky(g, name, chap=None):
    I = json.load(open(os.path.join(OUT, g, name, name + ".ep.json")))
    import mapsglb
    b = draw_before_sky(g, name)
    mb = mapsglb.glb_numbers(b)["gpu_mib"]
    a, s, z = I["at"], I["start"], I["size_m"]
    return "map %s|%s|%s|-|%s|%.1f|%.1f %.1f %.2f|%.2f %.2f %.2f %s|-|0|%d %d %d" % (
        name, chap or epgames.src_of(g)[:2], rel(b), I["picture"], mb, a[0], a[1], a[2], s[0], s[1], s[2], "%g" % s[3], z[0], z[1], z[2])


if __name__ == "__main__":
    g, name = sys.argv[1], sys.argv[2]
    assert epgames.valid(g)
    if len(sys.argv) > 3 and sys.argv[3] in CHILD:
        CHILD[sys.argv[3]](g, name); sys.exit(0)
    want = sys.argv[3:] or [k for k, _ in STEPS]
    lg = lambda k: os.path.join(LOGS, "%s.post_%s.txt" % (name, k))
    d, pj, R = P(g, name)
    bad = 0   # one after the other here; automount runs them by order.py
    for k, f in STEPS:
        if k not in want:
            continue
        if k == "skymerge":
            R["line_before_sky"] = line_before_sky(g, name)
            json.dump(R, open(pj, "w"), indent=1)
        rc, s, peak, note = f(g, name, lg)
        R[k] = {"rc": rc, "s": s, "peak_mb": peak, "note": note}
        R["final_glb"] = rel(final_glb(g, name))
        json.dump(R, open(pj, "w"), indent=1)
        print("%s %s: rc %s, %s s, peak %s MB: %s" % (name, k, rc, s, peak, note), flush=True)
        bad |= bool(rc)
    sys.exit(1 if bad else 0)
