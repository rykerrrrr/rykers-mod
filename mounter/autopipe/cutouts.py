"""Pictures that are only cut out are no glass. Source writes $translucent on trees, fences, grates, ladders, roofs and signs; drawn as glass they come after the
game's fog and light: black in the mist, with the edge of their card in the air, and not at all where a drawer has no glass (the map plugin).
  python -I cutouts.py <map.glb> [<new.glb>]                 a repaired copy beside it (<name>t.glb) with its .lights.txt; nothing is written when all is well
  python -I cutouts.py --list <maps.txt> <folder> [map,map] [--root <mount\\out>]    every listed map that needs it, into <folder>/<same path>; prints the lines maps.txt would get
  python -I cutouts.py --in-place <map.glb>                  the converter's step, before the look and the grass
  --keep a,b   materials (parts of their names) that stay glass         --why   what each picture was taken for
No game files are needed. Goes by the part of the picture that the triangles show, never by a list of names:
  open = share of it with alpha < .05, full = share > .9, soft = share of what isn't open that is half clear and even (its neighbours too: an edge isn't)
  cut    soft <= 6 of 100 (3 when the name says glass), something open, something full     -> MASK at 0.5, in the first pass with the walls. The picture is made ready for that (cut_ready): thin
                                                                 branches keep their share, and what is clear takes the colour of what is next to it, no rim far away
  solid  all of it full, or it hides 4/5 and more everywhere  -> no alpha (a roof, a cable, a dim painted window); a name with "glass" in it needs all of it full
  both   a frame with its panes, a wall with a window in it: solid parts (a tenth and more) with a sharp border to what is half clear -> drawn twice over the same triangles: the solid
                                                                 texels cut out in the first pass, the panes as glass as before
  split  a model's sheet with panes among solid pieces        -> the pieces without a soft spot leave as cut, the panes stay glass
  else   it is soft: glass, smoke, clouds, dirt, light: stays as it is
A cut-out is lit by the game, also when its material file says unlit: what is unlit is laid over the finished picture, without fog."""
import json, os, re, shutil, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(2, HERE); sys.dont_write_bytecode = True
import numpy as np
import chunks, glbparts

VERSION = 1
SOFT, OPEN, FULL, HIDES, FRAME = .06, .02, .04, .8, .1
GLASS = re.compile(r"glass|window|water|cloud|smoke|fog|beam|shield", re.I)
GLOWS = re.compile(r"screen|monitor|disp|sign|neon|light|lamp|text", re.I)   # these may stay unlit
LISTS = ("bufferViews", "accessors", "meshes", "nodes", "materials", "images", "textures", "samplers")   # as grass.py has them


# ---------------------------------------------------------------- the picture
def twice_as_big(a):
    """Between the texels a soft curve (Mitchell): thin slanting blades of a 128 pixel sprite are smooth from near by, not steps and beads"""
    a = a.astype(np.float64); w = np.array([-.0234, .7821, .2561, -.0147])   # the texels at 1.25, .25, .75 and 1.75 from the new one
    w /= w.sum()
    for ax in (0, 1):
        e = np.pad(a, [(2, 2) if k == ax else (0, 0) for k in range(3)], "edge"); n = a.shape[ax]; at = lambda s: np.take(e, np.arange(n) + 2 + s, ax)
        lo, hi = sum(c * at(-s) for c, s in zip(w, (-1, 0, 1, 2))), sum(c * at(s) for c, s in zip(w, (-1, 0, 1, 2)))
        a = np.stack([lo, hi], ax + 1).reshape([n * 2 if k == ax else a.shape[k] for k in range(3)])
    return a.clip(0, 255).round().astype(np.uint8)


