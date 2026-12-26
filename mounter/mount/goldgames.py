"""goldgames: GoldSource games for the map mounter. Finds every game or mod by itself (a folder with liblist.gam and
BSP version 30 maps), lists its maps in the order they are played, leaves the same map file out when another game has it, and has one map
made when automount asks. Everything goes by file format, liblist.gam and entity class: no game's name is in here. Game files are only read.
Used by automount.py (scan, convert, insert) and mapman.py (the catalogue). See GOLDMOUNT.md."""
import hashlib, json, os, re, struct, sys, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
AG = os.path.dirname(HERE)
BASE = "valve"                       # the engine's own base folder (what it loads when no -game is given), not a certain game
BESIDE = ("_addon", "", "_downloads", "_hd")   # a mod's folders in the order the engine looks in them, as goldbsp.Game.dirs
LUMPS, BSP30 = 15, 30
OTHER = ": Other Maps"
LOBBY = 6                            # a map nobody leads to, with ways to this many others, is a place to choose from, not a part of a story
INDEX_VERSION = 1
MB = 2048                            # memory for the converter, twice that for a second try
NO_ROOM = re.compile(r"no space left|errno 28|winerror 112|not enough space on the disk", re.I)


def slug(s):                         # as goldbsp.slug: GOLD-FORMAT.md names a game by it
    return re.sub(r"[^a-z0-9]+", "_", s.lower()).strip("_")


def text(s, most=60):
    s = s.replace("\x92", "'").replace("\x91", "'")
    return re.sub(r" +", " ", "".join(c if 32 <= ord(c) < 127 and c != "|" else " " for c in s)).strip()[:most].strip()


def same(p):
    return os.path.normcase(os.path.realpath(p))


# ---------------------------------------------------------------- settings: Rykers\mounter.txt (the game reads on/python/script/status from it)
def settings(path=None):
    """folder=<a game that isn't on Steam> (any number), gold=0 (off), gold_all=<game key> (make all of it in the background, any number),
    gold_gb=<most GB for that>."""
    p = path or os.environ.get("RYKERS_MOUNTER_TXT") or os.path.join(os.path.dirname(AG), "mounter.txt")
    out = {"on": True, "folders": [], "all": [], "gb": 0.0, "path": p}
    if not os.path.isfile(p):
        return out
    raw = open(p, "rb").read(1 << 16)
    for l in raw.decode("utf-8-sig", "replace").splitlines():
        k, eq, v = l.partition("=")
        k, v = k.strip().lower(), v.strip().strip('"')
        if not eq or not v or k.startswith("#"):
            continue
        if k == "folder":
            out["folders"].append(v)
        elif k == "gold":
            out["on"] = v != "0"
        elif k == "gold_all":
            out["all"].append(slug(v))
        elif k == "gold_gb":
            try:
                out["gb"] = max(0.0, float(v))
            except ValueError:
                pass
    return out


# ---------------------------------------------------------------- finding the games
def liblist(path):
    out = {}
    with open(path, "rb") as f:
        for l in f.read(1 << 16).decode("latin-1").splitlines():
            m = re.match(r'\s*"?([A-Za-z_]\w*)"?\s+(?:"([^"]*)"|(\S+))', l)
            if m:
                out.setdefault(m.group(1).lower(), m.group(2) if m.group(2) is not None else m.group(3))
    return out


def subdirs(d):
    try:
        with os.scandir(d) as it:
            return sorted((x.path for x in it if x.is_dir()), key=str.lower)
    except OSError:
        return []


def bsps(d):
    """{map name: (path, size, mtime)} of a folder's maps."""
    out = {}
    try:
        with os.scandir(os.path.join(d, "maps")) as it:
            for x in sorted(it, key=lambda x: x.name.lower()):
                if x.name.lower().endswith(".bsp") and x.is_file():
                    st = x.stat(); out.setdefault(x.name[:-4].lower(), (x.path, st.st_size, int(st.st_mtime)))
    except OSError:
        pass
    return out


def app_ids(lib):
    """{install folder: the lowest Steam app number in it}. Numbers only grow, so a lower one is the older, original game."""
    out, d = {}, os.path.join(lib, "steamapps")
    try:
        names = os.listdir(d)
    except OSError:
        return out
    for f in names:
        m = re.fullmatch(r"appmanifest_(\d+)\.acf", f)
        if m:
            try:
                k = re.search(r'"installdir"\s+"([^"]+)"', open(os.path.join(d, f), encoding="utf-8", errors="replace").read())
            except OSError:
                continue
            if k:
                n = k.group(1).lower(); out[n] = min(out.get(n, 1 << 60), int(m.group(1)))
    return out


