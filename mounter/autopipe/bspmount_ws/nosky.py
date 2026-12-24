"""Leave out the 3D skybox and sealed hidden rooms (added for the hl2room test).

How the map is cut up: vbsp gives every leaf an area number. Areas are the parts of the map joined by area portals
(lumps 20/21); a sealed room that no portal reaches gets its own area. So:
  - the 3D skybox = the area of the leaf that holds the sky_camera entity,
  - a hidden room = any other area with empty leafs that the player-start area cannot reach through area portals
    (in d1_trainstation_02: the small room with the point_camera that feeds the TV screens),
  - area 0 = outside the map and the private leafs of brush entities (never dropped by this rule).
Each dropped area becomes a box: the bounds of its empty leafs, padded by PAD units so the room's own walls are inside.
A face, displacement, brush, prop or entity is dropped when it lies wholly inside such a box. Faces are cross-checked a
second way: the leafs that list the face (leaf-faces lump 16) must all be in dropped areas. Disagreements are counted."""
from .nums import floats
import struct
import numpy as np

PAD = 64.0   # units (inches)
SEED_CLASSES = ("info_player_start", "info_landmark", "info_teleport_destination", "point_teleport")


class Keep:
    def __init__(self, bsp, ents, log):
        self.b, self.log = bsp, log
        b = bsp
        self.area = (b.leafs["areaflags"] & 0x1FF).astype(int)
        empty = (b.leafs["contents"] & 1) == 0
        ar, ap = b.raw(20), b.raw(21)
        areas = [struct.unpack_from("<ii", ar, 8 * i) for i in range(len(ar) // 8)]
        portals = [struct.unpack_from("<HHHHi", ap, 12 * i) for i in range(len(ap) // 12)]
        self.graph = {i: sorted({portals[k][1] for k in range(f, f + n)}) for i, (n, f) in enumerate(areas)}
        sky = [e for e in ents if e.get("classname") == "sky_camera"]
        # hl2maps: the player can enter a map at its start, at any landmark (level change) or teleport destination,
        # so all of them seed the playable areas (never the 3D skybox area)
        starts = [e for e in ents if e.get("classname") in SEED_CLASSES and "origin" in e]
        self.sky_area = self.area_at(self._org(sky[0])) if sky else None
        start_areas = {self.area_at(self._org(e)) for e in starts} - {None, self.sky_area}
        self.seed_areas = {}
        for e in starts:
            a = self.area_at(self._org(e))
            if a is not None:
                self.seed_areas.setdefault(e["classname"], set()).add(a)
        reach, todo = set(start_areas), list(start_areas)
        while todo:
            a = todo.pop()
            for o in self.graph.get(a, []):
                if o not in reach:
                    reach.add(o); todo.append(o)
        with_leafs = {int(a) for a in np.unique(self.area[empty])}
        self.fallback = None
        if not reach:   # no seed found inside the map: keep every area but the 3D skybox
            reach = with_leafs - {self.sky_area}
            self.fallback = "no seed entity inside an empty leaf: kept every area except the 3D skybox"
        self.play_areas = reach
        self.drop_areas = {}
        for a in sorted(with_leafs - reach - {0}):
            self.drop_areas[a] = "3D skybox" if a == self.sky_area else "sealed hidden room"
        self.boxes = {}
        for a in self.drop_areas:
            sel = empty & (self.area == a)
            self.boxes[a] = (b.leafs["mins"][sel].min(0).astype(float) - PAD, b.leafs["maxs"][sel].max(0).astype(float) + PAD)
        self.play_box = None
        sel = empty & np.isin(self.area, sorted(reach))
        if sel.any():
            self.play_box = (b.leafs["mins"][sel].min(0).astype(float), b.leafs["maxs"][sel].max(0).astype(float))
        else:
            self.play_box = (b.models[0]["mins"].astype(float), b.models[0]["maxs"].astype(float))
        # proof: no dropped box touches any empty leaf of a playable area
        self.overlap = {}
        pl = np.where(sel)[0]
        for a, (lo, hi) in self.boxes.items():
            m = ((b.leafs["mins"][pl] <= hi) & (b.leafs["maxs"][pl] >= lo)).all(1)
            self.overlap[a] = int(m.sum())
        # leaf-faces: which areas list each face
        lf = np.frombuffer(b.raw(16), "<u2")
        self.face_areas = {}
        for li in np.where(empty)[0]:
            L = b.leafs[li]
            for k in lf[L["firstleafface"]:L["firstleafface"] + L["numleaffaces"]]:
                self.face_areas.setdefault(int(k), set()).add(int(self.area[li]))
        self.stats = {"face_dropped": {}, "face_check_disagree": 0, "face_no_leaf_used_box": 0,
                      "kept_in_box_touching_playable": 0}
        # hl2maps: the playable empty leafs, so a solid thing inside a dropped box but touching the playable space is kept
        self.pl_lo = b.leafs["mins"][pl].astype(float); self.pl_hi = b.leafs["maxs"][pl].astype(float)

    @staticmethod
    def _org(e):
        return np.array(floats(e.get("origin")))

    def leaf_of(self, pt):
        b = self.b
        n = int(b.models[0]["headnode"])
        while n >= 0:
            nd = b.nodes[n]; pl = b.planes[nd["plane"]]
            n = int(nd["children"][0] if float(pt @ pl["n"]) - float(pl["d"]) >= 0 else nd["children"][1])
        return -1 - n

    def area_at(self, pt):
        for off in ([0, 0, 1], [0, 0, 8], [0, 0, -8], [8, 0, 0], [-8, 0, 0], [0, 8, 0], [0, -8, 0], [0, 0, 32]):
            li = self.leaf_of(np.asarray(pt, float) + off)
            if not self.b.leafs[li]["contents"] & 1:
                return int(self.area[li])
        return None

    def in_box(self, P):
        """P: points (n,3) in Source units -> the dropped area whose box holds all of them, else None."""
        P = np.asarray(P, float).reshape(-1, 3)
        if not len(P):
            return None
        for a, (lo, hi) in self.boxes.items():
            if ((P >= lo) & (P <= hi)).all():
                return a
        return None

    # ---- the filters world.build / collision.build call (None = keep, else the reason)
    # hl2maps rule (after the all-maps run showed holes): the leaf lists win over the padded boxes. A face is
    # dropped only when every empty leaf that lists it is in a dropped area; a solid thing (brush, displacement, brush
    # entity) only when it is inside a dropped box and touches no empty leaf of a playable area; a point only when the
    # empty leaf it is in belongs to a dropped area (the box only when no empty leaf is found).
    def touches_play(self, P, eps=2.0):
        P = np.asarray(P, float).reshape(-1, 3)
        lo, hi = P.min(0) - eps, P.max(0) + eps
        return bool(((self.pl_lo <= hi) & (self.pl_hi >= lo)).all(1).any())

    def _solid(self, P):
        a = self.in_box(P)
        if a is None:
            return None
        if self.touches_play(P):
            self.stats["kept_in_box_touching_playable"] += 1
            return None
        return self.drop_areas[a]

    def face(self, fi):
        a = self.in_box(self.b.face_points(fi))
        fa = self.face_areas.get(fi)
        if fa:
            drop = set(self.drop_areas)
            by_leaf = fa <= drop
            if by_leaf != (a is not None):
                self.stats["face_check_disagree"] += 1
            if not by_leaf:
                return None
            why = self.drop_areas[min(fa)]
        else:
            self.stats["face_no_leaf_used_box"] += 1
            if a is None:
                return None
            why = self.drop_areas[a]
        self.stats["face_dropped"][why] = self.stats["face_dropped"].get(why, 0) + 1
        return why

    def disp(self, di):
        d = self.b.dispinfo[di]
        return self._solid(self.b.face_points(int(d["mapface"])))

    def entmodel(self, mi, org):
        m = self.b.models[mi]
        return self._solid(np.array([m["mins"], m["maxs"]], float) + np.asarray(org, float))

    def brush(self, P):
        return self._solid(P)

    def point(self, p):
        a = self.area_at(np.asarray(p, float))
        if a is not None:
            return self.drop_areas.get(a)
        a = self.in_box(np.asarray(p, float)[None])
        return self.drop_areas[a] if a is not None else None

    def report(self):
        r = {"rule": __doc__.strip(), "pad_units": PAD, "area_portal_graph": {str(k): v for k, v in self.graph.items()},
             "sky_camera_area": self.sky_area, "playable_areas": sorted(self.play_areas),
             "dropped_areas": {str(a): w for a, w in self.drop_areas.items()},
             "dropped_area_boxes_src": {str(a): [lo.tolist(), hi.tolist()] for a, (lo, hi) in self.boxes.items()},
             "playable_leaf_bounds_src": [x.tolist() for x in self.play_box] if self.play_box else None,
             "playable_leafs_touching_a_dropped_box": {str(a): n for a, n in self.overlap.items()},
             "seed_areas": {k: sorted(v) for k, v in self.seed_areas.items()}, "fallback": self.fallback}
        r.update(self.stats)
        return r
