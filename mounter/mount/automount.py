"""automount: the map mounter, run by itself. Finds Half-Life 2 maps (hl2, lostcoast, episodic, ep2), HL2 Workshop maps
(steamapps\\workshop\\content\\220\\<id>\\workshop_dir.vpk) and Garry's Mod maps (garrysmod\\maps, GMod Workshop addons: GMA / LZMA .bin,
read only; never the same map twice), converts only the new or changed ones through the full map pipeline
(the mounter's autopipe = hl2ep's pipeline for any key: convert, finish, place, build, fix, preview, info, sky, ropes, ropemerge, skymerge,
lights, floor, check), one map at a time, its steps side by side where they can be (autopipe\\order.py), below normal priority for a map somebody picked, idle for the rest, then adds their lines to maps.txt SAFELY (maps.txt.new, checked with the
maps.h port, old one kept as maps.txt.bak-auto, then replaced).
  python -I automount.py [--dry-run] [--idle] [--steam-root DIR] [--maps-txt FILE] [--mesh-root DIR] [--state-dir DIR]
                         [--spots FILE] [--max-maps N] [--retry-failed]
                         [--no-gold] [--folder DIR] [--get-game KEY,KEY [--gold-gb N]]
                         [--list | --get ID,ID | --remove ID,ID | --cancel ID | --all]
It makes only the maps that were picked (the tab Maps, or --get); a plain run writes the catalogue of every mountable map
and goes on with picks that wait. --all is the old way: every new map. See mapman.py.
Rules kept: Steam/HL2 files are only read (opened "rb"); map outputs only under the mounter's mount\\out, always in a new folder
(out\\auto\\<src>\\<sha>); lines already in maps.txt are never changed (hand settings stay). The only lines removed are a
Workshop map's whose item is gone (its files stay). A lock file keeps two runs apart; 10 GB of the disk stay free, with room for the map in work on top (MIN_FREE).
State (in --state-dir, default out\\): automount.json (manifest), automount.log, automount.status (for the Maps tab), automount.lock."""
import sys, os, json, math, time, hashlib, shutil, re, argparse, ctypes, threading, traceback
sys.dont_write_bytecode = True
if sys.stdout: sys.stdout.reconfigure(errors="replace")
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # last: autopipe has its own hl2mount, and that one must win
import mapman, goldgames

HERE = os.path.dirname(os.path.abspath(__file__))
AG = os.path.dirname(HERE)
AP = os.path.join(AG, "autopipe")
OUT = os.environ.get("RYKERS_MAPS_OUT") or os.path.join(HERE, "out")
os.environ.setdefault("RYKERS_MAPS_OUT", OUT)   # children and the work folder follow OUT even without --out


def steam_root():   # Steam's folder as Steam says it (registry), else the usual one
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
            p = winreg.QueryValueEx(k, "SteamPath")[0].replace("/", "\\")
        if os.path.isdir(p):
            return os.path.realpath(p)   # as the disk spells it: Steam says it in small letters, and what was read before is known by its path
    except OSError:
        pass
    return r"C:\Program Files (x86)\Steam"


STEAM = steam_root()
GAME_SRC = [("hl2", "hl2"), ("lc", "lostcoast"), ("ep1", "episodic"), ("ep2", "ep2")]
CHAP_OF = {"ep1": ("ep1", "Episode One"), "ep2": ("ep2", "Episode Two"), "lc": ("lc", "Lost Coast"),
           "gm": ("gm", "Garry's Mod"), "gw": ("gw", "GMod Workshop"),
           "gs": ("gs", "GoldSource"), "bms": ("bm", "Black Mesa"), "rte": ("rte", "Route To Evacuation"), "bw": ("bw", "Black Mesa Workshop")}
BM_KINDS = ("bms", "rte", "bw")   # Black Mesa: its maps, Route To Evacuation, its Workshop (app 362890); AUTOMOUNT.md section 8
BM_VARIANT = re.compile(r"_expensive$")   # bm_c4a1b_expensive: a heavier copy of bm_c4a1b (GUESS), not added
SKIP_WORDS = ("background", "credits", "_demo", "test", "intro", "_camera")   # menu backgrounds, credits, demo/test copies (as hl2maps, hl2ep)
# Workshop / GMod maps: credits, menu backgrounds, test, menu, intro and demo maps are not added either
EXTRA_SKIP = re.compile(r"credits|background|(?<!grea)(?<!fas)(?<!con)(?<!la)test|(^|_)(menu|intro|demo)($|_|\d)")
# which copy of the same map is kept: HL2 > Lost Coast > episodes > HL2 Workshop > GMod > GMod Workshop
RANK = {"hl2": 0, "lc": 1, "ep1": 2, "ep2": 2, "ws": 3, "gm": 4, "gw": 5, "bms": 6, "rte": 7, "bw": 8, "gs": 9}
SUFFIX = {"hl2": "_hl2", "lc": "_lc", "ep1": "_ep1", "ep2": "_ep2", "ws": "_hl2ws", "gm": "_gmod", "gw": "_gmws",
          "bms": "_bms", "rte": "_rte", "bw": "_bmws", "gs": "_gs"}   # a remake's name
GEO_LUMPS = (1, 3, 7, 12, 13, 14, 18, 19)   # planes, vertexes, faces, edges, surfedges, models, brushes, brushsides
MAX_MAPS = 1000   # the Maps tab (maps.h) takes 1000 maps at most


def kind(src):
    if src[:2] == "gs":   # a GoldSource game or mod (goldgames.py): gs<its folder and 4 letters>
        return "gs"
    return src[:2] if src[:2] in ("ws", "gw", "bw") and src[2:].isdigit() else src
MIN_FREE = 10e9   # what stays free after the map in work; before every step the map's own need (est, need) is taken off first
GB = "%d GB" % (MIN_FREE / 1e9)
MAIN_MB = 4096   # memory for this process itself (it reads one map at a time, 1.2 GB the biggest so far); its steps have caps of their own
LOW = "the disk would go under %s free" % GB   # the disk guard's words in an error: not the map's fault (retried next run)
VERSION = 1
K32 = ctypes.windll.kernel32


# ---------------------------------------------------------------- small helpers
def now():
    return time.strftime("%Y-%m-%d %H:%M:%S")


def safe_rel(n, end=None):
    """A safe relative file name as maps.txt takes it (no backslash, drive, absolute or ..)."""
    if not isinstance(n, str) or len(n) < 5 or len(n) >= 192 or n.startswith("/") or "\\" in n or ":" in n:
        return False
    if end is not None and not n.endswith(end):
        return False
    if not all(c.isascii() and (c.isalnum() or c in "_-./ ") for c in n):
        return False
    return all(p not in ("", ".", "..") for p in n.split("/"))


def safe_name(n):
    return isinstance(n, str) and 0 < len(n) <= 64 and all(c in "abcdefghijklmnopqrstuvwxyz0123456789_" for c in n)


def inside(root, path):
    try:
        r, p = os.path.normcase(os.path.realpath(root)), os.path.normcase(os.path.realpath(path))
    except (OSError, ValueError):
        return False
    return p == r or p.startswith(r + os.sep)


def _finite(v):
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        return False
    try:
        return math.isfinite(v)
    except (OverflowError, TypeError, ValueError):
        return False


def _str_list(v):
    return isinstance(v, list) and all(isinstance(x, str) for x in v)


def _manifest_record_ok(rec):
    if not isinstance(rec, dict) or not isinstance(rec.get("src"), str) or not rec["src"] or not isinstance(rec.get("name"), str) or not rec["name"]:
        return False
    for k in ("source", "stamp", "item", "entry", "gma", "title", "vpk", "game", "chap_key", "status", "note", "error", "why",
              "list_name", "sha", "geo", "newer", "added", "key", "missing", "twin", "bsp_copy", "gma_dir", "known_sha", "bad"):
        if k in rec and not isinstance(rec[k], str):
            return False
    if "line_by" in rec and rec["line_by"] is not None and not isinstance(rec["line_by"], str):
        return False
    if "size" in rec and rec["size"] is not None and not _finite(rec["size"]):
        return False
    if "mtime" in rec and not _finite(rec["mtime"]):
        return False
    if "tries" in rec and (isinstance(rec["tries"], bool) or not isinstance(rec["tries"], int) or rec["tries"] < 0):
        return False
    if "ord" in rec and (isinstance(rec["ord"], bool) or not isinstance(rec["ord"], int)):
        return False
    for k in ("minutes", "secs"):
        if k in rec and not _finite(rec[k]):
            return False
    if "outputs" in rec:
        o = rec["outputs"]
        if not isinstance(o, dict):
            return False
        if any(k in o and not isinstance(o[k], str) for k in ("root", "glb", "pic")):
            return False
        if "gpu_mb" in o and not _finite(o["gpu_mb"]):
            return False
    if "steps" in rec:
        st = rec["steps"]
        if not isinstance(st, dict):
            return False
        for k, v in st.items():
            if not isinstance(k, str) or not isinstance(v, dict):
                return False
            if isinstance(v.get("rc"), bool) or not isinstance(v.get("rc"), int):
                return False
            if not _finite(v.get("s")) or not _finite(v.get("peak_mb")):
                return False
            if isinstance(v.get("attempt"), bool) or not isinstance(v.get("attempt"), int):
                return False
            if not isinstance(v.get("note"), str):
                return False
    if "gold" in rec:
        g = rec["gold"]
        if not isinstance(g, dict) or not all(isinstance(g.get(k), str) and g[k] for k in ("game", "map", "dir")):
            return False
        if any(k in g and not _str_list(g[k]) for k in ("wads", "dirs")):
            return False
    if "tidied" in rec:
        t = rec["tidied"]
        if not isinstance(t, dict) or not _str_list(t.get("files")):
            return False
        if ("mb" in t and not _finite(t["mb"])) or any(k in t and not isinstance(t[k], str) for k in ("at", "note")):
            return False
    return True


def _gma_index_ok(idx):
    if not isinstance(idx, dict):
        return False
    for p, e in idx.items():
        if not isinstance(p, str) or not isinstance(e, dict) or not isinstance(e.get("stamp"), str):
            return False
        if "error" in e:
            if not isinstance(e["error"], str):
                return False
        else:
            if not isinstance(e.get("title"), str) or not isinstance(e.get("maps"), list):
                return False
            for m in e["maps"]:
                if not isinstance(m, list) or len(m) != 2 or not isinstance(m[0], str) or isinstance(m[1], bool) or not _finite(m[1]):
                    return False
    return True


def _gold_index_ok(idx):
    if not isinstance(idx, dict):
        return False
    if idx.get("version") != goldgames.INDEX_VERSION:
        return True   # an older index is discarded at the next scan
    if isinstance(idx.get("version"), bool) or not isinstance(idx.get("files"), dict) or not isinstance(idx.get("games"), dict):
        return False
    for p, e in idx["files"].items():
        if not isinstance(p, str) or not isinstance(e, dict) or not isinstance(e.get("stamp"), str):
            return False
        if "other" in e:
            if not isinstance(e["other"], str):
                return False
        elif "bad" in e:
            if not isinstance(e["bad"], str):
                return False
        else:
            if not _str_list(e.get("wads")) or not isinstance(e.get("title"), str) or not isinstance(e.get("chapter"), str):
                return False
            if not isinstance(e.get("end"), bool) or not isinstance(e.get("start"), bool) or not isinstance(e.get("links"), list):
                return False
            for l in e["links"]:
                if not isinstance(l, list) or len(l) != 2 or not all(isinstance(x, str) for x in l):
                    return False
            if "sha" in e and not isinstance(e["sha"], str):
                return False
    for k, g in idx["games"].items():
        if not isinstance(k, str) or not isinstance(g, dict) or not isinstance(g.get("title"), str) \
                or isinstance(g.get("maps"), bool) or not isinstance(g.get("maps"), int) or g["maps"] < 0:
            return False
    return True


def _manifest_ok(m):
    if not isinstance(m, dict) or not isinstance(m.get("maps"), dict):
        return False
    if "version" in m and (isinstance(m["version"], bool) or not isinstance(m["version"], int)):
        return False
    if not all(isinstance(k, str) and _manifest_record_ok(v) for k, v in m["maps"].items()):
        return False
    if "gma_index" in m and not _gma_index_ok(m["gma_index"]):
        return False
    if "gold_index" in m and not _gold_index_ok(m["gold_index"]):
        return False
    return True


