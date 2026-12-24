"""What a material file says beyond its base colour -> the runner's `rykers_look`, blend data and extra pictures.
Builds on hl2mat's matx.build (normal maps, shine -> roughness, glow, detail)."""
import math, re, struct
import numpy as np
from hl2mount import vmt
from hl2mount.vtf import VTF, decode, mip_size
from .waters import flag


def nested(fs, path, depth=0):
    """All keys with the nested blocks (proxies) kept; an included file's keys underneath."""
    d = fs.read(path)
    if d is None: return {}
    sh, k = vmt.parse(d.decode("latin-1"))
    if sh != "patch": return k
    inc = str(k.get("include", "")).replace("\\", "/").lower()
    out = dict(nested(fs, inc, depth + 1)) if inc and depth < 4 else {}
    for b in ("insert", "replace"):
        if isinstance(k.get(b), dict): out.update(k[b])
    return out


def num(v, or_):
    m = re.search(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", str(v)); x = float(m[0]) if m else or_
    return x if math.isfinite(x) else or_


def yes(k, name): return str(k.get(name, "0")).strip() not in ("0", "", "0.0")


def scroll(keys, var="$basetexturetransform"):
    """Picture widths and heights a second, from a TextureScroll proxy on `var`."""
    p = (keys.get("proxies") or {}); p = p.get("texturescroll") if isinstance(p, dict) else None
    if not isinstance(p, dict) or str(p.get("texturescrollvar", "")).lower() != var: return None
    r, a = num(p.get("texturescrollrate"), 0.0), math.radians(num(p.get("texturescrollangle"), 0.0))
    s = [round(r * math.cos(a), 5), round(r * math.sin(a), 5)]
    return s if any(s) and max(map(abs, s)) <= 64 else None


def frames(data, most=16, side=1024):
    """The pictures of an animated texture in one sheet -> (rgba, cols, rows, count, every n-th kept) or None for a still one."""
    v = VTF(data); n = v.frames
    if n < 2 or v.depth > 1 or v.flags & 0x4000: return None
    every = -(-n // most); keep = list(range(0, n, every)); cols = 2 ** math.ceil(math.log2(math.sqrt(len(keep)))); rows = 2 ** math.ceil(math.log2(-(-len(keep) // cols)))
    size, pics = mip_size(v.fmt, v.width, v.height), []
    for i in keep:
        b = data[v.offset + i * size:v.offset + (i + 1) * size]
        if len(b) < size: break
        a = decode(v.fmt, v.width, v.height, b)
        while max(a.shape[1] * cols, a.shape[0] * rows) > side and min(a.shape[:2]) > 8:
            a = ((a[0::2, 0::2].astype(np.uint16) + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) // 4).astype(np.uint8)
        pics.append(a)
    if len(pics) < 2: return None
    h, w, c = pics[0].shape; sheet = np.zeros((h * rows, w * cols, c), np.uint8)
    for i, a in enumerate(pics): sheet[i // cols * h:(i // cols + 1) * h, i % cols * w:(i % cols + 1) * w] = a
    return sheet, cols, rows, len(pics), every


def kind(shader, keys, tool=False):
    """solid / water / glass / light / stain / unlit, from the shader and the switches."""
    if shader == "water" or "$abovewater" in keys: return "water"
    if flag(keys, "$additive"): return "light"
    if shader == "decalmodulate" or (shader == "modulate"): return "stain"
    if shader == "refract" or yes(keys, "$translucent"): return "glass"
    return "unlit" if shader in ("unlitgeneric", "unlittwotexture") else "solid"


def water_colour(keys):
    """The colour looking down into it: the fog colour of the water, made dark enough to look deep."""
    c = [float(x) for x in re.findall(r"\d*\.?\d+", str(keys.get("$fogcolor", "")))[:3]]
    if len(c) != 3: return [0.03, 0.06, 0.06]
    if str(keys.get("$fogcolor", "")).strip().startswith("{") or max(c) > 1: c = [x / 255 for x in c]
    return [round(min(max(x, 0.0), 1.0) ** 2.2 * 0.6, 4) for x in c]
