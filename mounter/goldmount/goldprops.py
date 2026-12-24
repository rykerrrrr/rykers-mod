"""goldprops: what lies and stands on a GoldSource map (<map>_props.glb from goldlife) goes into the map's own drawing: bodies, furniture, items.
Each gets the light of the floor under it (extras.rykers_shade, from the map's own light picture). Something you can pick up becomes a part
(part:<id>, also in ents.json), so the runtime can take it away. Only the first 1024 pictures fit in one drawing: what comes after is left out.
  python -I goldprops.py --step <folder of the made map>"""
import os, sys, json, struct
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
import numpy as np
import pics

PICTURES, PARTS = 1024, 4095


def read(p):
    d = open(p, "rb").read(); n = struct.unpack_from("<I", d, 12)[0]; return json.loads(d[20:20 + n]), d[28 + n:28 + n + struct.unpack_from("<I", d, 20 + n)[0]]


def arr(j, b, i, w):
    a = j["accessors"][i]; v = j["bufferViews"][a["bufferView"]]; t = {5126: "<f4", 5125: "<u4", 5123: "<u2", 5121: "u1"}[a["componentType"]]
    return np.frombuffer(b, t, a["count"] * w, v.get("byteOffset", 0) + a.get("byteOffset", 0)).reshape(-1, w)


class Light:
    """How bright the floor under a place is, 0..1: from the light picture of the map's drawing"""
    def __init__(s, j, b):
        s.img = None; T, U = [], []; ex = (j.get("extras") or {}).get("rykers_light") and 1
        for m in j["meshes"]:
            for p in m["primitives"]:
                o = (j["materials"][p["material"]] if "material" in p else {}).get("occlusionTexture"); a = p["attributes"]
                if not o or "TEXCOORD_%d" % o.get("texCoord", 0) not in a or o.get("texCoord", 0) == 0: continue
                if s.img is None:
                    v = j["bufferViews"][j["images"][j["textures"][o["index"]]["source"]]["bufferView"]]; s.img = pics.unpng(bytes(b[v["byteOffset"]:v["byteOffset"] + v["byteLength"]]))
                I = arr(j, b, p["indices"], 1)[:, 0].astype(int); T.append(arr(j, b, a["POSITION"], 3)[I].reshape(-1, 3, 3)); U.append(arr(j, b, a["TEXCOORD_%d" % o["texCoord"]], 2)[I].reshape(-1, 3, 2))
        if s.img is None: return
        T, U = np.concatenate(T).astype(float), np.concatenate(U).astype(float); n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); up = n[:, 1] > .3 * np.linalg.norm(n, axis=1); s.T, s.U = T[up], U[up]
        s.lo, s.hi = s.T.min(1), s.T.max(1)

    def at(s, p):
        """p: glTF place"""
        if s.img is None: return None
        x, y, z = p; m = np.nonzero((s.lo[:, 0] <= x) & (s.hi[:, 0] >= x) & (s.lo[:, 2] <= z) & (s.hi[:, 2] >= z) & (s.lo[:, 1] <= y + .3))[0]; best = None
        for k in m:
            a, b, c = s.T[k]; d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
            if abs(d) < 1e-12: continue
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d; v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d
            if min(u, v, 1 - u - v) < -1e-4: continue
            h = u * a[1] + v * b[1] + (1 - u - v) * c[1]
            if h <= y + .3 and (best is None or h > best[0]): best = h, u * s.U[k][0] + v * s.U[k][1] + (1 - u - v) * s.U[k][2]
        if best is None: return None
        H, W = s.img.shape[:2]; q = s.img[min(H - 1, max(0, int(best[1][1] * H))), min(W - 1, max(0, int(best[1][0] * W)))]; return float(np.asarray(q).reshape(-1)[0]) / 255


