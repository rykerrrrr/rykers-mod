r"""floors.py: a .rfloor for every map of maps.txt, next to its glb, and a check that the floor lies in the glb's frame.

    python -I floors.py all [names...]      every map (or those named): one child per map, below normal, 1 GB cap, at most 3 at once
    python -I floors.py one <name>          one map (what a child does): convert if missing, then check, result in walk\res\<name>.json
    python -I floors.py check <name>        only the check (the .rfloor must be there)

The frame (how mounted_core.h's toDrawFrame() puts a floor in the glb's frame, the glb as Vodka draws it at maps.txt 'at'):
    src = p - shift (Source metres; mapfloor.py's file is Source metres + shift)
    glb = (-src.y, src.x, src.z)  (the glb converter: GTA = (-y, x, z) * 0.0254 of Source units; run_map.py gta_local())
The check: floor corners put through that are looked up among the glb's own vertices (every node's matrix applied, glTF -> GTA
(-X, Z, Y)). A drawn brush face has its corners where the solid brush has them, so most floor corners must have a glb vertex within
2 cm. The same is counted for the two wrong guesses (no turn; turned the other way) to show the check can tell them apart.
Files written: only new <map>.rfloor files under mount\\out (never one that is there) and walk\res\*.json, walk\logs\*.txt.
"""
import os, sys, json, struct, time, threading
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
AG = os.path.dirname(os.path.dirname(HERE))
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
MAPS = os.path.join(OUT, "hl2", "maps.txt")
RES, LOGS = os.path.join(HERE, "res"), os.path.join(HERE, "logs")
HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"
WS = os.environ.get("AUTOPIPE_WS220") or r"C:\Program Files (x86)\Steam\steamapps\workshop\content\220"
PY = sys.executable
sys.path.insert(2, os.path.join(AG, "colmount", "tools"))


def safe_rel(n, end=None):
    if not isinstance(n, str) or len(n) < 5 or len(n) >= 192 or n.startswith("/") or "\\" in n or ":" in n:
        return False
    if end is not None and not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def safe_name(n):
    return isinstance(n, str) and 0 < len(n) <= 64 and all(c in "abcdefghijklmnopqrstuvwxyz0123456789_" for c in n)


def inside(root, path):
    try:
        r, p = os.path.normcase(os.path.realpath(root)), os.path.normcase(os.path.realpath(path))
    except (OSError, ValueError):
        return False
    return p == r or p.startswith(r + os.sep)


def maps():
    out = []
    for line in open(MAPS, encoding="ascii"):
        if not line.startswith("map "):
            continue
        f = line[4:].rstrip("\r\n").split("|")
        if len(f) != 11 or not safe_name(f[0]) or not safe_rel(f[2], ".glb"):
            continue
        try:
            at, start = [float(x) for x in f[6].split()], [float(x) for x in f[7].split()]
        except ValueError:
            continue
        out.append({"name": f[0], "chap": f[1], "glb": f[2], "at": at, "start": start})
    return out


def floor_path(m):
    if not safe_name(m.get("name")) or not safe_rel(m.get("glb"), ".glb"):
        raise ValueError("bad map name or path")
    d = [x for x in os.path.dirname(m["glb"]).split("/") if x]
    p = os.path.join(OUT, *d, m["name"] + ".rfloor")
    if not inside(OUT, p):
        raise ValueError("floor path is outside the mesh folder")
    return p


def games_of(m):
    g = m["glb"].split("/")
    if g[0] == "workshop":
        return [os.path.join(WS, g[2])]  # its workshop_dir.vpk (bspmount's game_vpks finds *_dir.vpk)
    if g[0] == "lostcoast":
        return [os.path.join(HL2, "lostcoast")]
    return [os.path.join(HL2, "hl2")]  # loose hl2\maps\<map>.bsp, as the glb converter read it (summary.json "source")


