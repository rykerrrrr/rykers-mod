"""Repairs what one looks through in a map that is converted already, in one go: seconds, no new conversion.
  - the fade panels (bspmount_ws/panels.py) go
  - brush entities and props that their keys make see-through, coloured or unseen (bspmount_ws/render.py) get materials of their own, or go
  python -I panelfix.py <map.glb> <map.bsp> [<new.glb>]              the new file goes beside the old one (<name>s.glb) with its .lights.txt
  python -I panelfix.py --list <maps.txt> <automount.json> <folder> [map,map] [--root <mount\\out>]    every listed map that needs it, into <folder>/<same path>; prints
                                                                     the lines maps.txt would get. Nothing that is there already is changed
<map.bsp> may be "<addon.gma or .bin, or x_dir.vpk> :: maps/x.bsp", as automount.json writes it.
Only the triangle lists and the list of materials change: a triangle is found by its three corners and its material; what goes leaves its list, what gets a look
of its own moves to the end of it, as a draw of its own over the same corners. Every other byte of the geometry, every part number and picture stays where it is,
so grass.py can still take its grass away again."""
import json, os, re, shutil, struct, sys, time
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import glbparts
from bspmount_ws import nosky, panels, parts, render, world
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import mapped
from bspmount_ws.nums import floats
from bspmount_ws.props import ENTITY_PROP_CLASSES, placement

NEAR = 2e-3   # m: how far a corner may be off
COMP = {5121: "u1", 5123: "<u2", 5125: "<u4"}


def bsp_bytes(src):
    if "::" not in src:
        return mapped(src)
    f, n = [x.strip() for x in src.split("::", 1)]
    if f.lower().endswith(".vpk"):
        from hl2mount.vpk import VPK
        return VPK(f).read(n)
    import gma
    return gma.read_files(f, {n.lower()})[n.lower()]


def triangles(bsp, E, which):
    """-> [(material in small letters, corners in the glb's space (3, 3), entity)] of these brush entities, as world.build draws them"""
    out = []
    for i in which:
        e = E[i]; mi = int(e["model"][1:]) if e["model"][1:].isdigit() else 0
        if not 0 < mi < len(bsp.models) or e.get("rendermode", "0").strip() == "10":   # as world.build
            continue
        org, ang, m = np.array(floats(e.get("origin"))), floats(e.get("angles"))[:3], bsp.models[mi]
        rot = world.angle_matrix(*ang) if any(ang) else None
        for fi in range(m["firstface"], m["firstface"] + m["numfaces"]):
            ti = bsp.texinfo[bsp.faces[fi]["texinfo"]]; nm = bsp.texname(ti["texdata"]).lower()
            if bsp.faces[fi]["texinfo"] < 0 or ti["flags"] & world.SKIP_FLAGS or (nm.startswith("tools/") and nm != "tools/toolsblack"):
                continue
            g = world.face_geometry(bsp, fi, org, rot)
            if g is not None:
                P = world.to_gl(g[0]); out += [(nm, P[t], i) for t in g[3]]
    return out


def wanted(bsp, E):
    """-> triangles of the panels, {panel: window}, [(panel, window, why it is kept)]"""
    drop, keep = panels.find(E); return triangles(bsp, E, drop), drop, keep


