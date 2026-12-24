"""<map>.scenes.json, the people of a map only (SCENES-FORMAT.md, version 1, "people_only": 1): who stands where, with which model, and the pose the map's own
scripts have them wait in. Their models with the few moves standing needs go to OUT\\people, one file a model, shared by every map.
By entity class and file format only: nothing names a game's map or person. Reads the player's own installed files; what it writes stays on this PC.
  python -I mappeople.py <key> <map> [--out DIR]          (living.py does it with the map's other small files; RYKERS_PEOPLE=0: not)"""
import hashlib, json, os, re, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import numpy as np
import entsjson, epgames, fgd, people
import srcanim as A
from bspmount_ws import parts
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, find_map
from bspmount_ws.nums import floats
from bspmount_ws.world import INCH, angle_matrix
from hl2mount.convert import OUT_ROOT, inside, mat_to_quat

TOOL, MOST, SIDE, SKINS, SECONDS = 2, 64, 512, 4, float(os.environ.get("RYKERS_PEOPLE_SECONDS", "30"))   # one more when the models change; people on a map; a picture's side; skins; time for a map's models
T = entsjson.T
SCRIPTS = ("scripted_sequence", "aiscripted_sequence", "monster_scripted_sequence")
FLAGS = {4: "repeatable", 16: "start_on_spawn", 32: "no_interruptions", 256: "loop_post"}
GO = {0: "none", 1: "walk", 2: "run", 3: "custom", 4: "jump", 5: "turn"}
# Not people: machines, marks, and creatures (what only attacks has no business standing still)
NOT = re.compile(r"(npc|monster)_(\w*(turret|camera|scanner|zombie|zombine|headcrab|antlion|barnacle|maker)|sentry|bullseye|furniture|heli|enemyfinder|launcher|missiledefense|spotlight|rollermine|manhack|combinegunship|combinedropship|strider|hunter|"
                 r"clawscanner|crow|pigeon|seagull|ichthyosaur|grenade|satchel|tripmine|concussiongrenade|puppet|vehicledriver|cranedriver|particlestorm|hornet|snark|houndeye|bullsquid|leech|gargantua|nihilanth|gonarch|tentacle|osprey|apache|abrams|lav|beneathticle|xen|alien_grunt|alien_controller|protozoan|sniper|human_assassin|"
                 r"generic|blob|stalker|advisor|magnusson|fisherman|cockroach|roach|rat|mortar)")
# Classes that take their model from a folder of faces: key, folders, the flag and ending of the medics
CROWD = {"npc_citizen": ("citizentype", {0: "group01", 1: "group01", 2: "group02", 3: "group03"}, 131072, "m")}
USUAL = {"npc_metropolice": "models/police.mdl", "npc_combine_s": "models/combine_soldier.mdl", "npc_human_security": "models/humans/guard.mdl"}   # where neither the map nor an editor's file says it


def low(e, k): return str(e.get(k, "")).strip().lower()