def cut_ready(rgba, big=False):
    """A sprite with soft edges -> one for an alpha test at 0.5. Its alpha is made stronger until, in the picture and its next four halvings, about as much
    is left standing as the soft one covers (thin blades would go at half size, or thick ones turn to blocks); hidden colour is taken from the nearest seen."""
    a = rgba[..., 3].astype(np.int64); c = rgba[..., :3].astype(np.float64); w = np.where(a >= 64, (a / 255.0) ** 2, 0); col, sw = c * w[..., None], w.copy(); out, done = c.copy(), a >= 100
    for r in (1, 2, 4, 8, 16, 32, 64):   # wider and wider means of what is seen
        for ax in (0, 1):
            col, sw = sum(np.roll(col, s, ax) for s in (-r, 0, r)), sum(np.roll(sw, s, ax) for s in (-r, 0, r))
        f = ~done & (sw > 1e-3); out[f] = col[f] / sw[f][:, None]; done |= f
    if big:
        x = twice_as_big(np.concatenate([out, a[..., None]], 2)); out, a = x[..., :3].astype(np.float64), x[..., 3].astype(np.int64)
    seen = a.mean() / 255; best = None
    q = np.pad(a, ((0, -a.shape[0] % 32), (0, -a.shape[1] % 32)))
    want = 1.05 * a.sum() / 255 / q.size
    for g in np.arange(1.0, 3.01, 0.125) if seen > 0 else ():
        x = np.minimum(255, q * g).astype(np.int64); off = 0
        for w in (1, 1.5, 1.5, 1.5, 1):
            off += w * abs((x >= 128).mean() / want - 1); x = (x[0::2, 0::2] + x[1::2, 0::2] + x[0::2, 1::2] + x[1::2, 1::2]) // 4
        if best is None or off < best[0] - 1e-9:
            best = off, g
    g = best[1] if best else 1.0
    return np.concatenate([out.clip(0, 255), np.minimum(255, a * g)[..., None]], 2).astype(np.uint8), float(g)


def around(a, f):
    p = np.pad(a, 1, "wrap"); return f([p[y:y + a.shape[0], x:x + a.shape[1]] for y in range(3) for x in range(3)])


def soft_spots(al):
    """Half clear and even: glass and smoke, not the edge of something."""
    return (al > .1) & (al < .9) & (around(al, np.maximum.reduce) - around(al, np.minimum.reduce) < .2)


