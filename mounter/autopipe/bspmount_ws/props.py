"""Static props (game lump 'sprp') and prop entities -> props.json, plus one .glb per distinct model via hl2mount."""
from .nums import floats
import copy, json, os, re, threading, time
from hl2mount.vtf import pool
import numpy as np
from hl2mount.convert import Converter, mat_to_quat, OUT_ROOT, inside
from .world import C, INCH, angle_matrix
from . import parts, render, things
import inspect

# HL2-derived files may only go into hl2mount's own guarded folder the mounter's mount\out (hl2mount's OUT_ROOT and its
# inside() check are used as they are; hl2mount's guard is never lifted: no out_anywhere).
MOUNTMAPS_OUT = OUT_ROOT

ENTITY_PROP_CLASSES = ("prop_physics", "prop_physics_multiplayer", "prop_physics_override", "prop_dynamic",
                       "prop_dynamic_override", "prop_door_rotating", "prop_ragdoll", "prop_detail", "item_item_crate")


def placement(origin, angles):
    R = angle_matrix(*angles)
    Rg = C @ R @ C.T
    return ([round(float(x), 4) for x in (C @ np.asarray(origin, float)) * INCH],
            [round(float(x), 6) for x in mat_to_quat(Rg)])


def skin_of(e):   # automount (Black Mesa bm_c1a2a): a prop with skin "-" (no number): skin 0
    try:
        return int(float(e.get("skin", "0") or 0))
    except ValueError:
        return 0


def gather(bsp, ents):
    sprops, info, glumps = bsp.static_props()
    out = []
    for p in sprops:
        t, q = placement(p["origin"], p["angles"])
        out.append({"kind": "static", "model": p["model"].lower().replace("\\", "/"), "origin_src": p["origin"],
                    "angles_src": p["angles"], "skin": p["skin"], "solid": p["solid"],
                    "gltf_translation": t, "gltf_rotation_xyzw": q})
    given = parts._targets(ents)[2]; pid = parts.assign(ents); seen = render.looks(ents, brushes=False)
    for ei, e in enumerate(ents):
        cls = e.get("classname", "")
        mdl = parts.model(e)
        if (cls in ENTITY_PROP_CLASSES or e.get("_thing")) and mdl.lower().endswith(".mdl") and not e.get("_unseen"):
            org = floats(e.get("origin"))
            ang = floats(e.get("angles"))
            t, q = placement(org, ang)
            out.append({"kind": cls, "model": mdl.lower().replace("\\", "/"), "origin_src": org,
                        "angles_src": ang, "skin": skin_of(e), "gltf_translation": t,
                        "gltf_rotation_xyzw": q, "ent": ei, "body": int(floats(e.get("body"), 1)[0])})
            if ei in seen:   # "gone", or [amount, colour]
                out[-1]["render"] = seen[ei]
            if things.scale(e) != 1:
                out[-1]["scale"] = things.scale(e)
            for k in ("_thing", "_bones"):
                if k in e:
                    out[-1][k[1:]] = e[k]
            if ei in pid:
                out[-1]["part"] = pid[ei]
                sk = parts.other_skins(ents, ei, given)
                if sk:
                    out[-1]["skins"] = sk
            if cls == "prop_door_rotating":
                out[-1]["hardware"] = int(floats(e.get("hardware"), 1)[0])
            if e.get("defaultanim"):
                out[-1]["anim"] = e["defaultanim"].lower()
    for p in out:
        p["look"] = look(p)
        if p.get("skins"):
            p["skin_looks"] = {str(s): look(p, s) for s in p["skins"]}
    return out, info, glumps


POSE = "p2"   # the model converter's version in the shared folder's names: a new rule never reuses an old copy


def look(p, skin=None):
    """One converted copy of a model: its path and how it is drawn (the key of props.json's "models")."""
    s = max(0, min(int(p.get("skin") or 0 if skin is None else skin), 31))
    if p["kind"] == "static":
        return "%s#s%d" % (p["model"], s)
    return "%s#%s_s%d_b%d%s%s" % (p["model"], POSE, s, max(0, min(int(p.get("body") or 0), 9999999)), "_h%d" % p["hardware"] if p.get("hardware") else "",
                                  "_a" + re.sub(r"[^a-z0-9_]+", "_", p["anim"])[:40] if p.get("anim") else "") + ("_k" + "_".join("n%d" % -b if b < 0 else str(b) for b in p["bones"]) if p.get("bones") else "")


