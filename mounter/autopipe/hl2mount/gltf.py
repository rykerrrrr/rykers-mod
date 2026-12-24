"""Binary glTF 2.0 (.glb) writer and validator. Our own small code, no libraries beyond numpy."""
import json, struct
import numpy as np

FLOAT, UBYTE, USHORT, UINT = 5126, 5121, 5123, 5125
NCOMP = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
CSIZE = {5120: 1, 5121: 1, 5122: 2, 5123: 2, 5125: 4, 5126: 4}


class Builder:
    def __init__(self):
        self.bin = bytearray()
        self.j = {"asset": {"version": "2.0", "generator": "hl2mount (Rykers mod, local only)"},
                  "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [],
                  "accessors": [], "bufferViews": [], "buffers": []}
        self.late = []   # pictures still being packed: their place in the file is known at the next thing written

    def _late(self):
        for bv, f in self.late:
            data = f.result()
            self.bin += bytes(-len(self.bin) % 4)
            bv["byteOffset"], bv["byteLength"] = len(self.bin), len(data)
            self.bin += data
        self.late = []

    def _view(self, data, target=None):
        if hasattr(data, "result"):
            self.j["bufferViews"].append({"buffer": 0, "byteOffset": 0, "byteLength": 0})
            self.late.append((self.j["bufferViews"][-1], data))
            if len(self.late) > 24:   # no heap of unpacked pictures in memory
                self._late()
            return len(self.j["bufferViews"]) - 1
        self._late()
        while len(self.bin) % 4:
            self.bin.append(0)
        bv = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)}
        if target:
            bv["target"] = target
        self.bin += data
        self.j["bufferViews"].append(bv)
        return len(self.j["bufferViews"]) - 1

    def accessor(self, arr, typ, target=None, minmax=False, normalized=False):
        arr = np.ascontiguousarray(arr)
        ctype = {np.dtype("float32"): FLOAT, np.dtype("uint8"): UBYTE,
                 np.dtype("uint16"): USHORT, np.dtype("uint32"): UINT}[arr.dtype]
        acc = {"bufferView": self._view(arr.tobytes(), target), "componentType": ctype,
               "count": int(arr.shape[0]), "type": typ}
        if normalized:
            acc["normalized"] = True
        if minmax:
            a = arr.reshape(arr.shape[0], -1)
            acc["min"] = [float(x) for x in a.min(0)]
            acc["max"] = [float(x) for x in a.max(0)]
        self.j["accessors"].append(acc)
        return len(self.j["accessors"]) - 1

    def image(self, png, name, clamp=False):
        j = self.j
        j.setdefault("images", []).append({"name": name, "mimeType": "image/png", "bufferView": self._view(png)})
        wrap = 33071 if clamp else 10497  # CLAMP_TO_EDGE for the projected iris, REPEAT for everything else
        samplers = j.setdefault("samplers", [])
        for si, s in enumerate(samplers):
            if s["wrapS"] == wrap:
                break
        else:
            samplers.append({"magFilter": 9729, "minFilter": 9987, "wrapS": wrap, "wrapT": wrap})
            si = len(samplers) - 1
        j.setdefault("textures", []).append({"sampler": si, "source": len(j["images"]) - 1})
        return len(j["textures"]) - 1

    def write(self, path):
        self._late()
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["buffers"] = [{"byteLength": len(self.bin)}]
        for k in ("materials",):
            if not self.j[k]:
                del self.j[k]
        js = json.dumps(self.j, separators=(",", ":")).encode()
        js += b" " * (-len(js) % 4)
        total = 12 + 8 + len(js) + 8 + len(self.bin)
        with open(path, "wb") as f:
            f.write(struct.pack("<4sII", b"glTF", 2, total))
            f.write(struct.pack("<I4s", len(js), b"JSON")); f.write(js)
            f.write(struct.pack("<I4s", len(self.bin), b"BIN\0")); f.write(self.bin)
        return total


