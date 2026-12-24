"""Collision from the brushes (convex shapes = sets of planes) and displacements (triangle grids)."""
import itertools, json
import numpy as np
from hl2mount import gltf
from .bsp import CONTENTS
from .world import C, INCH, to_gl, disp_geometry

PLAYER_SOLID = CONTENTS["SOLID"] | CONTENTS["WINDOW"] | CONTENTS["GRATE"] | CONTENTS["PLAYERCLIP"] | CONTENTS["MOVEABLE"]


def model_brushes(bsp, mi):
    """Brushes of one model: walk its node tree to the leafs, collect their leaf-brush lists."""
    out = set()
    stack = [int(bsp.models[mi]["headnode"])]
    seen = set()
    while stack:
        n = stack.pop()
        if n < 0:
            leaf = bsp.leafs[-1 - n]
            f, c = int(leaf["firstleafbrush"]), int(leaf["numleafbrushes"])
            out.update(int(x) for x in bsp.leafbrushes[f:f + c])
            continue
        if n in seen:
            continue
        seen.add(n)
        stack.extend(int(x) for x in bsp.nodes[n]["children"])
    return out


def brush_planes(bsp, bi):
    b = bsp.brushes[bi]
    sides = bsp.brushsides[b["firstside"]:b["firstside"] + b["numsides"]]
    pl = bsp.planes[sides["plane"]]
    return pl["n"].astype(np.float64), pl["d"].astype(np.float64), sides["bevel"].astype(bool)


def brush_side_kinds(bsp, bi):
    """Names of the materials on the real (not bevel) sides, lower case."""
    b = bsp.brushes[bi]
    out = []
    for s in bsp.brushsides[b["firstside"]:b["firstside"] + b["numsides"]]:
        if s["bevel"] or s["texinfo"] < 0:
            continue
        ti = bsp.texinfo[s["texinfo"]]
        out.append((bsp.texname(ti["texdata"]).lower(), int(ti["flags"])))
    return out


def classify(n, bevel):
    real = n[~bevel]
    axial = np.isclose(np.abs(real).max(1), 1.0, atol=1e-5)
    if len(real) == 6 and axial.all():
        return "box"
    if len(real) == 6:
        # three pairs of opposite normals, pairs at right angles = a turned box
        dots = real @ real.T
        opp = (np.isclose(dots, -1, atol=1e-4)).sum(1)
        if (opp == 1).all():
            pairs = [real[i] for i in range(6) if i < int(np.argmin(dots[i]))]
            if len(pairs) == 3 and np.allclose(np.abs(np.array(pairs) @ np.array(pairs).T), np.eye(3), atol=1e-4):
                return "turned_box"
    return "convex"


def polytope(n, d, eps=0.01):
    """Corner points of {p : n.p <= d}. Brute force over plane triples (brushes have few planes)."""
    k = len(n)
    if k < 4:
        return np.zeros((0, 3))
    it = itertools.combinations(range(k), 3); got = []
    while True:   # in blocks: a brush of 256 planes has 2.8 million triples, gigabytes at once
        tr = np.array(list(itertools.islice(it, 100000)))
        if not len(tr):
            break
        A = n[tr]; B = d[tr]
        ok = np.abs(np.linalg.det(A)) > 1e-9
        A, B = A[ok], B[ok]
        if len(A):
            P = np.linalg.solve(A, B[..., None])[..., 0]
            got.append(P[(P @ n.T <= d + eps).all(1)])
    P = np.concatenate(got) if got else np.zeros((0, 3))
    if not len(P):
        return P
    P = np.unique(np.round(P, 3), axis=0)
    return P


