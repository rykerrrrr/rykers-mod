"""<map>.ents.json (LIVING-MAPS.md section 1): the map's own entities in the drawn map's frame (GTA axes, metres), with their connections,
trigger shapes, how each part moves and which light line is theirs. Reads the player's BSP; names nothing by map or story."""
import json, os
import numpy as np
from bspmount_ws import collision as col, parts
from bspmount_ws.nums import floats
from bspmount_ws.world import INCH, angle_matrix
from hl2mount.convert import mat_to_quat

T = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]], float)
SKIP = {"infodecal", "info_decal", "env_cubemap", "func_occluder", "func_viscluster", "func_lod", "prop_detail", "prop_detail_sprite", "keyframe_rope", "move_rope",
        "info_overlay", "info_overlay_accessor", "info_lighting", "func_detail_blocker"}
SKIP_PRE = ("info_node", "func_areaportal")
EDITOR = {"hammerid", "classname", "targetname", "parentname", "origin", "angles", "spawnflags", "skin", "_more", "_minlight", "disableshadows", "disablereceiveshadows",
          "disableselfshadowing", "disableshadowdepth", "disablevertexlighting", "disableflashlight", "vrad_brush_cast_shadows", "drawinfastreflection",
          "mindxlevel", "maxdxlevel", "lightingorigin", "lightmapscale", "id"}
VOLUME = ("trigger_", "func_soundscape", "func_ladder", "func_dustmotes", "func_dustcloud", "func_smokevolume", "fog_volume", "func_vehicleclip")
MOST = 16 << 20


def xyz(p, n=4):
    return parts.r(np.array(parts.gta(p)) * INCH, n)


def shape(bsp, bi, org, R):
    """One brush as a convex shape in the map's frame: inside = n.p <= d for every plane; None when it has no volume"""
    n, d, bev = col.brush_planes(bsp, bi)
    n, d = n[~bev] @ R.T, d[~bev]
    d = d + n @ org
    P = col.polytope(n, d)
    if len(P) < 4:
        return None
    G = np.stack([-P[:, 1], P[:, 0], P[:, 2]], 1) * INCH
    return {"lo": parts.r(G.min(0), 3), "hi": parts.r(G.max(0), 3), "planes": [parts.r(parts.gta(a), 5) + [round(float(b) * INCH, 4)] for a, b in zip(n, d)]}


def shapes(bsp, mi, org, R):
    return [s for s in (shape(bsp, bi, org, R) for bi in sorted(col.model_brushes(bsp, mi))) if s]


def build(bsp, name, sha, drawn=None, light_lines=None, scan=None, pieces=None):
    """drawn: part ids in the glb that hold a mesh (None: an old glb without part nodes, so no entity gets a part and nothing invisible
    can part from what is drawn); light_lines: {entity index: light line}; scan: breaks.Scan, pieces: where the glb has the pieces (breaks.have)"""
    E = bsp.entities()
    pid = parts.assign(E) if drawn is not None else {}
    pid = {i: p for i, p in pid.items() if p in drawn or not parts.late(E[i])}   # a glb made before these were parts: it can't hide them
    first = {}
    for i, e in enumerate(E):
        n = e.get("targetname", "").lower()
        if n and e.get("classname", "").lower() in ("path_track", "path_corner"):
            first.setdefault(n, i)
    ents, lm, notes = [], {}, {}
    for i, e in enumerate(E):
        c = e.get("classname", "").lower()
        if not c or c in SKIP or c.startswith(SKIP_PRE):
            continue
        org, ang = np.array(floats(e.get("origin"))), floats(e.get("angles"))
        R = angle_matrix(*ang)
        nm = e.get("targetname", "").strip().lower() or None
        o = {"id": i, "class": c, "name": nm, "parent": e.get("parentname", "").split(",")[0].strip().lower() or None,
             "pos": xyz(org), "rot": parts.r(mat_to_quat(T @ R @ T.T), 6), "heading": round(ang[1] % 360, 2), "flags": parts.flags(e)}
        m = e.get("model", "")
        mi = int(m[1:]) if m.startswith("*") and m[1:].isdigit() else 0
        box = (bsp.models[mi]["mins"], bsp.models[mi]["maxs"]) if 0 < mi < len(bsp.models) else None
        if i in pid:
            o["part"] = pid[i]
            if pid[i] not in drawn:
                o["drawn"] = False
        if parts.num(e, "skin"):
            o["skin"] = int(max(-1, min(255, parts.num(e, "skin"))))
        mv = parts.move(e, box, first.get(e.get("target", "").strip().lower())) if box is not None or c == "prop_door_rotating" else None
        if mv:
            o["move"] = mv
        if box is not None and c.startswith(VOLUME):
            o["vol"] = shapes(bsp, mi, org, R)
        elif box is not None and "part" not in o and mv is None:   # its box, so it can still be found and shown or hidden by name
            notes["brush entities baked in the map"] = notes.get("brush entities baked in the map", 0) + 1
        if scan and i in scan.ents:
            o.update(scan.ents[i])
        if light_lines and i in light_lines:
            o["light"] = light_lines[i]
        for k in ("_later", "_of", "_beat"):   # things.py
            if k in e:
                o[k[1:]] = e[k]
        if "beat" in o and "dir" in o["beat"]:
            o["beat"] = dict(o["beat"], dir=parts.r(T @ R @ np.array(o["beat"]["dir"]), 5))
        o["kv"] = {k: v for k, v in e.items() if k not in EDITOR and not k.startswith("_") and not parts.is_output(k, v)}
        for k, v in e.get("_more", []):
            if not parts.is_output(k, v) and k not in EDITOR:
                o["kv"].setdefault(k, v)
        out = parts.outputs(e)
        if out:
            o["out"] = out
        if c == "info_landmark" and nm:
            lm.setdefault(nm, o["pos"])
        ents.append(o)
    # ladders: the map compiler melts func_ladder into the world's brushes and drops the entity; each brush comes back as one, ids after the last real one
    lad = [bi for bi in col.model_brushes(bsp, 0) if int(bsp.brushes[bi]["contents"]) & 0x20000000]
    for k, bi in enumerate(sorted(lad)[:512]):
        v = shape(bsp, bi, np.zeros(3), np.eye(3))
        if v:
            c = [(a + b) / 2 for a, b in zip(v["lo"], v["hi"])]
            ents.append({"id": len(E) + k, "class": "func_ladder", "name": None, "parent": None, "pos": parts.r(c), "rot": [0, 0, 0, 1], "heading": 0, "flags": 0, "vol": [v], "kv": {}})
    if lad:
        notes["ladder brushes"] = len(lad)
    return {"format": "RYKERS ENTS", "version": 1, "map": name, "bsp_sha": sha,
            "counts": {"entities": len(ents), "parts": sum("part" in o for o in ents), "outputs": sum(len(o.get("out", ())) for o in ents), **({"notes": notes} if notes else {})},
            "landmarks": lm, **({"breaks": scan.table(pieces or {})} if scan and scan.kinds else {}), "ents": ents}


def write(path, doc, most=MOST):
    """A finished file or none: written beside, then swapped in."""
    b = json.dumps(doc, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode("utf-8")
    if len(b) > most:
        raise ValueError("%s would be %.1f MB, the most is %d" % (os.path.basename(path), len(b) / 1e6, most >> 20))
    with open(path + ".tmp", "wb") as f:
        f.write(b)
    os.replace(path + ".tmp", path)
    return len(b)
