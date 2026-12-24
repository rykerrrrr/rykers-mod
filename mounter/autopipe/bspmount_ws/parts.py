"""Moving parts (LIVING-MAPS.md section 2): which entities are drawn on their own ("part:<id>" nodes), and how each one moves.
Everything goes by entity class and keyvalues; no map, model or target name is ever looked at."""
import re
import numpy as np
from .nums import atof, floats

INCH = 0.0254
MOST = 4079   # 4080..4095 are the pieces of what breaks (breaks.py)
LINEAR = ("func_movelinear", "func_water_analog")   # water that goes up and down is a func_movelinear in the engine: its own movedistance, not its size
ALWAYS = {"func_door", "func_door_rotating", "prop_door_rotating", "func_movelinear", "func_button", "func_rot_button", "momentary_rot_button",
          "func_rotating", "func_tracktrain", "func_tanktrain", "func_train", "func_plat", "func_platrot", "func_breakable", "func_breakable_surf",
          "func_physbox", "func_physbox_multiplayer", "func_water_analog"}
NOT_DRAWN = ("trigger_", "func_areaportal")
NEVER = {"func_occluder", "func_viscluster", "func_clip_vphysics", "func_vehicleclip", "func_lod", "worldspawn", "prop_detail"}
SPLIT = re.compile(r"[\x1b]")


CRATE = {1: "models/items/item_beacon_crate.mdl"}


def model(e):
    """What an entity is drawn with; supply crates name no model of their own"""
    if e.get("classname", "").lower() == "item_item_crate" and not e.get("_thing"):   # things.py named it already
        return CRATE.get(int(num(e, "crateappearance")), "models/items/item_item_crate.mdl")
    return e.get("model", "")


def num(e, k, d=0.0):
    v = e.get(k)
    return atof(v) if v not in (None, "") else d


def flags(e):
    return int(num(e, "spawnflags")) & 0xFFFFFFFF


def is_output(k, v):
    return isinstance(v, str) and k != "_more" and (("\x1b" in v and v.count("\x1b") >= 3) or (k.startswith("on") and v.count(",") >= 2)
                                                    or (v.count(",") == 4 and re.fullmatch(r"[^,]*,[A-Za-z_]\w*,.*,-?[\d.]*,-?\d*", v) is not None))


def outputs(e):
    """[{on, to, in, arg, delay, times}] of one entity, repeated keys too."""
    out = []
    for k, v in [(k, v) for k, v in e.items() if k != "_more"] + [tuple(x) for x in e.get("_more", [])]:
        if not is_output(k, v):
            continue
        p = v.split("\x1b") if "\x1b" in v else v.split(",")
        if len(p) > 5:   # a comma inside the parameter: the last two are still delay and times
            p = p[:2] + [",".join(p[2:-2])] + p[-2:]
        p += [""] * (5 - len(p))
        t = int(atof(p[4])) if p[4].strip() else -1
        out.append({"on": k.lower(), "to": p[0].strip().lower(), "in": p[1].strip().lower(), "arg": p[2].strip(),
                    "delay": round(max(0.0, atof(p[3])), 3), "times": t if t else -1})
    return out


def _targets(ents):
    """names an output points at (exact, prefixes), and per name the skins it may be given."""
    exact, pre, skins = set(), set(), {}
    for e in ents:
        for o in outputs(e):
            t = o["to"]
            (pre.add(t[:-1]) if t.endswith("*") else exact.add(t))
            if o["in"] == "skin":
                skins.setdefault(t, set()).add(int(atof(o["arg"])))
        for k in ("target", "glassname") if e.get("classname") in ("env_entity_igniter", "point_spotlight") else ():
            exact.add(str(e.get(k, "")).lower())
    return exact, pre - {""}, skins


def _named(name, exact, pre):
    return bool(name) and (name in exact or any(name.startswith(p) for p in pre))


