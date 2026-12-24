"""mapsteps.py: what every face of a map's hidden floor is made of, and the sounds feet make on it. Reads the finished <map>.rfloor and .rparts (it never
changes them, so any floor gets it, old ones too) and looks each face up in the map again: the brush side, terrain triangle or model it came from.
The surface is the texture's $surfaceprop (blended ground: the one that shows more there), a model's own; its step sounds come from the player's own
scripts/surfaceproperties*.txt. living.py's step "steps" calls build(). Rules go by the files' own numbers, never by a map's name.

<map>.rsteps "RYKERS STEPS 1\\n", little-endian: u32 the CRC at the end of the .rfloor it belongs to, u32 faces, u32 parts, u32 mixed;
  faces x u8 surface (an index of "surfs"); parts x {u16 part, u8 surface, u8 0}; mixed x u32 triangle << 8 | surface: triangles (the .rfloor's order) of a
  terrain face that isn't all of one kind; u32 CRC-32 of every byte before it. Surface 0 is "default".
<map>.steps.json: the form of .sounds.json ("sounds"), and "surfs": [{"n": name, "k": game material letter, "l": sound name, "r": sound name, "b": sound
  name of a bullet's hit}...],
  "water", "wade", "ladder": indices of surfs; "water_at": [{"lo", "hi", "p": [[nx, ny, nz, d]...]}...] the map's water, in the frame of its drawing
  (GTA metres: -y, x, z of Source); p only when it isn't a plain box: inside is n.p <= d for all.
Older programs know neither file. The sounds stay in the shared cache on this PC."""
import json, math, os, re, struct, zlib
import numpy as np

INCH = .0254
MAGIC = b"RYKERS STEPS 1\n"
WATER = 0x30          # CONTENTS_WATER | CONTENTS_SLIME
ALWAYS = ("default", "water", "wade", "ladder")
MOST = 255
_u = struct.unpack_from


def surfaces(fs, blocks, text):
    """scripts/surfaceproperties*.txt as the engine reads them, by the notes in those files: one after the other, whatever a surface doesn't say it has from
    "default" (or its base), and a name listed again overrides what it said before. A map may bring its own list or files (its pak comes first)."""
    man = re.findall(r'"file"\s+"([^"]+)"', re.sub(r"//[^\n]*", "", text(fs, "scripts/surfaceproperties_manifest.txt") or ""), re.I)
    own = ["scripts/surfaceproperties.txt", "scripts/surfaceproperties_hl2.txt"]

    def read(files):
        out = {}
        for f in dict.fromkeys(f.lower().replace("\\", "/") for f in files):
            for k, v in blocks(text(fs, f) or ""):
                if not isinstance(v, list):
                    continue
                o = dict(out.get(k) or out.get("default", {}))
                for a, x in v:
                    if isinstance(x, str):
                        if a == "base":
                            o = dict(out.get(x.strip().lower(), o))
                        else:
                            o[a] = x
                out[k] = o
        return out
    out = read(man or own)
    return out if "default" in out else read(own + man)   # a map's list that leaves out the game's own file


class Made:
    """Names -> indices of the "surfs" table"""
    def __init__(self, fs, bsp, props):
        self.fs, self.bsp, self.props = fs, bsp, props
        self.names, self.tex, self.mdl, self.unknown = ["default"], {}, {}, {}
        self.no_file = set()

    def index(self, name, who):
        n = name.strip().lower()
        if not n:
            return 0
        if n not in self.props:
            self.unknown.setdefault(n, who)
            return 0
        if n not in self.names:
            if len(self.names) >= MOST - len(ALWAYS):
                return 0
            self.names.append(n)
        return self.names.index(n)

    def texture(self, name):
        """-> (surface, the second one of a blend or None, does the texture say, is it a tool's: nodraw, clip...)"""
        k = name.lower().replace("\\", "/")
        if k not in self.tex:
            from hl2mount import vmt
            m = vmt.load(self.fs, "materials/" + k + ".vmt", lambda s: None)
            if m is None:
                self.no_file.add(k); self.tex[k] = (0, None, False, False)
            else:
                a, b = m.keys.get("$surfaceprop"), m.keys.get("$surfaceprop2")
                self.tex[k] = (self.index(a, k) if isinstance(a, str) else 0, self.index(b, k) if isinstance(b, str) else None, isinstance(a, str), k.startswith("tools/"))
        return self.tex[k]

    def texinfo(self, ti):
        return self.texture(self.bsp.texname(self.bsp.texinfo[ti]["texdata"])) if ti >= 0 else (0, None, False, True)

    def model(self, path):
        """-> (surface, box lo, box hi, was the file there)"""
        k = path.lower().replace("\\", "/")
        if k not in self.mdl:
            d = self.fs.read(k)
            if d is None or len(d) < 408 or d[:4] != b"IDST":
                self.no_file.add(k); self.mdl[k] = (0, None, None, False)
            else:
                o = _u("<i", d, 308)[0]; h = np.array(_u("<6f", d, 104), float)
                n = d[o:o + 64].split(b"\0")[0].decode("latin-1") if 0 < o < len(d) else ""
                self.mdl[k] = (self.index(n, k), h[:3], h[3:], True) if np.isfinite(h).all() else (self.index(n, k), None, None, True)
        return self.mdl[k]