def _matrix(n):
    if "matrix" in n:
        return np.array(n["matrix"], float).reshape(4, 4).T
    x, y, z, w = n.get("rotation", (0, 0, 0, 1)); s = np.array(n.get("scale", (1, 1, 1)), float); M = np.eye(4)
    M[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * s
    M[:3, 3] = n.get("translation", (0, 0, 0)); return M


def _find(T, W):
    """T (n, 3, 3), W [(3, 3)]: for each W the rows of T with the same three corners, in any order"""
    c = T.mean(1); o = np.argsort(c[:, 0]); x = c[o, 0]; out = []
    for w in W:
        m = w.mean(0); k = o[np.searchsorted(x, m[0] - NEAR):np.searchsorted(x, m[0] + NEAR, "right")]; k = k[(np.abs(c[k] - m) < NEAR).all(1)]
        d = np.abs(T[k][:, :, None] - w[None, None]).max(3) < NEAR if len(k) else np.zeros((0, 3, 3), bool); out.append(np.sort(k[d.any(1).all(1) & d.any(2).all(1)]))
    return out


def _big(t):
    return bool(np.linalg.norm(np.cross(t[1] - t[0], t[2] - t[0])) > 1e-6)


class Glb:
    """The JSON of a file, its scene laid out, and the lists that change."""

    def __init__(s, f, j, at):
        s.f, s.j, s.at, s.A, s.V, s.N = f, j, at, j["accessors"], j["bufferViews"], j["nodes"]
        s.draws, s.uses, s.total, s.mats, s.meshes = [], {}, 0, {}, {}   # draws: (part id or 0, node, primitive, where the node stands)
        s.things, todo = [], [(n, np.eye(4), 0, None) for n in j["scenes"][j.get("scene", 0)]["nodes"]]   # things: (part id, node, its parent)
        while todo:
            n, M, pt, up = todo.pop(); nd = s.N[n]; M = M @ _matrix(nd); k = glbparts.PART.match(nd.get("name", "")); pt = int(k.group(1)) if k and up is None else pt
            todo += [(c, M, pt, n) for c in nd.get("children", ())]
            if "translation" in nd and nd.get("children"): s.things.append((pt, n, up))
            for p in j["meshes"][nd["mesh"]]["primitives"] if "mesh" in nd else ():
                if "indices" in p: s.uses.setdefault(p["indices"], []).append((n, id(p))); s.total += s.A[p["indices"]]["count"] // 3; s.draws.append((pt, n, p, M))

    def read(s, i, comp, n):
        a = s.A[i]; v = s.V[a["bufferView"]]; w = np.dtype(comp).itemsize * n
        if "sparse" in a or v.get("byteStride", w) != w: raise ValueError("accessor %d isn't plain" % i)
        s.f.seek(s.at + v.get("byteOffset", 0) + a.get("byteOffset", 0)); return np.frombuffer(s.f.read(a["count"] * w), comp).reshape(a["count"], n)

    def material(s, p):
        return s.j["materials"][p["material"]] if "material" in p else {}

    def look(s, mi, lk):
        """the material again, with this look"""
        if (mi, lk) not in s.mats: s.j["materials"].append(render.apply(json.loads(json.dumps(s.j["materials"][mi])), lk)); s.mats[mi, lk] = len(s.j["materials"]) - 1
        return s.mats[mi, lk]

    def draw(s, p, first, I, lk):
        """a draw of its own for the triangles I (numbers into p's corners), which will stand from byte `first` of p's list on -> it, the numbers to write there"""
        lo, hi = int(I.min()), int(I.max()); o = s.A[p["indices"]]; q = {**p, "attributes": {}, "material": s.look(p["material"], lk)}
        for k, a in p["attributes"].items():
            if k == "TEXCOORD_1" and "occlusionTexture" not in s.j["materials"][q["material"]]: continue
            a = dict(s.A[a]); w = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}[a["componentType"]] * {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
            if "sparse" in a or s.V[a["bufferView"]].get("byteStride", w) != w: raise ValueError("corners aren't plain")
            a["byteOffset"] = a.get("byteOffset", 0) + lo * w; a["count"] = hi - lo + 1
            if k == "POSITION": s.A.append(a); P = s.read(len(s.A) - 1, "<f4", 3); a["min"], a["max"] = P.min(0).tolist(), P.max(0).tolist()
            else: a.pop("min", None); a.pop("max", None); s.A.append(a)
            q["attributes"][k] = len(s.A) - 1
        J = I - I.dtype.type(lo); s.A.append({**{k: v for k, v in o.items() if k not in ("min", "max")}, "byteOffset": o.get("byteOffset", 0) + first, "count": J.size}); q["indices"] = len(s.A) - 1
        return q, J


def fix(src, bsp, dst, E=None):
    """-> a report. dst is written only when something changes, and only when every triangle of every panel was found."""
    t0 = time.perf_counter(); E = bsp.entities() if E is None else E; want, drop, keep = wanted(bsp, E); j, at = glbparts.head(src); X = j.get("extras") or {}
    r = {"windows": sum(e.get("classname", "").lower() == "func_areaportalwindow" for e in E), "panels": len(drop), "kept": [k[2] for k in keep], "removed": 0, "see_through": 0, "written": False}
    if X.get("rykers_panels"): want = []
    seen = {} if X.get("rykers_render") else {i: l for i, l in render.looks(E).items() if i not in drop and E[i].get("rendermode", "0").strip() != "10"}
    if (X.get("rykers_panels") or not want) and X.get("rykers_render"): return dict(r, note="done before")
    if not want and not seen: return dict(r, note="done before" if X.get("rykers_panels") else "nothing to do")
    pid = parts.assign(E); np_ = len(want); want = want + triangles(bsp, E, [i for i in seen if E[i]["model"].startswith("*")]); by = {}
    for k, (nm, _, _) in enumerate(want): by.setdefault(nm, []).append(k)
    r.update(looks=len(seen), look_triangles=0, gone_triangles=0, props_with_a_look=0, props_gone=0, alpha_is_mask=[])
    with open(src, "rb") as f:
        G = Glb(f, j, at + 8); hit = [0] * len(want); go, move, tris = {}, {}, {}; some = []
        if want: lo, hi = np.min([w[1].min(0) for w in want], 0) - .01, np.max([w[1].max(0) for w in want], 0) + .01
        for d in G.draws:
            ks = by.get(G.material(d[2]).get("name", "").lower())
            if not ks: continue
            p, M = d[2], d[3]; P = G.read(p["attributes"]["POSITION"], "<f4", 3) @ M[:3, :3].T + M[:3, 3]; I = G.read(p["indices"], COMP[G.A[p["indices"]]["componentType"]], 1).reshape(-1, 3)
            T = P[I]; c = np.where(((T > lo) & (T < hi)).all((1, 2)))[0]
            if len(c): some.append((d, I, c, T[c], np.ones(len(c), bool)))
        for own in (True, False):   # first where it belongs (its part, or the still map), then anywhere
            for d, I, c, T, free in some:
                ks = [k for k in by[G.material(d[2]).get("name", "").lower()] if not hit[k] and (not own or d[0] == pid.get(want[k][2], 0))]
                for k, s in zip(ks, _find(T, [want[k][1] for k in ks])):
                    s = s[free[s]]; a = d[2]["indices"]
                    if not len(s): continue
                    hit[k] = 1; free[s[0]] = False; t = int(c[s[0]])
                    if k < np_ and G.material(d[2]).get("alphaMode", "OPAQUE") != "OPAQUE": r["see_through"] += 1; continue   # real glass stays, as in the converter
                    lk = "gone" if k < np_ else seen[want[k][2]]
                    if lk != "gone" and (G.material(d[2]).get("extras") or {}).get("rykers_look", {}).get("kind") == "water": continue
                    tris[a] = I
                    if lk == "gone": go.setdefault(a, set()).add(t); r["removed" if k < np_ else "gone_triangles"] += 1
                    else: move.setdefault(a, {}).setdefault(want[k][2], []).append(t); r["look_triangles"] += 1
        miss = [k for k in range(np_) if not hit[k] and _big(want[k][1])]
        if miss:   # in a sealed room that the converter left out?
            K = nosky.Keep(bsp, E, lambda s: None)
            gone = {i for i in {want[k][2] for k in miss} if K.entmodel(int(E[i]["model"][1:]), np.array(floats(E[i].get("origin"))))}
            miss = [k for k in miss if want[k][2] not in gone]; r["left_out_before"] = len(gone)
        if miss and not any(hit[:np_]) and right_map(G, bsp, E, {*drop, *seen}): r["made_without_panels"] = True; miss = []   # a converter that knows panels.py made it
        r.update(triangles_before=G.total, triangles_after=G.total - r["removed"] - r["gone_triangles"], not_found=len(miss), panels_not_found=len({want[k][2] for k in miss}),
                 looks_not_found=sum(not hit[k] and _big(want[k][1]) for k in range(np_, len(want))))   # added light, water and sealed rooms the converter left out
        twice = any(len(G.uses[a]) > 1 for a in {*go, *move})
        if miss or twice:
            raise ValueError("%d of %d panel triangles are not in this glb%s: no new file" % (len(miss), np_, ", and a triangle list is used twice" if twice and miss else ", but a triangle list is used twice" if twice else ""))
        things(G, E, seen, pid, r)
        if not go and not move and not r["props_with_a_look"] and not r["props_gone"]: return dict(r, note="nothing to change")
        empty, write, new = set(), [], {}
        where = {d[2]["indices"]: d for d in G.draws}
        for a in {**go, **move}:
            p, I, own = where[a][2], tris[a], sorted((e, sorted(t)) for e, t in move.get(a, {}).items()); out = set(go.get(a, ())) | {t for _, l in own for t in l}
            K = np.delete(I, sorted(out), 0); o = G.A[a]; b = K.tobytes(); more = []
            for e, l in own:
                q, J = G.draw(p, len(b), I[l], seen[e]); more.append(q); b += J.tobytes()
                m = G.material(p)
                if m.get("alphaMode", "OPAQUE") == "OPAQUE" and G.material(q).get("alphaMode") == "BLEND" and _has_alpha(G, m): r["alpha_is_mask"].append(m.get("name"))
            if len(K) or own: write.append((G.V[o["bufferView"]].get("byteOffset", 0) + o.get("byteOffset", 0), b + b"\0" * (I.nbytes - len(b))))   # the room it had stays, empty
            if len(K):
                o["count"] = K.size
                for k, w in (("min", K.min()), ("max", K.max())):
                    if k in o: o[k] = [int(w)]
            else: empty.add(a)   # its numbers stay whole: the loose draw still names them
            if more: new[a] = more
    r["draws_gone"] = len(empty); r["draws_new"] = sum(map(len, new.values())); r["alpha_is_mask"] = sorted(set(r["alpha_is_mask"]))
    for mi, m in enumerate(j["meshes"]) if empty or new else ():   # a draw with nothing in it isn't allowed: it leaves its mesh, or the mesh leaves its node; the lists keep their numbers
        q = [x for p in m["primitives"] for x in ([] if p.get("indices") in empty else [p]) + new.get(p.get("indices"), [])]
        if q == m["primitives"]: continue
        if q: m["primitives"] = q
        else:
            for nd in j["nodes"]:
                if nd.get("mesh") == mi: del nd["mesh"]
    X = j.setdefault("extras", {}); X.setdefault("rykers_panels", {"version": 1, "panels": len(drop), "triangles": r["removed"]})
    X.setdefault("rykers_render", {"version": 1, "looks": len(seen)})
    js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4); tmp = dst + ".tmp"
    with open(src, "rb") as f, open(tmp, "wb") as o:
        f.seek(0, 2); rest = f.tell() - at; f.seek(at)
        o.write(struct.pack("<4sII", b"glTF", 2, 20 + len(js) + rest) + struct.pack("<I4s", len(js), b"JSON") + js); body = o.tell() + 8
        shutil.copyfileobj(f, o, 1 << 22)
        for off, b in write: o.seek(body + off); o.write(b)
    os.replace(tmp, dst); r["written"] = True
    if os.path.isfile(src[:-4] + ".lights.txt"):
        shutil.copyfile(src[:-4] + ".lights.txt", dst[:-4] + ".lights.txt")
    return dict(r, s=round(time.perf_counter() - t0, 1))


