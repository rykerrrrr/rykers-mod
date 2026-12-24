"""goldview: pictures of a converted .glb without a graphics card, drawn from the file itself.
  python -I goldview.py <file.glb> <out.png> --eye x,y,z --yaw deg [--pitch deg] [--mode light|shade|plain] [--size WxH] [--fov 75]
Places are map-local GTA metres, yaw 0 = north (+y), counter-clockwise. light = the picture with the map's own coloured light, as its game shows it."""
import json, math, os, struct, sys
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
import numpy as np
sys.path.insert(2, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
import pics

NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


class Scene:
    def __init__(self, path):
        d = open(path, "rb").read(); n, = struct.unpack_from("<I", d, 12); j = self.j = json.loads(d[20:20 + n]); self.b = memoryview(d)[28 + n:]; self._im = {}
        P, U, L, M = [], [], [], []; self.mats = []
        def acc(i):
            a = j["accessors"][i]; v = j["bufferViews"][a["bufferView"]]; t = {5126: "<f4", 5123: "<u2", 5125: "<u4", 5121: "u1"}[a["componentType"]]
            return np.frombuffer(self.b, t, a["count"] * NC[a["type"]], v["byteOffset"] + a.get("byteOffset", 0)).reshape(a["count"], -1)
        for ni in j["scenes"][0]["nodes"]:
            nd = j["nodes"][ni]
            if "mesh" not in nd: continue
            for p in j["meshes"][nd["mesh"]]["primitives"]:
                at = p["attributes"]; q = acc(at["POSITION"]); t = acc(p["indices"]).reshape(-1, 3).astype(int); g = np.stack([-q[:, 0], q[:, 2], q[:, 1]], 1).astype(np.float64)
                P.append(g[t]); U.append(acc(at["TEXCOORD_0"])[t]); L.append(acc(at["TEXCOORD_1"])[t] if "TEXCOORD_1" in at else np.full((len(t), 3, 2), -1.0)); M.append(np.full(len(t), p["material"]))
        self.P, self.U, self.L, self.M = (np.concatenate(x) for x in (P, U, L, M)); self.N = np.cross(self.P[:, 1] - self.P[:, 0], self.P[:, 2] - self.P[:, 0])
        self.light = j.get("extras", {}).get("rykers_light")

    def image(self, i):
        if i not in self._im: v = self.j["bufferViews"][self.j["images"][i]["bufferView"]]; self._im[i] = pics.unpng(bytes(self.b[v["byteOffset"]:v["byteOffset"] + v["byteLength"]]))
        return self._im[i]

    def tex(self, mi):
        m = self.j["materials"][mi]; t = m["pbrMetallicRoughness"].get("baseColorTexture"); return self.image(self.j["textures"][t["index"]]["source"]) if t else None

    def draw(self, X, W, H, mode="light", under=None, bg=(255, 0, 255)):
        """X: (n, 3, 3) x right 0..W, y down 0..H, w = 1/depth (bigger is nearer); affine triangles in 1/w"""
        Z = np.zeros((H, W)); C = np.zeros((H, W, 3), np.float32); C[:] = np.array(bg) / 255; over = []
        lt = self.image(self.light["image"]) if mode == "light" and self.light else None; sh = None
        for pas in (0, 1):
            for i in (range(len(X)) if pas == 0 else over):
                T = i if under is None else under[i]; m = self.j["materials"][self.M[T]]; look = m.get("extras", {}).get("rykers_look", {}).get("kind", "solid")
                if pas == 0 and look in ("glass", "light", "water"): over.append(i); continue
                q = X[i]; x0, x1 = max(int(q[:, 0].min()), 0), min(int(math.ceil(q[:, 0].max())), W - 1); y0, y1 = max(int(q[:, 1].min()), 0), min(int(math.ceil(q[:, 1].max())), H - 1)
                if x1 < x0 or y1 < y0: continue
                d = (q[1, 1] - q[2, 1]) * (q[0, 0] - q[2, 0]) + (q[2, 0] - q[1, 0]) * (q[0, 1] - q[2, 1])
                if abs(d) < 1e-9: continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
                a = ((q[1, 1] - q[2, 1]) * (gx - q[2, 0]) + (q[2, 0] - q[1, 0]) * (gy - q[2, 1])) / d; b = ((q[2, 1] - q[0, 1]) * (gx - q[2, 0]) + (q[0, 0] - q[2, 0]) * (gy - q[2, 1])) / d; c = 1 - a - b
                z = a * q[0, 2] + b * q[1, 2] + c * q[2, 2]; ok = (a >= -1e-6) & (b >= -1e-6) & (c >= -1e-6) & (z > Z[y0:y1 + 1, x0:x1 + 1])
                if not ok.any(): continue
                w = np.stack([a[ok] * q[0, 2], b[ok] * q[1, 2], c[ok] * q[2, 2]], 1); w /= w.sum(1, keepdims=True); uv = w @ self.Uc[i]; pic = self.tex(self.M[T]); f = m["pbrMetallicRoughness"].get("baseColorFactor", [1, 1, 1, 1])
                fr = m.get("extras", {}).get("rykers_look", {}).get("frames")
                if pic is not None:
                    if fr: pic = pic[:pic.shape[0] // fr[1], :pic.shape[1] // fr[0]]      # the first picture of a sheet
                    h_, w_ = pic.shape[:2]; col = pic[(np.floor(uv[:, 1] * h_).astype(int)) % h_, (np.floor(uv[:, 0] * w_).astype(int)) % w_]; k = np.ones(len(col), bool) if col.shape[1] < 4 or look != "solid" else col[:, 3] > 127; col = col[:, :3] / 255.0 * np.array(f[:3]) ** (1 / 2.2)
                else: col = np.tile(np.array(f[:3]) ** (1 / 2.2), (len(uv), 1)); k = np.ones(len(uv), bool)
                l = w @ self.Lc[i]
                if self.Lc[i][0, 0] >= 0 and mode != "plain":
                    if mode == "light": S = lt; e = 1
                    else: S = self.image(self.j["textures"][m["occlusionTexture"]["index"]]["source"]); e = 1 / 2.2
                    h_, w_ = S.shape[:2]; sx, sy = np.clip(l[:, 0] * w_ - 0.5, 0, w_ - 1.001), np.clip(l[:, 1] * h_ - 0.5, 0, h_ - 1.001); ix, iy = sx.astype(int), sy.astype(int); fx, fy = (sx - ix)[:, None], (sy - iy)[:, None]
                    v = (S[iy, ix] * (1 - fx) + S[iy, ix + 1] * fx) * (1 - fy) + (S[iy + 1, ix] * (1 - fx) + S[iy + 1, ix + 1] * fx) * fy; col = col * (v / 255.0) ** e
                yy, xx = np.nonzero(ok); yy, xx = yy[k] + y0, xx[k] + x0; col = col[k]
                if pas == 0: C[yy, xx] = col; Z[yy, xx] = z[ok][k]
                elif look == "light": C[yy, xx] = np.minimum(C[yy, xx] + col, 1)
                else: t = f[3] if look == "glass" else 0.6; C[yy, xx] = C[yy, xx] * (1 - t) + col * t
        self.depth = Z; return (np.clip(C, 0, 1) * 255 + 0.5).astype(np.uint8)

    def shot(self, eye, yaw, pitch=0.0, W=640, H=400, fov=75, mode="light"):
        y, p = math.radians(yaw), math.radians(pitch); f = np.array([-math.sin(y) * math.cos(p), math.cos(y) * math.cos(p), math.sin(p)]); r = np.array([math.cos(y), math.sin(y), 0]); u = np.cross(r, f); e = np.asarray(eye, float)
        V = (self.P - e) @ np.stack([r, u, f], 1); k = W / 2 / math.tan(math.radians(fov) / 2); near = 0.05; front = ((self.P[:, 0] - e) * self.N).sum(1) < 0
        two = np.array([m.get("doubleSided", False) for m in self.j["materials"]])[self.M]; keep = np.nonzero((V[..., 2].max(1) > near) & (front | two))[0]; X, src, Uc, Lc = [], [], [], []
        for i in keep:
            q = V[i]; uv, l = self.U[i].astype(float), self.L[i].astype(float)
            if q[:, 2].min() >= near: poly = [(q[a], uv[a], l[a]) for a in range(3)]
            else:
                poly = []
                for a in range(3):
                    A, B = a, (a + 1) % 3; za, zb = q[A, 2] - near, q[B, 2] - near
                    if za >= 0: poly.append((q[A], uv[A], l[A]))
                    if (za < 0) != (zb < 0): t = za / (za - zb); poly.append((q[A] + t * (q[B] - q[A]), uv[A] + t * (uv[B] - uv[A]), l[A] + t * (l[B] - l[A])))
            for a in range(1, len(poly) - 1):
                T = (poly[0], poly[a], poly[a + 1]); X.append([(W / 2 + k * v[0] / v[2], H / 2 - k * v[1] / v[2], 1 / v[2]) for v, _, _ in T]); Uc.append([t[1] for t in T]); Lc.append([t[2] for t in T]); src.append(i)
        self.Uc, self.Lc = np.array(Uc), np.array(Lc); return self.draw(np.array(X), W, H, mode, src)

    def top(self, side=256, mode="light"):
        """From above, north up; ceilings are left away, so rooms can be seen"""
        lo, hi = self.P.min((0, 1)), self.P.max((0, 1)); s = side / max(hi[0] - lo[0], hi[1] - lo[1], 1); W, H = max(8, int((hi[0] - lo[0]) * s)), max(8, int((hi[1] - lo[1]) * s)); n = self.N[:, 2] / np.maximum(np.linalg.norm(self.N, axis=1), 1e-9); keep = np.nonzero(n > 0.05)[0]
        X = np.stack([(self.P[keep][..., 0] - lo[0]) * s, (hi[1] - self.P[keep][..., 1]) * s, np.ones((len(keep), 3))], -1); X[..., 2] = 1 + (self.P[keep][..., 2] - lo[2]) / (hi[2] - lo[2] + 1); self.Uc, self.Lc = self.U[keep].astype(float), self.L[keep].astype(float)
        return self.draw(X, W, H, mode, keep, bg=(38, 42, 48))


if __name__ == "__main__":
    a = sys.argv[1:]; o = lambda n, d: a[a.index(n) + 1] if n in a else d; s = Scene(a[0]); W, H = (int(x) for x in o("--size", "640x400").split("x"))
    im = s.top(W, o("--mode", "light")) if "--top" in a else s.shot([float(x) for x in o("--eye", "0,0,0").split(",")], float(o("--yaw", 0)), float(o("--pitch", 0)), W, H, float(o("--fov", 75)), o("--mode", "light"))
    open(a[1], "wb").write(pics.png(im)); print(a[1], im.shape, "magenta (nothing there) %.2f %%" % (100 * (s.depth == 0).mean()))
