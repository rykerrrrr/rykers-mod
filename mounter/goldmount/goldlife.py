"""goldlife: everything that lives on a GoldSource map, from the player's own installed game -> OUT\\gold\\<game>\\<map>\\
  <map>.ents.json (goldents), <map>.sounds.json (goldsound), <map>.scenes.json (who acts, cameras, texts), <map>_props.glb (things that lie or stand there),
  and shared by all maps: OUT\\sounds, OUT\\people (models with their moves), OUT\\sprites.
  python -I goldlife.py <OUT> <game key> [map ...] [--people] [--props] [--sprites] [--no-sounds]
Game folders are only read. Nothing made here may leave this PC."""
import hashlib, json, os, re, sys
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.path.insert(2, os.path.join(os.path.dirname(HERE), "goldmount"))
import goldbsp as G, goldents, goldlook, goldmdl, goldsound, goldspr, goldgltf as gltf


def titles(t):
    """titles.txt: {name: (text, settings)}; a $ line counts for all after it"""
    out, now, name, body = {}, {}, None, None
    for ln in t.splitlines():
        s = ln.strip()
        if body is not None:
            if s == "}": out.setdefault(name.lower(), ("\n".join(body).strip("\n"), dict(now))); body = None
            else: body.append(ln.rstrip())
        elif s.startswith("//") or not s: continue
        elif s[0] == "$": k, _, v = s[1:].partition(" "); now[k.lower()] = v.split("//")[0].strip()
        elif s == "{": body = [] if name else None
        else: name = s.split("//")[0].strip()
    return out


def save(p, d):
    with open(p + ".tmp", "w", encoding="utf-8", newline="\n") as f: json.dump(d, f, separators=(",", ":"), ensure_ascii=False, allow_nan=False)
    os.replace(p + ".tmp", p); return os.path.getsize(p)


