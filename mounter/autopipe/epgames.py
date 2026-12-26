"""autopipe (automount's copy of hl2ep): which game folders a map is read from, by its key (read only).
A key is the output root under the mounter's mount\\out:
  ep1, ep2                     the episode maps made by hand (hl2ep); automount only adopts them
  auto/<src>/<tag>             a map automount converted: src = hl2 | lc | ep1 | ep2 | ws<Workshop id>; tag = 10 hex of the BSP's sha256,
                               so a changed map gets new files and nothing is overwritten
Search order as the game's gameinfo.txt: the map's PAK lump (in the converter), then the game folder(s) below.
A Workshop map: the item's workshop_dir.vpk first, then hl2, episodic, ep2 (as hl2ws did).
Garry's Mod (automount): src = gm (a loose map in a garrysmod\\maps folder) | gw<Workshop id> (a GMod Workshop addon, its GMA
unpacked into OUT\\cache\\gma\\<id>). Search: the addon's own files (gw), then the GMod folders (garrysmod, garrysmod\\download),
then hl2, episodic, ep2 (GMod mounts HL2 so). Nothing of GMod is packed or shipped: local mount only.
Environment (set by automount.py): AUTOPIPE_HL2 = the Half-Life 2 folder, AUTOPIPE_WS220 = Steam's workshop\\content\\220 folder,
AUTOPIPE_GMOD = the GMod content folders (os.pathsep between), AUTOPIPE_GMA = the unpacked-addon cache.
Black Mesa (automount): src = bms (Black Mesa's own maps, in bms\\bms_maps_dir.vpk) | rte (Route To Evacuation, the mod in
Black Mesa\\rte) | bw<Workshop id> (a Black Mesa Workshop item, app 362890: its VPKs, single-file VPKs too, or loose files).
Search as Black Mesa's gameinfo.txt: bms (its VPKs), then Black Mesa's own hl2 folder, then Half-Life 2's hl2.
rte: rte, bms, hl2. bw: the item (its root and any mod folder in it that has a gameinfo.txt or maps), then bms, hl2.
AUTOPIPE_BMS = the Black Mesa folder, AUTOPIPE_WS362890 = Steam's workshop\\content\\362890 folder. Nothing is packed or shipped."""
import os
HL2 = os.environ.get("AUTOPIPE_HL2") or r"C:\Program Files (x86)\Steam\steamapps\common\Half-Life 2"
WS220 = os.environ.get("AUTOPIPE_WS220") or r"C:\Program Files (x86)\Steam\steamapps\workshop\content\220"
SRC = {"hl2": ["hl2"], "lc": ["lostcoast", "hl2"], "ep1": ["episodic", "hl2"], "ep2": ["ep2", "episodic", "hl2"]}
FOLDER = {"hl2": "hl2", "lc": "lostcoast", "ep1": "episodic", "ep2": "ep2"}
TITLE = {"ep1": "Episode One", "ep2": "Episode Two", "lc": "Lost Coast", "ws": "Workshop", "hl2": "Half-Life 2"}
GAMES = SRC   # hl2ep's name for it
GMOD = [d for d in (os.environ.get("AUTOPIPE_GMOD") or "").split(os.pathsep) if d]
BMS = os.environ.get("AUTOPIPE_BMS") or r"C:\Program Files (x86)\Steam\steamapps\common\Black Mesa"
WS362890 = os.environ.get("AUTOPIPE_WS362890") or r"C:\Program Files (x86)\Steam\steamapps\workshop\content\362890"
GMA = os.environ.get("AUTOPIPE_GMA") or os.path.join((os.environ.get("RYKERS_MAPS_OUT") or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "mount", "out")), "cache", "gma")


def gmod_item(key):
    s = src_of(key)
    return s[2:] if s.startswith("gw") and s[2:].isdigit() else None


def bm_item(key):
    s = src_of(key)
    return s[2:] if s.startswith("bw") and s[2:].isdigit() else None


def bms_dirs():   # Black Mesa's search order: bms (loose, then its VPKs), its own hl2 folder, then Half-Life 2's hl2
    return [d for d in (os.path.join(BMS, "bms"), os.path.join(BMS, "hl2"), os.path.join(HL2, "hl2")) if os.path.isdir(d)]


