"""hl2ws: an own spot for a Workshop map inside the Maps tab's sea spot (collision tile 781C57A841438E9B; maps.h refuses any at/start
outside its x/y box, and check_maps wants the whole drawn map inside it). Read only, except the registry spots.json here.
A spot (heading 0, so the drawn box is the map's GTA-local box + at) must:
  - lie inside the tile's x/y box, 10 m in from its edge;
  - keep 50 m from every drawn HL2 map box in maps_info.json (69 maps, all around (450, 7760)) and from Workshop maps placed before;
  - keep 50 m from GTA things above the water: tiles and map files of at most 600 m whose box top is above z 1 m
    (maplab5 dry.py / w5.py's rule; the mounter's zbn\\boxes.pkl + the mounter's realmap1\\data\\index.pkl);
  - if possible, also miss the meshdraw.ini Lost Coast test mesh (at -369, 7860; a test, not a maps.txt spot).
Of the spots that fit, the one nearest (450, 7760) is taken (5 m grid). Bigger maps should be placed first."""
import os, json, math, pickle, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
AG = ROOT
if not os.path.isdir(os.path.join(AG, "zbn")):   # this copy lives in r10\\bigmaps: the measured boxes are read from the shared folder
    AG = os.path.dirname(os.path.dirname(AG))
TILE = (-1324.9, 1024.0, 7147.9, 8364.8)
EDGE, GAP, STEP = 10.0, 50.0, 5.0
CENTER = (450.0, 7760.0)
REG = os.environ.get("AUTOPIPE_SPOTS") or os.path.join(os.environ.get("RYKERS_MAPS_OUT") or os.path.join(ROOT, "mount", "out"), "cache", "work", "spots.json")
LEGACY = os.path.join(HERE, "spots.json")   # where 0.10.1 and earlier kept the registry
LC_TEST = (-369.0 - 342.33, -369.0 + 78.03, 7860.0 - 13.31, 7860.0 + 95.69)   # d2_lostcoast_full_v2_ropes.glb box + its ini at
_cache = {}


class RegistryError(RuntimeError):
    """Placement data is unreadable or damaged: don't place from an empty or partial set of obstacles."""


def _finite(x):
    if isinstance(x, bool) or not isinstance(x, (int, float)):
        return False
    try:
        return math.isfinite(x)
    except (OverflowError, TypeError, ValueError):
        return False


def _finite_box(box):
    return isinstance(box, (list, tuple)) and len(box) == 4 and all(_finite(x) for x in box)


class _SafeUnpickler(pickle.Unpickler):
    ALLOWED = {("builtins", n) for n in ("dict", "list", "tuple", "set", "frozenset", "int", "float", "str", "bytes", "bool", "complex")} | {("collections", "OrderedDict")}

    def find_class(self, module, name):
        if (module, name) not in self.ALLOWED:
            raise pickle.UnpicklingError("pickle: class not allowed (%s.%s)" % (module, name))
        return super().find_class(module, name)


def load_pickle(path):
    """Load the placement data without letting it run arbitrary code."""
    with open(path, "rb") as f:
        return _SafeUnpickler(f).load()


def _broken(path):
    try:
        if os.path.isfile(path):
            shutil.copyfile(path, path + ".broken")
    except OSError:
        pass


def hl2_boxes():
    p = os.path.join(os.environ.get("RYKERS_MAPS_OUT") or os.path.join(ROOT, "mount", "out"), "hl2", "maps_info.json")
    if not os.path.isfile(p):
        return []
    try:
        if os.path.getsize(p) > (64 << 20):
            raise ValueError("maps_info.json is too large")
        with open(p, encoding="utf-8") as f:
            mi = json.load(f)
        if not isinstance(mi, dict) or not isinstance(mi.get("maps"), list):
            raise ValueError("maps_info.json: not an object with maps")
        out = []
        for m in mi["maps"]:
            if not isinstance(m, dict):
                raise ValueError("maps_info.json: bad map record")
            b = m["draw_bounds_gta_world_m"]
            if not isinstance(b, (list, tuple)) or len(b) < 2 or not isinstance(b[0], (list, tuple)) or not isinstance(b[1], (list, tuple)) \
                    or len(b[0]) < 2 or len(b[1]) < 2:
                raise ValueError("maps_info.json: bad bounds")
            box = (b[0][0], b[1][0], b[0][1], b[1][1])
            if not _finite_box(box):
                raise ValueError("maps_info.json: non-finite bounds")
            out.append(("hl2 " + str(m["map"]), box))
        return out
    except (OSError, ValueError, KeyError, TypeError, IndexError):
        _broken(p)
        raise RegistryError("maps_info.json can't be read: HL2 map boxes are unknown, refusing to place a map")


