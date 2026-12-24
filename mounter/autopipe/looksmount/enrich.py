"""The looks of a finished map file, as one more step on a copy: nothing of the converter's own changes.
  enrich(bsp, ents, fs, src.glb, dst.glb, effects=None) -> numbers
For the world's faces (found again by their corner points), the props and the added-light file: normal maps, roughness, glow, detail,
blended ground, glass, water, moving and animated pictures, overlays and decals, and a shade for the light from all round.
Everything is read by the runner only with `materials = on`; an older runner draws the file as before."""
import json, os, struct, time
import numpy as np
import cutouts
from hl2mount import gltf
from hl2mount.vtf import png_later, VTF
from bspmount_ws.bsp import SURF
from bspmount_ws.world import face_geometry, disp_geometry, to_gl, C, INCH
from . import hidden, mats, matx, overlays, shade, waters
from .light import Light, luminance
from .tangent import tangents

SKIP = SURF["SKY"] | SURF["SKY2D"] | SURF.get("NODRAW", 0x80) | SURF.get("TRIGGER", 0x40) | SURF.get("SKIP", 0x200) | SURF.get("HINT", 0x100)
CT = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}


def load(path):
    with open(path, "rb") as f: d = f.read()
    n, = struct.unpack_from("<I", d, 12); p = 20 + n
    return json.loads(d[20:p]), memoryview(d)[p + 8:p + 8 + struct.unpack_from("<I", d, p)[0]]


def array(j, b, i):
    a = j["accessors"][i]; v = j["bufferViews"][a["bufferView"]]; k = gltf.NCOMP[a["type"]]; t = np.dtype(CT[a["componentType"]])
    at = v.get("byteOffset", 0) + a.get("byteOffset", 0); s = v.get("byteStride", k * t.itemsize)
    if s == k * t.itemsize: return np.frombuffer(b, t, a["count"] * k, at).reshape(-1, k)
    return np.stack([np.frombuffer(b, t, k, at + r * s) for r in range(a["count"])])


def matrix(n):
    if "matrix" in n: return np.array(n["matrix"], float).reshape(4, 4).T
    x, y, z, w = n.get("rotation", (0, 0, 0, 1)); m = np.eye(4)
    m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(n.get("scale", (1, 1, 1)), float)
    m[:3, 3] = n.get("translation", (0, 0, 0)); return m


def placed(j):
    """[(node index, world matrix)] of the scene's nodes that draw something."""
    out, todo = [], [(i, np.eye(4)) for i in j["scenes"][j.get("scene", 0)]["nodes"]]
    while todo:
        i, m = todo.pop(); n = j["nodes"][i]; m = m @ matrix(n)
        if "mesh" in n: out.append((i, m))
        todo += [(c, m) for c in n.get("children", ())]
    return out


def sky_light(ents):
    """The brightness an open place in the shade has in this map's lightmaps, from its own sky light setting; None = not said."""
    for e in ents:
        if e.get("classname") == "light_environment":
            try: v = [float(x) for x in e.get("_ambient", "").split()]
            except ValueError: return None
            if len(v) >= 4 and v[3] > 0: return max(float(luminance(np.array([[(c / 255) ** 2.2 * v[3] / 255 for c in v[:3]]]))[0]), 1e-3)
    return None