def bw_item_dirs(item):
    """A Black Mesa Workshop item's own content folders: the item folder, then every folder in it (one or two levels down) that is a
    mod folder (has gameinfo.txt or a maps folder), e.g. <id>\\damocles, <id>\\rte."""
    root = os.path.join(WS362890, item)
    out = [root]
    if os.path.isdir(root):
        try:
            entries = sorted(os.listdir(root))
        except OSError:
            return out
        for a in entries:
            pa = os.path.join(root, a)
            if not os.path.isdir(pa) or a.lower() in ("maps", "materials", "models", "sound", "scripts", "resource", "particles"):
                continue
            try:
                subs = sorted(os.listdir(pa))
            except OSError:
                subs = []
            for p in [pa] + [os.path.join(pa, b) for b in subs if os.path.isdir(os.path.join(pa, b))]:
                mp = os.path.join(p, "maps")
                try:
                    names = os.listdir(mp) if os.path.isdir(mp) else []
                except OSError:
                    names = []
                if os.path.isfile(os.path.join(p, "gameinfo.txt")) or any(f.lower().endswith(".bsp") for f in names):
                    out.append(p)
    return out


def is_bm(key):
    s = src_of(key)
    return s in ("bms", "rte") or bool(bm_item(key))


def hl2_dirs():
    return [os.path.join(HL2, x) for x in ("hl2", "episodic", "ep2") if os.path.isdir(os.path.join(HL2, x))]


def src_of(key):
    p = key.replace("\\", "/").split("/")
    if p[0] == "auto" and len(p) == 3:
        return p[1]
    if len(p) == 1 and p[0] in SRC:
        return p[0]
    raise ValueError("not an autopipe key: %r" % key)


def valid(key):
    try:
        s = src_of(key)
    except ValueError:
        return False
    return s in SRC or s in ("gm", "bms", "rte") or (s[:2] in ("ws", "gw", "bw") and s[2:].isdigit())


def workshop_item(key):
    s = src_of(key)
    return s[2:] if s.startswith("ws") else None


def ws_dir(item):
    return os.path.join(WS220, item)


def game_dirs(key):
    s = src_of(key)
    if s == "bms":
        return bms_dirs()
    if s == "rte":
        return [os.path.join(BMS, "rte")] + bms_dirs()
    if bm_item(key):   # automount sets AUTOPIPE_BMWS_<id> to a folder with the map's BSP copied out of a single-file VPK (other tools
        x = os.environ.get("AUTOPIPE_BMWS_" + bm_item(key))   # read only *_dir.vpk), searched first
        return ([x] if x else []) + bw_item_dirs(bm_item(key)) + bms_dirs()
    if s == "gm":
        return GMOD + hl2_dirs()
    if gmod_item(key):
        it = gmod_item(key)   # automount sets AUTOPIPE_GMA_<id> to the unpacked copy it made for this run
        return [os.environ.get("AUTOPIPE_GMA_" + it) or os.path.join(GMA, it)] + GMOD + hl2_dirs()
    item = workshop_item(key)
    if item:
        return [ws_dir(item)] + [os.path.join(HL2, x) for x in ("hl2", "episodic", "ep2") if os.path.isdir(os.path.join(HL2, x))]
    return [os.path.join(HL2, x) for x in SRC[src_of(key)]]


def search_names(key):
    if is_bm(key):
        b = ["bms", "Black Mesa hl2", "hl2"]
        return (["rte"] + b) if src_of(key) == "rte" else (["Black Mesa workshop " + bm_item(key)] + b) if bm_item(key) else b
    if src_of(key) == "gm" or gmod_item(key):
        return (["gmod workshop " + gmod_item(key)] if gmod_item(key) else []) + ["garrysmod", "garrysmod/download", "hl2", "episodic", "ep2"]
    item = workshop_item(key)
    return ["workshop " + item, "hl2", "episodic", "ep2"] if item else SRC[src_of(key)]


def bsp_path(key, name):
    """A game map's .bsp file; a Workshop map has none (it is read from inside the item's VPK): None."""
    if workshop_item(key) or is_bm(key):   # Black Mesa: read from inside a VPK, or found by name (bsp_arg)
        return None
    if src_of(key) == "gm" or gmod_item(key):
        for d in game_dirs(key)[:len(GMOD) + 1]:
            p = os.path.join(d, "maps", name + ".bsp")
            if os.path.isfile(p):
                return p
        return None
    return os.path.join(HL2, FOLDER[src_of(key)], "maps", name + ".bsp")


def bsp_arg(key, name):
    """What finish_ws.py takes: a .bsp file, or "<Workshop folder>::<map>"."""
    item = workshop_item(key)
    if is_bm(key):   # "<dir>;<dir>...::<map>": finish_ws.py finds the map in those folders (loose, then their VPKs)
        return "%s::%s" % (os.pathsep.join(game_dirs(key)), name)
    return "%s::%s" % (ws_dir(item), name) if item else bsp_path(key, name)