def land_boxes():
    if "land" not in _cache:
        ip, bp = os.path.join(AG, "realmap1", "data", "index.pkl"), os.path.join(AG, "zbn", "boxes.pkl")
        ip_ok, bp_ok = os.path.isfile(ip), os.path.isfile(bp)
        if not ip_ok and not bp_ok:
            _cache["land"] = None   # no GTA map index here (a player's PC): no own spot, the shared one
        elif not (ip_ok and bp_ok):
            for p, ok in ((ip, ip_ok), (bp, bp_ok)):
                if ok:
                    _broken(p)
            raise RegistryError("the GTA placement data is incomplete (%s is missing): refusing to place a map without its obstacles"
                                % (bp if ip_ok else ip))
        else:
            try:
                X = load_pickle(ip)
                B = load_pickle(bp)
                if not isinstance(X, list) or not isinstance(B, dict):
                    raise ValueError("placement data has the wrong shape")
                out = []
                R = (TILE[0] - 700, TILE[1] + 700, TILE[2] - 700, TILE[3] + 700)
                for lab, a in [("tile %016x" % h, v[0] + v[1]) for h, v in B.items()] + [("file %016x" % o["name"], o["box"][12:18]) for o in X]:
                    if len(a) < 6 or not all(_finite(v) for v in a[:6]):
                        raise ValueError("placement data has a non-finite box")
                    if a[5] > 1.0 and max(a[3] - a[0], a[4] - a[1]) <= 600 and a[3] >= R[0] and a[0] <= R[1] and a[4] >= R[2] and a[1] <= R[3]:
                        if not _finite_box((a[0], a[3], a[1], a[4])):
                            raise ValueError("placement data has a non-finite box")
                        out.append(("gta " + lab, (a[0], a[3], a[1], a[4])))
                _cache["land"] = out
            except RegistryError:
                raise
            except Exception as e:
                _cache.pop("land", None)
                raise RegistryError("the GTA placement data can't be read (%r): refusing to place a map without its obstacles" % (e,))
    return _cache["land"]


def hit(r, b, gap):
    return r[0] < b[1] + gap and r[1] > b[0] - gap and r[2] < b[3] + gap and r[3] > b[2] - gap


def _read_registry(path):
    if os.path.getsize(path) > (64 << 20):
        raise ValueError("spots.json is too large")
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    if not isinstance(data, dict):
        raise ValueError("spots.json: not an object")
    out = {}
    for k, v in data.items():
        if not isinstance(k, str) or not isinstance(v, dict) or not _finite_box(v.get("box")):
            raise ValueError("spots.json: bad entry %r" % (k,))
        out[k] = v
    return out


def registry_path():
    """The registry to read: REG, or the old autopipe\\spots.json when REG has not been made yet by an upgraded install."""
    if os.path.isfile(REG):
        return REG
    if os.path.abspath(LEGACY) != os.path.abspath(REG) and os.path.isfile(LEGACY):
        return LEGACY
    return None


def registry():
    p = registry_path()
    if p is None:
        return {}
    try:
        return _read_registry(p)
    except (OSError, ValueError, TypeError) as e:
        _broken(p)
        raise RegistryError("the spots registry (%s) can't be read (%s): refusing to place a map with unknown occupied spots" % (p, e))


def save_registry(reg):
    tmp = REG + ".tmp"
    try:
        if not isinstance(reg, dict) or any(not isinstance(k, str) or not isinstance(v, dict) or not _finite_box(v.get("box"))
                                            for k, v in reg.items()):
            raise ValueError("spots registry has an invalid entry")
        d = os.path.dirname(REG)
        if d:
            os.makedirs(d, exist_ok=True)
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(reg, f, indent=1, allow_nan=False)
            f.flush(); os.fsync(f.fileno())
        os.replace(tmp, REG)
        return True
    except (OSError, ValueError, TypeError):
        try:
            os.remove(tmp)
        except OSError:
            pass
        return False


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
        if not save_registry(reg):
            res["warning"] = "the spots registry (spots.json) could not be written"
    return res