def places(n):
    """Where to look on a triangle: spread evenly but never in rows, which could miss every bar of a fence. Few triangles: more places."""
    k = np.arange(1, min(4096, max(64, 40000 // max(n, 1))) + 1); u, v = (k * .7548776662466927) % 1, (k * .5698402909980532) % 1; f = u + v > 1; u, v = np.where(f, 1 - u, u), np.where(f, 1 - v, v); return np.c_[u, v, 1 - u - v]


def texels(al, uv):
    """uv (n, 3, 2): the texel under each of the places on each triangle -> rows, columns (n, places)"""
    p = np.einsum("kc,ncd->nkd", places(len(uv)), uv); return np.floor(p[..., 1] * al.shape[0]).astype(np.int64) % al.shape[0], np.floor(p[..., 0] * al.shape[1]).astype(np.int64) % al.shape[1]


def verdict(rgba, uv, name="", limits=None):
    """rgba: the picture; uv (n, 3, 2): every triangle that shows it -> ("cut" | "solid" | "split" | "glass", {numbers}, per triangle: soft texels, full texels)"""
    al = rgba[..., 3].astype(np.float32) / 255; uv = np.nan_to_num(np.asarray(uv, np.float64).reshape(-1, 3, 2), posinf=0, neginf=0); soft = soft_spots(al); e1, e2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    W = np.abs(e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]); y, x = texels(al, uv); A, S = al[y, x], soft[y, x]
    if W.sum() < 1e-9: A, S, W = al.reshape(1, -1), soft.reshape(1, -1), np.ones(1)   # it shows one dot of it: the whole picture says it
    W = W / W.sum(); m = lambda q: float(W @ q.mean(1))
    n = {"open": m(A < .05), "full": m(A > .9), "mean": m(A), "soft": min(m(S) / max(m(A > .05), 1e-9), float(soft.sum() / max((al > .05).sum(), 1)))}; clear = m(A < .55); glass = bool(GLASS.search(name))
    n = {k: round(v, 3) for k, v in n.items()}; mid = 1 - n["open"] - n["full"]
    if n["full"] >= .98 and n["open"] < .002 or not glass and n["mean"] >= HIDES and clear <= .02 and n["open"] < .002: r = "solid"
    elif n["soft"] <= (SOFT / 2 if glass else SOFT) and (n["open"] >= OPEN or n["full"] >= .9) and n["full"] >= FULL and mid <= 4 * n["full"]: r = "cut"
    elif framed(rgba, n["full"]): r = "both"
    elif not glass and n["full"] >= .15 and n["open"] + n["full"] >= .4: r = "split"
    else: r = "glass"
    return r, n, S.mean(1), (A > .9).mean(1)


def fills_in(a):
    """How much more than it should the picture covers when it is small (the drawer keeps as many texels as pass in the big one, but of even thin bars all pass or none)"""
    a = a[..., 3].astype(np.int64); s = (a >= 128).mean(); most = 0
    for _ in range(4):
        if min(a.shape) < 16: break
        a = a[:a.shape[0] // 2 * 2, :a.shape[1] // 2 * 2]; a = (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) // 4; k = np.sort(a.ravel())[::-1][max(int(s * a.size) - 1, 0)]; most = max(most, (a >= max(k, 1)).mean() - s)
    return float(most)


def framed(rgba, full):
    """Solid parts with a sharp border to what is half clear: a frame with its panes, bars, a wall with a window in it. A cloud or a beam gets there softly."""
    al = rgba[..., 3] / 255
    ring = (around(al, np.maximum.reduce) > .9) & (al <= .9) & (al >= .05); return bool(full >= FRAME and ring.any() and (al[ring] > .75).mean() <= .3 and fills_in(frame_and_pane(rgba)[0]) <= .15)


def frame_and_pane(rgba):
    """-> the picture of the solid parts, with their soft edge, and of the rest: each texel is in one of them"""
    al = rgba[..., 3]; on = al > 229; on |= around(on, np.logical_or.reduce) & (al >= 153); f, p = rgba.copy(), rgba.copy(); f[..., 3] = np.where(on, 255, 0); p[on, 3] = 0; return cut_ready(f)[0], p


def pieces(T, n):
    """T (k, 3) triangles over n corners -> for each triangle the number of the connected piece it is in"""
    l = np.arange(n)
    while True:
        a = l[T].min(1); b = l.copy(); np.minimum.at(b, T.ravel(), np.repeat(a, 3)); b = b[b]
        if (b == l).all(): return l[T[:, 0]]
        l = b


# ---------------------------------------------------------------- the glb
class Doc:
    """A glb's JSON and its bytes in memory; what comes new goes to the end of the bytes."""

    def __init__(s, j, b):
        s.j, s.b = j, b
        for k in LISTS: j.setdefault(k, [])

    def view(s, i):
        v = s.j["bufferViews"][i]; o = v.get("byteOffset", 0); return s.b[o:o + v["byteLength"]]

    def add(s, d, target=None):
        s.b += bytes(-len(s.b) % 4); s.j["bufferViews"].append({"buffer": 0, "byteOffset": len(s.b), "byteLength": len(d), **({"target": target} if target else {})}); s.b += d; return len(s.j["bufferViews"]) - 1

    def acc(s, i):
        a = s.j["accessors"][i]; v = s.j["bufferViews"][a["bufferView"]]; n = chunks.NC[a["type"]]; t = np.dtype(chunks.CT[a["componentType"]])
        if "sparse" in a or v.get("byteStride", n * t.itemsize) != n * t.itemsize: raise ValueError("accessor %d isn't plain" % i)
        r = np.frombuffer(bytes(s.b[(o := v.get("byteOffset", 0) + a.get("byteOffset", 0)):o + a["count"] * n * t.itemsize]), t).reshape(-1, n)
        return r.astype(np.float32) / np.iinfo(t).max if a.get("normalized") else r

    def put(s, i, d):
        """the numbers of an accessor written again, as many as it had"""
        a = s.j["accessors"][i]; o = s.j["bufferViews"][a["bufferView"]].get("byteOffset", 0) + a.get("byteOffset", 0); d = d.astype(chunks.CT[a["componentType"]]).tobytes(); s.b[o:o + len(d)] = d


def first_pass(m, cut):
    """The material drawn with the walls: with holes, or without"""
    x = m.setdefault("extras", {}); l = x.get("rykers_look"); m.pop("alphaCutoff", None); m.pop("alphaMode", None)
    if cut: m["alphaMode"], m["alphaCutoff"] = "MASK", .5
    if l and l.get("kind") == "glass":   # what looksmount gave it as glass goes: the mirror shine, the weaker bumps
        l["kind"] = "solid"; p = m.setdefault("pbrMetallicRoughness", {})
        if p.get("roughnessFactor", 1) <= .15 and "metallicRoughnessTexture" not in p: p["roughnessFactor"] = .5
        if (m.get("normalTexture") or {}).get("scale") == .6: m["normalTexture"]["scale"] = 1.0
        if set(l) == {"version", "kind"}: del x["rykers_look"]
    x["rykers_cut"] = {"version": VERSION, "as": "cut" if cut else "solid"}


def light_it(m):
    e = m.get("extensions") or {}
    if "KHR_materials_unlit" not in e or GLOWS.search(m.get("name", "")): return False
    del e["KHR_materials_unlit"]
    if not e: del m["extensions"]
    return True


def candidate(m, keep=()):
    x = m.get("extras") or {}; k = (x.get("rykers_look") or {}).get("kind"); p = m.get("pbrMetallicRoughness") or {}
    return (m.get("alphaMode") == "BLEND" and k in (None, "glass", "solid") and not x.get("additive") and x.get("blend") != "additive" and "baseColorTexture" in p and p.get("baseColorFactor", [1] * 4)[3] >= .95
            and "frames" not in (x.get("rykers_look") or {}) and (x.get("rykers_render") or {}).get("amount", 255) >= 242 and not any(q in m.get("name", "").lower() for q in keep))


def mark(D, keep=(), log=None):
    """Every see-through picture of the glb judged and what is only cut out moved to the first pass -> report. D changes."""
    j = D.j; M = j["materials"]; r = {"cut": [], "solid": [], "split": [], "both": [], "stay": [], "lit": [], "pictures": 0, "grown": 0}; size = len(D.b); why = {}
    prims, image = {}, lambda t: j["textures"][t["index"]]["source"]
    for me in j["meshes"]:
        for p in me["primitives"]: prims.setdefault(p.get("material"), []).append(p)
    old = len(M); todo = [i for i, m in enumerate(M) if candidate(m, keep) and i in prims]; said, pics = {}, {}
    for i in todo:
        P = [p for p in prims[i] if "TEXCOORD_0" in p["attributes"] and "indices" in p and p.get("mode", 4) == 4]; s = image(M[i]["pbrMetallicRoughness"]["baseColorTexture"]); nm = M[i].get("name", "")
        if "bufferView" not in j["images"][s]: raise ValueError("a map in cells: make it anew")
        if s not in pics: pics[s] = chunks.unpng(bytes(D.view(j["images"][s]["bufferView"])))
        if not P or len(P) != len(prims[i]): continue
        if pics[s].shape[2] < 4: v = ("solid", {}, None, None)
        else: v = verdict(pics[s], np.concatenate([D.acc(p["attributes"]["TEXCOORD_0"])[D.acc(p["indices"]).ravel()].reshape(-1, 3, 2) for p in P]), nm)
        if v[0] == "split":   # by pieces that hang together: a pane and its frame in one face stay together
            at, lists = 0, []
            for p in P:
                T = D.acc(p["indices"]).reshape(-1, 3).astype(np.int64); q = pieces(T, j["accessors"][p["attributes"]["POSITION"]]["count"]); k = len(T); _, q = np.unique(q, return_inverse=True); c = np.bincount(q)
                go = (np.bincount(q, v[2][at:at + k]) / c <= .01) & (np.bincount(q, v[3][at:at + k]) / c >= .05); lists.append((p, T, go[q])); at += k
            part = sum(int(g.sum()) for _, _, g in lists) / max(at, 1); v[1]["leaves"] = round(part, 3)
            if part < .05 or any(sum(p["indices"] == q["indices"] for ps in prims.values() for q in ps) > 1 for p in P): v = ("glass",) + v[1:]
            else: v = ("split", v[1], lists)
        said[i] = v; why[nm] = (v[0], v[1]); r[{"glass": "stay"}.get(v[0], v[0])].append(nm)
        if log: log("%-6s %-60s %s" % (v[0], nm[-60:], v[1]))
    twins = {}; alone = lambda s: all(said.get(i, ("",))[0] == "both" for i, m in enumerate(M[:old]) if refs(m, s, image))   # nothing else shows this picture
    for i, v in said.items():
        if v[0] == "split":
            first_pass(m := json.loads(json.dumps(M[i])), True); light_it(m); M.append(m); new = len(M) - 1
            for p, T, go in v[2]:
                if go.all(): p["material"] = new; continue
                if not go.any(): continue
                D.put(p["indices"], np.concatenate([T[go], T[~go]]).ravel()); a = j["accessors"][p["indices"]]; a.pop("min", None); a.pop("max", None); n = int(go.sum()) * 3
                b = {**a, "byteOffset": a.get("byteOffset", 0) + n * np.dtype(chunks.CT[a["componentType"]]).itemsize, "count": a["count"] - n}; a["count"] = n; j["accessors"].append(b)
                me = next(q for q in j["meshes"] if any(z is p for z in q["primitives"])); me["primitives"].append({**p, "attributes": dict(p["attributes"]), "indices": len(j["accessors"]) - 1}); p["material"] = new
        elif v[0] == "both":
            first_pass(m := json.loads(json.dumps(M[i])), True); m["extras"]["rykers_cut"]["as"] = "frame"; light_it(m); M.append(m); new = len(M) - 1; M[i].setdefault("extras", {})["rykers_pane"] = 1
            for me in j["meshes"]: me["primitives"] += [{**p, "attributes": dict(p["attributes"]), "material": new} for p in me["primitives"] if p.get("material") == i]
            s = image(M[i]["pbrMetallicRoughness"]["baseColorTexture"]); d = twins[s] if s in twins else twins.setdefault(s, own_pictures(D, s, [chunks.png(flat(a)) for a in frame_and_pane(pics[s])], alone(s))); r["pictures"] += 2
            for q, k in ((m, d[0]), (M[i], d[1])):
                t = q["pbrMetallicRoughness"]["baseColorTexture"]; j["textures"].append({**j["textures"][t["index"]], "source": k}); t["index"] = len(j["textures"]) - 1
        elif v[0] != "glass": first_pass(M[i], v[0] == "cut"); light_it(M[i])
    for i, m in enumerate(M):
        if m.get("alphaMode") == "MASK" and i not in said and light_it(m): r["lit"].append(m.get("name", ""))
    # the pictures of what is cut, ready for an alpha test at 0.5: in the room the old one had when nothing else shows it and it fits
    cut = [i for i, v in said.items() if v[0] == "cut"]; users = {}
    for i, m in enumerate(M):
        for t in refs(m): users.setdefault(image(t), set()).add(i)
    for s in sorted({image(M[i]["pbrMetallicRoughness"]["baseColorTexture"]) for i in cut}):
        a, _ = cut_ready(pics[s]); a = flat(a); d = chunks.png(a); im = j["images"][s]; w = j["bufferViews"][im["bufferView"]]; mine = users[s] <= set(cut) and all(len(refs(M[i], s, image)) == 1 for i in users[s]); r["pictures"] += 1
        if mine and len(d) <= w["byteLength"] and sum(q.get("bufferView") == im["bufferView"] for q in j["images"]) == 1:
            o = w.get("byteOffset", 0); D.b[o:o + len(d)] = d; w["byteLength"] = len(d)
        elif mine: im["bufferView"] = D.add(d)
        else:
            j["images"].append({**im, "bufferView": D.add(d)}); n = len(j["images"]) - 1; was = {}
            for i in cut:
                t = M[i]["pbrMetallicRoughness"]["baseColorTexture"]
                if image(t) != s: continue
                if t["index"] not in was: j["textures"].append({**j["textures"][t["index"]], "source": n}); was[t["index"]] = len(j["textures"]) - 1
                t["index"] = was[t["index"]]
    r["grown"] = len(D.b) - size; r["why"] = why; r["changed"] = bool(cut or r["lit"] or r["solid"] or r["split"] or r["both"])
    u = {k for m in M for k in m.get("extensions", {})}
    if "extensionsUsed" in j:
        j["extensionsUsed"] = [k for k in j["extensionsUsed"] if k != "KHR_materials_unlit" or k in u]
        if not j["extensionsUsed"]: del j["extensionsUsed"]
    j.setdefault("extras", {})["rykers_cutouts"] = {"version": VERSION}
    return r


def own_pictures(D, s, pngs, over):
    """Two pictures out of the one with the number s -> their numbers; `over`: nobody needs the old one, the first takes its place"""
    I = D.j["images"]; a, b = ({**I[s], "bufferView": D.add(p)} for p in pngs)
    if over: I[s] = a
    else: I.append(a)
    I.append(b); return (s if over else len(I) - 2), len(I) - 1


def refs(m, s=None, image=None):
    """every {"index": n} of a picture in a material, blends and detail too"""
    out = []

    def walk(o, key=""):
        if isinstance(o, dict):
            if "index" in o and key.lower().endswith("texture") and (s is None or image(o) == s): out.append(o)
            for k, v in o.items(): walk(v, k)
        elif isinstance(o, list):
            for v in o: walk(v, key)
    walk(m); return out


def flat(a):
    """What stays hidden however small the picture gets has one colour: a smaller file"""
    on = a[..., 3] > 0
    for k in (1, 2, 4, 8, 16): on = np.logical_or.reduce([np.roll(on, (dy, dx), (0, 1)) for dy in (-k, 0, k) for dx in (-k, 0, k)])
    if on.all(): return a
    a = a.copy(); seen = a[a[..., 3] >= 128]; a[~on, :3] = seen[:, :3].mean(0) if len(seen) else 0; return a


# ---------------------------------------------------------------- a finished map
def shades(j):
    return "rykers_looks" in (j.get("extras") or {})


def shade_it(D, was):
    """What was glass has no shade of its own and would glow in a dark room: the one looksmount gives a face without baked light. `was`: the materials it had before -> how many"""
    try:
        from looksmount import shade
        from looksmount.enrich import placed
    except ImportError: return 0   # a map maker without the looks
    j = D.j; new = {i for i, m in enumerate(j["materials"]) if "rykers_cut" in (m.get("extras") or {})}; use = {}
    for ni, W in placed(j): use.setdefault(j["nodes"][ni]["mesh"], []).append(W)
    want = [p for mi, w in use.items() if len(w) == 1 and np.allclose(w[0], np.eye(4), atol=1e-6) for p in j["meshes"][mi]["primitives"] if p.get("material") in new and "_SHADE" not in p["attributes"] and "NORMAL" in p["attributes"]]
    if not want: return 0
    tri = [(D.acc(p["attributes"]["POSITION"]) @ W[:3, :3].T + W[:3, 3])[D.acc(p["indices"]).ravel()].reshape(-1, 3, 3).astype(np.float32) for mi, w in use.items() for W in w for p in j["meshes"][mi]["primitives"]
           if "indices" in p and stops_light(j["materials"][p["material"]] if "material" in p else {})]
    G = shade.Grid(np.concatenate(tri)); del tri
    for p in want:
        P, N = (D.acc(p["attributes"][k]).astype(float) for k in ("POSITION", "NORMAL")); s = shade.combine(G.at(P, N))
        if j["materials"][p["material"]].get("doubleSided"): s = np.maximum(s, shade.combine(G.at(P, -N)))
        if (s < .996).any():
            s = s.astype("<f4"); j["accessors"].append({"bufferView": D.add(s.tobytes(), 34962), "componentType": 5126, "count": len(s), "type": "SCALAR"}); p["attributes"]["_SHADE"] = len(j["accessors"]) - 1
    return len(want)


def stops_light(m):
    return m.get("alphaMode") != "BLEND" and (m.get("extras") or {}).get("rykers_cut", {}).get("as") not in ("cut", "frame") and ((m.get("extras") or {}).get("rykers_look") or {}).get("kind", "solid") == "solid"


def fix(src, dst, keep=(), log=None):
    """-> report. dst (another file, or src itself) is written only when something changes. The grass, which is the last of everything in the file, stays the last."""
    t0 = time.perf_counter(); j, at = glbparts.head(src); X = j.get("extras") or {}; r = {"written": False}
    if "rykers_cutouts" in X: return dict(r, note="done before")
    if os.path.isfile(os.path.join(os.path.dirname(src), os.path.basename(src).split("_full_v")[0] + ".chunks.json")): return dict(r, note="a map in cells: make it anew")
    if not any(candidate(m, keep) or m.get("alphaMode") == "MASK" and "KHR_materials_unlit" in (m.get("extensions") or {}) for m in j.get("materials", [])): return dict(r, note="nothing to do")
    with open(src, "rb") as f:
        f.seek(at); n, kind = struct.unpack("<I4s", f.read(8))
        if kind != b"BIN\0": raise ValueError("no bytes after the JSON")
        b = bytearray(f.read(n)); rest = f.read()   # chunks of others (people) go along
        f.seek(8); whole, = struct.unpack("<I", f.read(4))
    if len(b) != n or whole != at + 8 + n + len(rest): raise ValueError("this glb is cut off or has something behind it: make the map anew")
    for k in LISTS: j.setdefault(k, [])
    g = X.get("rykers_grass"); tail = None; root = j["scenes"][j.get("scene", 0)]
    if g:
        if not grass_last(j, g): raise ValueError("this glb was changed after its grass was put in: make the map anew")
        at0 = min([v["byteOffset"] for v in j["bufferViews"][g["was"][0]:]] or [len(b)]); tail = {k: j[k][w:] for k, w in zip(LISTS, g["was"])}, bytes(b[at0:]), at0, [x for x in root["nodes"] if x >= g["was"][3]]
        for k, w in zip(LISTS, g["was"]): del j[k][w:]
        root["nodes"] = [x for x in root["nodes"] if x < g["was"][3]]; del b[g["bytes"]:]
    D = Doc(j, b); m = mark(D, keep, log); r.update({k: m[k] for k in ("cut", "solid", "split", "both", "lit", "pictures")}, stay=len(m["stay"]))
    if not m["changed"]: return dict(r, note="nothing to change", s=round(time.perf_counter() - t0, 1))
    r["shaded"] = shade_it(D, None) if shades(j) else 0
    if g: grass_back(D, g, tail)
    write(D, dst, rest); r.update(written=True, bytes=os.path.getsize(dst), grown=os.path.getsize(dst) - (at + 8 + n + len(rest)) if dst != src else m["grown"], s=round(time.perf_counter() - t0, 1))
    if dst != src and os.path.isfile(src[:-4] + ".lights.txt"): shutil.copyfile(src[:-4] + ".lights.txt", dst[:-4] + ".lights.txt")
    return r


def grass_last(j, g):
    """The panes' repair (panelfix.py) puts accessors, materials and meshes behind the grass, without bytes of their own: they go before it. -> is the grass the last of everything?"""
    n = {k: len(j[k]) - w for k, w in zip(LISTS, g["now"])}; was, now = dict(zip(LISTS, g["was"])), dict(zip(LISTS, g["now"])); may = ("accessors", "materials", "meshes")
    if any(v < 0 or v and k not in may for k, v in n.items()): return False
    if not any(n.values()): return True
    if n["accessors"] and (j.get("animations") or j.get("skins")): return False
    mv = lambda k, i: i if i < was[k] else i + n[k] if i < now[k] else i - (now[k] - was[k])
    for me in j["meshes"]:
        for p in me["primitives"]:
            p["attributes"] = {k: mv("accessors", a) for k, a in p["attributes"].items()}
            if "indices" in p: p["indices"] = mv("accessors", p["indices"])
            if "material" in p: p["material"] = mv("materials", p["material"])
    for x in j["nodes"]:
        if "mesh" in x: x["mesh"] = mv("meshes", x["mesh"])
    for k in may: j[k] = j[k][:was[k]] + j[k][now[k]:] + j[k][was[k]:now[k]]
    g["was"] = [was[k] + n[k] for k in LISTS]; g["now"] = [len(j[k]) for k in LISTS]; return True


def grass_back(D, g, tail):
    """The grass behind everything again, its numbers moved along, so grass.py can still take it out"""
    j, (T, raw, at0, top) = D.j, tail; was = dict(zip(LISTS, g["was"])); up = {k: len(j[k]) - was[k] for k in LISTS}; mv = lambda k, i: i + up[k] if i >= was[k] else i
    old = len(D.b); D.b += bytes(-len(D.b) % 4); by = len(D.b) - at0; D.b += raw
    for v in T["bufferViews"]: v["byteOffset"] += by
    for a in T["accessors"] + T["images"]:
        if "bufferView" in a: a["bufferView"] = mv("bufferViews", a["bufferView"])
    for t in T["textures"]:
        t["source"] = mv("images", t["source"])
        if "sampler" in t: t["sampler"] = mv("samplers", t["sampler"])
    for m in T["materials"]:
        for t in refs(m): t["index"] = mv("textures", t["index"])
    for me in T["meshes"]:
        for p in me["primitives"]:
            p["attributes"] = {k: mv("accessors", a) for k, a in p["attributes"].items()}
            if "indices" in p: p["indices"] = mv("accessors", p["indices"])
            if "material" in p: p["material"] = mv("materials", p["material"])
    for n in T["nodes"]:
        if "mesh" in n: n["mesh"] = mv("meshes", n["mesh"])
        if "children" in n: n["children"] = [mv("nodes", c) for c in n["children"]]
    g.update(was=[len(j[k]) for k in LISTS], bytes=old)
    for k in LISTS: j[k] += T[k]
    g["now"] = [len(j[k]) for k in LISTS]; j["scenes"][j.get("scene", 0)]["nodes"] += [mv("nodes", n) for n in top]


def write(D, dst, rest=b""):
    D.b += bytes(-len(D.b) % 4); D.j["buffers"] = [{"byteLength": len(D.b)}]; j = {k: v for k, v in D.j.items() if v != []}; js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4); tmp = dst + ".tmp"
    try:
        with open(tmp, "wb") as o:
            o.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(D.b) + len(rest)) + struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", len(D.b), b"BIN\0")); o.write(D.b); o.write(rest); o.flush(); os.fsync(o.fileno())
        os.replace(tmp, dst)
    except BaseException:   # a full disk, a file in use: no half file stays
        if os.path.isfile(tmp): os.remove(tmp)
        raise


def new_name(glb):
    return glb[:-4] + "t.glb"


def _safe_rel(n, end=None):
    if not isinstance(n, str) or len(n) < 5 or len(n) >= 192 or n.startswith("/") or "\\" in n or ":" in n:
        return False
    if end is not None and not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def _safe_name(n):
    return isinstance(n, str) and 0 < len(n) <= 64 and all(c in "abcdefghijklmnopqrstuvwxyz0123456789_" for c in n)


def _inside(root, path):
    try:
        r, p = os.path.normcase(os.path.realpath(root)), os.path.normcase(os.path.realpath(path))
    except (OSError, ValueError):
        return False
    return p == r or p.startswith(r + os.sep)


def listed(maps_txt, root, folder, only=(), keep=()):
    with open(maps_txt, encoding="ascii") as f: lines = f.read().split("\n")   # closed at once: the map maker swaps this file
    bad = 0; sys.path.insert(2, os.path.join(os.path.dirname(HERE), "hl2sky")); import glbtools
    for l in lines:
        f = l.split("|"); nm = f[0][4:]
        if not l.startswith("map ") or len(f) != 11 or only and nm not in only: continue
        if not _safe_name(nm) or not _safe_rel(f[2], ".glb"):
            bad += 1; print(json.dumps({"map": nm[:64], "failed": "bad path or name", "written": False}), flush=True); continue
        src, g = os.path.join(root, *f[2].split("/")), new_name(f[2]); dst = os.path.join(folder, *g.split("/"))
        if not _inside(root, src) or not _inside(folder, dst):
            bad += 1; print(json.dumps({"map": nm, "failed": "path leaves the mesh folder", "written": False}), flush=True); continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        try: r = fix(src, dst, keep)
        except (OSError, ValueError, KeyError) as e: bad += 1; r = {"failed": str(e)[:300], "written": False}
        print(json.dumps(dict(r, map=nm)), flush=True)
        if r["written"]:
            f[5] = "%.1f" % (float(f[5]) + glbtools.vodka_numbers(dst)["gpu_mb_vodka"] - glbtools.vodka_numbers(src)["gpu_mb_vodka"]); print("LINE " + "|".join(f[:2] + [g] + f[3:]), flush=True)
    return bad


def main(a):
    a = list(a)

    def opt(n):
        if n not in a: return None
        i = a.index(n); v = a[i + 1]; del a[i:i + 2]; return v
    keep = tuple(x for x in (opt("--keep") or "").lower().split(",") if x); root = opt("--root"); why = "--why" in a; a = [x for x in a if x != "--why"]
    if a and a[0] == "--list" and len(a) > 2: return 1 if listed(a[1], root or os.path.dirname(os.path.dirname(os.path.abspath(a[1]))), os.path.abspath(a[2]), set(filter(None, a[3].split(","))) if len(a) > 3 else (), keep) else 0
    if a and a[0] == "--in-place" and len(a) == 2: src = dst = a[1]
    elif a and not a[0].startswith("--"): src, dst = a[0], a[1] if len(a) > 1 else new_name(a[0])
    else: sys.exit(__doc__)
    print(json.dumps(fix(src, dst, keep, print if why else None))); return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
