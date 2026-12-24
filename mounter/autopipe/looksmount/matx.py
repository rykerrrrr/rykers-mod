"""hl2mat: the rest of an HL2 material -> standard glTF material data, for world faces and props.

What a VMT turns into (MATERIALS.md has the why and the PROVEN / GUESS marks):
  $bumpmap (+ $ssbump)              -> normalTexture (green flipped: HL2 maps are DirectX style, glTF wants OpenGL style)
  $envmap masks x $envmaptint,
  $phongexponent                    -> roughnessFactor + metallicRoughnessTexture (G = roughness / factor, B = metal 0)
  $selfillum (+ $selfillummask)     -> emissiveTexture (base RGB x mask) + emissiveFactor ($selfillumtint)
  $detail                           -> extension RYKERS_detail (not baked: see MATERIALS.md)
  $translucent / $alphatest / $additive / $nocull -> alphaMode BLEND / MASK + alphaCutoff / BLEND + extras / doubleSided
  UnlitGeneric / UnlitTwoTexture    -> KHR_materials_unlit
Keys are read the way HL2 sees them on a DX9 card with HDR: the top block, then the >=dx90, >=dx90_20b,
<shader>_dx9 and <shader>_hdr_dx9 blocks on top (90 world materials have $bumpmap only in such a block, SURVEY.md)."""
import re
import numpy as np
from hl2mount import vmt
from hl2mount.vtf import VTF, png_later, pool

VTF_NORMAL = 0x80            # TEXTUREFLAGS_NORMAL
VTF_SSBUMP = 0x08000000      # TEXTUREFLAGS_SSBUMP
ROUGH_DULL = 0.9             # no shine at all: today's value
ROUGH_SPAN = 0.55            # full mask x full tint -> 0.9 - 0.55 = 0.35 (GUESS, tune in game)
BASEALPHA_INVERTED = True    # $basealphaenvmapmask: shine = 1 - base alpha (GUESS from the SDK shaders + alpha stats)
FLIP_GREEN = True            # PROVEN by tools/greencheck.py: 88 of 96 HL2 normal maps are DirectX style (green = down)

# Source's radiosity / self-shadowed bump basis (bumpvects.cpp GetBumpNormals, "Efficient Self-Shadowed Radiosity
# Normal Mapping", Green 2007): an SSBump texel (r, g, b) holds how much light comes along each of the 3 basis vectors.
SQ6, SQ2, SQ3, SQ23 = 1 / 6 ** 0.5, 1 / 2 ** 0.5, 1 / 3 ** 0.5, (2 / 3) ** 0.5
SSBUMP_BASIS = np.array([[SQ23, 0.0, SQ3], [-SQ6, SQ2, SQ3], [-SQ6, -SQ2, SQ3]])


def downscale(rgba, maxsize):
    while max(rgba.shape[0], rgba.shape[1]) > maxsize and rgba.shape[0] > 1 and rgba.shape[1] > 1:
        h, w = rgba.shape[0] // 2 * 2, rgba.shape[1] // 2 * 2
        a = rgba[:h, :w].astype(np.uint16)
        rgba = ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return rgba


