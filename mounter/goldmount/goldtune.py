"""goldtune: the music of a GoldSource map (mp3, ogg). goldsound can't unpack it, autopipe\\mapsounds_dec.py can: sounds\\todo_<game>.json (goldlife) -> wav files.
Only what this map asks for and isn't there yet. On a Windows that can't read mp3 the map comes without that music.
  python -I goldtune.py --step <folder of the made map> <game key>"""
import os, sys, json, subprocess, tempfile
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80


def main(folder, key):
    here = os.path.dirname(os.path.abspath(__file__)); p = os.path.abspath(folder).replace("\\", "/").split("/"); k = max((i for i, x in enumerate(p) if x == "auto"), default=None)
    out = "/".join(p[:k]) if k else os.path.dirname(os.path.dirname(os.path.dirname(folder))); todo = os.path.join(out, "sounds", "todo_%s.json" % key)
    if not os.path.isfile(todo): print("no music to unpack"); return 0
    L = [(a, b) for a, b in json.load(open(todo, encoding="utf-8")) if a and os.path.isfile(a) and not os.path.isfile(b)]
    if not L: os.remove(todo); print("no music to unpack"); return 0
    f, lst = tempfile.mkstemp(suffix=".json", dir=os.path.dirname(todo)); os.write(f, json.dumps(L).encode()); os.close(f)
    try: said = subprocess.run([sys.executable, "-B", "-X", "utf8", "-I", os.path.join(os.path.dirname(here), "autopipe", "mapsounds_dec.py"), lst], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace", timeout=1800, creationflags=0x40 | 0x08000000).stdout.strip()
    except subprocess.TimeoutExpired: said = "it took too long"          # what is done stays, the rest comes with the next map
    finally: os.remove(lst)
    left = [x for x in L if not os.path.isfile(x[1])]
    if not left: os.remove(todo)
    print(said); print("music:", len(L) - len(left), "of", len(L)); return 0


if __name__ == "__main__":
    if sys.argv[1:2] != ["--step"] or len(sys.argv) != 4: print(__doc__); sys.exit(2)
    sys.exit(main(*sys.argv[2:]))
