"""ropebake: the ropes and cables of a Source map you own -> thin tube .glb files at their resting shape (local only).
  python -I ropebake <map.bsp | map name> <game label: hl2 | lostcoast | ...> [--fudge -100] [--sides 6] [--nodes 10]
Writes the mounter's mount\\out\\ropes\\<game>\\<map>\\: <map>_ropes.glb (the playable map), <map>_skyropes.glb (ropes in the 3D
skybox, moved and scaled the way the sky_camera shows them), ropes.json, log.txt. The game folders are only read."""
import json, os, sys, time
import numpy as np
from hl2mount import gltf, vmt
from hl2mount.vtf import VTF, png_bytes
from hl2mount.convert import OUT_ROOT, inside
from .bsp import BSP
from .fs import FileSystem, default_games, find_map
from .nosky import Keep
from . import ropes as R

INCH = 0.0254
CM = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], np.float64)   # glTF (X,Y,Z) = Source (y,z,x), as the map converter
MOVERS = ("prop_physics", "prop_dynamic", "prop_ragdoll", "func_tracktrain", "func_train", "func_door", "func_movelinear",
          "func_rotating", "func_physbox", "phys_", "func_door_rotating", "prop_door_rotating", "npc_", "func_tanktrain")


def to_gl(p):
    return (np.asarray(p, float) @ CM.T) * INCH


def tiny_vtf(d):
    """VTF files under 80 bytes (cable/black.vtf is 1 x 1, 75 bytes) are refused by hl2mount's reader. The biggest mip
    is the last bytes of the file; read RGB888 / BGR888 / RGBA8888 / BGRA8888 straight from there."""
    import struct
    w, h = struct.unpack_from("<HH", d, 16)
    fmt, = struct.unpack_from("<i", d, 52)
    bpp = {0: 4, 2: 3, 3: 3, 12: 4}.get(fmt)
    if not bpp or w * h * bpp > len(d) - 64:
        return None
    px = np.frombuffer(d[len(d) - w * h * bpp:], np.uint8).reshape(h, w, bpp)
    if fmt in (3, 12):
        px = np.concatenate([px[..., 2::-1], px[..., 3:]], 2)
    return px


class Mats:
    def __init__(self, fs, log):
        self.fs, self.log, self.info = fs, log, {}

    def get(self, name):
        key = name.lower().replace("\\", "/").strip("/")
        if key.endswith(".vmt"):
            key = key[:-4]
        if key in self.info:
            return self.info[key]
        inf = {"vmt": "materials/%s.vmt" % key, "found": False, "shader": None, "texture": None, "png": None,
               "size": None, "colour": [0.5, 0.5, 0.5], "alpha": "OPAQUE"}
        m = vmt.load(self.fs, inf["vmt"], lambda s: None)
        if m:
            inf["found"] = True; inf["shader"] = m.shader
            inf["keys"] = {k: v for k, v in m.keys.items() if isinstance(v, str)}
            inf["alpha"] = m.alpha_mode
            bt = m.keys.get("$basetexture")
            if bt:
                tp = "materials/" + bt.replace("\\", "/").strip("/").lower()
                tp += "" if tp.endswith(".vtf") else ".vtf"
                inf["texture"] = tp
                d = self.fs.read(tp)
                px = None
                if d is not None:
                    try:
                        px = VTF(d).rgba
                    except Exception as e:
                        px = tiny_vtf(d)
                        self.log("  texture %s: hl2mount reader said '%s'; small-file reader %s" % (tp, e, "ok" if px is not None else "failed"))
                if px is not None:
                    inf["size"] = [int(px.shape[1]), int(px.shape[0])]
                    inf["colour"] = [round(float(x), 4) for x in (px[..., :3].reshape(-1, 3).mean(0) / 255.0)]
                    if px.shape[2] == 4 and px[..., 3].min() == 255:
                        px = px[..., :3]
                    if px.shape[0] * px.shape[1] > 16:      # a 1 x 1 texture is just its colour
                        inf["png"] = png_bytes(np.ascontiguousarray(px))
                else:
                    self.log("  MISSING texture %s (%s) -> grey" % (tp, name))
        else:
            self.log("  MISSING material %s -> grey" % inf["vmt"])
        self.info[key] = inf
        return inf