class World:
    """The map's faces by their first corners, so a finished file's vertices find the face they came from."""

    def __init__(self, bsp, log):
        self.bsp, self.by, self.disp = bsp, {}, {}
        moved = {}
        for e in bsp.entities():
            m = e.get("model", "")
            if m.startswith("*"):
                try: moved[int(m[1:])] = np.array([float(x) for x in e.get("origin", "0 0 0").split()])
                except ValueError: pass
        for mi in range(len(bsp.models)):
            m = bsp.models[mi]; off = moved.get(mi)
            for fi in range(int(m["firstface"]), int(m["firstface"] + m["numfaces"])):
                f = bsp.faces[fi]
                if f["texinfo"] < 0 or f["dispinfo"] >= 0 or bsp.texinfo[f["texinfo"]]["flags"] & SKIP: continue
                g = face_geometry(bsp, fi)
                if g is None: continue
                for o in ([None] if off is None or not off.any() else [off, None]):
                    p = to_gl(g[0] + (0 if o is None else o)).astype(np.float32); self.by.setdefault(p[:2].tobytes(), []).append((fi, p, o))
        for di in range(len(bsp.dispinfo)):
            for turn in (False, True):
                g = disp_geometry(bsp, di, log, turn)
                if g is not None: self.disp.setdefault(to_gl(g[0]).astype(np.float32)[:2].tobytes(), []).append((di, to_gl(g[0]).astype(np.float32), g))

    def runs(self, P):
        """[(first vertex, count, 'face' or 'disp', what)] over a primitive's vertices."""
        i, out, two = 0, [], np.ascontiguousarray(P, np.float32)
        while i < len(two) - 2:
            key = two[i:i + 2].tobytes(); hit = None
            for name, d in (("disp", self.disp), ("face", self.by)):
                for c in d.get(key, ()):
                    if i + len(c[1]) <= len(two) and np.abs(two[i:i + len(c[1])] - c[1]).max() < 2e-3: hit = (i, len(c[1]), name, c); break
                if hit: break
            if hit: out.append(hit)
            i += hit[1] if hit else 1
        return out


class Vmts:
    """The material file behind a finished file's material name (props lose their folder on the way)."""

    def __init__(self, fs):
        self.fs, self.short, self.read = fs, None, {}

    def of(self, path):
        """(the material, all its keys) of a file, read once."""
        if path not in self.read:
            m = matx.load(self.fs, path); self.read[path] = m, {**mats.nested(self.fs, path), **m.keys} if m else {}
        return self.read[path]

    def path(self, name, image):
        p = "materials/" + name.replace("\\", "/").strip("/").lower() + ".vmt"
        if "/" in name.replace("\\", "/") or self.fs.has(p): return p if self.fs.has(p) else None
        if self.short is None:
            self.short = {}
            for f in self.fs.list("materials/models/"):
                if f.endswith(".vmt"): self.short.setdefault(f.rsplit("/", 1)[1][:-4], []).append(f)
        c = self.short.get(name.lower(), [])
        if len(c) > 1 and image:   # several of that name: the one with the picture the finished file has
            c = [f for f in c if os.path.basename((matx.tex_path(str(mats.nested(self.fs, f).get("$basetexture", ""))) or "")[:-4]) == image] or c
        return c[0] if c else None