def resize_nearest(a, h, w):
    if a.shape[0] == h and a.shape[1] == w:
        return a
    ys = (np.arange(h) * a.shape[0] // h).clip(0, a.shape[0] - 1)
    xs = (np.arange(w) * a.shape[1] // w).clip(0, a.shape[1] - 1)
    return a[ys][:, xs]


def tex_path(name):
    if not name:
        return None
    tp = "materials/" + name.replace("\\", "/").strip("/").lower()
    return tp if tp.endswith(".vtf") else tp + ".vtf"


def on(keys, k):
    v = str(keys.get(k, "0")).strip().lower()
    return v not in ("0", "", "false", "0.0")


def num(keys, k, default):
    m = re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", str(keys.get(k, "")))
    return float(m[0]) if m else default


def vec3(keys, k, default):
    s = str(keys.get(k, "")).strip()
    m = [float(x) for x in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", s)]
    if not m:
        return list(default)
    if len(m) == 1:
        m = m * 3
    m = m[:3]
    if s.startswith("{"):            # {r g b} is 0..255
        m = [x / 255.0 for x in m]
    return m


class Mat:
    def __init__(self, path, shader, keys):
        self.path, self.shader, self.keys = path, shader, keys

    @property
    def alpha_mode(self):
        if on(self.keys, "$translucent") or on(self.keys, "$additive"):
            return "BLEND"
        if on(self.keys, "$alphatest"):
            return "MASK"
        return "OPAQUE"


def merged(shader, keys):
    out = {k: v for k, v in keys.items() if not isinstance(v, dict)}
    for blk in (">=dx90", ">=dx90_20b", shader + "_dx9", shader + "_hdr_dx9"):
        b = keys.get(blk)
        if isinstance(b, dict):
            out.update({k: v for k, v in b.items() if not isinstance(v, dict)})
    return out


def load(fs, path, depth=0):
    """A VMT with its DX9 blocks merged; patch VMTs (the map's cubemap copies) resolved to what they include."""
    data = fs.read(path)
    if data is None:
        return None
    shader, keys = vmt.parse(data.decode("latin-1"))
    if shader == "patch":
        inc = keys.get("include", "").replace("\\", "/").lower()
        base = load(fs, inc, depth + 1) if inc and depth < 4 else None
        if base is None:
            return Mat(path, "patch", {})
        k = dict(base.keys)
        for blk in ("insert", "replace"):
            if isinstance(keys.get(blk), dict):
                k.update({a: b for a, b in keys[blk].items() if not isinstance(b, dict)})
        return Mat(path, base.shader, k)
    return Mat(path, shader, merged(shader, keys))


class Textures:
    """VTF -> RGBA uint8 (top mip, downscaled to maxtex), cached, plus the VTF flags."""

    def __init__(self, fs, log, maxtex):
        self.fs, self.log, self.maxtex = fs, log, maxtex
        self.cache, self.soon = {}, {}

    def get(self, tp):
        if tp is None:
            return None
        if tp in self.cache:
            return self.cache[tp]
        if tp in self.soon:
            res = self.cache[tp] = self.soon.pop(tp).result()
            return res
        res = self.cache[tp] = self.read(tp)
        return res

    def ahead(self, paths):
        """Read these by the step's threads; get() waits for the one it wants."""
        p = pool()
        for tp in paths if p else ():
            if tp and tp not in self.cache and tp not in self.soon:
                self.soon[tp] = p.submit(self.read, tp)

    def read(self, tp):
        res = None
        d = self.fs.read(tp)
        if d is None:
            self.log("  MISSING texture %s" % tp)
        else:
            try:
                v = VTF(d)
                res = {"rgba": downscale(v.rgba, self.maxtex), "flags": v.flags, "w": v.width, "h": v.height,
                       "fmt": v.format_name}
            except Exception as e:
                self.log("  texture %s could not be read (%s)" % (tp, e))
        return res


def normal_rgb(t, ssbump):
    """Texture dict -> RGB uint8 tangent-space normal map in glTF's convention (+X right, +Y up the image)."""
    c = t["rgba"][..., :3].astype(np.float64) / 255.0
    if ssbump:
        n = c @ SSBUMP_BASIS          # sum of the basis vectors weighted by r, g, b: Source-convention normal
    else:
        n = c * 2.0 - 1.0
    if FLIP_GREEN:
        n[..., 1] = -n[..., 1]
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    return np.clip(np.round((n * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8)


def grey(rgb):
    return rgb[..., :3].astype(np.float64).mean(-1) / 255.0


def clear(t):
    """Has a texture's alpha anything below 255? Asked once."""
    if "clear" not in t:
        t["clear"] = bool(t["rgba"][..., 3].min() < 255)
    return t["clear"]


class Images:
    """The images of one output .glb, each made once (key -> glTF texture index)."""

    def __init__(self, b):
        self.b, self.idx, self.kinds, self.rough = b, {}, {}, {}

    def add(self, key, kind, name, make):
        if key in self.idx:
            return self.idx[key]
        arr = make()
        if arr is None:
            self.idx[key] = None
            return None
        arr = np.ascontiguousarray(arr)
        t = self.b.image(png_later(arr), name)
        self.idx[key] = t
        self.kinds[t] = (kind, arr.shape[1], arr.shape[0])
        return t


def build(mat, T, I, base_tp, layer=1, stats=None):
    """The extra glTF material data of `mat` (a Mat). Returns (dict to merge into the glTF material, info dict).
    base_tp: the base texture path in use (layer 2 of a blend: $basetexture2). Base colour, alpha and doubleSided
    stay with the caller (as today); this adds normalTexture, metallicRoughness, emissive and the extensions."""
    k, sh = mat.keys, mat.shader
    out, info, ext, extras = {}, {}, {}, {"vmt": mat.path, "shader": sh}
    if stats is None:
        stats = {}

    def count(x):
        stats[x] = stats.get(x, 0) + 1

    if k.get("$surfaceprop"):
        extras["surfaceprop"] = k["$surfaceprop"]
    if sh in ("unlitgeneric", "unlittwotexture"):
        ext["KHR_materials_unlit"] = {}
        count("unlit")
        out["extensions"] = ext
        out["extras"] = extras
        return out, info
    if sh in ("water", "refract", "eyes", "eyeball", "eyerefract", "teeth") or "$abovewater" in k:
        out["extras"] = extras
        return out, info
    base = T.get(base_tp)

    # -- normal map
    bump_key = "$bumpmap2" if layer == 2 and k.get("$bumpmap2") else "$bumpmap"
    nt = T.get(tex_path(k.get(bump_key))) if k.get(bump_key) else None
    if nt is not None and nt["fmt"] == "UV88":   # water du/dv, not a normal map
        nt = None
    if nt is not None:
        ss = on(k, "$ssbump") or bool(nt["flags"] & VTF_SSBUMP)
        tp = tex_path(k.get(bump_key))
        t = I.add(("normal", tp, ss), "normal", tp.split("/")[-1][:-4] + "_n.png", lambda: normal_rgb(nt, ss))
        if t is not None:
            out["normalTexture"] = {"index": t, "scale": 1.0}
            info["normal"] = tp + (" (ssbump converted)" if ss else "")
            count("normal_ssbump" if ss else "normal")
            if not nt["flags"] & VTF_NORMAL:
                count("normal_without_vtf_normal_flag")

    # -- roughness from the shine masks
    rough_c, masks, why, spec = ROUGH_DULL, [], [], []
    envmap = bool(k.get("$envmap"))
    tint = float(np.mean(vec3(k, "$envmaptint", (1, 1, 1)))) if envmap else 0.0
    if envmap:
        if k.get("$envmapmask"):
            mt = T.get(tex_path(k["$envmapmask"]))
            if mt is not None:
                masks.append(lambda: grey(mt["rgba"])); why.append("$envmapmask"); spec.append(("m", tex_path(k["$envmapmask"])))
        if on(k, "$normalmapalphaenvmapmask") and nt is not None and clear(nt):
            masks.append(lambda: nt["rgba"][..., 3] / 255.0); why.append("normal alpha"); spec.append(("n", tex_path(k.get(bump_key))))
        if on(k, "$basealphaenvmapmask") and base is not None and clear(base):
            masks.append(lambda: 1.0 - base["rgba"][..., 3] / 255.0 if BASEALPHA_INVERTED else base["rgba"][..., 3] / 255.0); why.append("base alpha (inverted)" if BASEALPHA_INVERTED else "base alpha")
            spec.append(("b", base_tp))
        rough_c = ROUGH_DULL - ROUGH_SPAN * tint
    rough_img, known = None, (tuple(spec), tint)
    if masks and known in I.rough:   # a map's patched copies of one material ask for the same picture again and again
        rough_img = I.rough[known][0]
    elif masks:
        masks = [x() for x in masks]
        h = max(m.shape[0] for m in masks); w = max(m.shape[1] for m in masks)
        m = np.ones((h, w))
        for x in masks:
            m = m * resize_nearest(x, h, w)
        rough_img = ROUGH_DULL - ROUGH_SPAN * tint * m
        I.rough[known] = rough_img, float(rough_img.min()), float(rough_img.max()), float(rough_img.mean())
    if on(k, "$phong"):                                   # creatures, soldiers, the crowbar (never a static prop)
        e = num(k, "$phongexponent", 5.0)
        r_ph = float(np.sqrt(np.sqrt(2.0 / (e + 2.0))))   # Blinn-Phong exponent -> GGX alpha -> roughness
        pm = None
        if nt is not None and clear(nt):
            pm = nt["rgba"][..., 3] / 255.0              # Source's phong mask: the normal map's alpha
        ph = ROUGH_DULL - (ROUGH_DULL - r_ph) * (pm if pm is not None else 1.0)
        if rough_img is not None and np.ndim(ph):
            hh, ww = rough_img.shape
            rough_img = np.minimum(rough_img, resize_nearest(ph, hh, ww))
        elif rough_img is not None:
            rough_img = np.minimum(rough_img, ph)
        elif np.ndim(ph):
            rough_img = ph
        else:
            rough_c = min(rough_c, float(ph))
        why.append("phong exponent %g" % e); spec.append(("p", e, pm is not None and tex_path(k.get(bump_key))))
        count("phong")
    pbr = {"metallicFactor": 0.0, "roughnessFactor": round(float(rough_c), 4)}
    if rough_img is not None:
        got = I.rough.get(known)
        lo, hi, mean = got[1:] if got and got[0] is rough_img else (float(rough_img.min()), float(rough_img.max()), float(rough_img.mean()))
        if hi - lo < 2.0 / 255:
            pbr["roughnessFactor"] = round(hi, 4)
        else:
            def shine():
                g = np.clip(np.round(rough_img / hi * 255), 0, 255).astype(np.uint8)
                return np.stack([np.full_like(g, 255), g, np.zeros_like(g)], -1)
            key = ("mr", tuple(spec), round(tint, 4))   # same masks + tint = same image (patched cubemap copies)
            t = I.add(key, "roughness", mat.path.split("/")[-1][:-4] + ("_2" if layer == 2 else "") + "_mr.png", shine)
            pbr["roughnessFactor"] = round(hi, 4)        # a reader without textures sees the dullest part (safe)
            pbr["metallicRoughnessTexture"] = {"index": t}
            extras["rough_mean"] = round(mean, 3)
            count("roughness_texture")
    if why:
        info["shine"] = why
    if envmap:
        extras["envmaptint"] = round(tint, 3)
        count("envmap")
    out["pbrMetallicRoughness"] = pbr

    # -- glow
    if on(k, "$selfillum") and base is not None:
        mask = None
        if k.get("$selfillummask"):
            st = T.get(tex_path(k["$selfillummask"]))
            if st is not None:
                mask = grey(st["rgba"])
        if mask is None:
            mask = base["rgba"][..., 3] / 255.0
        bh, bw = base["rgba"].shape[:2]
        mask = resize_nearest(mask, bh, bw)

        def em():
            return np.clip(np.round(base["rgba"][..., :3] * mask[..., None]), 0, 255).astype(np.uint8)
        t = I.add(("emissive", base_tp, k.get("$selfillummask")), "emissive", base_tp.split("/")[-1][:-4] + "_e.png", em)
        out["emissiveTexture"] = {"index": t}
        out["emissiveFactor"] = [round(min(max(x, 0.0), 1.0), 4) for x in vec3(k, "$selfillumtint", (1, 1, 1))]
        info["glow"] = "$selfillummask" if k.get("$selfillummask") else "base alpha"
        count("emissive")

    # -- detail texture (not baked: it tiles 4-8x finer than the base)
    if k.get("$detail"):
        dt = T.get(tex_path(k["$detail"]))
        if dt is not None:
            tp = tex_path(k["$detail"])
            t = I.add(("detail", tp), "detail", tp.split("/")[-1][:-4] + "_d.png", lambda: dt["rgba"][..., :3])
            ext["RYKERS_detail"] = {"texture": {"index": t}, "scale": num(k, "$detailscale", 4.0),
                                    "blendFactor": num(k, "$detailblendfactor", 1.0),
                                    "blendMode": int(num(k, "$detailblendmode", 0))}
            count("detail")
    if on(k, "$additive"):
        extras["additive"] = True
        count("additive")
    if ext:
        out["extensions"] = ext
    out["extras"] = extras
    return out, info


def strip_alpha(rgba):
    return rgba[..., :3] if rgba.ndim == 3 and rgba.shape[2] == 4 else rgba