class Map:
    def __init__(self, E, fs, dirs):
        self.E, self.fs, self.cls, self.classes, self.by, self.makers, self.actors = E, fs, [low(e, "classname") for e in E], fgd.Classes(dirs), {}, {}, {}
        for i, e in enumerate(E):
            if low(e, "targetname"): self.by.setdefault(low(e, "targetname"), []).append(i)
        self.held = set()                                                    # they come when their maker or template is asked
        for i, e in enumerate(E):
            if low(e, "npctargetname") and low(e, "npctype"): self.by.setdefault(low(e, "npctargetname"), []).append(i)
            for n in [low(e, "templatename")] * (self.cls[i].endswith("maker")) + [low(e, "template%02d" % k) for k in range(1, 17)] * (self.cls[i] == "point_template"):
                for j in self.by_name(n):
                    if j != i:
                        self.makers.setdefault(j, []).append(i)
                        if self.cls[i] != "point_template" or not parts.flags(e) & 1: self.held.add(j)
        for i, e in enumerate(E):                                            # (names that stand later in the file)
            if self.cls[i] == "npc_template_maker" or self.cls[i] == "point_template":
                for k in ["templatename"] + ["template%02d" % k for k in range(1, 17)]:
                    for j in self.by.get(low(e, k), []):
                        if j != i and i not in self.makers.setdefault(j, []): self.makers[j].append(i); self.held |= {j} if self.cls[i] != "point_template" or not parts.flags(e) & 1 else set()
            if parts.flags(e) & 2048 and self.cls[i].startswith("npc_"): self.held.add(i)

    def by_name(self, n):
        if not n: return []
        return [i for k in sorted(self.by) if k.startswith(n[:-1]) for i in self.by[k]] if n.endswith("*") else self.by.get(n, [])

    def of(self, i): return low(self.E[i], "npctype") if self.cls[i].endswith("maker") else self.cls[i]

    def person(self, i):
        c = self.of(i); return c.startswith(("npc_", "monster_", "generic_actor", "cycler_actor")) and not NOT.match(c)

    stems = None

    def model(self, i):
        """the model of an entity: its own key, a face from the crowd's folder, the editor's file, a file named like the class"""
        e, c = self.E[i], self.of(i); own = low(e, "model").replace("\\", "/")
        if c in CROWD:
            key, groups, medic, end = CROWD[c]; f = parts.flags(e); g = int(parts.num(e, key))
            if g in groups:
                folder = "models/humans/%s/" % (groups[g] + (end if f & medic and g == 3 else "")); every = sorted(p for p in self.fs.list(folder) if re.fullmatch(r"(fe)?male_\d\d\.mdl", p[len(folder):]))
                every = [p for p in every if not (f & 4194304 and "/female" in p) and not (f & 8388608 and "/male" in p)] or every
                if own and not f & (262144 | 4194304 | 8388608) and folder + own.rsplit("/", 1)[-1] in every: return folder + own.rsplit("/", 1)[-1]
                if every: return every[int(hashlib.sha1(b"%d" % i).hexdigest(), 16) % len(every)]
        if own.endswith(".mdl") and self.fs.has(own): return own
        m = USUAL.get(c)
        if m and self.fs.has(m): return m
        m = self.classes.model(c)
        if m and self.fs.has(m): return m
        if self.stems is None:
            self.stems = {}
            for p in self.fs.list("models/"):
                if p.endswith(".mdl"): s = p.rsplit("/", 1)[-1][:-4]; self.stems[s] = min(self.stems.get(s, p), p, key=lambda q: (q.count("/"), q))
        tail = c.split("_", 1)[-1]
        for s in (tail, tail.replace("_", ""), tail.rsplit("_", 1)[-1], *tail.split("_")):
            if len(s) > 2 and s in self.stems: return self.stems[s]
        return None

    def place(self, e):
        a = floats(e.get("angles")); R = angle_matrix(*a)
        return {"pos": entsjson.xyz(floats(e.get("origin"))), "rot": parts.r(mat_to_quat(T @ R @ T.T), 6), "heading": round(a[1] % 360, 2)}

    def find(self, n, at, radius):
        """whom a script means: by name, else by class (the nearest ones within its radius)"""
        got = [i for i in self.by_name(n) if self.person(i)]
        if got or not n: return got
        far = lambda i: float(np.linalg.norm(np.array(floats(self.E[i].get("origin"))) - at))
        return sorted((i for i in range(len(self.E)) if self.of(i) == n and self.person(i) and (radius <= 0 or far(i) <= radius)), key=far)[:4]

    def build(self):
        want, who = {}, [i for i in range(len(self.E)) if self.person(i)]
        starts = [np.array(floats(e.get("origin"))) for i, e in enumerate(self.E) if self.cls[i] == "info_player_start"] or [np.zeros(3)]
        near = lambda i: min(float(np.linalg.norm(np.array(floats(self.E[i].get("origin"))) - s)) for s in starts)
        if len(who) > MOST: who = sorted(sorted(who, key=lambda i: (i in self.held, near(i)))[:MOST])
        for i in who:
            e = self.E[i]; m = self.model(i)
            if not m: continue
            o = {"id": i, "class": self.of(i), "name": low(e, "npctargetname" if self.cls[i].endswith("maker") else "targetname") or None, "model": m, "skin": int(parts.num(e, "skin")), "body": int(parts.num(e, "body")), **self.place(e),
                 "there": "template" if i in self.held or self.cls[i].endswith("maker") else "start"}
            mk = [i] if self.cls[i].endswith("maker") else self.makers.get(i)
            if mk: o["makers"] = mk
            if low(e, "parentname"): o["parent"] = low(e, "parentname").split(",")[0].strip()
            self.actors[i] = o; want.setdefault(m, {})
        scripts = []
        for i, e in enumerate(self.E):
            if self.cls[i] not in SCRIPTS or not (low(e, "m_iszidle") or parts.flags(e) & 16): continue
            n, r = low(e, "m_iszentity"), parts.num(e, "m_flradius"); ids = [k for k in self.find(n, np.array(floats(e.get("origin"))), r) if k in self.actors]
            if not ids: continue
            o = {"id": i, "name": low(e, "targetname") or None, **self.place(e), "actor": n, "radius": round(r * INCH, 3), "go": GO.get(int(parts.num(e, "m_fmoveto")), "none"), "flags": [v for k, v in FLAGS.items() if parts.flags(e) & k], "actors": ids}
            for k, a in (("m_iszidle", "idle"), ("m_iszplay", "play"), ("m_iszpostidle", "post")):
                if low(e, k): o[a] = low(e, k)
            if parts.num(e, "m_bloopactionsequence"): o["loop_play"] = True
            scripts.append(o)
            for k in ids: want[self.actors[k]["model"]].update({o[a]: 1 for a in ("idle", "play", "post") if a in o})
        return scripts, want