class Game:
    def __init__(self, d, age, steam=True):
        self.dir, self.root, self.me = os.path.abspath(d), os.path.dirname(os.path.abspath(d)), os.path.basename(os.path.abspath(d))
        self.age, self.steam = age, steam
        p = os.path.join(self.dir, "liblist.gam")
        self.lib = liblist(p) if os.path.isfile(p) else {}
        self.key = slug(os.path.basename(self.root)) + "_" + slug(self.me)
        # the id's first half: letters and digits, 24 at most, the same wherever the library is moved to
        self.src = "gs" + slug(self.me).replace("_", "")[:12] + hashlib.sha1(self.key.encode()).hexdigest()[:4]
        self.title = text(self.lib.get("game", ""), 46) or text(self.me, 46) or self.key[:46]
        self.is_base = self.me.lower() == BASE
        self.start, self.train = (re.sub(r"\.bsp$", "", self.lib.get(k, "").lower().strip()) for k in ("startmap", "trainmap"))
        self.own, self.dirs = {}, []
        self.main, self.other = [], []

    def beside(self, name):          # the folders of a mod, in the engine's order; names as the disk has them
        out = []
        for x in BESIDE:
            p = os.path.join(self.root, name + x)
            if os.path.isdir(p):
                out.append(p)
        return out

    def look(self):
        self.dirs = self.beside(self.me)
        for d in self.dirs:
            for n, v in bsps(d).items():
                self.own.setdefault(n, v)
        for k in ("fallback_dir", "gamedir", "basedir"):
            v = os.path.basename((self.lib.get(k) or "").replace("\\", "/").rstrip("/"))
            if v and v not in (".", ".."):
                self.dirs += self.beside(v)
        self.dirs += self.beside(BASE)
        self.dirs = list({same(d): d for d in reversed(self.dirs)}.values())[::-1]
        return self


def mods_in(d):                      # the mods of one install folder
    return [x for x in subdirs(d) if os.path.isfile(os.path.join(x, "liblist.gam"))]


def games(libs, folders=(), say=lambda s: None):
    """Every game with maps, the original first: Steam's by app number, then the folder lines; in an install folder its base game first."""
    got, seen = [], set()

    def add(d, age, steam):
        if same(d) in seen:
            return
        seen.add(same(d))
        try:
            g = Game(d, age, steam).look()
        except OSError as e:
            say("GoldSource: %s can't be read (%r): left out" % (d, e)); return
        if g.own:
            got.append(g)
    for lib in libs:
        ids = app_ids(lib)
        for inst in subdirs(os.path.join(lib, "steamapps", "common")):
            for m in mods_in(inst):
                add(m, ids.get(os.path.basename(inst).lower(), 1 << 40), True)
    for i, f in enumerate(folders):
        f = os.path.abspath(os.path.expandvars(f))
        if not os.path.isdir(f):
            say("GoldSource: the folder line %s: no such folder" % f); continue
        found = [f] if os.path.isfile(os.path.join(f, "liblist.gam")) else mods_in(f) or [m for x in subdirs(f)[:500] for m in mods_in(x)]
        if not found and bsps(f):    # a mod without liblist.gam: its folder's name is its title
            found = [f]
        if not found:
            say("GoldSource: the folder line %s: no liblist.gam and no maps folder in it" % f)
        for m in found:
            add(m, (1 << 41) + i, False)
    got.sort(key=lambda g: (g.age, not g.is_base, g.key))
    keys, titles = set(), set()
    for g in got:                    # two installs with the same folder names, or two games with one title: told apart by their place
        if g.key in keys:
            h = hashlib.sha1(same(g.dir).encode()).hexdigest()[:4]
            g.key += "_" + h; g.src = g.src[:-4] + h
        if g.title in titles:
            g.title = "%s (%s)" % (g.title[:28], text(os.path.basename(g.root), 16))
        keys.add(g.key); titles.add(g.title)
    return got


# ---------------------------------------------------------------- one map file
_PAIR = re.compile(r'"([^"]*)"\s*"([^"]*)"')
WANT = ("trigger_changelevel", "trigger_endsection")


