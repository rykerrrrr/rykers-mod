"""goldworld: the look of a GoldSource map -> one .glb the mesh loader reads (GOLD-FORMAT.md section 4): materials by texture name marks and render
modes, one mesh per material, moving things as nodes of their own, baked light as one shade picture and one colour picture on the same places."""
import json, math, re
import numpy as np
import goldbsp as gb, gltf, pics, shade

MAXV, MAXTEX = 65535, 1024
TOOLS = {"aaatrigger", "aaa_trigger", "clip", "null", "origin", "hint", "skip", "solidhint", "bevel", "bevelbrush", "bevelhint", "clipbevel", "clipbevelbrush", "cliphull1", "cliphull2",
         "cliphull3", "noclip", "boundingbox", "contentempty", "contentsolid", "contentwater", "contentsky", "splitface", "nodraw", "translucent", "info_texlights"}
TEXGAMMA = 2.0 / 2.5          # the engine's own texture curve at its default settings (texgamma 2, gamma 2.5)
SCREEN = 2.2                  # screen value -> light
LUM = np.array([0.2126, 0.7152, 0.0722])
LIQUID = {gb.WATER: "water", gb.SLIME: "slime", gb.LAVA: "lava"}
STYLES = {4: 0.5, 9: 0.5}     # the two slow on/off patterns; the other flickering ones stay near full brightness


def is_sky(n): return n[:3].lower() == "sky"
def is_tool(n): return n.lower() in TOOLS
def is_liquid(n): return n[:1] in ("!", "*") or n[:5].lower() in ("water", "laser")


def liquid_of(n, contents=None):
    """water / slime / lava: by what the tree says is in it, else by the compiler's own name rule"""
    if contents in LIQUID: return LIQUID[contents]
    k = n[1:].lower()
    return "lava" if k.startswith("lava") else "slime" if k.startswith("slime") else "water"


def to_light(a): return (np.asarray(a, np.float64) / 255.0) ** SCREEN


def look_of(e):
    """(what: solid | glass | light | hidden, strength 0..1, one colour or None) of a brush entity as it starts"""
    m = int(gb.num(e, "rendermode")); a = min(max(gb.num(e, "renderamt"), 0), 255) / 255
    if m == 0: return "solid", 1.0, None
    if a <= 0: return "hidden", 0.0, None
    if m == 1: return ("solid" if a >= 0.98 else "glass"), a, [min(max(c, 0), 255) / 255 for c in gb.vec(e.get("rendercolor"))]
    if m == 2: return ("solid" if a >= 0.98 else "glass"), a, None
    if m in (3, 5): return "light", a, None
    return "solid", 1.0, None


def style_levels(ents):
    """{style: 0..1} at the start; a style no lamp explains is on."""
    out = {s: STYLES.get(s, 1.0) for s in range(255)}
    for e in ents:
        if not e.get("classname", "").lower().startswith("light"): continue
        s = int(gb.num(e, "style"))
        if s < 32 or s > 254: continue
        p = e.get("pattern", "").strip().lower(); on = min(1.5, sum(max(0, ord(c) - 97) for c in p) / 12 / len(p)) if p.isalpha() else 1.0
        out[s] = 0.0 if int(gb.num(e, "spawnflags")) & 1 else on
    return out


