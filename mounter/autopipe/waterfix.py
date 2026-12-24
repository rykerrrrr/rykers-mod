"""The water of Black Mesa's Xen in a map that is finished already: lakes, falls and foam that were pale glass (looksmount/waters.py) into a new file; the rest stays byte for byte.
  python -I -B waterfix.py <key> <map> <finished.glb> <new.glb>      e.g. auto/bms/8df29ca1cc bm_c4a1a1 ..._full_v4.glb ..._full_v4w.glb; its .lights.txt goes with it. Exit code 3: nothing to do, no file"""
import json, os, shutil, sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path: sys.path.insert(2, HERE)
import epgames
from bspmount_ws.bsp import BSP
from bspmount_ws.fs import FileSystem, find_map
from hl2mount import gltf
from looksmount import mats, matx, waters
from looksmount.enrich import Vmts, load


def fix(j, b, fs, deep, maxtex=1024):
    """-> {what: how many materials}; a map without the look gets only its water models done. j and b (a gltf.Builder over the file's bytes) change."""
    V, T, I, st = Vmts(fs), matx.Textures(fs, lambda s: None, maxtex), matx.Images(b), {}; count = lambda k: st.__setitem__(k, st.get(k, 0) + 1)
    image = lambda m: (lambda t: os.path.splitext(j["images"][j["textures"][t["index"]]["source"]].get("name", ""))[0] if t else "")(m.get("pbrMetallicRoughness", {}).get("baseColorTexture"))
    for m in j.get("materials", []):
        n, x = m.get("name", ""), m.get("extras", {}); path = None if n.endswith(" [blend texture 2]") or "rykers_water" in x else V.path(n, image(m)); mat = matx.load(fs, path) if path else None
        if mat is None: continue
        keys = {**mats.nested(fs, path), **mat.keys}; how = waters.what(path, mat.shader, keys) if "rykers_render" not in x and (x.get("rykers_look") or {}).get("kind") != "decal" else None; p = m.get("pbrMetallicRoughness", {})
        if how: waters.dress(m, how, keys, T, I); count(how); (m.get("extensions") == {}) and m.pop("extensions")
        elif waters.not_added(m, keys): count("not added light")
        elif (x.get("rykers_look") or {}).get("kind") == "water":
            c = waters.deep_colour(keys, mats.water_colour(keys), deep.get(n.lower()) if mat.shader == "water" and "xen" in n.lower() else None) + [1.0]
            if c != p.get("baseColorFactor"): p["baseColorFactor"] = c; count("colour")
    if st: waters.weights(j, b)
    return st


def main(a):
    key, name, src, dst = a
    if os.path.exists(dst): sys.exit("the result must be a new file")
    dirs = epgames.game_dirs(key); data, _ = find_map(name, dirs)
    if data is None: sys.exit("map not found")
    bsp = BSP(data, name).load(); fs = FileSystem(lambda s: None); fs.add_zip(bsp.pak(), "pak")
    for d in dirs: fs.add_game(d)
    j, raw = load(src); b = gltf.Builder(); b.j, b.bin = j, bytearray(raw); st = fix(j, b, fs, waters.depths(bsp))
    if not st: print("{}"); return 3
    b.write(dst + ".tmp"); os.replace(dst + ".tmp", dst); l = src[:-4] + ".lights.txt"
    if os.path.isfile(l): shutil.copyfile(l, dst[:-4] + ".lights.txt")
    print(json.dumps(st)); return 0


if __name__ == "__main__": sys.exit(main(sys.argv[1:]))
