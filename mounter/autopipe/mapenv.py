"""<map>.env.json (LIVING-MAPS.md 6): the map's fog, sun and sky, and the GTA weather and hour that come nearest. The rules are one table, all GUESS until
looked at in the game. The player's own <map>.env.txt is never written or read here."""
import re
import os
import numpy as np
from bspmount_ws import parts
from bspmount_ws.nums import floats

INCH = 0.0254
INDOOR = 0.25   # skyshare.py: fewer places than this with the sky in sight = mostly indoor. A typical one has 0.22, the next listed map (canals with long tunnels) 0.29
# (weather, hour or None = from the sun, what must hold); the first that fits wins. f: fog end in metres or None, dens: its most, sun / amb: (r, g, b, brightness)
RULES = [
    ("am_overcast", 1, "indoor: no sun and no sky", lambda m: not m["sun"] and not m["sky"]),
    ("am_veryfoggy", None, "fog ends under 60 m", lambda m: m["f"] is not None and m["f"] < 60 and m["dens"] >= 0.5),
    ("am_fog", None, "fog ends at 60-200 m", lambda m: m["f"] is not None and m["f"] < 200 and m["dens"] >= 0.5),
    ("am_misty", None, "fog ends at 200-600 m", lambda m: m["f"] is not None and m["f"] < 600 and m["dens"] >= 0.5),
    ("am_haze", None, "thin or far fog", lambda m: m["f"] is not None and (m["f"] < 1500 or m["dens"] < 0.5)),
    ("am_overcast_light", None, "weak grey sun", lambda m: m["sun"] and max(m["sun"][:3]) - min(m["sun"][:3]) <= 25.5 and m["sun"][3] < 200),
    ("am_scattered_clouds", None, "the sky gives most of the light", lambda m: m["sun"] and m["amb"] and m["amb"][3] >= 0.6 * m["sun"][3]),
    ("am_clear", None, "a clear sky", lambda m: True)]


def is_xen(bsp):
    """A Xen map under a plain sky (bm_c4a3c1): a tenth of its faces or more have a Xen texture. Xen maps have 0.21 to 0.94, labs with a bit of Xen in them up to 0.02"""
    t = bsp.faces["texinfo"]; n = bsp.texdata["name"][bsp.texinfo["texdata"][t[t >= 0]]]
    return bool(len(n)) and float(np.array(["xen" in x.lower() for x in bsp.texnames])[n].mean()) >= 0.1


def build(ents, has_sky, infinite=None, seen=None, xen=False):
    """seen: what skyshare.py says of the map, None = not measured: then as if there were no such rule. xen: its walls say it is Xen (is_xen)"""
    by = lambda *c: [e for e in ents if e.get("classname", "").lower() in c]
    le = (by("light_environment", "newlight_environment", "newlight_dir") or [None])[0]
    fogs = by("env_fog_controller")
    fc = next((e for e in fogs if parts.flags(e) & 1), fogs[0] if fogs else None)
    sun = amb = elev = head = None
    if le:
        c = floats(le.get("_light") or le.get("lightcolor") or "255 255 255 200", 4); sun = c
        amb = floats(le.get("_ambient") or "0 0 0 0", 4)
        a = floats(le.get("angles"))
        pitch = parts.num(le, "pitch") if le.get("pitch") not in (None, "") else (a[0] if a[0] <= 0 else -a[0])
        elev = max(0.0, min(90.0, -pitch if pitch < 0 else pitch))
        head = (a[1] + 180) % 360   # where the sun stands; 0 = north, counter-clockwise, so 270 is east
    on = bool(fc) and parts.num(fc, "fogenable") > 0
    fog = {}
    if fc:
        fog = {"on": on, "start": round(parts.num(fc, "fogstart") * INCH, 2), "end": round(parts.num(fc, "fogend") * INCH, 2),
               "max": round(parts.num(fc, "fogmaxdensity", 1.0), 3), "color": floats(fc.get("fogcolor")), "blend": parts.num(fc, "fogblend") > 0,
               "color2": floats(fc.get("fogcolor2")), "farz": round(parts.num(fc, "farz", -1) * INCH, 1)}
    m = {"sun": sun if sun and sun[3] > 0 else None, "amb": amb, "sky": has_sky, "f": fog["end"] if on and fog["end"] > 0 else None, "dens": fog.get("max", 1.0)}
    weather, hour, why, _ = next(r for r in RULES if r[3](m))
    minute, moon = 0, False
    if hour is None:
        if m["sun"]:
            t = 6 + elev / 15 if 180 < head < 360 else 18 - elev / 15
            if sun[2] > sun[0] and sun[2] >= sun[1] and sun[3] < 60:
                t, why, moon = 23, why + "; moonlight", True
        else:
            t = 12
        hour, minute = int(t), int(t % 1 * 60)
    if seen and seen["share"] < INDOOR:   # mostly indoor: day; else night
        if not moon:   # night already, the map's own
            hour, minute, why = 1, 0, why + ("; mostly indoor: night" if m["sun"] or m["sky"] else "")
    elif xen or any(re.match(r"xen|alien1|neb\d", e.get("skyname", "").lower()) for e in by("worldspawn")):   # looks best then
        hour, minute, why = 20, 0, why + "; Xen: evening"
    cc = by("color_correction", "color_correction_volume")
    doc = {"format": "RYKERS ENV", "version": 1, "weather": weather, "hour": hour, "minute": minute, "wind": round(parts.num((by("env_wind") or [{}])[0], "maxwind") * INCH, 2),
           "fog": fog, "sun": {"elev": round(elev, 1), "heading": round(head, 1), "color": sun[:3], "bright": sun[3], "ambient": amb} if sun else None,
           "sky": next((e.get("skyname", "") for e in ents if e.get("classname", "").lower() == "worldspawn"), ""), "why": why}
    if cc:
        doc["color_correction"] = [os.path.basename(e.get("filename", "")) for e in cc][:16]
    if seen:
        doc["open_sky"] = {k: seen[k] for k in ("share", "all", "near", "start", "places") if k in seen}
    if infinite:
        doc["infinite"] = infinite
    return doc
