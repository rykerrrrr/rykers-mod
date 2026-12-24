"""HL2 rope entities (move_rope / keyframe_rope) -> resting shape -> thin tubes.

How Source does it (Source SDK 2013 code as remembered, not opened here: every number below is marked):
  - server rope.cpp, CRopeKeyframe::Activate: a keyframe whose NextKey names another keyframe owns ONE rope piece from
    itself to that keyframe, drawn with ITS OWN Slack / Width / Subdiv / RopeMaterial / TextureScale. A keyframe with
    no NextKey makes no rope (it is only an end point), unless "Start Dangling" is set.
  - server RecalculateLength: m_RopeLength = (int) straight distance between the two end points.
  - client c_rope.cpp RecomputeSprings: spring length = (m_RopeLength + Slack + ROPESLACK_FUDGEFACTOR) / (nodes - 1),
    with ROPESLACK_FUDGEFACTOR = -100 (GUESS on the exact value: so Slack 100 = just the straight distance).
  - client physics (rope_physics.cpp / simple_physics.cpp): Verlet points, gravity ROPE_GRAVITY = (0, 0, -1500)
    units/s^2, fixed step 1/50 s, then 3 passes over the springs; a spring only pulls when it is LONGER than its rest
    length (a rope, not a rod), each end moves half; the two end points are put back after each pass.
    The comment there says the passes are repeated "or gravity wins and you cannot get straight ropes": the solver does
    not fully converge, so the rope stretches a little under gravity. Our relaxation runs the very same steps until
    nothing moves, so it lands on the same resting shape, stretch included.
  - nodes: ROPE_MAX_SEGMENTS = 10 points for map ropes (GUESS), drawn as a Catmull-Rom spline with Subdiv extra points
    between each pair (Subdiv: 0..8, keyvalue).
  - drawn as a camera-facing strip Width units wide, texture across the strip, V along it at "4 texels per inch",
    divided by TextureScale (Hammer's help text; GUESS on the exact formula).
  - wind: random gusts push ropes closer than rope_wind_dist (1000 units) to the camera (c_rope.cpp). Not baked.
"""
from .nums import floats
import numpy as np

GRAVITY = 1500.0     # units/s^2 (ROPE_GRAVITY)
STEP = 1.0 / 50.0    # s (CSimplePhysics::Init(1/50))
PASSES = 3           # spring passes per step
NODES = 10           # ROPE_MAX_SEGMENTS (GUESS: map ropes use the maximum)
FUDGE = -100         # ROPESLACK_FUDGEFACTOR (GUESS on the value)
MAX_SUBDIV = 8
DAMP = 0.9           # velocity kept per step: only to get there sooner; the resting point does not depend on it


def f(e, k, d=0.0):
    try:
        return float(e.get(k, d))
    except (TypeError, ValueError):
        return d


def org(e):
    v = floats(e.get("origin"))
    return np.array(v + [0.0] * (3 - len(v)))


def gather(ents):
    """-> (pieces, notes). A piece: start keyframe, end keyframe (or None when dangling), its keyvalues."""
    keys = [e for e in ents if e.get("classname") in ("move_rope", "keyframe_rope")]
    named = {}
    for e in ents:
        if e.get("targetname"):
            named.setdefault(e["targetname"].lower(), []).append(e)
    referenced = {e["nextkey"].lower() for e in keys if e.get("nextkey")}
    pieces, notes = [], []
    for e in keys:
        nm = e.get("targetname") or "(no name, at %s)" % " ".join("%.0f" % x for x in org(e))
        nk = e.get("nextkey", "").strip()
        dang = f(e, "dangling") != 0
        if nk:
            tg = [t for t in named.get(nk.lower(), []) if t.get("classname") in ("move_rope", "keyframe_rope")]
            if not tg:
                notes.append({"rope": nm, "why": "NextKey '%s' names no rope keyframe: no rope (Source draws none either)" % nk})
                continue
            if len(tg) > 1:
                notes.append({"rope": nm, "why": "NextKey '%s' names %d keyframes; the first one is used (GUESS: Source "
                              "takes the first it finds)" % (nk, len(tg))})
            pieces.append({"start": e, "end": tg[0], "name": nm, "dangling": dang})
        elif dang:
            pieces.append({"start": e, "end": None, "name": nm, "dangling": True})
        elif nm.lower() not in referenced and e.get("classname") == "move_rope":
            notes.append({"rope": nm, "why": "move_rope with no NextKey that no other keyframe points at: makes no rope"})
    return pieces, notes, named


def chains(pieces):
    """Group pieces into chains (start keyframe -> ... -> last), for the report."""
    nxt = {id(p["start"]): p for p in pieces}
    ends = {id(p["end"]) for p in pieces if p["end"] is not None}
    out = []
    for p in pieces:
        if id(p["start"]) in ends:
            continue
        c, q, seen = [], p, set()
        while q is not None and id(q["start"]) not in seen:
            seen.add(id(q["start"])); c.append(q)
            q = nxt.get(id(q["end"])) if q["end"] is not None else None
        out.append(c)
    loose = [p for p in pieces if not any(p in c for c in out)]   # loops
    if loose:
        out.append(loose)
    return out


