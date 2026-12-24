"""Source animation reader: sequences, compressed animation, .ani blocks, sections, $includemodel. Read only.
Positions in inches, quaternions x y z w, model space as Source has it (X forward, Y left, Z up)."""
import struct
import numpy as np

LOOPING, DELTA, POST, ALLZEROS = 0x1, 0x4, 0x10, 0x20          # sequence / animation flags
RAWPOS, RAWROT, ANIMPOS, ANIMROT, ADELTA, RAWROT2 = 1, 2, 4, 8, 16, 32   # per bone
AL_POSE, AL_LOCAL, AL_SPLINE, AL_XFADE, AL_NOBLEND = 0x4000, 0x1000, 0x40, 0x80, 0x200
MAX_FRAMES, MAX_BONES = 20000, 256


def u(fmt, d, off):
    if off < 0 or off + struct.calcsize(fmt) > len(d):
        raise ValueError("bad offset %d for %s in a %d byte file" % (off, fmt, len(d)))
    return struct.unpack_from(fmt, d, off)


def i4(d, off): return u("<i", d, off)[0]


def cstr(d, off):
    if not 0 <= off < len(d): raise ValueError("bad string offset %d" % off)
    return d[off:d.index(b"\0", off)].decode("latin-1")


def count(n, what, cap):
    if not 0 <= n <= cap: raise ValueError("%s count %d out of range (0..%d)" % (what, n, cap))
    return n


# ---- quaternions, arrays of (..., 4), x y z w
def qmul(a, b):
    ax, ay, az, aw = np.moveaxis(a, -1, 0); bx, by, bz, bw = np.moveaxis(b, -1, 0)
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)


def qnorm(q):
    n = np.linalg.norm(q, axis=-1, keepdims=True)
    return np.where(n > 1e-9, q / np.where(n > 1e-9, n, 1), np.array([0, 0, 0, 1.0]))


def slerp(a, b, t):
    t = np.asarray(t, np.float64)[..., None]
    d = (a * b).sum(-1, keepdims=True)
    b = np.where(d < 0, -b, b); d = np.clip(np.abs(d), 0, 1)
    th = np.arccos(d); s = np.sin(th); near = s < 1e-4; s1 = np.where(near, 1, s)
    return qnorm(np.where(near, 1 - t, np.sin((1 - t) * th) / s1) * a + np.where(near, t, np.sin(t * th) / s1) * b)


def qscale(q, t):
    return slerp(np.broadcast_to(np.array([0, 0, 0, 1.0]), q.shape), q, np.broadcast_to(t, q.shape[:-1]))


def euler_quat(r):
    """RadianEuler (roll x, pitch y, yaw z) -> quaternion, as Source's AngleQuaternion."""
    s, c = np.sin(r * .5), np.cos(r * .5)
    sr, sp, sy = np.moveaxis(s, -1, 0); cr, cp, cy = np.moveaxis(c, -1, 0)
    return np.stack([sr * cp * cy - cr * sp * sy, cr * sp * cy + sr * cp * sy,
                     cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy], -1)


def half(h):
    """Source's float16: the largest exponent is an ordinary number (no infinities)."""
    s, e, m = h >> 15, (h >> 10) & 31, h & 1023
    v = m / 1024.0 * 2.0 ** -14 if e == 0 else (1 + m / 1024.0) * 2.0 ** (e - 15)
    return -v if s else v


def quat48(d, o):
    a, b, c = u("<3H", d, o)
    x, y, z = (a - 32768) / 32768.0, (b - 32768) / 32768.0, ((c & 0x7FFF) - 16384) / 16384.0
    w = max(0.0, 1 - x * x - y * y - z * z) ** .5
    return np.array([x, y, z, -w if c & 0x8000 else w])


def quat64(d, o):
    v, = u("<Q", d, o)
    x, y, z = ((((v >> s) & 0x1FFFFF) - 1048576) / 1048576.5 for s in (0, 21, 42))
    w = max(0.0, 1 - x * x - y * y - z * z) ** .5
    return np.array([x, y, z, -w if v >> 63 else w])


def track(d, o, frames):
    """One run-length packed channel (mstudioanimvalue_t) for frames 0..frames-1, before its scale."""
    out = np.zeros(frames); at = 0
    while at < frames:
        valid, total = u("<2B", d, o)
        if total == 0: raise ValueError("animation run of length 0")
        if valid == 0 or valid > total: raise ValueError("animation run %d/%d" % (valid, total))
        vals = np.frombuffer(d, "<i2", valid, o + 2) if o + 2 + 2 * valid <= len(d) else None
        if vals is None: raise ValueError("animation run past the end")
        n = min(total, frames - at); k = min(valid, n)
        out[at:at + k] = vals[:k]; out[at + k:at + n] = vals[-1] if k == valid else 0
        at += total; o += 2 + 2 * valid
    return out