def write_glb(path, parts, mats, title):
    """parts: {(material key, colour tuple): [(pos, nrm, uv, tri)]} -> one mesh + node per material."""
    b = gltf.Builder()
    b.j["asset"]["generator"] = "ropebake (Rykers mod, local only)"
    j = b.j
    root = {"name": title, "children": []}
    j["nodes"].append(root); j["scenes"][0]["nodes"].append(0)
    tex = {}
    tris = verts = 0
    for (mk, col), lst in sorted(parts.items()):
        inf = mats.info[mk]
        gm = {"name": "rope " + mk, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.8}}
        rc = [c / 255.0 for c in col]
        if inf["png"] is not None:
            if mk not in tex:
                tex[mk] = b.image(inf["png"], mk.replace("/", "_") + ".png")
            gm["pbrMetallicRoughness"]["baseColorTexture"] = {"index": tex[mk]}
            gm["pbrMetallicRoughness"]["baseColorFactor"] = rc + [1.0]
        else:
            gm["pbrMetallicRoughness"]["baseColorFactor"] = [inf["colour"][k] * rc[k] for k in range(3)] + [1.0]
        # ropes are closed tubes: opaque, one-sided (the cable shader's alpha is for the flat strip's edges)
        j["materials"].append(gm)
        prims, chunk, cv = [], [], 0
        groups = []
        for p in lst:
            if cv + len(p[0]) > 65535 and chunk:
                groups.append(chunk); chunk, cv = [], 0
            chunk.append(p); cv += len(p[0])
        if chunk:
            groups.append(chunk)
        for g in groups:
            P = np.concatenate([x[0] for x in g]).astype(np.float32)
            N = np.concatenate([x[1] for x in g]).astype(np.float32)
            UV = np.concatenate([x[2] for x in g]).astype(np.float32)
            offs = np.cumsum([0] + [len(x[0]) for x in g])[:-1]
            T = np.concatenate([x[3] + o for x, o in zip(g, offs)]).astype(np.uint16)
            prims.append({"attributes": {"POSITION": b.accessor(P, "VEC3", 34962, minmax=True),
                                         "NORMAL": b.accessor(N, "VEC3", 34962),
                                         "TEXCOORD_0": b.accessor(UV, "VEC2", 34962)},
                          "indices": b.accessor(T.ravel(), "SCALAR", 34963), "material": len(j["materials"]) - 1})
            tris += len(T); verts += len(P)
        j["meshes"].append({"name": gm["name"], "primitives": prims})
        j["nodes"].append({"name": gm["name"], "mesh": len(j["meshes"]) - 1})
        root["children"].append(len(j["nodes"]) - 1)
    if not j["meshes"]:
        return None
    size = b.write(path)
    summ, probs = gltf.validate(path)
    return {"file": path, "bytes": size, "triangles": tris, "vertices": verts, "materials": len(parts),
            "validator": summ, "validator_problems": probs}


