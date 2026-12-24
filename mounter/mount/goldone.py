"""goldone: one map through goldmount\\goldconv.py for the mounter. goldconv finds a map by its game's key among Steam's games; the mounter already
knows the folder and the file (also of a game that isn't on Steam, and of a map in a _downloads folder), so it says them.
  python -I goldone.py <goldmount folder> <mod folder> <game key> <map> <bsp file> <out folder>"""
import os, sys
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
tools, d, key, name, bsp, out = sys.argv[1:7]
sys.path.insert(2, tools); sys.dont_write_bytecode = True
import goldbsp, goldconv

read = goldbsp.liblist
goldbsp.liblist = lambda p: read(p) if os.path.isfile(p) else {}   # a folder line may be a bare mod
g = goldbsp.Game(d)
g.key, g.maps = key, lambda: {name.lower(): bsp}
goldbsp.game = lambda k, roots=None: g
sys.exit(goldconv.main([key, name, "--out", out, "--spots"]))
