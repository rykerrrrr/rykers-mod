"""The entity classes a game's own editor files (.fgd) describe: which model a class is drawn with. Read only."""
import glob, os, re

HEAD = re.compile(r'@(\w+)([^=\[\]@]*?)=\s*([A-Za-z_]\w*)', re.S)
MODEL = re.compile(r'^\s*model\s*\(\s*\w+\s*\)[^:\n]*:\s*"[^"\n]*"\s*:\s*"([^"\n]+\.mdl)"', re.I | re.M)


def read(text):
    """{class: (own model or None, [base classes])}"""
    text = re.sub(r"//[^\n]*", "", text); out = {}; H = list(HEAD.finditer(text))
    for m, nx in zip(H, H[1:] + [None]):
        head, body = m.group(2), text[m.end():nx.start() if nx else len(text)]
        s = re.search(r'studio(?:prop)?\s*\(\s*"([^"]+\.mdl)"\s*\)', head, re.I); k = MODEL.search(body); b = re.search(r"base\s*\(([^)]*)\)", head, re.I)
        out[m.group(3).lower()] = ((k.group(1) if k else s.group(1) if s else None), [x.strip().lower() for x in b.group(1).split(",")] if b else [])
    return out


class Classes:
    def __init__(self, dirs):
        """dirs: the map's game folders; their editor files are in <game>\\..\\bin, or loose in the folder"""
        self.t, seen = {}, set()
        for d in dirs:
            for f in sorted(glob.glob(os.path.join(glob.escape(os.path.join(os.path.dirname(d), "bin")), "*.fgd"))) + sorted(glob.glob(os.path.join(glob.escape(d), "*.fgd"))):
                if os.path.normcase(f) in seen: continue
                seen.add(os.path.normcase(f))
                for k, v in read(open(f, encoding="latin-1").read()).items(): self.t.setdefault(k, v)
        self.files = len(seen)

    def model(self, c, depth=0):
        """the model of a class, or the first of its bases that has one"""
        m, bases = self.t.get(c, (None, []))
        for b in bases if not m and depth < 8 else []: m = m or self.model(b, depth + 1)
        return m.replace("\\", "/").lower() if m else None

    def has(self, c): return c in self.t