class State:
    def __init__(self, a):
        self.a = a
        self.dir = os.path.abspath(a.state_dir)
        self.man_path = os.path.join(self.dir, "automount.json")
        self.log_path = os.path.join(self.dir, "automount.log")
        self.status_path = os.path.join(self.dir, "automount.status")
        self.lock_path = os.path.join(self.dir, "automount.lock")
        self.dry = getattr(a, "dry_run", False)
        self.man = {"version": VERSION, "maps": {}}
        loaded = False
        if os.path.isfile(self.man_path):
            try:
                if os.path.getsize(self.man_path) <= (64 << 20):
                    with open(self.man_path, encoding="utf-8") as f:
                        m = json.load(f)
                    if _manifest_ok(m):
                        self.man = m; loaded = True
            except (OSError, ValueError):
                pass
            if not loaded:
                try:
                    if not self.dry:
                        shutil.copyfile(self.man_path, self.man_path + ".broken")
                except OSError:
                    pass
                self.man = {"version": VERSION, "maps": {}}
                self.log("automount.json can't be read: kept as automount.json.broken, starting with an empty manifest")
        self.more = lambda: False   # run() sets it: is something waiting that came in meanwhile?

    def log(self, s):
        line = "%s  %s" % (now(), s)
        print(line, flush=True)
        if not self.dry:
            try:
                with open(self.log_path, "a", encoding="utf-8") as f:
                    f.write(line + "\n")
            except OSError:
                pass

    def status(self, state, text, **kw):
        if self.dry:
            return
        body = ["RYKERS AUTOMOUNT 1", "state=" + state, "time=%d" % int(time.time()), "pid=%d" % os.getpid()]
        body += ["%s=%s" % (k, v) for k, v in kw.items()]
        body.append("text=" + text)
        tmp = self.status_path + ".tmp"
        try:
            with open(tmp, "w", encoding="ascii", errors="replace", newline="\r\n") as f:
                f.write("\n".join(body) + "\n")
            replace(tmp, self.status_path)
        except OSError:
            pass

    def save(self):
        if self.dry:
            return
        self.man["saved"] = now()
        tmp = self.man_path + ".tmp"
        try:
            with open(tmp, "w", encoding="utf-8") as f:
                json.dump(self.man, f, indent=1)
                f.flush(); os.fsync(f.fileno())
            replace(tmp, self.man_path)
        finally:
            try:
                if os.path.isfile(tmp):
                    os.remove(tmp)
            except OSError:
                pass


def replace(src, dst, tries=20):   # the game may be reading dst for a moment: try again
    for i in range(tries):
        try:
            os.replace(src, dst); return
        except PermissionError:
            time.sleep(0.25)
    os.replace(src, dst)


class ListBusy(Exception):
    """Another program holds maps.txt open: Windows doesn't let it be swapped. The map is made; it goes in at the next run."""


BUSY_TRIES = 240   # four a second


def swap_list(S, new, path):
    """maps.txt.new -> maps.txt. A map took minutes to make, so this waits up to a minute for whoever has the list open."""
    for i in range(BUSY_TRIES):
        try:
            os.replace(new, path); return
        except PermissionError:
            if i == 20:
                S.log("maps.txt is open in another program: waiting")
            time.sleep(0.25)
    raise ListBusy("the list of maps (maps.txt) is open in another program")


def pid_alive(pid):
    h = K32.OpenProcess(0x1000, False, int(pid))   # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return False
    code = ctypes.c_ulong()
    ok = K32.GetExitCodeProcess(h, ctypes.byref(code))
    n = ctypes.c_ulong(1024); exe = ctypes.create_unicode_buffer(1024)
    named = K32.QueryFullProcessImageNameW(h, 0, exe, ctypes.byref(n))
    K32.CloseHandle(h)
    if named and "python" not in os.path.basename(exe.value).lower():   # the number belongs to another program by now
        return False
    return bool(ok) and code.value == 259   # STILL_ACTIVE


def take_lock(path):
    for _ in range(2):
        try:
            fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.write(fd, ("%d %s\n" % (os.getpid(), now())).encode()); os.close(fd)
            return True
        except FileExistsError:
            try:
                pid = int(open(path).read().split()[0])
            except Exception:
                pid = 0
            if pid and pid_alive(pid):
                return False
            os.remove(path)   # left by a run that died
    return False


def free_bytes(p):
    return shutil.disk_usage(os.path.splitdrive(os.path.abspath(p))[0] + "\\").free


def sha_of(data_or_path):
    h = hashlib.sha256()
    if isinstance(data_or_path, (bytes, bytearray)):
        h.update(data_or_path)
    else:
        with open(data_or_path, "rb") as f:
            for b in iter(lambda: f.read(1 << 22), b""):
                h.update(b)
    return h.hexdigest()


# ---------------------------------------------------------------- scan
def skip_why(src, name, size):
    if kind(src) == "gs":   # its training, test and intro maps are maps of the game too; a broken one is shown as broken
        return None if maps_draft.word(name) else "name the Maps tab can't take"
    if size == 0:
        return "empty file (0 bytes)"
    if kind(src) in ("ws", "gm", "gw") + BM_KINDS:
        if EXTRA_SKIP.search(name):
            return "not a playable map (credits, menu background, test, menu, intro or demo map)"
        if kind(src) in BM_KINDS and BM_VARIANT.search(name):
            return "a heavier copy of another map (_expensive)"
    elif any(w in name for w in SKIP_WORDS) or name.startswith("vst_"):
        return "not a story map (menu background, credits, intro, test or demo copy)"
    if not maps_draft.word(name):
        return "name the Maps tab can't take (a-z, 0-9 and _ only, 64 at most)"
    return None


def _listdir(path, log=None, what="folder"):
    try:
        return sorted(os.listdir(path))
    except OSError as e:
        if log:
            log("%s can't be read (%r): left out" % (what, e))
        return []


def scan(hl2, ws220, log):
    """-> {id: {src, name, source, size, mtime, stamp, item?, vpk?}}, {item: 'ok'|'no vpk'|'unreadable'}, ws220 listed ok"""
    found, items = {}, {}
    for src, folder in GAME_SRC:
        d = os.path.join(hl2, folder, "maps")
        if not os.path.isdir(d):
            continue
        for f in _listdir(d, log, "maps folder %s" % d):
            if not f.lower().endswith(".bsp"):
                continue
            p = os.path.join(d, f)
            try:
                st = os.stat(p)
            except OSError as e:
                log("%s can't be read (%r): left out" % (p, e)); continue
            name = f[:-4].lower()
            found["%s:%s" % (src, name)] = {"src": src, "name": name, "source": p, "size": st.st_size, "mtime": int(st.st_mtime),
                                            "stamp": "%d/%d" % (st.st_size, int(st.st_mtime))}
    ws_ok = os.path.isdir(ws220)
    if ws_ok:
        from hl2mount.vpk import VPK
        for item in _listdir(ws220, log, "Workshop folder %s" % ws220):
            idir = os.path.join(ws220, item)
            if not item.isdigit() or not os.path.isdir(idir):
                continue
            dv = os.path.join(idir, "workshop_dir.vpk")
            if not os.path.isfile(dv):
                items[item] = "no vpk"; continue
            try:
                v = VPK(dv)
                names = [n for n in v.list() if n.lower().startswith("maps/") and n.lower().endswith(".bsp") and n.count("/") == 1]
            except Exception as e:
                items[item] = "unreadable"; log("Workshop %s: its VPK can't be read (%r): left as it is" % (item, e)); continue
            try:
                items[item] = "ok"
                parts = [f for f in _listdir(idir, log, "Workshop item %s" % item) if f.lower().endswith(".vpk")]
                stamp = ";".join("%s/%d/%d" % (f, os.path.getsize(os.path.join(idir, f)), int(os.path.getmtime(os.path.join(idir, f)))) for f in parts)
                mtime = int(os.path.getmtime(dv))
            except OSError as e:
                items[item] = "unreadable"; log("Workshop %s can't be read (%r): left as it is" % (item, e)); continue
            for n in names:
                name = n[5:-4].lower()
                found["ws%s:%s" % (item, name)] = {"src": "ws" + item, "item": item, "name": name, "source": dv + " :: " + n,
                                                    "entry": n, "size": None, "mtime": mtime, "stamp": stamp}
    return found, items, ws_ok


def libraries(steam_root):
    """The Steam root, then every library in its libraryfolders.vdf (a test root without the file: only itself)."""
    libs = [steam_root]
    vdf = os.path.join(steam_root, "steamapps", "libraryfolders.vdf")
    if os.path.isfile(vdf):
        for m in re.finditer(r'"path"\s+"([^"]+)"', open(vdf, encoding="utf-8", errors="replace").read()):
            p = m.group(1).replace("\\\\", "\\")
            if os.path.normcase(os.path.abspath(p)) not in [os.path.normcase(os.path.abspath(x)) for x in libs]:
                libs.append(p)
    return libs


def gmod_dirs(libs):
    """GMod content folders as GMod mounts them: garrysmod, garrysmod\\download (every library that has GarrysMod)."""
    out = []
    for L in libs:
        g = os.path.join(L, "steamapps", "common", "GarrysMod", "garrysmod")
        if os.path.isdir(g):
            out.append(g)
            if os.path.isdir(os.path.join(g, "download")):
                out.append(os.path.join(g, "download"))
    return out


def scan_gmod(S, libs, gdirs, found):
    """Garry's Mod: loose maps in garrysmod\\maps (src gm), and GMod Workshop addons (src gw<id>): content\\4000\\<id>\\*.bin|*.gma,
    garrysmod\\cache\\workshop\\<id>.gma, garrysmod\\addons\\*_<id>.gma (first copy of an id wins, in that order). Only the GMA's
    file table is read (cached in the manifest by size/date). Returns {id: 'ok'|'unreadable'}, whether any GMod place was there."""
    any_place = False
    for g in gdirs:
        d = os.path.join(g, "maps")
        if g.lower().endswith("\\download") or not os.path.isdir(d):
            continue
        any_place = True
        for f in _listdir(d, S.log, "GMod maps folder %s" % d):
            if not f.lower().endswith(".bsp"):
                continue
            p = os.path.join(d, f)
            try:
                st = os.stat(p)
            except OSError as e:
                S.log("%s can't be read (%r): left out" % (p, e)); continue
            name = f[:-4].lower()
            if "gm:" + name in found:
                S.log("GMod map %s is in two GMod folders: %s kept, %s left out" % (name, found["gm:" + name]["source"], p)); continue
            found["gm:" + name] = {"src": "gm", "name": name, "source": p, "size": st.st_size, "mtime": int(st.st_mtime),
                                   "stamp": "%d/%d" % (st.st_size, int(st.st_mtime))}
    files = []   # (id, path)
    for L in libs:
        w = os.path.join(L, "steamapps", "workshop", "content", "4000")
        if os.path.isdir(w):
            any_place = True
            for it in _listdir(w, S.log, "GMod Workshop %s" % w):
                idir = os.path.join(w, it)
                if it.isdigit() and os.path.isdir(idir):
                    files += [(it, os.path.join(idir, f)) for f in _listdir(idir, S.log, "GMod Workshop item %s" % it) if f.lower().endswith((".bin", ".gma"))]
    for g in gdirs:
        c = os.path.join(g, "cache", "workshop")
        if os.path.isdir(c):
            any_place = True
            files += [(f[:-4], os.path.join(c, f)) for f in _listdir(c, S.log, "GMod Workshop cache %s" % c) if f.lower().endswith(".gma") and f[:-4].isdigit()]
        a = os.path.join(g, "addons")
        if os.path.isdir(a):
            any_place = True
            for f in _listdir(a, S.log, "GMod addons %s" % a):
                m = re.search(r"_(\d+)\.gma$", f.lower())
                if m:
                    files.append((m.group(1), os.path.join(a, f)))
    idx = S.man.setdefault("gma_index", {})
    import gma
    seen, items, copies = {}, {}, 0
    for n_file, (it, p) in enumerate(files):
        if it in seen:
            copies += 1; continue
        try:
            st = os.stat(p)
        except OSError as ex:
            S.log("GMod addon %s can't be read (%r): left out" % (p, ex)); continue
        stamp = "%d/%d" % (st.st_size, int(st.st_mtime))
        e = idx.get(p)
        if not isinstance(e, dict) or e.get("stamp") != stamp or e.get("error"):   # an error may have been Steam still downloading: looked at again
            if n_file % 20 == 0:
                S.status("scan", "Looking in your addons (%d of %d)..." % (n_file + 1, len(files)))
            try:
                info, tab = gma.listing(p)
                e = idx[p] = {"stamp": stamp, "title": info["name"][:80],
                              "maps": [[n, sz] for n, sz in tab if n.startswith("maps/") and n.endswith(".bsp") and n.count("/") == 1]}
            except Exception as ex:
                idx[p] = {"stamp": stamp, "error": repr(ex)[:200]}; e = idx[p]
                S.log("GMod addon %s can't be read (%r): left out" % (p, ex))
        if e.get("error"):
            items.setdefault(it, "unreadable"); continue
        seen[it] = p; items[it] = "ok"
        for n, sz in e["maps"]:
            name = n[5:-4]
            found["gw%s:%s" % (it, name)] = {"src": "gw" + it, "item": it, "name": name, "source": p + " :: " + n, "entry": n, "gma": p,
                                              "size": sz, "mtime": int(st.st_mtime), "stamp": p + "/" + stamp, "title": e["title"]}
    keep = set(seen.values())
    for p in list(idx):
        if p not in keep:
            del idx[p]
    S.log("GMod: %d content folders, %d addon files (%d items, %d other copies of the same items left out), %d with maps" % (
        len(gdirs), len(files), len(seen), copies, sum(1 for it in seen if idx[seen[it]].get("maps"))))
    return items, any_place