class Solids:
    """Convex shapes of the map (metres, Source axes) by 4 m cells: which one has a face there?"""
    def __init__(self, cell=4.0):
        self.cell, self.grid, self.items, self.wide = cell, {}, [], []

    def add(self, n, d, lo, hi, side, clip):
        i = len(self.items); self.items.append((n, d, lo, hi, side, clip))
        a, z = np.floor((lo - .05) / self.cell).astype(int), np.floor((hi + .05) / self.cell).astype(int)
        if np.prod(z - a + 1.0) > 20000:   # a floor of the whole map: always looked at
            self.wide.append(i); return
        for x in range(a[0], z[0] + 1):
            for y in range(a[1], z[1] + 1):
                for t in range(a[2], z[2] + 1):
                    self.grid.setdefault((x, y, t), []).append(i)

    def near(self, p):
        return self.grid.get(tuple(np.floor(p / self.cell).astype(int)), []) + self.wide

    def face(self, p, n):
        """the surface of the side that lies there, facing that way; None: no such side"""
        for i in self.near(p):
            N, D, lo, hi, side, clip = self.items[i]
            if (p < lo - .02).any() or (p > hi + .02).any() or (N @ p - D > .02).any():
                continue
            k = np.where((np.abs(N @ p - D) < .012) & (N @ n > .999))[0]
            if len(k):
                return side[k[0]], clip
        return None

    def under(self, p, down=.7):
        """for an invisible clip face: what lies just under it"""
        for z in np.arange(.02, down, .07):
            q = p - np.array([0, 0, z])
            for i in self.near(q):
                N, D, lo, hi, side, clip = self.items[i]
                if not clip and (q >= lo - .01).all() and (q <= hi + .01).all() and (N @ q - D < .01).all():
                    return side[int(np.argmax(N[:, 2]))]
        return None


def shapes(bsp, made, mf, solids, ents):
    from bspmount_ws.collision import model_brushes, brush_planes
    from bspmount_ws.world import angle_matrix
    S = Solids()

    def put(bi, R=None, org=None):
        c = int(bsp.brushes[bi]["contents"])
        if not c & mf.PLAYER_SOLID:
            return
        n, d, bev = brush_planes(bsp, bi); b = bsp.brushes[bi]
        ti = bsp.brushsides[b["firstside"]:b["firstside"] + b["numsides"]]["texinfo"][~bev]
        n, d = n[~bev].astype(float), d[~bev].astype(float) * INCH
        P = mf.polytope(n, d)
        if len(P) < 4:
            return
        if R is not None:
            n = n @ R.T; d = d + n @ (org * INCH); P = P @ R.T + org * INCH
        S.add(n, d, P.min(0), P.max(0), [made.texinfo(int(t)) for t in ti], bool(c & mf.PLAYERCLIP) and not c & mf.SOLID)
    for bi in sorted(model_brushes(bsp, 0)):
        put(bi)
    for e in ents:
        m = e.get("model", "")
        if m.startswith("*") and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models) and solids.solid_brush_entity(e):
            R, org = angle_matrix(*solids.vec3(e.get("angles", ""))), solids.vec3(e.get("origin", ""))
            for bi in sorted(model_brushes(bsp, int(m[1:]))):
                put(bi, R, org)
    return S