def peek(path):
    """What the list needs of a map: its links, its title, whether the game ends there; or {"bad": why}. Reads the header and the entity text."""
    size = os.path.getsize(path)
    if not size:
        return {"bad": "it is empty"}
    with open(path, "rb") as f:
        head = f.read(4 + 8 * LUMPS)
        if head[:4] == b"VBSP":
            return {"other": "a Source map"}
        if len(head) >= 4 and struct.unpack_from("<i", head)[0] != BSP30:
            return {"other": "BSP version %d" % struct.unpack_from("<i", head)[0]}
        if len(head) < 4 + 8 * LUMPS:
            return {"bad": "it is cut off"}
        L = [struct.unpack_from("<ii", head, 4 + 8 * i) for i in range(LUMPS)]
        if any(o < 0 or n < 0 or o + n > size for o, n in L):
            return {"bad": "it is cut off"}
        raw = b""
        for o, n in L[:2]:           # the entity text and the planes stand the other way round in some games: told by what is in there
            f.seek(o); b = f.read(min(n, 1 << 24))
            if b.lstrip()[:1] == b"{" and b"classname" in b:
                raw = b; break
    if not raw or not L[3][1] or not L[7][1] or not L[14][1]:
        return {"bad": "it has no entities or no shape"}
    s = raw.split(b"\0")[0].decode("latin-1")
    links, end, world, starts = [], False, {}, 0
    for i, blk in enumerate(s.split("}")):
        if i and "trigger_" not in blk and "info_player" not in blk:
            continue
        e = {}
        for k, v in _PAIR.findall(blk):
            e.setdefault(k.lower(), v)
        c = e.get("classname", "").lower()
        if not i:
            world = e
        starts += c.startswith("info_player")
        end |= c == "trigger_endsection"
        if c == "trigger_changelevel" and e.get("map"):
            t = [e["map"].lower().strip(), e.get("landmark", "")]
            if t not in links:
                links.append(t)
    return {"links": links, "end": end, "title": text(world.get("message", "")), "chapter": text(world.get("chaptertitle", "")),
            "wads": sorted({re.split(r"[\\/]", w.strip())[-1].lower() for w in world.get("wad", "").split(";") if w.strip()}), "start": bool(starts)}


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 22), b""):
            h.update(b)
    return h.hexdigest()


# ---------------------------------------------------------------- the order they are played in
def walk(links, start, seen, ends):
    """The maps from one map on, the way a player goes: along the links. At a fork: a map that leads to another of the choices, but not back,
    first; then the short way (a side area is left by the door it was entered by), the way to the end of the game last; of two ways into the
    same area the one further from where it goes on. -> names, `seen` grows."""
    def reach(n):                    # -> ({all it leads to}, how many maps away the furthest is)
        got, edge, far = {n}, [n], 0
        while edge:
            edge = list(dict.fromkeys(x for m in edge for x in links[m] if x in links and x not in got and x not in seen))
            got.update(edge); far += bool(edge)
        return got, far
    seen.add(start); out, stack = [start], [start]
    while stack:
        c = {x for x in links[stack[-1]] if x in links and x not in seen}
        if not c:
            stack.pop(); continue
        if len(c) > 1:
            r = {x: reach(x) for x in c}
            c = [y for y in c if not any(y in r[x][0] and x not in r[y][0] for x in c)]
            n = min(c, key=lambda x: (any(e in ends for e in r[x][0]), len(r[x][0]), -r[x][1], x))
        else:
            n = c.pop()
        seen.add(n); out.append(n); stack.append(n)
    return out


