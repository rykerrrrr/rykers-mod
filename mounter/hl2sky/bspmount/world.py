"""Brushwork faces + displacements -> one .glb (one mesh per material, split into primitives of < 65536 vertices)."""
from .nums import floats
import os
import numpy as np
from hl2mount import gltf, vmt
from hl2mount.vtf import VTF, png_bytes
from .bsp import SURF

INCH = 0.0254
C = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], np.float64)  # glTF (X,Y,Z) = Source (y,z,x), same as hl2mount
SKIP_FLAGS = SURF["SKY"] | SURF["SKY2D"] | SURF["NODRAW"] | SURF["SKIP"] | SURF["HINT"] | SURF["TRIGGER"]
MAXV = 65535


def to_gl(p):
    return (np.asarray(p, np.float64) @ C.T) * INCH


def angle_matrix(pitch, yaw, roll):
    """Source QAngle (degrees) -> 3x3 rotation, as AngleMatrix: Rz(yaw) Ry(pitch) Rx(roll)."""
    p, y, r = np.radians([pitch, yaw, roll])
    cp, sp, cy, sy, cr, sr = np.cos(p), np.sin(p), np.cos(y), np.sin(y), np.cos(r), np.sin(r)
    Rz = np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]])
    Ry = np.array([[cp, 0, sp], [0, 1, 0], [-sp, 0, cp]])
    Rx = np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])
    return Rz @ Ry @ Rx


def downscale(rgba, maxsize):
    while max(rgba.shape[0], rgba.shape[1]) > maxsize and rgba.shape[0] > 1 and rgba.shape[1] > 1:
        h, w = rgba.shape[0] // 2 * 2, rgba.shape[1] // 2 * 2
        a = rgba[:h, :w].astype(np.uint16)
        rgba = ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return rgba


class Materials:
    def __init__(self, fs, log, maxtex):
        self.fs, self.log, self.maxtex = fs, log, maxtex
        self.info = {}
        self._png = {}

    def get(self, name, refl):
        key = name.lower()
        if key in self.info:
            return self.info[key]
        path = "materials/%s.vmt" % key.replace("\\", "/")
        m = vmt.load(self.fs, path, lambda s: None)
        inf = {"name": name, "vmt": path if m else None, "shader": m.shader if m else None, "texture": None,
               "texture_found": False, "alpha": "OPAQUE", "reflectivity": [round(float(x), 3) for x in refl]}
        if m:
            inf["alpha"] = m.alpha_mode
            bt = m.keys.get("$basetexture")
            if m.shader in ("worldvertextransition", "lightmapped_4wayblend") and m.keys.get("$basetexture2"):
                inf["blend_second_texture"] = m.keys.get("$basetexture2")
            if m.shader == "water" or "$abovewater" in m.keys:
                inf["water"] = True; inf["alpha"] = "BLEND"
            if m.keys.get("$nocull", "0") not in ("0", ""):
                inf["double_sided"] = True
            if bt:
                tp = "materials/" + bt.replace("\\", "/").strip("/").lower()
                if not tp.endswith(".vtf"):
                    tp += ".vtf"
                inf["texture"] = tp
                inf["texture_found"] = self.png(tp) is not None
        else:
            self.log("  MISSING material %s -> its average colour" % path)
        self.info[key] = inf
        return inf

    def png(self, tp):
        if tp in self._png:
            return self._png[tp]
        res = None
        d = self.fs.read(tp)
        if d is None:
            self.log("  MISSING texture %s -> average colour" % tp)
        else:
            try:
                v = VTF(d)
                rgba = downscale(v.rgba, self.maxtex)
                if rgba.ndim == 3 and rgba.shape[2] == 4 and rgba[..., 3].min() == 255:
                    rgba = rgba[..., :3]
                res = (png_bytes(np.ascontiguousarray(rgba)), v.width, v.height, v.format_name)
            except Exception as e:
                self.log("  texture %s could not be read (%s)" % (tp, e))
        self._png[tp] = res
        return res