def terrain(bsp, made):
    """-> sorted keys of every displacement triangle's middle (2 cm), its surface"""
    from bspmount_ws.world import disp_geometry
    C, M = [], []
    for di in range(len(bsp.dispinfo)):
        g = disp_geometry(bsp, di, lambda s: None)
        if g is None:
            continue
        a, b = made.texinfo(int(bsp.faces[g[5]]["texinfo"]))[:2]
        C.append((g[0][g[3]] * INCH).mean(1))
        M.append(np.where(np.asarray(g[6], float)[g[3]].mean(1) >= 127.5, a if b is None else b, a))
    if not C:
        return None
    C, M = np.concatenate(C), np.concatenate(M).astype(np.uint8)
    k = key(np.floor(C / .02).astype(np.int64)); o = np.argsort(k, kind="stable")
    return k[o], M[o]


def key(Q):
    return Q[:, 0] * 73856093 + Q[:, 1] * 19349663 + Q[:, 2] * 83492791


def look(T, C):
    """the surface of each terrain triangle by its middle; -1: not found"""
    out = np.full(len(C), -1, int)
    if T is None:
        return out
    for o in np.array(np.meshgrid([-.004, .004], [-.004, .004], [-.004, .004])).T.reshape(-1, 3):
        k = key(np.floor((C + o) / .02).astype(np.int64)); i = np.minimum(np.searchsorted(T[0], k), len(T[0]) - 1)
        out = np.where((out < 0) & (T[0][i] == k), T[1][i], out)
    return out


def props(bsp, made, ents, solids, only=None):
    """[(surface, inverse turn, place, lo, hi)] of solid models, inches; only: these entities (moving parts)"""
    from bspmount_ws.world import angle_matrix
    out = []

    def put(model, org, ang):
        s, lo, hi, there = made.model(model)
        if lo is not None and np.isfinite(org).all():
            out.append((s, angle_matrix(*ang), np.asarray(org, float), lo - 2, hi + 2))
    if only is None:
        for p in bsp.static_props()[0]:
            if p["solid"] and all(math.isfinite(x) for x in p["origin"] + p["angles"]):
                put(p["model"], p["origin"], p["angles"])
    for e in ents if only is None else only:
        if e.get("classname", "").lower().startswith("prop_") and e.get("model", "").lower().endswith(".mdl"):
            put(e["model"], solids.vec3(e.get("origin", "")), solids.vec3(e.get("angles", "")))
    return out


class PropGrid:
    """Models by 8 m cells: the smallest box a point is in"""
    def __init__(self, L):
        self.L, self.g = L, {}
        for i, (s, R, o, lo, hi) in enumerate(L):
            c = np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]) @ R.T + o
            a, z = np.floor(c.min(0) * INCH / 8).astype(int), np.floor(c.max(0) * INCH / 8).astype(int)
            z = np.minimum(z, a + 40)
            for x in range(a[0], z[0] + 1):
                for y in range(a[1], z[1] + 1):
                    for t in range(a[2], z[2] + 1):
                        self.g.setdefault((x, y, t), []).append(i)

    def at(self, p):
        best, size = None, 1e30
        for i in self.g.get(tuple(np.floor(p / 8).astype(int)), ()):
            s, R, o, lo, hi = self.L[i]
            q = (p / INCH - o) @ R
            if (q >= lo).all() and (q <= hi).all() and np.prod(hi - lo) < size:
                best, size = s, np.prod(hi - lo)
        return best


def water(bsp, mf):
    """The map's own water, as shapes in the drawing's frame"""
    from bspmount_ws.collision import model_brushes, brush_planes
    turn = lambda A: np.stack([-A[..., 1], A[..., 0], A[..., 2]], -1)
    out = []
    for bi in sorted(model_brushes(bsp, 0)):
        if not int(bsp.brushes[bi]["contents"]) & WATER:
            continue
        n, d, bev = brush_planes(bsp, bi); n, d = n[~bev].astype(float), d[~bev].astype(float) * INCH
        P = mf.polytope(n, d)
        if len(P) < 4 or len(out) >= 4096:
            continue
        P, n = turn(P), turn(n)
        e = {"lo": [round(float(x), 3) for x in P.min(0)], "hi": [round(float(x), 3) for x in P.max(0)]}
        if not (np.abs(n).max(1) > .9999).all():
            e["p"] = [[round(float(x), 5) for x in q] + [round(float(w), 3)] for q, w in zip(n, d)][:32]
        out.append(e)
    return out