def right_map(G, bsp, E, no):
    """Is this glb made from this map? Up to 40 of its other brush entities say so"""
    T, by = triangles(bsp, E, [i for i, e in enumerate(E) if i not in no and str(e.get("model", "")).startswith("*")][:40]), {}
    for nm, t, _ in T:
        if _big(t): by.setdefault(nm, []).append(t)
    n = got = 0
    for nm, W in by.items():
        P = [G.read(d[2]["attributes"]["POSITION"], "<f4", 3) @ d[3][:3, :3].T + d[3][:3, 3] for d in G.draws if G.material(d[2]).get("name", "").lower() == nm]
        I = [G.read(d[2]["indices"], COMP[G.A[d[2]["indices"]]["componentType"]], 1).reshape(-1, 3) for d in G.draws if G.material(d[2]).get("name", "").lower() == nm]
        if P: n += len(W); got += sum(len(h) > 0 for h in _find(np.concatenate([p[i] for p, i in zip(P, I)]), W))
    return got >= 4 and got * 2 >= n


def _has_alpha(G, m):
    t = (m.get("pbrMetallicRoughness") or {}).get("baseColorTexture")
    if not t: return False
    v = G.V[G.j["images"][G.j["textures"][t["index"]]["source"]]["bufferView"]]; G.f.seek(G.at + v.get("byteOffset", 0)); return G.f.read(26)[25:] in (b"\4", b"\6")


