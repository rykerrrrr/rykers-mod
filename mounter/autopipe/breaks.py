"""What breaks on a map and into what (r10\\breaks\\FORMAT.md), out of the player's own files: a model's prop_data (health, what hurts it, blast), the "break"
pieces of its .phy, or the generic pieces of its material in scripts/propdata.txt; surface sounds. The pieces' models go into the map's glb once each, as
hidden nodes ("variants" of part numbers no entity has), so equal pieces are one mesh. Rules go by class and model data, never by a map's or a thing's name.
  python -I breaks.py <key> <map>          what there is, as a list (writes nothing)"""
import json, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
for _p in (os.path.join(os.path.dirname(HERE), "colmount", "tools"), HERE):   # solids.py; our own bspmount_ws
    if _p not in sys.path:
        sys.path.insert(2, _p)
import numpy as np
from bspmount_ws import parts
from bspmount_ws.nums import atof, floats

INCH = 0.0254
TOP, IDS, PER = 4095, 16, 255      # the pieces' part numbers: 4095 and down, 255 "skins" each (parts.py keeps those numbers free)
LIFE, BURST = 20.0, 100.0          # a piece without a fadetime; how fast pieces leave the middle (Source units a second)
MOST_CHUNKS = 15                   # generic pieces of one brush
# func_breakable "material" -> generic pieces, sound script, surface
BRUSH = {0: ("glasschunks", "breakable.glass", "glass"), 1: ("woodchunks", "breakable.crate", "wood"), 2: ("metalchunks", "breakable.metal", "metal"),
         3: ("fleshgibs", "breakable.flesh", "flesh"), 4: ("concretechunks", "breakable.concrete", "concrete"), 5: ("ceilingtile", "breakable.ceiling", "ceiling_tile"),
         6: ("computergibs", "breakable.computer", "computer"), 7: ("glasschunks", "breakable.glass", "glass"), 8: ("concretechunks", "breakable.concrete", "rock"),
         9: ("fleshgibs", "breakable.flesh", "flesh"), 10: (None, None, None)}
# func_breakable "propdata": the number the map editor writes
KINDS = [None, "wooden.tiny", "wooden.small", "wooden.medium", "wooden.large", "wooden.huge", "metal.small", "metal.medium", "metal.large", "cardboard.small",
         "cardboard.medium", "cardboard.large", "stone.small", "stone.medium", "stone.large", "stone.huge", "glass.small", "plastic.small", "plastic.medium",
         "plastic.large", "pottery.small", "pottery.medium", "pottery.large", "pottery.huge", "glass.window"]
LOOSE = ("prop_physics", "func_physbox", "item_item_crate")


def norm(m):
    m = m.lower().replace("\\", "/").strip("/")
    m = m if m.startswith("models/") else "models/" + m
    return m if m.endswith(".mdl") else m + ".mdl"


def placed_from(d):
    """The "placementOrigin" mark of a model (Source units, its own space): a piece is put so that its mark lies on its parent's. None: it has none"""
    n, at = struct.unpack_from("<2i", d, 240); bones = struct.unpack_from("<i", d, 160)[0]
    for i in range(n if 0 < n < 256 else 0):
        o = at + 92 * i; nm = o + struct.unpack_from("<i", d, o)[0]
        if d[nm:nm + 16].split(b"\0")[0].lower() == b"placementorigin":
            b = struct.unpack_from("<i", d, o + 8)[0]; t = np.array(struct.unpack_from("<12f", d, o + 12)).reshape(3, 4)[:, 3]
            M = np.eye(4); M[:3] = np.array(struct.unpack_from("<12f", d, bones + 216 * b + 96)).reshape(3, 4)
            t = (np.linalg.inv(M) @ [*t, 1])[:3]
            return t if np.isfinite(t).all() else None
    return None


def flat(bl):
    return {k: v for k, v in bl if isinstance(v, str)}