def order(links, ends, start, train):
    """-> (the maps from the start map on, the others): the others as chains first (the training first), then the single ones by name."""
    seen = set()
    main = walk(links, start, seen, ends) if start in links else []
    rest, other = [n for n in sorted(links) if n not in seen], []
    if train in links and train not in seen:
        other += walk(links, train, seen, ends)
    into = {x for n in rest if n not in seen for x in links[n] if x != n}
    lobby = [n for n in rest if n not in seen and n not in into and len({x for x in links[n] if x in links}) >= LOBBY]
    links = dict(links, **{n: [] for n in lobby}); other += lobby; seen.update(lobby)   # a room with doors to many maps: before them, and no way between them
    left = [n for n in rest if n not in seen]
    near = {n: set() for n in left}
    for n in left:
        for x in links[n]:
            if x in near and x != n:
                near[n].add(x); near[x].add(n)
    into = {x for n in left for x in links[n] if x != n}
    groups, done = [], set()
    for n in left:
        if n in done:
            continue
        g, todo = {n}, [n]
        while todo:
            for x in near[todo.pop()]:
                if x not in g:
                    g.add(x); todo.append(x)
        done |= g; groups.append(sorted(g))
    for g in sorted(groups, key=lambda g: (len(g) == 1, g[0])):
        while any(n not in seen for n in g):
            todo = [n for n in g if n not in seen]
            other += walk(links, next((n for n in todo if n not in into), todo[0]), seen, ends)
    return main, other


# ---------------------------------------------------------------- the scan
def scan(S, libs, folders, found, listed_ids=()):
    """Adds every map to automount's `found`. -> Result. Only new or changed files are opened (S.man["gold_index"] knows the others)."""
    t0 = time.time()
    G = games(libs, folders, S.log)
    old = S.man.get("gold_index") or {}
    if old.get("version") != INDEX_VERSION:
        old = {"version": INDEX_VERSION, "files": {}, "games": {}}
    was, idx, looked = old["files"], {}, 0

    def info(v):
        nonlocal looked
        p, size, mtime = v; st = "%d/%d" % (size, mtime)
        if p in idx:
            return idx[p]
        e = was.get(p)
        if not e or e.get("stamp") != st:
            looked += 1
            if looked % 50 == 0:
                S.status("scan", "Looking in your games (%d maps)..." % looked)
            try:
                e = peek(p)
            except OSError as x:
                e = {"bad": "it can't be read (%s)" % (x.strerror or "error")}
            e["stamp"] = st
        idx[p] = e
        return e
    R = Result(); keep = []
    for g in G:
        g.maps = {n: v for n, v in g.own.items() if "other" not in info(v)}
        if g.maps:
            keep.append(g)
    G = R.games = keep
    bases = [g for g in G if g.is_base]
    for g in G:                      # the order: with the maps it falls back on, for a mod that has only some maps of its game
        near = dict(g.maps)
        back = [bsps(d) for d in g.dirs]
        if g.start and g.start not in near and not any(g.start in b for b in back):
            back += [b.maps for b in bases if b is not g]
        for b in back:
            for n, v in b.items():
                if "other" not in info(v):
                    near.setdefault(n, v)
        ok = {n: e for n, v in near.items() for e in [info(v)] if "bad" not in e}
        links = {n: [x[0] for x in e["links"]] for n, e in ok.items()}
        main, other = order(links, {n for n, e in ok.items() if e["end"]}, g.start, g.train)
        g.near = near
        g.main = [n for n in main if n in g.maps]
        g.other = [n for n in other if n in g.maps] + sorted(n for n in g.maps if "bad" in info(g.maps[n]))
        if not g.main:
            g.main, g.other = g.other, []
    # the same file twice: only files of the same size can be, so only those are read whole
    size = {}
    for g in G:
        for n, v in g.maps.items():
            if "bad" not in info(v):
                size.setdefault(v[1], []).append((g, n, v))
    first = {}
    rank = {id(g): i for i, g in enumerate(G)}
    for many in size.values():
        if len(many) < 2:
            continue
        by = {}
        for g, n, v in many:
            e = info(v)
            if "sha" not in e:
                e["sha"] = sha(v[0]); R.hashed += 1
            by.setdefault(e["sha"], []).append((g, n))
        for c in by.values():        # one that is in maps.txt already stays; else the original game's
            c.sort(key=lambda x: (mid_of(*x) not in listed_ids, rank[id(x[0])], (x[0].main + x[0].other).index(x[1])))
            for g, n in c[1:]:
                first[mid_of(g, n)] = (c[0], g)
    gone = [g for g in G if all(mid_of(g, n) in first for n in g.maps)]   # games with no map of their own: said on the map that is shown
    R.doubles = {m: mid_of(*o) for m, (o, _) in first.items()}
    also = {}
    for m, (o, g) in first.items():
        if g in gone and g is not o[0] and g.title not in also.setdefault(mid_of(*o), []):
            also[mid_of(*o)].append(g.title)
    k = 0
    for gi, g in enumerate(G):
        for part, names in ((0, g.main), (1, g.other)):
            key, title = g.src + ("x" if part else ""), g.title + (OTHER if part else "")
            R.chapters[key] = (len(R.chapters), title)
            for n in names:
                k += 1; mid = mid_of(g, n); e = info(g.maps[n]); p, sz, mt = g.maps[n]
                if mid in R.doubles:
                    continue
                t = e.get("title") or e.get("chapter") or ""
                if t == g.title:
                    t = e.get("chapter") or t
                if mid in also:
                    t = text((t + ", " if t else "") + "also in " + ", ".join(also[mid]))
                found[mid] = {"src": g.src, "name": slug(n), "as": list_name(g, n), "source": p, "size": sz, "mtime": mt, "stamp": e["stamp"],
                              "title": t, "chap_key": key, "game": title, "ord": k, "gold": {"game": g.key, "map": n, "dir": g.dir, "wads": e.get("wads", []), "dirs": g.dirs}}
                if e.get("sha"):
                    found[mid]["known_sha"] = e["sha"]
                if e.get("bad"):
                    found[mid]["bad"] = "the map file is broken: " + e["bad"]
                R.ord[list_name(g, n)] = k; R.info[mid] = e
    for g in G:                      # what a map's own "next map" is called in the list
        for n in sorted({x[0] for m in g.maps if mid_of(g, m) in found for x in info(g.maps[m]).get("links", ())} | set(g.maps)):
            if n not in g.near:
                continue
            o = next((x for x in [g] + G if x.maps.get(n, (0,))[0] == g.near[n][0]), None)
            if o:
                m = mid_of(o, n); m = R.doubles.get(m, m)
                if m in found:
                    R.names.setdefault(g.key, {})[n] = (m, found[m]["as"])
    R.report(S, old.get("games", {}), looked, time.time() - t0)
    S.man["gold_index"] = {"version": INDEX_VERSION, "files": idx, "games": {g.key: {"title": g.title, "maps": len(g.maps)} for g in G}}
    return R