def other_skins(ents, i, sk=None):
    """Skins (besides its own) that some output gives this entity: drawn as hidden copies, so it can change in the game. sk: _targets(ents)[2], for who asks often."""
    n = ents[i].get("targetname", "").lower()
    if not n:
        return []
    sk = _targets(ents)[2] if sk is None else sk
    own = int(num(ents[i], "skin"))
    got = set().union(*[v for t, v in sk.items() if t == n or (t.endswith("*") and n.startswith(t[:-1]))] or [set()])
    return sorted(s for s in got if s != own and 0 <= s < 32)[:8]


def late(e):
    """Parts, for they break: supply crates and dressing with health"""
    c = e.get("classname", "").lower()
    return c == "item_item_crate" or (c.startswith("prop_dynamic") and num(e, "health") > 0)


def assign(ents):
    """{entity index: part id 1..4095}. The same list gives the same ids every time (the pipeline asks more than once)."""
    exact, pre, _ = _targets(ents)
    need, loose, behind = [], [], []
    for i, e in enumerate(ents):
        c, m = e.get("classname", "").lower(), model(e).lower()
        brush = m.startswith("*")
        if c in NEVER or c.startswith(NOT_DRAWN) or not (brush or m.endswith(".mdl")):
            continue
        named = _named(e.get("targetname", "").lower(), exact, pre) or bool(e.get("parentname"))
        if c in ALWAYS:
            need.append(i)
        elif c.startswith("prop_physics"):
            (need if named else loose).append(i)
        elif named and (brush or c.startswith("prop_dynamic")):
            need.append(i)
        elif late(e) or e.get("_later") or (e.get("_thing") and (named or "_of" in e)):   # what breaks; things.py
            behind.append(i)
    room = max(0, MOST - len(need))
    first = sorted(need[:MOST] + loose[:room])
    return {i: k + 1 for k, i in enumerate(first + behind[:MOST - len(first)])}   # those last: the numbers of maps made before stay the same


# ---------------------------------------------------------------- how it moves
def gta(v):   # a direction or axis; a place also * INCH
    return [-v[1], v[0], v[2]]


def r(v, n=4):
    return [round(float(x) + 0.0, n) for x in v]


def forward(a):
    p, y = np.radians(a[0]), np.radians(a[1])
    return np.array([np.cos(p) * np.cos(y), np.cos(p) * np.sin(y), -np.sin(p)])


def _axis(f, xbit, ybit, back):
    a = [1.0, 0, 0] if f & xbit else [0, 1.0, 0] if f & ybit else [0, 0, 1.0]
    return [-x for x in a] if f & back else a


def _speed(e, d):
    s = abs(num(e, "speed"))
    return s if s > 0 else d


