"""Water that is a model and no $abovewater surface (Black Mesa's Xen): lakes and streams drawn with Refract, falls and foam as see-through sheets.
As glass they were a pale film: the runner's glass adds a little light of its own, the same at noon and in a dark cave, before no fog, and the map plugin draws none.
  pool   Refract water with a tint   -> our water look (dark, smooth, moving ripples) in the tint of the game
  film   Refract water without one, hardly bending (a healing pool: its glowing floor is what one sees) -> glass so clear that only a flat view shows it
  sheet  a moving see-through picture -> cut out (alpha test) and drawn, lit and fogged with the walls: its own tiling, speed, colour ($color2) and shape ($detail as mask)
  flow   the same without see-through -> its own tiling, speed and colour
Both drawers know all of it already: the shape is a `rykers_blend` with an empty picture, and COLOR_0.a one half wherever there is a mask."""
import math, re
import numpy as np
from . import matx

WET = re.compile(r"water|liquid|waterfall|healingisland(small)?stream")
FALL = re.compile(r"water|foam|stream")
CLEAR = (0.03, 0.06, 0.06)     # clear deep water (as mats.water_colour says when a file has no fog)
THICK = 3.0                    # hard strands with holes between look thinner than the soft sheets, which lie in layers over each other
BRIGHT = 0.15                  # a water colour over this is a fog colour meant for a look through metres of it, not for its top