def rest_shape(a, b, length, n=NODES, hang=False, max_steps=40000):
    """The Verlet rope of Source, run until it stops moving. a, b: end points (units); length: whole rope length.
    hang: only the first end is held. Returns (points (n,3), steps, still moving at the end?)."""
    a = np.asarray(a, float); b = np.asarray(b, float)
    t = np.linspace(0, 1, n)[:, None]
    P = a + (b - a) * t
    prev = P.copy()
    s = max(length, 1e-3) / (n - 1)
    g = np.array([0.0, 0.0, -GRAVITY * STEP * STEP])
    moved = 1.0
    for step in range(max_steps):
        v = (P - prev) * DAMP
        prev = P.copy()
        P = P + v + g
        for _ in range(PASSES):
            for i in range(n - 1):
                d = P[i] - P[i + 1]
                L = float(np.sqrt(d @ d))
                if L > s:
                    c = d * (0.5 * (1.0 - s / L))
                    P[i] -= c; P[i + 1] += c
            P[0] = a
            if not hang:
                P[-1] = b
        moved = float(np.abs(P - prev).max())
        if step > 100 and moved < 1e-5:
            return P, step + 1, False
    return P, max_steps, moved > 1e-3


def catenary_sag(a, b, length):
    """Deepest drop below the straight line for an ideal hanging chain of this length (units), or None."""
    a = np.asarray(a, float); b = np.asarray(b, float)
    h = float(np.hypot(*(b - a)[:2])); v = float(b[2] - a[2])
    if h < 1.0 or length <= np.hypot(h, v) + 1e-6:
        return 0.0 if h >= 1.0 else None
    k = np.sqrt(length * length - v * v)
    lo, hi = 1e-6, 1e9                      # solve 2 c sinh(h / 2c) = k for c
    for _ in range(200):
        c = np.sqrt(lo * hi)
        if 2 * c * np.sinh(min(h / (2 * c), 700)) > k:
            lo = c
        else:
            hi = c
    c = np.sqrt(lo * hi)
    x0 = h / 2 - c * np.arctanh(np.clip(v / length, -0.999999, 0.999999))
    x = np.linspace(0, h, 2001)
    y = c * np.cosh((x - x0) / c); y -= y[0]
    return float((v * x / h - y).max())


def catmull(P, sub):
    """Catmull-Rom through the nodes with `sub` extra points between each pair (end tangents from mirrored points)."""
    if sub <= 0 or len(P) < 3:
        return P.copy()
    Q = np.vstack([2 * P[0] - P[1], P, 2 * P[-1] - P[-2]])
    out = []
    for i in range(1, len(Q) - 2):
        p0, p1, p2, p3 = Q[i - 1], Q[i], Q[i + 1], Q[i + 2]
        for k in range(sub + 1):
            t = k / (sub + 1)
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                              + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    out.append(P[-1])
    return np.array(out)


def tube(C, radius, sides, v_per_unit):
    """Curve points C (m, any axes) -> thin closed tube: positions, normals, uv, triangles. No end caps (the ends
    sit in walls and poles; caps would add 2 x sides triangles each for a 1-5 cm disc)."""
    C = np.asarray(C, float)
    keep = np.r_[True, np.linalg.norm(np.diff(C, axis=0), axis=1) > 1e-6]
    C = C[keep]
    if len(C) < 2:
        return None
    # even spacing along the length, never closer than the radius (short ropes with bunched points fold the tube)
    s0 = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(C, axis=0), axis=1))]
    m = int(max(2, min(len(C), s0[-1] / max(radius, 1e-6) + 1)))
    t = np.linspace(0, s0[-1], m)
    C = np.stack([np.interp(t, s0, C[:, k]) for k in range(3)], 1)
    T = np.gradient(C, axis=0)
    # a point where the curve turns right back (hairpin) has a zero central difference: use the step after it
    # instead (or before it, at the end), else that ring gets half-length normals (seen once, d2_coast_04)
    fwd = np.diff(C, axis=0)
    for i in np.where(np.linalg.norm(T, axis=1) < 1e-9)[0]:
        T[i] = fwd[min(i, len(fwd) - 1)]
    T /= np.maximum(np.linalg.norm(T, axis=1, keepdims=True), 1e-12)
    # parallel transport frame
    ref = np.array([0.0, 1.0, 0.0]) if abs(T[0][1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    N0 = np.cross(T[0], ref); N0 /= np.linalg.norm(N0)
    Ns = [N0]
    for i in range(1, len(C)):
        n = Ns[-1] - T[i] * (Ns[-1] @ T[i])
        ln = np.linalg.norm(n)
        if ln < 1e-9:
            n = np.cross(T[i], ref); ln = np.linalg.norm(n)
        Ns.append(n / ln)
    Ns = np.array(Ns); Bs = np.cross(T, Ns)
    Bs /= np.maximum(np.linalg.norm(Bs, axis=1, keepdims=True), 1e-12)
    ang = np.linspace(0, 2 * np.pi, sides + 1)
    ring = np.cos(ang)[None, :, None] * Ns[:, None, :] + np.sin(ang)[None, :, None] * Bs[:, None, :]  # (m, s+1, 3)
    pos = (C[:, None, :] + radius * ring).reshape(-1, 3)
    nrm = ring.reshape(-1, 3)
    s = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(C, axis=0), axis=1))]
    u = np.tile(ang / (2 * np.pi), len(C))
    v = np.repeat(s * v_per_unit, sides + 1)
    m, w = len(C), sides + 1
    i, j = np.meshgrid(np.arange(m - 1), np.arange(sides), indexing="ij")
    a = (i * w + j).ravel(); b = a + 1; c = a + w; d = c + 1
    tri = np.concatenate([np.stack([a, c, b], 1), np.stack([b, c, d], 1)])
    # outward winding check (right hand normal must point away from the centre line)
    p = pos[tri]; fn = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    if (fn * nrm[tri[:, 0]]).sum() < 0:
        tri = tri[:, ::-1]
    return pos, nrm, np.stack([u, v], 1), tri, float(s[-1])