class World:
    def __init__(self, b, files, log=print, anim=False, maxtex=MAXTEX):
        self.b, self.log, self.anim, self.maxtex = b, log, anim, maxtex
        self.T = gb.Textures(b, files, log); self.parts = gb.part_ids(b.ents); self.st = {"skipped": {}, "faces": len(b.faces), "drawn": 0}
        self.names = [t["name"] for t in b.tex]; self.size = [(max(t["w"], 1), max(t["h"], 1)) for t in b.tex]
        self.rows = {}
        for n in self.names:      # +0name .. +9name, +aname .. +jname (the other state), -0name .. (laid at random)
            if len(n) > 2 and n[0] in "+-" and n[1].lower() in "0123456789abcdefghij": self.rows.setdefault((n[0], n[2:].lower()), {})[n[1].lower()] = n
        self.levels = style_levels(b.ents); self.lit = len(b.lighting) > 0
        self._charts, self._page = [], {}

    def skip(self, why, n=1): self.st["skipped"][why] = self.st["skipped"].get(why, 0) + n

    # ---- which picture
    def frames(self, n, alt=False):
        r = self.rows.get((n[0], n[2:].lower())) if len(n) > 2 and n[0] in "+-" else None
        if not r: return [n]
        dig, let = [r[c] for c in "0123456789" if c in r], [r[c] for c in "abcdefghij" if c in r]
        if n[0] == "-": return dig or [n]
        now = let if n[1].lower() in "abcdefghij" else dig; other = dig if now is let else let
        return (other or now if alt else now) or [n]

    def pick(self, fi, alt=False):
        n = self.b.texname(fi); f = self.frames(n, alt)
        if n[:1] == "-" and len(f) > 1:      # random tiles: one of them by the face's place, always the same
            c = np.floor(self.b.points(fi).mean(0) / 16); return f[int(abs(c[0] * 7 + c[1] * 13 + c[2] * 29)) % len(f)]
        return f[0]

    # ---- faces
    def face(self, fi):
        """(points, uv, normal, triangles) in map units, or None. Corners go clockwise seen from the room, so they are turned round."""
        b = self.b
        if b.bad_faces[fi]: self.skip("bad numbers"); return None
        P = b.points(fi); f = b.faces[fi]; ti = b.texinfo[f["texinfo"]]; n = b.normal(fi)
        w, h = self.size[ti["tex"]] if 0 <= ti["tex"] < len(self.size) else (64, 64)
        s, t = ti["s"].astype(float), ti["t"].astype(float); uv = np.stack([(P @ s[:3] + s[3]) / w, (P @ t[:3] + t[3]) / h], 1)
        if not np.isfinite(uv).all(): uv = np.zeros_like(uv)
        uv -= np.floor(uv.min(0)); k = len(P); tri = np.stack([np.zeros(k - 2, int), np.arange(1, k - 1), np.arange(2, k)], 1)
        a = np.cross(P[tri[:, 1]] - P[tri[:, 0]], P[tri[:, 2]] - P[tri[:, 0]]); tot = a.sum(0)
        if np.linalg.norm(tot) < 0.02: self.skip("no area"); return None
        if tot @ n < 0: tri = tri[:, ::-1]
        else: self.st["turned"] = self.st.get("turned", 0) + 1
        return P, uv, n, tri

    def page(self, fi):
        """The face's lightmap as (h, w, 3) screen values 0..1 per style: {style: picture}, and the corners' places on it (s, t) in samples"""
        f = self.b.faces[fi]; ti = self.b.texinfo[f["texinfo"]]; P = self.b.points(fi)
        st = np.stack([P @ ti["s"][:3].astype(float) + float(ti["s"][3]), P @ ti["t"][:3].astype(float) + float(ti["t"][3])], 1)
        st = st.astype(np.float32).astype(np.float64)     # added up exactly, then kept as a 32-bit number: only so does every page end where the next begins
        lo, hi = np.floor(st.min(0) / 16), np.ceil(st.max(0) / 16); w, h = (hi - lo).astype(int) + 1; at = st / 16 - lo
        if ti["flags"] & 1 or w > 512 or h > 512 or w < 1 or h < 1: return None, None
        o = int(f["lightofs"]); got = {}
        if o < 0 or f["styles"][0] == 255: return {}, (at, w, h)
        for k, s in enumerate(f["styles"]):
            if s == 255: break
            a = o + k * w * h * 3
            if a + w * h * 3 > len(self.b.lighting): self.st["lightmaps past the end"] = self.st.get("lightmaps past the end", 0) + 1; break
            got[int(s)] = self.b.lighting[a:a + w * h * 3].reshape(h, w, 3)
        return got, (at, w, h)

    def check_pages(self):
        """Share of faces whose lightmap ends where the next one starts: shows that the page sizes are right."""
        b = self.b; r = []
        for fi in range(len(b.faces)):
            f = b.faces[fi]
            if b.bad_faces[fi] or f["lightofs"] < 0 or f["styles"][0] == 255: continue
            g, x = self.page(fi)
            if g: r.append((int(f["lightofs"]), int(f["lightofs"]) + 3 * x[1] * x[2] * int((np.cumprod(f["styles"] != 255)).sum())))
        if not r: return None
        starts = {a for a, _ in r} | {len(b.lighting)}; tight = sum(z in starts for _, z in r) / len(r); r.sort(); over = sum(r[i][1] > r[i + 1][0] for i in range(len(r) - 1) if r[i][0] != r[i + 1][0]) / len(r)
        return {"ends_at_next": round(tight, 4), "overlaps": round(over, 4)}

    # ---- materials
    def add(self, into, fi, off, ent, what, amt, colour, contents=None, alt=False):
        b = self.b; name = b.texname(fi)
        if is_sky(name): return self.skip("sky")
        if is_tool(name): return self.skip("tool texture")
        if ent is not None and is_liquid(name) and b.normal(fi)[2] < 0.9: return self.skip("side of a liquid entity")      # only its top is seen, as in the engine
        g = self.face(fi)
        if g is None: return
        P, uv, n, tri = g; pic = self.pick(fi, alt); scroll = 0
        if name[:6].lower() == "scroll" and ent is not None:
            sp = gb.num(ent, "speed") if ent.get("classname", "").lower() == "func_conveyor" else 0
            if sp: scroll = round(-sp / self.size[b.texinfo[b.faces[fi]["texinfo"]]["tex"]][0], 4)
        kind = what
        if is_liquid(name):
            kind = liquid_of(name, contents)
            if kind == "water" and what == "light": kind = "light"
        key = (pic.lower(), kind, round(amt, 2) if kind in ("glass", "light", "water") else 1.0, tuple(round(c, 3) for c in colour) if colour else None, scroll)
        into.setdefault(key, []).append((fi, P + off if off is not None else P, uv, n, tri)); self.st["drawn"] += 1

    def gather(self):
        b = self.b; m0 = b.models[0]; still, moving, var, hidden, self.liquid = {}, {}, {}, {}, []
        for fi in range(m0.firstface, min(m0.firstface + m0.numfaces, len(b.faces))):
            con = None; n = b.texname(fi)
            if is_liquid(n) and not b.bad_faces[fi]:
                c = b.points(fi).mean(0); d = b.normal(fi)
                con = next((x for x in (b.contents_at(c - d * 2), b.contents_at(c + d * 2)) if x in LIQUID), None)
                self.liquid.append((fi, con or gb.WATER)); continue
            self.add(still, fi, None, None, "solid", 1.0, None)
        for i, e in enumerate(b.ents):
            mi = gb.model_of(e); c = e.get("classname", "").lower()
            if not 0 < mi < len(b.models) or not gb.draws(c): continue
            m = b.models[mi]; off = np.array(gb.vec(e.get("origin"))); off = off if off.any() else None; what, amt, col = look_of(e); pid = self.parts.get(i); con = int(gb.num(e, "skin"))
            con = con if con in LIQUID else None; fs = range(m.firstface, min(m.firstface + m.numfaces, len(b.faces)))
            into = still if pid is None else moving.setdefault(pid, {})
            if what == "hidden":
                self.skip("hidden brush entity"); hidden[i] = True
                if pid is not None:
                    for fi in fs: self.add(var.setdefault((pid, 1), {}), fi, off, e, "solid", 1.0, None, con)
                continue
            two = False
            for fi in fs:
                self.add(into, fi, off, e, what, amt, col, con); n = b.texname(fi); two |= n[:1] == "+" and self.frames(n, True) != self.frames(n)
            if two and pid is not None:
                for fi in fs: self.add(var.setdefault((pid, 1), {}), fi, off, e, what, amt, col, con, alt=True)
        self.still, self.moving, self.var, self.hidden = still, moving, var, hidden

    def add_water(self, drop=()):
        """The world's own water, after the place is known: `drop` = heights (map units) whose top the game's sea shows instead."""
        n = 0
        for fi, con in self.liquid:
            z = float(self.b.points(fi)[:, 2].mean())
            if abs(self.b.normal(fi)[2]) > 0.9 and any(abs(z - d) < 20 for d in drop): n += 1; self.skip("water where the sea is"); continue
            self.add(self.still, fi, None, None, "solid", 1.0, None, con)
        return n

    # ---- light
    def bake(self, detail=10e6):
        """One place per lit face in the shared picture: a list the glb writer asks for by face."""
        P = []
        for pm in [self.still, *self.moving.values()]:
            for key, fs in pm.items():
                if key[1] == "solid": P += [q[t] for _, q, _, _, t in fs]
        tris = gb.gl(np.concatenate(P).reshape(-1, 3)).reshape(-1, 3, 3) if P else np.zeros((0, 3, 3))
        self.grid = shade.Grid(tris, cells=detail); A = shade.Atlas(); self.spots = {}; raw = []; self.used_styles = {}
        for pm in [self.still, *self.moving.values(), *self.var.values()]:
            for key, fs in pm.items():
                if key[1] not in ("solid", "slime"): continue
                for fi, q, uv, n, t in fs:
                    if fi in self.spots: continue
                    got, x = self.page(fi) if self.lit else (None, None)
                    if got is None: self.spots[fi] = None; continue
                    at, w, h = x; col = np.zeros((h, w, 3))
                    for s, a in got.items(): col += a * self.levels.get(s, 1.0); self.used_styles[s] = self.used_styles.get(s, 0) + 1
                    raw.append((fi, np.minimum(col, 255.0), at, w, h, q, n, got)); self.spots[fi] = len(raw) - 1
        lum = [to_light(c).reshape(-1, 3) @ LUM for _, c, *_ in raw]; every = np.concatenate(lum) if lum else np.zeros(0)
        ref = self.sky_ref(); ref = ref if ref else float(np.percentile(every[every > 1e-5], 60)) if (every > 1e-5).any() else 1.0
        self.raw, sheets = raw, []
        for (fi, col, at, w, h, q, n, got), l in zip(raw, lum):
            G = gb.gl(q); N = gb.gl_dir(n)[0]; fit, *_ = np.linalg.lstsq(np.c_[at, np.ones(len(at))], G, rcond=None)
            x, y = np.meshgrid(np.arange(w), np.arange(h)); pt = np.c_[x.ravel(), y.ravel(), np.ones(w * h)] @ fit; pt = shade.inset(pt, G, N, 1.6 * self.grid.h)
            A.add(shade.combine(self.grid.at(pt, np.tile(N, (w * h, 1))), l, ref).reshape(h, w))
        full = [c.shape for c in A.charts]
        self.shade, places = A.pack() if raw else (np.full((4, 4), 255, np.uint8), []); self.places, side = places, self.shade.shape[0]
        # colour picture(s) on the same places; pages the packer had to make smaller are made smaller the same way
        col = np.zeros((side, side, 3), np.uint8); more = {}
        def put(pic, k, a):
            x, y, w, h = places[k]
            while a.shape[:2] != (h, w):
                a = np.stack([shade.Atlas.half(a[..., c].astype(np.float32)) for c in range(3)], -1)
            pic[y - 1:y + h + 1, x - 1:x + w + 1] = np.pad(np.clip(np.round(a), 0, 255).astype(np.uint8), ((1, 1), (1, 1), (0, 0)), "edge")
        for k, r_ in enumerate(raw):
            put(col, k, r_[1])
            for s, a in r_[7].items():
                if s and a.any(): put(more.setdefault(s, np.zeros((side, side, 3), np.uint8)), k, a)
        self.colour, self.style_pics = col, more; self.st["light"] = {"faces": len(raw), "side": side, "made_smaller": sum(f != (p[3], p[2]) for f, p in zip(full, places)), "ref": round(ref, 4),
            "median": round(float(np.median(every)), 4) if len(every) else None, "black": round(float((every < 1e-4).mean()), 3) if len(every) else None, "full": round(float((every > 0.98).mean()), 3) if len(every) else None,
            "styles": sorted(self.used_styles), "voxel_m": round(self.grid.h, 3), "mean_shade": round(float(np.mean([c.mean() for c in A.charts])), 3) if raw else None}

    def sky_ref(self):
        """The light from the sky alone on open ground, when the map says it"""
        for e in self.b.ents:
            if e.get("classname") == "light_environment" and e.get("_diffuse_light"):
                v = gb.vec(e["_diffuse_light"], 4); v[3] = v[3] or 255.0; x = float(to_light(np.array(v[:3])) @ LUM) * v[3] / 255
                if x > 1e-3: return x
        return None

    # ---- the file
    def write(self, path):
        b = gltf.Builder(); j = b.j; j["asset"]["generator"] = "goldmount (local only)"; tex, mats = {}, {}; self.info = {}
        side = self.shade.shape[0]; shade_tex = b.image(pics.png(self.shade), "shade.png", True) if self.raw else None
        lo, hi = np.full(3, np.inf), np.full(3, -np.inf); cnt = {"triangles": 0, "vertices": 0, "draws": 0}
        white = None
        if self.raw:
            free = self.shade == 255; y = next(((a, c) for a, c in ((side - 2, side - 2), (side - 2, 1)) if free[a - 1:a + 2, c - 1:c + 2].all()), None); white = y

        def picture(name):
            a = self.T.rgba(name)
            if a is None: return None
            c = (255 * (np.arange(256) / 255.0) ** TEXGAMMA + 0.5).astype(np.uint8); a = a.copy(); a[..., :3] = c[a[..., :3]]
            if a[..., 3].min() == 255: a = a[..., :3]
            return pics.shrink(a, self.maxtex)

        def image(name):
            k = name.lower()
            if k not in tex:
                a = picture(name); tex[k] = None if a is None else (b.image(pics.png(a), re.sub(r"[^\w+~!{}-]", "_", k) + ".png"), a.shape[2] == 4, a[..., :3].reshape(-1, 3))
            return tex[k]

        def sheet(names):
            k = "|".join(names).lower()
            if k not in tex:
                p = [picture(n) for n in names]; p = [x for x in p if x is not None and x.shape == p[0].shape] if p and p[0] is not None else []
                if len(p) < 2: tex[k] = None
                else:
                    c = 2 ** math.ceil(math.log2(math.sqrt(len(p)))); r = 2 ** math.ceil(math.log2(-(-len(p) // c))); h, w, d = p[0].shape; s = np.zeros((h * r, w * c, d), np.uint8)
                    for i, a in enumerate(p): s[i // c * h:(i // c + 1) * h, i % c * w:(i % c + 1) * w] = a
                    tex[k] = (b.image(pics.png(s), "sheet.png"), d == 4, p[0][..., :3].reshape(-1, 3), [c, r, len(p), 10.0])
            return tex[k]

        def material(key, lit):
            if (key, lit) in mats: return mats[key, lit]
            name, kind, amt, colour, scroll = key; got = image(name); fr = self.frames(name); m = {"name": name + ("" if kind == "solid" else " [%s]" % kind), "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.9}}
            pbr, look, ex = m["pbrMetallicRoughness"], {"version": 1, "kind": "solid"}, {}
            if len(fr) > 1 and name[0] == "+":
                ex["rykers_frames"] = {"names": fr, "per_second": 10}
                if self.anim and (s := sheet(fr)): got = s; look["frames"] = s[3]
            if got: pbr["baseColorTexture"] = {"index": got[0]}
            else: pbr["baseColorFactor"] = [0.35, 0.35, 0.35, 1.0]
            if colour and kind != "light": pbr.pop("baseColorTexture", None); pbr["baseColorFactor"] = [round(float(c), 4) for c in to_light(np.array(colour) * 255)] + [1.0]
            avg = to_light(got[2]).mean(0) if got else np.array([0.1, 0.15, 0.17])
            if got and got[1]: m["alphaMode"], m["alphaCutoff"] = "MASK", 0.5
            if kind == "glass": m["alphaMode"] = "BLEND"; m.pop("alphaCutoff", None); look["kind"] = "glass"; pbr["roughnessFactor"] = 0.15; pbr["baseColorFactor"] = pbr.get("baseColorFactor", [1, 1, 1, 1])[:3] + [round(amt, 3)]
            elif kind == "light": m["alphaMode"] = "BLEND"; m.pop("alphaCutoff", None); look["kind"] = "light"; ex["additive"] = True; pbr["baseColorFactor"] = [round(amt ** SCREEN, 4)] * 3 + [1.0]
            elif kind == "water": pbr.pop("baseColorTexture", None); pbr["baseColorFactor"] = [round(float(c), 4) for c in np.clip(avg * 0.6, 0.004, 0.5)] + [1.0]; pbr["roughnessFactor"] = 0.06; m["alphaMode"] = "BLEND"; look.update(kind="water", scroll=[0.03, 0.02], scroll2=[-0.02, 0.025])
            elif kind == "slime": pbr["roughnessFactor"] = 0.25; look["scroll"] = [0.01, 0.008]
            if got and (kind == "lava" or name[:1] == "~" or name[2:3] == "~" and name[:1] in "+-"): m["emissiveTexture"] = {"index": got[0]}; m["emissiveFactor"] = [1.0] * 3 if kind == "lava" else [0.5] * 3
            if scroll: look["scroll"] = [scroll, 0.0]
            if look["kind"] != "solid" or len(look) > 2: ex["rykers_look"] = look
            if ex: m["extras"] = ex
            if lit and shade_tex is not None: m["occlusionTexture"] = {"index": shade_tex, "texCoord": 1}
            if kind == "light": m["doubleSided"] = True
            j["materials"].append(m); mats[key, lit] = len(j["materials"]) - 1; self.info[name] = {"kind": kind if kind != "solid" else "cut" if got and got[1] else "solid", "frames": len(fr), "found": bool(got)}
            return mats[key, lit]

        def prims(pm):
            nonlocal lo, hi; out = []
            for key, fs in sorted(pm.items(), key=lambda x: str(x[0])):
                rows = {True: [], False: []}
                for f in fs: rows[key[1] in ("solid", "slime") and self.spots.get(f[0]) is not None].append(f)
                for lit, fs_ in rows.items():
                    at = 0
                    while at < len(fs_):
                        nv, end = 0, at
                        while end < len(fs_) and nv + len(fs_[end][1]) <= MAXV: nv += len(fs_[end][1]); end += 1
                        G = fs_[at:end]; at = end; base = np.cumsum([0] + [len(g[1]) for g in G])
                        P = gb.gl(np.concatenate([g[1] for g in G])).astype(np.float32); N = np.repeat(gb.gl_dir(np.array([g[3] for g in G])), np.diff(base), 0); N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
                        T = np.concatenate([g[4] + o for g, o in zip(G, base)]).astype(np.uint16)
                        a = {"POSITION": b.accessor(P, "VEC3", 34962, minmax=True), "NORMAL": b.accessor(N.astype(np.float32), "VEC3", 34962), "TEXCOORD_0": b.accessor(np.concatenate([g[2] for g in G]).astype(np.float32), "VEC2", 34962)}
                        if lit:
                            U = np.zeros((nv, 2), np.float32)
                            for g, o in zip(G, base):
                                k = self.spots[g[0]]; x, y, w, h = self.places[k]; s, w0, h0 = self.raw[k][2:5]
                                U[o:o + len(g[1])] = (np.array([x, y]) + 0.5 + np.clip(s / [max(w0 - 1, 1), max(h0 - 1, 1)], 0, 1) * [w - 1, h - 1]) / side
                            a["TEXCOORD_1"] = b.accessor(U, "VEC2", 34962)
                        elif key[1] == "solid" and self.lit is False or key[1] == "slime" and not lit:
                            c = gb.gl(np.concatenate([g[1] for g in G])); a["_SHADE"] = b.accessor(np.maximum(shade.combine(self.grid.at(c, N)), 0.3).astype(np.float32), "SCALAR", 34962)
                        out.append({"attributes": a, "indices": b.accessor(T.ravel(), "SCALAR", 34963), "material": material(key, lit)})
                        lo, hi = np.minimum(lo, P.min(0)), np.maximum(hi, P.max(0)); cnt["triangles"] += len(T); cnt["vertices"] += nv; cnt["draws"] += 1
            return out

        def node(name, pr, scene=True):
            n = {"name": name}
            if pr: j["meshes"].append({"name": name, "primitives": pr}); n["mesh"] = len(j["meshes"]) - 1
            j["nodes"].append(n)
            if scene: j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
            return len(j["nodes"]) - 1
        for key in sorted({k for k in self.still}, key=str): node(key[0] or "no name", prims({key: self.still[key]}))
        for pid in sorted(self.parts.values()): node(gb.part_name(pid), prims(self.moving.get(pid, {})))
        variants = {}
        for (pid, skin), pm in sorted(self.var.items()):
            if pm: variants.setdefault(str(pid), {})[str(skin)] = node("variant:%d:%d" % (pid, skin), prims(pm), False)
        j["extras"] = {"rykers_parts": {"version": 1, "variants": variants}, "rykers_looks": {"version": 1, "bake": bool(self.raw)}}
        if self.raw:
            im = lambda a, n: j["textures"][b.image(pics.png(a), n, True)]["source"]
            j["extras"]["rykers_light"] = {"version": 1, "image": im(self.colour, "light.png"), "texCoord": 1, "space": "srgb", "scale": 1.0, "styles": {str(s): im(a, "light_%d.png" % s) for s, a in sorted(self.style_pics.items())}}
        size = b.write(path); self.box = (np.array([-hi[0], lo[2], lo[1]]), np.array([-lo[0], hi[2], hi[1]])) if cnt["draws"] else (np.zeros(3), np.zeros(3))
        px = sum((lambda h, w: h * w * 4 * 4 // 3)(*pics_size(j, b.bin, t["source"])) for t in j.get("textures", []) if not j["images"][t["source"]]["name"].startswith("light"))
        self.st.update(cnt, glb_bytes=size, parts=len(self.parts), variants=len(self.var), pictures=len(j.get("images", [])), gpu_mb=round((px + cnt["vertices"] * 48 + cnt["triangles"] * 12) / 2 ** 20, 1)); return self.st


def pics_size(j, bin_, i):
    import struct
    o = j["bufferViews"][j["images"][i]["bufferView"]]["byteOffset"]; return struct.unpack(">II", bin_[o + 16:o + 24])[::-1]