def mid_of(g, n):
    return "%s:%s" % (g.src, slug(n)[:64])


def list_name(g, n):                 # GOLD-FORMAT.md section 6: <game key>_<map>; 64 letters at most
    return list_name_of(g.key, n)


def list_name_of(key, n):
    s = "%s_%s" % (key, slug(n))
    return s if len(s) <= 64 else s[:55] + "_%08x" % (zlib.crc32(s.encode()) & 0xFFFFFFFF)   # as goldbsp.Game.listed


class Result:
    def __init__(self):
        self.games, self.doubles, self.chapters, self.ord, self.info, self.names, self.hashed, self.news = [], {}, {}, {}, {}, {}, 0, ""

    def report(self, S, before, looked, sec):
        S.log("GoldSource: %d games, %d map files, %d the same as another (left out), %d broken; %d files looked in, %d compared, %.1f s" % (
            len(self.games), sum(len(g.maps) for g in self.games), len(self.doubles), sum("bad" in e for e in self.info.values()), looked, self.hashed, sec))
        news = []
        for g in self.games:
            d = [m for m in self.doubles if m.startswith(g.src + ":")]
            S.log("  %s (%s): %d maps, %d from the start map on, %d others, %d are in another game%s" % (g.title, g.key, len(g.maps),
                  sum(mid_of(g, n) not in self.doubles for n in g.main), sum(mid_of(g, n) not in self.doubles for n in g.other), len(d), "" if g.steam else "; a folder line"))
            o = before.get(g.key)
            if before and not o:
                news.append("%s found" % g.title)
            elif o and o["maps"] != len(g.maps):
                news.append("%s has %d maps now (%d before)" % (g.title, len(g.maps), o["maps"]))
        news += ["%s isn't on this PC any more" % o["title"] for k, o in before.items() if k not in {g.key for g in self.games}]
        for x in news:
            S.log("GoldSource: " + x)
        self.news = "; ".join(news)[:120]

    def ids(self, key, found):       # a whole game in the order it is played
        return [m for g in self.games if key in (g.key, g.src) for n in g.main + g.other for m in [mid_of(g, n)] if m in found and not found[m].get("bad")]

    def write_names(self, path, replace):
        """gold_names.txt: for a map's trigger_changelevel. Only names that are not simply <game key>_<map>."""
        out = ["RYKERS GOLD NAMES 1"]
        for key, d in sorted(self.names.items()):
            L = ["name %s|%s|%s" % (n, ln, m) for n, (m, ln) in sorted(d.items()) if ln != "%s_%s" % (key, n) and "|" not in n and n.isascii()]
            if L:
                out += ["game " + key] + L
        body = "\n".join(out) + "\n"
        if os.path.isfile(path) and open(path, encoding="ascii", errors="replace").read() == body:
            return
        with open(path + ".tmp", "w", encoding="ascii", newline="\n") as f:
            f.write(body)
        replace(path + ".tmp", path)

    # ---- maps.txt
    def place(self, heads, key):
        """Where a new chapter goes among the chapter keys that are there: before the first one of a later game; None: at the end."""
        me = self.chapters[key][0]
        return next((i for i, h in enumerate(heads) if h in self.chapters and self.chapters[h][0] > me), None)

    def insert(self, lines, r, ln, line_fn, A):
        """The map's line under its game's chapter, in the order it is played, and its next / prev lines."""
        lines, key = list(lines), r["chap_key"]
        s, _ = A["chapter_range"](lines, key)
        new = [line_fn(key)] + self.neighbours(r, ln)
        if s is None:
            at = [(i, l.split(" ")[1]) for i, l in enumerate(lines) if l.startswith("chapter ")]
            k = self.place([h for _, h in at], key)
            while lines and lines[-1] == "":
                lines.pop()
            i = len(lines) if k is None else at[k][0]
            head = "chapter %s %s" % (key, r["game"])
            lines[i:i] = ([""] if k is None else []) + [head] + new + ([] if k is None else [""])
            return lines
        _, maps = A["parse"](A["join"](lines))
        prev = [n for n, m in maps.items() if m["chap"] == key and self.ord.get(n, 0) < r["ord"]]
        i = A["block_end"](lines, max(maps[n]["i"] for n in prev)) if prev else s + 1
        lines[i:i] = new
        return lines

    def neighbours(self, r, ln):     # the menu's buttons to the map before and after it
        g = next(g for g in self.games if g.src == r["src"])
        L, n, out = g.main, r["gold"]["map"], []
        if n not in L:
            L = g.other
        i, near = L.index(n), {x[0] for x in self.info.get(mid_of(g, n), {}).get("links", ())}
        for kind, j in (("next", i + 1), ("prev", i - 1)):
            if 0 <= j < len(L) and (L is g.main and g.start or L[j] in near):
                m = self.names.get(g.key, {}).get(L[j])
                if m and m[1] != ln:
                    out.append("%s %s|%s|-|-" % (kind, ln, m[1]))   # the landmark's own name isn't needed there: the map's trigger has it
        return out