# ---------------------------------------------------------------- the glb's vertices, GTA frame (heading 0, origin = 'at')
def glb_points(path):
    import numpy as np
    with open(path, "rb") as fh:
        head = fh.read(20)
        jl = struct.unpack_from("<I", head, 12)[0]
        j = json.loads(fh.read(jl))
        bl = struct.unpack("<I", fh.read(4))[0]
        fh.read(4)
        base = 20 + jl + 8
    mm = np.memmap(path, np.uint8, "r")
    nodes = j.get("nodes", [])

    def mat(n):
        if "matrix" in n:
            return np.array(n["matrix"], np.float64).reshape(4, 4).T
        M = np.eye(4)
        if "scale" in n:
            M = np.diag(list(n["scale"]) + [1.0]) @ M
        if "rotation" in n:
            x, y, z, w = n["rotation"]
            R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                          [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            Q = np.eye(4); Q[:3, :3] = R; M = Q @ M
        if "translation" in n:
            T = np.eye(4); T[:3, 3] = n["translation"]; M = T @ M
        return M

    pts, moved = [], 0
    stack = [(i, np.eye(4)) for i in j["scenes"][j.get("scene", 0)]["nodes"]]
    while stack:
        i, P = stack.pop()
        n = nodes[i]
        M = P @ mat(n)
        if not np.allclose(M, np.eye(4)):
            moved += 1
        if "mesh" in n:
            for pr in j["meshes"][n["mesh"]]["primitives"]:
                a = j["accessors"][pr["attributes"]["POSITION"]]
                bv = j["bufferViews"][a["bufferView"]]
                if a["componentType"] != 5126 or a["type"] != "VEC3":
                    continue
                off = base + bv.get("byteOffset", 0) + a.get("byteOffset", 0)
                st = bv.get("byteStride", 12)
                if not a["count"]:
                    continue
                v = np.ndarray((a["count"], 3), "<f4", buffer=mm, offset=off, strides=(st, 4)).astype(np.float64)
                v = v @ M[:3, :3].T + M[:3, 3]
                pts.append(np.stack([-v[:, 0], v[:, 2], v[:, 1]], 1))  # glTF (X, Y, Z) -> GTA (-X, Z, Y)
        for c in n.get("children", []):
            stack.append((c, M))
    del mm
    return np.concatenate(pts), moved


def nearest_within(P, Q, r):
    """For each point of Q: is a point of P within r (a 3-D grid of cell r)."""
    import numpy as np
    k = np.floor(P / r).astype(np.int64)
    key = np.unique((k[:, 0] + 2 ** 20) * 2 ** 42 + (k[:, 1] + 2 ** 20) * 2 ** 21 + (k[:, 2] + 2 ** 20))
    q = np.floor(Q / r).astype(np.int64)
    hit = np.zeros(len(Q), bool)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                kk = (q[:, 0] + dx + 2 ** 20) * 2 ** 42 + (q[:, 1] + dy + 2 ** 20) * 2 ** 21 + (q[:, 2] + dz + 2 ** 20)
                i = np.clip(np.searchsorted(key, kk), 0, len(key) - 1)
                hit |= key[i] == kk
    return hit  # a cell neighbour: within about 2r


def check(m):
    import numpy as np
    import mapfloor
    if not safe_name(m.get("name")) or not safe_rel(m.get("glb"), ".glb") or not inside(OUT, os.path.join(OUT, *m["glb"].split("/"))):
        raise ValueError("bad map name or path")
    r = mapfloor.read(floor_path(m))
    V, T = np.asarray(r["verts"], np.float64), r["tris"]
    shift = np.array(r["shift"], np.float64)
    walk = T[((T[:, 3] >> 24) & mapfloor.WALK) > 0]
    ids = np.unique(walk[:, :3]) if len(walk) else np.unique(T[:, :3])
    rng = np.random.default_rng(7)
    ids = rng.choice(ids, min(4000, len(ids)), replace=False)
    src = V[ids] - shift
    G, moved = glb_points(os.path.join(OUT, *m["glb"].split("/")))
    guesses = {"turned (-y, x, z)": np.stack([-src[:, 1], src[:, 0], src[:, 2]], 1),
               "not turned (x, y, z)": src.copy(),
               "turned the other way (y, -x, z)": np.stack([src[:, 1], -src[:, 0], src[:, 2]], 1)}
    res = {"name": m["name"], "glb_vertices": int(len(G)), "glb_nodes_with_a_transform": moved, "floor_corners_tried": int(len(src))}
    for k, Q in guesses.items():
        res[k] = round(float(nearest_within(G, Q, 0.01).mean()), 4)
    Q = guesses["turned (-y, x, z)"]
    # three named points: the corners of the walkable triangle nearest the floor's lowest, middle and highest walkable heights
    pick = []
    for frac in (0.05, 0.5, 0.95):
        i = int(np.argsort(Q[:, 2])[int(frac * (len(Q) - 1))])
        d = np.sqrt(((G - Q[i]) ** 2).sum(1))
        j = int(d.argmin())
        pick.append({"floor_glb_frame": [round(float(x), 3) for x in Q[i]], "nearest_glb_vertex": [round(float(x), 3) for x in G[j]], "apart_m": round(float(d[j]), 4)})
    res["three_points"] = pick
    # maps.txt's start (feet, GTA) less 'at' is the start in the glb frame: the floor must be right under it
    W = T[((T[:, 3] >> 24) & mapfloor.WALK) > 0]
    A, B, C = [(V[W[:, k]] - shift) for k in range(3)]
    A, B, C = [np.stack([-X[:, 1], X[:, 0], X[:, 2]], 1) for X in (A, B, C)]
    s0 = np.array(m["start"][:3]) - np.array(m["at"])
    def cross2(u, v):
        return u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]
    pxy = s0[:2]
    w0, w1, w2 = cross2(B - A, np.broadcast_to(pxy, A[:, :2].shape) - A[:, :2]), cross2(C - B, pxy - B[:, :2]), cross2(A - C, pxy - C[:, :2])
    inside = ((w0 >= 0) & (w1 >= 0) & (w2 >= 0)) | ((w0 <= 0) & (w1 <= 0) & (w2 <= 0))
    zs = []
    for i in np.nonzero(inside)[0]:
        n = np.cross(B[i] - A[i], C[i] - A[i])
        if abs(n[2]) > 1e-9:
            zs.append(A[i][2] - (n[0] * (pxy[0] - A[i][0]) + n[1] * (pxy[1] - A[i][1])) / n[2])
    below = [z for z in zs if z <= s0[2] + 0.6]
    res["start_glb_frame"] = [round(float(x), 2) for x in s0]
    res["start_floor_below_m"] = round(float(s0[2] - max(below)), 3) if below else None
    lo, hi = Q.min(0), Q.max(0)
    res["floor_box_glb_frame"] = [[round(float(x), 1) for x in lo], [round(float(x), 1) for x in hi]]
    res["glb_box"] = [[round(float(x), 1) for x in G.min(0)], [round(float(x), 1) for x in G.max(0)]]
    return res


