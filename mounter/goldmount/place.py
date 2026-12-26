"""place.py: where a map goes that spots.py finds no free place for, or that has ground below the sea. No files, no game: numbers in, numbers out.
Everything in metres; `lo`/`hi` is the map's drawn box in its own frame (GTA axes, heading 0), `land` the game's things [(x0, x1, y0, y1, top z)].

Rules, in order:
  z  - a map with its own open sea: that sea at GTA's sea level (the build step does it, this only leaves it alone);
     - else its lowest DRAWN point at FLOOR_Z, so that no cellar, canal or pit fills with the sea;
     - a start above the highest allowed z: as low as that needs, and `wet` says how much of the map is then under the sea.
  xy - only ONE mounted map is shown at a time, so other maps don't count, only the game's own things;
     - the drawn box free of them by GAP where possible, wherever the map fits, also partly outside the spot's box: the visit ends REACH outside it,
       so a map may stand out by REACH - MARGIN. A whole Source map (1664 m) stands out by 224 m;
     - no free place: the place where the things under it are lowest, and the map lifted over them ("lifted");
     - wider than even that: "slide": the map must be moved under the player by whole cells, as endless ground is (ground_core.h)."""
import numpy as np
BOX = (-1324.9, 1024.0, 7147.9, 8364.8); Z = (-300.3, 500.0); REACH, MARGIN, GAP, STEP, FLOOR_Z = 800.0, 100.0, 50.0, 10.0, 4.4


def choose(lo, hi, start, land, own_sea=False, floor=None):
    w, h = hi[0] - lo[0], hi[1] - lo[1]; out = REACH - MARGIN; why = []
    mid = [(lo[k] + hi[k]) / 2 for k in (0, 1)]; st = list(start) if start else [mid[0], mid[1], floor if floor is not None else lo[2]]
    if not all(lo[k] <= st[k] <= hi[k] for k in (0, 1)):
        why.append("the start is outside the map: its middle instead"); st = [mid[0], mid[1], floor if floor is not None else lo[2]]
    z = FLOOR_Z - (floor if own_sea and floor is not None else lo[2]); r = {"wet": 0.0, "lift": 0.0}
    if w > BOX[1] - BOX[0] + 2 * out or h > BOX[3] - BOX[2] + 2 * out:
        r.update(mode="slide", at=[round((BOX[0] + BOX[1]) / 2 - st[0], 1), round((BOX[2] + BOX[3]) / 2 - st[1], 1)])
    else:
        # `at` and the start inside the box, the drawn box within `out` of it
        rng = lambda k, a, b, s: (max(a, a - st[k], a - out - lo[k]) + 1, min(b, b - st[k], b + out - hi[k]) - 1)
        (x0, x1), (y0, y1) = rng(0, BOX[0], BOX[1], w), rng(1, BOX[2], BOX[3], h)
        if x0 > x1 or y0 > y1:
            return {"mode": "none", "at": None, "why": "its start is too far from its own middle for the spot"}
        X, Y = np.meshgrid(np.arange(x0, x1 + 1e-6, STEP), np.arange(y0, y1 + 1e-6, STEP), indexing="ij"); top = np.full(X.shape, -1e9)
        for b in land:
            m = (X + lo[0] < b[1] + GAP) & (X + hi[0] > b[0] - GAP) & (Y + lo[1] < b[3] + GAP) & (Y + hi[1] > b[2] - GAP); top[m] = np.maximum(top[m], b[4])
        far = np.hypot(X + mid[0] - (BOX[0] + BOX[1]) / 2, Y + mid[1] - (BOX[2] + BOX[3]) / 2)
        i = np.unravel_index(np.argmin(np.maximum(top, 0) * 1e5 + far), far.shape); r["at"] = [round(float(X[i]), 1), round(float(Y[i]), 1)]
        if top[i] > 0:
            r["lift"] = round(max(0.0, float(top[i]) + 10 - (z + lo[2])), 1); z += r["lift"]
        r["mode"] = "lifted" if r["lift"] else "sea" if own_sea else "free"
    most = min(Z[1], Z[1] - st[2]) - 1
    if z > most:
        r["wet"] = round(max(0.0, FLOOR_Z - (most + lo[2])), 1); z = most; why.append("its start would be over z %.0f" % Z[1])
    r["at"] += [round(z, 2)]; r["start"] = [round(r["at"][k] + st[k], 2) for k in range(3)]; r["why"] = "; ".join(why)
    r["stands_out"] = round(max(0.0, BOX[0] - r["at"][0] - lo[0], r["at"][0] + hi[0] - BOX[1], BOX[2] - r["at"][1] - lo[1], r["at"][1] + hi[1] - BOX[3]), 1)
    return r


class _SafeUnpickler:
    ALLOWED = {("builtins", n) for n in ("dict", "list", "tuple", "set", "frozenset", "int", "float", "str", "bytes", "bool", "complex")} | {("collections", "OrderedDict")}


def _load_pickle(path):
    import pickle
    class U(pickle.Unpickler):
        def find_class(self, module, name):
            if (module, name) not in _SafeUnpickler.ALLOWED:
                raise pickle.UnpicklingError("pickle: class not allowed (%s.%s)" % (module, name))
            return super().find_class(module, name)
    with open(path, "rb") as f:
        return U(f).load()


def land(spots):
    """The game's things above the water near the spot, with their tops (spots.py's rule: at most 600 m wide)."""
    import os
    ip, bp = os.path.join(spots.AG, "realmap1", "data", "index.pkl"), os.path.join(spots.AG, "zbn", "boxes.pkl")
    if not (os.path.isfile(ip) and os.path.isfile(bp)):
        return []
    try:
        X, B = _load_pickle(ip), _load_pickle(bp)
        if not isinstance(X, list) or not isinstance(B, dict):
            return []
        a = [v[0] + v[1] for v in B.values()] + [o["box"][12:18] for o in X]
        return [(b[0], b[3], b[1], b[4], b[5]) for b in a if b[5] > 1 and max(b[3] - b[0], b[4] - b[1]) <= 600
                and b[3] >= BOX[0] - 800 and b[0] <= BOX[1] + 800 and b[4] >= BOX[2] - 800 and b[1] <= BOX[3] + 800]
    except Exception:
        return []
