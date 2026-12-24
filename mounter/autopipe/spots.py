"""hl2ws: an own spot for a Workshop map inside the Maps tab's sea spot (collision tile 781C57A841438E9B; maps.h refuses any at/start
outside its x/y box, and check_maps wants the whole drawn map inside it). Read only, except the registry spots.json here.
A spot (heading 0, so the drawn box is the map's GTA-local box + at) must:
  - lie inside the tile's x/y box, 10 m in from its edge;
  - keep 50 m from every drawn HL2 map box in maps_info.json (69 maps, all around (450, 7760)) and from Workshop maps placed before;
  - keep 50 m from GTA things above the water: tiles and map files of at most 600 m whose box top is above z 1 m
    (maplab5 dry.py / w5.py's rule; the mounter's zbn\\boxes.pkl + the mounter's realmap1\\data\\index.pkl);
  - if possible, also miss the meshdraw.ini Lost Coast test mesh (at -369, 7860; a test, not a maps.txt spot).
Of the spots that fit, the one nearest (450, 7760) is taken (5 m grid). Bigger maps should be placed first."""
import os, json, pickle
HERE = os.path.dirname(os.path.abspath(__file__))
AG = os.path.dirname(HERE)
if not os.path.isdir(os.path.join(AG, "zbn")):   # this copy lives in r10\\bigmaps: the measured boxes are read from the shared folder
    AG = os.path.dirname(os.path.dirname(AG))
TILE = (-1324.9, 1024.0, 7147.9, 8364.8)
EDGE, GAP, STEP = 10.0, 50.0, 5.0
CENTER = (450.0, 7760.0)
REG = os.environ.get("AUTOPIPE_SPOTS") or os.path.join(HERE, "spots.json")   # autopipe: a test run keeps its own registry
LC_TEST = (-369.0 - 342.33, -369.0 + 78.03, 7860.0 - 13.31, 7860.0 + 95.69)   # d2_lostcoast_full_v2_ropes.glb box + its ini at
_cache = {}


def hl2_boxes():
    if not os.path.isfile(os.path.join(os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"), "hl2", "maps_info.json")):
        return []
    mi = json.load(open(os.path.join((os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out")), "hl2", "maps_info.json")))
    return [("hl2 " + m["map"], (b[0][0], b[1][0], b[0][1], b[1][1])) for m in mi["maps"] for b in [m["draw_bounds_gta_world_m"]]]


def land_boxes():
    if "land" not in _cache and not os.path.isfile(os.path.join(AG, "realmap1", "data", "index.pkl")):
        _cache["land"] = None   # no GTA map index here (a player's PC): no own spot, the shared one
    if "land" not in _cache:
        X = pickle.load(open(os.path.join(AG, "realmap1", "data", "index.pkl"), "rb"))
        B = pickle.load(open(os.path.join(AG, "zbn", "boxes.pkl"), "rb"))
        out = []
        R = (TILE[0] - 700, TILE[1] + 700, TILE[2] - 700, TILE[3] + 700)
        for lab, a in [("tile %016x" % h, v[0] + v[1]) for h, v in B.items()] + [("file %016x" % o["name"], o["box"][12:18]) for o in X]:
            if a[5] > 1.0 and max(a[3] - a[0], a[4] - a[1]) <= 600 and a[3] >= R[0] and a[0] <= R[1] and a[4] >= R[2] and a[1] <= R[3]:
                out.append(("gta " + lab, (a[0], a[3], a[1], a[4])))
        _cache["land"] = out
    return _cache["land"]


def hit(r, b, gap):
    return r[0] < b[1] + gap and r[1] > b[0] - gap and r[2] < b[3] + gap and r[3] > b[2] - gap


def registry():
    return json.load(open(REG)) if os.path.isfile(REG) else {}


def find(item, name, lo, hi, save=True):
    """lo/hi: the map's GTA-local drawn box (metres). Returns {"at": [x, y] or None, "why": ..., ...}."""
    key = "%s/%s" % (item, name)
    reg = registry()
    others = [("workshop " + k, tuple(v["box"])) for k, v in reg.items() if k != key]
    hard = hl2_boxes() + others
    land = land_boxes()
    if land is None:
        return {"at": None, "why": "no GTA map index on this PC: the shared spot", "map_size_m": [round(hi[0] - lo[0], 1), round(hi[1] - lo[1], 1)]}
    import numpy as np
    w, h = hi[0] - lo[0], hi[1] - lo[1]
    # candidate lower-left corners on a 5 m grid; an obstacle forbids the corners whose box would come within `gap` of it
    xs = np.arange(TILE[0] + EDGE, TILE[1] - EDGE - w + 1e-6, STEP)
    ys = np.arange(TILE[2] + EDGE, TILE[3] - EDGE - h + 1e-6, STEP)
    best = {True: None, False: None}   # avoids the Lost Coast test mesh -> (distance, x, y)
    if len(xs) and len(ys):
        X, Y = np.meshgrid(xs, ys, indexing="ij")

        def blocked(boxes, gap):
            m = np.zeros(X.shape, bool)
            for b in boxes:
                m |= (X < b[1] + gap) & (X + w > b[0] - gap) & (Y < b[3] + gap) & (Y + h > b[2] - gap)
            return m
        free = ~blocked([b for _, b in hard] + [b for _, b in land], GAP)
        nolc = ~blocked([LC_TEST], 0.0)
        D = np.hypot(X + w / 2 - CENTER[0], Y + h / 2 - CENTER[1])
        for ok_lc, m in ((True, free & nolc), (False, free)):
            if m.any():
                i = np.unravel_index(np.argmin(np.where(m, D, np.inf)), D.shape)
                best[ok_lc] = (float(D[i]), float(X[i]), float(Y[i]))
    pick = best[True] or best[False]
    res = {"rule": __doc__.split("\n", 1)[1].strip(), "map_size_m": [round(w, 1), round(h, 1)]}
    if not pick:
        # how much room there is at all: the widest free square (for the report)
        res.update(at=None, why="no place in the tile's x/y box is %.0f x %.0f m free of the HL2 maps' boxes, Workshop maps placed "
                                "before and GTA things above the water (50 m gap each)" % (w, h))
        return res
    _, x, y = pick
    at = [round(x - lo[0], 1), round(y - lo[1], 1)]
    box = [round(x, 1), round(x + w, 1), round(y, 1), round(y + h, 1)]
    res.update(at=at, box_x0_x1_y0_y1=box, overlaps_lost_coast_ini_test=best[True] is None)
    if save:
        reg[key] = {"box": box, "at_xy": at}
        json.dump(reg, open(REG, "w"), indent=1)
    return res
