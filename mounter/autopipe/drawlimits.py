"""drawlimits.py: what the map drawer (RykersMapDraw.dll, its src/meshdraw/glb.rs) counts in a map's .glb, counted the same way, and its limits. One place for
them: what this refuses the drawer refuses, and the other way round. A picture counts once for EACH USE (colour, cut out, bumps, shine, shade, detail, blend).
  python -I drawlimits.py <map.glb>...            what each has, and what it is too big for
  python -I drawlimits.py --slim <map.glb>        a map with very many pictures: those no material names go, the same ones and those of one flat colour are joined,
                                                  and only if that isn't enough the finest extras go (fit). Any other file stays byte for byte."""
import collections, copy, hashlib, json, os, struct, sys

LIM = {"file_bytes": 512 << 20, "vertices": 4_000_000, "indices": 12_000_000, "textures": 4096, "texture_side": 4096,
       "nodes_visited": 100_000, "texture_bytes": 1 << 30}
MOST_DRAWN = {"solid": 6144, "cut": 3072, "decal": 2048, "stain": 1024}   # draw.rs MOST: parts of a kind in one picture; what is over is left out of it, the map stays
MANY = 1024                                                               # the first drawer's limit: only a map over it is slimmed
COLOUR, DATA, CUTOUT, NORMAL, PAIR, ROUGH, SHADE = "colour", "data", "cutout", "normal", "pair", "rough", "shade"
VERTEX, SECOND, RECORD, STEP = 32, 16, 256, 64 << 10


def read(path):
    """-> the JSON, the binary chunk's place in the file"""
    with open(path, "rb") as f:
        h = f.read(20)
        if len(h) < 20 or h[:4] != b"glTF":
            raise ValueError("not a .glb")
        n, = struct.unpack_from("<I", h, 12); return json.loads(f.read(n)), 28 + n


def head(path, base, j):
    """image number -> its (width, height, PNG colour type)"""
    def f(i):
        v = j["bufferViews"][j["images"][i]["bufferView"]]
        with open(path, "rb") as g:
            g.seek(base + v.get("byteOffset", 0)); b = g.read(26)
        if b[:8] != b"\x89PNG\r\n\x1a\n":
            raise ValueError("image %d is no PNG" % i)
        w, h = struct.unpack_from(">II", b, 16); return w, h, b[25]
    return f


def uses(m, attrs, accessors):
    """The (texture reference, use) pairs the drawer asks for when it reads a part of this material, in its order."""
    pbr = m.get("pbrMetallicRoughness") or {}; ext = m.get("extensions") or {}; out = []
    ok = lambda t: isinstance(t, dict) and isinstance(t.get("index"), int)
    add = lambda t, k: out.append((t, k)) if ok(t) else None
    add(pbr.get("baseColorTexture"), CUTOUT if m.get("alphaMode") == "MASK" else COLOUR)
    add(m.get("normalTexture"), NORMAL); add(pbr.get("metallicRoughnessTexture"), ROUGH); add(m.get("emissiveTexture"), COLOUR)
    o = m.get("occlusionTexture")
    if ok(o) and o.get("texCoord") == 1 and "TEXCOORD_1" in attrs:
        add(o, SHADE)
    add((ext.get("RYKERS_detail") or {}).get("texture"), DATA)
    b = (m.get("extras") or {}).get("rykers_blend"); c = attrs.get("COLOR_0")
    if isinstance(b, dict) and b.get("version") == 1 and b.get("factor", "COLOR_0.a") == "COLOR_0.a" and ok(pbr.get("baseColorTexture")) and c is not None and accessors[c].get("type") == "VEC4":
        t, d = b.get("blendTexture"), b.get("modulateTexture"); plain = lambda x: ok(x) and x.get("texCoord", 0) == 0
        if plain(t) and (d is None or plain(d)):
            add(t, COLOUR); add(d, PAIR)
    return out