def face_geometry(bsp, fi, offset=None, rot=None):
    """One brush face -> (positions Source, uv, normal Source, triangles) or None. Fan triangulation (faces are convex),
    turned so each triangle's right-hand normal matches the face plane's normal. The front is plane[planenum].n whatever
    the 'side' byte says: PROVEN on d1_canals_01, the stored lighting normals (lumps 30/31) agree with it for all 5569
    faces, side 0 and side 1. Stored winding is clockwise seen from the front, so nearly every face gets reversed."""
    f = bsp.faces[fi]
    P = bsp.face_points(fi)
    if len(P) < 3:
        return None
    pl = bsp.planes[f["plane"]]
    n = pl["n"].astype(np.float64)
    ti = bsp.texinfo[f["texinfo"]]
    td = bsp.texdata[ti["texdata"]]
    tv = ti["tv"].astype(np.float64)
    u = (P @ tv[0, :3] + tv[0, 3]) / max(td["w"], 1)
    v = (P @ tv[1, :3] + tv[1, 3]) / max(td["h"], 1)
    k = len(P)
    tri = np.stack([np.zeros(k - 2, int), np.arange(1, k - 1), np.arange(2, k)], 1)
    newell = np.cross(P[tri[:, 1]] - P[tri[:, 0]], P[tri[:, 2]] - P[tri[:, 0]]).sum(0)
    flipped = float(newell @ n) < 0
    if flipped:
        tri = tri[:, ::-1]
    if rot is not None:
        P = P @ rot.T; n = rot @ n
    if offset is not None:
        P = P + offset
    return P, np.stack([u, v], 1), np.tile(n, (k, 1)), tri, flipped


def disp_geometry(bsp, di, log, transpose=False):
    """One displacement -> grid of (2^p+1)^2 vertices. Corner 0 is the base-face corner nearest the stored start
    position; rows go from corner 0 towards corner 1, columns from that edge towards the 3-2 edge."""
    d = bsp.dispinfo[di]
    fi = int(d["mapface"])
    f = bsp.faces[fi]
    P = bsp.face_points(fi)
    if len(P) != 4:
        log("  displacement %d: base face has %d corners, skipped" % (di, len(P)))
        return None
    start = d["start"].astype(np.float64)
    c0 = int(np.argmin(np.linalg.norm(P - start, axis=1)))
    P = np.roll(P, -c0, axis=0)
    n = (1 << int(d["power"])) + 1
    V = bsp.dispverts[d["vertstart"]:d["vertstart"] + n * n]
    t = np.linspace(0, 1, n)
    left = P[0][None] + (P[1] - P[0])[None] * t[:, None]     # along rows
    right = P[3][None] + (P[2] - P[3])[None] * t[:, None]
    base = left[:, None, :] + (right - left)[:, None, :] * t[None, :, None]   # [row, col]
    if transpose:
        base = base.transpose(1, 0, 2)
    base = base.reshape(-1, 3)
    pos = base + V["vec"].astype(np.float64) * V["dist"].astype(np.float64)[:, None]
    ti = bsp.texinfo[f["texinfo"]]
    td = bsp.texdata[ti["texdata"]]
    tv = ti["tv"].astype(np.float64)
    uv = np.stack([(base @ tv[0, :3] + tv[0, 3]) / max(td["w"], 1), (base @ tv[1, :3] + tv[1, 3]) / max(td["h"], 1)], 1)
    ii, jj = np.meshgrid(np.arange(n - 1), np.arange(n - 1), indexing="ij")
    a = (ii * n + jj).ravel(); b = a + 1; c = a + n; e = a + n + 1
    odd = ((ii + jj) % 2).ravel().astype(bool)   # alternate the diagonal like Source does
    t1 = np.where(odd[:, None], np.stack([a, c, b], 1), np.stack([a, c, e], 1))
    t2 = np.where(odd[:, None], np.stack([b, c, e], 1), np.stack([a, e, b], 1))
    tri = np.concatenate([t1, t2])
    pl = bsp.planes[f["plane"]]
    fn = pl["n"].astype(np.float64)
    tn = np.cross(pos[tri[:, 1]] - pos[tri[:, 0]], pos[tri[:, 2]] - pos[tri[:, 0]])
    if (tn @ fn).sum() < 0:
        tri = tri[:, ::-1]; tn = -tn
    vn = np.zeros_like(pos)
    for k in range(3):
        np.add.at(vn, tri[:, k], tn)
    vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-9)
    return pos, uv, vn, tri, int(d["power"]), fi, V["alpha"], base


