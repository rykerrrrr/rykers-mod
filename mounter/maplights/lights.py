"""lights.py: HL2 map light entities -> <glb>.lights.txt next to each map's draw file, for Sandbox's maplights.h.
  python -I -B lights.py                 dry run: writes the files under maplights\\staged\\ only, prints the counts
  python -I -B lights.py --write         also writes <glb stem>.lights.txt and <map>.lights.txt next to each glb under the mounter's mount\\out
                                         (new files only: one that is there already is left alone and reported)
Maps: every "map" line of out\\hl2\\maps.txt (HL2, Lost Coast and the Workshop maps listed there), plus any Workshop map folder under
out\\workshop that maps.txt doesn't list (next to its <map>_full_v2.glb). Entities: <map folder>\\_ents.json when the converter wrote
one; else the BSP's entity lump, read (read only) from the HL2 install or the Workshop item's VPK, as hl2ws does. Nothing is decrypted,
nothing in Steam is written, no file under out is ever overwritten (opened with "x": an existing file is left and reported).

The file (plain ASCII, one light per line, '#' lines are notes):
  RYKERS LIGHTS 1
  point x y z r g b candela reach
  spot  x y z r g b candela reach dx dy dz inner outer
x y z: GTA metres from the glb's origin (the frame maps.txt's 'at' is added to: GTA = at + local, heading 0), as the converter's
gta_local(): (x, y, z) = (-src_y, src_x, src_z) * 0.0254. r g b: 0..1. dx dy dz: the spot's unit direction in the same frame.
inner/outer: the spot's half angles in degrees (_inner_cone, _cone).

Formulas (GUESS where marked; see MAPLIGHTS.md):
  B   = brightness: the 4th number of _lighthdr when its first is >= 0, else of _light; times _lightscalehdr (default 1). HL2 is played
        in HDR, and vrad uses those two keys then (GUESS that this is what the eye sees).
  rgb = the first three numbers of the same key / 255, clamped to 0..1.
  candela = 0.5 * B                                    (GUESS: B 200 -> 100 cd, a GTA indoor lamp; a GTA bulb is 64, a street lamp 640)
  reach: vrad scales a light so that B is its level at 100 units (2.54 m): level(d) = B * (c + 100 l + 10000 q) / (c + l d + q d^2),
        d in units, c l q = _constant_attn _linear_attn _quadratic_attn (all 0: q = 1). reach = the d where level falls to 8
        (about 3 % of full white, GUESS), in metres. With _zero_percent_distance: that. With only _fifty_percent_distance: fifty * sqrt(B/8 - 1)
        (GUESS). _distance > 0 caps it. Then clamped to 1..40 m.
  spot direction: pitch (the "pitch" key, else angles[0]) and yaw (angles[1]); for HL2 lights pitch -90 is straight down (Hammer's
        convention for light_spot): src dir = (cos p cos y, cos p sin y, sin p), then the same turn as positions.
Left out (counted): light_environment (GTA's sun does that); lights that start off (spawnflags 1); lights inside a part nosky.json drops
(the 3D skybox, sealed hidden rooms); lights with B < 5 (a faint fill, under 2.5 cd) or a reach under 0.5 m (_distance:
a glow on a lamp's own shade). Named lights that scripts turn on and off are kept
when they start on (counted as 'switched').
"""
import sys, os, json, math, re

HERE = os.path.dirname(os.path.abspath(__file__))
AG = os.path.dirname(HERE)
OUT = (os.environ.get("RYKERS_MAPS_OUT") or os.path.join(AG, "mount", "out"))
STAGED = os.path.join(HERE, "staged")
HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"
INCH = 0.0254
K_CANDELA = 0.5
LEVEL_END = 8.0
MIN_B = 5.0
TINY = 0.5
REACH_LO, REACH_HI = 1.0, 40.0
MOST = 4000
SWITCH_INPUTS = {"turnon", "turnoff", "toggle", "setpattern", "fadetopattern"}


def safe_rel(n, end=None):
    if not isinstance(n, str) or len(n) < 5 or len(n) >= 192 or n.startswith("/") or "\\" in n or ":" in n:
        return False
    if end is not None and not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def safe_name(n):
    return isinstance(n, str) and 0 < len(n) <= 64 and all(c in "abcdefghijklmnopqrstuvwxyz0123456789_" for c in n)


