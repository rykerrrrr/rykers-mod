"""gamelist: the games we support, all of them, in the order they stand down the side of the tabs Maps and Props. This is the one
list: the mounter says from it how each game stands on this PC, and the menu has the same table built in (sandbox\\gamelist.h) for the case that
no catalogue is there. tests\\test_gamelist.py compares the two. Only games whose maps really were made in our tests are in it.
The Steam numbers, the folders and what is part of what were read from Steam's own files (appcache\\appinfo, appmanifest_*.acf): Lost
Coast, Episode One and Episode Two are of the type "Tool" there, without a store page of their own, and their files belong to Half-Life 2.

Written into catalog.txt (mapman.py) and mounted\\games.txt (mapprops.py), one line a game; older readers skip lines they don't know:
  support <key>|<state>|<why or ->|<the game's id for props, or ->|<name>
  of <chapter key>|<key>                 (catalog.txt only) whose maps a chapter holds
state: ready (some of it is made) / found (it is here, nothing is made yet) / unfinished (it is here, but why) / missing (not installed)
why:   loading  Steam isn't done with it         nomaps  installed, and nothing in it       empty  no Workshop maps yet
       off      switched off in mounter.txt      part    its parent is here, it isn't       branch the same, and the parent is set to another version"""
import collections, os, re

Known = collections.namedtuple("Known", "key name app parent engine early folder mod props chapters")
# folder: in steamapps\common; mod: the game's own folder in there; props: mapprops.py's id for it; chapters: the keys of its chapters in maps.txt
KNOWN = (
    Known("hl2", "Half-Life 2", 220, "", "source", 0, "Half-Life 2", "hl2", "hl2", "# hl2"),   # #: a chapter whose key begins with a digit
    Known("lc", "Lost Coast", 340, "hl2", "source", 0, "Half-Life 2", "lostcoast", "lostcoast", "lc"),
    Known("ep1", "Episode One", 380, "hl2", "source", 0, "Half-Life 2", "episodic", "episodic", "ep1"),
    Known("ep2", "Episode Two", 420, "hl2", "source", 0, "Half-Life 2", "ep2", "ep2", "ep2"),
    Known("gmod", "Garry's Mod", 4000, "", "source", 0, "GarrysMod", "garrysmod", "garrysmod", "gm"),
    Known("bms", "Black Mesa", 362890, "", "source", 0, "Black Mesa", "bms", "bms", "bm rte"),
    Known("hl", "Half-Life", 70, "", "gold", 1, "Half-Life", "valve", "", "gsvalvec438"),
    Known("opfor", "Opposing Force", 50, "", "gold", 1, "Half-Life", "gearbox", "", "gsgearboxc5bf"),
    Known("bshift", "Blue Shift", 130, "", "gold", 1, "Half-Life", "bshift", "", "gsbshiftdabc"),
    Known("sven", "Sven Co-op", 225840, "", "gold", 1, "Sven Co-op", "svencoop", "", "gssvencoope9db"),
    Known("workshop", "Workshop Maps", 0, "", "workshop", 0, "", "", "", "ws gw bw"),   # of Half-Life 2, Garry's Mod and Black Mesa
)
BY_KEY = {g.key: g for g in KNOWN}
STATES = ("ready", "found", "unfinished", "missing")
WHY = ("loading", "nomaps", "empty", "off", "part", "branch")
WORKSHOP_OF = ("hl2", "gmod", "bms")


def of_chapter(key, src="", folder=""):
    """Whose a chapter is -> a key of KNOWN, or "" (another game). src: where one of its maps comes from (automount's kind); folder: a GoldSource
    game's own folder, for one that stands twice on this PC and so has another chapter key."""
    if src in ("ws", "gw", "bw"):
        return "workshop"
    if folder:
        a, b = os.path.split(os.path.normpath(folder))
        for g in KNOWN:
            if g.engine == "gold" and b.lower() == g.mod and os.path.basename(a).lower() == g.folder.lower():
                return g.key
    k = key[:-1] if key.startswith("gs") and key.endswith("x") else key   # "gs...x": the same game's other maps
    for g in KNOWN:
        if k in g.chapters.split() or (key[:1].isdigit() and "#" in g.chapters.split()):
            return g.key
    return ""


def manifests(libs):
    """{Steam id: {"flags", "branch"}} of what Steam says is installed, or being installed."""
    out = {}
    for L in libs:
        for g in KNOWN:
            p = os.path.join(L, "steamapps", "appmanifest_%d.acf" % g.app)
            if not g.app or out.get(g.app, {"flags": 0})["flags"] & 4 or not os.path.isfile(p):   # in two libraries: the one that is whole
                continue
            try:
                t = open(p, encoding="utf-8", errors="replace").read(1 << 20)
            except OSError:
                continue
            f, b = re.search(r'"StateFlags"\s+"(\d+)"', t), re.search(r'"BetaKey"\s+"([^"]*)"', t)
            m = {"flags": int(f.group(1)) if f else 4, "branch": b.group(1) if b else ""}
            if g.app not in out or m["flags"] & 4:
                out[g.app] = m
    return out


def look(libs, made=(), can=(), off=()):
    """-> {key: (state, why)}. made: games with something made; can: games with something that could be made; off: engines that are switched off."""
    acf = manifests(libs)
    here = {g.key for g in KNOWN if g.mod and any(os.path.isdir(os.path.join(L, "steamapps", "common", g.folder, g.mod)) for L in libs)}

    def on_pc(g):
        return g.key in made or g.key in can or g.app in acf

    def one(g):
        if g.key in made:
            return "ready", ""
        if g.key in can:
            return "found", ""
        if g.key == "workshop":
            return ("unfinished", "empty") if any(on_pc(BY_KEY[k]) for k in WORKSHOP_OF) else ("missing", "")
        up = BY_KEY.get(g.parent)
        if up and up.app not in acf:   # not on_pc(): the demo (219) and Half-Life: Source (280) use the folder "Half-Life 2" too, without its parts
            return "missing", ""
        m = acf.get(up.app if up else g.app)
        if m and not m["flags"] & 4:   # 4: fully installed. An update that waits keeps the 4
            return "unfinished", "loading"
        if g.engine in off and (g.app in acf or g.key in here):
            return "unfinished", "off"
        if up and g.key not in here:
            return "missing", "branch" if m and m["branch"] not in ("", "public") else "part"
        return ("unfinished", "nomaps") if up or m else ("missing", "")   # a folder without Steam's word for it is what an uninstall left
    return {g.key: one(g) for g in KNOWN}


def lines(states, props=None):
    """The lines for catalog.txt or games.txt. props: {key: the id a game has in the list of props}."""
    return ["support %s|%s|%s|%s|%s" % (g.key, states[g.key][0], states[g.key][1] or "-", (props or {}).get(g.key) or "-", g.name) for g in KNOWN]