def bm_root(libs):
    """The Black Mesa folder: the first Steam library that has steamapps\\common\\Black Mesa\\bms."""
    for L in libs:
        d = os.path.join(L, "steamapps", "common", "Black Mesa")
        if os.path.isdir(os.path.join(d, "bms")):
            return d, os.path.join(L, "steamapps", "workshop", "content", "362890")
    return None, None


_VPK_MEMO = {}


def vpk_of(path):
    if path not in _VPK_MEMO:
        from hl2mount.vpk import VPK
        _VPK_MEMO[path] = VPK(path)
    return _VPK_MEMO[path]


def vpk_heads(d):
    """A folder's VPKs as Black Mesa mounts them: *_dir.vpk and single-file .vpk (not the numbered parts, not sound)."""
    from bspmount_ws.fs import is_vpk_head
    return [os.path.join(d, f) for f in _listdir(d) if is_vpk_head(f, True)] if os.path.isdir(d) else []


def game_folder(d):
    """A mod game folder inside a Black Mesa Workshop item (e.g. Blue Shift's <id>\\bshift): gameinfo.txt and a *_maps_dir.vpk.
    -> (chapter title from gameinfo's game "...", chapter key from the folder name, the maps VPK) or None."""
    gi = os.path.join(d, "gameinfo.txt")
    if not os.path.isfile(gi):
        return None
    mv = [f for f in _listdir(d) if f.lower().endswith("_maps_dir.vpk")]
    if not mv:
        return None
    try:
        with open(gi, "rb") as f:
            head = f.read(1 << 16)   # only the first game "..." line is needed; never read a whole untrusted file
    except OSError:
        return None
    m = re.search(r'^\s*game\s+"([^"]+)"', head.decode("utf-8", "replace"), re.M | re.I)
    title = "".join(c for c in (m.group(1) if m else os.path.basename(d)) if 32 <= ord(c) < 127 and c != "|").strip()[:60]
    key = "".join(c for c in os.path.basename(d).lower() if c.isascii() and c.isalnum())[:30]
    if key in CHAP_OF and key in BM_KINDS:   # the Workshop copy of Route To Evacuation: its maps go in the rte chapter
        return CHAP_OF[key][1], CHAP_OF[key][0], os.path.join(d, mv[0])
    if not key or key[0].isdigit() or key in ("bm", "bw", "rte", "gw", "gm", "ws", "lc", "ep1", "ep2", "hl2"):
        key = "g" + key
    return (title or key), key, os.path.join(d, mv[0])


def scan_bm(S, bms, ws, found):
    """Black Mesa (read only): bms\\bms_maps_dir.vpk (src bms), rte\\*_dir.vpk (src rte, Route To Evacuation), and every Workshop
    item in workshop\\content\\362890\\<id> (src bw<id>): maps in its VPKs (single-file ones too) or loose in <mod folder>\\maps.
    Only VPK directories are read for the scan. Returns {id: 'ok'|'unreadable'} for the Workshop items, whether that folder was there."""
    import epgames

    def add_vpk(src, p, extra):
        try:
            v = vpk_of(p)
            for n in v.list("maps/"):
                if n.endswith(".bsp") and n.count("/") == 1:
                    e = v.entries[n]; name = n[5:-4]
                    mid = "%s:%s" % (src, name)
                    if mid in found:
                        continue   # the first copy in search order wins
                    found[mid] = dict(extra, src=src, name=name, source=p + " :: " + n, entry=n, vpk=p, size=e.size,
                                      mtime=int(os.path.getmtime(p)), stamp="%s|%08x/%d" % (os.path.basename(p), e.crc, e.size))
            return True
        except Exception as e:
            S.log("Black Mesa: %s can't be read (%r): left out" % (p, e)); return False

    def add_loose(src, d, extra):
        md = os.path.join(d, "maps")
        if not os.path.isdir(md):
            return
        for f in _listdir(md, S.log, "Black Mesa maps folder %s" % md):
            if f.lower().endswith(".bsp") and "%s:%s" % (src, f[:-4].lower()) not in found:
                p = os.path.join(md, f)
                try:
                    st = os.stat(p)
                except OSError as e:
                    S.log("%s can't be read (%r): left out" % (p, e)); continue
                found["%s:%s" % (src, f[:-4].lower())] = dict(extra, src=src, name=f[:-4].lower(), source=p, size=st.st_size,
                                                             mtime=int(st.st_mtime), stamp="%d/%d" % (st.st_size, int(st.st_mtime)))
    n0 = len(found)
    for src, sub in (("bms", "bms"), ("rte", "rte")):
        try:
            d = os.path.join(bms, sub)
            add_loose(src, d, {})
            for p in vpk_heads(d):
                add_vpk(src, p, {})
        except (OSError, ValueError, MemoryError) as e:
            S.log("Black Mesa %s can't be read (%r): left out" % (sub, e))
    items = {}
    ws_ok = os.path.isdir(ws)
    if ws_ok:
        for it in _listdir(ws, S.log, "Black Mesa Workshop %s" % ws):
            if not it.isdigit() or not os.path.isdir(os.path.join(ws, it)):
                continue
            try:
                dirs = epgames.bw_item_dirs(it)
                g = next(((d, gf) for d in dirs[1:] for gf in [game_folder(d)] if gf), None)
                if g:   # a whole mod game in the item (Blue Shift): its maps VPK only, its own chapter (as rte); search: it, bms, hl2
                    d, (title, ckey, mv) = g
                    extra = {"item": it, "game": title, "chap_key": ckey}
                    add_loose("bw" + it, d, extra)
                    items[it] = "ok" if add_vpk("bw" + it, mv, extra) else "unreadable"
                    S.log("Black Mesa Workshop %s is a game of its own: %s (%s), chapter %s" % (it, title, os.path.basename(mv), ckey))
                    continue
                ok = True
                for d in dirs:
                    add_loose("bw" + it, d, {"item": it})
                    for p in vpk_heads(d):
                        ok = add_vpk("bw" + it, p, {"item": it}) and ok
                items[it] = "ok" if ok else "unreadable"
            except (OSError, ValueError, MemoryError) as e:
                items[it] = "unreadable"
                S.log("Black Mesa Workshop %s can't be read (%r): left out" % (it, e))
    S.log("Black Mesa: %s, %d Workshop items: %d maps found" % (bms, len(items), len(found) - n0))
    return items, ws_ok


def geo_of(data):
    """A hash of the map's shape (brush and face lumps; not the entities, PAK or game lumps): the same map repacked or renamed
    gives the same value."""
    if data[:4] != b"VBSP" or len(data) < 8 + 16 * 64:
        return ""
    import struct
    h = hashlib.sha256()
    for i in GEO_LUMPS:
        ofs, ln = struct.unpack_from("<ii", data, 8 + 16 * i)
        h.update(struct.pack("<i", ln)); h.update(data[ofs:ofs + ln])
    return h.hexdigest()


class BspHash:
    """len, sha256 and geo_of of a map that comes in pieces, so that it never has to be in memory whole."""
    HEAD = 8 + 16 * 64
    MOST = 512 << 20   # of the lumps geo_of wants, all together

    def __init__(self):
        self.n, self.sha, self.head, self.spans, self.parts = 0, hashlib.sha256(), b"", None, {}

    def feed(self, b):
        self.sha.update(b)
        if self.spans is None:
            self.head += b
            if len(self.head) < self.HEAD:
                return
            import struct
            b, self.head = self.head, b""
            self.spans = {}
            if b[:4] == b"VBSP":
                at = {i: struct.unpack_from("<ii", b, 8 + 16 * i) for i in GEO_LUMPS}
                if all(o >= 0 and ln >= 0 for o, ln in at.values()) and sum(ln for _, ln in at.values()) <= self.MOST:
                    self.spans = at; self.parts = {i: [] for i in at}
        for i, (o, ln) in self.spans.items():
            a, z = max(o - self.n, 0), min(o + ln - self.n, len(b))
            if a < z:
                self.parts[i].append(b[a:z])
        self.n += len(b)

    def done(self):
        import struct
        if not self.spans:
            return self.n or len(self.head), self.sha.hexdigest(), ""
        h = hashlib.sha256()
        for i in GEO_LUMPS:
            h.update(struct.pack("<i", self.spans[i][1]))
            for b in self.parts[i]:
                h.update(b)
        return self.n, self.sha.hexdigest(), h.hexdigest()


_GMA_MEMO, _GMA_BAD = {}, {}


def bsp_hashes(r):
    """-> (sha256 of the BSP, shape hash); sets r['size']. A GMA is read once for all its maps."""
    if kind(r["src"]) == "gs":   # the same map in two games was looked for in the scan already
        return r.get("known_sha") or sha_of(r["source"]), ""
    if r["src"].startswith("gw"):
        key = (r["gma"], r["entry"])
        if key not in _GMA_MEMO and r["gma"] in _GMA_BAD:
            raise _GMA_BAD[r["gma"]]
        if key not in _GMA_MEMO:
            import gma
            want = [n for n, _ in gma.listing(r["gma"])[1] if n.startswith("maps/") and n.endswith(".bsp") and n.count("/") == 1]

            def one(n, pieces):
                h = BspHash()
                for b in pieces:
                    h.feed(b)
                _GMA_MEMO[(r["gma"], n)] = h.done()
            try:
                gma.pour(r["gma"], want, one)
            except Exception as e:   # what came before the damage is good
                _GMA_BAD[r["gma"]] = e
                if key not in _GMA_MEMO:
                    raise
        size, sha, geo = _GMA_MEMO[key]
    elif r["src"].startswith("ws"):
        from hl2mount.vpk import VPK
        data = VPK(r["source"].split(" :: ")[0]).read(r["entry"])
        size, sha, geo = len(data), sha_of(data), geo_of(data)
    elif kind(r["src"]) in BM_KINDS and r.get("vpk"):   # Black Mesa: read from inside its VPK (never copied out)
        data = vpk_of(r["vpk"]).read(r["entry"])
        size, sha, geo = len(data), sha_of(data), geo_of(data)
    else:
        data = open(r["source"], "rb").read()
        size, sha, geo = len(data), sha_of(data), geo_of(data)
    r["size"] = size
    return sha, geo


# ---------------------------------------------------------------- maps.txt
WS_RE = re.compile(r"^(?:workshop/220/(\d+)/|auto/ws(\d+)/)")


def parse(text):
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    maps = {}
    for i, l in enumerate(lines):
        if l.startswith("map "):
            f = l[4:].split("|")
            m = WS_RE.match(f[2]) if len(f) > 2 else None
            maps[f[0]] = {"i": i, "chap": f[1] if len(f) > 1 else "", "draw": f[2] if len(f) > 2 else "", "pic": f[4] if len(f) > 4 else "",
                          "item": (m.group(1) or m.group(2)) if m else None}
    return lines, maps


def line_src(draw):
    """Where a maps.txt line's files come from: 'ws<id>' (HL2 Workshop), 'gm', 'gw<id>', 'ep1'/'ep2'/'hl2'/'lc' (auto), 'game' (hand)."""
    m = re.match(r"^(?:workshop/220/(\d+)/|auto/ws(\d+)/)", draw)
    if m:
        return "ws" + (m.group(1) or m.group(2))
    m = re.match(r"^auto/([a-z0-9]+)/", draw)
    if m:
        return m.group(1)
    return "game"


def owns(L, r):
    """Is maps.txt's line L this found map's own (made by hand or by us) rather than another map of the same name?"""
    ls = line_src(L["draw"])
    if kind(r["src"]) == "ws":
        return L["item"] == r.get("item")
    if kind(r["src"]) in ("gm", "gw", "gs") + BM_KINDS:
        return ls == r["src"]
    return ls == "game" or ls == r["src"]


