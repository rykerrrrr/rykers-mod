"""The shade of what a map's file holds without drawing it: a part's other skins, and the pieces of what breaks (extras.rykers_parts). Without one they are
as bright as under the open sky: splinters that glow in a dark room. Another skin gets its part's own shade, a piece the middle one of all parts that have one.
  hidden(j): on a glb's JSON, for enrich.   python -I hidden.py <finished.glb> ..: the same in finished files; only that number is added, all else stays."""
import json, os, struct, sys
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80


def under(j, i):
    todo = [i]
    while todo:
        n = j["nodes"][todo.pop()]; todo += n.get("children", ())
        if "mesh" in n: yield n


def shade_of(j, i):
    s = [x for x in (n.get("extras", {}).get("rykers_shade") for n in under(j, i)) if x is not None]
    return sum(s) / len(s) if s else None


def hidden(j):
    """-> how many nodes got a shade"""
    V = ((j.get("extras") or {}).get("rykers_parts") or {}).get("variants") or {}
    if not V: return 0
    own = {}
    for i, n in enumerate(j["nodes"]):
        if n.get("name", "").startswith("part:"):
            s = shade_of(j, i)
            if s is not None: own[n["name"][5:]] = s
    mid = sorted(own.values())[len(own) // 2] if own else None; k = 0
    for p, d in V.items():
        s = own.get(p, mid)
        for i in d.values() if s is not None else ():
            for n in under(j, i):
                if "rykers_shade" not in n.get("extras", {}): n.setdefault("extras", {})["rykers_shade"] = round(s, 3); k += 1
    return k


def fix(path):
    with open(path, "rb") as f:
        n, = struct.unpack_from("<I", f.read(20), 12); j = json.loads(f.read(n)); k = hidden(j)
        if not k: return 0
        js = json.dumps(j, separators=(",", ":")).encode(); js += b" " * (-len(js) % 4); left = os.path.getsize(path) - 20 - n
        with open(path + ".tmp", "wb") as o:
            o.write(struct.pack("<4sIIII", b"glTF", 2, 20 + len(js) + left, len(js), 0x4E4F534A) + js)
            while b := f.read(1 << 24): o.write(b)
    os.replace(path + ".tmp", path); return k


if __name__ == "__main__":
    for p in sys.argv[1:]: print(os.path.basename(p), fix(p))
