"""Small .glb helpers for hl2sky: read, merge (textures deduplicated by content), and count what Vodka's test reader
would put on the card (same walk as the map drawer's glb reader: scene roots -> nodes with their
parents' transforms -> every placed primitive copied; textures decoded once per glTF image; RGBA8 + full mip chain;
32-byte vertices, 4-byte indices)."""
import json, struct, hashlib, sys, os
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(3, os.path.join(os.path.dirname(here), "mount"))
from hl2mount import gltf


def read_glb(path):
    d = open(path, "rb").read()
    jl, = struct.unpack_from("<I", d, 12)
    j = json.loads(d[20:20 + jl])
    p = 20 + jl
    bl, = struct.unpack_from("<I", d, p)
    return j, d[p + 8:p + 8 + bl]


def view_bytes(j, binc, vi):
    v = j["bufferViews"][vi]
    return binc[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]


def acc_array(j, binc, ai):
    a = j["accessors"][ai]
    v = j["bufferViews"][a["bufferView"]]
    n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
    dt = {5126: "<f4", 5121: "u1", 5123: "<u2", 5125: "<u4"}[a["componentType"]]
    return np.frombuffer(binc, dt, a["count"] * n, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(a["count"], n)


def png_size(b):
    return struct.unpack(">II", b[16:24])


def mip_bytes(w, h):
    t = w * h * 4
    while w > 1 or h > 1:
        w, h = max(w // 2, 1), max(h // 2, 1)
        t += w * h * 4
    return t


def quat_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def node_matrix(nd):
    M = np.eye(4)
    if "matrix" in nd:
        return np.array(nd["matrix"], float).reshape(4, 4).T
    if "scale" in nd:
        M = np.diag(list(nd["scale"]) + [1.0]) @ M
    if "rotation" in nd:
        R = np.eye(4); R[:3, :3] = quat_mat(nd["rotation"]); M = R @ M
    if "translation" in nd:
        T = np.eye(4); T[:3, 3] = nd["translation"]; M = T @ M
    return M


def placed(j):
    """(mesh index, 4x4 node-to-root) for every node with a mesh, from the scene's roots (as Vodka walks them)."""
    roots = j["scenes"][j.get("scene", 0)]["nodes"]
    out, stack = [], [(r, np.eye(4)) for r in reversed(roots)]
    while stack:
        n, P = stack.pop()
        nd = j["nodes"][n]
        M = P @ node_matrix(nd)
        if "mesh" in nd:
            out.append((nd["mesh"], M))
        for c in reversed(nd.get("children", [])):
            stack.append((c, M))
    return out


def vodka_numbers(path, want_tris=False):
    """What Vodka's test reader would load from this file: vertices, triangles, draws (submeshes), textures, GPU MB
    (MiB, as Vodka logs it), bounds in glTF metres; optionally every placed triangle's corners (glTF metres) + a label."""
    j, binc = read_glb(path)
    verts = idx = draws = 0
    imgs = set()
    lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
    tris, labels = [], []
    for mi, M in placed(j):
        m = j["meshes"][mi]
        for p in m["primitives"]:
            if p.get("mode", 4) != 4 or "POSITION" not in p["attributes"]:
                continue
            P = acc_array(j, binc, p["attributes"]["POSITION"]).astype(np.float64)
            W = P @ M[:3, :3].T + M[:3, 3]
            I = acc_array(j, binc, p["indices"]).ravel() if "indices" in p else np.arange(len(P))
            verts += len(P); idx += len(I)
            if len(I):
                draws += 1
            lo = np.minimum(lo, W.min(0)); hi = np.maximum(hi, W.max(0))
            if "material" in p:
                bt = j["materials"][p["material"]].get("pbrMetallicRoughness", {}).get("baseColorTexture")
                if bt is not None:
                    imgs.add(j["textures"][bt["index"]]["source"])
            if want_tris and len(I):
                tris.append(W[I.reshape(-1, 3)])
                labels.append((m.get("name", "?"), j["materials"][p["material"]]["name"] if "material" in p else "-", len(I) // 3))
    tex = 0
    sizes = []
    for i in imgs:
        w, h = png_size(bytes(view_bytes(j, binc, j["images"][i]["bufferView"])))
        tex += mip_bytes(w, h); sizes.append((w, h))
    r = {"vertices": verts, "triangles": idx // 3, "draws": draws, "textures": len(imgs),
         "texture_mb": round(tex / 1048576, 1), "geometry_mb": round((verts * 32 + idx * 4) / 1048576, 1),
         "gpu_mb_vodka": round((verts * 32 + idx * 4 + tex) / 1048576, 1),
         "bounds_gltf_m": [[round(float(x), 2) for x in lo], [round(float(x), 2) for x in hi]],
         "file_mb": round(os.path.getsize(path) / 1e6, 1),
         "texture_sizes": dict(sorted({"%dx%d" % s: sizes.count(s) for s in set(sizes)}.items(), key=lambda kv: -kv[1]))}
    if want_tris:
        return r, tris, labels
    return r


class Merger:
    """Copy meshes from several .glb files into one; materials copied per (source, material), textures by sha1."""

    def __init__(self, mat_hook=None):
        self.b = gltf.Builder(); self.J = self.b.j
        self.tex_of, self.mat_of, self.mesh_of = {}, {}, {}
        self.src = {}
        self.mat_hook = mat_hook   # f(label, material dict, png bytes or None) -> material dict (may set its own texture)

    def add_source(self, label, path):
        self.src[label] = read_glb(path)

    def texture(self, png, name):
        h = hashlib.sha1(png).hexdigest()
        if h not in self.tex_of:
            self.tex_of[h] = self.b.image(png, name)
        return self.tex_of[h]

    def copy_mesh(self, label, mi, bake=None):
        """bake: optional 4x4 applied to positions/normals (so the result needs no node transform)."""
        key = (label, mi, None if bake is None else bake.tobytes())
        if key in self.mesh_of:
            return self.mesh_of[key]
        j, binc = self.src[label]
        m = j["meshes"][mi]
        prims = []
        for p in m["primitives"]:
            at = {}
            for k in ("POSITION", "NORMAL", "TEXCOORD_0"):
                if k in p["attributes"]:
                    a = acc_array(j, binc, p["attributes"][k]).astype(np.float64)
                    if bake is not None and k == "POSITION":
                        a = a @ bake[:3, :3].T + bake[:3, 3]
                    elif bake is not None and k == "NORMAL":
                        a = a @ np.linalg.inv(bake[:3, :3])
                        a /= np.maximum(np.linalg.norm(a, axis=1, keepdims=True), 1e-12)
                    a = a.astype(np.float32)
                    at[k] = self.b.accessor(a, {2: "VEC2", 3: "VEC3"}[a.shape[1]], 34962, minmax=(k == "POSITION"))
            idx = acc_array(j, binc, p["indices"]).ravel()
            if bake is not None and np.linalg.det(bake[:3, :3]) < 0:
                idx = idx.reshape(-1, 3)[:, ::-1].ravel()
            idx = np.ascontiguousarray(idx.astype(np.uint16 if idx.max() < 65535 else np.uint32))
            pr = {"attributes": at, "indices": self.b.accessor(idx, "SCALAR", 34963)}
            if "material" in p:
                pr["material"] = self.material(label, p["material"])
            prims.append(pr)
        self.J["meshes"].append({"name": m.get("name", label), "primitives": prims})
        self.mesh_of[key] = len(self.J["meshes"]) - 1
        return self.mesh_of[key]

    def material(self, label, mi):
        mk = (label, mi)
        if mk not in self.mat_of:
            j, binc = self.src[label]
            gm = json.loads(json.dumps(j["materials"][mi]))
            bt = gm.get("pbrMetallicRoughness", {}).get("baseColorTexture")
            png = None
            if bt is not None:
                im = j["images"][j["textures"][bt["index"]]["source"]]
                png = bytes(view_bytes(j, binc, im["bufferView"]))
                bt["index"] = self.texture(png, im.get("name", "tex"))
            if self.mat_hook:
                gm = self.mat_hook(self, label, gm, png)
            self.J["materials"].append(gm)
            self.mat_of[mk] = len(self.J["materials"]) - 1
        return self.mat_of[mk]

    def mesh_from_arrays(self, name, prims):
        """prims: [(label, source material index or None, pos (n,3), nrm (n,3), uv (n,2), tri (m,3))] -> new mesh."""
        out = []
        for label, mi, P, N, UV, T in prims:
            if not len(T):
                continue
            T = np.asarray(T).ravel()
            pr = {"attributes": {"POSITION": self.b.accessor(np.asarray(P, np.float32), "VEC3", 34962, minmax=True),
                                 "NORMAL": self.b.accessor(np.asarray(N, np.float32), "VEC3", 34962),
                                 "TEXCOORD_0": self.b.accessor(np.asarray(UV, np.float32), "VEC2", 34962)},
                  "indices": self.b.accessor(np.ascontiguousarray(T.astype(np.uint16 if T.max() < 65535 else np.uint32)), "SCALAR", 34963)}
            if mi is not None:
                pr["material"] = self.material(label, mi)
            out.append(pr)
        if not out:
            return None
        self.J["meshes"].append({"name": name, "primitives": out})
        return len(self.J["meshes"]) - 1

    def node(self, nd, parent=None):
        self.J["nodes"].append(nd)
        k = len(self.J["nodes"]) - 1
        if parent is None:
            self.J["scenes"][0]["nodes"].append(k)
        else:
            self.J["nodes"][parent].setdefault("children", []).append(k)
        return k

    def copy_scene(self, label, parent=None, root_trs=None, name=None):
        """Every root of a source file's scene (with its node tree) under one new node (optional TRS on it)."""
        j, _ = self.src[label]
        top = self.node(dict({"name": name or label}, **(root_trs or {})), parent)

        def walk(n, par):
            nd = j["nodes"][n]
            # a skinned mesh node's own transform is ignored by glTF (and dropped by finish.py): keep only its name
            new = {k: nd[k] for k in ("name", "translation", "rotation", "scale", "matrix") if k in nd and ("skin" not in nd or k == "name")}
            if "mesh" in nd:
                new["mesh"] = self.copy_mesh(label, nd["mesh"])
            k = self.node(new, par)
            for c in nd.get("children", []):
                walk(c, k)
        for r in j["scenes"][j.get("scene", 0)]["nodes"]:
            walk(r, top)
        return top

    def write(self, path):
        return self.b.write(path)
