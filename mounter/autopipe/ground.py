"""ground.py: endless ground of our own for a map that has (nearly) none (an addon with lua/infmap/, or --size 0 0).
  python -I ground.py <out folder> <map name> --size <w> <d> [--seed n] [--period 4] [--tile 256] [--res 32] [--hill 28]
Writes <map>.rground (heights, read by ground_core.h) and chunks\\ground\\<map>_<px>_<py>.glb. The heights are a sum of random waves whose
lengths divide the square, so its edges meet exactly; the middle, `size` metres and a rim round it, is flat at 0 for the start area. The picture
is made here from noise. Nothing is taken from any game or addon."""
import sys, os, struct
import numpy as np
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__)))
from hl2mount.gltf import Builder
from chunks import png


def heights(period, res, tile, size, seed, hill):
    n = period * res; r = np.random.default_rng(seed); t = np.arange(n) / n * 2 * np.pi; X, Y = np.meshgrid(t, t); H = np.zeros((n, n))
    top = max(6, int(period * tile / 90))   # the shortest wave: 90 m
    for _ in range(70):
        kx, ky = r.integers(-top, top + 1, 2); k = np.hypot(kx, ky)
        if k:
            H += np.cos(kx * X + ky * Y + r.uniform(0, 2 * np.pi)) / k ** 1.3
    H = (H - H.min()) / (H.max() - H.min()) * hill
    s = tile / res; c = (np.arange(n) * s + period * tile / 2 - tile / 2) % (period * tile) - period * tile / 2   # metres from the start, wrapped
    CX, CY = np.meshgrid(c, c); d = np.hypot(np.maximum(abs(CX) - size[0] / 2 - 2 * s, 0), np.maximum(abs(CY) - size[1] / 2 - 2 * s, 0))
    w = np.clip(d / 90, 0, 1); w = w * w * (3 - 2 * w)
    return np.round(H * w * 100).astype(np.int16)


def picture(seed, side=512):
    r = np.random.default_rng(seed + 1); a = np.zeros((side, side)); f = np.fft.fftfreq(side)
    k = np.hypot(*np.meshgrid(f, f)); k[0, 0] = 1
    for p, w in ((1.1, .6), (.35, .4)):
        q = np.real(np.fft.ifft2(np.fft.fft2(r.standard_normal((side, side))) / k ** p)); a += w * (q - q.mean()) / q.std()
    a = np.clip(a * .16 + .5, 0, 1)[:, :, None]
    return png((np.array([58, 74, 38]) * (1 - a) + np.array([124, 132, 78]) * a).astype(np.uint8))


def write(out, name, size, seed=7, period=4, tile=256.0, res=32, hill=28.0):
    H = heights(period, res, tile, size, seed, hill); n = period * res; s = tile / res; g = os.path.join(out, "chunks", "ground"); os.makedirs(g, exist_ok=True)
    open(os.path.join(out, name + ".rground"), "wb").write(b"RYKERS GROUND 1\n" + struct.pack("<iif", period, res, tile) + H.astype("<i2").tobytes())
    h = H * .01; gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / (2 * s); gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / (2 * s); pic = picture(seed)
    k = np.arange(res + 1); I, J = np.meshgrid(k, k); q = np.arange(res); A = (q[:, None] * (res + 1) + q).ravel()
    T = np.concatenate([np.stack([A, A + 1, A + res + 2], 1), np.stack([A, A + res + 2, A + res + 1], 1)])
    for py in range(period):
        for px in range(period):
            ix, iy = (px * res + I) % n, (py * res + J) % n
            P = np.stack([I * s - tile / 2, J * s - tile / 2, h[iy, ix]], 2).reshape(-1, 3); N = np.stack([-gx[iy, ix], -gy[iy, ix], np.ones_like(gx[iy, ix])], 2).reshape(-1, 3); N /= np.linalg.norm(N, axis=1)[:, None]
            gl = lambda v: np.stack([-v[:, 0], v[:, 2], v[:, 1]], 1).astype(np.float32)   # GTA -> glTF as Vodka reads it: (-x, z, y)
            b = Builder(); t = b.image(pic, "ground"); b.j["materials"] = [{"name": "ground", "pbrMetallicRoughness": {"baseColorTexture": {"index": t}, "metallicFactor": 0, "roughnessFactor": .95}}]
            uv = np.stack([I, J], 2).reshape(-1, 2) * s / 16
            b.j["meshes"] = [{"name": "ground", "primitives": [{"attributes": {"POSITION": b.accessor(gl(P), "VEC3", minmax=True), "NORMAL": b.accessor(gl(N), "VEC3"), "TEXCOORD_0": b.accessor(uv.astype(np.float32), "VEC2")},
                "indices": b.accessor(T.astype(np.uint32).reshape(-1, 1), "SCALAR"), "material": 0}]}]
            b.j["nodes"] = [{"mesh": 0}]; b.j["scenes"] = [{"nodes": [0]}]; b.write(os.path.join(g, "%s_%d_%d.glb" % (name, px, py)))
    return H


def is_endless(files):
    """An addon whose map has its ground made by Lua: it ships files under lua/infmap/ (only the names are looked at)."""
    return any(f.lower().replace("\\", "/").startswith("lua/infmap/") for f in files)


if __name__ == "__main__":
    a = sys.argv[1:]; f = lambda k, n, d: [float(x) for x in a[a.index(k) + 1:a.index(k) + 1 + n]] if k in a else d
    H = write(a[0], a[1], f("--size", 2, [40, 40]), int(f("--seed", 1, [7])[0]), int(f("--period", 1, [4])[0]), f("--tile", 1, [256])[0], int(f("--res", 1, [32])[0]), f("--hill", 1, [28])[0])
    print(a[1], "ground", H.shape, "heights %.1f..%.1f m" % (H.min() * .01, H.max() * .01))