def join(lines):
    return "\n".join(lines) + "\n"


def block_end(lines, i):   # a map line and the next/prev lines under it
    j = i + 1
    while j < len(lines) and (lines[j].startswith("next ") or lines[j].startswith("prev ")):
        j += 1
    return j


def remove_map(lines, name):
    out = []
    for l in lines:
        if l.startswith("map ") and l[4:].split("|")[0] == name:
            continue
        if (l.startswith("next ") or l.startswith("prev ")) and name in l[5:].split("|")[:2]:
            continue
        out.append(l)
    # a chapter left with no maps goes too
    res = []
    for i, l in enumerate(out):
        if l.startswith("chapter "):
            j = i + 1
            while j < len(out) and not out[j].startswith("chapter ") and not out[j].startswith("map "):
                j += 1
            if j >= len(out) or not out[j].startswith("map "):
                continue
        res.append(l)
    while res and res[-1] == "":
        res.pop()
    return res


def chapter_range(lines, key):
    s = next((i for i, l in enumerate(lines) if l.startswith("chapter ") and l.split(" ")[1] == key), None)
    if s is None:
        return None, None
    e = s + 1
    while e < len(lines) and not lines[e].startswith("chapter "):
        e += 1
    while e > s + 1 and lines[e - 1] == "":
        e -= 1
    return s, e


def insert_map(lines, src, name, line_fn, man, chap=None):
    """Where a new map's line goes: a Workshop map at the end of the Workshop chapter; Episode One/Two, Lost Coast at the end of
    theirs; a Half-Life 2 map after the nearest map before it by name (its chapter). A chapter that isn't there is added at the end.
    line_fn(chapter key) -> the map line. chap = (key, title): a chapter of its own (a game in a Black Mesa Workshop item)."""
    lines = list(lines)
    if kind(src) == "gs":
        return GOLD.insert(lines, chap, name, line_fn, globals())
    if chap:
        key, title = chap
    elif src == "hl2":
        _, maps = parse(join(lines))
        prev = sorted(n for n, m in maps.items() if m["chap"][:1].isdigit() and n < name)
        if prev:
            i = maps[prev[-1]]["i"]
            lines.insert(block_end(lines, i), line_fn(maps[prev[-1]]["chap"]))
            return lines
        key, title = "hl2", "Half-Life 2"
    elif src.startswith("ws"):
        key, title = "ws", "Workshop"
    else:
        key, title = CHAP_OF[kind(src)]
    s, e = chapter_range(lines, key)
    if s is not None and kind(src) in BM_KINDS:   # Black Mesa chapters: in name order (the game's order: bm_c0a0a ... Xen)
        _, maps = parse(join(lines))
        prev = sorted(n for n, m in maps.items() if m["chap"] == key and n < name)
        if prev:
            lines.insert(block_end(lines, maps[prev[-1]]["i"]), line_fn(key))
        else:
            lines.insert(s + 1, line_fn(key))
        return lines
    if s is None:
        while lines and lines[-1] == "":
            lines.pop()
        lines += ["", "chapter %s %s" % (key, title), line_fn(key)]
    else:
        lines.insert(e, line_fn(key))
    return lines


def episodes_blocks(path):
    """The Episode One / Two chapters of maps.txt.episodes (hl2ep's list): the lines from 'chapter ep1' to the end of ep2."""
    if not os.path.isfile(path):
        return None
    L = open(path, encoding="ascii").read().split("\n")
    s = next((i for i, l in enumerate(L) if l.startswith("chapter ep1 ")), None)
    if s is None:
        return None
    e = s + 1
    while e < len(L) and not (L[e].startswith("chapter ") and L[e].split(" ")[1] not in ("ep1", "ep2")):
        e += 1
    blk = L[s:e]
    while blk and blk[-1] == "":
        blk.pop()
    return blk


def check_text(text, mesh_root, old_text):
    """The maps.h port must take it: no worse than the old list (lines left out, missing files), 200 maps at most."""
    r = maps_draft.read(text)
    if r.get("problem"):
        return "maps.h port: " + r["problem"]
    o = maps_draft.read(old_text) if old_text else {"skipped": [], "maps": []}
    if len(r["skipped"]) > len(o.get("skipped", [])):
        return "lines left out: %s" % r["skipped"][:5]
    if r["unknown_kinds_logged_once"]:
        return "unknown kinds %s" % r["unknown_kinds_logged_once"]

    def missing(rr):
        bad = set()
        for m in rr.get("maps", []):
            for k in ("draw", "pic"):
                p = os.path.join(mesh_root, m[k])
                if not os.path.isfile(p) or (k == "pic" and not maps_draft.png_size(p)):
                    bad.add(m[k])
        return bad
    new_bad = missing(r) - missing(o)
    if new_bad:
        return "files not there: %s" % sorted(new_bad)[:5]
    return None


def write_list(S, path, text, mesh_root, why):
    old = open(path, encoding="ascii").read() if os.path.isfile(path) else None
    if old == text:
        return True
    bad = check_text(text, mesh_root, old)
    if bad:
        S.log("maps.txt NOT changed (%s): %s" % (why, bad)); return False
    if S.dry:
        return True
    new = path + ".new"
    open(new, "w", encoding="ascii", newline="\n").write(text)
    if check_text(open(new, encoding="ascii").read(), mesh_root, old):   # read back what is on disk
        S.log("maps.txt NOT changed: maps.txt.new reads back wrong"); return False
    if old is not None:
        shutil.copyfile(path, path + ".bak-auto")
    swap_list(S, new, path)
    r = maps_draft.read(text)
    S.log("maps.txt written (%s): %d maps in %d chapters; the old one is maps.txt.bak-auto" % (why, len(r["maps"]), len(r["chapters"])))
    return True


def mend_list(S, path, mesh_root):
    """A list that can't be used (cut short when the PC went off, or a slip by hand) would stop every new map for good, and no button of ours
    mends it. So: the one before it, without maps whose files are gone, or an empty one. The broken one stays beside it as maps.txt.broken."""
    def usable(p):   # -> its text, or None. A slip that costs nothing (a mark in front, one odd letter) is taken out
        try:
            text = open(p, "rb").read().decode("utf-8-sig", "replace").encode("ascii", "replace").decode("ascii").replace("\r\n", "\n")
        except FileNotFoundError:
            return None
        r = maps_draft.read(text)
        return None if r.get("problem") or r["skipped"] or (not r["maps"] and re.search(r"^map ", text, re.M)) else text

    if not os.path.isfile(path):
        return
    try:
        text = usable(path)
        if text is not None and text.encode("ascii") == open(path, "rb").read().replace(b"\r\n", b"\n"):
            return
        if text is None:
            text = usable(path + ".bak-auto") or "RYKERS MAPS 1\ngame hl2 Half-Life 2\n"
            for name, m in parse(text)[1].items():
                if not os.path.isfile(os.path.join(mesh_root, m["draw"])):
                    text = join(remove_map(parse(text)[0], name))
        shutil.copyfile(path, path + ".broken")
        open(path + ".new", "w", encoding="ascii", newline="\n").write(text)
    except PermissionError:   # somebody has it open: that isn't broken
        raise ListBusy("the list of maps (maps.txt) is open in another program")
    swap_list(S, path + ".new", path)
    S.log("maps.txt couldn't be used: mended, %d maps in it. The broken one is maps.txt.broken" % len(parse(text)[1]))


# ---------------------------------------------------------------- tidy: the in-between files of a listed map
TIDY_DIRS = ("_build", "_models", "_textures")   # beside the map folder in out\auto\<src>\<tag>: converter work files
AUTO_REF = re.compile(r"auto/[A-Za-z0-9_./\-]+")


def protected(maps_txt):
    """Every out\\auto file named in maps.txt, its backups (maps.txt.*) and the maps.txt copies of other jobs (the mounter's *\\, *\\*\\)."""
    import glob
    files = glob.glob(maps_txt + "*") + glob.glob(os.path.join(AG, "*", "maps.txt*")) + glob.glob(os.path.join(AG, "*", "*", "maps.txt*"))
    out = set()
    for p in files:
        if os.path.isfile(p) and os.path.getsize(p) < 50e6:
            out.update(AUTO_REF.findall(open(p, "rb").read().decode("ascii", "replace")))
    return out


def tidy_plan(mesh_root, draw, keep):
    """-> [paths] that nothing reads once the map is listed: the other .glb in its folder (<map>.glb, _v2, _full, _full_v2, the
    glb before the sky merge, ...; not collision.glb) and the converter's _build, _models, _textures beside it. Kept: the glb
    maps.txt draws, .rfloor, *.lights.txt, previews, json and logs, and anything a maps.txt (or backup) names. Only under out\\auto."""
    if not isinstance(draw, str) or not safe_rel(draw, ".glb"):
        return []
    p = draw.split("/")
    if len(p) != 5 or p[0] != "auto":
        return []
    base = os.path.realpath(os.path.join(mesh_root, "auto"))
    root = os.path.join(mesh_root, *p[:3]); d = os.path.join(root, p[3])
    rroot, rd = os.path.realpath(root), os.path.realpath(d)
    if not os.path.normcase(rroot).startswith(os.path.normcase(base) + os.sep) or not inside(base, rroot) \
            or not inside(base, rd) or os.path.normcase(os.path.dirname(rd)) != os.path.normcase(rroot):
        return []
    if not os.path.isfile(os.path.join(rd, p[4])):
        return []
    out = []
    try:
        subs = [x for x in os.listdir(rroot) if os.path.isdir(os.path.join(rroot, x)) and not x.startswith("_")]
    except OSError:
        return []
    if subs == [p[3]]:   # the folder is this map's alone
        for x in TIDY_DIRS:
            if os.path.isdir(os.path.join(rroot, x)) and not any(k.startswith("/".join(p[:3] + [x]) + "/") for k in keep) \
                    and inside(base, os.path.join(rroot, x)):
                out.append(os.path.join(rroot, x))
    try:
        for f in sorted(os.listdir(rd)):
            if f.lower().endswith(".glb") and f != p[4] and f != "collision.glb" and "/".join(p[:4] + [f]) not in keep:
                fp = os.path.join(rd, f)
                if inside(base, fp):
                    out.append(fp)
    except OSError:
        pass
    # an earlier try of the same BSP (same tag, e.g. the first try of a map redone with 256 px prop textures in <tag>_2): not listed
    tag = p[2].split("_")[0]
    srcdir = os.path.dirname(rroot)
    try:
        siblings = sorted(os.listdir(srcdir))
    except OSError:
        siblings = []
    for x in siblings:
        if x != p[2] and re.fullmatch(re.escape(tag) + r"(_\d+)?", x) and os.path.isdir(os.path.join(srcdir, x, p[3])) \
                and not any(k.startswith("/".join(p[:2] + [x]) + "/") for k in keep) \
                and inside(base, os.path.join(srcdir, x)) and inside(base, os.path.join(srcdir, x, p[3])):
            out.append(os.path.join(srcdir, x))
    return out


def size_of(p):
    if os.path.isfile(p):
        return os.path.getsize(p)
    return sum(os.path.getsize(os.path.join(a, f)) for a, _, fs in os.walk(p) for f in fs)


def tidy_one(S, rec, mesh_root, draw, keep):
    """Deletes tidy_plan's files (not in a dry run); notes it in the manifest record. -> bytes."""
    gone = tidy_plan(mesh_root, draw, keep)
    n = sum(size_of(x) for x in gone)
    if gone and not S.dry:
        for x in gone:
            if os.path.isdir(x):
                shutil.rmtree(x)
            else:
                os.remove(x)
    if rec is not None and not S.dry and gone:
        t = rec.get("tidied") or {"files": []}
        t.update(at=now(), mb=round(n / 1e6 + t.get("mb", 0), 1), note="in-between files deleted on purpose after listing: "
                 "not missing; only the drawn glb counts")
        t["files"] = sorted(set(t["files"]) | {os.path.relpath(x, os.path.join(mesh_root, *draw.split("/")[:3])).replace(os.sep, "/")
                                                for x in gone})
        rec["tidied"] = t
    return n