def enrich(bsp, ents, fs, src, dst, effects=None, log=print, maxtex=1024, blends=True):
    if os.path.abspath(src) == os.path.abspath(dst) or os.path.exists(dst): raise ValueError("the result must be a new file")
    t0 = time.perf_counter(); j, b0 = load(src); st = {"kinds": {}, "missing_materials": 0}
    b = gltf.Builder(); b.j = j; b.bin = bytearray(b0); W = World(bsp, log); V = Vmts(fs); T = matx.Textures(fs, lambda s: None, maxtex); I = matx.Images(b)
    if "rykers_cutouts" not in j.get("extras", {}): cutouts.mark(cutouts.Doc(j, b.bin)); b0 = memoryview(bytes(b.bin)); log("cut out, no glass: %d pictures" % sum("rykers_cut" in m.get("extras", {}) for m in j["materials"]))
    count = lambda k, n=1: st["kinds"].__setitem__(k, st["kinds"].get(k, 0) + n)
    first_images = len(j.get("images", []))

    if effects and os.path.isfile(effects):   # the surfaces of added light, kept apart by the converter
        ej, eb = load(effects); base = len(b.bin) + (-len(b.bin) % 4); b.bin += bytes(-len(b.bin) % 4) + bytes(eb); n = {k: len(j.get(k, [])) for k in ("bufferViews", "accessors", "images", "samplers", "textures", "materials", "meshes", "nodes")}
        for v in ej.get("bufferViews", []): v["byteOffset"] = v.get("byteOffset", 0) + base
        for a in ej.get("accessors", []): a["bufferView"] += n["bufferViews"]
        for im in ej.get("images", []): im["bufferView"] += n["bufferViews"]
        for t in ej.get("textures", []):
            t["source"] += n["images"]
            if "sampler" in t: t["sampler"] += n["samplers"]
        for m in ej.get("materials", []):
            t = m.get("pbrMetallicRoughness", {}).get("baseColorTexture"); m.setdefault("extras", {})["additive"] = True
            if t: t["index"] += n["textures"]
        for m in ej.get("meshes", []):
            for p in m["primitives"]:
                p["attributes"] = {k: v + n["accessors"] for k, v in p["attributes"].items()}
                if "indices" in p: p["indices"] += n["accessors"]
                if "material" in p: p["material"] += n["materials"]
        for x in ej.get("nodes", []):
            if "mesh" in x: x["mesh"] += n["meshes"]
            if "children" in x: x["children"] = [c + n["nodes"] for c in x["children"]]
        for k in n: j.setdefault(k, []).extend(ej.get(k, []))
        j["scenes"][0]["nodes"] += [i + n["nodes"] for i in ej["scenes"][0]["nodes"]]; count("added light merged", len(ej.get("nodes", [])))

    image_of = lambda m: (lambda t: os.path.splitext(j["images"][j["textures"][t["index"]]["source"]].get("name", ""))[0] if t else "")(m.get("pbrMetallicRoughness", {}).get("baseColorTexture"))
    info, deep = [], waters.depths(bsp)   # per finished material: (kind, material file, its keys)

    def look(m, name, layer=1):
        path = V.path(name, image_of(m)); mat, keys = V.of(path) if path else (None, {})
        if mat is None:
            st["missing_materials"] += 1; return ("glass" if m.get("alphaMode") == "BLEND" else "solid", None, {})
        kind = mats.kind(mat.shader, keys); ex = m.setdefault("extras", {})
        if "rykers_render" in ex and m.get("alphaMode") == "BLEND" and kind in ("solid", "unlit"): kind = "glass"   # see-through by its entity's keys (bspmount_ws/render.py), not by its material file
        cut = "rykers_cut" in ex and kind in ("glass", "unlit", "solid"); mode = {k: m.pop(k) for k in ("alphaMode", "alphaCutoff") if k in m} if cut else None   # only cut out (cutouts.py), whatever its file says: drawn and lit with the walls
        if cut: kind = "solid"
        lk = {"version": 1, "kind": "solid" if kind == "unlit" else kind}
        btp = matx.tex_path(str(keys.get("$basetexture2" if layer == 2 else "$basetexture", "")))
        more, _ = matx.build(mat, T, I, btp, layer, st["kinds"]); pbr = m.setdefault("pbrMetallicRoughness", {})
        old = pbr.get("baseColorTexture"); pbr.update(more.pop("pbrMetallicRoughness", {})); more.pop("extras", None)
        if old: pbr["baseColorTexture"] = old
        m.setdefault("extensions", {}).update(more.pop("extensions", {})); m.update(more)
        if cut: [m.pop(k, None) for k in ("alphaMode", "alphaCutoff")]; m.update(mode)
        if (cut or m.get("alphaMode") == "MASK") and cutouts.light_it(m): kind = "solid"
        if kind == "light": m["alphaMode"] = "BLEND"; ex["additive"] = True; m.get("extensions", {}).pop("KHR_materials_unlit", None)
        if kind in ("water", "glass"):
            m["alphaMode"] = "BLEND"
            nt = T.get(matx.tex_path(str(keys.get("$normalmap") or keys.get("$bumpmap") or "")))
            if nt is not None and nt["fmt"] != "UV88" and "normalTexture" not in m:
                tp = matx.tex_path(str(keys.get("$normalmap") or keys.get("$bumpmap")))
                t = I.add(("normal", tp, False), "normal", os.path.basename(tp)[:-4] + "_n.png", lambda: matx.normal_rgb(nt, False))
                if t is not None: m["normalTexture"] = {"index": t, "scale": 0.4 if kind == "water" else 0.6}
            if kind == "water":
                pbr.pop("baseColorTexture", None); pbr["baseColorFactor"] = waters.deep_colour(keys, mats.water_colour(keys), deep.get(name.lower()) if mat.shader == "water" and "xen" in name.lower() else None) + [1.0]; pbr["roughnessFactor"] = 0.06
                lk["scroll"], lk["scroll2"] = mats.scroll(keys, "$bumptransform") or [0.03, 0.02], [-0.02, 0.025]
            elif "envmap" in keys or "$envmap" in keys or old is None: pbr["roughnessFactor"] = min(pbr.get("roughnessFactor", 0.9), 0.15)
        if kind != "water":
            s = mats.scroll(keys)
            if s: lk["scroll"] = s; count("scrolling")
            an = keys.get("proxies", {}); an = an.get("animatedtexture") if isinstance(an, dict) else None
            if isinstance(an, dict) and "rykers_pane" not in ex and ex.get("rykers_cut", {}).get("as") != "frame" and str(an.get("animatedtexturevar", "")).lower() == "$basetexture" and btp and fs.has(btp):
                try: f = mats.frames(fs.read(btp))
                except ValueError: f = None
                if f:
                    t = I.add(("frames", btp), "colour", os.path.basename(btp)[:-4] + "_frames.png", lambda: f[0]); pbr["baseColorTexture"] = {"index": t}
                    lk["frames"] = [f[1], f[2], f[3], round(min(max(mats.num(an.get("animatedtextureframerate"), 15.0) / f[4], 0.1), 60.0), 3)]; count("animated")
        if mats.yes(keys, "$nocull"): m["doubleSided"] = True
        how = waters.what(path, mat.shader, keys) if layer == 1 and "rykers_render" not in ex else None
        if how: kind = waters.dress(m, how, keys, T, I); lk = ex["rykers_look"]; count("water model: " + how)
        if len(lk) > 2 or kind not in ("solid", "unlit") or how: ex["rykers_look"] = lk
        if not m.get("extensions"): m.pop("extensions", None)
        count("kind " + kind); return kind, path, keys

    SECOND = " [blend texture 2]"; twin = {}
    for m in j.get("materials", []):   # the pictures look() is going to ask for, read ahead by the step's threads
        n = m.get("name", ""); two = n.endswith(SECOND); path = V.path(n[:-len(SECOND)] if two else n, image_of(m)); mat, k = V.of(path) if path else (None, {})
        if mat is None or mat.shader.startswith("unlit"): continue
        T.ahead(matx.tex_path(str(k.get(x) or "")) for x, on in (("$basetexture2" if two else "$basetexture", True), ("$bumpmap2" if two and k.get("$bumpmap2") else "$bumpmap", True), ("$envmapmask", k.get("$envmap")),
                                                                 ("$selfillummask", matx.on(k, "$selfillum")), ("$detail", True), ("$basetexture2", blends), ("$blendmodulatetexture", blends)) if on)
    for i, m in enumerate(j.get("materials", [])):
        n = m.get("name", ""); two = n.endswith(SECOND); info.append(look(m, n[:-len(SECOND)] if two else n, 2 if two else 1))
        twin[(n[:-len(SECOND)] if two else n, two)] = i
    # blended ground: both of a pair become the first one with the second picture laid in by the vertex weight
    pair = {}
    for i, m in enumerate(j.get("materials", [])) if blends else ():
        n = m.get("name", ""); k = info[i][2]; tp = matx.tex_path(str(k.get("$basetexture2", "")))
        if n.endswith(SECOND) or not tp: continue
        t2 = T.get(tp)
        if t2 is None: continue
        s = j["materials"][twin[(n, True)]] if (n, True) in twin else None
        t = s["pbrMetallicRoughness"].get("baseColorTexture") if s else None
        t = t or {"index": I.add(("base", tp), "colour", os.path.basename(tp)[:-4] + ".png", lambda: matx.strip_alpha(t2["rgba"]))}
        bl = {"version": 1, "factor": "COLOR_0.a", "blendTexture": t}; md = T.get(matx.tex_path(str(k.get("$blendmodulatetexture", ""))))
        if md is not None: bl["modulateTexture"] = {"index": I.add(("mod", str(k["$blendmodulatetexture"]).lower()), "data", "blend_mask.png", lambda: matx.strip_alpha(md["rgba"]))}
        m.setdefault("extras", {})["rykers_blend"] = bl; pair[i] = i; count("blended ground")
        if s: pair[twin[(n, True)]] = i

    # ---- the shade
    nodes = placed(j); tri = []; solid = lambda mi: mi is None or info[mi][0] in ("solid", "unlit") and cutouts.stops_light(j["materials"][mi])
    cache = {}
    def prim(p):
        k = (p["attributes"]["POSITION"], p.get("indices"))
        if k not in cache:
            P = array(j, b0 if k[0] < n_acc else b.bin, k[0]).astype(np.float32)
            cache[k] = (P, array(j, b0 if k[0] < n_acc else b.bin, k[1]).ravel().astype(np.int64).reshape(-1, 3) if k[1] is not None else np.arange(len(P)).reshape(-1, 3))
        return cache[k]
    n_acc = 0 if effects else len(j["accessors"])
    for ni, M in nodes:
        for p in j["meshes"][j["nodes"][ni]["mesh"]]["primitives"]:
            if solid(p.get("material")):
                P, t = prim(p); tri.append((P @ M[:3, :3].T + M[:3, 3])[t].astype(np.float32))
    G = shade.Grid(np.concatenate(tri)); del tri; st["voxel_m"], st["voxels"] = round(G.h, 3), int(np.prod(G.n))
    L = None
    for hdr in (False, True):
        try: L = Light(bsp, hdr); break
        except ValueError: pass
    ref = sky_light(ents); A = shade.Atlas(); st["bake"] = bool(L); st["sky_light"] = ref and round(ref, 4)
    if L and ref is None:   # not said: the middle brightness of what sees the sky but not much sun
        some = [luminance(m.reshape(-1, 3)) for m in (L.face_lightmap(f) for f in range(0, len(bsp.faces), 7)) if m is not None]
        ref = float(np.percentile(np.concatenate(some), 60)) if some else 1.0
    if L and not ref > 1e-4: L = None; st["bake"] = False
    total, found, matched, mats_with = 0, 0, 0, {}

    def lit_material(mi):
        """The same material, reading its shade from the picture (its own copy: a part without places must not)."""
        if mi not in mats_with: j["materials"].append({**j["materials"][mi], "occlusionTexture": None}); info.append(info[mi]); mats_with[mi] = len(j["materials"]) - 1
        return mats_with[mi]

    use = {}
    for ni, M in nodes: use.setdefault(j["nodes"][ni]["mesh"], []).append((ni, M))
    waiting, ask, asked = [], [], 0

    def answer():
        """The shade of the waiting lightmaps' places, many faces at once."""
        nonlocal asked
        if not ask: return
        o = G.at(np.concatenate([a[3] for a in ask]), np.repeat(np.stack([a[4] for a in ask]), [len(a[3]) for a in ask], 0)); v = shade.combine(o, np.concatenate([a[5] for a in ask]), ref); i = 0
        for k, h, w, *_ in ask: A.charts[k] = np.asarray(v[i:i + w * h].reshape(h, w), np.float32); i += w * h
        ask.clear(); asked = 0

    for mesh, where in use.items():
        still = len(where) == 1 and np.allclose(where[0][1], np.eye(4), atol=1e-6)
        for p in j["meshes"][mesh]["primitives"]:
            at = p["attributes"]; P, t = prim(p); N = array(j, b0 if n_acc else b.bin, at["NORMAL"]).astype(float) if "NORMAL" in at else None; mi = p.get("material")
            if mi is None: continue
            if N is not None and "TEXCOORD_0" in at and "normalTexture" in j["materials"][mi] and "TANGENT" not in at:
                at["TANGENT"] = b.accessor(tangents(P, N, array(j, b0 if n_acc else b.bin, at["TEXCOORD_0"]), t), "VEC4", 34962)
            if N is None: continue
            kind = info[mi][0]; dark = np.ones(len(P), np.float32); left = np.ones(len(P), bool); runs = W.runs(P) if still else []
            if mi in pair:
                a = np.zeros(len(P), np.float32)
                for i0, n, what, c in runs:
                    if what == "disp": a[i0:i0 + n] = np.clip(c[2][6] / (255.0 if np.max(c[2][6]) > 1.01 else 1.0), 0, 1)
                col = np.full((len(P), 4), 255, np.uint8); col[:, 3] = np.round(a * 255); at["COLOR_0"] = b.accessor(col, "VEC4", 34962, normalized=True); p["material"] = mi = pair[mi]
            if kind in ("water", "glass", "light", "stain"): continue
            places = []
            if still: total += len(P); found += sum(n for _, n, _, _ in runs)
            for i0, n, what, c in runs if L else ():
                fi = c[0] if what == "face" else c[2][5]; lm = L.face_lightmap(fi)
                if lm is None: continue
                f = bsp.faces[fi]; lum = luminance(lm.reshape(-1, 3)).reshape(lm.shape[:2]); left[i0:i0 + n] = False; matched += n
                if what == "disp":
                    dark[i0:i0 + n] = shade.combine(G.at(P[i0:i0 + n], N[i0:i0 + n]), L.bilinear(lm, L.face_st(fi, c[2][7]))[:, :3] @ LUM, ref); continue
                src_p = bsp.face_points(fi); s = L.face_st(fi, src_p); h, w = lum.shape
                fit, *_ = np.linalg.lstsq(np.c_[s, np.ones(len(s))], P[i0:i0 + n].astype(float), rcond=None)
                x, y = np.meshgrid(np.arange(w), np.arange(h)); q = np.c_[x.ravel(), y.ravel(), np.ones(w * h)] @ fit
                k = A.add(np.empty((0, 0))); ask.append((k, h, w, shade.inset(q, P[i0:i0 + n], N[i0], 1.6 * G.h), N[i0], lum.ravel())); asked += w * h
                if asked > 400_000: answer()
                places.append((i0, n, k, s / [max(w - 1, 1), max(h - 1, 1)]))
            if still and left.any():
                Q = P.astype(float)   # where the shade is asked for: off the edges of flat faces
                for i0, n, what, c in runs:
                    if what == "face" and left[i0]: Q[i0:i0 + n] = shade.inset(P[i0:i0 + n], P[i0:i0 + n], N[i0], 1.6 * G.h)
                dark[left] = shade.combine(G.at(Q[left], N[left]))
            if not still: continue
            if (dark < 0.996).any(): at["_SHADE"] = b.accessor(dark, "SCALAR", 34962)
            if places: waiting.append((p, len(P), places, mi))
        if not still:   # a thing placed many times: one shade for each place it stands in
            for ni, M in where:
                pts = np.concatenate([prim(p)[0] for p in j["meshes"][mesh]["primitives"]])[:: max(1, sum(len(prim(p)[0]) for p in j["meshes"][mesh]["primitives"]) // 48)]
                q = pts @ M[:3, :3].T + M[:3, 3]; mid = q.mean(0); d = q - mid; d /= np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-9)
                s = float(np.mean(shade.combine(G.at(q, d)))); j["nodes"][ni].setdefault("extras", {})["rykers_shade"] = round(s, 3)
            count("placed things with a shade", len(where))
    answer(); st["hidden_with_a_shade"] = hidden.hidden(j)
    # ---- overlays and decals, one thin mesh a picture
    def size_of(t):
        v = V.path(t, ""); k = mats.nested(fs, v) if v else {}; x = T.get(matx.tex_path(str(k.get("$basetexture", ""))))
        s = mats.num(k.get("$decalscale"), 1.0); return x and (x["w"] * s, x["h"] * s)
    parts = {}
    for name, fi, g in overlays.overlays(bsp, log) + overlays.decals(bsp, ents, size_of, SKIP): parts.setdefault(name, []).append((fi, g))
    for name, ps in sorted(parts.items()):
        path = V.path(name, ""); keys = mats.nested(fs, path) if path else {}; tx = T.get(matx.tex_path(str(keys.get("$basetexture", ""))))
        if tx is None: count("overlays without a picture", len(ps)); continue
        m = {"name": name, "pbrMetallicRoughness": {"baseColorTexture": {"index": I.add(("over", str(keys["$basetexture"]).lower()), "colour", "over.png", lambda: tx["rgba"])}, "metallicFactor": 0.0, "roughnessFactor": 0.9}}
        j["materials"].append(m); inf = look(m, name); info.append(inf); k = "decal" if inf[0] in ("solid", "glass", "unlit") else inf[0]
        m["alphaMode"] = "BLEND"; m.setdefault("extras", {})["rykers_look"] = {**m["extras"].get("rykers_look", {"version": 1}), "kind": k}; m.pop("normalTexture", None); count("overlay pieces", len(ps))
        P = to_gl(np.concatenate([g[0] for _, g in ps])).astype(np.float32); at0 = np.cumsum([0] + [len(g[0]) for _, g in ps])[:-1]
        N = (np.concatenate([g[2] for _, g in ps]) @ C.T).astype(np.float32); t = np.concatenate([g[3] + o for (_, g), o in zip(ps, at0)]).astype(np.uint32)
        j["meshes"].append({"name": name, "primitives": [{"attributes": {"POSITION": b.accessor(P, "VEC3", 34962, minmax=True), "NORMAL": b.accessor(N, "VEC3", 34962),
            "TEXCOORD_0": b.accessor(np.concatenate([g[1] for _, g in ps]).astype(np.float32), "VEC2", 34962)}, "indices": b.accessor(t.ravel(), "SCALAR", 34963), "material": len(j["materials"]) - 1}]})
        j["nodes"].append({"name": "over:" + name, "mesh": len(j["meshes"]) - 1}); j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
    if waiting:
        pic, spots = A.pack(); side = pic.shape[0]; tex = b.image(png_later(np.repeat(pic[..., None], 3, 2)), "shade.png", True); white = None
        for p, n, places, mi in waiting:
            uv = np.full((n, 2), -1.0)
            for i0, k, c, s in places: x, y, w, h = spots[c]; uv[i0:i0 + k] = (np.array([x, y]) + 0.5 + np.clip(s, 0, 1) * [w - 1, h - 1]) / side
            free = uv[:, 0] < 0
            if free.any():   # corners with a shade of their own point at a white spot of the picture
                if white is None:
                    y, x = np.nonzero(pic[1:-1, 1:-1] == 255); ok = [(a, c) for a, c in zip(y, x) if (pic[a:a + 3, c:c + 3] == 255).all()][:1] if len(y) else []; white = ok[0] if ok else (side, side)
                uv[free] = (np.array([white[1], white[0]]) + 1.5) / side
            p["attributes"]["TEXCOORD_1"] = b.accessor(np.clip(uv, 0, 1).astype(np.float32), "VEC2", 34962); p["material"] = lit_material(mi)
        for i in mats_with.values(): j["materials"][i]["occlusionTexture"] = {"index": tex, "texCoord": 1}
        st["shade_picture"] = side
    waters.weights(j, b)
    used = {k for m in j["materials"] for k in m.get("extensions", {})}
    if used: j["extensionsUsed"] = sorted(set(j.get("extensionsUsed", [])) | used)
    j.setdefault("extras", {})["rykers_looks"] = {"version": 1, "bake": st["bake"]}
    size = b.write(dst); st.update(bytes=size, bytes_before=os.path.getsize(src), world_corners=total, corners_of_a_known_face=found, corners_with_a_bake=matched, new_pictures=len(j.get("images", [])) - first_images, seconds=round(time.perf_counter() - t0, 1))
    return st


LUM = np.array([0.2126, 0.7152, 0.0722])