def move(e, box, first=None):
    """The `move` block of ents.json, or None. box = (mins, maxs) of its brush model (Source units) or None."""
    c, f = e.get("classname", "").lower(), flags(e)
    org = np.array(floats(e.get("origin")))
    piv = r(np.array(gta(org)) * INCH)
    size = np.array(box[1], float) - np.array(box[0], float) if box is not None else np.zeros(3)
    wait = num(e, "wait", 4.0 if c.startswith(("func_door", "func_button", "func_rot_button")) else -1.0)
    if c.startswith("func_door") and f & 32:   # "toggle": stays until told
        wait = -1.0
    if c in ("func_button", "func_rot_button") and f & 32:
        wait = -1.0
    if c in ("func_door", "func_button", "func_movelinear", "func_water_analog"):
        d = forward(floats(e.get("movedir"))) if e.get("movedir") is not None else None
        if d is None:   # old maps: the one number of "angles"/"angle": -1 up, -2 down
            a = num(e, "angle", floats(e.get("angles"))[1])
            d = np.array([0, 0, 1.0]) if a == -1 else np.array([0, 0, -1.0]) if a == -2 else forward([0, a, 0])
        lip = num(e, "lip")
        dist = num(e, "movedistance", 100.0) if c in LINEAR else max(0.0, float(np.abs(d) @ size) - lip)   # the file's box is the brush itself (446 of 446 looked at)
        start = 0.0
        if c in LINEAR:
            start = min(max(num(e, "startposition"), 0.0), 1.0)
        elif c != "func_button" and (num(e, "spawnpos") == 1 or f & 1):
            start = 1.0
        if c == "func_button" and f & 1:   # "don't move"
            dist = 0.0
        return {"type": "slide", "dir": r(gta(d)), "dist": round(dist * INCH, 4), "speed": round(_speed(e, 100.0) * INCH, 4), "start": round(start, 4),
                "wait": round(wait, 3)}
    if c in ("func_plat", "func_platrot"):
        h = num(e, "height") or max(0.0, float(size[2]) - 8)
        m = {"type": "slide", "dir": [0, 0, -1], "dist": round(abs(h) * INCH, 4), "speed": round(_speed(e, 150.0) * INCH, 4), "start": 0, "wait": 3}
        if c == "func_platrot":
            m.update(type="platrot", pivot=piv, axis=r(gta(_axis(f, 64, 128, 2))), deg=round(num(e, "rotation"), 3))
        return m
    if c in ("func_door_rotating", "func_rot_button", "momentary_rot_button"):
        deg = num(e, "distance", 90.0)
        m = {"type": "turn", "pivot": piv, "axis": r(gta(_axis(f, 64, 128, 2))), "deg": round(abs(deg), 3), "speed": round(_speed(e, 100.0), 3),
             "start": 0.0, "wait": round(wait, 3), "two_way": c == "func_door_rotating" and not f & 16, "only": 0}
        if deg < 0:
            m["axis"] = [-x + 0.0 for x in m["axis"]]
        if c == "momentary_rot_button":
            m["start"] = round(min(max(num(e, "startposition"), 0.0), 1.0), 4); m["wait"] = -1
        elif num(e, "spawnpos") == 1 or f & 1:
            m["start"] = 1.0
        return m
    if c == "prop_door_rotating":
        ax = [floats(p) for p in str(e.get("axis") or "").split(",")]
        a = np.array(ax[1]) - np.array(ax[0]) if len(ax) == 2 else np.zeros(3)
        n = float(np.linalg.norm(a))
        a = a / n if n > 1e-3 and abs(a[2]) / n < 0.999 else np.array([0, 0, 1.0])
        deg = abs(num(e, "distance", 90.0)) or 90.0
        sp, start = int(num(e, "spawnpos")), 0.0
        if sp == 1:
            start = 1.0
        elif sp == 2:
            start = -1.0
        elif sp == 3 and e.get("ajarangles"):
            dy = (floats(e["ajarangles"])[1] - floats(e.get("angles"))[1] + 180) % 360 - 180
            start = max(-1.0, min(1.0, dy / deg))
        wait = num(e, "returndelay", -1.0)
        return {"type": "turn", "pivot": piv, "axis": r(gta(a)), "deg": round(deg, 3), "speed": round(_speed(e, 100.0), 3), "start": round(start, 4),
                "wait": round(wait, 3), "two_way": True, "only": int(num(e, "opendir"))}
    if c == "func_rotating":
        return {"type": "spin", "pivot": piv, "axis": r(gta(_axis(f, 4, 8, 2))), "max": round(num(e, "maxspeed", 100.0), 3),
                "accel": round(max(1.0, num(e, "fanfriction", 100.0)) * 1.0, 3) if f & 16 else 0, "on": bool(f & 1)}
    if c in ("func_tracktrain", "func_tanktrain", "func_train"):
        ms = num(e, "speed", 100.0) if c == "func_train" else num(e, "startspeed", 100.0)
        return {"type": "track", "pivot": piv, "speed": round((ms or 100.0) * INCH, 4), "start_speed": round(num(e, "speed") * INCH, 4) if c != "func_train" else 0,
                "height": round(num(e, "height", 4.0 if c != "func_train" else 0.0) * INCH, 4), "wheels": round(num(e, "wheels", 50.0) * INCH, 4),
                "orient": int(num(e, "orientationtype", 1)) if c != "func_train" and not f & 2 else 0, "first": first}
    return None
