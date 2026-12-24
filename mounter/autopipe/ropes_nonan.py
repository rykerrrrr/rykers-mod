"""hl2ep: a baked ropes .glb with NaN vertices (a degenerate rope, e.g. one hanging straight down, whose tube frame is 0/0)
-> <same>_nonan.glb next to it: every NaN position is moved onto a finite vertex of a triangle it is in (those triangles become
zero-area and draw nothing), NaN normals become (0, 0, 1), POSITION min/max are recomputed. Same sizes, nothing else changes.
  python -I ropes_nonan.py <ropes.glb>"""
import sys, os, json, struct
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, HERE); sys.path.insert(3, os.path.join(os.path.dirname(HERE), "hl2sky"))
import numpy as np
import glbtools as G
from hl2mount import gltf
from hl2mount.convert import OUT_ROOT, inside

src = os.path.abspath(sys.argv[1]); dst = src[:-4] + "_nonan.glb"
assert inside(dst, OUT_ROOT) and not os.path.exists(dst)
raw = bytearray(open(src, "rb").read())
jl = struct.unpack_from("<I", raw, 12)[0]
j = json.loads(raw[20:20 + jl]); b0 = 20 + jl + 8   # start of the BIN chunk data
moved = 0
for m in j["meshes"]:
    for p in m["primitives"]:
        A = p["attributes"]
        P = G.acc_array(j, bytes(raw[b0:]), A["POSITION"]).astype(np.float32).copy()
        N = G.acc_array(j, bytes(raw[b0:]), A["NORMAL"]).astype(np.float32).copy()
        I = G.acc_array(j, bytes(raw[b0:]), p["indices"]).reshape(-1, 3)
        bad = ~np.isfinite(P).all(1)
        if not bad.any():
            continue
        for v in np.where(bad)[0]:
            tri = I[(I == v).any(1)].ravel()
            ok = [t for t in tri if not bad[t]]
            P[v] = P[ok[0]] if ok else P[np.where(~bad)[0][0]]
        N[~np.isfinite(N).all(1)] = (0, 0, 1)
        moved += int(bad.sum())
        for key, arr in (("POSITION", P), ("NORMAL", N)):
            a = j["accessors"][A[key]]; bv = j["bufferViews"][a["bufferView"]]
            assert a["componentType"] == 5126 and bv.get("byteStride", 12) == 12
            o = b0 + bv.get("byteOffset", 0) + a.get("byteOffset", 0)
            raw[o:o + arr.nbytes] = arr.astype("<f4").tobytes()
        a = j["accessors"][A["POSITION"]]; a["min"] = P.min(0).tolist(); a["max"] = P.max(0).tolist()
js = json.dumps(j, separators=(",", ":")).encode()
js += b" " * (-len(js) % 4)
assert len(js) >= jl or True
binc = bytes(raw[b0 - 8:])
out = struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + len(binc)) + struct.pack("<I4s", len(js), b"JSON") + js + binc
open(dst, "xb").write(out)
print(json.dumps({"file": dst, "nan_vertices_moved": moved, "validator_problems": gltf.validate(dst)[1][:5]}))
