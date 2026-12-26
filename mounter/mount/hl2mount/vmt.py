"""Very small VMT (KeyValues text) reader: shader name plus flat lower-case keys of the top block."""
import re

_TOK = re.compile(r'"([^"]*)"|(\{)|(\})|([^\s{}"]+)')


def tokens(text):
    text = re.sub(r"//[^\n]*", "", text)
    for m in _TOK.finditer(text):
        if m.group(2): yield "{"
        elif m.group(3): yield "}"
        else: yield m.group(1) if m.group(1) is not None else m.group(4)


def parse(text):
    """Returns (shader, dict). Nested blocks become dicts (proxies, insert, replace, fallbacks)."""
    toks = list(tokens(text))
    pos = 0

    def block():
        nonlocal pos
        out = {}
        while pos < len(toks):
            t = toks[pos]; pos += 1
            if t == "}":
                return out
            if pos < len(toks) and toks[pos] == "{":
                pos += 1
                out[t.lower()] = block()
            elif pos < len(toks):
                out[t.lower()] = toks[pos]; pos += 1
        return out

    if not toks:
        return "", {}
    shader = toks[0]; pos = 1
    if pos < len(toks) and toks[pos] == "{":
        pos += 1
        return shader.lower(), block()
    return shader.lower(), {}


class Material:
    def __init__(self, name, shader, keys, path):
        self.name, self.shader, self.keys, self.path = name, shader, keys, path

    def texture(self):
        # The "eyes" shader puts $basetexture (the white of the eye) on the mesh's own UVs and projects $iris on
        # top. The old code returned $iris here, which smeared the iris over the whole eye and made it look dark.
        # "eyerefract" (later games) has no $basetexture: fall back to $iris.
        k = self.keys
        return k.get("$basetexture") or k.get("$iris")

    def iris(self):
        """The projected iris texture of an eye material, or None."""
        if self.shader in ("eyes", "eyerefract") or "$iris" in self.keys:
            return self.keys.get("$iris")
        return None

    @property
    def alpha_mode(self):
        k = self.keys
        if k.get("$translucent", "0") not in ("0", ""):
            return "BLEND"
        if k.get("$alphatest", "0") not in ("0", ""):
            return "MASK"
        return "OPAQUE"


def include_path(v):
    inc = str(v or "").replace("\\", "/").strip().lower()
    if not inc.startswith("materials/") or "\x00" in inc or ":" in inc or any(x in ("", ".", "..") for x in inc.split("/")):
        return ""
    return inc


def load(fs, vmt_path, log, depth=0):
    data = fs.read(vmt_path)
    if data is None:
        return None
    shader, keys = parse(data.decode("latin-1"))
    if shader == "patch" and depth < 4:
        inc = include_path(keys.get("include", ""))
        base = load(fs, inc, log, depth + 1) if inc else None
        merged = dict(base.keys) if base else {}
        for blk in ("insert", "replace"):
            if isinstance(keys.get(blk), dict):
                merged.update(keys[blk])
        log("  patch VMT %s -> include %s (%s)" % (vmt_path, inc, "found" if base else "MISSING"))
        return Material(vmt_path, base.shader if base else "patch", merged, vmt_path)
    return Material(vmt_path, shader, keys, vmt_path)
