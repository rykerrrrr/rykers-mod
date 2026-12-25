"""critic: re-checks a .glb against Vodka's reader rules (its glb and png readers),
written independently of the converter. Prints OK/FAIL, triangles, vertices, draws, gpu MiB (Mesh::gpu_bytes), GTA bbox.
Usage: python -I vcheck.py [--budget MB] [--at x,y,z] a.glb [b.glb ...]"""
import sys, json, struct, zlib, math
import numpy as np
import ctypes, os
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__)))
import drawlimits
ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)  # below normal

LIM = drawlimits.LIM
SIG = b"\x89PNG\r\n\x1a\n"


def png_check(bts, max_side):
    if not bts.startswith(SIG):
        return "not png"
    at = 8; hdr = None; idat = []; ended = False; pal = 0
    while at < len(bts):
        ln = struct.unpack_from(">I", bts, at)[0]; kind = bts[at + 4:at + 8]; data = bts[at + 8:at + 8 + ln]
        if at + 12 + ln > len(bts):
            return "chunk past end"
        if kind == b"IHDR":
            if ln != 13 or hdr: return "bad IHDR"
            w, h, depth, color, comp, filt, inter = struct.unpack(">IIBBBBB", data)
            if w == 0 or h == 0 or w > max_side or h > max_side: return "size %dx%d" % (w, h)
            if depth != 8: return "depth %d" % depth
            if comp or filt: return "comp/filter"
            if inter: return "interlaced"
            if color not in (0, 2, 3, 4, 6): return "colour %d" % color
            hdr = (w, h, color)
        elif kind == b"PLTE":
            if ln % 3 or ln > 768: return "bad palette"
            pal = ln // 3
        elif kind == b"IDAT":
            if not hdr: return "IDAT before IHDR"
            idat.append(data)
        elif kind == b"IEND":
            ended = True; break
        elif not (kind[0] & 0x20):
            return "critical chunk %r" % kind
        at += 12 + ln
    if not hdr: return "no IHDR"
    if not ended: return "no IEND"
    w, h, color = hdr
    if color == 3 and not pal: return "palette missing"
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    stride = w * ch
    try:
        raw = zlib.decompress(b"".join(idat))
    except Exception as e:
        return "inflate %s" % e
    if len(raw) < (stride + 1) * h:  # zlib_rs decompress_slice into an exact buffer: shorter fails
        return "inflate short %d < %d" % (len(raw), (stride + 1) * h)
    if len(raw) > (stride + 1) * h:
        return "inflate long (buffer too small in Vodka) %d > %d" % (len(raw), (stride + 1) * h)
    f = np.frombuffer(raw, np.uint8)[::stride + 1][:h]
    if f.max() > 4: return "filter type %d" % f.max()
    return (w, h)


