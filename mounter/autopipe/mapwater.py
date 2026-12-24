"""<map>.water.json: where a map's water is, for the boats (LIVING-MAPS.md's frame: GTA axes, metres, map-local). Reads the player's BSP; names nothing by map.
{"format":"RYKERS WATER","version":1,"map":..,"bsp_sha":..,"counts":{..},"water":[{"body":0,"kind":"water"|"slime","z":top,"lo":bottom,"out":[[x,y],..]}]}
One entry per water brush: its flat top as an outline (convex, counter-clockwise) and how deep it goes. "body": brushes that touch at one height are one water.
"ent": the entity (index as in .ents.json) whose move takes it up and down. "sea": the converter left it out of the drawn map because GTA's own sea is there."""
import json, os
import numpy as np
from bspmount_ws import collision as col, parts
from bspmount_ws.nums import floats
from bspmount_ws.world import INCH, angle_matrix
SLIME, WATER = 0x10, 0x20
TOUCH = 2.0    # units: two brushes this near at the same height are one water
MOST = 4096    # brushes in a file


def hull2(P):
    """Convex outline, counter-clockwise"""
    P = sorted(set(map(tuple, np.round(P, 3))))
    if len(P) < 3:
        return []
    def half(it):
        h = []
        for p in it:
            while len(h) > 1 and (h[-1][0] - h[-2][0]) * (p[1] - h[-2][1]) - (h[-1][1] - h[-2][1]) * (p[0] - h[-2][0]) <= 1e-9:
                h.pop()
            h.append(p)
        return h[:-1]
    return half(P) + half(P[::-1])


def area(o):
    return abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(o, o[1:] + o[:1]))) / 2


def top(bsp, bi, org, R):
    """(outline, top, bottom) of one brush in Source units, or None when its top isn't level"""
    n, d, bev = col.brush_planes(bsp, bi)
    n, d = n[~bev] @ R.T, d[~bev]
    P = col.polytope(n, d + n @ org)
    if len(P) < 4:
        return None
    z = P[:, 2].max()
    o = hull2(P[P[:, 2] > z - .5][:, :2])
    return (o, float(z), float(P[:, 2].min())) if len(o) > 2 and area(o) > 256 else None   # 0.16 m2


def near(a, b):
    """Two outlines touch or overlap (their boxes first, then the axes of both)"""
    A, B = np.array(a), np.array(b)
    if (A.min(0) - TOUCH > B.max(0)).any() or (B.min(0) - TOUCH > A.max(0)).any():
        return False
    for P in (A, B):
        e = np.roll(P, -1, 0) - P; n = np.stack([e[:, 1], -e[:, 0]], 1) / np.maximum(np.hypot(*e.T), 1e-9)[:, None]
        if ((A @ n.T).min(0) - TOUCH > (B @ n.T).max(0)).any() or ((B @ n.T).min(0) - TOUCH > (A @ n.T).max(0)).any():
            return False
    return True


def seas(folder):
    """[(height, box)] in Source units of the bodies fix_*.py left out of the map (water.json beside the glb): GTA's sea is there"""
    try:
        j = json.load(open(os.path.join(folder, "water.json"), encoding="utf-8"))
    except (OSError, ValueError):
        return []
    out = []
    for b in j.get("bodies", []):
        if b.get("left_out") or b.get("decision") == "left out" or b.get("kept") is False:
            out.append((b["z_src"], b["src_x"], b["src_y"]))
    return out


def build(bsp, name, sha, folder=None):
    E = bsp.entities(); rows, tilted = [], 0
    todo = [(None, 0, np.zeros(3), np.eye(3), None)]
    for i, e in enumerate(E):
        m, c = e.get("model", ""), e.get("classname", "").lower()
        if m.startswith("*") and m[1:].isdigit() and 0 < int(m[1:]) < len(bsp.models) and not c.startswith("trigger_"):
            box = (bsp.models[int(m[1:])]["mins"], bsp.models[int(m[1:])]["maxs"])
            moves = parts.move(e, box, None) is not None or e.get("parentname", "").strip() != ""
            todo.append((i if moves else None, int(m[1:]), np.array(floats(e.get("origin"))), angle_matrix(*floats(e.get("angles"))), c))
    for ent, mi, org, R, c in todo:
        for bi in sorted(col.model_brushes(bsp, mi)):
            k = int(bsp.brushes[bi]["contents"]) & (SLIME | WATER)
            if not k and not (c or "").startswith("func_water"):
                continue
            t = top(bsp, bi, org, R)
            if t is None:
                tilted += 1; continue
            rows.append({"ent": ent, "kind": "slime" if k & SLIME else "water", "o": t[0], "z": t[1], "lo": t[2]})
    # a brush whose top lies inside or against the bottom of another one over all its outline is no surface, but it is water all the same: it stays, the reader climbs
    body = list(range(len(rows)))
    def find(a):
        while body[a] != a: body[a] = body[body[a]]; a = body[a]
        return a
    for a in range(len(rows)):
        for b in range(a):
            if abs(rows[a]["z"] - rows[b]["z"]) < 1 and rows[a]["ent"] == rows[b]["ent"] and rows[a]["kind"] == rows[b]["kind"] and find(a) != find(b) and near(rows[a]["o"], rows[b]["o"]):
                body[find(a)] = find(b)
    S = seas(folder) if folder else []
    ids, out = {}, []
    for a, r in enumerate(rows):
        o = np.array(r["o"]); g = np.stack([-o[:, 1], o[:, 0]], 1) * INCH
        w = {"body": ids.setdefault(find(a), len(ids)), "kind": r["kind"], "z": round(r["z"] * INCH, 4), "lo": round(r["lo"] * INCH, 4), "out": [[round(float(x), 3), round(float(y), 3)] for x, y in g]}
        if r["ent"] is not None: w["ent"] = r["ent"]
        if r["ent"] is None and any(abs(z - r["z"]) < 4 and o[:, 0].max() > x[0] and o[:, 0].min() < x[1] and o[:, 1].max() > y[0] and o[:, 1].min() < y[1] for z, x, y in S): w["sea"] = True
        out.append(w)
    if len(out) > MOST:   # the biggest first: a puddle nobody finds goes before a river
        out = sorted(out, key=lambda w: -area(w["out"]))[:MOST]
    tops = {}
    for w in out: tops.setdefault(w["body"], w)
    return {"format": "RYKERS WATER", "version": 1, "map": name, "bsp_sha": sha,
            "counts": {"brushes": len(out), "waters": len(tops), "heights": len({round(w["z"], 1) for w in tops.values()}), "slime": sum(w["kind"] == "slime" for w in tops.values()),
                       "moving": sum("ent" in w for w in tops.values()), "sea": sum("sea" in w for w in tops.values()), "not_level": tilted}, "water": out}