def seam_check(disps):
    """How well neighbouring displacements meet. Two displacements that share a base edge (same two corner points)
    must have the same displaced points all along it. disps = [(pos, power, base)]. Wrong grid orientation tears them."""
    edges = {}
    for k, (pos, power, base) in enumerate(disps):
        n = (1 << power) + 1
        g, bg = pos.reshape(n, n, 3), base.reshape(n, n, 3)
        for sl in ((0, slice(None)), (-1, slice(None)), (slice(None), 0), (slice(None), -1)):
            be, de = bg[sl], g[sl]
            a, z = tuple(np.round(be[0], 1)), tuple(np.round(be[-1], 1))
            if z < a:
                a, z, de = z, a, de[::-1]
            edges.setdefault((a, z, n), []).append((k, de))
    gaps = []
    for lst in edges.values():
        for i in range(len(lst)):
            for j in range(i + 1, len(lst)):
                if lst[i][0] != lst[j][0]:
                    gaps.append(float(np.abs(lst[i][1] - lst[j][1]).max()))
    if not gaps:
        return None
    g = np.array(gaps)
    return {"shared_edges": int(len(g)), "edges_matching_within_0.1in": round(float((g < 0.1).mean()), 4),
            "median_max_gap_in": round(float(np.median(g)), 3), "worst_gap_in": round(float(g.max()), 2)}


def brush_entity_models(ents):
    """Brush entities that are drawn (func_door, func_brush, func_breakable...) -> (model number, origin, angles, class)."""
    out = []
    for e in ents:
        m = e.get("model", "")
        cls = e.get("classname", "")
        if not m.startswith("*") or cls.startswith("trigger_") or cls in ("func_areaportal", "func_areaportalwindow",
                                                                         "func_occluder", "func_viscluster",
                                                                         "func_clip_vphysics", "func_vehicleclip"):
            continue
        org = np.array(floats(e.get("origin")) + [0, 0, 0])[:3]
        ang = floats(e.get("angles")) + [0, 0, 0]
        out.append((int(m[1:]), org, ang[:3], cls))
    return out