def things(G, E, seen, pid, r):
    """The props: a mesh of its own over the same corners, or its node leaves the scene. A part's other skins, which wait outside the scene, follow it"""
    at, twins, model = {}, {}, lambda e: str(e.get("model", "")).lower().replace("\\", "/"); left = ((G.j.get("extras") or {}).get("rykers_parts") or {}).get("variants") or {}
    for t in G.things: at.setdefault(G.N[t[1]].get("name", "").lower(), []).append(t)
    spot = lambda e: (model(e), tuple(np.round(placement(floats(e.get("origin")), floats(e.get("angles"))[:3])[0], 3)))
    want = {spot(E[i]) for i in seen if not model(E[i]).startswith("*")}
    for i, e in enumerate(E):   # in the order the converter lays them down
        if want and (i in seen or e.get("classname") in ENTITY_PROP_CLASSES and e.get("rendermode", "0").strip() != "10") and model(e).endswith(".mdl") and spot(e) in want: twins.setdefault(spot(e), []).append(i)

    def dress(c, lk):
        old = G.N[c]["mesh"]
        if (old, lk) not in G.meshes:
            m = json.loads(json.dumps(G.j["meshes"][old]))
            for p in m["primitives"]:
                if "material" not in p: continue
                o = p["material"]; p["material"] = G.look(o, lk)
                if G.j["materials"][o].get("alphaMode", "OPAQUE") == "OPAQUE" and G.j["materials"][p["material"]].get("alphaMode") == "BLEND" and _has_alpha(G, G.j["materials"][o]): r["alpha_is_mask"].append(G.j["materials"][o].get("name"))
            G.j["meshes"].append(m); G.meshes[old, lk] = len(G.j["meshes"]) - 1
        G.N[c]["mesh"] = G.meshes[old, lk]
    for i, lk in seen.items():
        e = E[i]
        if e["model"].startswith("*"): continue
        P, Q = placement(floats(e.get("origin")), floats(e.get("angles"))[:3])
        here = [t for t in at.get(model(e).split("/")[-1][:-4], ()) if np.abs(np.array(G.N[t[1]]["translation"]) - P).max() <= NEAR and abs(np.dot(G.N[t[1]].get("rotation", (0, 0, 0, 1)), Q)) >= 1 - 1e-5]
        mine = [t for t in here if t[0] and t[0] == pid.get(i)]
        if not mine:   # in the still map: which of several in one place is told by their order, what isn't an entity first
            mine = sorted((t for t in here if not t[0]), key=lambda t: t[1]); own = {t[0] for t in here if t[0]}
            q = [k for k in twins[spot(e)] if pid.get(k) not in own and np.abs(np.dot(placement((0, 0, 0), floats(E[k].get("angles"))[:3])[1], Q)) >= 1 - 1e-5]
            if len(mine) >= len(q): mine = mine[len(mine) - len(q):][q.index(i):][:1]
            elif len({seen.get(k) for k in q}) > 1: mine = []
        for _, k, up in mine:
            if lk == "gone":
                kids = G.N[up]["children"] if up is not None else G.j["scenes"][G.j.get("scene", 0)]["nodes"]
                if k in kids: kids.remove(k)
                if up is not None and not kids: del G.N[up]["children"]
                continue
            for c in G.N[k]["children"]:
                if "mesh" in G.N[c]: dress(c, lk)
        if any(t[0] for t in mine) and str(pid[i]) in left:
            todo = list(left[str(pid[i])].values()) if lk != "gone" else []
            if lk == "gone": del left[str(pid[i])]
            while todo:
                c = todo.pop(); todo += G.N[c].get("children", ())
                if "mesh" in G.N[c]: dress(c, lk)
        r["props_gone" if lk == "gone" else "props_with_a_look"] += bool(mine)
        if not mine: r["props_not_found"] = r.get("props_not_found", 0) + 1


