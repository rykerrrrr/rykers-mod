"""goldlamps: a map's lamps -> <map>.lights.txt (RYKERS LIGHTS 1, the lines maplights\\lights.py writes): light and light_spot entities, and the glowing
faces most of these maps are lit by (from lights.rad / info_texlights when there, else textures marked "~")."""
import math
import numpy as np
import goldbsp as gb

K, END, MOST, MOST_FACES = 0.5, 8.0, 4000, 1500


def colour(e, key="_light"):
    v = gb.vec(e.get(key) or "255 255 255 200", 4); n = len(str(e.get(key) or "x x x x").replace(",", " ").split())
    if n == 1: v = [255.0, 255.0, 255.0, v[0]]
    elif n == 2: v = [v[0], v[0], v[0], v[1]]
    elif n == 3: v[3] = 255.0
    return [min(max(c / 255, 0), 1) for c in v[:3]], max(v[3], 0)


def direction(e, by):
    """The way a lamp or sun shines (map axes): at its target, else by pitch and yaw (-90 is straight down)"""
    t = by.get(e.get("target", "").lower())
    if t is not None:
        d = np.subtract(gb.vec(t.get("origin")), gb.vec(e.get("origin")))
        if np.linalg.norm(d) > 1: return d / np.linalg.norm(d)
    a = gb.vec(e.get("angles")); g = gb.num(e, "angle"); y = a[1] or (g if g > 0 else 0)
    if g == -1: return np.array([0, 0, 1.0])
    if g == -2: return np.array([0, 0, -1.0])
    p = math.radians(gb.num(e, "pitch") if e.get("pitch") not in (None, "") else a[0]); y = math.radians(y)
    return np.array([math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p)])


def named(b): return {e["targetname"].lower(): e for e in reversed(b.ents) if e.get("targetname")}


def sun(b):
    es = [e for e in b.ents if e.get("classname") == "light_environment"] or [e for e in b.ents if e.get("classname") == "light_spot" and gb.num(e, "_sky")]
    if not es: return None
    e = max(es, key=lambda x: colour(x)[1]); d = -direction(e, named(b)); c, B = colour(e); g = gb.turn(d)
    return {"to": g, "elev": round(math.degrees(math.asin(max(-1, min(1, g[2])))), 1), "heading": round(math.degrees(math.atan2(-g[0], g[1])) % 360, 1), "color": [round(x * 255) for x in c], "bright": B,
            "ambient": gb.vec(e["_diffuse_light"], 4) if e.get("_diffuse_light") else None}


def rad(files, b):
    out = {}
    for n in ("lights.rad", "maps/%s.rad" % b.name):
        for ln in (files.read(n) or b"").decode("latin-1").splitlines():
            p = ln.split("//")[0].split()
            if len(p) >= 4: v = [gb.atof(x) for x in p[1:5]]; out[p[0].lower()] = (v[:3], v[3] if len(v) > 3 else 255.0)
            elif len(p) == 2: out[p[0].lower()] = ([gb.atof(p[1])] * 3, 255.0)
    for e in b.ents:
        if e.get("classname") == "info_texlights":
            for k, v in e.items():
                if k not in ("classname", "origin", "_more"): x = gb.vec(v, 4); out[k.lower()] = (x[:3], x[3] or 255.0)
    return out


def glowing(b, T, table):
    """[(place, out, colour, level at 100 units)]: faces of the same glowing texture within a 128 unit cell are one lamp"""
    g = {}; off = {}
    pid = gb.part_ids(b.ents)
    skip = set()
    for i, e in enumerate(b.ents):
        mi = gb.model_of(e)
        if 0 < mi < len(b.models):
            m = b.models[mi]
            for fi in range(m.firstface, m.firstface + m.numfaces):
                off[fi] = np.array(gb.vec(e.get("origin")))
                if not gb.draws(e.get("classname", "")): skip.add(fi)
    for fi in range(len(b.faces)):
        n = b.texname(fi).lower(); hit = table.get(n)
        if b.bad_faces[fi] or fi in skip or not (hit or n[:1] == "~" or n[2:3] == "~" and n[:1] in "+-"): continue
        P = b.points(fi) + off.get(fi, 0); a = np.linalg.norm(np.cross(P - P[0], np.roll(P, -1, 0) - P[0]).sum(0)) / 2
        if a < 16: continue
        N = b.normal(fi); c = P.mean(0); k = (n, tuple(np.round(N, 1)), *np.floor((c + N) / 128).astype(int)); x = g.setdefault(k, [np.zeros(3), 0.0, N, n, hit]); x[0] += c * a; x[1] += a
    out = []
    for c, a, N, n, hit in g.values():
        if hit: col = np.maximum(hit[0], 0); B = hit[1] * max(col.max(), 1) / 255
        else:
            t = T.rgba(n)
            if t is None: continue
            q = t[..., :3].reshape(-1, 3).astype(float); s = q.sum(1); col = q[s >= np.percentile(s, 70)].mean(0); B = 8000.0
        col = np.asarray(col, float) / max(col.max(), 1); level = (B / 114) ** 0.6 * 264 * a / (math.pi * 1e4)
        out.append((c / a + N * 8, N, col, level))
    return sorted(out, key=lambda x: -x[3])[:MOST_FACES]


def write(b, T, files, path):
    L, whose, by = [], {}, named(b); st = {"off": 0, "faint": 0, "entities": 0, "faces": 0}
    P = lambda o: "%.2f %.2f %.2f" % tuple(gb.xyz(o))
    for i, e in enumerate(b.ents):
        c = e.get("classname", "").lower()
        if c not in ("light", "light_spot") or gb.num(e, "_sky"): continue
        if int(gb.num(e, "spawnflags")) & 1: st["off"] += 1; continue
        col, B = colour(e); far = 100 * math.sqrt(max(B, 0) / END) / max(gb.num(e, "_fade", 1.0) or 1.0, 0.1) * gb.UNIT
        if B < 5 or max(col) < 0.02 or len(L) >= MOST: st["faint"] += 1; continue
        s = "%s %.3f %.3f %.3f %.1f %.2f" % (P(gb.vec(e.get("origin"))), *col, K * B, min(max(far, 1), 40))
        if c == "light_spot":
            d = gb.turn(direction(e, by)); a = gb.num(e, "_cone", 10) or 10; z = max(a, gb.num(e, "_cone2", a)); s = "spot %s %.3f %.3f %.3f %.1f %.1f" % (s, *d, min(a, 89), min(z, 89))
        else: s = "point " + s
        whose[i] = len(L); L.append(s); st["entities"] += 1
    table = rad(files, b)
    for c, N, col, level in glowing(b, T, table):
        if level < 5 or len(L) >= MOST: st["faint"] += 1; continue
        L.append("spot %s %.3f %.3f %.3f %.1f %.2f %.3f %.3f %.3f 50.0 85.0" % (P(c), *col, min(K * level, 400), min(max(math.sqrt(level / END) * 100 * gb.UNIT, 1), 40), *gb.turn(N))); st["faces"] += 1
    st["table"] = len(table)
    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("RYKERS LIGHTS 1\n# %s: %d lights (%d entities, %d glowing faces). GTA metres from the glb's origin.\n" % (gb.safe(b.name), len(L), st["entities"], st["faces"]) + "".join(x + "\n" for x in L))
    return st, whose
