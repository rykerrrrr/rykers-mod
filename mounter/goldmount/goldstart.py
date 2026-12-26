"""goldstart: the last step of a GoldSource map: where you come in, with the trains, lifts and open doors where they stand when the map runs.
A train stands at its first path point, not where the map draws it: a start in a tram is on the tunnel's floor, or on nothing, for a step that
only knows the map file. A person is a box (hull 1: 32x32x72 units, its middle is tested), as in the game the map is from.
It also takes the landmark off a level change that would put you in solid rock (a way nobody goes in its own game): you come in at that map's start.

  python -I goldstart.py --step <mod folder> <game key> <map> <bsp file> <folder of the made map>"""
import os, sys, json, math, re
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
import numpy as np
import goldbsp as G

U = G.UNIT; HALF = 36; UP = np.array([0, 0, 1.0])
STARTS = ("info_player_start", "info_player_coop", "info_player_deathmatch", "info_player_dm2", "info_ctfspawn", "info_landmark")
low = lambda e, k: str(e.get(k) or "").strip().lower()
gta = lambda P: np.stack([-P[:, 1], P[:, 0], P[:, 2]], 1) * U
src = lambda P: np.stack([P[:, 1], -P[:, 0], P[:, 2]], 1) / U


def about(axis, deg):
    a = np.array(axis, float); n = np.linalg.norm(a)
    if n < 1e-6: return np.eye(3)
    x, y, z = a / n; c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg)); k = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) * c + s * k + (1 - c) * np.outer([x, y, z], [x, y, z])


def of_quat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


class Placed:
    """the map's solid, with its parts where the entity runtime puts them when the map starts (LIVING-MAPS.md)"""
    def __init__(s, b, J):
        s.b, s.E = b, J["ents"]; s.names = {}
        for e in s.E:
            if e.get("name"): s.names.setdefault(e["name"].lower(), []).append(e)
        s.ids = {e["id"]: e for e in s.E}; raw = b.ents; s.solid = []; s.at = {}
        for i, p in G.part_ids(raw).items():
            k, e = G.model_of(raw[i]), s.ids.get(i)
            if not 0 < k < len(b.models) or e is None: continue
            r, t = s.whole(e); s.at[p] = (r, t); kv = e.get("kv") or {}
            c, f = e["class"], e.get("flags", 0)          # as mapcore.h begin()
            if kv.get("nosolid") or c == "func_illusionary" or f & 8 and c in ("func_door", "func_door_rotating") or f & 1 and c == "func_rot_button" or f & 64 and c == "func_rotating" or f & 1 and c == "func_wall_toggle": continue
            if c in ("func_brush", "func_wall") and (kv.get("solidity") == "1" or kv.get("startdisabled") == "1"): continue
            s.solid.append((p, k, np.array(G.vec(raw[i].get("origin"))), r, t))

    def point(s, name, but=None):
        return next((e for e in s.names.get((name or "").lower(), ()) if e["class"].startswith("path_") and e is not but), None)

    def own(s, e):
        m = e.get("move") or {}; k = m.get("type"); f = float(m.get("start") or 0); r, t = np.eye(3), np.zeros(3)
        if k in ("slide", "platrot"): t = np.array(m["dir"], float) * m["dist"] * f
        if k in ("turn", "platrot"):
            r = about(m["axis"], m["deg"] * f); p = np.array(m["pivot"], float); t = t + p - r @ p
        if k == "track":
            a = s.ids.get(m.get("first")) or s.point((e.get("kv") or {}).get("target"))
            if a is None: return r, t
            n = s.point((a.get("kv") or {}).get("target"), a); at = np.array(a["pos"], float); d = np.zeros(3)
            if m.get("orient") and n is not None:
                d = np.array(n["pos"], float) - at
                if m["orient"] == 2 and m.get("wheels", 0) > .1: d = s.along(a, n, m["wheels"]) - at
            if e.get("flags", 0) & 1: d = d * [1, 1, 0]
            if np.linalg.norm(d) > .01:
                y = -d / np.linalg.norm(d); x = np.cross(y, UP)
                if np.linalg.norm(x) > .01: x = x / np.linalg.norm(x); r = np.stack([x, y, np.cross(x, y)], 1) @ of_quat(e["rot"]).T
            t = at + [0, 0, m.get("height", 0)] - r @ np.array(m["pivot"], float)
        return r, t

    def along(s, a, n, d):
        for _ in range(8):
            p, q = np.array(a["pos"], float), np.array(n["pos"], float); l = np.linalg.norm(q - p); after = s.point((n.get("kv") or {}).get("target"), n)
            if d <= l or after is None: return q if l < 1e-4 else p + (q - p) * min(d, l + .01) / l
            d -= l; a, n = n, after
        return np.array(a["pos"], float)

    def whole(s, e, n=0):
        r, t = s.own(e); p = next(iter(s.names.get(str(e.get("parent") or "").lower(), ())), None) if e.get("parent") else None
        if p is None or p is e or n > 8: return r, t
        R, T = s.whole(p, n + 1); return R @ r, R @ t + T

    def hit(s, P, hull=1):
        """What a person whose middle is at P (map units) is in: 0 nothing, -1 the map, else a part"""
        P = np.asarray(P, float).reshape(-1, 3); out = np.where(s.b.contents_many(P, hull) == G.SOLID, -1, 0)
        for p, k, o, r, t in s.solid:
            i = np.nonzero(out == 0)[0]
            if not len(i): break
            c = s.b.contents_many(src((gta(P[i]) - t) @ r) - o, hull, k); out[i[c == G.SOLID]] = p
        return out

    def stand(s, p, most=1600):
        """The middle of a person who comes in at p -> (where they stand, on what), or (None, 0)"""
        p = np.array(p, float)
        for dx, dy in [(0, 0)] + [(round(d * math.cos(a)), round(d * math.sin(a))) for d in (16, 32, 48, 64) for a in np.arange(8) * math.pi / 4]:
            q = p + [dx, dy, 0]; up = np.arange(0, 41, 1.0); free = np.nonzero(s.hit(q + up[:, None] * UP) == 0)[0]
            if not len(free): continue
            q = q + [0, 0, up[free[0]]]
            for a in range(0, most, 200):
                z = np.arange(a, a + 200, 1.0); h = s.hit(q - z[:, None] * UP); i = np.nonzero(h)[0]
                if len(i): return q - [0, 0, max(0, z[i[0]] - 1)], int(h[i[0]])
        return None, 0