def build(fs, bsp, ents, base, maker, blocks, text):
    """-> (rsteps bytes, steps.json document, numbers). base: the path without its ending; the .rfloor must be there."""
    import mapfloor as mf, solids
    F = mf.read(base + ".rfloor"); crc, = _u("<I", open(base + ".rfloor", "rb").read()[-4:], 0)
    props_ = surfaces(fs, blocks, text)
    if not props_:
        raise ValueError("no scripts/surfaceproperties*.txt in the games' files")
    made = Made(fs, bsp, props_)
    S, T, G = shapes(bsp, made, mf, solids, ents), terrain(bsp, made), PropGrid(props(bsp, made, ents, solids))
    V = F["verts"].astype(float) - np.array(F["shift"], float); t = F["tris"].astype(np.int64); fi = t[:, 3] & 0xFFFFFF
    A = V[t[:, :3]]; mid = A.mean(1); ar = np.linalg.norm(np.cross(A[:, 1] - A[:, 0], A[:, 2] - A[:, 0]), axis=1) / 2
    N = F["faces"]["p"][:, :3].astype(float); fl = F["faces"]["fl"]; nf = len(N)
    big = np.full(nf, -1, int); o = np.argsort(ar, kind="stable"); big[fi[o]] = o      # each face's biggest triangle: its middle is on the face for sure
    face = np.zeros(nf, np.uint8); how = dict.fromkeys(("texture", "clip_from_below", "terrain", "model", "no_surfaceprop", "tool_side", "not_found"), 0)
    mixed = []
    ter = look(T, mid); land = np.zeros((nf, MOST + 1)); on = ((fl[fi] & mf.TERRAIN) > 0) & (ter >= 0)
    np.add.at(land, (fi[on], ter[on]), ar[on])
    walk = {"found": 0.0, "all": 0.0, "tool": 0.0}; fa = np.zeros(nf); np.add.at(fa, fi, ar)
    for f in range(nf):
        if big[f] < 0:
            continue
        p, n, k = mid[big[f]], N[f], "not_found"
        if fl[f] & mf.TERRAIN:
            if land[f].any():
                face[f] = land[f].argmax(); k = "terrain"
        else:
            h = S.face(p, n)
            if h is not None:
                (a, _, says, _t), clip = h
                if (clip or not says) and fl[f] & mf.WALK:   # an invisible side (clip, nodraw): what you see is under it
                    u = S.under(p)
                    if u is not None and u[2]:
                        a, says, k = u[0], True, "clip_from_below"
                    else:
                        m = G.at(p - n * .03)
                        if m is not None:
                            a, says, k = m, True, "model"
                face[f] = a
                k = k if k != "not_found" else "texture" if says else "tool_side" if h[0][3] else "no_surfaceprop"
            else:
                m = G.at(p - n * .01)
                if m is not None:
                    face[f] = m; k = "model"
        how[k] += 1
        if fl[f] & mf.WALK:
            walk["tool"] += fa[f] * (k == "tool_side"); walk["all"] += fa[f]; walk["found"] += fa[f] * (k in ("texture", "clip_from_below", "terrain", "model"))
    if how["not_found"] * 5 > nf:   # a game's map and a Workshop one may have one name: better GTA's steps than wrong ones
        raise ValueError("%d of the floor's %d faces aren't in this map: it is another map of that name" % (how["not_found"], nf))
    i = np.where(on & (ter != face[fi]))[0]
    mixed = (i.astype(np.uint32) << 8) | ter[i].astype(np.uint32)
    P = parts(base, ents, bsp, made, mf, solids)
    b = MAGIC + struct.pack("<4I", crc, nf, len(P), len(mixed)) + face.tobytes() + b"".join(struct.pack("<HBB", q, s, 0) for q, s in P) + mixed.astype("<u4").tobytes()
    b += struct.pack("<I", zlib.crc32(b) & 0xFFFFFFFF)
    for n in ALWAYS:
        if n in props_ and n not in made.names and len(made.names) <= MOST:
            made.names.append(n)
    sounds, surfs, silent, lost = {}, [], [], []
    for n in made.names:
        q, e = props_.get(n, {}), {"n": n}
        if q.get("gamematerial"):
            e["k"] = q["gamematerial"].upper()[:2]
        for to, k in (("l", "stepleft"), ("r", "stepright")):
            s = (q.get(k) or "").strip().lower()
            if s and s not in sounds:
                sounds[s] = maker.sound(s)
            if s and sounds[s]:
                e[to] = s
            elif s:
                lost.append(n); e[to] = surfs[0].get(to) if surfs else None   # its sound isn't there: default's, not silence
        if not e.get("l") and not e.get("r"):
            silent.append(n)
        s = (q.get("bulletimpact") or "").strip().lower()   # what a shot at it sounds like (the mod's bullet marks)
        if s and s not in sounds:
            sounds[s] = maker.sound(s)
        if s and sounds[s]:
            e["b"] = s
        surfs.append({k: v for k, v in e.items() if v})
    doc = {"format": "RYKERS SOUNDS", "version": 1, "sounds": {k: v for k, v in sounds.items() if v}, "scapes": {}, "surfs": surfs, "water_at": water(bsp, mf)}
    for n in ALWAYS[1:]:
        if n in made.names:
            doc[n] = made.names.index(n)
    top = np.zeros(len(made.names)); np.add.at(top, face[:nf], fa * ((fl & mf.WALK) > 0))
    st = {"faces": nf, "how": how, "walk_m2": round(walk["all"]), "walk_known": round(walk["found"] / max(walk["all"] - walk["tool"], 1e-9), 4), "walk_tool_m2": round(walk["tool"]), "parts": len(P), "mixed": len(mixed), "surfs": len(made.names),
          "most": {made.names[j]: round(float(top[j])) for j in np.argsort(-top)[:8] if top[j] > 0}, "unknown": dict(sorted(made.unknown.items())[:12]), "no_file": len(made.no_file),
          "first_no_file": sorted(made.no_file)[:6], "silent": silent, "no_sound": sorted(set(lost)), "water": len(doc["water_at"]), "bytes": len(b)}
    return b, doc, st