class Game:
    def __init__(s, key, out, write=True):
        s.g = G.game(key) if isinstance(key, str) else key; s.F = G.Files(s.g); s.out, s.write = out, write
        rd = lambda n: (s.F.read(n) or b"").decode("latin-1")
        s.titles = titles(rd("titles.txt")); s.looks = goldlook.Looks(s.g, s.F)
        # track n of a CD: n = 1 is the data track, so the list's first line is track 2 when it names no blank first line (GUESS, see RUNTIME-NEEDS)
        l = [x.split("//")[0].strip() for x in rd("media/cdaudio.txt").splitlines()]; l = [x for x in l if x]
        if l and l[0].lower() == "blank": l[0] = ""
        s.tracks = ["media/" + x if x else None for x in l]
        s.sounds = goldsound.Maker(s.F, out, write); s.made, s.bad = {}, {}

    def map(s, name, sounds=True, bsp=None, folder=None):
        p = bsp or s.g.maps()[name]; raw = open(p, "rb").read(); b = G.BSP(raw, name); d = folder or os.path.join(s.out, "gold", s.g.key, name); drawn = lamps = None
        w = os.path.join(d, name + ".world.json")
        if os.path.isfile(w):
            q = json.load(open(w, encoding="utf-8")); drawn = {x["part"] for x in q.get("brush_ents", []) if x.get("drawn") and x.get("part")}
        w = os.path.join(d, name + ".lights.txt.ents")
        if os.path.isfile(w):
            try: lamps = {int(k): int(v) for k, v in json.load(open(w)).items()}
            except (ValueError, AttributeError): lamps = None
        E, M = goldents.translate(b, name, hashlib.sha256(raw).hexdigest(), drawn=drawn, light_lines=lamps, looks=s.looks, titles=s.titles, tracks=s.tracks)
        E["game"] = s.g.key; S = s.sounds.book(M.sounds, M.scapes) if sounds else None; C = s.scenes(M, E)
        if s.write:
            os.makedirs(d, exist_ok=True); save(os.path.join(d, name + ".ents.json"), E); save(os.path.join(d, name + ".scenes.json"), C)
            if S: save(os.path.join(d, name + ".sounds.json"), S)
        return E, M, S, C, b

    def mesh(s, p):
        """The name of a model's people file: its own name and what is in it"""
        if p not in s.made:
            m = s.looks.model(p); s.made[p] = "people/%s_%s" % (re.sub(r"[^a-z0-9_]", "_", os.path.basename(p)[:-4]), hashlib.sha1(m.b).hexdigest()[:6]) if m else None
        return s.made[p]

    def people(s, p):
        """Writes a model with all its moves, once"""
        n = s.mesh(p)
        if not n: s.bad[p] = s.looks.why.get(p, "?"); return None
        if not s.write: return n
        f = os.path.join(s.out, n.replace("/", os.sep))
        if os.path.isfile(f + ".glb"): return n
        try: return goldmdl.convert(s.looks.model(p), os.path.dirname(f), os.path.basename(f), every=True)
        except (ValueError, IndexError) as e: s.bad[p] = str(e); return None

    def sprite(s, p):
        d = s.F.read(p)
        if d is None: s.bad[p] = "not there"; return None
        try: return goldspr.write(d, os.path.join(s.out, "sprites", re.sub(r"[^a-z0-9_]", "_", os.path.basename(p)[:-4]) + "_" + hashlib.sha1(d).hexdigest()[:6]))
        except (ValueError, IndexError) as e: s.bad[p] = str(e); return None

    def music(s):
        """mp3 and ogg can't be unpacked here: [[file, wav to make]] for autopipe\\mapsounds_dec.py, in sounds\\todo_<game>.json; how many"""
        L = [[s.F.path(w[3:] if w.startswith("../") else "sound/" + w) or s.F.path(w), os.path.join(s.out, "sounds", h)] for h, (w, _) in s.sounds.todo.items() if not os.path.isfile(os.path.join(s.out, "sounds", h))]
        if L: save(os.path.join(s.out, "sounds", "todo_%s.json" % s.g.key), L)
        return len(L)

    def scenes(s, M, E):
        md = {}
        for p in sorted({a["model"] for a in M.actors.values() if a.get("model")}):
            m = s.looks.model(p)
            if not m: continue
            q = {"mesh": s.mesh(p) + ".glb", "eyes": [round(float(x), 4) for x in goldmdl.GTA @ np.array(m.eyes) * .0254], "moves": {x.name: m.about(x, k) for k, x in enumerate(m.seqs) if x.name in M.models.get(p, ())}}
            lost = sorted(x for x in M.models.get(p, ()) if not m.seq(x))
            if lost: q["missing"] = lost
            md[p] = q
        txt, fades = [], []
        for i, c in enumerate(M.cls):
            e = M.E[i]
            if c == "env_message":
                t = s.titles.get(str(e.get("message", "")).strip().lower()); x = {"id": i, "class": c, "name": M.nm.get(i), "message": e.get("message", "")}
                if t:
                    x["text"] = t[0]; x.update({a: [float(v) for v in t[1][b].split()[:n]] if n > 1 else G.atof(t[1][b].split()[0]) for a, b, n in (("color", "color", 3), ("color2", "color2", 3), ("effect", "effect", 1), ("fadein", "fadein", 1), ("fadeout", "fadeout", 1), ("hold", "holdtime", 1), ("fxtime", "fxtime", 1)) if t[1].get(b)})
                    if t[1].get("position"): x["x"], x["y"] = (G.vec(t[1]["position"], 2) + [0, 0])[:2]
                txt.append(x)
            elif c == "env_fade": f = int(G.num(e, "spawnflags")); fades.append({"id": i, "name": M.nm.get(i), "seconds": G.num(e, "duration"), "hold": G.num(e, "holdtime"), "color": [int(v) for v in G.vec(e.get("rendercolor"))], "alpha": int(G.num(e, "renderamt")), "flags": [n for b, n in ((1, "from"), (2, "modulate"), (4, "only_activator")) if f & b]})
        A = [M.actors[k] for k in sorted(M.actors)]
        return {"format": "RYKERS SCENES", "version": 1, "map": M.name, "from": "goldsource", "bsp_sha": M.sha, "counts": {"scripts": len(M.scripts), "sentences": len(M.speech), "cameras": len(M.cameras), "actors": len(A), "models": len(md)}, "scenes": {}, "choreo": [], "scripts": M.scripts,
                "schedules": [], "sentences": M.speech, "goals": [], "conditions": [], "cameras": M.cameras, "screens": [], "texts": txt, "fades": fades, "paths": M.paths_, "actors": A, "models": md, "sounds": {}, "faces": {}}

    def props(s, name, E, path):
        """What lies and stands on the map, in one glb: a node "prop:<id>" each, one mesh per look. Bodies too; creatures and people not"""
        B = gltf.Builder(); j = B.j; j["asset"]["generator"] = "Rykers mod props converter (local only)"; mesh, mats, n = {}, {}, 0
        for o in E["ents"]:
            if o.get("kind") not in ("prop", "body") or not o.get("model") or o["class"].startswith(("cycler_wreckage",)) or o.get("render", {}).get("mode") and o["render"]["amt"] == 0: continue
            m = s.looks.model(o["model"])
            if not m: continue
            k = (o["model"], o.get("seq"), o.get("skin", 0), o.get("body", 0))
            if k not in mesh:
                pr = []
                try: L = goldmdl.still(m, k[1], k[3], k[2], frame=10 ** 6 if o["kind"] == "body" else 0)
                except (ValueError, IndexError): L = []
                for t, P, N, uv, T in L:
                    if len(T):
                        c = mats.setdefault(o["model"], {}); X = m.textures()
                        pr.append({"attributes": {"POSITION": B.accessor((P[:, [0, 2, 1]] * [-1, 1, 1]).astype(np.float32), "VEC3", 34962, minmax=True), "NORMAL": B.accessor((N[:, [0, 2, 1]] * [-1, 1, 1]).astype(np.float32), "VEC3", 34962), "TEXCOORD_0": B.accessor(uv.astype(np.float32), "VEC2", 34962)},
                                   "indices": B.accessor(T.astype(np.uint32).ravel(), "SCALAR", 34963), "material": goldmdl.material(B, X[t] if 0 <= t < len(X) else None, c, t, 512)})
                mesh[k] = None
                if pr: j["meshes"].append({"name": "%s %s" % (os.path.basename(k[0]), k[1]), "primitives": pr}); mesh[k] = len(j["meshes"]) - 1
            if mesh[k] is None: continue
            p, q = o["pos"], o["rot"]; node = {"name": "prop:%d" % o["id"], "mesh": mesh[k], "translation": [-p[0], p[2], p[1]], "rotation": [-q[0], q[2], q[1], q[3]]}
            if o.get("scale"): node["scale"] = [o["scale"]] * 3
            j["nodes"].append(node); j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1); n += 1
        if n:
            for k in ("skins", "textures", "images", "samplers", "animations"):
                if k in j and not j[k]: del j[k]
            os.makedirs(os.path.dirname(path), exist_ok=True); B.write(path)
        return n