def build(bsp, ents, fs, out_path, log, maxtex=512, transpose=False, keep=None, pre=None, drop_mat=None):
    """hl2sky: pre(P) (optional) moves Source positions before they are written (3D skybox: (P - camera) * scale);
    drop_mat(name) (optional) True = leave that material out (3D skybox: water_ati_beneath, the underside).
    keep (optional): object with face(fi), disp(di), entmodel(mi, org) -> None to keep or a reason string to drop
    (used to leave out the 3D skybox and sealed hidden rooms)."""
    mats = Materials(fs, log, maxtex)
    per_mat = {}   # name -> list of (P, uv, n, tri)
    st = {"faces_in_lump": int(len(bsp.faces)), "faces_lump": bsp.faces_lump, "faces_drawn": 0, "skipped": {},
          "displacements": 0, "disp_by_power": {}, "brush_entity_models_drawn": 0, "flipped_to_ccw": 0}

    def skip(why):
        st["skipped"][why] = st["skipped"].get(why, 0) + 1

    def add_face(fi, offset=None, rot=None):
        f = bsp.faces[fi]
        if f["texinfo"] < 0:
            return skip("no texinfo")
        ti = bsp.texinfo[f["texinfo"]]
        if ti["flags"] & SKIP_FLAGS:
            fl = int(ti["flags"])
            for nm in ("SKY", "SKY2D", "NODRAW", "SKIP", "HINT", "TRIGGER"):
                if fl & SURF[nm]:
                    return skip("flag " + nm)
        name = bsp.texname(ti["texdata"])
        ln = name.lower()
        if ln.startswith("tools/") and ln != "tools/toolsblack":
            st.setdefault("tool_materials_skipped", {})
            st["tool_materials_skipped"][ln] = st["tool_materials_skipped"].get(ln, 0) + 1
            return skip("tool material")
        if keep is not None and offset is None:
            why = keep.face(fi)
            if why:
                return skip(why)
        if drop_mat is not None and drop_mat(ln):
            return skip("material left out (%s)" % ln)
        if f["dispinfo"] >= 0:
            return skip("displacement base face (drawn as displacement)")
        g = face_geometry(bsp, fi, offset, rot)
        if g is None:
            return skip("degenerate")
        per_mat.setdefault((name, int(ti["texdata"])), []).append(g[:4])
        st["faces_drawn"] += 1
        if offset is None:
            st.setdefault("_drawn_faces", []).append(fi)
        st["flipped_to_ccw"] += g[4]

    m0 = bsp.models[0]
    for fi in range(m0["firstface"], m0["firstface"] + m0["numfaces"]):
        add_face(fi)
    for mi, org, ang, cls in brush_entity_models(ents):
        if mi <= 0 or mi >= len(bsp.models):
            continue
        m = bsp.models[mi]
        if keep is not None:
            why = keep.entmodel(mi, org)
            if why:
                st["brush_entity_models_dropped"] = st.get("brush_entity_models_dropped", 0) + 1
                skip(why + " (brush entity %s)" % cls); continue
        rot = angle_matrix(*ang) if any(ang) else None
        for fi in range(m["firstface"], m["firstface"] + m["numfaces"]):
            add_face(fi, org, rot)
        st["brush_entity_models_drawn"] += 1

    disp_list = []
    alpha_used = 0
    for di in range(len(bsp.dispinfo)):
        if keep is not None and keep.disp(di):
            skip(keep.disp(di) + " (displacement)"); continue
        g = disp_geometry(bsp, di, log, transpose)
        if g is None:
            continue
        pos, uv, vn, tri, power, fi, alpha, base = g
        ti = bsp.texinfo[bsp.faces[fi]["texinfo"]]
        name = bsp.texname(ti["texdata"])
        if drop_mat is not None and drop_mat(name.lower()):   # critic fix: fog-card displacements too
            skip("material left out (%s) (displacement)" % name.lower()); continue
        tdi = int(ti["texdata"])
        inf = mats.get(name, bsp.texdata[tdi]["refl"])
        if inf.get("blend_second_texture") and (alpha > 0).any():
            # blended terrain (WorldVertexTransition): alpha 0 = $basetexture, 255 = $basetexture2. glTF has no
            # two-texture blend, so each triangle takes the texture its corners mostly ask for (hard edges, GUESS-level
            # look, but the right texture in the right place instead of only the first one).
            second = np.asarray(alpha, np.float64)[tri].mean(1) > 127.5
            if second.any():
                per_mat.setdefault((name, tdi, 2), []).append((pos, uv, vn, tri[second]))
            if (~second).any():
                per_mat.setdefault((name, tdi), []).append((pos, uv, vn, tri[~second]))
            st["blend_triangles_texture2"] = st.get("blend_triangles_texture2", 0) + int(second.sum())
        else:
            per_mat.setdefault((name, tdi), []).append((pos, uv, vn, tri))
        disp_list.append((pos, power, base))
        st["displacements"] += 1
        st["disp_by_power"][str(power)] = st["disp_by_power"].get(str(power), 0) + 1
        alpha_used += int((alpha > 0).any())
    st["disp_with_blend_alpha"] = alpha_used
    st["disp_seams"] = seam_check(disp_list)

    # ---- glTF
    b = gltf.Builder()
    j = b.j
    tex_index = {}
    tri_total = vert_total = prims_total = 0
    lo = np.full(3, np.inf); hi = np.full(3, -np.inf)
    for key, parts in sorted(per_mat.items(), key=lambda kv: (kv[0][0].lower(), len(kv[0]))):
        name, tdi, second = key[0], key[1], len(key) > 2
        inf = mats.get(name, bsp.texdata[tdi]["refl"])
        gm = {"name": name + (" [blend texture 2]" if second else ""),
              "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 0.9}}
        tp = inf["texture"]
        if second:
            tp = "materials/" + inf["blend_second_texture"].replace("\\", "/").strip("/").lower()
            if not tp.endswith(".vtf"):
                tp += ".vtf"
        got = mats.png(tp) if tp else None
        if got:
            if tp not in tex_index:
                tex_index[tp] = b.image(got[0], os.path.basename(tp)[:-4] + ".png")
            gm["pbrMetallicRoughness"]["baseColorTexture"] = {"index": tex_index[tp]}
        else:
            r = inf["reflectivity"]
            gm["pbrMetallicRoughness"]["baseColorFactor"] = [r[0], r[1], r[2], 1.0]
        if inf.get("water"):
            gm["pbrMetallicRoughness"]["baseColorFactor"] = [0.12, 0.2, 0.22, 0.6]
            gm["pbrMetallicRoughness"].pop("baseColorTexture", None)
            gm["alphaMode"] = "BLEND"
        elif inf["alpha"] != "OPAQUE":
            gm["alphaMode"] = inf["alpha"]
            if inf["alpha"] == "MASK":
                gm["alphaCutoff"] = 0.5
        if inf.get("double_sided"):
            gm["doubleSided"] = True
        j["materials"].append(gm)
        mat_id = len(j["materials"]) - 1
        prims = []
        # pack parts into chunks of at most MAXV vertices
        chunk = []; cv = 0
        groups = []
        for part in parts:
            nv = len(part[0])
            if cv + nv > MAXV and chunk:
                groups.append(chunk); chunk = []; cv = 0
            chunk.append(part); cv += nv
        if chunk:
            groups.append(chunk)
        for grp in groups:
            P = np.concatenate([g[0] for g in grp]); UV = np.concatenate([g[1] for g in grp])
            N = np.concatenate([g[2] for g in grp])
            offs = np.cumsum([0] + [len(g[0]) for g in grp])[:-1]
            T = np.concatenate([g[3] + o for g, o in zip(grp, offs)])
            pos = to_gl(P if pre is None else pre(P)).astype(np.float32)
            nrm = (N @ C.T); nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
            lo = np.minimum(lo, pos.min(0)); hi = np.maximum(hi, pos.max(0))
            itype = np.uint16 if len(pos) <= 65535 else np.uint32
            prims.append({"attributes": {"POSITION": b.accessor(pos, "VEC3", 34962, minmax=True),
                                         "NORMAL": b.accessor(nrm.astype(np.float32), "VEC3", 34962),
                                         "TEXCOORD_0": b.accessor(UV.astype(np.float32), "VEC2", 34962)},
                          "indices": b.accessor(T.astype(itype).ravel(), "SCALAR", 34963), "material": mat_id})
            tri_total += len(T); vert_total += len(pos)
        prims_total += len(prims)
        j["meshes"].append({"name": gm["name"], "primitives": prims})
        j["nodes"].append({"name": gm["name"], "mesh": len(j["meshes"]) - 1})
        j["scenes"][0]["nodes"].append(len(j["nodes"]) - 1)
    size = b.write(out_path)
    st.update({"triangles": tri_total, "vertices": vert_total, "materials": len({k[:2] for k in per_mat}),
               "material_slots_incl_blend_texture2": len(per_mat), "primitives": prims_total,
               "textures_embedded": len(tex_index), "glb_bytes": size,
               "bounds_m_gltf": [[round(float(x), 2) for x in lo], [round(float(x), 2) for x in hi]]})
    return st, mats.info
