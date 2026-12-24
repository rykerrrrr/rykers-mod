import sys
if not __package__: sys.path.append(sys.path.pop(0))   # Python puts this folder first: behind its own modules and numpy with it
"""python -I -B <looks>\\looksmount <converter autopipe folder> <key> <map> <finished.glb> <new.glb> [--effects FILE] [--maxtex N]"""
import json, os, sys
sys.dont_write_bytecode = True
a = sys.argv[1:]; opt = lambda n, d: a[a.index(n) + 1] if n in a else d
sys.path[2:2] = [os.path.dirname(os.path.dirname(os.path.abspath(__file__))), a[0]]
import epgames
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, find_map
from looksmount.enrich import enrich
dirs = epgames.game_dirs(a[1]); data, where = find_map(a[2], dirs)
if data is None: sys.exit("map not found")
bsp = BSP(data, a[2]).load(); fs = FileSystem(lambda s: None); fs.add_zip(bsp.pak(), "pak")
for d in dirs: fs.add_game(d)
print(json.dumps(enrich(bsp, bsp.entities(), fs, a[3], a[4], opt("--effects", None), maxtex=int(opt("--maxtex", "1024")))))