def tidy_all(S, a, mesh_root):
    """--tidy: the same for every map maps.txt draws from out\\auto (made by automount)."""
    _, listed = parse(open(a.maps_txt, encoding="ascii").read())
    keep = protected(a.maps_txt)
    by_glb = {r.get("outputs", {}).get("glb"): r for r in S.man["maps"].values() if r.get("outputs", {}).get("glb")}
    tot, n = 0, 0
    for name, L in sorted(listed.items()):
        if not L["draw"].startswith("auto/") or not safe_rel(L["draw"], ".glb"):
            continue
        b = tidy_one(S, by_glb.get(L["draw"]), mesh_root, L["draw"], keep)
        tot += b; n += 1 if b else 0
    S.save()
    S.log("tidy%s: %d of the listed auto maps had in-between files: %.1f GB %s; C: %.1f GB free" % (
        " (dry run)" if S.dry else "", n, tot / 1e9, "would be freed" if S.dry else "freed", free_bytes(OUT) / 1e9))
    return 0


# ---------------------------------------------------------------- converting one map
def drop_gma(d):
    """Deletes an unpacked addon: only ever a folder right below OUT\\cache\\gma."""
    d = os.path.abspath(d)
    if os.path.dirname(d) == os.path.abspath(os.path.join(OUT, "cache", "gma")) and os.path.isdir(d):
        shutil.rmtree("\\\\?\\" + d, ignore_errors=True)


PICTURES = 600e6           # packed pictures that are kept for the next maps (hl2mount.vtf.kept): the same walls and things are in many maps


def trim_pictures():
    """The ones that weren't used for the longest time go; all of them when the disk is nearly full."""
    top = os.path.join(OUT, "cache", "png"); fs = []
    for d, _, names in os.walk(top):
        for n in names:
            try:
                s = os.stat(os.path.join(d, n)); fs.append((s.st_mtime, s.st_size, os.path.join(d, n)))
            except OSError:
                pass
    most = PICTURES if free_bytes(OUT) > MIN_FREE + 5e9 else 0
    left = sum(x[1] for x in fs)
    for _, b, p in sorted(fs):
        if left <= most:
            break
        try:
            os.remove(p); left -= b
        except OSError:
            pass


def convert(S, rec, sha):
    if kind(rec["src"]) == "gs":
        return goldgames.convert(S, rec, sha, globals())
    import ep, post, mapsglb, jobrun, order
    src, name = rec["src"], rec["name"]
    base = "auto/%s/%s" % (src, sha[:10])
    key, k = base, 1
    while os.path.exists(os.path.join(OUT, key)):   # never into a folder that is there: a new name
        k += 1; key = "%s_%d" % (base, k)
    root = os.path.join(OUT, *key.split("/")); d = os.path.join(root, name)
    logs = os.path.join(jobrun.work(AP), "logs", key.replace("/", "_")); os.makedirs(logs, exist_ok=True)
    ep.LOGS = post.LOGS = logs
    lg = lambda s: os.path.join(logs, "%s.%s.txt" % (name, s))
    lgp = lambda s: os.path.join(logs, "%s.post_%s.txt" % (name, s))
    rec.update(key=key, outputs={"root": key}, steps={})
    est = max(1e9, 40 * (rec.get("size") or 0))
    steps = [k for k, _ in ep.STEPS] + [k for k, _ in post.STEPS]
    if src.startswith("gw"):   # a GMod Workshop addon: its GMA unpacked once into OUT\cache\gma\<id>_<tag> (Steam files only read)
        import gma
        tag = hashlib.sha1(rec["stamp"].encode()).hexdigest()[:8]
        gbase = os.path.join(OUT, "cache", "gma", "%s_%s" % (rec["item"], tag)); gdir, k = gbase, 1
        while os.path.isdir(gdir) and not os.path.isfile(os.path.join(gdir, ".done")):   # half made by a run that died: a new one
            k += 1; gdir = "%s_%d" % (gbase, k)
        if not os.path.isfile(os.path.join(gdir, ".done")):
            need = sum(sz for _, sz in gma.listing(rec["gma"])[1])
            if free_bytes(OUT) - need - est < MIN_FREE:
                raise RuntimeError(LOW)
            S.log("%s: unpacking GMod addon %s (%.1f MB) into %s" % (name, rec["item"], need / 1e6, gdir))

            def room():
                S.MM.check()   # taken back while it unpacks
                if free_bytes(OUT) - est < MIN_FREE:
                    raise RuntimeError(LOW)
            out = []
            try:
                n = gma.extract(rec["gma"], gdir, room, out)
                open(os.path.join(gdir, ".done"), "w", encoding="utf-8").write("%s\n%d files\n" % (rec["gma"], n))
            except BaseException:
                drop_gma(gdir); raise
            if out:
                S.log("%s: %d files of the addon left out: names or paths Windows doesn't take" % (name, len(out)))
        os.environ["AUTOPIPE_GMA_" + rec["item"]] = gdir
        rec["gma_dir"] = gdir

    if kind(src) == "bw" and rec.get("vpk") and not rec["vpk"].lower().endswith("_dir.vpk"):
        # Black Mesa Workshop map inside a single-file VPK ("oar_20.vpk"): the sky and rope tools read only *_dir.vpk, so the BSP alone
        # is copied out once into OUT\cache\bmws\<id>_<tag>\maps (never into a Steam folder); its materials stay in the VPK
        tag = hashlib.sha1(rec["stamp"].encode()).hexdigest()[:8]
        bdir = os.path.join(OUT, "cache", "bmws", "%s_%s_%s" % (rec["item"], name, tag))
        bsp = os.path.join(bdir, "maps", name + ".bsp")
        if not os.path.isfile(bsp):
            data = vpk_of(rec["vpk"]).read(rec["entry"])
            if sha_of(data) != sha:
                raise RuntimeError("the BSP in %s changed while running" % rec["vpk"])
            os.makedirs(os.path.dirname(bsp), exist_ok=True)
            open(bsp + ".tmp", "wb").write(data); os.replace(bsp + ".tmp", bsp)
        os.environ["AUTOPIPE_BMWS_" + rec["item"]] = bdir
        rec["bsp_copy"] = bsp

    halt = getattr(S.MM, "halt", lambda: None); mine = threading.Event()   # mine: set when nothing new may start

    def do(k, threads=1):
        """One step, in a thread of its own. -> (its note for the record, what went wrong or None)"""
        jobrun.MINE.threads = threads
        for attempt in (1, 2):
            if mine.is_set() or getattr(S.MM, "stop", False):
                raise order.Halted(k)
            if attempt == 2:   # once more with more memory (big maps), as hl2ep's runall
                ep.PY_MB, post.MB = 8192, 4096
            try:
                if k in dict(ep.STEPS):
                    out = dict(ep.STEPS)[k](key, name, root, d, lg); note = ""
                else:
                    if k == "skymerge":
                        pj = os.path.join(d, name + ".post.json")
                        PJ = json.load(open(pj)) if os.path.isfile(pj) else {}
                        PJ["line_before_sky"] = post.line_before_sky(key, name); json.dump(PJ, open(pj, "w"), indent=1)
                    out = dict(post.STEPS)[k](key, name, lgp); note = out[3]
                rc, s, peak = out[:3]
            except Exception as e:
                rc, s, peak, note = 99, 0, 0, "%r" % e
            r = {"rc": rc, "s": s, "peak_mb": peak, "note": str(note)[:200], "attempt": attempt}
            if rc == 0:
                return r, None
            if rc == jobrun.TOO_LONG:   # more memory doesn't help that
                return r, "step %s took too long and was stopped (log %s)" % (k, lg(k) if k in dict(ep.STEPS) else lgp(k))
        tail = " [vcheck: over budget, 700 MB]" if k == "check" and "over budget" in str(note) else ""   # vcheck's verdict is far in
        big = re.search(r"too big for the map drawer: [^'\"\]]*", str(note)) if k == "check" else None
        if big: tail += " [vcheck: %s]" % big.group(0)
        return r, "step %s failed: %s%s (log %s)" % (k, str(note)[:200], tail, lg(k) if k in dict(ep.STEPS) else lgp(k))

    took = getattr(S.MM, "seconds", lambda s: {k: 1 for k in s})(steps); ready = set(); t0 = time.time(); told = [None, 0]

    def tell(k):
        """The status line; written again when the minutes left change."""
        left = getattr(S.MM, "left", lambda *x: "")(rec, time.time() - t0)
        if len(S.adding_text(name) + left) > 100:   # the tab shows a hundred letters
            left = ""
        if (k, left) == told[0] and time.time() - told[1] < 20:
            return
        told[:] = (k, left), time.time()
        S.MM.status(S.status, "adding", (S.adding_text(name)[:-3] + left + "...") if left else S.adding_text(name), new=S.n_new, added=S.n_added, name=name, step=k, id=S.MM.now or "",
                    stepno=min(len(ready) + 1, len(steps)), steps=len(steps), pct=min(99, int(100 * sum(took[x] for x in ready) / (sum(took.values()) or 1))))

    def began(k, busy):
        if free_bytes(OUT) - est < MIN_FREE:
            raise RuntimeError(LOW)
        S.MM.check()   # taken back? then no further
        getattr(S.MM, "priority", lambda: None)()
        tell(busy[0])

    def ended(k, got):
        r, wrong = got
        rec["steps"][k] = r; ready.add(k); S.save()
        if wrong:
            S.MM.check()   # taken back while it ran: that is why it ended
            raise RuntimeError(wrong)

    def look():
        S.MM.check(); tell(told[0][0] if told[0] else steps[0])

    def stop():
        mine.set(); halt()

    def run(k):   # one alone
        began(k, [k]); ended(k, do(k, order.quarter()))

    def check():
        last = open(lgp("check"), encoding="utf-8", errors="replace").read().strip().split("\n")
        ck = json.loads(next(l for l in last if l.startswith("{")))
        probs = [p for p in ck["validator_problems"] if "normals not unit length" not in p]
        return ck, probs

    post.SOON = True
    order.run([k for k in steps if k != "preview"] + ["preview"], do, began, ended, look, stop, mb=order.MB_BIG if kind(src) in BM_KINDS else order.MB)   # the picture is asked for by nobody but the menu
    post.settle(key, name)
    ck, probs = check()
    if probs and any("finite" in p or "nan" in p.lower() for p in probs):   # a rope with NaN points (as ep1_c17_02a): repair, merge again
        rg = os.path.join(OUT, "ropes", *key.split("/"), name, name + "_ropes.glb")
        if os.path.isfile(rg):
            S.log("%s: NaN in the ropes; repairing them (ropes_nonan.py) and merging again" % name)
            jobrun.run([ep.PY, "-I", "-B", os.path.join(AP, "ropes_nonan.py"), rg], lgp("nonan"), 2048, cwd=AP)
            for k in ("ropemerge", "skymerge", "parts", "cutouts", "look", "grass", "lights", "living", "floor", "nav", "steps", "chunks", "check"):
                run(k)
            post.settle(key, name); ck, probs = check()
    vn = ck["vodka"]["gpu_mb_vodka"]
    if probs:
        raise RuntimeError("the final glb has problems: %s" % probs[:3])
    if vn >= 700:
        raise RuntimeError("too big for Vodka: %.1f MB on the card (700 at most)" % vn)
    I = json.load(open(os.path.join(d, name + ".ep.json")))
    if not I.get("start"):
        raise RuntimeError("no player start in the map: nowhere to put you")
    a, s, z = I["at"], I["start"], I["size_m"]
    glb = ck["glb"]
    rec["outputs"].update(glb=glb, pic=I["picture"], gpu_mb=vn)
    lname = rec.get("list_name") or name   # a remake of a map that is listed already: its own name (suffix)
    return lambda chap: "map %s|%s|%s|-|%s|%.1f|%.1f %.1f %.2f|%.2f %.2f %.2f %s|-|0|%d %d %d" % (
        lname, chap, glb, I["picture"], vn, a[0], a[1], a[2], s[0], s[1], s[2], "%g" % s[3], z[0], z[1], z[2])


# ---------------------------------------------------------------- main
def dirs_env(a):
    """Where the player's games are, for the converter's children (also used by refresh.py). -> Half-Life 2's folder, its Workshop folder"""
    root = getattr(a, "steam_root", STEAM)
    os.environ["RYKERS_STEAM"] = os.path.abspath(root)   # goldmount looks for the games' editor files there
    a.libs = libraries(root)
    # HL2 and its Workshop live in the library HL2 is installed in
    L = next((L for L in a.libs if os.path.isdir(os.path.join(L, "steamapps", "common", "Half-Life 2"))), root)
    hl2, ws220 = os.path.join(L, "steamapps", "common", "Half-Life 2"), os.path.join(L, "steamapps", "workshop", "content", "220")
    os.environ["AUTOPIPE_HL2"], os.environ["AUTOPIPE_WS220"] = hl2, ws220
    a.gdirs = [] if getattr(a, "no_gmod", False) else gmod_dirs(a.libs)
    os.environ["AUTOPIPE_GMOD"] = os.pathsep.join(a.gdirs)
    os.environ["AUTOPIPE_GMA"] = os.path.join(OUT, "cache", "gma")
    a.bms, a.ws362890 = (None, None) if getattr(a, "no_bms", False) else bm_root(a.libs)
    if a.bms:
        os.environ["AUTOPIPE_BMS"], os.environ["AUTOPIPE_WS362890"] = a.bms, a.ws362890
    sys.path.insert(2, AP)
    global maps_draft
    import maps_draft
    return hl2, ws220