class Book:
    """The game's tables and models, each read once."""
    def __init__(self, fs):
        import mapsounds
        self.fs, self.blocks, self.text = fs, mapsounds.blocks, mapsounds.text
        self.kinds, self.chunks, self.surfs, self.models = {}, {}, {}, {}
        for _, top in self.blocks(self.text(fs, "scripts/propdata.txt") or ""):
            for k, v in top if isinstance(top, list) else ():
                if k == "breakablemodels":
                    self.chunks.update({n: [norm(m) for m, _ in b] for n, b in v if isinstance(b, list)})
                elif isinstance(v, list):
                    self.kinds[k] = flat(v)
        files = re.findall(r'"file"\s+"([^"]+)"', self.text(fs, "scripts/surfaceproperties_manifest.txt") or "", re.I) or ["scripts/surfaceproperties.txt"]
        for f in files:
            for k, v in self.blocks(self.text(fs, f.lower()) or ""):
                if isinstance(v, list):
                    kv = flat(v); self.surfs[k] = dict(self.surfs.get(kv.get("base", "").lower(), {}), **kv)

    def surf(self, name):
        """{break, hard, soft}: sound names of a surface"""
        s = self.surfs.get((name or "default").lower()) or self.surfs.get("default", {})
        return {a: s[b].lower() for a, b in (("break", "break"), ("hard", "impacthard"), ("soft", "impactsoft")) if s.get(b)}

    def kind(self, name, seen=()):
        """prop_data of a base name, its own bases under it"""
        d = self.kinds.get((name or "").lower())
        if d is None or name in seen:
            return {}
        return dict(self.kind(d["base"], seen + (name,)) if d.get("base") else {}, **d)

    def model(self, path):
        """None: the player has no such model"""
        p = norm(path)
        if p not in self.models:
            self.models[p] = self._model(p)
        return self.models[p]

    def _model(self, p):
        d = self.fs.read(p)
        if d is None or len(d) < 408 or d[:4] != b"IDST":
            return None
        i = struct.unpack_from("<i", d, 308)[0]; at, n = struct.unpack_from("<2i", d, 312)
        kv = {}
        for k, v in self.blocks(d[at:at + n].split(b"\0")[0].decode("latin-1")) if 0 < at < len(d) and 0 < n < 1 << 20 else ():
            kv.update({a: b for a, b in (v if isinstance(v, list) else ())})
        h = struct.unpack_from("<6f", d, 104)
        m = {"surf": d[i:i + 64].split(b"\0")[0].decode("latin-1").lower(), "mass": struct.unpack_from("<f", d, 328)[0], "skins": struct.unpack_from("<i", d, 224)[0],
             "lo": np.array(h[:3], float), "hi": np.array(h[3:], float), "pieces": [], "data": None, "fire": {}, "touchy": False, "from": placed_from(d)}
        if isinstance(kv.get("prop_data"), list):
            o = flat(kv["prop_data"]); m["data"] = dict(self.kind(o.get("base")), **o)
        if isinstance(kv.get("fire_interactions"), list):
            m["fire"] = flat(kv["fire_interactions"])
        if isinstance(kv.get("physgun_interactions"), list):
            m["touchy"] = flat(kv["physgun_interactions"]).get("onfirstimpact", "").lower() == "break"
        b = self.fs.read(p[:-4] + ".phy")
        try:
            self._phy(b, m)
        except (struct.error, ValueError, IndexError, TypeError):
            pass   # no or odd .phy: the model's own box and mass
        if not (np.isfinite(m["lo"]).all() and np.isfinite(m["hi"]).all() and (m["hi"] > m["lo"]).all()):
            m["lo"], m["hi"] = np.full(3, -2.0), np.full(3, 2.0)
        return m

    def _phy(self, b, m):
        import solids
        hs = solids.Models(self.fs)   # bone bound solids are put where the bones are
        hs, _, n, _ = struct.unpack_from("<4i", b, 0); o = hs
        for _ in range(n):
            o += 4 + struct.unpack_from("<i", b, o)[0]
        kg = 0.0
        for k, v in self.blocks(b[o:].split(b"\0")[0].decode("latin-1")):
            if not isinstance(v, list):
                continue
            kv = flat(v)
            if k == "solid":
                kg += atof(kv.get("mass", "0")); m["surf"] = (kv.get("surfaceprop") or m["surf"]).lower()
            elif k == "break" and kv.get("model"):
                m["pieces"].append(kv)
        if kg > 0:
            m["mass"] = kg

    def box(self, path):
        """The solid box of a model in its own space (Source units): its .phy, else what the model says"""
        import solids
        m = self.model(path)
        if "box" not in m:
            h = solids.Models(self.fs).hulls(norm(path))
            P = np.concatenate([p for p, _ in h]) if h else None
            m["box"] = (P.min(0), P.max(0)) if P is not None and (np.ptp(P, axis=0) > 0).all() else (m["lo"], m["hi"])
        return m["box"]


