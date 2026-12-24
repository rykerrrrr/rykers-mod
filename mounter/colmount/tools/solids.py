"""solids.py: the collision mapfloor.py's world brushes and terrain don't have: a model's own .phy hulls, brush entities, and which entities move.
Everything is read from the player's own install (read only). Rules go by entity class, never by a map's or a thing's name."""
import struct
import numpy as np

INCH = 0.0254
_u = struct.unpack_from
# Entities that move or can go away: never in the fixed floor, always a part (r10\\LIVING-MAPS.md 2.2)
MOVERS = ("func_door", "func_door_rotating", "prop_door_rotating", "func_movelinear", "func_button", "func_rot_button", "momentary_rot_button",
          "func_rotating", "func_tracktrain", "func_tanktrain", "func_train", "func_plat", "func_platrot")
MOVER_STARTS = ("func_breakable", "func_physbox", "prop_physics", "item_item_crate")
# Brush entities a player walks through, or that aren't there for a player
NOT_SOLID = ("func_illusionary", "func_dustmotes", "func_dustcloud", "func_smokevolume", "func_areaportal", "func_areaportalwindow", "func_occluder",
             "func_viscluster", "func_clip_vphysics", "func_vehicleclip", "func_precipitation", "func_ladder", "func_useableladder", "func_water",
             "func_water_analog", "func_nav_", "func_no", "func_bomb_target", "func_buyzone", "func_hostage_rescue", "func_ladderendpoint",
             "func_combine_ball_spawner", "func_fish_pool", "func_proprrespawnzone", "func_weight_button", "func_instance", "env_", "trigger_",
             "info_", "point_", "logic_", "filter_", "game_", "momentary_door_dummy")


def fnum(s, dv=0.0):
    """A number as the engine reads it: the leading number, else 0."""
    import re
    m = re.match(r"\s*[-+]?(\d+\.?\d*([eE][-+]?\d+)?|\.\d+([eE][-+]?\d+)?)", str(s))
    v = float(m.group(0)) if m else dv
    return v if np.isfinite(v) else dv


def vec3(s):
    p = (str(s).split() + ["0", "0", "0"])[:3]
    return np.array([fnum(x) for x in p])


def targets(ents):
    """Every name some output, or another entity's key, points at (lower case)."""
    out = set()
    for e in ents:
        for k, v in list(e.items()) + list(e.get("_more", [])):
            if k in ("targetname", "classname", "model", "origin", "angles", "_more") or not isinstance(v, str):
                continue
            f = v.replace("\x1b", ",").split(",")
            if k.startswith("on") or len(f) >= 4:
                out.add(f[0].strip().lower())
    return out


def is_part(e, tg):
    c = e.get("classname", "").lower()
    if c in MOVERS or c.startswith(MOVER_STARTS):
        return True
    if not (e.get("model", "").startswith("*") or c.startswith("prop_dynamic")):
        return False
    n = e.get("targetname", "").lower()
    return bool(e.get("parentname")) or (n != "" and (n in tg or any(t.endswith("*") and n.startswith(t[:-1]) for t in tg)))


def model_of(e):
    """Supply crates name no model of their own (the same as bspmount_ws\\parts.py)."""
    if e.get("classname", "").lower() == "item_item_crate" and not e.get("_thing"):   # things.py named it already
        return "models/items/item_beacon_crate.mdl" if int(fnum(e.get("crateappearance", "0"))) == 1 else "models/items/item_item_crate.mdl"
    return e.get("model", "")


def solid_brush_entity(e):
    """Does a brush entity stop a player when the map starts? (spawnflags and keys as the engine reads them)"""
    c = e.get("classname", "").lower()
    if not e.get("model", "").startswith("*") or c.startswith(NOT_SOLID):
        return False
    if c == "func_brush":                       # solidity: 0 toggles with it, 1 never, 2 always
        s = int(fnum(e.get("solidity", "0")))
        return s == 2 or (s == 0 and int(fnum(e.get("startdisabled", "0"))) == 0)
    if c == "func_wall_toggle":
        return not int(fnum(e.get("spawnflags", "0"))) & 1
    if c.startswith("func_door") and int(fnum(e.get("spawnflags", "0"))) & 8:   # passable
        return False
    if c == "func_rotating" and int(fnum(e.get("spawnflags", "0"))) & 64:       # not solid
        return False
    if c in ("func_movelinear", "func_tracktrain", "func_button") and c == "func_tracktrain" and int(fnum(e.get("spawnflags", "0"))) & 8:
        return False
    return True


