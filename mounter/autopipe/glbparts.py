"""The last touch on a map's glb (LIVING-MAPS.md 2.1): every "part:<id>" node becomes a top node of the scene, and every "variant:<id>:<skin>"
node leaves the scene and is named in the root extras. Only the JSON chunk changes; the geometry and pictures are copied as they are.
  python -I glbparts.py <map.glb> [<new.glb>]   in place, or as a new file
  python -I glbparts.py --list <map.glb>    the part ids in it"""
import json, os, re, shutil, struct, sys
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80

PART, VAR = re.compile(r"part:(\d+)$"), re.compile(r"variant:(\d+):(\d+)$")
TRS = ("translation", "rotation", "scale", "matrix")
STILL = {"translation": [0, 0, 0], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1], "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}


def head(path):
    """-> the JSON, where the rest of the file starts"""
    with open(path, "rb") as f:
        magic, ver, _, n, kind = struct.unpack("<4sIII4s", f.read(20))
        if magic != b"glTF" or ver != 2 or kind != b"JSON":
            raise ValueError("not a glb 2 file: " + path)
        return json.loads(f.read(n)), 20 + n


def part_ids(j, drawn=False):
    """ids in the scene -> node index (the top nodes only); drawn: only those that hold a mesh"""
    out = {}
    for n in j["scenes"][j.get("scene", 0)]["nodes"]:
        m = PART.match(j["nodes"][n].get("name", ""))
        if m and not (drawn and not {"children", "mesh"} & set(j["nodes"][n])):
            out[int(m.group(1))] = n
    return out


def lift(j, ids=()):
    """ids: every part id of the map; one that draws nothing (a brush without faces, an invisible prop) gets an empty node"""
    nodes, sc = j["nodes"], j["scenes"][j.get("scene", 0)]
    tops, variants = [], {}

    def walk(n, moved):
        nd = nodes[n]; nm = nd.get("name", "")
        m, v = PART.match(nm), VAR.match(nm)
        if m or v:
            if moved:
                raise ValueError("%s sits under a moved node" % nm)
            if m:
                tops.append(n)
            else:
                variants.setdefault(v.group(1), {})[v.group(2)] = n
            return False
        moved = moved or any(k in nd and list(nd[k]) != STILL[k] for k in TRS)
        if nd.get("children"):
            nd["children"] = [c for c in nd["children"] if walk(c, moved)]
            if not nd["children"]:
                del nd["children"]
        return True
    sys.setrecursionlimit(10000)
    rest = [n for n in sc["nodes"] if walk(n, False)]
    names = [nodes[n]["name"] for n in tops]
    if len(set(names)) != len(names):
        raise ValueError("a part is in the file twice")
    old = ((j.get("extras") or {}).get("rykers_parts") or {}).get("variants") or {}   # run twice: the same file again
    for p, d in old.items():
        variants.setdefault(p, {}).update({k: v for k, v in d.items() if k not in variants.get(p, {})})
    have = {int(nodes[n]["name"][5:]) for n in tops}
    for i in sorted(set(ids) - have):
        nodes.append({"name": "part:%d" % i}); tops.append(len(nodes) - 1)
    sc["nodes"] = rest + sorted(tops, key=lambda n: int(nodes[n]["name"][5:]))
    if tops or variants:
        j.setdefault("extras", {})["rykers_parts"] = {"version": 1, "variants": variants}
    return {"parts": len(tops), "drawn": sum("children" in nodes[n] or "mesh" in nodes[n] for n in tops), "variants": sum(len(v) for v in variants.values())}


def finish(path, out=None, ids=()):
    out = out or path
    j, at = head(path)
    r = lift(j, ids)
    js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
    tmp = out + ".tmp"
    with open(path, "rb") as f, open(tmp, "wb") as o:
        f.seek(0, 2); rest = f.tell() - at; f.seek(at)
        o.write(struct.pack("<4sII", b"glTF", 2, 20 + len(js) + rest) + struct.pack("<I4s", len(js), b"JSON") + js)
        shutil.copyfileobj(f, o, 1 << 22)
    os.replace(tmp, out)
    return r