def new_name(glb):
    return re.sub(r"(_v\d+)w$", r"\1", glb[:-4]) + "s.glb"   # "w": the panels alone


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


def listed(maps_txt, state, root, folder, only=()):
    lines = open(maps_txt, encoding="ascii").read().split("\n"); by = {m["outputs"]["glb"]: m for m in state["maps"].values() if (m.get("outputs") or {}).get("glb")}; bad = 0
    for l in lines:
        f = l.split("|"); nm = f[0][4:]
        if not l.startswith("map ") or len(f) != 11 or (only and nm not in only): continue
        if not _safe_name(nm) or not _safe_rel(f[2], ".glb"):
            bad += 1; print(json.dumps({"map": nm[:64], "failed": "bad path or name", "written": False}), flush=True); continue
        rec = by.get(f[2]) or next((m for m in state["maps"].values() if m["name"] == nm and f[2].startswith("auto/" + m["src"] + "/")), None)
        if not rec or not rec.get("source"):
            print(json.dumps({"map": nm, "note": "no record of its BSP"})); continue
        t = time.perf_counter(); g = f[2]
        src, dst = os.path.join(root, *g.split("/")), os.path.join(folder, *new_name(g).split("/"))
        if not _inside(root, src) or not _inside(folder, dst):
            bad += 1; print(json.dumps({"map": nm, "failed": "path leaves the mesh folder", "written": False}), flush=True); continue
        try:
            b = BSP(bsp_bytes(rec["source"]), nm).load()
            os.makedirs(os.path.dirname(dst), exist_ok=True); r = fix(src, b, dst)
            if not r["written"] and not os.listdir(os.path.dirname(dst)): os.removedirs(os.path.dirname(dst))
        except (OSError, ValueError, KeyError) as e:
            bad += 1; r = {"failed": str(e)[:300], "written": False}
        print(json.dumps(dict(r, map=nm, whole_s=round(time.perf_counter() - t, 1))), flush=True)
        if r["written"]: print("LINE " + "|".join(f[:2] + [new_name(g)] + f[3:]), flush=True)
    return bad


if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "--list":
        root = os.path.dirname(os.path.abspath(a[2]))
        if "--root" in a: i = a.index("--root"); root = a[i + 1]; del a[i:i + 2]
        sys.exit(1 if listed(a[1], json.load(open(a[2], encoding="utf-8")), root, os.path.abspath(a[3]), set(filter(None, a[4].split(","))) if len(a) > 4 else ()) else 0)
    if len(a) < 2:
        sys.exit(__doc__)
    print(json.dumps(fix(a[0], BSP(bsp_bytes(a[1]), "map").load(), a[2] if len(a) > 2 else new_name(a[0]))))