# ---------------------------------------------------------------- .phy: the convex hulls
def phy_hulls(d):
    """-> [(points Source inches (n,3), triangles (m,3), counter-clockwise from outside)], [solid name] or raises ValueError"""
    hs, _i, n, _c = _u("<4i", d, 0)
    if hs != 16 or not 0 < n < 256:
        raise ValueError("bad .phy header")
    o, out, per = hs, [], []
    for s in range(n):
        size, = _u("<i", d, o)
        if not 0 < size <= len(d) - o - 4:
            raise ValueError("solid %d size" % s)
        if d[o + 4:o + 8] != b"VPHY":
            raise ValueError("old solid format")
        surf, end = o + 32, o + 4 + size
        root, = _u("<i", d, surf + 32)
        stack, seen = [surf + root], set()
        while stack:
            at = stack.pop()
            if at in seen or not surf <= at <= end - 28 or len(seen) > 20000:
                continue
            seen.add(at)
            right, ledge = _u("<ii", d, at)
            if right:
                stack += [at + 28, at + right]
                continue
            lo = at + ledge
            po, _cl, _b, nt = _u("<iiIh", d, lo)
            if not 0 < nt < 20000:
                raise ValueError("ledge")
            E = np.frombuffer(d, "<u4", nt * 4, lo + 16).reshape(nt, 4)[:, 1:] & 0xFFFF
            ids, inv = np.unique(E, return_inverse=True)
            if lo + po + (int(ids.max()) + 1) * 16 > end + 16 or lo + po < 0:
                raise ValueError("points")
            P = np.stack([np.frombuffer(d, "<f4", 3, lo + po + 16 * int(i)) for i in ids]).astype(np.float64)
            P = np.stack([P[:, 0], P[:, 2], -P[:, 1]], 1) / INCH
            T = inv.reshape(-1, 3)
            c = P.mean(0)
            nrm = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
            flip = ((P[T[:, 0]] - c) * nrm).sum(1) < 0
            T = np.where(flip[:, None], T[:, [0, 2, 1]], T)
            if np.isfinite(P).all():
                out.append((P, T)); per.append(s)
        o += 4 + size
    import re
    names = re.findall(r'solid\s*\{[^{}]*?"name"\s+"([^"]*)"', d[o:].split(b"\0")[0].decode("latin-1", "replace"), re.I)
    return out, [names[s] if s < len(names) else "" for s in per]


def box_hull(lo, hi):
    P = np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])], float)
    T = np.array([[0, 1, 3], [0, 3, 2], [4, 6, 7], [4, 7, 5], [0, 4, 5], [0, 5, 1], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 5, 7], [1, 7, 3]])
    return P, T


class Models:
    """A model's collision in its own space. None: it has none (the engine doesn't stop you at it either)."""
    def __init__(self, fs):
        self.fs, self.got, self.stats = fs, {}, {"models": 0, "no_phy": 0, "bad_phy": 0, "bone_bound": 0, "boxes": 0, "missing": 0}

    def hulls(self, model, box=False):
        k = (model.lower().replace("\\", "/"), box)
        if k in self.got:
            return self.got[k]
        self.stats["models"] += 1
        self.got[k] = r = self._read(*k)
        return r

    def _read(self, model, box):
        mdl = self.fs.read(model)
        if mdl is None or len(mdl) < 408 or mdl[:4] != b"IDST":
            self.stats["missing"] += 1
            return None
        if box:
            h = _u("<6f", mdl, 104)
            self.stats["boxes"] += 1
            return [box_hull(h[:3], h[3:])] if all(np.isfinite(h)) and min(h[i + 3] - h[i] for i in range(3)) > .5 else None
        d = self.fs.read(model[:-4] + ".phy")
        if d is None:
            self.stats["no_phy"] += 1
            return None
        try:
            hs, names = phy_hulls(d)
        except (ValueError, struct.error, IndexError):
            self.stats["bad_phy"] += 1
            return None
        nb, bi = _u("<2i", mdl, 156)
        if len(set(names)) > 1 and 0 < nb < 512 and bi + 216 * nb <= len(mdl):   # solids tied to bones (a mattress): bone rest pose, inverse of poseToBone
            bones = {}
            for i in range(nb):
                o = bi + 216 * i
                nm = o + _u("<i", mdl, o)[0]
                bones[mdl[nm:nm + 128].split(b"\0")[0].decode("latin-1").lower()] = np.array(_u("<12f", mdl, o + 96), float).reshape(3, 4)
            if all(n.lower() in bones for n in names):
                self.stats["bone_bound"] += 1
                moved = []
                for (P, T), n in zip(hs, names):
                    M = np.vstack([bones[n.lower()], [0, 0, 0, 1]])
                    if abs(np.linalg.det(M[:3, :3])) < 1e-6:
                        return None
                    B = np.linalg.inv(M)
                    moved.append((P @ B[:3, :3].T + B[:3, 3], T))
                hs = moved
        return hs