def person_like(m):
    """a body to stand with: a skeleton as people have it"""
    n = [x.lower() for x in m.main.names]; return len(n) >= 15 and any("spine" in x for x in n) and any("head" in x or "neck" in x for x in n)


def find(m, name): return m.seqs.get(name) or (m.byact.get(name.upper()) or [None])[0]


def idles(m):
    """up to three ways to stand"""
    s = [x for x in m.byact.get("ACT_IDLE", []) if not x.flags & A.DELTA][:3]
    return s or [x for n, x in sorted(m.seqs.items()) if n.startswith("idle") and not x.flags & A.DELTA][:1]


def model(fs, path, wanted, out):
    """The model with the moves asked for: its entry of "models". A file only ever gets more moves, at its end: the numbers of the old ones stay"""
    m = A.Model(path, fs.read)
    if not person_like(m): raise ValueError("not a person's skeleton")
    h = hashlib.sha1(b"stand%d" % TOOL)
    for r in m.rigs: h.update(r.d[:12] + struct.pack("<I", len(r.d)))
    name = "%s_%s" % (re.sub(r"[^a-z0-9_-]", "_", os.path.basename(path)[:-4].lower()), h.hexdigest()[:10]); base = os.path.join(out, name)
    want = {w: s for w in wanted for s in [find(m, w)] if s and not s.flags & A.DELTA}
    try: st = json.load(open(base + ".moves.json", encoding="utf-8")); st["has"][0]
    except (OSError, ValueError, KeyError, IndexError, TypeError): st = {"has": []}
    has = list(dict.fromkeys(st["has"] + [s.name.lower() for s in idles(m)] + [s.name.lower() for s in want.values()])); has = [n for n in has if n in m.seqs]
    if not has: raise ValueError("no move to stand with")
    made = has != st["has"] or not os.path.isfile(base + ".glb") or not os.path.isfile(base + ".people.txt")
    if made:
        tmp = os.path.join(out, "_%d" % os.getpid())
        r = people.convert(fs.read, fs.has, path, tmp, log=lambda _x: None, picks=lambda mm: [(mm.seqs[n], mm.seqs[n].activity) for n in has], name=name, side=SIDE, most_skins=SKINS, eyes=True)
        for x in sorted(os.listdir(tmp)): os.replace(os.path.join(tmp, x), os.path.join(out, x))
        os.rmdir(tmp); json.dump({"has": has, "model": path, "bytes": r["bytes"], "bad": r["bad"], "seconds": r["seconds"]}, open(base + ".moves.json", "w", encoding="utf-8"))
    at, layer = {}, set()
    for ln in open(base + ".people.txt", encoding="utf-8"):
        w = ln.split()
        if w and w[0] == "seq": at[w[2].lower()] = (int(w[1]), int(w[4]), float(w[5]), w[6] == "1")
        elif w and w[0] == "layer": layer.add(int(w[1]))
    moves = {}
    for w, s in {**{s.name.lower(): s for s in idles(m)}, **want}.items():
        k = at.get(s.name.replace(" ", "_").lower()[:39])
        if k and k[0] not in layer: moves[w] = {"i": k[0], "s": round((k[1] - 1) / k[2], 3) if k[2] else 0, "loop": k[3], "fade": [round(x, 3) for x in s.fade], **({"act": s.activity} if s.activity else {})}
    o = {"mesh": "people/%s.glb" % name, "moves": moves, "bytes": os.path.getsize(base + ".glb")}; eye = A.u("<3f", m.main.d, 80)
    if any(eye): o["eyes"] = [round(-eye[1] * INCH, 3), round(eye[0] * INCH, 3), round(eye[2] * INCH, 3)]
    return o, made