def placed(j):
    """Every part the drawer reads: (mesh number, how often)... -> (Counter of meshes, nodes visited)"""
    nodes = j.get("nodes", []); sc = j.get("scenes")
    if sc:
        roots = list(sc[j.get("scene", 0)].get("nodes", []))
    else:
        kids = {c for n in nodes for c in n.get("children", [])}; roots = [i for i in range(len(nodes)) if i not in kids]
    p = (j.get("extras") or {}).get("rykers_parts") or {}
    if p.get("version") == 1:   # more skins of the moving parts
        roots += [n for part, skins in (p.get("variants") or {}).items() if part.isdigit() and 1 <= int(part) <= 4095 and isinstance(skins, dict) for k, n in skins.items() if k.isdigit() and 1 <= int(k) <= 255 and isinstance(n, int)]
    seen, todo, many = 0, [(r, 0) for r in roots], collections.Counter()
    while todo:
        i, deep = todo.pop(); seen += 1
        if seen > LIM["nodes_visited"] or deep > 256:
            return many, seen if deep <= 256 else LIM["nodes_visited"] + 1
        if "mesh" in nodes[i]:
            many[nodes[i]["mesh"]] += 1
        todo += [(c, deep + 1) for c in nodes[i].get("children", [])]
    return many, seen


