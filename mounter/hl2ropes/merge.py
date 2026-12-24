"""Join .glb files into one (same space, nothing moved): python -I merge.py <out.glb> <in1.glb> <in2.glb> ...
For today's test Vodka, which draws ONE mesh_file. Every list (accessors, views, images, samplers, textures, materials,
meshes, nodes, skins) is appended with its indices shifted; each input's scene roots go under one named node.
Writes only under the mounter's mount\\out (HL2-derived)."""
import json, os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(2, os.path.join(os.path.dirname(here), "mount"))
from hl2mount import gltf
from hl2mount.convert import OUT_ROOT, inside


def read(path):
    d = open(path, "rb").read()
    magic, ver, ln = struct.unpack_from("<4sII", d, 0)
    assert magic == b"glTF" and ver == 2, path
    jl, jt = struct.unpack_from("<I4s", d, 12)
    j = json.loads(d[20:20 + jl])
    p = 20 + jl
    b = b""
    if p < len(d):
        bl, bt = struct.unpack_from("<I4s", d, p)
        b = d[p + 8:p + 8 + bl]
    if any("uri" in x for x in j.get("buffers", [])) or len(j.get("buffers", [])) > 1:
        raise ValueError("%s: external or several buffers (not merged)" % path)
    return j, b


def merge(out, ins):
    J = {"asset": {"version": "2.0", "generator": "ropebake merge (Rykers mod, local only)"}, "scene": 0,
         "scenes": [{"nodes": []}], "nodes": [], "meshes": [], "materials": [], "accessors": [], "bufferViews": [],
         "buffers": [], "images": [], "samplers": [], "textures": [], "skins": []}
    BIN = bytearray()
    for path in ins:
        j, b = read(path)
        while len(BIN) % 4:
            BIN.append(0)
        base = len(BIN); BIN += b
        o = {k: len(J[k]) for k in ("nodes", "meshes", "materials", "accessors", "bufferViews", "images", "samplers",
                                     "textures", "skins")}
        for v in j.get("bufferViews", []):
            v = dict(v); v["buffer"] = 0; v["byteOffset"] = v.get("byteOffset", 0) + base; J["bufferViews"].append(v)
        for a in j.get("accessors", []):
            a = dict(a)
            if "bufferView" in a:
                a["bufferView"] += o["bufferViews"]
            J["accessors"].append(a)
        for im in j.get("images", []):
            im = dict(im); im["bufferView"] += o["bufferViews"]; J["images"].append(im)
        J["samplers"] += j.get("samplers", [])
        for t in j.get("textures", []):
            t = dict(t); t["source"] += o["images"]
            if "sampler" in t:
                t["sampler"] += o["samplers"]
            J["textures"].append(t)

        def fix_tex(m):
            if isinstance(m, dict):
                for k, v in m.items():
                    if k.endswith("Texture") and isinstance(v, dict) and "index" in v:
                        v["index"] += o["textures"]
                    else:
                        fix_tex(v)
        for m in j.get("materials", []):
            m = json.loads(json.dumps(m)); fix_tex(m); J["materials"].append(m)
        for me in j.get("meshes", []):
            me = json.loads(json.dumps(me))
            for pr in me["primitives"]:
                pr["attributes"] = {k: v + o["accessors"] for k, v in pr["attributes"].items()}
                if "indices" in pr:
                    pr["indices"] += o["accessors"]
                if "material" in pr:
                    pr["material"] += o["materials"]
                for tg in pr.get("targets", []):
                    for k in tg:
                        tg[k] += o["accessors"]
            J["meshes"].append(me)
        for n in j.get("nodes", []):
            n = dict(n)
            if "mesh" in n:
                n["mesh"] += o["meshes"]
            if "skin" in n:
                n["skin"] += o["skins"]
            if "children" in n:
                n["children"] = [c + o["nodes"] for c in n["children"]]
            J["nodes"].append(n)
        for s in j.get("skins", []):
            s = dict(s); s["joints"] = [x + o["nodes"] for x in s["joints"]]
            if "inverseBindMatrices" in s:
                s["inverseBindMatrices"] += o["accessors"]
            J["skins"].append(s)
        roots = j["scenes"][j.get("scene", 0)]["nodes"]
        J["nodes"].append({"name": os.path.basename(path), "children": [r + o["nodes"] for r in roots]})
        J["scenes"][0]["nodes"].append(len(J["nodes"]) - 1)
    for k in ("images", "samplers", "textures", "skins", "materials"):
        if not J[k]:
            del J[k]
    while len(BIN) % 4:
        BIN.append(0)
    J["buffers"] = [{"byteLength": len(BIN)}]
    js = json.dumps(J, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    with open(out, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(BIN)))
        f.write(struct.pack("<I4s", len(js), b"JSON")); f.write(js)
        f.write(struct.pack("<I4s", len(BIN), b"BIN\0")); f.write(BIN)
    return gltf.validate(out)


if __name__ == "__main__":
    out, ins = os.path.abspath(sys.argv[1]), sys.argv[2:]
    if not inside(out, OUT_ROOT):
        sys.exit("refusing to write outside %s" % OUT_ROOT)
    summ, probs = merge(out, ins)
    parts = [gltf.validate(p)[0] for p in ins]
    print("merged", out)
    for p, s in zip(ins, parts):
        print("  in  %-60s tris %8d verts %8d textures %4d bytes %d" % (os.path.basename(p), s["triangles"], s["vertices"], s["textures"], s["bytes"]))
    print("  out %-60s tris %8d verts %8d textures %4d bytes %d" % (os.path.basename(out), summ["triangles"], summ["vertices"], summ["textures"], summ["bytes"]))
    print("  sums match:", summ["triangles"] == sum(s["triangles"] for s in parts) and summ["vertices"] == sum(s["vertices"] for s in parts)
          and summ["textures"] == sum(s["textures"] for s in parts), "validator problems:", probs)