# ---------------------------------------------------------------- making one map
# The converter's steps: goldmount\\steps.txt, a line for each: <name>|<script, there or beside this file>|<must or may>|<arguments>. {game} its
# key, {dir} its folder, {map} the map as in the game, {bsp} the file, {tools} goldmount, {out} a new empty folder; the first step writes
# {out}\\gold\\{game}\\<map>\\ (GOLD-FORMAT.md), {folder} is that folder, for the steps after it. "may": when it fails or isn't there the map comes
# all the same, without what that step makes. No steps.txt: only the first step.
STEPS = "world|goldone.py|must|{tools} {dir} {game} {map} {bsp} {out}\n"
MINUTES = 30                         # a step that takes longer hangs


def tools():
    """goldmount: by the environment, else beside the other tools (a pack), else one folder up (the work folder)."""
    for d in (os.environ.get("RYKERS_GOLDMOUNT"), os.path.join(AG, "goldmount"), os.path.join(os.path.dirname(AG), "goldmount")):
        if d and os.path.isdir(d):
            return os.path.abspath(d)
    return None


def steps(d):
    p = os.path.join(d, "steps.txt")
    out = []
    for l in (open(p, encoding="utf-8").read() if os.path.isfile(p) else STEPS).splitlines():
        f = l.strip().split("|")
        if len(f) == 4 and not l.startswith("#"):
            f[1] = next((p for p in (os.path.join(d, f[1]), os.path.join(HERE, f[1])) if os.path.isfile(p)), None)
            if not f[1] and f[2] == "must":
                raise RuntimeError("the GoldSource converter isn't here")
            if f[1]:
                out.append(f)
    if not out:
        raise RuntimeError("the GoldSource converter isn't here")
    return out