class Rig:
    """The bones and local animations of one MDL (with its .ani, asked for only when needed)."""

    def __init__(self, data, load_ani):
        self.d, self._load, self._ani, d = data, load_ani, None, data
        if d[:4] != b"IDST" or not 44 <= i4(d, 4) <= 49: raise ValueError("not an MDL v44-49")
        self.version, self.flags = i4(d, 4), i4(d, 152)
        nb, bi = count(i4(d, 156), "bone", MAX_BONES), i4(d, 160)
        f3 = lambda o: np.array(u("<3f", d, o), np.float64)
        o = [bi + 216 * i for i in range(nb)]
        self.names = [cstr(d, x + i4(d, x)) for x in o]
        self.parent = [i4(d, x + 4) for x in o]
        if any(not -1 <= p < i for i, p in enumerate(self.parent)): raise ValueError("a bone before its parent")
        self.pos = np.array([f3(x + 32) for x in o]).reshape(nb, 3)
        self.quat = np.array([u("<4f", d, x + 44) for x in o], np.float64).reshape(nb, 4)
        self.rot = np.array([f3(x + 60) for x in o]).reshape(nb, 3)
        self.pscale = np.array([f3(x + 72) for x in o]).reshape(nb, 3)
        self.rscale = np.array([f3(x + 84) for x in o]).reshape(nb, 3)
        self.bind = np.array([u("<12f", d, x + 96) for x in o], np.float64).reshape(nb, 3, 4)  # pose to bone
        self.align = np.array([u("<4f", d, x + 144) for x in o], np.float64).reshape(nb, 4)
        self.bflags = [i4(d, x + 160) for x in o]
        self.na, self.ai = count(i4(d, 180), "animation", 8192), i4(d, 184)
        self.ns, self.si = count(i4(d, 188), "sequence", 8192), i4(d, 192)
        n, x = count(i4(d, 300), "pose parameter", 64), i4(d, 304)
        self.params = [(cstr(d, x + 20 * i + i4(d, x + 20 * i)),) + u("<i3f", d, x + 20 * i + 4) for i in range(n)]
        n, x = count(i4(d, 336), "include model", 256), i4(d, 340)
        self.includes = [cstr(d, x + 8 * i + i4(d, x + 8 * i + 4)).replace("\\", "/").lower() for i in range(n)]
        n, x = count(i4(d, 352), "animation block", 4096), i4(d, 356)
        self.blocks = [u("<2i", d, x + 8 * i) for i in range(n)]
        self.aniname = cstr(d, i4(d, 348)).replace("\\", "/").lower() if n else None
        self._made = {}

    def _block(self, b, index, desc):
        """(bytes, offset) of a piece of animation: in the MDL itself (block 0) or in the .ani."""
        if b == 0: return self.d, desc + index
        if not 0 < b < len(self.blocks): raise ValueError("animation block %d of %d" % (b, len(self.blocks)))
        if self._ani is None: self._ani = self._load(self.aniname) or b""
        if not self._ani: raise ValueError("the .ani file is missing")
        return self._ani, self.blocks[b][0] + index

    def _piece(self, d, o, frames, base, pos, quat):
        """One animation piece into pos / quat [base:base+frames]."""
        for _ in range(MAX_BONES + 1):
            b, fl, nxt = u("<2Bh", d, o)
            if b == 255: return
            if b >= len(self.names): raise ValueError("animation of bone %d" % b)
            p = o + 4; s = slice(base, base + frames)
            if fl & RAWROT: quat[s, b] = quat48(d, p); p += 6
            if fl & RAWROT2: quat[s, b] = quat64(d, p); p += 8
            if fl & RAWPOS: pos[s, b] = [half(h) for h in u("<3H", d, p)]
            v = p
            if fl & ANIMROT:
                of = u("<3h", d, v); r = np.zeros((frames, 3))
                for k in range(3):
                    if of[k]: r[:, k] = track(d, v + of[k], frames) * self.rscale[b, k]
                quat[s, b] = euler_quat(r if fl & ADELTA else r + self.rot[b]); v += 6
            if fl & ANIMPOS:
                of = u("<3h", d, v); r = np.zeros((frames, 3))
                for k in range(3):
                    if of[k]: r[:, k] = track(d, v + of[k], frames) * self.pscale[b, k]
                pos[s, b] = r if fl & ADELTA else r + self.pos[b]
            if nxt == 0: return
            o += nxt
        raise ValueError("animation bone list has no end")

    def anim(self, i):
        """(pos [f, bones, 3], quat [f, bones, 4], fps, flags, walked [f, 3]) of local animation i."""
        if i in self._made: return self._made[i]
        if not 0 <= i < self.na: raise ValueError("animation %d of %d" % (i, self.na))
        d, a = self.d, self.ai + 100 * i
        fps, fl, n, nmove, movei = u("<f4i", d, a + 8)
        count(n, "frame", MAX_FRAMES); nb = len(self.names); delta = bool(fl & DELTA)
        pos = np.broadcast_to(np.zeros((nb, 3)) if delta else self.pos, (n, nb, 3)).copy()
        quat = np.broadcast_to(np.array([0, 0, 0, 1.0]) if delta else self.quat, (n, nb, 4)).copy()
        blk, idx, seci, secf = i4(d, a + 52), i4(d, a + 56), i4(d, a + 80), i4(d, a + 84)
        if blk != -1 and not fl & ALLZEROS:
            if secf > 0:
                k = 0
                while k * secf < n:
                    lo = k * secf; m = min(secf, n - lo)
                    b, x = u("<2i", d, a + seci + 8 * k)
                    if n > secf and lo + m == n: m2 = m - 1    # the last frame has a section of its own
                    else: m2 = m
                    if m2 > 0: self._piece(*self._block(b, x, a), m2, lo, pos, quat)
                    k += 1
                if n > secf:
                    b, x = u("<2i", d, a + seci + 8 * (n // secf + 1))
                    self._piece(*self._block(b, x, a), 1, n - 1, pos, quat)
            else:
                self._piece(*self._block(blk, idx, a), n, 0, pos, quat)
        for b, f in enumerate(self.bflags):
            if f & 0x100000 and not delta:
                quat[:, b] = np.where((quat[:, b] @ self.align[b])[:, None] < 0, -quat[:, b], quat[:, b])
        walked = np.zeros((n, 3)); last, start = 0, np.zeros(3)
        for k in range(count(nmove, "movement", 1024)):           # mstudiomovement_t, 44 bytes: the root's walk
            m = a + movei + 44 * k
            end, _f, v0, v1, _yaw = u("<2i3f", d, m); vec, at = np.array(u("<3f", d, m + 20)), np.array(u("<3f", d, m + 32))
            for f in range(last, min(end, n - 1) + 1):
                t = (f - last) / max(end - last, 1); dist = v0 * t + .5 * (v1 - v0) * t * t
                walked[f] = start + dist * vec
            last, start = end, at
        self._made[i] = (pos, quat, float(fps), fl, walked)
        return self._made[i]


class Seq:
    __slots__ = ("rig", "index", "name", "activity", "flags", "events", "fade", "size", "param", "prange", "anims", "weights", "layers")

    def __init__(self, rig, k):
        d, o = rig.d, rig.si + 212 * k
        self.rig, self.index = rig, k
        self.name, self.activity, self.flags = cstr(d, o + i4(d, o + 4)), cstr(d, o + i4(d, o + 8)), i4(d, o + 12)
        self.size, self.param = u("<2i", d, o + 68), u("<2i", d, o + 76)
        self.prange = [(u("<f", d, o + 84 + 4 * a)[0], u("<f", d, o + 92 + 4 * a)[0]) for a in (0, 1)]
        self.fade = u("<2f", d, o + 104)
        n = count(self.size[0], "blend", 64) * count(self.size[1], "blend", 64)
        self.anims = u("<%dh" % n, d, o + i4(d, o + 60))
        nb = len(rig.names); w = i4(d, o + 156)
        self.weights = np.array(u("<%df" % nb, d, o + w)) if w else np.ones(nb)
        self.layers = [u("<2hi4f", d, o + i4(d, o + 152) + 24 * j) for j in range(count(i4(d, o + 148), "layer", 64))]
        self.events = [(u("<f", d, e)[0], i4(d, e + 4), d[e + 12:e + 76].split(b"\0")[0].decode("latin-1"))
                       for e in (o + i4(d, o + 28) + 80 * j for j in range(count(i4(d, o + 24), "event", 1024)))]


class Pose:
    """a whole pose, a frame at a time: starts as the bind pose"""

    def __init__(self, rig, f):
        nb = len(rig.names); self.P, self.Q = np.broadcast_to(rig.pos, (f, nb, 3)).copy(), np.broadcast_to(rig.quat, (f, nb, 4)).copy()

    def add(self, on, p, q, w, delta, post):
        P, Q = self.P[:, on], self.Q[:, on]
        if delta: d = qscale(q, w); self.Q[:, on] = qnorm(qmul(Q, d) if post else qmul(d, Q)); self.P[:, on] = P + p * w[..., None]
        else: self.Q[:, on] = slerp(Q, q, w); self.P[:, on] = P + (p - P) * w[..., None]


class Split:
    """what a gesture does to ANY pose under it: a pose X with a share W a joint and frame, then a difference D"""

    def __init__(self, rig, f):
        nb = len(rig.names); b = Pose(rig, f); self.P, self.Q, self.W = b.P, b.Q, np.zeros((f, nb)); self.dP = np.zeros((f, nb, 3)); self.dQ = np.zeros((f, nb, 4)); self.dQ[..., 3] = 1; self.posts = set()

    def add(self, on, p, q, w, delta, post):
        if delta:
            self.posts.add(post); d = qscale(q, w); D = self.dQ[:, on]; self.dQ[:, on] = qnorm(qmul(D, d) if post else qmul(d, D)); self.dP[:, on] += p * w[..., None]
        else:
            W = self.W[:, on]; to = 1 - (1 - W) * (1 - w); k = np.where(to > 0, w / np.maximum(to, 1e-9), 0)
            self.Q[:, on] = slerp(self.Q[:, on], q, k); self.P[:, on] += (p - self.P[:, on]) * k[..., None]; self.W[:, on] = to
            self.dQ[:, on] = qscale(self.dQ[:, on], 1 - w); self.dP[:, on] *= (1 - w)[..., None]


class Model:
    """A model with its include models: `seqs` by lower-case name (the model's own win), poses in its own bones."""

    def __init__(self, path, read):
        self.read, self.rigs, self.missing, self.bad = read, [], [], []
        path = path.replace("\\", "/").lower(); data = read(path)
        if data is None: raise FileNotFoundError(path)
        self._add(path, data, 0)
        self.main = self.rigs[0]
        self.seqs, self.byact = {}, {}
        for r in self.rigs:
            for k in range(r.ns):
                try: s = Seq(r, k)
                except ValueError as e: self.bad.append(("sequence %d" % k, str(e))); continue
                if self.seqs.setdefault(s.name.lower(), s) is s and s.activity: self.byact.setdefault(s.activity.upper(), []).append(s)
        self._maps = {}

    def _add(self, path, data, depth):
        rig = Rig(data, self.read); rig.path = path; self.rigs.append(rig)
        for inc in rig.includes:
            if depth > 8 or any(r.path == inc for r in self.rigs): continue
            d = self.read(inc)
            if d is None: self.missing.append(inc)
            else: self._add(inc, d, depth + 1)

    def _map(self, rig):
        if rig.path not in self._maps:
            at = {n.lower(): i for i, n in enumerate(rig.names)}
            self._maps[rig.path] = np.array([at.get(n.lower(), -1) for n in self.main.names])
        return self._maps[rig.path]

    def _cells(self, s, params):
        """The blend grid's cells and shares for the pose parameters (0, or the nearest allowed, when not given)."""
        ax = []
        for a in (0, 1):
            n = s.size[a]
            if n <= 1 or not 0 <= s.param[a] < len(s.rig.params): ax.append([(0, 1.0)]); continue
            name, (lo, hi) = s.rig.params[s.param[a]][0], s.prange[a]
            v = params.get(name.lower(), 0.0); t = 0 if hi == lo else min(max((v - lo) / (hi - lo), 0), 1)
            c = min(int(t * (n - 1)), n - 2); f = t * (n - 1) - c
            ax.append([(c, 1 - f), (c + 1, f)])
        return [(x + y * s.size[0], wx * wy) for x, wx in ax[0] for y, wy in ax[1] if wx * wy > 1e-6]

    def _raw(self, s, cycles, params):
        """Local pose in the sequence's own rig at `cycles` (0..1)."""
        P = Q = None; total = 0
        for cell, w in self._cells(s, params):
            p, q, _fps, _fl, _w = s.rig.anim(s.anims[cell])
            n = len(p)
            if n == 0: raise ValueError("an animation with no frames")
            f = np.clip(cycles, 0, 1) * (n - 1); a = np.minimum(f.astype(int), n - 1); b = np.minimum(a + 1, n - 1); t = f - a
            pp = p[a] + (p[b] - p[a]) * t[:, None, None]; qq = slerp(q[a], q[b], np.broadcast_to(t[:, None], q[a].shape[:2]))
            total += w; k = w / total
            P, Q = (pp, qq) if P is None else (P + (pp - P) * k, slerp(Q, qq, np.full(Q.shape[:2], k)))
        return P, Q

    def frames(self, s):
        """(frames, fps) of a sequence: its heaviest cell's."""
        cell = max(self._cells(s, {}), key=lambda c: c[1])[0]
        p, _q, fps, _f, _w = s.rig.anim(s.anims[cell]); return len(p), fps

    def _layers(self, s, cycles, params, local):
        """(sequence, its cycles, its share a frame) of the layers a sequence carries: each fades in from start to peak and out from tail to end"""
        for (i, pose, fl, a, b, c, d) in s.layers:
            if bool(fl & AL_LOCAL) != local or not 0 <= i < s.rig.ns: continue
            if not np.isfinite([a, b, c, d]).all(): a = b = c = d = 0.0      # a one-frame move: its marks were divided by nothing; it counts as always on
            x, k, cyc = cycles, np.ones(len(cycles)), cycles
            if fl & AL_POSE: x = np.full(len(cycles), params.get(s.rig.params[pose][0].lower(), 0.0) if 0 <= pose < len(s.rig.params) else 0.0)
            if a != d:
                if b != a: k = np.where(x < b, (x - a) / (b - a), k)
                if d != c: k = np.where((x > c) & (x >= b), (d - x) / (d - c), k)
                k = np.where((x < a) | (x >= d), 0, np.clip(k, 0, 1))
                if fl & AL_SPLINE: k = k * k * (3 - 2 * k)
                if not fl & AL_POSE: cyc = np.clip((cycles - a) / (d - a), 0, 1)
            yield Seq(s.rig, i), cyc, k, (x > c) & bool(fl & AL_XFADE), bool(fl & AL_NOBLEND)

    def lay(self, s, cycles, w, to, params=None, depth=0):
        """Lays a sequence with all its layers on `to` (a Pose or a Split), strength w a frame, as the engine's AccumulatePose does"""
        params = params or {}; nb = len(self.main.names); mp = self._map(s.rig); ok = mp >= 0
        g = np.zeros(nb); g[ok] = s.weights[mp[ok]]; on = g > 0
        if on.any():
            p, q = self._raw(s, cycles, params); p, q = p[:, mp[on]], q[:, mp[on]]
            loc = [x for x in self._layers(s, cycles, params, True)] if depth < 4 else []
            if loc:
                full = Pose(self.main, len(cycles)); full.P[:, on], full.Q[:, on] = p, q
                for l, cyc, k, _x, _n in loc: self.lay(l, cyc, k, full, params, depth + 1)
                p, q = full.P[:, on], full.Q[:, on]
            to.add(on, p, q, w[:, None] * g[on][None], bool(s.flags & DELTA), bool(s.flags & POST))
        for l, cyc, k, cross, free in self._layers(s, cycles, params, False) if depth < 4 else ():
            lw = k if free else np.where(cross, k * w / np.maximum(1 - w + k * w, 1e-9), k * w)
            if (lw > 0).any(): self.lay(l, cyc, lw, to, params, depth + 1)

    def pose(self, s, cycles, params=None, depth=0, onto=None):
        """Local pos [f, bones, 3], quat [f, bones, 4] in the main model's bones."""
        cycles = np.asarray(cycles, float); to = Pose(self.main, len(cycles)); self.lay(s, cycles, np.ones(len(cycles)), to, params); return to.P, to.Q

    def speed(self, s):
        """Ground speed in metres a second of the walk the animation carries."""
        try:
            _p, _q, fps, _f, w = s.rig.anim(s.anims[max(self._cells(s, {}), key=lambda c: c[1])[0]])
            return float(np.linalg.norm(w[-1] - w[0]) * .0254 * fps / max(len(w) - 1, 1)) if len(w) else 0.0
        except ValueError: return 0.0


def quat_mat(q):
    x, y, z, w = np.moveaxis(q, -1, 0)
    return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], -1),
                     np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], -1),
                     np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1)], -2)


def world(P, Q, parent):
    """Local pose -> model-space 3x4 per bone, [f, bones, 3, 4]."""
    R = quat_mat(Q); out = np.zeros(P.shape[:2] + (3, 4))
    for b, p in enumerate(parent):
        if p < 0: out[:, b, :, :3], out[:, b, :, 3] = R[:, b], P[:, b]
        else:
            A = out[:, p, :, :3]
            out[:, b, :, :3] = A @ R[:, b]; out[:, b, :, 3] = (A @ P[:, b, :, None])[..., 0] + out[:, p, :, 3]
    return out