def convert_models(props, fs, out_dir, log, cap=60, map_dir=None):
    """Most used models first (static props before entity props), at most cap of them."""
    count, how = {}, {}
    for p in props:
        for lk in [p["look"]] + list(p.get("skin_looks", {}).values()):
            k = (0 if p["kind"] == "static" else 1, lk)
            count[k] = count.get(k, 0) + 1
            how[lk] = dict(p, skin=int(re.search(r"_?s(\d+)", lk.split("#")[1]).group(1)))
    models = []
    for (pri, m), n in sorted(count.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1])):
        if m not in models:
            models.append(m)
    keep, dropped = models[:cap], models[cap:]
    conv = Converter.__new__(Converter)   # hl2mount's converter, but searching our map's file list
    conv.lines, conv._tex_cache, conv.fs, conv.locks = [], {}, fs, {}
    cap_px = int(os.environ.get("AUTOPIPE_PROPTEX") or 0)
    if cap_px:   # automount, Black Mesa: its props carry 2048 px textures; halved down to cap_px like the world's (--maxtex)
        from hl2mount.vtf import VTF, png_bytes
        from .world import downscale

        def texture_png(path, conv=conv):
            with conv.busy(path):
                if path not in conv._tex_cache:
                    res, d = None, conv.fs.read(path)
                    if d is not None:
                        try:
                            v = VTF(d)
                            res = (png_bytes(np.ascontiguousarray(downscale(v.rgba, cap_px))), v)
                        except Exception as e:
                            conv.log("  texture %s could not be read (%s) -> flat grey" % (path, e))
                    conv._tex_cache[path] = res
                return conv._tex_cache[path]
        conv.texture_png = texture_png
    results = {}
    t0 = time.perf_counter()
    reused = 0
    import contextlib, io, shutil

    def one(k, m, conv, log):
        """One model into the shared folder -> (what props.json says of it, was it there already)."""
        h = how[m]
        safe = re.sub(r"[^a-z0-9_]+", "_", m.replace(".mdl#", "__")).strip("_")
        d = os.path.join(out_dir, safe)
        meta = os.path.join(d, "_result.json")
        # shared model folder (hl2maps): converted once for all maps; written to a temp folder, then renamed in
        # (a rename onto an existing folder fails on Windows, so two maps converting the same model cannot clash)
        if os.path.isfile(meta):
            r = json.load(open(meta))
            r["glb"] = os.path.join(d, r["glb_file"]) if r.get("glb_file") else None
            return r, 1
        conv.lines = []
        tmp = os.path.join(out_dir, ".tmp_%d_%d_%s" % (os.getpid(), k, safe)); again = 0
        try:
            if not inside(d, MOUNTMAPS_OUT) or not inside(tmp, MOUNTMAPS_OUT):
                raise ValueError("refusing to write outside %s" % MOUNTMAPS_OUT)
            shutil.rmtree(tmp, ignore_errors=True)
            r = conv.convert(h["model"], tmp, h["skin"], "0", posed=h["kind"] != "static", body=h.get("body") or 0,
                             hardware=h.get("hardware"), anim=h.get("anim"), bones=h.get("bones"))
            res = {"glb_file": os.path.basename(r["glb"]), "ok": r["ok"], "triangles": r.get("triangles"),
                   "size_m": r.get("size_m"), "root_pose": r.get("root_pose"), "pose_not_read": any("POSE not read" in x for x in conv.lines), "validator_problems": r.get("problems") or []}
            with open(os.path.join(tmp, "_result.json"), "w") as f:
                json.dump(res, f)
            try:
                os.rename(tmp, d)
            except OSError:
                shutil.rmtree(tmp, ignore_errors=True)   # another map put it there first: use that one
                res = json.load(open(meta)); again = 1
            res["glb"] = os.path.join(d, res["glb_file"])
            return res, again
        except Exception as e:
            shutil.rmtree(tmp, ignore_errors=True)
            log("  prop %s failed: %s" % (m, e))
            return {"glb": None, "ok": False, "error": "%s: %s" % (type(e).__name__, e)}, 0

    def two(k, m):   # by a thread: its own converter lines, the same pictures and files; what it has to say is said in the old order
        c, said = copy.copy(conv), []
        return one(k, m, c, said.append), said
    p = pool()
    if keep and inside(out_dir, MOUNTMAPS_OUT): os.makedirs(out_dir, exist_ok=True)   # before the threads: none makes it under another's feet
    with contextlib.redirect_stdout(io.StringIO()):
        done = list(p.map(two, range(len(keep)), keep)) if p else [two(k, m) for k, m in enumerate(keep)]
    for m, ((r, again), said) in zip(keep, done):
        results[m] = r; reused += again
        for s in said:
            log(s)
    for m, r in results.items():
        if r.get("glb"):
            r["glb"] = os.path.relpath(r["glb"], map_dir).replace(os.sep, "/")
    n_ok = sum(1 for r in results.values() if r["ok"])
    n_warn = sum(1 for r in results.values() if not r["ok"] and r.get("glb"))
    log("  props: %d distinct models, %d clean + %d with a validator warning of %d tried (%d reused from the shared folder) in %.1fs, dropped %d over the cap of %d"
        % (len(models), n_ok, n_warn, len(keep), reused, time.perf_counter() - t0, len(dropped), cap))
    return results, dropped