def drive():
    return os.path.splitdrive(os.path.abspath(OUT))[0] or "the disk"


def low_text():
    return "No room for more maps: %s must keep %s free. Make some room, then open this tab again" % (drive(), GB)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dry-run", action="store_true", help="list what it would do; writes nothing")
    ap.add_argument("--out", default=None, help="the mesh folder: maps, maps.txt and the state go there")
    ap.add_argument("--idle", action="store_true", help="idle priority for this run and its children (the game starts it so)")
    ap.add_argument("--steam-root", default=STEAM, help="Steam folder to scan (read only); default " + STEAM)
    ap.add_argument("--maps-txt", default=None, help="default: OUT\\hl2\\maps.txt")
    ap.add_argument("--mesh-root", default=None, help="the folder maps.txt's file names are under (default: two up from maps.txt)")
    ap.add_argument("--state-dir", default=None, help="default: OUT")
    ap.add_argument("--spots", default=None, help="spots registry to use (default OUT\\cache\\work\\spots.json)")
    ap.add_argument("--max-maps", type=int, default=0, help="convert at most this many this run (0: all)")
    ap.add_argument("--retry-failed", action="store_true")
    ap.add_argument("--no-gmod", action="store_true", help="leave Garry's Mod out of this run")
    ap.add_argument("--no-bms", action="store_true", help="leave Black Mesa (its maps, Route To Evacuation, its Workshop) out")
    ap.add_argument("--no-gold", action="store_true", help="leave GoldSource games (every folder with liblist.gam) out")
    ap.add_argument("--folder", action="append", default=[], help="a GoldSource game or mod that isn't on Steam (as folder= in mounter.txt)")
    ap.add_argument("--get-game", default="", help="make every map of these GoldSource games, one after the other (keys as in automount.log)")
    ap.add_argument("--gold-gb", type=float, default=None, help="--get-game stops at this many GB of GoldSource maps (as gold_gb= in mounter.txt)")
    ap.add_argument("--bw-items", type=int, default=2, help="Black Mesa Workshop: convert the maps of at most this many items per run "
                    "(default 2, 0: all); the rest wait for the next run")
    ap.add_argument("--tidy", action="store_true", help="delete the in-between files of every listed auto map (with --dry-run: "
                    "only say how much); the run itself does it after each map it adds")
    ap.add_argument("--list", action="store_true", help="only write the catalogue (catalog.txt) of every mountable map; makes nothing")
    ap.add_argument("--get", default="", help="make these maps (ids as in catalog.txt, comma between)")
    ap.add_argument("--first", default="", help="make these maps next, before the others that wait")
    ap.add_argument("--remove", default="", help="delete what was made for these maps (their places are remembered)")
    ap.add_argument("--cancel", default="", help="take these out of the queue, or stop the one being made (* for all)")
    ap.add_argument("--all", action="store_true", help="make every new map, not only the picked ones (the way it was before 22 Dec)")
    ap.add_argument("--only", default="", help="convert only these map ids this run (src:name, comma between); the rest wait")
    ap.add_argument("--gw-items", type=int, default=0, help="GMod Workshop: convert the maps of at most this many addons per run, "
                    "smallest first (default 10, 0: all); the rest wait for the next run (the game starts one each time Sandbox starts)")
    ap.add_argument("--grass", type=int, default=None, help="grass and other detail props of a map: how many of a hundred (0: none; default 100, or RYKERS_GRASS)")
    a = ap.parse_args(argv)
    global OUT
    if a.out:
        OUT = os.path.abspath(a.out)
    else:
        OUT = os.environ.get("RYKERS_MAPS_OUT") or os.path.join(HERE, "out")
    os.environ["RYKERS_MAPS_OUT"] = OUT
    a.maps_txt = os.path.abspath(a.maps_txt or os.path.join(OUT, "hl2", "maps.txt"))
    a.state_dir = os.path.abspath(a.state_dir or OUT)
    if a.grass is not None:
        os.environ["RYKERS_GRASS"] = str(min(100, max(0, a.grass)))
    if a.idle:
        K32.SetPriorityClass(K32.GetCurrentProcess(), 0x40)
        os.environ["AUTOPIPE_IDLE"] = "1"
    else:
        K32.SetPriorityClass(K32.GetCurrentProcess(), 0x4000)
    a.steam_root = os.path.abspath(a.steam_root)
    hl2, ws220 = dirs_env(a)
    if a.spots:
        os.environ["AUTOPIPE_SPOTS"] = os.path.abspath(a.spots)
    else:
        os.environ["AUTOPIPE_SPOTS"] = os.path.join(OUT, "cache", "work", "spots.json")
    if "spots" in sys.modules:
        sys.modules["spots"].REG = os.environ["AUTOPIPE_SPOTS"]
    a.gold = goldgames.settings()
    a.gold["on"] = a.gold["on"] and not a.no_gold
    a.gold["folders"] += a.folder
    a.gold["now"] = [goldgames.slug(x) for x in a.get_game.split(",") if x.strip()]
    a.gold["gb"] = a.gold["gb"] if a.gold_gb is None else a.gold_gb
    import jobrun
    jobrun.cap_self(MAIN_MB)
    a.maps_txt = os.path.abspath(a.maps_txt)
    if not os.path.isfile(a.maps_txt) and not a.dry_run:   # the first run on this PC: an empty list
        os.makedirs(os.path.dirname(a.maps_txt), exist_ok=True)
        open(a.maps_txt, "w", encoding="ascii", newline="\n").write("RYKERS MAPS 1\ngame hl2 Half-Life 2\n")
    mesh_root = os.path.abspath(a.mesh_root or os.path.dirname(os.path.dirname(a.maps_txt)))
    if not a.dry_run:
        os.makedirs(a.state_dir, exist_ok=True)
    asked = False
    for action in mapman.ACTIONS:   # each is a request file, taken by whichever run is going
        ids = [x.strip().lower() for x in getattr(a, action).split(",") if x.strip()]
        bad = [x for x in ids if not mapman.ID.match(x) and not (action == "cancel" and x == "*")]
        if bad:
            print("not a map id: %s" % ", ".join(bad)); return 2
        if ids and not a.dry_run:
            mapman.ask(a.state_dir, action, ids); asked = True
    if a.dry_run:
        try:
            S = State(a)
            return tidy_all(S, a, mesh_root) if a.tidy else run(S, a, hl2, ws220, mesh_root)
        except Exception as e:
            print("stopped by an error: %r\n%s" % (e, traceback.format_exc())); return 1
    while True:
        lock = mapman.Lock(os.path.join(os.path.abspath(a.state_dir), "automount.lock"), take_lock)
        if not lock.take():
            print("another automount run is going: %s" % ("it does it" if asked else "nothing to do")); return 0 if asked else 3
        S = None
        try:
            S = State(a)   # read only now: the last run may just have written it
            mend_list(S, a.maps_txt, mesh_root)
            rc = tidy_all(S, a, mesh_root) if a.tidy else run(S, a, hl2, ws220, mesh_root)
        except ListBusy:
            S.log("stopped: maps.txt is open in another program; nothing is lost, the next run goes on")
            S.status("stopped", "Another program has the list of maps open. Close it and open this tab again"); rc = 2
        except Exception as e:
            if S is not None:
                S.log("stopped by an error: %r\n%s" % (e, traceback.format_exc()))
                S.status("failed", "The map maker stopped because of an error. Open this tab again to try once more")
            else:
                print("stopped by an error: %r\n%s" % (e, traceback.format_exc()))
            rc = 1
        finally:
            lock.drop()
        if rc or a.tidy or S is None or not S.more():   # a click that came at the very end: looked for only after the lock is let go, so none is lost
            return rc
        a.list, a.gold["now"] = False, []