def inside(root, path):
    try:
        r, p = os.path.normcase(os.path.realpath(root)), os.path.normcase(os.path.realpath(path))
    except (OSError, ValueError):
        return False
    return p == r or p.startswith(r + os.sep)


def nums(s, n=None):
    try:
        v = [float(x) for x in str(s).split()]
    except ValueError:
        return None
    if n is not None and len(v) < n:
        return None
    return v if all(math.isfinite(x) for x in v) else None


def gta(v):  # Source (x, y, z) -> GTA local (-y, x, z); positions also * INCH
    return [-v[1], v[0], v[2]]


def maps_list():
    """[(name, glb_rel)] from maps.txt, then Workshop folders it doesn't list."""
    out, seen = [], set()
    with open(os.path.join(OUT, "hl2", "maps.txt"), "r", encoding="ascii", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line.startswith("map "):
                continue
            p = line[4:].split("|")
            if len(p) == 11 and safe_name(p[0]) and safe_rel(p[2], ".glb"):
                out.append((p[0], p[2]))
                seen.add(p[0])
    ws = os.path.join(OUT, "workshop", "220")
    if os.path.isdir(ws):
        for item in sorted(os.listdir(ws)):
            d = os.path.join(ws, item)
            if not os.path.isdir(d):
                continue
            for name in sorted(os.listdir(d)):
                rel = "workshop/220/%s/%s/%s_full_v2.glb" % (item, name, name)
                if name.startswith("_") or name in seen or not safe_name(name) or not safe_rel(rel, ".glb"):
                    continue
                g = os.path.join(d, name, name + "_full_v2.glb")
                if os.path.isfile(g):
                    out.append((name, rel))
    return out


def map_folder(name, glb_rel):
    """The converter's folder of this map (where _ents.json / nosky.json are), and the Workshop item if any."""
    if not safe_name(name) or not safe_rel(glb_rel, ".glb"):
        raise ValueError("bad map name or path")
    parts = glb_rel.split("/")
    if parts[0] == "workshop":
        if len(parts) < 4 or parts[1] != "220" or not parts[2].isdigit():
            raise ValueError("bad Workshop path")
        folder, item = os.path.join(OUT, *parts[:-1]), parts[2]
    elif parts[0] == "lostcoast":
        folder, item = os.path.join(OUT, *parts[:-1]), None
    else:
        folder, item = os.path.join(OUT, "hl2", name), None
    if not inside(OUT, folder):
        raise ValueError("map folder is outside the mesh folder")
    return folder, item


def entities(name, folder, item):
    p = os.path.join(folder, "_ents.json")
    if os.path.isfile(p):
        with open(p, "r", encoding="utf-8") as f:
            return json.load(f), "_ents.json"
    sys.dont_write_bytecode = True
    ws = os.path.join(AG, "autopipe")
    if ws not in sys.path:
        sys.path.insert(2, ws)
    from bspmount_ws.bsp import BSP
    from bspmount_ws.fs import find_map
    vpks = []
    if item:
        from hl2mount.vpk import workshop_vpks
        vpks = workshop_vpks(item)
    games = [os.path.join(HL2, g) for g in ("lostcoast", "hl2", "episodic", "ep2")]
    data, where = find_map(name, games, vpks)
    if data is None:
        raise FileNotFoundError("no BSP for " + name)
    return BSP(data, name).load().entities(), "BSP entity lump (" + where.replace(HL2, "<HL2>") + ")"


def dropped_boxes(folder):
    p = os.path.join(folder, "nosky.json")
    if not os.path.isfile(p):
        return []
    with open(p, "r", encoding="utf-8") as f:
        d = json.load(f)
    return [b for b in (d.get("dropped_area_boxes_src") or {}).values() if b and len(b) == 2]


def outputs(e):  # every "target,input,..." value of an entity's outputs
    vals = [v for k, v in e.items() if k.startswith("on") and isinstance(v, str)]
    vals += [v for k, v in e.get("_more", []) if isinstance(v, str)]
    for v in vals:
        p = re.split(r"[,\x1b]", v)
        if len(p) >= 2:
            yield p[0].strip().lower(), p[1].strip().lower()


def switched_names(ents):
    names = set()
    for e in ents:
        for target, inp in outputs(e):
            if inp in SWITCH_INPUTS:
                names.add(target)
    return names


def is_switched(tn, names):
    tn = tn.lower()
    return any(n == tn or (n.endswith("*") and tn.startswith(n[:-1])) for n in names)


def brightness(e):
    """(B, rgb 0..1) as vrad's HDR pass takes it."""
    hdr = nums(e.get("_lighthdr", ""), 4)
    ldr = nums(e.get("_light", ""), 3)
    v = hdr if hdr and hdr[0] >= 0 else ldr
    if not v:
        return 0.0, [1.0, 1.0, 1.0]
    b = v[3] if len(v) >= 4 else 200.0
    scale = nums(e.get("_lightscalehdr", "1"), 1)
    b *= scale[0] if scale else 1.0
    return b, [min(max(c / 255.0, 0.0), 1.0) for c in v[:3]]


def reach_m(e, b):
    f = lambda k: (nums(e.get(k, "0"), 1) or [0.0])[0]
    zero, fifty, dist = f("_zero_percent_distance"), f("_fifty_percent_distance"), f("_distance")
    if zero > 0:
        d = zero
    elif fifty > 0:
        d = fifty * math.sqrt(max(b / LEVEL_END - 1, 1.0))
    else:
        c, l, q = f("_constant_attn"), f("_linear_attn"), f("_quadratic_attn")
        if c <= 0 and l <= 0 and q <= 0:
            q = 1.0
        ratio = c + 100 * l + 10000 * q
        want = b * ratio / LEVEL_END  # c + l d + q d^2 = want
        if q > 0:
            d = (-l + math.sqrt(max(l * l - 4 * q * (c - want), 0))) / (2 * q)
        elif l > 0:
            d = (want - c) / l
        else:
            d = 1e9  # no fall-off at all
    if dist > 0:
        d = min(d, dist)
    return d * INCH  # before the clamp: under 0.5 m it is left out (a glow on a lamp's own shade)


def spot_dir(e):
    a = nums(e.get("angles", "0 0 0"), 3) or [0.0, 0.0, 0.0]
    p = nums(e.get("pitch", ""), 1)
    pitch, yaw = math.radians(p[0] if p else a[0]), math.radians(a[1])
    d = gta([math.cos(pitch) * math.cos(yaw), math.cos(pitch) * math.sin(yaw), math.sin(pitch)])
    n = math.sqrt(sum(x * x for x in d)) or 1.0
    return [x / n for x in d]


def one_map(name, glb_rel):
    folder, item = map_folder(name, glb_rel)
    ents, src = entities(name, folder, item)
    boxes = dropped_boxes(folder)
    names = switched_names(ents)
    c = {"map": name, "glb": glb_rel, "entities_from": src, "light": 0, "light_spot": 0, "light_environment": 0, "kept": 0, "points": 0,
         "spots": 0, "skipped_start_off": 0, "skipped_dropped_part": 0, "skipped_faint": 0, "skipped_bad": 0, "skipped_over_cap": 0,
         "switched_kept": 0, "styled_kept": 0}
    lines, whose = [], {}   # whose: entity index -> its line, for <map>.ents.json
    for ei, e in enumerate(ents):
        cls = e.get("classname", "")
        if cls not in ("light", "light_spot", "light_environment"):
            continue
        c[cls] += 1
        if cls == "light_environment":
            continue
        o = nums(e.get("origin", ""), 3)
        if not o:
            c["skipped_bad"] += 1
            continue
        flags = int((nums(e.get("spawnflags", "0"), 1) or [0])[0])
        if flags & 1:
            c["skipped_start_off"] += 1
            continue
        if any(all(b[0][k] <= o[k] <= b[1][k] for k in range(3)) for b in boxes):
            c["skipped_dropped_part"] += 1
            continue
        b, rgb = brightness(e)
        raw = reach_m(e, b) if b >= MIN_B else 0
        if b < MIN_B or raw < TINY:
            c["skipped_faint"] += 1
            continue
        if len(lines) >= MOST:
            c["skipped_over_cap"] += 1
            continue
        tn = e.get("targetname", "")
        if tn and is_switched(tn, names):
            c["switched_kept"] += 1
        if (nums(e.get("style", "0"), 1) or [0])[0] != 0 or e.get("pattern"):
            c["styled_kept"] += 1
        x, y, z = [v * INCH for v in gta(o)]
        cd, r = K_CANDELA * b, min(max(raw, REACH_LO), REACH_HI)
        s = "%.2f %.2f %.2f %.3f %.3f %.3f %.1f %.2f" % (x, y, z, rgb[0], rgb[1], rgb[2], cd, r)
        if cls == "light_spot":
            d = spot_dir(e)
            inner = (nums(e.get("_inner_cone", "30"), 1) or [30.0])[0]
            outer = (nums(e.get("_cone", "45"), 1) or [45.0])[0]
            lines.append("spot %s %.3f %.3f %.3f %.1f %.1f" % (s, d[0], d[1], d[2], inner, outer))
            c["spots"] += 1
        else:
            lines.append("point " + s)
            c["points"] += 1
        whose[ei] = len(lines) - 1
    c["whose"] = whose
    c["kept"] = len(lines)
    text = "RYKERS LIGHTS 1\n# %s: %d lights (%d point, %d spot), made by maplights\\lights.py from the map's %s. GTA metres from the glb's origin.\n" % (
        name, len(lines), c["points"], c["spots"], src.split(" (")[0])
    text += "# left out: %d start off, %d in the skybox or a hidden room, %d faint or tiny, %d sun (light_environment)\n" % (
        c["skipped_start_off"], c["skipped_dropped_part"], c["skipped_faint"], c["light_environment"])
    text += "".join(l + "\n" for l in lines)
    return c, text


def main():
    write = "--write" in sys.argv
    os.makedirs(STAGED, exist_ok=True)
    rows = []
    for name, glb_rel in maps_list():
        if not glb_rel.endswith(".glb"):
            print("%s: draw file isn't a .glb, left out" % name)
            continue
        try:
            c, text = one_map(name, glb_rel)
        except Exception as ex:
            print("%s: FAILED %s" % (name, ex))
            rows.append({"map": name, "glb": glb_rel, "error": str(ex)})
            continue
        stem = os.path.basename(glb_rel)[:-4] + ".lights.txt"
        staged = os.path.join(STAGED, name + "__" + stem)
        if not inside(STAGED, staged):
            raise ValueError("staged file is outside the staged folder")
        with open(staged, "w", encoding="ascii", newline="\n") as f:
            f.write(text)
        c["file"] = glb_rel[:-4] + ".lights.txt"
        c["file_by_name"] = glb_rel.rsplit("/", 1)[0] + "/" + name + ".lights.txt"  # Sandbox's second try: a later glb in the same folder finds it
        if write:
            got = []
            for rel in (c["file"], c["file_by_name"]):
                target = os.path.join(OUT, *rel.split("/"))
                if not inside(OUT, target):
                    raise ValueError("lights file is outside the mesh folder")
                try:
                    with open(target, "x", encoding="ascii", newline="\n") as f:
                        f.write(text)
                    got.append("new")
                except FileExistsError:
                    got.append("exists, left alone")
            c["written"] = " / ".join(got)
            ents = os.path.join(OUT, *c["file_by_name"].split("/")) + ".ents"
            if not inside(OUT, ents):
                raise ValueError("entities file is outside the mesh folder")
            with open(ents, "w") as f:
                json.dump(c["whose"], f)
        rows.append(c)
        print("%-22s kept %4d (%4d point, %3d spot)  off %3d  sky/hidden %3d  faint %3d  switched %3d  [%s]%s" % (
            name, c["kept"], c["points"], c["spots"], c["skipped_start_off"], c["skipped_dropped_part"], c["skipped_faint"],
            c["switched_kept"], c["entities_from"].split(" (")[0], "  " + c.get("written", "") if write else ""))
    with open(os.path.join(HERE, "lights_counts.json"), "w", encoding="utf-8") as f:
        json.dump(rows, f, indent=1)
    ok = [r for r in rows if "error" not in r]
    print("maps %d, failed %d, lights kept %d" % (len(ok), len(rows) - len(ok), sum(r["kept"] for r in ok)))


if __name__ == "__main__":
    main()