def check(path, budget_mb, at):
    errs = []
    d = open(path, "rb").read()
    if len(d) > LIM["file_bytes"]: errs.append("file too big")
    if d[:4] != b"glTF" or struct.unpack_from("<I", d, 4)[0] != 2: return ["magic/version"], {}
    total = struct.unpack_from("<I", d, 8)[0]
    if total > len(d) or total < 20: return ["header length"], {}
    d = d[:total]
    jl, jt = struct.unpack_from("<II", d, 12)
    if jt != 0x4E4F534A: return ["first chunk not JSON"], {}
    j = json.loads(d[20:20 + jl])
    nx = 20 + jl; b = b""
    if nx + 8 <= len(d):
        bl, bt = struct.unpack_from("<II", d, nx)
        if bt == 0x004E4942:
            b = d[nx + 8:nx + 8 + bl]
            if len(b) != bl: errs.append("bin past end")
    if any("uri" in x for x in j.get("buffers", [])): errs.append("buffer uri")

    def view(i):
        v = j["bufferViews"][i]
        if v.get("buffer", None) != 0: raise ValueError("second buffer")
        o = v.get("byteOffset", 0); ln = v["byteLength"]
        if o + ln > len(b): raise ValueError("view %d outside bin" % i)
        s = v.get("byteStride")
        if s is not None and not (4 <= s <= 252 and s % 4 == 0): raise ValueError("bad stride")
        return o, ln, s

    def floats(i, comps, mx):
        a = j["accessors"][i]
        if "sparse" in a: raise ValueError("sparse")
        cnt = a["count"]
        if cnt > mx: raise ValueError("accessor %d count %d > %d" % (i, cnt, mx))
        if a["type"] != {2: "VEC2", 3: "VEC3"}.get(comps, "VEC4"): raise ValueError("accessor %d type" % i)
        ct = a["componentType"]; nrm = a.get("normalized", False)
        if ct == 5126: dt = np.dtype("<f4")
        elif ct == 5121 and nrm: dt = np.dtype("u1")
        elif ct == 5123 and nrm: dt = np.dtype("<u2")
        else: raise ValueError("accessor %d componentType %d" % (i, ct))
        o, ln, s = view(a["bufferView"]); off = a.get("byteOffset", 0)
        el = dt.itemsize * comps; s = s or el
        if cnt and off + (cnt - 1) * s + el > ln: raise ValueError("accessor %d outside view" % i)
        if s == el:
            arr = np.frombuffer(b, dt, cnt * comps, o + off).reshape(cnt, comps)
        else:
            raw = np.frombuffer(b, np.uint8, (cnt - 1) * s + el, o + off)
            arr = np.lib.stride_tricks.as_strided(raw, (cnt, el), (s, 1)).copy().view(dt).reshape(cnt, comps)
        arr = arr.astype(np.float64)
        if dt.kind == "u": arr /= np.iinfo(dt).max
        if not np.isfinite(arr).all(): raise ValueError("accessor %d not finite" % i)
        return arr

    def indices(i, mx):
        a = j["accessors"][i]
        if "sparse" in a or a["type"] != "SCALAR": raise ValueError("index accessor %d" % i)
        cnt = a["count"]
        if cnt > mx: raise ValueError("indices %d > %d" % (cnt, mx))
        dt = {5121: np.dtype("u1"), 5123: np.dtype("<u2"), 5125: np.dtype("<u4")}.get(a["componentType"])
        if dt is None: raise ValueError("index type")
        o, ln, s = view(a["bufferView"]); off = a.get("byteOffset", 0); s = s or dt.itemsize
        if cnt and off + (cnt - 1) * s + dt.itemsize > ln: raise ValueError("index accessor outside view")
        if s != dt.itemsize: raise ValueError("strided indices (critic does not read)")
        return np.frombuffer(b, dt, cnt, o + off).astype(np.int64)

    def nmat(n):
        if "matrix" in n: return np.array(n["matrix"], float).reshape(4, 4).T
        t = n.get("translation", [0, 0, 0]); x, y, z, w = n.get("rotation", [0, 0, 0, 1]); s = n.get("scale", [1, 1, 1])
        r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                      [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                      [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        m = np.eye(4); m[:3, :3] = r * np.array(s)[None, :]; m[:3, 3] = t
        return m

    st = dict(tris=0, verts=0, draws=0, textures=0, alpha={}, bbox=None)
    try:
        # everything the drawer reads, not the colours alone: each picture once for each use
        def head(i):
            o, ln, s = view(j["images"][i]["bufferView"]); return struct.unpack_from(">II", b, o + 16) + (b[o + 25],)
        cn = drawlimits.numbers(j, head, len(d)); no = drawlimits.refused(cn)
        if no: raise ValueError("; ".join(no))
        nodes = j.get("nodes", [])
        if "scenes" in j:
            roots = j["scenes"][j.get("scene", 0)].get("nodes", [])
        else:
            ch = {c for n in nodes for c in n.get("children", [])}
            roots = [i for i in range(len(nodes)) if i not in ch]
        stack = [(r, np.eye(4), 0) for r in reversed(roots)]
        placed = []; visited = 0
        while stack:
            n, par, dep = stack.pop(); visited += 1
            if visited > LIM["nodes_visited"] or dep > 256: raise ValueError("node tree")
            m = par @ nmat(nodes[n])
            if "mesh" in nodes[n]: placed.append((nodes[n]["mesh"], m))
            for c in reversed(nodes[n].get("children", [])): stack.append((c, m, dep + 1))
        used_img = {}; tex_bytes = 0; nv = 0; ni = 0
        lo = np.full(3, np.inf); hi = np.full(3, -np.inf)
        for mi, m in placed:
            for p in j["meshes"][mi]["primitives"]:
                if p.get("mode", 4) != 4: continue
                at_ = p["attributes"]
                if "POSITION" not in at_: continue
                room = LIM["vertices"] - nv
                pos = floats(at_["POSITION"], 3, room); cnt = len(pos)
                if "NORMAL" in at_ and len(floats(at_["NORMAL"], 3, room)) != cnt: raise ValueError("attr counts")
                if "TEXCOORD_0" in at_ and len(floats(at_["TEXCOORD_0"], 2, room)) != cnt: raise ValueError("attr counts")
                idx = indices(p["indices"], LIM["indices"] - ni) if "indices" in p else np.arange(cnt)
                if len(idx) % 3: raise ValueError("index count not /3")
                if len(idx) and idx.max() >= cnt: raise ValueError("index >= vertex count")
                if ni + len(idx) > LIM["indices"]: raise ValueError("too many indices")
                wp = pos @ m[:3, :3].T + m[:3, 3]
                g = np.stack([-wp[:, 0], wp[:, 2], wp[:, 1]], 1)
                if not np.isfinite(g).all(): raise ValueError("transformed not finite")
                lo = np.minimum(lo, g.min(0)); hi = np.maximum(hi, g.max(0))
                nv += cnt; ni += len(idx)
                if nv > LIM["vertices"]: raise ValueError("too many vertices")
                if "material" in p:
                    mat = j["materials"][p["material"]]
                    t = mat.get("pbrMetallicRoughness", {}).get("baseColorTexture", {}).get("index")
                    if t is not None:
                        img = j["textures"][t]["source"]
                        if img not in used_img:
                            im = j["images"][img]
                            if "uri" in im: raise ValueError("image uri")
                            if im.get("mimeType", "image/png") != "image/png": raise ValueError("image not png")
                            if len(used_img) >= LIM["textures"]: raise ValueError("too many textures")
                            o, ln, s = view(im["bufferView"])
                            r = png_check(b[o:o + ln], LIM["texture_side"])
                            if isinstance(r, str): raise ValueError("image %d: %s" % (img, r))
                            l0 = r[0] * r[1] * 4; tex_bytes += l0 + l0 // 3 + 4
                            if tex_bytes > LIM["texture_bytes"]: raise ValueError("texture bytes")
                            w, h = r; mb = 0
                            while True:
                                mb += w * h * 4
                                if w == 1 and h == 1: break
                                w, h = max(1, w // 2), max(1, h // 2)
                            used_img[img] = mb
                    am = mat.get("alphaMode", "OPAQUE")
                else:
                    am = "OPAQUE"
                if len(idx):
                    st["draws"] += 1; st["alpha"][am] = st["alpha"].get(am, 0) + 1
        if nv == 0 or ni == 0: raise ValueError("no triangles")
        st["left_out"] = drawlimits.left_out(cn)
        for i in sorted({i for i, _ in cn["used"]} - set(used_img)):
            if j["images"][i].get("mimeType", "image/png") != "image/png" or "uri" in j["images"][i]: raise ValueError("image %d not png" % i)
            o, ln, s = view(j["images"][i]["bufferView"]); r = png_check(b[o:o + ln], LIM["texture_side"])
            if isinstance(r, str): raise ValueError("image %d: %s" % (i, r))
        st.update(tris=ni // 3, verts=nv, textures=cn["textures"], uses=cn["uses"], card_mb=cn["card_mb"],
                  gpu_mib=round((nv * 32 + ni * 4 + sum(used_img.values())) / 1048576, 1))
        st["bbox_gta"] = [round(float(v), 2) for v in list(lo + at) + list(hi + at)]
        if st["gpu_mib"] > budget_mb: errs.append("over budget %.1f > %d" % (st["gpu_mib"], budget_mb))
    except (ValueError, KeyError, IndexError) as e:
        errs.append(str(e))
    return errs, st


args = sys.argv[1:]; budget = 512; at = np.zeros(3)
if "--budget" in args:
    k = args.index("--budget"); budget = int(args[k + 1]); del args[k:k + 2]
if "--at" in args:
    k = args.index("--at"); at = np.array([float(x) for x in args[k + 1].split(",")]); del args[k:k + 2]
bad = 0
for p in args:
    e, s = check(p, budget, at)
    bad += bool(e)
    print("FAIL" if e else "OK  ", p.replace("\\", "/").split("/out/")[-1], e or "", json.dumps(s), flush=True)
sys.exit(1 if bad else 0)