def main(argv):
    opt = {"--fudge": R.FUDGE, "--sides": 6, "--nodes": R.NODES}
    for k in list(opt):
        if k in argv:
            i = argv.index(k); opt[k] = int(argv[i + 1]); del argv[i:i + 2]
    if len(argv) != 2:
        print(__doc__); return 2
    src, game = argv
    lines = []

    def log(s):
        lines.append(s); print(s, flush=True)

    t0 = time.perf_counter()
    games = default_games(src)
    from .fs import HL2
    own = os.path.join(HL2, game)            # e.g. lostcoast: its loose files and lostcoast_pak_dir.vpk before hl2's
    if os.path.isdir(own) and own.lower() not in (g.lower() for g in games):
        games.insert(0, own)
    if os.path.isfile(src):
        data = open(src, "rb").read(); where = os.path.abspath(src)
    else:
        data, where = find_map(src, games)
        if data is None:
            log("map %s not found" % src); return 1
    name = os.path.splitext(os.path.basename(where.split("::")[-1].strip()))[0]
    out = os.path.abspath(os.path.join(OUT_ROOT, "ropes", game, name))
    if not inside(out, OUT_ROOT):
        log("refusing to write outside %s" % OUT_ROOT); return 1
    os.makedirs(out, exist_ok=True)
    bsp = BSP(data, name).load()
    fs = FileSystem(log)
    fs.add_zip(bsp.pak(), "PAK lump of " + name)
    for g in games:
        fs.add_game(g)
    log("map %s from %s; search path: %s" % (name, where, " | ".join(fs.describe())))
    ents = bsp.entities()
    pieces, notes, named = R.gather(ents)
    try:
        keep = Keep(bsp, ents, lambda s: None)
    except Exception as ex:     # e.g. a map with no area lumps (d2_coast_02): no sky / room split then
        log("areas could not be read (%s): every rope counts as map, none as 3D skybox" % ex)
        keep = None
    sky = [e for e in ents if e.get("classname") == "sky_camera"]
    sky_org = R.org(sky[0]) if sky else None
    sky_scale = R.f(sky[0], "scale", 16.0) if sky else None
    log("rope keyframes %d, rope pieces %d; sky_camera %s scale %s (area %s); playable areas %s; other areas %s"
        % (sum(1 for e in ents if e.get("classname") in ("move_rope", "keyframe_rope")), len(pieces),
           None if sky_org is None else sky_org.tolist(), sky_scale, keep and keep.sky_area,
           keep and sorted(keep.play_areas), keep and keep.drop_areas))
    mats = Mats(fs, log)
    parts = {"world": {}, "sky": {}}
    rows, parented, odd = [], [], list(notes)
    tot = {"world": [0, 0.0], "sky": [0, 0.0]}

    def where_is(pts):
        if keep is None:
            return "world?", []
        ars = [keep.area_at(p) for p in pts]
        for a in ars:
            if a is not None and a == keep.sky_area and a not in keep.play_areas and a != 0:
                return "sky", ars
        for a in ars:
            if a is not None and a in keep.drop_areas:
                return "room", ars
        if all(a is None or a == 0 for a in ars):
            return "world?", ars
        return "world", ars

    for p in pieces:
        s, e = p["start"], p["end"]
        a = R.org(s)
        b = R.org(e) if e is not None else None
        place, ars = where_is([a] + ([b] if b is not None else []) + ([(a + b) / 2] if b is not None else []))
        row = {"name": p["name"], "to": (e.get("targetname") if e is not None else None), "class": s.get("classname"),
               "start_src": a.round(2).tolist(), "end_src": None if b is None else b.round(2).tolist(),
               "areas": ars, "place": place, "material": s.get("ropematerial", "cable/cable.vmt"),
               "slack": R.f(s, "slack", 25), "width": R.f(s, "width", 2), "subdiv": int(R.f(s, "subdiv", 2)),
               "type": int(R.f(s, "type", 0)), "texturescale": R.f(s, "texturescale", 1) or 1.0}
        for k in ("barbed", "breakable", "collide", "dangling", "spawnflags", "mindxlevel", "maxdxlevel", "rendercolor",
                  "renderamt", "nowind"):
            if s.get(k) not in (None, "", "0", "255 255 255", "255") or (k == "renderamt" and s.get(k) not in (None, "255")):
                row[k] = s.get(k)
        for kf, which in ((s, "start"), (e, "end")):
            if kf is not None and kf.get("parentname"):
                pn = kf["parentname"]
                par = named.get(pn.split(",")[0].lower(), [])
                pc = par[0].get("classname") if par else "(not found)"
                moving = any(pc.startswith(m) for m in MOVERS)
                parented.append({"rope": p["name"], "end": which, "keyframe": kf.get("targetname"), "parent": pn,
                                 "parent_class": pc, "moves": moving,
                                 "baked_at": "spawn pose (the keyframe's own origin in the map file)"})
                row.setdefault("parented", []).append(which)
        if place == "room":
            # an area the player-start area does not reach through area portals. On the plaza that was a sealed camera
            # room, but on other maps (d1_trainstation_05) it is where most of the map's ropes are: keep them all.
            odd.append({"rope": p["name"], "why": "in area %s, not joined to the player-start area by area portals: kept" % ars})
            place = "world"
        if place == "world?":
            odd.append({"rope": p["name"], "why": "both ends inside solid or outside the map (areas %s): kept as world, GUESS" % ars})
            place = "world"
        if row["type"] == 2:
            odd.append({"rope": p["name"], "why": "Type 2 (rigid): drawn straight"})
        if row.get("barbed") not in (None, "0"):
            odd.append({"rope": p["name"], "why": "Barbed: the barbs (sprites) are not drawn, only the wire"})
        if row.get("mindxlevel") or row.get("maxdxlevel"):
            odd.append({"rope": p["name"], "why": "DX level limits %s..%s: drawn anyway" % (row.get("mindxlevel"), row.get("maxdxlevel"))})
        # nodes per rope (server rope.cpp KeyValue "Type", from memory: GUESS): 0 rope = ROPE_MAX_SEGMENTS (10),
        # 1 semi-rigid = ROPE_TYPE1_NUMSEGMENTS (4), 2 rigid = ROPE_TYPE2_NUMSEGMENTS (2, so straight). Critic fix:
        # Type 1 was baked with 10 nodes, which sags it several times deeper than 4 nodes do.
        nodes = opt["--nodes"] if row["type"] == 0 else (4 if row["type"] == 1 else opt["--nodes"])
        row["nodes"] = nodes
        if b is None:
            length = row["slack"] + opt["--fudge"]
            if length <= 1:
                odd.append({"rope": p["name"], "why": "dangling with no end and no length (Slack %g + %d): nothing drawn" % (row["slack"], opt["--fudge"])})
                rows.append(row); continue
            b = a + np.array([0, 0, -length])
            odd.append({"rope": p["name"], "why": "dangling (no end): baked hanging straight down %.0f units" % length})
            P, steps, moving = R.rest_shape(a, b, length, nodes, hang=True)
            dist = 0.0
        else:
            dist = float(np.linalg.norm(b - a))
            length = int(dist) + row["slack"] + opt["--fudge"]
            if row["type"] == 2:
                length = dist
            hang = p["dangling"]
            if hang:
                odd.append({"rope": p["name"], "why": "Start Dangling: baked hanging from its start (Source: the end is let go at spawn)"})
            if row["type"] == 2 and not hang:
                P, steps, moving = a + (b - a) * np.linspace(0, 1, opt["--nodes"])[:, None], 0, False
            else:
                P, steps, moving = R.rest_shape(a, b, length, nodes, hang=hang)
                if not hang and length <= dist:
                    # taut (rope shorter than the gap): the springs all pull and the points bunch up in a zig-zag
                    # along the line; drawn that looks like a straight wire, so put the points back in order
                    P = P[np.argsort((P - a) @ (b - a))]
            if moving:
                odd.append({"rope": p["name"], "why": "relaxation still moving after %d steps" % steps})
        seg = np.linalg.norm(np.diff(P, axis=0), axis=1).sum()
        chord = b - a
        rel = P - a
        cl = np.linalg.norm(chord)
        if cl > 1e-6 and not p["dangling"]:
            proj = a + np.outer(rel @ chord / cl ** 2, chord)
            sag = float(np.linalg.norm(P - proj, axis=1).max())
        else:
            sag = 0.0
        cat = R.catenary_sag(a, b, length) if not p["dangling"] and row["type"] != 2 else None
        sub = min(max(row["subdiv"], 0), R.MAX_SUBDIV)
        # a wire that hangs (almost) straight needs no spline; a spline through bunched points would loop
        straight = row["type"] == 2 or (b is not None and not p["dangling"] and sag < max(row["width"], 0.002 * dist))
        C = P if straight else R.catmull(P, max(sub, 2))
        scale = 1.0
        if place == "sky":
            C = (C - sky_org) * sky_scale; scale = sky_scale
        Cg = to_gl(C)
        mk_inf = mats.get(row["material"])
        mk = row["material"].lower().replace("\\", "/").strip("/")
        mk = mk[:-4] if mk.endswith(".vmt") else mk
        texh = (mk_inf["size"] or [32, 32])[1]
        v_per_m = 4.0 / (texh * row["texturescale"]) / INCH / scale
        radius = max(row["width"], 0.1) / 2 * INCH * scale
        tb = R.tube(Cg, radius, opt["--sides"], v_per_m)
        if tb is None:
            odd.append({"rope": p["name"], "why": "zero length: nothing drawn"}); rows.append(row); continue
        pos, nrm, uv, tri, L_m = tb
        col = tuple(int(x) for x in (s.get("rendercolor", "255 255 255").split() + ["255"] * 3)[:3])
        parts["sky" if place == "sky" else "world"].setdefault((mk, col), []).append((pos, nrm, uv, tri))
        k = "sky" if place == "sky" else "world"
        tot[k][0] += 1; tot[k][1] += L_m
        row.update({"place": k, "straight_units": round(dist, 1), "rope_length_units": round(float(length), 1),
                    "taut": bool(length <= dist + 0.5), "rest_length_units": round(float(seg), 1),
                    "stretch_pct": round(100 * (seg / length - 1), 2) if length > 0 else None,
                    "sag_units": round(sag, 1), "sag_m": round(sag * INCH * scale, 3),
                    "ideal_chain_sag_m": None if cat is None else round(cat * INCH * scale, 3),
                    "steps": steps, "drawn_length_m": round(L_m, 2), "radius_m": round(radius, 4),
                    "triangles": int(len(tri))})
        rows.append(row)
    res = {}
    for k, fn in (("world", name + "_ropes.glb"), ("sky", name + "_skyropes.glb")):
        path = os.path.join(out, fn)
        if parts[k]:
            res[k] = write_glb(path, parts[k], mats, "%s ropes (%s)" % (name, "3D skybox, scaled x%g" % sky_scale if k == "sky" else "map"))
            log("%s: %s" % (fn, {x: res[k][x] for x in ("triangles", "vertices", "materials", "bytes", "validator_problems")}))
        else:
            res[k] = None
            if os.path.exists(path):
                os.remove(path)
            log("%s: no ropes, no file" % fn)
    report = {
        "map": name, "source": where, "game": game,
        "method": R.__doc__.strip().splitlines(),
        "settings": {"slack_fudge_units": opt["--fudge"], "nodes": opt["--nodes"], "tube_sides": opt["--sides"],
                     "gravity_units_s2": R.GRAVITY, "step_s": R.STEP, "spring_passes": R.PASSES,
                     "unit_m": INCH, "axes": "glTF (X,Y,Z) = Source (y,z,x) * 0.0254, same as the map .glb",
                     "sky_transform": None if sky_org is None else "(p - %s) * %g" % (sky_org.tolist(), sky_scale)},
        "world": {"ropes": tot["world"][0], "total_length_m": round(tot["world"][1], 1),
                  "triangles": res["world"]["triangles"] if res["world"] else 0,
                  "file": res["world"]["file"] if res["world"] else None},
        "sky": {"ropes": tot["sky"][0], "total_length_m_as_shown": round(tot["sky"][1], 1),
                "triangles": res["sky"]["triangles"] if res["sky"] else 0,
                "file": res["sky"]["file"] if res["sky"] else None},
        "keyframes": sum(1 for e in ents if e.get("classname") in ("move_rope", "keyframe_rope")),
        "pieces": len(pieces), "chains": [[q["name"] for q in c] for c in R.chains(pieces)],
        "materials": {k: {x: v[x] for x in ("vmt", "found", "shader", "texture", "size", "colour")} for k, v in mats.info.items()},
        "parented": parented, "skipped_or_odd": odd, "glb": res, "ropes": rows,
        "seconds": round(time.perf_counter() - t0, 2)}
    with open(os.path.join(out, "ropes.json"), "w") as fo:
        json.dump(report, fo, indent=1)
    log("world ropes %d (%.1f m, %d tris); sky ropes %d (%.1f m as shown, %d tris); parented ends %d; odd/skipped %d; %.1f s"
        % (tot["world"][0], tot["world"][1], report["world"]["triangles"], tot["sky"][0], tot["sky"][1],
           report["sky"]["triangles"], len(parented), len(odd), report["seconds"]))
    with open(os.path.join(out, "log.txt"), "w") as fo:
        fo.write("\n".join(lines) + "\n")
    return 0