def floats(v): return [float(x) for x in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", str(v))]


def flag(keys, k):
    """A material flag as Source reads it: a whole number, so ".3" is off"""
    v = floats(keys.get(k, "0")); return bool(v) and int(v[0]) != 0


def proxies(keys):
    p = keys.get("proxies"); return p if isinstance(p, dict) else {}


def moving(keys, var):
    """(2 x 3 matrix, UV a second) of a texture transform: its text, TextureTransform with its start values and the LinearRamp on its place, TextureScroll"""
    c, s, a, t, v = [.5, .5], [1., 1.], 0.0, [0., 0.], [0., 0.]; P = proxies(keys); tt, ts, lr = P.get("texturetransform"), P.get("texturescroll"), P.get("linearramp")
    two = lambda x, d: (lambda f: (f * 2)[:2] if f else list(d))(floats(x))
    low = lambda d, k: str(d.get(k, "")).lower()
    if isinstance(tt, dict) and low(tt, "resultvar") == var:
        c, s, t = (two(keys.get(low(tt, k)), d) for k, d in (("centervar", (0, 0)), ("scalevar", (1, 1)), ("translatevar", (0, 0)))); a = (floats(keys.get(low(tt, "rotatevar"))) or [0.0])[0]
        if any(isinstance(P.get(q), dict) and low(P[q], "resultvar") == low(tt, "rotatevar") != "" for q in ("sine", "linearramp")): a = 0.0   # it turns to and fro: we can't
        m = re.fullmatch(re.escape(low(tt, "translatevar")) + r"\[([01])\]", low(lr, "resultvar")) if isinstance(lr, dict) and tt.get("translatevar") else None
        if m: v[int(m[1])] = (floats(lr.get("rate")) or [0.0])[0]
    else:
        m = re.match(r"\s*center\s+(\S+)\s+(\S+)\s+scale\s+(\S+)\s+(\S+)\s+rotate\s+(\S+)\s+translate\s+(\S+)\s+(\S+)", str(keys.get(var, "")), re.I)
        if m:
            f = [(floats(x) or [0.0])[0] for x in m.groups()]; c, s, a, t = f[:2], f[2:4], f[4], f[5:]
    if isinstance(ts, dict) and low(ts, "texturescrollvar") == var:
        r, w = (floats(ts.get("texturescrollrate")) or [0.0])[0], math.radians((floats(ts.get("texturescrollangle")) or [0.0])[0]); v = [v[0] + r * math.cos(w), v[1] + r * math.sin(w)]
    k = math.radians(a); R = np.array([[math.cos(k), -math.sin(k)], [math.sin(k), math.cos(k)]]) @ np.diag(s); M = np.c_[R, np.array(c) + t - R @ c]
    if not np.isfinite(M).all() or np.abs(M).max() > 256 or np.abs(np.linalg.det(R)) < 1e-6: M = np.eye(2, 3)
    return M, [round(x, 5) if math.isfinite(x) and abs(x) <= 64 else 0.0 for x in v]


def ripples(keys):
    """(tiling [u, v], UV a second) of a lake's ripples. The drawers know no tiling of a water picture, so the surface's own UVs get it (weights). A turn is left out,
    else its tangents would be wrong; the ripples only run the way they would with it."""
    M, v = moving(keys, "$bumptransform"); s = np.hypot(M[0], M[1])[:2]
    if (np.abs(s - 1) < .01).all(): s = np.ones(2)
    return [round(float(q), 4) for q in s], [round(float(q), 5) + 0.0 for q in np.linalg.inv(M[:, :2] / s) @ v]


def moves(keys, var="$basetexturetransform"):
    M, v = moving(keys, var); return any(v)


def what(path, shader, keys):
    """pool, film, sheet, flow or None (no such water: everything stays as it was)"""
    p = (path or "").lower()
    if "$abovewater" in keys or shader == "water" or not WET.search(p) or p.startswith(("materials/effects/", "materials/particle/")) or flag(keys, "$additive"): return None
    if shader == "refract":
        if keys.get("$refracttinttexture") or not (keys.get("$normalmap") or keys.get("$bumpmap")): return None   # a picture says where it is
        t = floats(keys.get("$refracttint")); a = floats(keys.get("$refractamount"))
        return "film" if (not t or max(t) - min(t) < .02) and a and abs(a[0]) <= .05 else "pool"
    if shader not in ("vertexlitgeneric", "unlitgeneric") or not keys.get("$basetexture") or not p.startswith("materials/models/") or not FALL.search(p) or not moves(keys): return None
    return "sheet" if flag(keys, "$translucent") or flag(keys, "$alphatest") else "flow"


def tint(keys):
    """$color x $color2, linear: over 1 it is as written (as the shader's constant is made)"""
    out = np.ones(3)
    for k in ("$color", "$color2"):
        f = floats(keys.get(k, ""))
        if len(f) == 1: f *= 3
        if len(f) < 3: continue
        c = np.array(f[:3]) / (255 if str(keys[k]).strip().startswith("{") else 1); out *= np.where(c > 1, c, np.clip(c, 0, 1) ** 2.2)
    return out


def veiled(c, keys):
    """The tint of a sheet as one sees it: half of what a wet see-through sheet shows is the white of its reflection ($envmap), which the cut-out one lacks"""
    return (c + c.max()) / 2 if str(keys.get("$envmap", "")).strip() else c


def refract_colour(keys):
    t = np.array((floats(keys.get("$refracttint")) + [1, 1, 1])[:3]) if len(floats(keys.get("$refracttint"))) >= 3 else np.ones(3)
    t = np.clip(t, 0, None); t = t / max(t.max(), 1e-3); return [round(float(x), 4) for x in np.array(CLEAR) * t]


def deep_colour(keys, colour, depth):
    """The colour of real water seen from above. Fog far away means clear water: a bright fog colour shows only as much as the water is deep (inches), else a clear
    pool with green fog is green paint. A dark one stays what it was."""
    e = floats(keys.get("$fogend")); s = floats(keys.get("$fogstart"))
    if max(colour) <= BRIGHT or not e or not depth or e[0] <= (s[0] if s else 0): return colour
    f = float(np.clip((depth - (s[0] if s else 0)) / (e[0] - (s[0] if s else 0)), .1, 1)); return [round(float(a + (b - a) * f), 4) for a, b in zip(refract_colour(keys), colour)]


def mask_g(m):
    """What the drawers must read in the mask picture (red one half, vertex weight one half) to see the share m of the sheet: smoothstep backwards"""
    x = np.linspace(0, 1, 1025); w = x * x * (3 - 2 * x); t = np.interp(1 - np.clip(m, 0, 1), w, x); return np.where(t <= .5, (1 - 1.5 * t) / np.maximum(1 - t, .1), .5 / np.maximum(t, 1e-6) - .5)


def cutoff(alpha, keys, mask=None):
    """Where to cut so that as much is left standing as the soft picture hides (alpha 0..255, mask 0..1 or None: they tile differently, so every pair of them may meet)"""
    r = floats(keys.get("$alphatestreference"))
    if flag(keys, "$alphatest") and not flag(keys, "$translucent") and mask is None: return round(min(max(r[0] if r else .5, .05), .95), 3)
    a = np.quantile(alpha, np.linspace(0, 1, 201)) / 255; k = min(max((floats(keys.get("$alpha")) or [1.0])[0], 0), 1)
    if mask is not None and (mask > .02).any(): a = np.outer(a, np.quantile(mask[mask > .02], np.linspace(0, 1, 201))).ravel()
    return round(float(np.clip(np.quantile(a, 1 - min(a.mean() * k * THICK, .9)), .05, .9)), 3)


def dress(m, how, keys, T, I):
    """The finished material m made what `how` says -> its kind for the rest of the look. Changes m only."""
    p = m.setdefault("pbrMetallicRoughness", {}); x = m.setdefault("extras", {}); e = m.get("extensions", {}); lk = {"version": 1}
    x["rykers_water"] = {"version": 1, "as": how}; x.pop("additive", None)
    if how in ("pool", "film"):
        for k in ("baseColorTexture", "metallicRoughnessTexture"): p.pop(k, None)
        m["alphaMode"] = "BLEND"; m.pop("alphaCutoff", None)
        if how == "film": p.update(baseColorFactor=[.05, .05, .05, .1], roughnessFactor=.1); lk["kind"] = "glass"
        else:
            p.update(baseColorFactor=refract_colour(keys) + [1.0], roughnessFactor=.06); size, v = ripples(keys)
            if size != [1.0, 1.0]: x["rykers_water"]["tiling"] = size
            lk.update(kind="water", scroll=v if any(v) else [.03, .02], scroll2=[-.02, .025])
            if "normalTexture" in m: m["normalTexture"]["scale"] = .4
        x["rykers_look"] = lk; return lk["kind"]
    tp = matx.tex_path(str(keys["$basetexture"])); t = T.get(tp); M, v = moving(keys, "$basetexturetransform"); c = tint(keys) if how == "flow" else veiled(tint(keys), keys); a = t["rgba"] if t else None; e.pop("RYKERS_detail", None)
    if how == "sheet": e.pop("KHR_materials_unlit", None)   # it would shine in a dark cave
    if t is not None and (c.max() > 1 or how == "sheet"):   # brighter than a factor can say, or its alpha was made for glass or a cut
        def picture():
            lin = (a[..., :3] / 255.0) ** 2.2 * np.maximum(c, 1); rgb = np.round(np.clip(lin, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8); return np.dstack([rgb, a[..., 3] if a.shape[2] == 4 else np.full(a.shape[:2], 255, np.uint8)]) if how == "sheet" else rgb
        p["baseColorTexture"] = {"index": I.add(("wet", tp, tuple(np.round(np.maximum(c, 1), 4)), how), "colour", tp.split("/")[-1][:-4] + "_wet.png", picture)}
    p["baseColorFactor"] = [round(float(q), 4) for q in np.clip(c, 0, 1)] + [1.0]; d = None
    if how == "sheet":
        x.pop("rykers_cut", None); m["alphaMode"] = "MASK"; p["roughnessFactor"] = .5; p.pop("metallicRoughnessTexture", None)
        f = floats(keys.get("$detailblendfactor")); f = f[0] if f else 1.0
        if (floats(keys.get("$detailblendmode")) or [0])[0] == 8 and (floats(keys.get("$detailscale")) or [4.0])[0] == 1:
            dp = matx.tex_path(str(keys.get("$detail", ""))); d = T.get(dp); d = np.clip(1 + f * (d["rgba"][..., 3] / 255.0 - 1), 0, 1) if d is not None and d["rgba"].shape[2] == 4 else None
        m["alphaCutoff"] = cutoff(a[..., 3], keys, d) if a is not None and a.shape[2] == 4 else .5
    if d is not None or np.abs(M - np.eye(2, 3)).max() > 1e-6:
        mean = [128, 128, 128] if a is None else a[..., :3].reshape(-1, 3).mean(0).round().astype(int).tolist()
        bl = {"version": 1, "factor": "COLOR_0.a", "blendTexture": {"index": I.add(("wet nothing", tuple(mean)), "colour", "nothing.png", lambda: np.tile(np.array(mean + [0], np.uint8), (8, 8, 1)))},
              "baseUvTransform": [[round(float(q), 6) for q in r] for r in M]}
        if d is not None: bl["modulateTexture"] = {"index": I.add(("wet mask", dp, f), "data", dp.split("/")[-1][:-4] + "_shape.png", lambda: np.dstack([np.full(d.shape, 128, np.uint8), np.round(mask_g(d) * 255).clip(0, 255).astype(np.uint8), np.zeros(d.shape, np.uint8)]))}
        x["rykers_blend"] = bl; x["rykers_water"]["weight"] = 128 if d is not None else 0
    lk["kind"] = "solid"
    if any(v): lk["scroll"] = v
    x["rykers_look"] = lk; return "sheet" if how == "sheet" else "solid"


def not_added(m, keys):
    """A finished material taken for added light because of "$additive .3" (off in the game): cut out again -> whether it was one"""
    x = m.get("extras") or {}
    if not x.get("additive") or not floats(keys.get("$additive", "0")) or not any(floats(keys["$additive"])) or flag(keys, "$additive"): return False
    x.pop("additive"); x.pop("rykers_look", None); m.pop("alphaMode", None)
    if flag(keys, "$alphatest"): m["alphaMode"] = "MASK"; m.setdefault("alphaCutoff", cutoff(None, {**keys, "$translucent": "0"}))
    else: m.pop("alphaCutoff", None)
    return True


def weights(j, b):
    """COLOR_0.a of everything that shows a sheet or flow with a blend: one value all over -> how many. And the tiling of a lake's ripples, into its UVs (once)"""
    from .enrich import array
    n = 0; made = {}; wet = [(m.get("extras") or {}).get("rykers_water") or {} for m in j["materials"]]
    for me in j["meshes"]:
        for p in me["primitives"]:
            q = wet[p["material"]] if "material" in p else {}; w, t, uv = q.get("weight"), q.get("tiling"), p["attributes"].get("TEXCOORD_0")
            if t and uv is not None:
                if (uv, *t) not in made: made[uv, *t] = b.accessor(array(j, b.bin, uv).astype(np.float32) * np.float32(t), "VEC2", 34962)
                p["attributes"] = {**p["attributes"], "TEXCOORD_0": made[uv, *t]}
            if w is None: continue
            k = j["accessors"][p["attributes"]["POSITION"]]["count"], w
            if k not in made: made[k] = b.accessor(np.tile(np.array([255, 255, 255, w], np.uint8), (k[0], 1)), "VEC4", 34962, normalized=True)
            p["attributes"] = {**p["attributes"], "COLOR_0": made[k]}; n += 1
    for q in wet: q.pop("tiling", None)
    return n


def depths(bsp):
    """{texinfo: the deepest water under it, inches} from the map's own list of water volumes (LUMP_LEAFWATERDATA)"""
    out = {}
    try: r = np.frombuffer(bsp.raw(36), np.dtype([("top", "<f4"), ("low", "<f4"), ("ti", "<i2"), ("pad", "<i2")]))
    except ValueError: return out
    for q in r:
        if 0 <= q["ti"] < len(bsp.texinfo) and np.isfinite([q["top"], q["low"]]).all():
            n = bsp.texname(int(bsp.texinfo[int(q["ti"])]["texdata"])).lower(); out[n] = max(out.get(n, 0.0), float(q["top"] - q["low"]))
    return out
