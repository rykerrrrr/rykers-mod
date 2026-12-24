"""goldspr: .spr version 2 -> one picture with all its frames side by side + a few lines about it. Read only."""
import math, os, struct, sys, json
import numpy as np
import goldmdl
KIND = ["normal", "additive", "indexalpha", "alphatest"]; FACE = ["parallel upright", "upright", "parallel", "oriented", "parallel oriented"]


def read(b):
    """{frames: [(h, w, 4) uint8], left, up (map units from the middle to the corner), kind, face}"""
    if len(b) < 42 or b[:4] != b"IDSP": raise ValueError("not a sprite")
    v, face, kind, _, w, h, n = struct.unpack_from("<3if3i", b, 4)
    if v != 2: raise ValueError("sprite version %d" % v)
    c, = struct.unpack_from("<H", b, 40); pal = np.zeros((256, 3), np.uint8); pal[:min(c, 256)] = np.frombuffer(b, np.uint8, min(c, 256) * 3, 42).reshape(-1, 3); p = 42 + 3 * c; F, O = [], []
    def one(p):
        l, u, w, h = struct.unpack_from("<4i", b, p)
        if not (0 < w <= 4096 and 0 < h <= 4096) or p + 16 + w * h > len(b): raise ValueError("a frame outside the file")
        F.append(np.frombuffer(b, np.uint8, w * h, p + 16).reshape(h, w)); O.append((l, u)); return p + 16 + w * h
    for _ in range(min(n, 512)):
        g, = struct.unpack_from("<i", b, p); p += 4
        if g == 0: p = one(p)
        else:
            k, = struct.unpack_from("<i", b, p); p += 4 + 4 * k
            for _ in range(k): p = one(p)
    out = []
    for i in F:
        a = np.full(i.shape + (4,), 255, np.uint8); a[..., :3] = pal[i]
        if kind == 3: a[i == 255] = 0
        elif kind == 2: a[..., :3] = pal[255]; a[..., 3] = i      # one colour, the number is how thick it is
        elif kind == 1: a[..., 3] = a[..., :3].max(-1)
        out.append(a)
    if not out: raise ValueError("no frames")
    return {"frames": out, "at": O, "kind": KIND[kind] if 0 <= kind < 4 else "normal", "face": FACE[face] if 0 <= face < 5 else "parallel"}


def write(b, path, most=2048):
    """<path>.png and <path>.json; the json's lines are what a drawer needs"""
    s = read(b); F = s["frames"]; h, w = max(f.shape[0] for f in F), max(f.shape[1] for f in F); n = len(F); cols = max(1, min(n, most // w, math.ceil(math.sqrt(n * h / w)))); rows = -(-n // cols); A = np.zeros((rows * h, cols * w, 4), np.uint8)
    for k, f in enumerate(F): y, x = k // cols * h, k % cols * w; A[y:y + f.shape[0], x:x + f.shape[1]] = f
    os.makedirs(os.path.dirname(path), exist_ok=True); open(path + ".png", "wb").write(goldmdl.png(A))
    d = {"format": "RYKERS SPRITE", "version": 1, "frames": n, "grid": [cols, rows], "size": [w, h], "left_up": list(s["at"][0]), "kind": s["kind"], "face": s["face"], "metre": .0254}; json.dump(d, open(path + ".json", "w")); return d