def step(a):
    """One map for the mounter (goldmount\\steps.txt):  life|goldlife.py|may|--step {dir} {game} {map} {bsp} {folder}
    {folder} is .../<OUT>/auto/<src>/<sha>/gold/<game>/<map>; sounds, people and sprites go to <OUT> itself, shared by all maps. A seventh word names another <OUT>"""
    d, key, name, bsp, folder = a[:5]; folder = os.path.abspath(folder); p = folder.replace("\\", "/").split("/"); k = max((i for i, x in enumerate(p) if x == "auto"), default=None)
    out = a[5] if len(a) > 5 else "/".join(p[:k]) if k else os.path.dirname(os.path.dirname(os.path.dirname(folder)))
    read = G.liblist; G.liblist = lambda q: read(q) if os.path.isfile(q) else {}; g = G.Game(d); g.key = key; g.maps = lambda: {name.lower(): bsp}
    s = Game(g, out); m = next((f[:-11] for f in (os.listdir(folder) if os.path.isdir(folder) else ()) if f.endswith(".world.json")), G.safe(name)); E, M, S, C, _ = s.map(m, True, bsp, folder)
    for q in sorted(M.models): s.people(q)
    n = s.props(m, E, os.path.join(folder, m + "_props.glb"))
    for q in sorted({x for o in E["ents"] for x in (o.get("sprite", {}).get("file"), (o.get("fx") or {}).get("sprite")) if x and x.endswith(".spr")}): s.sprite(q)
    t = s.music(); print(m, E["counts"], "sounds", len(S["sounds"]), "props", n, "not made", len(s.bad), "music to unpack", t); return 0


def main(a):
    if a[:1] == ["--step"]: return step(a[1:])
    f = {x for x in a if x.startswith("--")}; a = [x for x in a if x not in f]
    if len(a) < 2: print(__doc__); return 2
    s = Game(a[1], a[0]); sp = set()
    for n in a[2:] or sorted(s.g.maps()):
        E, M, S, C, _ = s.map(n, "--no-sounds" not in f); print(n, E["counts"], "sounds", len(S["sounds"]) if S else "-", C["counts"])
        if "--people" in f:
            for p in sorted(M.models): s.people(p)
        if "--props" in f: print("  props", s.props(n, E, os.path.join(s.out, "gold", s.g.key, n, n + "_props.glb")))
        if "--sprites" in f:
            for o in E["ents"]:
                x = o.get("sprite", {}).get("file") or (o.get("fx") or {}).get("sprite")
                if x and x.endswith(".spr") and x not in sp: sp.add(x); s.sprite(x)
    if s.bad: print("not made:", s.bad)
    s.music()
    print("sounds not there:", len(s.sounds.miss), "odd:", s.sounds.odd); return 0


if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