def gta_box(lo, hi):
    """a box in Source units -> the same in GTA's axes and metres"""
    a, b = np.array([-hi[1], lo[0], lo[2]]) * INCH, np.array([-lo[1], hi[0], hi[2]]) * INCH
    return parts.r(a), parts.r(b)


def brush_masses(bsp):
    """{brush model: (kg, surface)} as the map compiler worked them out (lump 29)"""
    out = {}
    try:
        d = bytes(bsp.raw(29)); o = 0
        from mapsounds import blocks
        while o + 16 <= len(d):
            mi, size, keys, n = struct.unpack_from("<4i", d, o); o += 16
            if mi < 0 or size < 0 or keys < 0 or o + size + keys > len(d):
                break
            s = [flat(v) for k, v in blocks(d[o + size:o + size + keys].split(b"\0")[0].decode("latin-1")) if k == "solid" and isinstance(v, list)]
            if s:
                out[mi] = (sum(atof(x.get("mass", "0")) for x in s), s[0].get("surfaceprop", "").lower())
            o += size + keys
    except (AttributeError, KeyError, struct.error, TypeError, ValueError):
        pass
    return out


def _named_by(name, told):
    return bool(name) and any(name == t or (t.endswith("*") and name.startswith(t[:-1])) for t in told)


def whole(v):
    """health as a number the mod can read: a map may say 1e300"""
    return int(max(-1e6, min(1e6, v)))


def num(d, k, els=0.0):
    return atof(d[k]) if d.get(k) not in (None, "") else els