def start(pl):
    for c in STARTS:
        for e in pl.b.ents:
            if low(e, "classname") != c or not e.get("origin"): continue
            q, on = pl.stand(G.vec(e["origin"]))
            if q is not None: return q, on, round(G.angles(e)[1] % 360, 1), c
    return None


def marks(b): return {low(e, "targetname"): np.array(G.vec(e.get("origin"))) for e in reversed(b.ents) if low(e, "classname") == "info_landmark" and e.get("targetname")}


def trains(b): return {low(e, "globalname") for e in b.ents if low(e, "classname") in ("func_tracktrain", "func_train", "func_plat", "func_platrot", "func_door") and e.get("globalname")}


def blind(b, J, folder):
    """Level changes you walk into, whose landmark puts every place you can touch them from in rock -> their landmark is taken off"""
    seen, n, mine, own = {}, 0, marks(b), trains(b); rng = np.random.default_rng(3)
    for o in J["ents"]:
        if o["class"] != "trigger_changelevel" or o.get("name") or o.get("flags", 0) & 2: continue
        kv = o["kv"]; to, mk, e = str(kv.get("map") or "").lower(), str(kv.get("landmark") or "").lower(), b.ents[o["id"]] if o["id"] < len(b.ents) else {}
        k = G.model_of(e)
        if not re.fullmatch(r"[a-z0-9_-]+", to):
            continue
        base = os.path.realpath(folder); f = os.path.realpath(os.path.join(base, to + ".bsp"))
        if not os.path.normcase(f).startswith(os.path.normcase(base) + os.sep) or not os.path.isfile(f):
            continue
        if mk not in mine or not 0 < k < len(b.models): continue
        if to not in seen:
            try: c = G.BSP(open(f, "rb").read(), to); seen[to] = (c, marks(c), trains(c))
            except Exception: seen[to] = None
        if not seen[to] or mk not in seen[to][1] or own & seen[to][2]: continue   # with a train in both you come out in it
        c, there, _ = seen[to]; org, g = np.array(G.vec(e.get("origin"))), np.array([16, 16, 36.0])
        P = rng.uniform(b.models[k].mins + org - g, b.models[k].maxs + org + g, (3000, 3)); P = P[b.contents_many(P, 1) == G.EMPTY]
        if len(P) < 5: continue
        Q = P + there[mk] - mine[mk]
        if (c.contents_many(Q, 1) == G.SOLID).all() and (c.contents_many(Q, 3) == G.SOLID).all(): kv["landmark_was"] = kv.pop("landmark"); n += 1
    return n


def put(p, J):
    with open(p + ".tmp", "w", encoding="utf-8", newline="\n") as f: json.dump(J, f, separators=(",", ":"), ensure_ascii=False)
    os.replace(p + ".tmp", p)


def step(a):
    d, key, name, bsp, folder = a[:5]; b = G.BSP(open(bsp, "rb").read(), name.lower())
    w = next((os.path.join(folder, f) for f in sorted(os.listdir(folder)) if f.endswith(".world.json")), None); en = w and w[:-len("world.json")] + "ents.json"
    if not w or not os.path.isfile(en): print("no world.json or no ents.json: nothing to do"); return 0
    W, J = json.load(open(w, encoding="utf-8")), json.load(open(en, encoding="utf-8")); pl = Placed(b, J); s = start(pl); n = blind(b, J, os.path.dirname(bsp))
    if n: put(en, J)
    if s:
        q, on, h, c = s; p = G.xyz(q - [0, 0, HALF], 3); was = W["start"]["pos"]; f = W["line"].split("|"); at = W["place"]["at"]
        W["start"] = {"pos": p, "heading": h, "class": c, "how": "on part %d" % on if on > 0 else "on its floor", "was": was}
        f[7] = "%.2f %.2f %.2f %g" % (*(round(at[i] + p[i], 2) for i in range(3)), h); W["line"] = "|".join(f); put(w, W)
        print(name, "start", p, W["start"]["how"], "was", was, "; level changes without their landmark:", n)
    else: print(name, "no start where a person fits; level changes without their landmark:", n)
    return 0


if __name__ == "__main__":
    if sys.argv[1:2] != ["--step"] or len(sys.argv) < 7: print(__doc__); sys.exit(2)
    sys.exit(step(sys.argv[2:]))