def parts(base, ents, bsp, made, mf, solids):
    """Moving parts: [(part, surface)], what lies on top counts"""
    from bspmount_ws.collision import model_brushes, brush_planes
    try:
        j = json.load(open(base + ".ents.json", encoding="utf-8"))
        ids = {int(e["id"]): int(e["part"]) for e in j["ents"] if 0 < int(e.get("part") or 0) < 4096}
    except (OSError, ValueError, KeyError, TypeError):
        return []
    votes = {}
    for i, e in enumerate(ents):
        p = ids.get(i)
        if not p:
            continue
        v, m = votes.setdefault(p, {}), e.get("model", "")
        if m.lower().endswith(".mdl"):
            s = made.model(m)[0]; v[s] = v.get(s, 0) + 1e-3
        elif m.startswith("*") and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models):
            for bi in sorted(model_brushes(bsp, int(m[1:]))):
                if not int(bsp.brushes[bi]["contents"]) & mf.PLAYER_SOLID:
                    continue
                n, d, bev = brush_planes(bsp, bi); b = bsp.brushes[bi]
                ti = bsp.brushsides[b["firstside"]:b["firstside"] + b["numsides"]]["texinfo"][~bev]
                for N, _, Q in ((q[0], q[1], q[2]) for q in mf.brush_faces(n[~bev].astype(float), d[~bev].astype(float) * INCH)):
                    k = int(np.argmax(n[~bev] @ N)); s, _, says, _t = made.texinfo(int(ti[k]))
                    a = .5 * float(np.linalg.norm(np.cross(Q - Q[0], np.roll(Q, -1, 0) - Q[0]).sum(0)))
                    v[s] = v.get(s, 0) + a * (100 if N[2] > .7 else 1) * (1 if says else 1e-3)
    return sorted((p, max(v, key=v.get)) for p, v in votes.items() if v)


def write(path, b):
    with open(path + ".new", "wb") as f:
        f.write(b)
    os.replace(path + ".new", path)