class Scan:
    """ents: {entity index: {"phys": .., "brk": ..}}; kinds, pieces: the shared tables; sounds: names for .sounds.json; surfs"""
    def __init__(self, bsp, E, fs):
        self.book, self.E, self.bsp = Book(fs), E, bsp
        self.ents, self.kinds, self.pieces, self.surfs, self._k, self._p = {}, [], [], {}, {}, {}
        self.masses = brush_masses(bsp)
        self.missing, self.odd = set(), []
        told = {o["to"] for e in E for o in parts.outputs(e) if o["in"] in ("break", "removehealth", "sethealth")}   # things without health that the map's logic breaks
        for i, e in enumerate(E):
            c = e.get("classname", "").lower()
            asked = _named_by(e.get("targetname", "").lower(), told)
            try:
                r = self.brush(e, c, asked) if c.startswith(("func_breakable", "func_physbox")) else self.prop(e, c, asked) if c.startswith(("prop_physics", "prop_dynamic", "item_item_crate")) else None
            except (ValueError, OverflowError, TypeError, IndexError, KeyError, struct.error) as x:   # one odd entity: the others break all the same
                r = None; self.odd.append((i, c, "%s: %s" % (type(x).__name__, str(x)[:120])))
            if r:
                self.ents[i] = r

    def piece(self, model, skin):
        m = self.book.model(model)
        if m is None:
            self.missing.add(norm(model)); return None
        skin = skin if 0 < skin < m["skins"] else 0
        k = (norm(model), skin)
        if k not in self._p:
            if len(self.pieces) >= IDS * PER:
                return None
            lo, hi = self.book.box(model)
            a, b = gta_box(lo, hi)
            self._p[k] = len(self.pieces)
            self.pieces.append({"model": k[0], "skin_of": skin, "lo": a, "hi": b, "kg": round(max(float(m["mass"]), .05), 3), "surf": self.surface(m["surf"])})
        return self._p[k]

    def surface(self, name):
        n = (name or "default").lower()
        self.surfs.setdefault(n, self.book.surf(n))
        return n

    def add(self, key, kind):
        if key not in self._k:
            self._k[key] = len(self.kinds); self.kinds.append({k: v for k, v in kind().items() if v not in (None, [], {}, 0)})
        return self._k[key]

    def generic(self, name, count, most=None):
        """up to `most` + 1 of a list that goes from small to large"""
        L = self.book.chunks.get((name or "").lower()) or []
        L = L if most is None else L[:max(most, 0) + 1]
        ids = [x for x in (self.piece(m, 0) for m in L) if x is not None]
        return {"of": ids, "n": int(count)} if ids and count > 0 else None

    def prop(self, e, c, asked):
        path = parts.model(e)
        m = self.book.model(path) if path.endswith(".mdl") else None
        if m is None:
            return None
        over, D = c.endswith("_override"), m["data"] or {}
        hp = whole(parts.num(e, "health"))
        if not over:
            hp = whole(num(D, "health", hp))
        lo, hi = self.book.box(path)
        out = {}
        if c.startswith(LOOSE):
            s = parts.num(e, "modelscale", 1.0); s = s if .01 <= s <= 100 else 1.0   # drawn at that size, too (things.scale)
            a, b = gta_box(lo * s, hi * s)
            kg, own, by = float(m["mass"]), re.search(r"mass\s*,\s*([0-9.]+)", e.get("overridescript", ""), re.I), parts.num(e, "massscale")
            if own and atof(own.group(1)) > 0:   # the map's own weight for this one; the mod multiplies by massscale, and Source doesn't here
                kg = atof(own.group(1)) / (by if by > 0 else 1)
            out["phys"] = {"mass": round(kg, 3), "lo": a, "hi": b, "surf": self.surface(m["surf"])}
        if hp <= 0 and not asked:
            return out or None
        dmg, rad = parts.num(e, "explodedamage"), parts.num(e, "exploderadius")
        if not over:
            dmg, rad = num(D, "explosive_damage", dmg), num(D, "explosive_radius", rad)
        skin = int(parts.num(e, "skin"))

        def kind():
            k = {"model": norm(path), "surf": self.surface(m["surf"]), "snd": self.book.surf(m["surf"]).get("break"), "pieces": [], "touchy": int(m["touchy"]),
                 "fire": 2 if m["fire"].get("ignite", "").lower() == "halfhealth" else int(m["fire"].get("flammable", "").lower() == "yes"),   # 2: burns from half its health on
                 "late": int(m["fire"].get("explosive_resist", "").lower() == "yes")}   # a blast only sets it on fire
            h = [round(num(D, x, 1.0), 3) for x in ("dmg.bullets", "dmg.club", "dmg.explosive")]
            if h != [1, 1, 1]:
                k["hurt"] = h
            if dmg > 0 or rad > 0:
                k["blast"] = [round(dmg, 1), round((rad or dmg * 2.5) * INCH, 2)]
            for p in m["pieces"]:
                n = self.piece(p["model"], skin)
                if n is None or p.get("ragdoll", "0") not in ("0", ""):
                    continue
                g = self.book.model(p["model"])["from"]
                at = np.array(floats(p.get("offset"))) - (0 if g is None else g if m["from"] is None else g - m["from"])
                o = [n, *parts.r(np.array(parts.gta(at)) * INCH)]
                fade, burst = num(p, "fadetime", LIFE), num(p, "burst", BURST) * INCH
                k["pieces"].append(o + [round(fade, 1), round(burst, 2)])
            if not m["pieces"] and num(D, "breakable_count") > 0:
                s = np.sort(hi - lo)
                k["any"] = self.generic(D.get("breakable_model"), num(D, "breakable_count"), int(s[1] * s[2] // 1024))
            return k
        out["brk"] = {"kind": self.add((norm(path), skin if m["pieces"] else 0, dmg, rad, over), kind), "hp": max(hp, 0)}
        if c.startswith("prop_physics") and parts.flags(e) & 2 and dmg <= 0:   # "Don't take physics damage" (base.fgd). Not for what explodes: a car should set that off
            out["brk"]["crash"] = False
        return out

    def brush(self, e, c, asked):
        m = e.get("model", "")
        mi = int(m[1:]) if m.startswith("*") and m[1:].isdigit() else 0
        if not 0 < mi < len(self.bsp.models):
            return None
        lo, hi = [np.array([float(x) for x in self.bsp.models[mi][k]]) for k in ("mins", "maxs")]
        out, f, box = {}, parts.flags(e), c.startswith("func_physbox")
        mat = 0 if c == "func_breakable_surf" else int(parts.num(e, "material"))
        chunks, snd, surf = BRUSH.get(mat, BRUSH[10])
        kg, own = self.masses.get(mi, (0.0, ""))
        if box:
            a, b = gta_box(lo, hi)
            out["phys"] = {"mass": round(kg, 2), "lo": a, "hi": b, "surf": self.surface(own or surf)}
            if kg <= 0:
                del out["phys"]["mass"]
        n = int(parts.num(e, "propdata"))
        D = self.book.kind(KINDS[n]) if 0 < n < len(KINDS) else {}
        hp = max(whole(num(D, "health", parts.num(e, "health"))), 0)   # base.fgd of HL2, GMod and Black Mesa: "0 means don't break"
        if f & 1 or mat == 7:                                   # 1: only its logic breaks it; 7: glass that no hit breaks
            hp = 0
        if not hp and not asked and (box or mat == 7 or not f & 6):   # 2, 4: walking into it or standing on it breaks it, whatever its health
            return out or None
        s = hi - lo
        count = min(MOST_CHUNKS, max(1, int((s[0] * s[1] + s[1] * s[2] + s[2] * s[0]) / 432)))
        dmg = parts.num(e, "explodemagnitude") or parts.num(e, "explodedamage")
        rad = parts.num(e, "exploderadius")
        h = [round(num(D, x, 1.0), 3) for x in ("dmg.bullets", "dmg.club", "dmg.explosive")]

        def kind():
            k = {"surf": self.surface(own or surf), "snd": snd, "any": self.generic(chunks, count), "life": 2.5 if not box else 5.0}
            if h != [1, 1, 1]:
                k["hurt"] = h
            if dmg > 0:
                k["blast"] = [round(dmg, 1), round((rad or dmg * 2.5) * INCH, 2)]
            return k
        out["brk"] = {"kind": self.add((mat, count, own, tuple(h), dmg, rad, box), kind), "hp": hp}
        if f & 1024:
            out["brk"]["crash"] = False   # being run into doesn't hurt it
        return out

    def sounds(self):
        return sorted({v for s in self.surfs.values() for v in s.values()} | {k["snd"] for k in self.kinds if k.get("snd")})

    def looks(self):
        """for props.convert_models: every piece as an entity prop of its own"""
        from bspmount_ws import props
        L = []
        for p in self.pieces:
            q = {"kind": "prop_physics", "model": p["model"], "skin": p["skin_of"], "body": 0}
            q["look"] = props.look(q); L.append(q)
        return L

    def table(self, have):
        """The "breaks" block of ents.json. have: {look: [part, skin]} out of the glb (an older glb has none: the pieces are then not drawn)"""
        P = []
        for p, q in zip(self.pieces, self.looks()):
            at = have.get(q["look"], [0, 0])
            P.append({"part": at[0], "skin": at[1], "lo": p["lo"], "hi": p["hi"], "kg": p["kg"], "surf": p["surf"], "model": p["model"]})
        return {"version": 1, "kinds": self.kinds, "pieces": P, "surfs": self.surfs}


# ---------------------------------------------------------------- the pieces' models into the glb
def have(j):
    return ((j.get("extras") or {}).get("rykers_breaks") or {}).get("pieces") or {}


def put(path, glbs, log=print):
    """glbs: [(look, a model's glb)]. Its meshes, materials and pictures go behind what the file holds; a picture that is there already is used again."""
    import hashlib, shutil
    import glbparts
    j, at = glbparts.head(path)
    if have(j) or not glbs:
        return {"pieces": len(have(j)), "bytes": 0}
    for k in ("bufferViews", "accessors", "meshes", "materials", "images", "textures", "samplers"):
        j.setdefault(k, [])
    size0 = j["buffers"][0]["byteLength"]; body = []; size = -(-size0 // 4) * 4
    pics = {}
    with open(path, "rb") as f:
        for i, im in enumerate(j["images"]):
            if "bufferView" in im:
                v = j["bufferViews"][im["bufferView"]]; f.seek(at + 8 + v.get("byteOffset", 0)); pics[hashlib.sha1(f.read(v["byteLength"])).digest()] = i
    by_pic = {}
    for i, t in enumerate(j["textures"]):
        by_pic.setdefault((t.get("source"), json.dumps(j["samplers"][t["sampler"]], sort_keys=True) if "sampler" in t else ""), i)
    mats = {}
    out, tris, new = {}, 0, 0

    def add(b, **kw):
        nonlocal size
        b = bytes(b) + b"\0" * (-len(b) % 4)
        j["bufferViews"].append(dict(buffer=0, byteOffset=size, byteLength=len(b), **kw)); body.append(b); size += len(b)
        return len(j["bufferViews"]) - 1

    for n, (look, p) in enumerate(glbs):
        g, o = glbparts.head(p)
        with open(p, "rb") as f:
            f.seek(o + 8); d = f.read()
        view = lambda i: d[g["bufferViews"][i].get("byteOffset", 0):][:g["bufferViews"][i]["byteLength"]]
        A, X = {}, {}

        def acc(i, normal=False):
            if i not in A:
                a = dict(g["accessors"][i]); v = g["bufferViews"][a["bufferView"]]
                kw = {k: v[k] for k in ("byteStride", "target") if k in v}
                b = view(a["bufferView"])
                if normal and "byteStride" not in v and not a.get("byteOffset") and a["componentType"] == 5126:   # some shards have corners without a direction
                    N = np.frombuffer(b, "<f4").reshape(-1, 3).copy(); N[~(np.linalg.norm(N, axis=1) > .5)] = (0, 1, 0); b = N.tobytes()
                a["bufferView"] = add(b, **kw); j["accessors"].append(a); A[i] = len(j["accessors"]) - 1
            return A[i]

        def tex(i):
            nonlocal new
            t = g["textures"][i]; b = view(g["images"][t["source"]]["bufferView"])
            h = hashlib.sha1(b).digest()
            if h not in pics:
                im = {k: v for k, v in g["images"][t["source"]].items() if k != "bufferView"}
                im["bufferView"] = add(b); j["bufferViews"][-1]["byteLength"] = len(b); j["images"].append(im); pics[h] = len(j["images"]) - 1; new += 1
            s = json.dumps(g["samplers"][t["sampler"]], sort_keys=True) if "sampler" in t else ""
            if (pics[h], s) not in by_pic:
                nt = {"source": pics[h]}
                if s:
                    same = next((k for k, x in enumerate(j["samplers"]) if json.dumps(x, sort_keys=True) == s), None)
                    if same is None:
                        j["samplers"].append(json.loads(s)); same = len(j["samplers"]) - 1
                    nt["sampler"] = same
                j["textures"].append(nt); by_pic[(pics[h], s)] = len(j["textures"]) - 1
            return by_pic[(pics[h], s)]

        def mat(i):
            if i not in X:
                m = json.loads(json.dumps(g["materials"][i]))

                def walk(x):
                    for k, v in x.items():
                        if isinstance(v, dict):
                            if k.endswith("Texture") and "index" in v:
                                v["index"] = tex(v["index"])
                            walk(v)
                walk(m); s = json.dumps(m, sort_keys=True)
                if s not in mats:
                    j["materials"].append(m); mats[s] = len(j["materials"]) - 1
                X[i] = mats[s]
            return X[i]
        kids = []
        for nd in g["nodes"]:
            if "mesh" not in nd:
                continue
            m = json.loads(json.dumps(g["meshes"][nd["mesh"]]))
            for q in m["primitives"]:
                q["attributes"] = {k: acc(v, k == "NORMAL") for k, v in q["attributes"].items() if k in ("POSITION", "NORMAL", "TEXCOORD_0")}
                q["indices"] = acc(q["indices"]); tris += j["accessors"][q["indices"]]["count"] // 3
                if "material" in q:
                    q["material"] = mat(q["material"])
            j["meshes"].append(m)
            j["nodes"].append({"mesh": len(j["meshes"]) - 1, **({k: nd[k] for k in glbparts.TRS if k in nd} if "skin" not in nd else {})}); kids.append(len(j["nodes"]) - 1)
        if not kids:
            continue
        part, skin = TOP - n // PER, n % PER + 1
        j["nodes"].append({"name": "piece:%d:%d" % (part, skin), "children": kids})
        out[look] = [part, skin]
        x = j.setdefault("extras", {}).setdefault("rykers_parts", {"version": 1, "variants": {}})
        x["variants"].setdefault(str(part), {})[str(skin)] = len(j["nodes"]) - 1
    j["extras"]["rykers_breaks"] = {"version": 1, "pieces": out}
    for k in ("materials", "images", "textures", "samplers"):
        if not j[k]:
            del j[k]
    j["buffers"][0]["byteLength"] = size
    js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
    was = os.path.getsize(path)
    with open(path, "rb") as f, open(path + ".tmp", "wb") as o:
        o.write(struct.pack("<4sII", b"glTF", 2, 28 + len(js) + size) + struct.pack("<I4s", len(js), b"JSON") + js + struct.pack("<I4s", size, b"BIN\0"))
        f.seek(at + 8); left = size0
        while left:
            b = f.read(min(left, 1 << 22)); o.write(b); left -= len(b)
        o.write(b"\0" * (-size0 % 4)); o.writelines(body)
    os.replace(path + ".tmp", path)
    return {"pieces": len(out), "triangles": tris, "new_pictures": new, "bytes": os.path.getsize(path) - was}


def models(scan, fs, key, root, log=print):
    """-> [(look, glb)]: the pieces made by the props' own converter, in this map's folder of models"""
    import epgames
    from bspmount_ws import props
    L = scan.looks()
    if not L:
        return []
    if epgames.is_bm(key):   # as the map's own props (ep.py), so their pictures are the same ones
        os.environ["AUTOPIPE_PROPTEX"] = os.environ.get("AUTOPIPE_BM_PROPTEX") or "512"
    res, _ = props.convert_models(L, fs, os.path.join(root, "_models"), log, cap=len(L), map_dir=root)
    out = []
    for q in L:
        r = res.get(q["look"]) or {}
        if r.get("glb"):
            out.append((q["look"], os.path.normpath(os.path.join(root, r["glb"]))))
    return out


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    import collections, time, epgames
    from bspmount_ws.bsp import BSP
    from bspmount_ws.fs import FileSystem, find_map
    dirs = epgames.game_dirs(sys.argv[1]); data, _ = find_map(sys.argv[2], dirs); b = BSP(data, sys.argv[2]).load(); E = b.entities()
    fs = FileSystem(lambda s: None); fs.add_zip(b.pak(), "pak")
    for d in dirs: fs.add_game(d)
    t = time.perf_counter(); s = Scan(b, E, fs)
    c = collections.Counter((E[i]["classname"], "breaks" if "brk" in r and r["brk"]["hp"] else "by its logic" if "brk" in r else "loose") for i, r in s.ents.items())
    for k, n in sorted(c.items()): print("%5d %-26s %s" % (n, *k))
    for i, k in enumerate(s.kinds): print(sum(r.get("brk", {}).get("kind") == i for r in s.ents.values()), json.dumps(k))
    print(len(s.kinds), "kinds", len(s.pieces), "pieces", "missing", sorted(s.missing), "sounds", len(s.sounds()), "%.1f s" % (time.perf_counter() - t))