def run(S, a, hl2, ws220, mesh_root):
    t0 = time.time()
    S.log("run (%s): HL2 %s, Workshop %s, GMod %s, maps.txt %s, C: %.1f GB free" % (
        "dry run" if S.dry else "pid %d" % os.getpid(), hl2, ws220, "; ".join(a.gdirs) or "off", a.maps_txt, free_bytes(OUT) / 1e9))
    MM = S.MM = mapman.Manager(S, a, mesh_root, globals())
    # a map somebody picked: made at once from what the last full look noted, if its own file is unchanged; the full look comes after it
    plain_run = not (S.dry or a.list or a.all or a.only or a.max_maps or a.gw_items or a.retry_failed or getattr(a, "no_quick", False))
    MM.quick = MM.quick_picks() if plain_run else []
    if not S.dry:
        MM.priority()
    if MM.quick:
        found, items, ws_ok, gitems, gm_ok, bitems, bw_ok = MM.noted(), {}, False, {}, False, {}, False
        S.log("picked: %s: no full look before it" % " ".join(MM.quick))
    else:
        S.status("scan", getattr(a, "said", "") or "Looking for new maps...")
        found, items, ws_ok = scan(hl2, ws220, S.log)
        gitems, gm_ok = scan_gmod(S, a.libs, a.gdirs, found) if a.gdirs else ({}, False)
        bitems, bw_ok = scan_bm(S, a.bms, a.ws362890, found) if a.bms else ({}, False)
    MM.found = found
    if not S.dry:
        MM.leftovers()
        MM.stopped_half_way()
        if not a.list:
            MM.take()   # removals first: what follows reads the list as it is after them
    global GOLD
    GOLD = goldgames.Result()
    if a.gold["on"] and not MM.quick:
        here = {m for m, r in S.man["maps"].items() if r.get("status") in ("listed", "added")}
        try:
            GOLD = goldgames.scan(S, a.libs, a.gold["folders"], found, here)
            if not S.dry:
                GOLD.write_names(os.path.join(S.dir, "gold_names.txt"), replace)
        except Exception as e:   # the other games' maps come all the same
            S.log("GoldSource: stopped by an error: %r\n%s" % (e, traceback.format_exc()))
            for m in [m for m in found if kind(found[m]["src"]) == "gs"]:
                del found[m]
    MM.gold = GOLD
    if not S.dry and not a.list and not MM.quick:
        MM.gold_picks(a.gold)
    S.more = lambda: bool(MM.quick) or MM.pending() or any(x not in MM.tried for x in MM.J["picks"])
    if a.list:   # what was clicked meanwhile is done by the next round, a plain run
        S.more = MM.pending
    text = open(a.maps_txt, encoding="ascii").read() if os.path.isfile(a.maps_txt) else "RYKERS MAPS 1\ngame hl2 Half-Life 2\n"
    lines, listed = parse(text)
    M = S.man["maps"]
    plan = {"adopt_episodes": [], "listed": [], "skipped": [], "new": [], "changed_auto": [], "changed_hand": [], "failed_before": [],
            "unreadable": [], "remove": [], "name_taken": [], "duplicate": [], "renamed": [], "queued": [], "remove_skip": [], "remove_dup": []}
    order = sorted(found, key=lambda m: (RANK[kind(found[m]["src"])], m))
    cands = []
    # 1. what each map found is (in the order of which copy is kept)
    for mid in order:
        r = found[mid]
        rec = M.get(mid, {})
        why = skip_why(r["src"], r["name"], r["size"] if r["size"] is not None else 1)
        if why:
            M[mid] = dict(rec, **{k: r[k] for k in ("src", "name", "source", "size", "mtime", "stamp")}, status="skipped", note=why)
            ln = rec.get("list_name") or r["name"]
            L = listed.get(ln)
            if L and rec.get("line_by") == "auto" and rec.get("outputs", {}).get("glb") == L["draw"]:   # we added it before: out
                plan["remove_skip"].append(ln)
                M[mid].update(line_by=None, note=why + "; its line was taken out, its files kept")
            plan["skipped"].append(mid); continue
        if kind(r["src"]) == "gs":
            rec["list_name"] = rec.get("list_name") if rec.get("list_name") and rec.get("line_by") == "auto" else r["as"]
            rec["gold"] = r["gold"]
            if r.get("bad"):
                M[mid] = dict(rec, **{k: r[k] for k in ("src", "name", "source", "size", "mtime", "stamp", "title", "chap_key", "game")})
                if r["as"] not in listed:   # one that was made before the file broke stays
                    M[mid].update(status="failed", error=r["bad"])
                if mid in MM.J["picks"]:
                    MM.note = "%s can't be made: %s" % (r["as"], r["bad"]); MM.done(mid)
                plan["failed_before"].append(mid); continue
        same = rec.get("stamp") == r["stamp"] and rec.get("sha") and rec.get("geo") is not None
        picked = (a.all and kind(r["src"]) != "gs") or mid in MM.J["picks"]
        if not picked:   # nothing is read of a map nobody asked for: only its name, size and date go in the catalogue
            L = listed.get(rec.get("list_name") or r["name"])
            if not L or not (owns(L, r) or rec.get("outputs", {}).get("glb") == L["draw"]):
                st = rec.get("status") if rec.get("status") in ("failed", "duplicate", "name taken") and same else "available"
                M[mid] = dict(rec, **{k: r[k] for k in ("src", "name", "source", "size", "mtime", "stamp")}, status=st)
                if r["size"] is None:
                    M[mid]["size"] = rec.get("size")
                if not same:
                    M[mid].pop("sha", None); M[mid].pop("geo", None)
                for k in ("item", "entry", "gma", "title", "vpk", "game", "chap_key"):
                    if r.get(k):
                        M[mid][k] = r[k]
                continue
            if rec.get("sha") and not same and rec.get("newer") == r["stamp"]:
                plan["listed"].append(mid); continue   # known: the game has a newer one of a map that is here
        if same:
            sha, geo = rec["sha"], rec["geo"]
            if r["size"] is None:
                r["size"] = rec.get("size")
        else:
            try:
                sha, geo = bsp_hashes(r)
            except Exception as e:   # half downloaded, damaged, or Steam is at it: only this map waits. Its old stamp stays, so it is read again next time
                S.log("%s can't be read (%r): left out this time: %s" % (mid, e, r["source"]))
                L = listed.get(rec.get("list_name") or r["name"])
                if L and rec.get("sha") and (rec.get("outputs", {}).get("glb") == L["draw"] or owns(L, r)):   # what was made of it before stays
                    M[mid] = dict(rec, note="it changed since, but can't be read: %s" % repr(e)[:200]); plan["listed"].append(mid)
                else:
                    M[mid] = dict(rec, **{k: r[k] for k in ("src", "name", "source", "size", "mtime")}, status="unreadable", error=repr(e)[:400])
                    for k in ("sha", "geo", "stamp", "why"):
                        M[mid].pop(k, None)
                plan["unreadable"].append(mid); continue
        if rec.get("status") == "converting" and not rec.get("tries"):   # from before tries were counted
            rec = dict(rec, tries=1)
        changed = bool(rec.get("sha")) and rec["sha"] != sha
        base = dict(rec, **{k: r[k] for k in ("src", "name", "source", "size", "mtime", "stamp")}, sha=sha, geo=geo)
        for k in ("item", "entry", "gma", "title", "vpk", "game", "chap_key"):
            if r.get(k):
                base[k] = r[k]
        if changed:
            base.pop("tries", None)
        ln = rec.get("list_name") or r["name"]
        L = listed.get(ln)
        mine = bool(L) and rec.get("line_by") == "auto" and rec.get("outputs", {}).get("glb") == L["draw"]
        if L and not mine and owns(L, r):   # its line was made by hand (or adopted): kept as it is
            M[mid] = dict(base, status="listed", line_by=rec.get("line_by") or "hand", outputs={"glb": L["draw"], "pic": L["pic"]})
            if changed:
                M[mid]["note"] = "the map changed since it was listed; its line was made by hand, so it is kept as it is"
                plan["changed_hand"].append(mid)
            else:
                plan["listed"].append(mid)
            continue
        if mine:
            if not picked and changed:   # it stays as it is until it is picked again
                M[mid] = dict(rec, newer=r["stamp"]); plan["listed"].append(mid)
            elif not picked and not os.path.isfile(os.path.join(mesh_root, L["draw"])):
                plan["listed"].append(mid)
            elif changed or not os.path.isfile(os.path.join(mesh_root, L["draw"])):
                M[mid] = dict(base, status="to convert", why="changed" if changed else "its files are gone"); plan["changed_auto"].append(mid)
            else:
                M[mid] = dict(base, status="listed"); plan["listed"].append(mid)
            continue
        if rec.get("status") == "failed" and rec.get("sha") == sha and not a.retry_failed and mid not in MM.J["picks"] and LOW not in (rec.get("error") or ""):
            M[mid] = dict(base, status="failed"); plan["failed_before"].append(mid); continue
        if rec.get("status") == "failed":
            MM.dropped(rec)   # the try before: its half-made files go
        M[mid] = dict(base, status="to convert", why="new"); M[mid].pop("note", None); cands.append(mid)
    # 2. no copies: a map whose BSP (sha256) or shape (brush/face lumps) is the same as a listed one is not added again.
    #    The copy kept: the one listed already, else HL2 > Lost Coast > episodes > HL2 Workshop > GMod > GMod Workshop.
    owners, dup_in_list = {}, []
    lname = lambda mid: M[mid].get("list_name") or M[mid]["name"]
    for mid in order:
        if mid in plan["listed"] or mid in plan["changed_hand"] or mid in plan["changed_auto"]:
            for h in (M[mid]["sha"], M[mid].get("geo")):
                if not h:
                    continue
                o = owners.get(h)
                if o and o != mid:
                    exact = h == M[mid]["sha"]
                    out = exact and M[mid].get("line_by") == "auto"
                    dup_in_list.append((mid, o, exact, out))
                    if out:
                        plan["remove_dup"].append(lname(mid))
                        M[mid].update(status="duplicate", line_by=None, note="the same BSP as %s (%s): its line was taken out, "
                                      "its files kept" % (o, lname(o)))
                    break
                owners.setdefault(h, mid)
    for mid, o, exact, out in dup_in_list:
        S.log("already in maps.txt twice: %s (%s) is %s %s (%s)%s" % (mid, lname(mid), "the same BSP as" if exact else "the same shape as",
              o, lname(o), "; its auto line is taken out" if out else "; both kept (a hand line, or not the same bytes)"))
    taken = set(listed) - set(plan["remove_skip"]) - set(plan["remove_dup"])
    for mid in sorted(cands, key=lambda m: (RANK[kind(found[m]["src"])], m)):
        r = M[mid]
        o = owners.get(r["sha"]) or (owners.get(r["geo"]) if r.get("geo") else None)
        if o:
            M[mid] = dict(r, status="duplicate", twin=o, note="the same map as %s (listed as %s): not added again" % (o, lname(o)))
            M[mid].pop("why", None); plan["duplicate"].append(mid); continue
        nm, want = r["name"], r.get("list_name") or r["name"]
        if want in taken or (kind(r["src"]) in ("gm", "gw") and nm + "_hl2" in taken):   # the same name, other content: a remake
            want = next((c for c in (nm + SUFFIX[kind(r["src"])], nm + SUFFIX[kind(r["src"])] + "_" + (r.get("item") or "2"))
                         if maps_draft.word(c) and c not in taken), None)
            if not want:
                M[mid] = dict(r, status="name taken", note="its name and the remake names are taken in maps.txt")
                plan["name_taken"].append(mid); continue
        if want != nm:
            M[mid]["list_name"] = want; plan["renamed"].append("%s->%s" % (mid, want))
        else:
            M[mid].pop("list_name", None)
        taken.add(want)
        for h in (r["sha"], r.get("geo")):
            if h:
                owners.setdefault(h, mid)
        plan["new"].append(mid)
    # 3. Episode One / Two: hl2ep made them by hand (maps.txt.episodes): taken as they are when maps.txt has neither chapter yet
    blk = None
    if a.all and not any(l.startswith("chapter ep1 ") or l.startswith("chapter ep2 ") for l in lines):
        blk = episodes_blocks(a.maps_txt + ".episodes")
        if blk:
            names = [l[4:].split("|")[0] for l in blk if l.startswith("map ")]
            for mid in plan["new"][:]:
                r = M[mid]
                if r["src"] in ("ep1", "ep2") and r["name"] in names:
                    plan["new"].remove(mid); plan["adopt_episodes"].append(mid)
                    line = next(l for l in blk if l.startswith("map %s|" % r["name"]))
                    f = line[4:].split("|")
                    M[mid] = dict(r, status="listed", line_by="episodes", outputs={"glb": f[2], "pic": f[4]})
                    M[mid].pop("why", None)
            if not plan["adopt_episodes"]:
                blk = None
    # 4. Workshop maps (HL2 or GMod) whose item is gone (or no longer has that map): their lines go, their files stay
    present = {}
    for mid, r in found.items():
        present.setdefault(r["src"], set()).add(M[mid].get("list_name") or r["name"])
    for name, L in listed.items():
        ls = line_src(L["draw"])
        if ls.startswith("ws") and ws_ok:
            st = items.get(ls[2:])
        elif ls.startswith("gw") and gm_ok:
            st = gitems.get(ls[2:])
        elif ls.startswith("bw") and ls[2:].isdigit() and bw_ok:
            st = bitems.get(ls[2:])
        else:
            continue
        if st is None or (st == "ok" and name not in present.get(ls, ())):
            plan["remove"].append(name)
            for mid, r in M.items():
                if (r.get("list_name") or r.get("name")) == name and r.get("src") == ls:
                    r.update(status="removed", note="Workshop item %s is gone: its line was taken out, its files kept" % ls[2:])
    if not ws_ok:
        S.log("no Workshop folder at %s: no Workshop line is taken out" % ws220)
    # a game in a Black Mesa Workshop item (Blue Shift) first, in game order (the user waits for it); then smallest first; Black Mesa
    # after the others, in game order (its chapters fill in order)
    todo = sorted(plan["new"] + plan["changed_auto"], key=lambda m: (-1, found[m]["src"], found[m]["name"]) if found[m].get("chap_key")
                  else (0, found[m]["size"] or 0, m) if kind(found[m]["src"]) not in BM_KINDS
                  else (1, RANK[kind(found[m]["src"])], found[m]["src"], found[m]["name"]))
    # what a run ended at before (switched off, or the map itself took it down): twice, and the others go first; five times, and it is given up
    for m in [m for m in todo if M[m].get("tries", 0) >= 5 and not a.retry_failed]:
        todo.remove(m); plan["new" if m in plan["new"] else "changed_auto"].remove(m); plan["failed_before"].append(m)
        M[m].update(status="failed", error="the mounter ended %d times while it was at this map" % M[m].pop("tries"))
        S.log("FAILED %s: %s" % (m, M[m]["error"]))
    todo.sort(key=lambda m: M[m].get("tries", 0) >= 2)
    if a.gw_items:   # GMod Workshop: the maps of the N smallest addons now, the rest next run
        tot, newest = {}, {}
        for m in todo:
            if found[m]["src"].startswith("gw"):
                tot[found[m]["src"]] = tot.get(found[m]["src"], 0) + (found[m]["size"] or 0)
                newest[found[m]["src"]] = max(newest.get(found[m]["src"], 0), found[m].get("mtime") or 0)
        # the newest downloads first (what the user just subscribed to), then the smallest
        keep = set(sorted(tot, key=lambda g: (-newest[g], tot[g], g))[:a.gw_items])
        plan["queued"] = [m for m in todo if found[m]["src"].startswith("gw") and found[m]["src"] not in keep]
        todo = [m for m in todo if m not in plan["queued"]]
    if a.bw_items:   # Black Mesa Workshop: the maps of the first N items now (item order), the rest next run
        keep = sorted({found[m]["src"] for m in todo if kind(found[m]["src"]) == "bw" and not found[m].get("chap_key")})[:a.bw_items]
        q = [m for m in todo if kind(found[m]["src"]) == "bw" and not found[m].get("chap_key") and found[m]["src"] not in keep]
        plan["queued"] += q
        todo = [m for m in todo if m not in q]
    if a.only:
        want = set(x.strip() for x in a.only.split(",") if x.strip())
        plan["queued"] += [m for m in todo if m not in want]
        todo = [m for m in todo if m in want]
    if a.list:
        todo = []
    elif not a.all:   # only what was picked, in the order of the clicks; a whole game that is made in the background after them
        todo = sorted((m for m in todo if m in MM.J["picks"]), key=lambda m: (m in MM.J["slow"], MM.J["picks"].index(m)))
        if MM.quick:   # the others, and what a pick needs that isn't made, are for the full look
            todo = [m for m in todo if m in MM.quick]
        else:
            MM.settle(todo, plan)
    if a.max_maps:
        plan["queued"] += todo[a.max_maps:]
        todo = todo[:a.max_maps]
    S.log("found %d maps: %d listed, %d adopt (episodes), %d new, %d changed (auto lines), %d changed (hand lines kept), %d skipped, "
          "%d failed before, %d name taken, %d duplicates (not added), %d lines to remove (%d item gone, %d not playable, %d copies)" % (
          len(found), len(plan["listed"]), len(plan["adopt_episodes"]), len(plan["new"]), len(plan["changed_auto"]),
          len(plan["changed_hand"]), len(plan["skipped"]), len(plan["failed_before"]), len(plan["name_taken"]), len(plan["duplicate"]),
          len(plan["remove"]) + len(plan["remove_skip"]) + len(plan["remove_dup"]), len(plan["remove"]), len(plan["remove_skip"]),
          len(plan["remove_dup"])))
    by = {}
    for m in plan["new"]:
        by[kind(found[m]["src"])] = by.get(kind(found[m]["src"]), 0) + 1
    if by:
        S.log("  new by source: %s" % ", ".join("%s %d" % (k, v) for k, v in sorted(by.items(), key=lambda x: RANK[x[0]])))
    for k in ("adopt_episodes", "new", "changed_auto", "changed_hand", "failed_before", "unreadable", "name_taken", "renamed"):
        if plan[k]:
            S.log("  %s: %s" % (k, " ".join(plan[k])))
    for m in plan["duplicate"]:
        S.log("  duplicate (not added): %s = %s" % (m, M[m]["note"]))
    if plan["remove"]:
        S.log("  remove (item gone): %s" % " ".join(plan["remove"]))
    if plan["remove_skip"]:
        S.log("  remove (not a playable map; files kept): %s" % " ".join(plan["remove_skip"]))
    if plan["remove_dup"]:
        S.log("  remove (a copy of a listed map; files kept): %s" % " ".join(plan["remove_dup"]))
    if plan["queued"]:
        S.log("  queued for the next run (%d): %s" % (len(plan["queued"]), " ".join(plan["queued"])))
        for m in plan["queued"]:
            M[m]["note"] = "queued: waits for the next run"
    S.save()
    # 5. the list without converting: episodes taken in, gone Workshop maps, non-maps and copies out
    new_lines = list(lines)
    for name in plan["remove"] + plan["remove_skip"] + plan["remove_dup"]:
        new_lines = remove_map(new_lines, name)
    if blk:
        while new_lines and new_lines[-1] == "":
            new_lines.pop()
        new_lines += [""] + blk
    room = MAX_MAPS - len(maps_draft.read(join(new_lines))["maps"])
    if S.dry:
        if new_lines != lines:
            bad = check_text(join(new_lines), mesh_root, text)
            r = maps_draft.read(join(new_lines))
            ep = a.maps_txt + ".episodes"
            same = os.path.isfile(ep) and open(ep, encoding="ascii").read() == join(new_lines)
            S.log("dry run: before converting, maps.txt would become %d maps in %d chapters, %d lines left out (check: %s)%s" % (
                len(r["maps"]), len(r["chapters"]), len(r["skipped"]), bad or "OK",
                "; byte for byte the same as maps.txt.episodes" if same else ""))
        S.log("dry run: would convert %d maps (%s)%s" % (len(todo), " ".join(todo) or "none",
              "" if (todo or new_lines != lines) else "; maps.txt stays as it is"))
        if len([m for m in todo if m not in plan["changed_auto"]]) > room:
            S.log("dry run: the Maps tab takes %d maps at most: room for %d more; the rest would wait" % (MAX_MAPS, room))
        return 0
    if new_lines != lines:
        if not write_list(S, a.maps_txt, join(new_lines), mesh_root, "episodes taken in / gone, non-map or copy lines out"):
            S.status("failed", "The new map couldn't be saved. Open the Rykers Mod app and press Fix"); return 1
    MM.catalog()
    if not todo and not MM.quick and MM.thumbs():
        MM.catalog()
    # 6. convert, one at a time; the list is written after each map
    S.n_new, S.n_added, failed, jumped = len(todo), 0, 0, False
    S.adding_text = lambda nm: "Adding %d new map%s (%s)..." % (S.n_new - S.n_added, "" if S.n_new - S.n_added == 1 else "s", nm)
    for n_done, mid in enumerate(todo):
        MM.take()
        if not a.all:   # one may have been moved to the front since
            if MM.front and MM.front in MM.J["picks"] and MM.front not in todo[n_done:]:
                S.log("%s goes first: the list is made anew" % MM.front)
                MM.front = None; jumped = True
                S.save()
                break
            at = {x: i for i, x in enumerate(MM.J["picks"])}   # a whole game that was clicked (slow) stays behind the single maps
            todo[n_done:] = sorted(todo[n_done:], key=lambda x: (x in MM.J["slow"], at.get(x, -1)))   # -1: taken back, passed over below
            mid = todo[n_done]
        if not a.all and mid not in MM.J["picks"]:   # taken back while it waited
            M[mid].update(status="available"); M[mid].pop("why", None); S.n_new -= 1; continue
        if mid in MM.J["slow"]:
            if any(p not in MM.J["slow"] and p not in MM.tried for p in MM.J["picks"]):
                break   # somebody clicked on a map: that one first (the next round), then on with the game
            full = MM.gold_full(a.gold["gb"])
            if full:
                S.log(full); MM.note = full; MM.tried.update(MM.J["slow"]); S.n_new -= len(todo) - n_done; break
        rec = M[mid]
        ln = rec.get("list_name") or rec["name"]
        cur = open(a.maps_txt, encoding="ascii").read()
        if ln not in parse(cur)[1] and len(maps_draft.read(cur)["maps"]) >= MAX_MAPS:
            rest = todo[n_done:]
            S.log("the Maps tab is full (%d maps): %d maps wait (%s)" % (MAX_MAPS, len(rest), " ".join(rest)))
            for m in rest:
                M[m]["note"] = "waits: the Maps tab holds %d maps at most" % MAX_MAPS
            break
        if free_bytes(OUT) < MIN_FREE + 1e9:
            S.log("stopped: %s is near %s free" % (drive(), GB)); S.status("stopped", low_text())
            S.save(); return 2
        t = time.time()
        S.log("converting %s (%s)%s" % (mid, rec["source"], " as " + ln if ln != rec["name"] else ""))
        rec["status"] = "converting"; rec["tries"] = rec.get("tries", 0) + 1; S.save()
        was = parse(cur)[1].get(ln, {}).get("draw", "")
        MM.begin(mid)
        try:
            try:
                line_fn = convert(S, rec, rec["sha"])
            except RuntimeError as e:   # Black Mesa: over 700 MB on the card: once more with its prop textures at 256 px (a new folder)
                if kind(rec["src"]) not in BM_KINDS or not ("too big for Vodka" in str(e) or "over budget" in str(e)):
                    raise
                S.log("%s: %s; trying again with prop textures at 256 px" % (mid, e))
                os.environ["AUTOPIPE_BM_PROPTEX"] = "256"
                try:
                    line_fn = convert(S, rec, rec["sha"])
                finally:
                    os.environ.pop("AUTOPIPE_BM_PROPTEX", None)
            cur = open(a.maps_txt, encoding="ascii").read()
            cl, cm = parse(cur)
            if ln in cm and kind(rec["src"]) == "gs":   # its new line where the old one stood, with the lines that lead to it
                nl = list(cl); nl[cm[ln]["i"]] = line_fn(cm[ln]["chap"])
            else:
                if ln in cm:   # an older line made by us: it goes, the new one comes
                    cl = remove_map(cl, ln)
                nl = MM.lines_for(mid, cl, rec["src"], ln, line_fn, found[mid] if kind(rec["src"]) == "gs" else
                                  (rec["chap_key"], rec.get("game") or rec["chap_key"]) if rec.get("chap_key") else None)
            if not write_list(S, a.maps_txt, join(nl), mesh_root, "added " + ln):
                raise RuntimeError("its line didn't pass the maps.txt check (see above)")
            rec.update(status="added", line_by="auto", added=now(), minutes=round((time.time() - t) / 60, 1), secs=round(time.time() - t))
            for k in ("why", "error", "note", "newer", "twin", "tries"):
                rec.pop(k, None)
            MM.came_back(mid, rec, ln)
            S.n_added += 1
            S.log("added %s in %.1f min: %s" % (ln, (time.time() - t) / 60, rec["outputs"].get("glb")))
            if kind(rec["src"]) == "gs":
                if rec.get("missing"):
                    MM.note = "%s: %s" % (ln, rec["missing"])
                if was.startswith("auto/gs"):   # the one it took the place of
                    MM.dropped({"outputs": {"root": "/".join(was.split("/")[:3])}})
            try:   # its in-between files go (about 1 GB for a Black Mesa map); a failure here leaves them, nothing else
                b = 0 if kind(rec["src"]) == "gs" else tidy_one(S, rec, mesh_root, rec["outputs"]["glb"], protected(a.maps_txt))
                if b:
                    S.log("  tidied %s: %.2f GB of in-between files deleted" % (ln, b / 1e9))
            except Exception as e:
                S.log("  tidy of %s didn't finish: %r" % (ln, e))
        except mapman.Cancelled:
            MM.end()
            rec.update(status="available"); rec.pop("why", None)
            MM.dropped(rec); rec.update(outputs={}, steps={})
            S.n_new -= 1
            S.log("stopped %s: you took it back" % mid)
        except ListBusy:   # the map is ready, only the list couldn't be changed: not "failed", its pick stays, the next run puts it in
            MM.end()
            rec.update(status="to convert", why="new", note="ready: waits for the list of maps, which another program had open", minutes=round((time.time() - t) / 60, 1))
            rec.pop("error", None)
            S.log("stopped at %s: it is made, but maps.txt is open in another program; it goes in at the next run" % mid)
            S.status("stopped", "%s is ready, but another program has the list of maps open. Close it and open this tab again" % ln); S.save(); return 2
        except Exception as e:
            MM.end()
            if LOW in str(e):   # the disk guard, not the map: it waits for the next run (not "failed"); this run stops
                rec.update(status="to convert", why="new", note="waits: %s was near %s free" % (drive(), GB), minutes=round((time.time() - t) / 60, 1))
                rec.pop("error", None); rec.pop("tries", None)
                MM.dropped(rec); rec["outputs"] = {}   # what was made of it goes: the disk is full
                S.log("stopped at %s: %s; it and the rest wait for the next run" % (mid, LOW))
                S.status("stopped", low_text()); S.save(); return 2
            failed += 1
            rec.update(status="failed", error=str(e)[:400], minutes=round((time.time() - t) / 60, 1))
            if kind(rec["src"]) == "gs":
                MM.dropped(rec); rec["outputs"] = {}
            rec.pop("tries", None)
            S.log("FAILED %s: %s" % (mid, e))
            MM.note = "%s couldn't be made: %s" % (ln, mapman.plain(str(e)))
            gd = rec.pop("gma_dir", None)   # its unpacked addon goes too, unless another map of it is still to come or was made from it
            if gd and not any(M[m].get("gma") == rec.get("gma") for m in todo[n_done + 1:]) and not any(x.get("gma_dir") == gd for x in M.values()):
                drop_gma(gd)
        MM.end(); MM.done(mid); S.save(); MM.catalog()
        trim_pictures()
    txt = ("%d new map%s added" % (S.n_added, "" if S.n_added == 1 else "s")) if S.n_added else "No new maps"
    if GOLD.news and not S.n_added and not failed:
        txt = GOLD.news
    if failed:
        txt += ", %d couldn't be added" % failed
    if plan["unreadable"]:
        txt += ", %d couldn't be read" % len(plan["unreadable"])
    if blk and not S.n_added:
        txt = "Episode One and Two added" + (", %d couldn't be added" % failed if failed else "")
    if MM.note and not a.all:
        txt = MM.note if not S.n_added else txt.split(",")[0] + (". " + MM.note if failed or "removed" not in MM.note else "")
    a.no_quick = bool(MM.quick) and not jumped and not any(m in MM.tried for m in MM.quick)   # nothing came of it: the full look decides
    if MM.quick:
        a.said = txt if txt != "No new maps" else getattr(a, "said", "")
        S.log("done in %.1f min: %s; now the full look" % ((time.time() - t0) / 60, txt)); return 0
    if txt == "No new maps" and getattr(a, "said", ""):
        txt = a.said
    a.said = ""
    S.status("done", txt, new=S.n_new, added=S.n_added, failed=failed)
    S.log("done in %.1f min: %s; C: %.1f GB free" % ((time.time() - t0) / 60, txt, free_bytes(OUT) / 1e9))
    return 0


maps_draft = None
GOLD = None   # goldgames.Result of this round
if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