def only_parts(path, out):
    """A glb with nothing but the part and variant nodes (and what they use): the "main" file of a map whose rest is cut into cells (8.2)"""
    j, at = head(path); at += 8
    keep = list(part_ids(j).values()); var = ((j.get("extras") or {}).get("rykers_parts") or {}).get("variants", {})
    N, M, A, V, X, I, S, T = ({} for _ in range(8)); o = {k: [] for k in ("nodes", "meshes", "accessors", "bufferViews", "materials", "images", "samplers", "textures")}
    body = []; size = 0

    def put(tab, kind, i, fix):
        if i not in tab:
            tab[i] = len(o[kind]); o[kind].append(None); o[kind][tab[i]] = fix(json.loads(json.dumps(j[kind][i])))
        return tab[i]

    def view(v):
        nonlocal size
        f.seek(at + v.get("byteOffset", 0)); b = f.read(v["byteLength"]); b += b"\0" * (-len(b) % 4)
        v["byteOffset"] = size; v["buffer"] = 0; body.append(b); size += len(b); return v

    def acc(a):
        if "bufferView" in a: a["bufferView"] = put(V, "bufferViews", a["bufferView"], view)
        return a

    def image(a):
        if "bufferView" in a: a["bufferView"] = put(V, "bufferViews", a["bufferView"], view)
        return a

    def tex(t):
        if "source" in t: t["source"] = put(I, "images", t["source"], image)
        if "sampler" in t: t["sampler"] = put(S, "samplers", t["sampler"], lambda s: s)
        return t

    def mat(m):
        def walk(d):
            for k, v in d.items():
                if isinstance(v, dict):
                    if k.endswith("Texture") and "index" in v: v["index"] = put(T, "textures", v["index"], tex)
                    walk(v)
        walk(m); return m

    def mesh(m):
        for p in m["primitives"]:
            p["attributes"] = {k: put(A, "accessors", v, acc) for k, v in p["attributes"].items()}
            if "indices" in p: p["indices"] = put(A, "accessors", p["indices"], acc)
            if "material" in p: p["material"] = put(X, "materials", p["material"], mat)
        return m

    def node(n):
        if "mesh" in n: n["mesh"] = put(M, "meshes", n["mesh"], mesh)
        if "children" in n: n["children"] = [put(N, "nodes", c, node) for c in n["children"]]
        return n
    with open(path, "rb") as f:
        roots = [put(N, "nodes", n, node) for n in keep]
        var = {p: {s: put(N, "nodes", n, node) for s, n in d.items()} for p, d in var.items()}
    more = {k: v for k, v in (j.get("extras") or {}).items() if k == "rykers_breaks"}   # which piece is which (breaks.py)
    g = {"asset": j["asset"], "scene": 0, "scenes": [{"nodes": roots}], "extras": {"rykers_parts": {"version": 1, "variants": var}, **more}, **{k: v for k, v in o.items() if v}}
    if size: g["buffers"] = [{"byteLength": size}]
    for k in ("extensionsUsed", "extensionsRequired"):
        if k in j: g[k] = j[k]
    js = json.dumps(g, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4)
    with open(out + ".tmp", "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 20 + len(js) + (8 + size if size else 0)) + struct.pack("<I4s", len(js), b"JSON") + js)
        if size:
            f.write(struct.pack("<I4s", size, b"BIN\0")); f.writelines(body)
    os.replace(out + ".tmp", out)
    return {"parts": len(roots), "bytes": 20 + len(js) + size}


if __name__ == "__main__":
    if sys.argv[1] == "--list":
        print(sorted(part_ids(head(sys.argv[2])[0])))
    else:
        print(json.dumps(finish(*sys.argv[1:3])))