def mips(w, h, block):
    """bytes of a picture with all its levels: block 4 = plain pixels, 8 or 16 = a block of 4 x 4"""
    t = 0
    while True:
        t += w * h * 4 if block == 4 else (w + 3) // 4 * ((h + 3) // 4) * block
        if w == 1 and h == 1:
            return t
        w, h = max(1, w // 2), max(1, h // 2)


def on_card(w, h, col, use):
    """What the picture takes on the card (glb.rs texture()); one with alpha is taken as see-through, so at most."""
    if use == SHADE:   # three levels
        return sum((max(1, w >> k) * max(1, h >> k) * 4) if w % 4 or h % 4 else (max(1, w >> k) + 3) // 4 * ((max(1, h >> k) + 3) // 4) * 8 for k in range(min(3, max(w, h).bit_length())))
    block = 4 if w % 4 or h % 4 else {COLOUR: 8 if col in (0, 2) else 16, CUTOUT: 16, DATA: 8, NORMAL: 16, PAIR: 16, ROUGH: 8}[use]
    return mips(w, h, block)


def numbers(j, size, file_bytes=0):
    """What the drawer would count. size(image number) -> (width, height, PNG colour type)"""
    many, seen = placed(j); A = j.get("accessors", []); T = j.get("textures", []); M = j.get("materials", [])
    r = {"file_bytes": file_bytes, "nodes_visited": seen, "vertices": 0, "indices": 0, "parts": 0}; used = {}; extra = False; kinds = collections.Counter()
    for mi, n in many.items():
        for p in j["meshes"][mi]["primitives"]:
            at = p.get("attributes", {})
            if p.get("mode", 4) != 4 or "POSITION" not in at:
                continue
            v = A[at["POSITION"]]["count"]; i = A[p["indices"]]["count"] if "indices" in p else v
            r["vertices"] += n * v; r["indices"] += n * i; r["parts"] += n * (i > 0)
            extra = extra or bool({"TANGENT", "COLOR_0", "TEXCOORD_1", "_SHADE"} & set(at))
            if p.get("material") is None:
                kinds["solid"] += n; continue
            m = M[p["material"]]; k = ((m.get("extras") or {}).get("rykers_look") or {}).get("kind")
            kinds["decal" if k == "decal" else "stain" if k == "stain" else "cut" if m.get("alphaMode") == "MASK" else "over" if m.get("alphaMode") == "BLEND" else "solid"] += n
            for t, use in uses(m, at, A):
                used.setdefault((T[t["index"]]["source"], use), len(used))
    extra = extra or any("rykers_shade" in (n.get("extras") or {}) for n in j.get("nodes", []))
    order = sorted(used, key=used.get); r["textures"] = len(order); r["images"] = len(j.get("images", [])); r["uses"] = dict(collections.Counter(u for _, u in order))
    side = est = card = 0
    for k, (i, use) in enumerate(order):
        w, h, col = size(i); side = max(side, w, h); est += (w * h * 4 + w * h * 4 // 3 + 4) // 4; b = on_card(w, h, col, use)
        card += b if k < MANY else (b + STEP - 1) // STEP * STEP
    r.update(texture_side=side, texture_bytes=est, kinds=dict(kinds), card_mb=round((r["vertices"] * (VERTEX + SECOND * extra) + r["indices"] * 4 + r["parts"] * RECORD + card) / 1048576, 1))
    r["used"] = order; return r


WORDS = {"file_bytes": "bytes in the file", "vertices": "corners", "indices": "corners of triangles", "textures": "pictures", "texture_side": "pixels a side", "nodes_visited": "things placed", "texture_bytes": "bytes of pictures"}


def refused(r):
    """Why the drawer would refuse a map with these numbers: [] if it takes it."""
    return ["too big for the map drawer: %d %s (%d at most)" % (r[k], WORDS[k], LIM[k]) for k in LIM if r[k] > LIM[k]]


def left_out(r):
    return ["%d %s parts, %d at most in one picture" % (r["kinds"].get(k, 0), k, n) for k, n in MOST_DRAWN.items() if r["kinds"].get(k, 0) > n]


def of(path):
    j, base = read(path); return numbers(j, head(path, base, j), os.path.getsize(path))


# ---------------------------------------------------------------- fewer pictures
def refs(m):
    """Every reference to a texture a material holds, in glTF's own keys and in ours: (the dict it is in, its key there)."""
    out = []
    if isinstance(m, dict):
        for k, v in m.items():
            if isinstance(v, dict) and isinstance(v.get("index"), int) and k.lower().endswith("texture"):
                out.append((m, k))
            out += refs(v)
    elif isinstance(m, list):
        for v in m: out += refs(v)
    return out


def area(j, get):
    """How many square metres each (image, use) covers."""
    import numpy as np
    from chunks import placed as where
    A = j["accessors"]; out = collections.Counter(); per = {}
    for mi, M, _ in where(j):
        for k, p in enumerate(j["meshes"][mi]["primitives"]):
            if p.get("mode", 4) != 4 or "POSITION" not in p["attributes"] or p.get("material") is None:
                continue
            if (mi, k) not in per:
                P = get(p["attributes"]["POSITION"]).astype(float); I = get(p["indices"]).ravel().astype(int).reshape(-1, 3) if "indices" in p else np.arange(len(P)).reshape(-1, 3)
                per[mi, k] = float(np.linalg.norm(np.cross(P[I[:, 1]] - P[I[:, 0]], P[I[:, 2]] - P[I[:, 0]]), axis=1).sum() / 2), uses(j["materials"][p["material"]], p["attributes"], A)
            a, us = per[mi, k]
            for t, u in us:
                out[j["textures"][t["index"]]["source"], u] += a * abs(np.linalg.det(M[:3, :3])) ** (2 / 3)
    return out


def fit(j, get, size, most):
    """Still more than `most`: the finest extras go, the ones that cover the least first: patterns close up (detail), then shine, then bumps. The colours, the
    glow, the shade and what is cut out always stay. -> how many went"""
    def count():
        return numbers(j, size)["used"]
    used = count(); n0 = len(used)
    if len(used) <= most:
        return 0
    cover = area(j, get); T = j["textures"]
    where = {DATA: lambda m: ((m.get("extensions") or {}), "RYKERS_detail"), ROUGH: lambda m: (m.get("pbrMetallicRoughness") or {}, "metallicRoughnessTexture"), NORMAL: lambda m: (m, "normalTexture")}
    for use in (DATA, ROUGH, NORMAL):
        go = sorted((iu for iu in used if iu[1] == use), key=lambda iu: (cover[iu], iu[0]))[:max(0, len(used) - most)]; gone = {i for i, _ in go}
        for m in j["materials"]:
            h, k = where[use](m); t = h.get(k); t = t.get("texture") if use == DATA and t else t
            if t and "index" in t and T[t["index"]]["source"] in gone:
                del h[k]
                if use == ROUGH:
                    h["roughnessFactor"] = 0.9   # as a material without one
                if m.get("extensions") == {}:
                    del m["extensions"]
        used = count()
        if len(used) <= most:
            break
    return n0 - len(used)


def slim(path, log=print, over=MANY, most=None):
    """See above. -> (pictures before, after); (n, n): nothing was changed. A new file takes the old one's place only when it is whole."""
    most = LIM["textures"] if most is None else most; j, base = read(path); size = head(path, base, j); before = numbers(j, size)["textures"]
    if before <= over:
        return before, before
    sys.path.insert(2, os.path.dirname(os.path.abspath(__file__)))
    from chunks import Glb, unpng, png
    S = Glb(path)
    try:
        T = j["textures"]; named = {T[h[k]["index"]]["source"] for m in j.get("materials", []) for h, k in refs(m)}; first, to, flat = {}, {}, {}
        for i in sorted(named):
            b = S.view(j["images"][i]["bufferView"]); key = hashlib.sha1(b).digest(); w, h, _ = size(i)
            if len(b) < w * h // 40 + 300:   # so small for its size that it may be one colour: every picture of that colour is the same one
                try: a = unpng(b)
                except (ValueError, KeyError, struct.error): a = None
                if a is not None and (a == a[0, 0]).all():
                    c = tuple(int(x) for x in a[0, 0]); key = c if len(c) == 3 or c[3] != 255 else c[:3]
                    flat.setdefault(key, i)
            to[i] = first.setdefault(key, i)
        J = copy.deepcopy(j); new = {}
        for i in sorted(set(to.values())):
            new[i] = len(new)
        def move(m):   # a texture is an image here: the drawer reads no samplers, but a file keeps its own
            for h, k in refs(m):
                t = T[h[k]["index"]]; h[k]["index"] = tex.setdefault((to[t["source"]], t.get("sampler")), len(tex))
        tex = {}
        for m in J.get("materials", []):
            move(m)
        J["images"] = [dict(j["images"][i]) for i in new]; J["textures"] = [{"source": new[i], **({"sampler": s} if s is not None else {})} for i, s in tex]
        old = list(new); went = fit(J, S.acc, lambda i: size(old[i]), most)
        if went:   # what only they had goes too
            keep = sorted({J["textures"][h[k]["index"]]["source"] for m in J["materials"] for h, k in refs(m)}); at = {i: n for n, i in enumerate(keep)}
            tk = sorted({h[k]["index"] for m in J["materials"] for h, k in refs(m)}); tn = {i: n for n, i in enumerate(tk)}
            for m in J["materials"]:
                for h, k in refs(m): h[k]["index"] = tn[h[k]["index"]]
            J["textures"] = [{**J["textures"][i], "source": at[J["textures"][i]["source"]]} for i in tk]; J["images"] = [J["images"][i] for i in keep]; old = [old[i] for i in keep]
        if len(J["images"]) == len(j["images"]):
            return before, before
        # the binary part again, without what nothing names any more
        need = sorted({a["bufferView"] for a in J.get("accessors", []) if "bufferView" in a} | {im["bufferView"] for im in J["images"]}); vn = {v: n for n, v in enumerate(need)}
        views, at = [], 0
        for v in need:
            o = dict(J["bufferViews"][v]); at += -at % 4; o["byteOffset"] = at; at += o["byteLength"]; views.append(o)
        for a in J.get("accessors", []):
            if "bufferView" in a: a["bufferView"] = vn[a["bufferView"]]
        for im in J["images"]: im["bufferView"] = vn[im["bufferView"]]
        J["bufferViews"] = views; total = at + -at % 4; J["buffers"] = [{**(j.get("buffers") or [{}])[0], "byteLength": total}]
        js = json.dumps(J, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4); tmp = path + ".slim.tmp"
        with open(tmp, "wb") as f:
            f.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + total) + struct.pack("<II", len(js), 0x4E4F534A) + js + struct.pack("<II", total, 0x004E4942)); at = 0
            for v, o in zip(need, views):
                f.write(bytes(o["byteOffset"] - at)); f.write(S.view(v)); at = o["byteOffset"] + o["byteLength"]
            f.write(bytes(total - at))
    finally:
        S.close()
    r = of(tmp); os.replace(tmp, path)
    log("%d pictures instead of %d (%d in the file, %d before)%s" % (r["textures"], before, r["images"], len(j["images"]), "; %d of the finest patterns, shine and bumps left out" % went if went else ""))
    return before, r["textures"]


if __name__ == "__main__":
    import ctypes; ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)
    a = sys.argv[1:]
    if a[:1] == ["--slim"]:
        for p in a[1:]:
            n = slim(p); print("%s: %d pictures, %d before" % (os.path.basename(p), n[1], n[0]))
        sys.exit(0)
    bad = 0
    for p in a:
        r = of(p); r.pop("used"); no = refused(r); bad += bool(no); print("TOO BIG" if no else "OK     ", os.path.basename(p), "; ".join(no + left_out(r)), json.dumps(r))
    sys.exit(1 if bad else 0)