class _Attempt:
    """One attempt's timer and only that attempt's process: a late callback can't end the next attempt."""
    def __init__(self, mm):
        self.mm, self.late, self._child = mm, threading.Event(), None
        self._timed_out, self._lock = False, threading.Lock()

    @property
    def child(self):
        return self._child

    @child.setter
    def child(self, p):
        with self._lock:
            self._child = p
            late = self._timed_out
        self.mm.child = p
        if late:
            self._kill(p)

    def stop(self):
        with self._lock:
            self._timed_out = True
            self.late.set()
            p = self._child
        self._kill(p)

    @staticmethod
    def _kill(p):
        if p is not None and p.poll() is None:
            try:
                p.kill()
            except OSError:
                pass


def convert(S, rec, sha_now, A):
    """One map -> line_fn(chapter key), as automount.convert. Everything is written in a new folder out\\auto\\<src>\\<sha>; nobody reads it before
    its line is in maps.txt, so a run that is stopped leaves only that folder, and the next run takes it away."""
    import jobrun, shutil
    OUT, src, name, g = A["OUT"], rec["src"], rec["name"], rec["gold"]
    d = tools()
    if not d:
        raise RuntimeError("the GoldSource converter isn't here")
    todo = steps(d)
    base, k = "auto/%s/%s" % (src, sha_now[:10]), 1
    key = base
    while os.path.exists(os.path.join(OUT, *key.split("/"))):
        k += 1; key = "%s_%d" % (base, k)
    root = os.path.join(OUT, *key.split("/"))
    logs = os.path.join(jobrun.work(A["AP"]), "logs", key.replace("/", "_"))
    rec.update(key=key, outputs={"root": key}, steps={}); S.save()   # first noted, then made
    os.makedirs(root); os.makedirs(logs, exist_ok=True)
    need = max(5e8, 40 * (rec.get("size") or 0))
    say = {"game": g["game"], "dir": g["dir"], "map": g["map"], "bsp": rec["source"], "tools": d, "out": root, "folder": ""}
    pct = S.MM.weights([x[0] for x in todo])
    for i, (what, script, must, args) in enumerate(todo):
        S.MM.status(S.status, "adding", S.adding_text(name), new=S.n_new, added=S.n_added, name=name, step=what, id=S.MM.now or "",
                    stepno=i + 1, steps=len(todo), pct=pct[what])
        log = os.path.join(logs, "%s.%s.txt" % (name, what))
        for attempt in (1, 2):
            S.MM.check(); S.MM.priority()
            if A["free_bytes"](OUT) - need < A["MIN_FREE"]:
                raise RuntimeError(A["LOW"])
            if attempt == 2 and not i:   # the first step writes in an empty folder
                shutil.rmtree(root, ignore_errors=True); os.makedirs(root, exist_ok=True)
            att = _Attempt(S.MM); late = att.late
            t = threading.Timer(MINUTES * 60, att.stop); t.daemon = True; t.start()
            try:
                rc, s, peak = jobrun.run([sys.executable, "-I", "-B", script] + [a.format(**say) for a in args.split()], log, MB * attempt, cwd=d, owner=att)
            finally:
                t.cancel()
            S.MM.check()             # taken back while it ran: that is why it ended
            tail = open(log, encoding="utf-8", errors="replace").read()[-4000:].strip()
            rec["steps"][what] = {"rc": rc, "s": s, "peak_mb": peak, "attempt": attempt, "note": tail.split("\n")[-1][:200] if rc else ""}
            S.save()
            if rc == 0 or late.is_set() or "MemoryError" not in tail and "Unable to allocate" not in tail:
                break
        if rc == 0:
            say["folder"] = say["folder"] or made_in(root)
            continue
        if NO_ROOM.search(tail):
            raise RuntimeError(A["LOW"])
        why = "step %s failed: %s (log %s)" % (what, "it took longer than %d minutes" % MINUTES if late.is_set() else rec["steps"][what]["note"] or "exit code %d" % rc, log)
        if must == "must":
            raise RuntimeError(why)
        S.log("%s: %s; the map comes without it" % (name, why))
    return take_in(S, rec, root, key, say["folder"], A)


def made_in(root):                   # the folder of the map that was made: the one with a world.json
    for d, _, files in os.walk(os.path.join(root, "gold")):
        if any(f.endswith(".world.json") for f in files):
            return d
    raise RuntimeError("the converter wrote no world.json")