def hull_faces(P, n, d, eps=0.02):
    """Triangles of the convex shape, one fan per plane, wound so the normal points out."""
    tris = []
    for i in range(len(n)):
        on = np.where(np.abs(P @ n[i] - d[i]) < eps)[0]
        if len(on) < 3:
            continue
        Q = P[on]; c = Q.mean(0)
        u = Q[0] - c
        if np.linalg.norm(u) < 1e-9:
            u = Q[1] - c
        u /= np.linalg.norm(u); v = np.cross(n[i], u)
        ang = np.arctan2((Q - c) @ v, (Q - c) @ u)
        o = on[np.argsort(ang)]
        for t in range(1, len(o) - 1):
            tris.append((o[0], o[t], o[t + 1]))
    return np.array(tris, int).reshape(-1, 3)


def contents_names(c):
    return [k for k, v in CONTENTS.items() if c & v]


def build(bsp, ents, out_json, out_glb, log, transpose=False, keep=None):
    world = model_brushes(bsp, 0)
    ent_models = {}
    for e in ents:
        m = e.get("model", "")
        if m.startswith("*") and m[1:].isdigit():
            ent_models[int(m[1:])] = e.get("classname", "?")
    ent_brushes = {}
    for mi, cls in ent_models.items():
        if 0 < mi < len(bsp.models):
            for bi in model_brushes(bsp, mi):
                ent_brushes[bi] = cls
    counts = {"brushes_in_lump": int(len(bsp.brushes)), "world_brushes": len(world),
              "brush_entity_brushes": len(ent_brushes), "by_contents": {}, "player_solid_world": 0,
              "box": 0, "turned_box": 0, "convex": 0, "planes_per_convex_avg": 0.0, "bevel_planes": 0,
              "not_reached_by_any_model": int(len(bsp.brushes)) - len(world | set(ent_brushes))}
    shapes = []
    hull_P, hull_T, hull_kind = [], [], []
    nconvex_planes = 0
    by_class_ent = {}
    for bi in range(len(bsp.brushes)):
        c = int(bsp.brushes[bi]["contents"])
        key = "+".join(k for k in contents_names(c) if k not in ("DETAIL", "TRANSLUCENT", "OPAQUE")) or "EMPTY"
        counts["by_contents"][key] = counts["by_contents"].get(key, 0) + 1
        owner = "world" if bi in world else ent_brushes.get(bi)
        if owner is None:
            continue
        if owner != "world":
            by_class_ent[owner] = by_class_ent.get(owner, 0) + 1
            continue  # entity brushes (doors, triggers, ...) are listed by class only
        if not c & PLAYER_SOLID:
            continue
        n, d, bev = brush_planes(bsp, bi)
        if keep is not None:
            why = keep.brush(polytope(n[~bev], d[~bev]))
            if why:
                counts.setdefault("dropped", {})
                counts["dropped"][why] = counts["dropped"].get(why, 0) + 1
                continue
        counts["player_solid_world"] += 1
        sk = brush_side_kinds(bsp, bi)
        sky = bool(sk) and sum(1 for nm, fl in sk if fl & 0x6 or "toolsskybox" in nm) * 2 >= len(sk)
        if sky:
            counts["sky_shell"] = counts.get("sky_shell", 0) + 1
        if sk and all(nm.startswith("tools/") for nm, fl in sk) and not sky:
            counts["tool_only_world_brushes"] = counts.get("tool_only_world_brushes", 0) + 1
        counts["bevel_planes"] += int(bev.sum())
        kind = classify(n, bev)
        counts[kind] += 1
        real_n, real_d = n[~bev], d[~bev]
        P = polytope(real_n, real_d)
        if len(P) < 4:
            counts.setdefault("no_volume", 0); counts["no_volume"] += 1
            continue
        gl_n = real_n @ C.T; gl_d = real_d * INCH
        sh = {"brush": bi, "kind": kind, "contents": contents_names(c), "sky_shell": sky}
        if kind == "box":
            lo, hi = to_gl(P.min(0)), to_gl(P.max(0))
            sh["min"] = [round(float(x), 4) for x in np.minimum(lo, hi)]
            sh["max"] = [round(float(x), 4) for x in np.maximum(lo, hi)]
        else:
            nconvex_planes += len(real_n)
            sh["planes"] = [[round(float(a), 5) for a in nn] + [round(float(dd), 4)] for nn, dd in zip(gl_n, gl_d)]
        shapes.append(sh)
        T = hull_faces(P, real_n, real_d)
        if len(T) and not sky:   # the sky shell (outer walls of the map) is left out of the picture, kept in the json
            hull_P.append(P); hull_T.append(T); hull_kind.append(kind)
    nc = counts["convex"] + counts["turned_box"]
    counts["planes_per_convex_avg"] = round(nconvex_planes / nc, 2) if nc else 0
    counts["brush_entity_brushes_by_class"] = dict(sorted(by_class_ent.items(), key=lambda kv: -kv[1]))

    disps = []
    disp_tris = 0
    for di in range(len(bsp.dispinfo)):
        if keep is not None and keep.disp(di):
            continue
        g = disp_geometry(bsp, di, log, transpose)
        if g is None:
            continue
        pos, uv, vn, tri, power, fi, alpha, base = g
        gp = to_gl(pos)
        disps.append({"disp": di, "power": power, "side": (1 << power) + 1,
                      "contents": contents_names(int(bsp.dispinfo[di]["contents"])),
                      "verts": [round(float(x), 3) for x in gp.ravel()]})
        disp_tris += len(tri)
        hull_P.append(pos); hull_T.append(tri); hull_kind.append("disp")
    counts["displacements"] = len(disps)
    counts["displacement_triangles"] = disp_tris
    counts["note"] = ("Planes: n.p <= d is inside, glTF metres (X=Source y, Y=Source z, Z=Source x). Boxes: min/max in "
                      "glTF metres. Displacement verts: row by row, (2^power+1)^2 points; triangles = the grid cells, two each.")
    with open(out_json, "w") as f:
        json.dump({"counts": counts, "shapes": shapes, "displacements": disps}, f, separators=(",", ":"))

    # one glb of the collision shapes: boxes orange, other convex blue, displacements green
    b = gltf.Builder(); j = b.j
    colours = {"box": [0.95, 0.55, 0.15, 1], "turned_box": [0.9, 0.8, 0.2, 1], "convex": [0.25, 0.5, 0.95, 1],
               "disp": [0.3, 0.8, 0.35, 1]}
    hull_tris = 0
    for kind, col in colours.items():
        sel = [i for i, k in enumerate(hull_kind) if k == kind]
        if not sel:
            continue
        j["materials"].append({"name": "collision_" + kind, "pbrMetallicRoughness": {"baseColorFactor": col,
                               "metallicFactor": 0, "roughnessFactor": 1}})
        prims = []
        group, nv = [], 0
        for i in sel + [None]:
            if i is None or (nv + len(hull_P[i]) > 65535 and group):
                if group:
                    P = np.concatenate([hull_P[g] for g in group])
                    offs = np.cumsum([0] + [len(hull_P[g]) for g in group])[:-1]
                    T = np.concatenate([hull_T[g] + o for g, o in zip(group, offs)])
                    prims.append({"attributes": {"POSITION": b.accessor(to_gl(P).astype(np.float32), "VEC3", 34962, minmax=True)},
                                  "indices": b.accessor(T.astype(np.uint16).ravel(), "SCALAR", 34963),
                                  "material": len(j["materials"]) - 1})
                    hull_tris += len(T)
                group, nv = [], 0
                if i is None:
                    break
            group.append(i); nv += len(hull_P[i])
        j["meshes"].append({"name": "collision_" + kind, "primitives": prims})
        j["nodes"].append({"name": "collision_" + kind, "mesh": len(j["meshes"]) - 1})
        j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
    counts["collision_glb_triangles"] = hull_tris
    counts["collision_glb_bytes"] = b.write(out_glb)
    return counts