def make(E, fs, dirs, name, sha, file):
    """the file of one map and the models it lacks; -> what living.json keeps of it. A map without people gets a file that says so"""
    t0 = time.perf_counter(); M = Map(E, fs, dirs); scripts, want = M.build(); pd = os.path.join(OUT_ROOT, "people"); models, made = {}, 0
    if want: os.makedirs(pd, exist_ok=True)
    count = {}
    for a in M.actors.values(): count[a["model"]] = count.get(a["model"], 0) + 1 + 100 * (a["there"] == "start")
    for p in sorted(want, key=lambda p: -count[p]):                         # first those who are seen most; when time is up the rest is left out, not the map
        if time.perf_counter() - t0 > SECONDS: models[p] = {"error": "no time left"}; continue
        try: models[p], new = model(fs, p, sorted(want[p]), pd); made += new
        except Exception as e: models[p] = {"error": "%s: %s" % (type(e).__name__, str(e)[:160])}
    for a in M.actors.values():                                              # not all in step: each has their own way to stand
        n = [w for w, v in models[a["model"]].get("moves", {}).items() if v.get("act") == "ACT_IDLE" and v["loop"]]
        if len(n) > 1: a["move"] = n[a["id"] % len(n)]
    acts = [a for a in M.actors.values() if "mesh" in models[a["model"]]]; ids = {a["id"] for a in acts}; scripts = [s for s in scripts if ids & set(s["actors"])]
    doc = {"format": "RYKERS SCENES", "version": 1, "people_only": 1, "map": name, "bsp_sha": sha, "counts": {"actors": len(acts), "there": sum(a["there"] == "start" for a in acts), "models": sum("mesh" in m for m in models.values())},
           "scripts": scripts, "actors": acts, "models": models}
    return dict(doc["counts"], new=made, mb=round(sum(m.get("bytes", 0) for m in models.values()) / 1048576, 1), left_out=sorted({m["error"] for m in models.values() if "error" in m})[:8], bytes=entsjson.write(file, doc))


def main(key, name, out=None):
    out = out or os.path.join(OUT_ROOT, *key.split("/"), name)
    if not inside(out, OUT_ROOT): sys.exit("refusing to write outside " + OUT_ROOT)
    dirs = epgames.game_dirs(key); data, _where = find_map(name, dirs)
    if data is None: sys.exit("map not found")
    h = hashlib.sha256()
    for i in range(0, len(data), 1 << 24): h.update(data[i:i + (1 << 24)])
    bsp = BSP(data, name).load(); fs = FileSystem(lambda s: None); fs.add_zip(bsp.pak(), "pak")
    for d in dirs: fs.add_game(d)
    print(json.dumps(make(bsp.entities(), fs, dirs, name, h.hexdigest(), os.path.join(out, name + ".scenes.json")))); return 0


if __name__ == "__main__":
    a = sys.argv[1:]; o = None
    if "--out" in a: i = a.index("--out"); o = a[i + 1]; del a[i:i + 2]
    if len(a) != 2: print(__doc__); sys.exit(2)
    sys.exit(main(a[0], a[1], o))