def validate(path):
    """Re-read a .glb and check header, chunks, views, accessors and indices. Returns (summary dict, problems)."""
    probs = []
    data = open(path, "rb").read()
    magic, ver, length = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF": probs.append("bad magic")
    if ver != 2: probs.append("version %d" % ver)
    if length != len(data): probs.append("length field %d != file %d" % (length, len(data)))
    jl, jt = struct.unpack_from("<I4s", data, 12)
    if jt != b"JSON": probs.append("first chunk not JSON")
    j = json.loads(data[20:20 + jl])
    p = 20 + jl
    binc = b""
    if p < len(data):
        bl, bt = struct.unpack_from("<I4s", data, p)
        if bt != b"BIN\0": probs.append("second chunk not BIN")
        binc = memoryview(data)[p + 8:p + 8 + bl]   # hl2ws: no copy (a 150 MB map went over the 1 GB cap)
        if len(binc) != bl: probs.append("BIN chunk short")
    bufs = j.get("buffers", [])
    if bufs and bufs[0]["byteLength"] > len(binc): probs.append("buffer larger than BIN chunk")
    views = j.get("bufferViews", [])
    for i, v in enumerate(views):
        if v["byteOffset"] + v["byteLength"] > len(binc): probs.append("bufferView %d out of range" % i)
    accs = j.get("accessors", [])

    def read_acc(i):
        a = accs[i]; v = views[a["bufferView"]]
        n = NCOMP[a["type"]]; cs = CSIZE[a["componentType"]]
        stride = v.get("byteStride", n * cs)
        need = a.get("byteOffset", 0) + stride * (a["count"] - 1) + n * cs
        if need > v["byteLength"]:
            probs.append("accessor %d runs past its bufferView" % i); return None
        dt = {5126: "<f4", 5121: "u1", 5123: "<u2", 5125: "<u4", 5120: "i1", 5122: "<i2"}[a["componentType"]]
        return np.frombuffer(binc, dt, a["count"] * n, v["byteOffset"] + a.get("byteOffset", 0)).reshape(a["count"], n)

    tris = verts = 0
    for mi, m in enumerate(j.get("meshes", [])):
        for pi, pr in enumerate(m["primitives"]):
            at = pr["attributes"]
            pos = read_acc(at["POSITION"])
            if pos is None: continue
            nv = len(pos); verts += nv
            a = accs[at["POSITION"]]
            if "min" not in a or "max" not in a: probs.append("POSITION without min/max")
            elif not (np.allclose(pos.min(0), a["min"], atol=1e-5) and np.allclose(pos.max(0), a["max"], atol=1e-5)):
                probs.append("mesh %d prim %d: POSITION min/max wrong" % (mi, pi))
            for k, acc in at.items():
                if accs[acc]["count"] != nv: probs.append("mesh %d prim %d: %s count %d != %d" % (mi, pi, k, accs[acc]["count"], nv))
                arr = read_acc(acc)
                if arr is not None and arr.dtype.kind == "f" and not np.isfinite(arr).all():
                    probs.append("mesh %d prim %d: %s has NaN/inf" % (mi, pi, k))
            if "NORMAL" in at:
                nr = read_acc(at["NORMAL"])
                if nr is not None and np.abs(np.linalg.norm(nr, axis=1) - 1).max() > 1e-3:
                    probs.append("mesh %d prim %d: normals not unit length" % (mi, pi))
            if "WEIGHTS_0" in at:
                w = read_acc(at["WEIGHTS_0"])
                if w is not None and np.abs(w.sum(1) - 1).max() > 1e-3: probs.append("weights do not sum to 1")
            if "indices" in pr:
                ix = read_acc(pr["indices"])
                if ix is not None:
                    if ix.max() >= nv: probs.append("mesh %d prim %d: index out of range" % (mi, pi))
                    if len(ix) % 3: probs.append("index count not a multiple of 3")
                    tris += len(ix) // 3
            if "material" in pr and pr["material"] >= len(j.get("materials", [])): probs.append("bad material index")
    joints = 0
    for s in j.get("skins", []):
        joints += len(s["joints"])
        if "inverseBindMatrices" in s:
            ibm = read_acc(s["inverseBindMatrices"])
            if ibm is not None and len(ibm) != len(s["joints"]): probs.append("IBM count != joints")
        for pr in (pr for m in j["meshes"] for pr in m["primitives"]):
            if "JOINTS_0" in pr["attributes"]:
                jj = read_acc(pr["attributes"]["JOINTS_0"])
                if jj is not None and jj.max() >= len(s["joints"]): probs.append("JOINTS_0 index past joint count")
    for t in j.get("textures", []):
        if t["source"] >= len(j.get("images", [])): probs.append("texture points at missing image")
    for im in j.get("images", []):
        v = views[im["bufferView"]]
        if binc[v["byteOffset"]:v["byteOffset"] + 8] != b"\x89PNG\r\n\x1a\n": probs.append("image %s is not PNG" % im.get("name"))
    summ = {"meshes": len(j.get("meshes", [])), "primitives": sum(len(m["primitives"]) for m in j.get("meshes", [])),
            "triangles": tris, "vertices": verts, "materials": len(j.get("materials", [])),
            "textures": len(j.get("textures", [])), "joints": joints, "bytes": len(data)}
    return summ, probs