def merge(folder):
    f = sorted(os.listdir(folder)); g = next((os.path.join(folder, x) for x in f if x.endswith("_full_v3.glb")), None); q = next((os.path.join(folder, x) for x in f if x.endswith("_props.glb")), None); en = next((os.path.join(folder, x) for x in f if x.endswith(".ents.json")), None)
    if not g or not q or not en: print("no props"); return 0
    A, ab = read(g); B, bb = read(q); J = json.load(open(en, encoding="utf-8")); E = {e["id"]: e for e in J["ents"]}; light = Light(A, ab); out = bytearray(ab)
    while len(out) % 4: out.append(0)
    n = {k: len(A.get(k, ())) for k in ("accessors", "bufferViews", "images", "samplers", "textures", "materials", "meshes", "nodes")}
    used = {e["part"] for e in J["ents"] if e.get("part")}; part = max(used, default=0); room = PICTURES - n["images"]; keep, left, parts, dark = [], 0, 0, []
    # which looks fit
    pic = lambda m: {B["textures"][t["index"]]["source"] for p in B["meshes"][m]["primitives"] if "material" in p for mt in [B["materials"][p["material"]]] for t in (mt.get("pbrMetallicRoughness", {}).get("baseColorTexture"), mt.get("emissiveTexture")) if t}
    have, ok = set(), {}
    for x in B["nodes"]:
        if "mesh" not in x: continue
        if x["mesh"] not in ok:
            new = pic(x["mesh"]) - have; ok[x["mesh"]] = len(have) + len(new) <= room
            if ok[x["mesh"]]: have |= new
        e = E.get(int(x["name"].split(":")[1])) if x.get("name", "").startswith("prop:") else None
        if not ok[x["mesh"]] or e is None or (e.get("kv") or {}).get("startdisabled") == "1": left += 1; continue
        x = dict(x, mesh=x["mesh"] + n["meshes"])
        if e["class"].startswith(("item_", "weapon_", "ammo_")) and part < PARTS: part += 1; parts += 1; e["part"] = part; x["name"] = "part:%d" % part
        b = light.at(x.get("translation", [0, 0, 0]))
        if b is not None: x["extras"] = {"rykers_shade": round(b, 3)}; dark.append(b)
        keep.append(x)
    if not keep: os.remove(q); print("no props fit"); return 0
    im = {i: n["images"] + k for k, i in enumerate(sorted(have))}; use = sorted({x["mesh"] - n["meshes"] for x in keep}); mm = {m: n["meshes"] + k for k, m in enumerate(use)}
    mats = sorted({p["material"] for m in use for p in B["meshes"][m]["primitives"] if "material" in p}); mt = {m: n["materials"] + k for k, m in enumerate(mats)}
    tex = [i for i, t in enumerate(B["textures"]) if t["source"] in im]; tx = {i: n["textures"] + k for k, i in enumerate(tex)}; views, vw = [], {}
    def view(i):
        if i not in vw:
            v = dict(B["bufferViews"][i]); d = bb[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
            while len(out) % 4: out.append(0)
            v["byteOffset"] = len(out); v["buffer"] = 0; out.extend(d); vw[i] = n["bufferViews"] + len(views); views.append(v)
        return vw[i]
    accs, ac = [], {}
    def acc(i):
        if i not in ac: a = dict(B["accessors"][i]); a["bufferView"] = view(a["bufferView"]); ac[i] = n["accessors"] + len(accs); accs.append(a)
        return ac[i]
    def material(m):
        m = json.loads(json.dumps(m)); p = m.get("pbrMetallicRoughness", {})
        for h, k in ((p, "baseColorTexture"), (p, "metallicRoughnessTexture"), (m, "emissiveTexture"), (m, "normalTexture"), (m, "occlusionTexture")):
            if k in h:
                if h[k]["index"] in tx: h[k]["index"] = tx[h[k]["index"]]
                else: del h[k]
        return m
    A["meshes"] += [dict(B["meshes"][m], primitives=[{**p, "attributes": {k: acc(i) for k, i in p["attributes"].items()}, "indices": acc(p["indices"]), **({"material": mt[p["material"]]} if "material" in p else {})} for p in B["meshes"][m]["primitives"]]) for m in use]
    A["materials"] += [material(B["materials"][m]) for m in mats]; A.setdefault("images", []); A.setdefault("textures", []); A.setdefault("samplers", [])
    A["images"] += [dict(B["images"][i], bufferView=view(B["images"][i]["bufferView"])) for i in sorted(have)]; A["textures"] += [dict(B["textures"][i], source=im[B["textures"][i]["source"]], sampler=n["samplers"] + B["textures"][i].get("sampler", 0)) for i in tex]; A["samplers"] += B.get("samplers", [])
    A["accessors"] += accs; A["bufferViews"] += views
    for x in keep: x["mesh"] = mm[x["mesh"] - n["meshes"]]
    A["nodes"] += keep; A["scenes"][A.get("scene", 0)]["nodes"] += range(n["nodes"], n["nodes"] + len(keep))
    while len(out) % 4: out.append(0)
    A["buffers"] = [{"byteLength": len(out)}]; h = json.dumps(A, separators=(",", ":")).encode(); h += b" " * (-len(h) % 4)
    with open(g + ".tmp", "wb") as o: o.write(struct.pack("<4sII", b"glTF", 2, 28 + len(h) + len(out)) + struct.pack("<I4s", len(h), b"JSON") + h + struct.pack("<I4s", len(out), b"BIN\0") + out)
    # what it takes on the card, for maps.txt
    tri = sum(B["accessors"][p["indices"]]["count"] // 3 for x in keep for p in B["meshes"][use[x["mesh"] - n["meshes"]]]["primitives"]); ver = sum(B["accessors"][p["attributes"]["POSITION"]]["count"] for x in keep for p in B["meshes"][use[x["mesh"] - n["meshes"]]]["primitives"]); px = 0
    for i in have: v = B["bufferViews"][B["images"][i]["bufferView"]]; w_, h_ = struct.unpack_from(">II", bb, v.get("byteOffset", 0) + 16); px += w_ * h_ * 4 * 4 / 3
    w = next((os.path.join(folder, x) for x in f if x.endswith(".world.json")), None)
    if w:
        W = json.load(open(w, encoding="utf-8")); l = W["line"].split("|"); l[5] = "%.1f" % (float(l[5]) + (px + ver * 48 + tri * 12) / 2 ** 20); W["line"] = "|".join(l); W["props"] = {"drawn": len(keep), "left_out": left, "to_pick_up": parts, "triangles": tri}
    os.replace(g + ".tmp", g)
    for p, j in ((en, J), (w, W if w else None)):
        if p:
            with open(p + ".tmp", "w", encoding="utf-8", newline="\n") as o: json.dump(j, o, separators=(",", ":"), ensure_ascii=False)
            os.replace(p + ".tmp", p)
    os.remove(q); print("props drawn", len(keep), "left out", left, "to pick up", parts, "triangles", tri, "light %.2f..%.2f" % (min(dark), max(dark)) if dark else "no light"); return 0


if __name__ == "__main__":
    if sys.argv[1:2] != ["--step"] or len(sys.argv) != 3: print(__doc__); sys.exit(2)
    sys.exit(merge(sys.argv[2]))