def ways(path, names, key, replace):
    """A trigger_changelevel names the next map as its own game does; the runtime looks for a name in maps.txt. So it gets that one (also when the
    next map is there under another game, as the same file); what the map said stays in map_was."""
    if not os.path.isfile(path):
        return
    J = json.load(open(path, encoding="utf-8")); n = 0
    for e in J.get("ents", ()):
        kv = e.get("kv") or {}
        if e.get("class") == "trigger_changelevel" and kv.get("map") and "map_was" not in kv:
            to = kv["map"].lower().strip(); kv["map_was"] = kv["map"]; n += 1
            kv["map"] = names[to][1] if to in names else list_name_of(key, to)
    if n:
        with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as f:
            json.dump(J, f, separators=(",", ":"), ensure_ascii=False)
        replace(path + ".tmp", path)


def take_in(S, rec, root, key, made, A):
    """What the converter wrote, checked and moved to out\\auto\\<src>\\<sha>\\<map>. -> line_fn"""
    import shutil
    name = rec["name"]
    wj = next(os.path.join(made, f) for f in os.listdir(made) if f.endswith(".world.json"))
    try:
        W = json.load(open(wj, encoding="utf-8"))
        f = W["line"].split(" ", 1)[1].split("|")
        glb, pic = f[2].split("/")[-1], f[4].split("/")[-1]
        mb = float(f[5])
    except (ValueError, KeyError, IndexError, AttributeError):
        raise RuntimeError("world.json has no line for maps.txt")
    if not W.get("start"):
        raise RuntimeError("no player start in the map: nowhere to put you")
    if len(f) != 11:
        raise RuntimeError("world.json has no line for maps.txt")
    for x in (glb, pic):
        if not os.path.isfile(os.path.join(made, x)):
            raise RuntimeError("the converter wrote no %s" % x)
    if mb >= 700:
        raise RuntimeError("too big for Vodka: %.1f MB on the card (700 at most)" % mb)
    ln, m = rec.get("list_name") or name, os.path.basename(wj)[:-len("world.json")]
    for f_ in os.listdir(made):      # the game looks for <the map's name in maps.txt>.rfloor, .rparts, .ents.json, .lights.txt ... beside the glb
        if f_.startswith(m) and ln + "." != m:
            A["replace"](os.path.join(made, f_), os.path.join(made, ln + "." + f_[len(m):]))
    if glb.startswith(m[:-1] + "_") and ln != m[:-1]:   # and Vodka looks for the lamps by the drawing's own name: <glb without its ending>.lights.txt
        A["replace"](os.path.join(made, glb), os.path.join(made, ln + glb[len(m) - 1:])); glb = ln + glb[len(m) - 1:]
    ways(os.path.join(made, ln + ".ents.json"), (getattr(A.get("GOLD"), "names", None) or {}).get(rec["gold"]["game"], {}), rec["gold"]["game"], A["replace"])
    up = os.path.dirname(made)       # what stands beside the map's folder is shared by the maps of a game (its _sky): it comes along
    A["replace"](made, os.path.join(root, name))
    for x in os.listdir(up):
        A["replace"](os.path.join(up, x), os.path.join(root, x))
    shutil.rmtree(os.path.join(root, "gold"), ignore_errors=True)
    rec["outputs"].update(glb="%s/%s/%s" % (key, name, glb), pic="%s/%s/%s" % (key, name, pic), gpu_mb=mb)
    lost = sorted(t for t, x in (W.get("textures") or {}).items() if isinstance(x, dict) and x.get("from") == "missing")
    rec.pop("missing", None)
    if lost:
        here = {x.lower() for d in rec["gold"].get("dirs", ()) if os.path.isdir(d) for x in os.listdir(d)}
        wads = [w for w in rec["gold"].get("wads", ()) if w not in here]
        rec["missing"] = "%d picture%s missing%s" % (len(lost), " is" if len(lost) == 1 else "s are", ": %s isn't on this PC" % ", ".join(wads[:3]) if wads else "")
        S.log("%s: %s (%s)" % (name, rec["missing"], ", ".join(lost[:12])))
    return lambda chap: "map " + "|".join([ln, chap, rec["outputs"]["glb"], f[3], rec["outputs"]["pic"]] + f[5:])