def one(name, only_check=False):
    import mapfloor
    if not safe_name(name):
        raise ValueError("bad map name")
    m = next(x for x in maps() if x["name"] == name)
    out = {"name": name, "glb": m["glb"], "file": floor_path(m)}
    t0 = time.perf_counter()
    if not only_check:
        if os.path.exists(out["file"]):
            out["converted"] = "was there already: left alone"
        else:
            tmpdir = os.path.dirname(out["file"])
            st = mapfloor.convert_bsp(name, tmpdir, games_of(m))
            if os.path.normcase(os.path.abspath(st["file"])) != os.path.normcase(os.path.abspath(out["file"])):
                raise SystemExit("the BSP's own name differs: %s" % st["file"])
            out["converted"] = {k: st[k] for k in ("tris", "walkable", "wall", "ceiling", "clip", "terrain_tris", "terrain_patches", "spawns", "bytes", "source", "bsp_crc32", "lo", "hi", "seconds")}
    out["convert_s"] = round(time.perf_counter() - t0, 1)
    t1 = time.perf_counter()
    out["check"] = check(m)
    out["check_s"] = round(time.perf_counter() - t1, 1)
    out["bytes"] = os.path.getsize(out["file"])
    os.makedirs(RES, exist_ok=True)
    json.dump(out, open(os.path.join(RES, name + ".json"), "w"), indent=1)
    print(json.dumps(out, indent=1))
    return 0


def all_(names):
    sys.path.insert(2, HERE)
    import jobrun
    todo = [m for m in maps() if not names or m["name"] in names]
    os.makedirs(LOGS, exist_ok=True)
    lock, rows = threading.Lock(), []

    def worker():
        while True:
            with lock:
                if not todo:
                    return
                m = todo.pop(0)
            rc, s, mb = jobrun.run([PY, "-I", "-B", os.path.abspath(__file__), "one", m["name"]], os.path.join(LOGS, m["name"] + ".txt"), 1024)
            with lock:
                rows.append((m["name"], rc, s, mb))
                print("%-22s exit %d  %6.1f s  %5d MB peak" % (m["name"], rc, s, mb), flush=True)

    th = [threading.Thread(target=worker) for _ in range(3)]
    for t in th:
        t.start()
    for t in th:
        t.join()
    json.dump(rows, open(os.path.join(HERE, "runs.json"), "w"), indent=0)
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "all":
        sys.exit(all_(a[1:]))
    if a[0] == "one":
        sys.exit(one(a[1]))
    if a[0] == "check":
        sys.exit(one(a[1], True))
