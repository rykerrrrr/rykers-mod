"""Static props (game lump 'sprp') and prop entities -> props.json, plus one .glb per distinct model via hl2mount."""
from .nums import floats
import json, os, re, time
import numpy as np
from hl2mount.convert import Converter, mat_to_quat
from .world import C, INCH, angle_matrix
import inspect

# map-derived files may only go into the mounter's mountmaps\out (hl2mount itself only allows its own out folder)
MOUNTMAPS_OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "out")


def inside(path, root):
    # realpath leaves its \\?\ in front of a path that isn't there yet when another thread makes the folder above it meanwhile
    path, root = [os.path.normcase(p[4:] if p.startswith("\\\\?\\") and p[5:6] == ":" else p) for p in map(os.path.realpath, (path, root))]
    return path == root or path.startswith(root.rstrip("\\/") + os.sep)

ENTITY_PROP_CLASSES = ("prop_physics", "prop_physics_multiplayer", "prop_physics_override", "prop_dynamic",
                       "prop_dynamic_override", "prop_door_rotating", "prop_ragdoll", "prop_detail")


def placement(origin, angles):
    R = angle_matrix(*angles)
    Rg = C @ R @ C.T
    return ([round(float(x), 4) for x in (C @ np.asarray(origin, float)) * INCH],
            [round(float(x), 6) for x in mat_to_quat(Rg)])


def gather(bsp, ents):
    sprops, info, glumps = bsp.static_props()
    out = []
    for p in sprops:
        t, q = placement(p["origin"], p["angles"])
        out.append({"kind": "static", "model": p["model"].lower().replace("\\", "/"), "origin_src": p["origin"],
                    "angles_src": p["angles"], "skin": p["skin"], "solid": p["solid"],
                    "gltf_translation": t, "gltf_rotation_xyzw": q})
    for e in ents:
        cls = e.get("classname", "")
        if cls in ENTITY_PROP_CLASSES and e.get("model", "").lower().endswith(".mdl"):
            org = floats(e.get("origin"))
            ang = floats(e.get("angles"))
            t, q = placement(org, ang)
            out.append({"kind": cls, "model": e["model"].lower().replace("\\", "/"), "origin_src": org,
                        "angles_src": ang, "skin": int(floats(e.get("skin"), 1)[0]), "gltf_translation": t,
                        "gltf_rotation_xyzw": q})
    return out, info, glumps


def convert_models(props, fs, out_dir, log, cap=60):
    """Most used models first (static props before entity props), at most cap of them."""
    count = {}
    for p in props:
        k = (0 if p["kind"] == "static" else 1, p["model"])
        count[k] = count.get(k, 0) + 1
    models = []
    for (pri, m), n in sorted(count.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1])):
        if m not in models:
            models.append(m)
    keep, dropped = models[:cap], models[cap:]
    conv = Converter.__new__(Converter)   # hl2mount's converter, but searching our map's file list
    conv.lines, conv._tex_cache, conv.fs = [], {}, fs
    results = {}
    t0 = time.perf_counter()
    for m in keep:
        safe = re.sub(r"[^a-z0-9_]+", "_", m[:-4] if m.endswith(".mdl") else m).strip("_")
        d = os.path.join(out_dir, safe)
        conv.lines = []
        try:
            import contextlib, io
            if not inside(d, MOUNTMAPS_OUT):
                raise ValueError("refusing to write outside %s" % MOUNTMAPS_OUT)
            kw = {"out_anywhere": True} if "out_anywhere" in inspect.signature(conv.convert).parameters else {}
            with contextlib.redirect_stdout(io.StringIO()):
                r = conv.convert(m, d, 0, "0", **kw)
            results[m] = {"glb": os.path.relpath(r["glb"], os.path.dirname(out_dir)), "ok": r["ok"],
                          "triangles": r.get("triangles"), "size_m": r.get("size_m"),
                          "validator_problems": r.get("problems") or []}
        except Exception as e:
            results[m] = {"glb": None, "ok": False, "error": "%s: %s" % (type(e).__name__, e)}
            log("  prop %s failed: %s" % (m, e))
    n_ok = sum(1 for r in results.values() if r["ok"])
    n_warn = sum(1 for r in results.values() if not r["ok"] and r.get("glb"))
    log("  props: %d distinct models, converted %d clean + %d with a validator warning of %d tried in %.1fs, dropped %d over the cap of %d"
        % (len(models), n_ok, n_warn, len(keep), time.perf_counter() - t0, len(dropped), cap))
    return results, dropped
