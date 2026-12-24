"""The pose a model stands in when the game draws it: sequence 0 (or a named one), frame 0. A model's stored vertices are its bind
pose; for a $staticprop model that is what is drawn, for every other one the first animation may turn or shift it (a door: 90 degrees).
bones(mdl bytes, read, anim) -> (4x4 matrix per bone, bind pose to drawn pose, model space, inches) or None when they are the same;
raises ValueError when the data can't be read (the caller keeps the bind pose and says so)."""
import struct
import numpy as np
STATICPROP = 0x10
RAWPOS, RAWROT, ANIMPOS, ANIMROT, DELTA, RAWROT2 = 1, 2, 4, 8, 0x10, 0x20


def _u(f, d, o):
    if o < 0 or o + struct.calcsize(f) > len(d):
        raise ValueError("pose: offset %d outside %d bytes" % (o, len(d)))
    return struct.unpack_from(f, d, o)


def _quat(q):
    q = np.array(q, float); n = np.linalg.norm(q)
    x, y, z, w = q / n if n > 1e-9 else (0, 0, 0, 1)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _euler(r):   # RadianEuler: Rz Ry Rx
    cx, cy, cz = np.cos(r); sx, sy, sz = np.sin(r)
    return np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]) @ \
        np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])


def _first(d, base, o, frame=0):   # one frame of a run-length track: {u8 valid, u8 total} then the values; past "valid" the last one stays
    if not o:
        return 0
    p = base + o
    while True:
        valid, total = _u("<BB", d, p)
        if not valid or not total:
            raise ValueError("pose: empty track")
        if frame < total:
            return _u("<h", d, p + 2 * min(frame + 1, valid))[0]
        frame -= total; p += 2 + 2 * valid


def _str(d, o):
    _u("<B", d, o)
    return d[o:d.index(b"\0", o)].decode("latin-1").lower()


def flags(d):
    return _u("<i", d, 152)[0]


def sequence(d, anim):
    """Index of the sequence with this name (or activity), else 0."""
    n, si = _u("<2i", d, 188)
    for i in range(min(n, 4096)) if anim else ():
        o = si + 212 * i
        if anim in (_str(d, o + _u("<i", d, o + 4)[0]), _str(d, o + _u("<i", d, o + 8)[0])):
            return i
    return 0


def bones(d, read=None, anim=None, frame=0, raw=False):
    """frame, raw: that frame of the sequence, and the matrices also when they are the bind pose (things.py: what moves in a model)"""
    if flags(d) & STATICPROP:
        return None
    nb, bi = _u("<2i", d, 156); na, ai, ns, si = _u("<4i", d, 180)
    if not 0 < nb <= 256 or ns < 1 or na < 1:
        return None
    B = []
    for i in range(nb):
        o = bi + 216 * i
        p2b = np.eye(4); p2b[:3] = np.array(_u("<12f", d, o + 96)).reshape(3, 4)
        B.append((_u("<i", d, o + 4)[0], np.array(_u("<3f", d, o + 32)), _u("<4f", d, o + 44), np.array(_u("<3f", d, o + 60)),
                  np.array(_u("<3f", d, o + 72)), np.array(_u("<3f", d, o + 84)), p2b))
    so = si + 212 * sequence(d, (anim or "").lower())
    k = _u("<h", d, so + _u("<i", d, so + 60)[0])[0]
    if not 0 <= k < na:
        raise ValueError("pose: animation %d of %d" % (k, na))
    a = ai + 100 * k
    if _u("<i", d, a + 12)[0] & 0x40:
        raise ValueError("pose: frame-packed animation, not read")
    blk, idx = _u("<2i", d, a + 52); sec, per = _u("<2i", d, a + 80)
    if per > 0 and sec:
        blk, idx = _u("<2i", d, a + sec + 8 * (frame // per)); frame %= per
    src, p = d, a + idx
    if blk > 0:   # the frames are in the .ani file
        name, nblk, tab = _u("<3i", d, 348)
        if not read or blk >= nblk:
            raise ValueError("pose: animation block %d missing" % blk)
        src = read(_str(d, name).replace("\\", "/"))
        if src is None:
            raise ValueError("pose: its .ani file is missing")
        p = _u("<i", d, tab + 8 * blk)[0] + idx
    loc = [(_quat(b[2]), b[1]) for b in B]
    for _ in range(nb + 1 if (idx or blk > 0) else 0):
        bone, f, nx = _u("<BBh", src, p)
        if bone >= nb:
            break
        b = B[bone]; q = p + 4; R, T = loc[bone]
        if f & RAWROT2:
            v, = _u("<Q", src, q); q += 8
            x, y, z = [(((v >> s) & 0x1FFFFF) - 1048576) / 1048576.5 for s in (0, 21, 42)]
            R = _quat((x, y, z, max(0, 1 - x * x - y * y - z * z) ** .5 * (-1 if v >> 63 else 1)))
        elif f & RAWROT:
            x, y, z = _u("<3H", src, q); q += 6
            neg = z >> 15; x, y, z = (x - 32768) / 32768, (y - 32768) / 32768, ((z & 0x7FFF) - 16384) / 16384
            R = _quat((x, y, z, max(0, 1 - x * x - y * y - z * z) ** .5 * (-1 if neg else 1)))
        elif f & ANIMROT:
            R = _euler((0 if f & DELTA else b[3]) + np.array([_first(src, q, x, frame) for x in _u("<3h", src, q)]) * b[5]); q += 6
        if f & RAWPOS:
            T = np.frombuffer(src[q:q + 6], "<f2").astype(float)
        elif f & ANIMPOS:
            T = (0 if f & DELTA else b[1]) + np.array([_first(src, q, x, frame) for x in _u("<3h", src, q)]) * b[4]
        loc[bone] = (R, T)
        if nx <= 0:
            break
        p += nx
    W, out = [], []
    for i, b in enumerate(B):
        M = np.eye(4); M[:3, :3], M[:3, 3] = loc[i]
        if b[0] >= i:
            raise ValueError("pose: bone %d comes before its parent" % i)
        W.append(W[b[0]] @ M if b[0] >= 0 else M)
        out.append(W[i] @ b[6])
    out = np.array(out)
    if not np.isfinite(out).all() or np.abs(out[:, :3, 3]).max() > 1e5:
        raise ValueError("pose: numbers out of range")
    return None if not raw and np.abs(out - np.eye(4)).max() < 2e-3 else out


def apply(M, V):
    """Vertices of a VVD (w, b, nb, pos, nrm) in the pose M: weighted by their bones. -> pos, nrm (float64)"""
    P, N = V["pos"].astype(float), V["nrm"].astype(float)
    w = V["w"].astype(float).copy(); j = np.minimum(V["b"].astype(int), len(M) - 1); nb = V["nb"]
    for k in range(3):
        w[nb <= k, k] = 0
    s = w.sum(1); w[s <= 0] = [1, 0, 0]; w /= w.sum(1, keepdims=True)
    X = np.einsum("nk,nkab->nab", w, M[j])
    return np.einsum("nab,nb->na", X[:, :3, :3], P) + X[:, :3, 3], np.einsum("nab,nb->na", X[:, :3, :3], N)
