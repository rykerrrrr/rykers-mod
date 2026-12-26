"""mapman: the map manager's half of automount.py. The tab Maps shows every map that could be mounted; only the picked ones
are made. This file holds what automount.py needs for that:
  catalog.txt   (written here, read by maps: mapcat.h) every mountable map, ready or not, with its size on disk and its picture
  queue\\*.req   (written by the game or by --get/--remove/--cancel, read here) what was picked; one small file per click, renamed into
                place, so two programs never write the same file
  mapman.json   the picks still to do, the places of removed maps (never forgotten), sizes on disk, thumbnails looked for
  keep\\<name>\\  a removed map's own settings file (<map>.env.txt), put back when it is made again
  thumbs\\       a map's own thumbnail (from its addon), read, checked and written anew as a small PNG
All in the state folder (automount's --state-dir). See MAPMAN.md for the file formats.
Removing deletes only folders this converter made, under the mesh folder; never a link, never a folder another listed map uses,
never anything in Steam."""
import ctypes, json, math, os, re, shutil, struct, subprocess, threading, time, zlib

ID = re.compile(r"^(?:[a-z0-9]{1,24}|list):[a-z0-9_]{1,64}$")
ACTIONS = ("get", "first", "remove", "cancel")   # first: a pick that goes to the front of the list
MAX_REQ = 1 << 18        # bytes: a request file bigger than this isn't ours
THUMB_SECONDS = 25       # looking for thumbnails: at most this long per run, the rest next time
THUMB_SIDE = 256
GAME_NAME = {"hl2": "Half-Life 2"}


class Cancelled(Exception):
    pass


# ---------------------------------------------------------------- one run at a time
class Lock:
    """A named mutex (Windows lets go of it when a program dies, and only one can ever hold it), and automount's old lock file too, so an
    older copy of the mounter stays out as well. take_file: automount.take_lock."""

    def __init__(self, path, take_file):
        self.path, self.take_file, self.h = path, take_file, None
        self.K = ctypes.WinDLL("kernel32", use_last_error=True)
        self.K.CreateMutexW.restype = ctypes.c_void_p
        self.K.CreateMutexW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p]
        for f in (self.K.WaitForSingleObject, self.K.ReleaseMutex, self.K.CloseHandle):
            f.argtypes = [ctypes.c_void_p] + ([ctypes.c_uint32] if f is self.K.WaitForSingleObject else [])

    def take(self):
        import hashlib
        name = "Local\\RykersMounter_" + hashlib.sha1(os.path.normcase(os.path.abspath(self.path)).encode("utf-8")).hexdigest()[:20]
        h = self.K.CreateMutexW(None, 0, name)
        if not h:
            return False
        if self.K.WaitForSingleObject(h, 0) not in (0, 0x80):   # got it, or its last owner died
            self.K.CloseHandle(h)
            return False
        if not self.take_file(self.path):   # an older mounter (no mutex) is at work
            self.K.ReleaseMutex(h); self.K.CloseHandle(h)
            return False
        self.h = h
        return True

    def drop(self):
        if not self.h:
            return
        try:
            os.remove(self.path)
        except OSError:
            pass
        self.K.ReleaseMutex(self.h); self.K.CloseHandle(self.h)
        self.h = None


# ---------------------------------------------------------------- requests
def queue_dir(state_dir):
    return os.path.join(state_dir, "queue")


def ask(state_dir, action, ids):
    """One request file: "RYKERS QUEUE 1", then "<action> <id>" lines. Written beside and renamed, so a reader never sees half of one."""
    d = queue_dir(state_dir)
    os.makedirs(d, exist_ok=True)
    base = os.path.join(d, "%015d_%d" % (int(time.time() * 1000), os.getpid()))
    k = 0
    while os.path.exists("%s_%d.req" % (base, k)):
        k += 1
    with open("%s_%d.tmp" % (base, k), "w", encoding="ascii", newline="\n") as f:
        f.write("RYKERS QUEUE 1\n" + "".join("%s %s\n" % (action, i) for i in ids))
    os.replace("%s_%d.tmp" % (base, k), "%s_%d.req" % (base, k))


def read_requests(state_dir):
    """-> [(path, [(action, id)])], oldest first. A file that isn't one of ours gives an empty list (and is thrown away by the caller)."""
    d = queue_dir(state_dir)
    out = []
    if not os.path.isdir(d):
        return out
    for f in sorted(os.listdir(d)):
        if not f.endswith(".req"):
            continue
        p = os.path.join(d, f)
        todo = []
        try:
            if os.path.getsize(p) <= MAX_REQ:
                L = open(p, encoding="ascii", errors="replace").read().split("\n")
                if L[0].strip() == "RYKERS QUEUE 1":
                    for l in L[1:]:
                        w = l.split()
                        if len(w) == 2 and w[0] in ACTIONS and (ID.match(w[1]) or (w[0] == "cancel" and w[1] == "*")):
                            todo.append((w[0], w[1]))
        except OSError:
            continue   # the game is just writing it: next time
        out.append((p, todo))
    return out


# ---------------------------------------------------------------- pictures
def read_png(data, most=1024):
    """An 8-bit, not interlaced PNG -> (w, h, RGB bytes), else None. Read by our own code and written anew: a file out of somebody's addon
    never reaches the game's picture loader as it is."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    p, idat, pal, head = 8, b"", None, None
    while p + 8 <= len(data):
        n, kind = struct.unpack_from(">I4s", data, p)
        body = data[p + 8:p + 8 + n]
        if len(body) != n:
            return None
        if kind == b"IHDR":
            if n != 13:
                return None
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            pal = body
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
        p += 12 + n
    if not head:
        return None
    w, h, depth, colour, _, _, lace = head
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(colour)
    if not (0 < w <= most and 0 < h <= most) or depth != 8 or lace or not ch or (colour == 3 and not pal):
        return None
    row = w * ch
    want = (row + 1) * h
    raw = zlib.decompressobj().decompress(idat, want)
    if len(raw) != want:
        return None
    import numpy as np
    out = np.zeros((h, row), np.uint8)
    up = np.zeros(row, np.uint8)
    for y in range(h):
        f, line = raw[y * (row + 1)], np.frombuffer(raw, np.uint8, row, y * (row + 1) + 1)
        if f == 0:
            cur = line.copy()
        elif f == 1:   # left: a running sum for each channel
            cur = np.cumsum(line.reshape(w, ch), 0, dtype=np.uint32).astype(np.uint8).reshape(row)
        elif f == 2:
            cur = line + up
        elif f in (3, 4):
            c, u, l = bytearray(row), up.tolist(), line.tolist()
            for x in range(row):
                a = c[x - ch] if x >= ch else 0
                if f == 3:
                    c[x] = (l[x] + ((a + u[x]) >> 1)) & 255
                else:
                    b, d = u[x], (u[x - ch] if x >= ch else 0)
                    e = a + b - d
                    ea, eb, ed = abs(e - a), abs(e - b), abs(e - d)
                    c[x] = (l[x] + (a if ea <= eb and ea <= ed else b if eb <= ed else d)) & 255
            cur = np.frombuffer(bytes(c), np.uint8)
        else:
            return None
        out[y] = up = cur
    img = out.reshape(h, w, ch)
    if colour == 3:
        P = np.zeros((256, 3), np.uint8)
        k = min(256, len(pal) // 3)
        P[:k] = np.frombuffer(pal, np.uint8, k * 3).reshape(k, 3)
        img = P[img[:, :, 0]]
    elif colour in (0, 4):
        img = np.repeat(img[:, :, :1], 3, 2)
    return w, h, img[:, :, :3]


def write_png(path, img):
    import numpy as np
    h, w = img.shape[:2]
    colour = {3: 2, 4: 6}[img.shape[2]]
    raw = np.concatenate([np.zeros((h, 1), np.uint8), np.ascontiguousarray(img, np.uint8).reshape(h, -1)], 1).tobytes()

    def chunk(k, b):
        return struct.pack(">I", len(b)) + k + b + struct.pack(">I", zlib.crc32(k + b))
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, colour, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "wb") as f:
        f.write(data)
    os.replace(path + ".tmp", path)


def shrink(img, side=THUMB_SIDE):   # area average by whole steps, then nearest
    import numpy as np
    h, w = img.shape[:2]
    s = side / max(w, h)
    if s >= 1:
        return img
    nw, nh = max(1, round(w * s)), max(1, round(h * s))
    fx, fy = max(1, w // nw), max(1, h // nh)
    a = img[:(h // fy) * fy, :(w // fx) * fx].astype(np.float32).reshape(h // fy, fy, w // fx, fx, -1).mean((1, 3))
    return a[(np.arange(nh) * a.shape[0] / nh).astype(int)][:, (np.arange(nw) * a.shape[1] / nw).astype(int)].astype(np.uint8)


# ---------------------------------------------------------------- words for the player
def plain(err):
    e = (err or "").lower()
    if e.startswith("the map file is broken") or "converter isn't here" in e:   # goldgames.py: plain words already
        return err
    m = re.search(r"under (\d+) gb free", e)
    if m:
        return "not enough room on the disk (%s GB must stay free)" % m.group(1)
    if "too big for vodka" in e or "over budget" in e:
        return "it is too big for the graphics card part"
    if "too big for the map drawer" in e:   # drawlimits.py: more corners, pictures... than the drawer takes
        return "it is too big to be drawn"
    if "no player start" in e:
        return "it has no place to start"
    if "memory" in e:
        return "it needs too much memory"
    m = re.search(r"step (\w+) failed", e)
    if m and m.group(1) == "world":
        return "this map can't be read yet"
    if m:
        return "part of it can't be read yet"   # which step: in the log. Trying again helps only after an update
    return "the map maker stopped with an error" if e else ""


def clean(s, most=60):
    s = "".join(c if 32 <= ord(c) < 127 and c != "|" else " " for c in (s or ""))
    return re.sub(r" +", " ", s).strip()[:most].strip()


def _finite(v):
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        return False
    try:
        return math.isfinite(v)
    except (OverflowError, TypeError, ValueError):
        return False


def _str_list(v):
    return isinstance(v, list) and all(isinstance(x, str) for x in v)


def _kept_ok(v):
    if not isinstance(v, dict):
        return False
    if not all(isinstance(v.get(k), str) for k in ("name", "line", "when")):
        return False
    if "sha" in v and v["sha"] is not None and not isinstance(v["sha"], str):
        return False
    if not all(_str_list(v.get(k)) for k in ("before", "chapters", "links", "incoming")):
        return False
    ch = v.get("chapter")
    return isinstance(ch, list) and len(ch) == 2 and all(isinstance(x, str) for x in ch)


def _mapman_ok(J):
    if not isinstance(J, dict):
        return False
    if "version" in J and (isinstance(J["version"], bool) or not isinstance(J["version"], int)):
        return False
    for k in ("picks", "leftover", "slow", "gold_asked"):
        if k in J and not _str_list(J[k]):
            return False
    if "kept" in J:
        if not isinstance(J["kept"], dict) or not all(isinstance(k, str) and _kept_ok(v) for k, v in J["kept"].items()):
            return False
    if "sizes" in J:
        if not isinstance(J["sizes"], dict):
            return False
        for k, v in J["sizes"].items():
            if not isinstance(k, str) or not isinstance(v, dict) or not isinstance(v.get("draw"), str) \
                    or not _finite(v.get("b")) or v["b"] < 0:
                return False
    if "thumbs" in J:
        if not isinstance(J["thumbs"], dict):
            return False
        for k, v in J["thumbs"].items():
            if not isinstance(k, str) or not isinstance(v, dict) or not isinstance(v.get("stamp"), str) \
                    or ("pic" in v and v["pic"] is not None and not isinstance(v["pic"], str)):
                return False
    return True


# ---------------------------------------------------------------- the manager
class Manager:
    """A = the automount module's globals (parse, remove_map, owns, ...). found: scan's result; none yet: requests can still be taken."""

    def __init__(self, S, a, mesh_root, A):
        self.S, self.a, self.root, self.A, self.found = S, a, os.path.abspath(mesh_root), A, {}
        self.path = os.path.join(S.dir, "mapman.json")
        self.J = {"version": 1}
        if os.path.isfile(self.path):
            bad = None
            try:
                if os.path.getsize(self.path) > (64 << 20):
                    bad = "too large"
                else:
                    with open(self.path, encoding="utf-8") as f:
                        J = json.load(f)
                    if not isinstance(J, dict):
                        bad = "not a JSON object"
                    elif not _mapman_ok(J):
                        bad = "an entry has the wrong type or is missing a field"
                    else:
                        self.J = J
            except (OSError, ValueError) as e:
                bad = repr(e)
            if bad is not None:   # broken: put aside, never thrown away (it holds places)
                if not S.dry:
                    try:
                        shutil.copyfile(self.path, self.path + ".broken")
                    except OSError:
                        pass
                S.log("mapman.json can't be read (%s): kept as mapman.json.broken" % bad)
        for k, v in (("picks", []), ("kept", {}), ("sizes", {}), ("thumbs", {}), ("leftover", []), ("slow", []), ("gold_asked", [])):
            self.J.setdefault(k, v)
        self.now, self.child, self.stop, self.lock = None, None, False, threading.Lock()
        self.children, self.own = [], None
        self.quick = []       # the picks of a round that looks at nothing else
        self.last = None      # what the status line said last, to write it again with a new queue
        self.tried = set()    # picks this program has dealt with
        self.front = None     # the pick that was moved to the front last
        self.note = ""
        self.gold = None      # goldgames.Result: the order and the chapters of GoldSource maps

    def gold_picks(self, g):
        """Whole GoldSource games, one after the other, in the order they are played: --get-game, or gold_all= in mounter.txt (asked for once:
        taking them back stays taken back). They wait behind every map that was clicked."""
        J, twin = self.J, self.gold.doubles
        J["picks"] = list(dict.fromkeys(m if m in self.found else twin.get(m, m) for m in J["picks"]))   # picked under its other game's name
        listed = self.A["parse"](self.text())[1]
        for key in g["now"] + [k for k in g["all"] if k not in J["gold_asked"]]:
            ids = self.gold.ids(key, self.found)
            if not ids:
                self.S.log("GoldSource: no game %s here (known: %s)" % (key, ", ".join(x.key for x in self.gold.games))); continue
            new = [m for m in ids if m not in J["picks"] and self.found[m]["as"] not in listed]
            J["picks"] += new; J["slow"] += [m for m in new if m not in J["slow"]]
            if key not in J["gold_asked"]:
                J["gold_asked"].append(key)
            self.S.log("GoldSource: all of %s: %d maps to make" % (key, len(new)))
        J["slow"] = [m for m in J["slow"] if m in J["picks"]]
        self.save()

    def gold_full(self, gb):
        """The most disk space for whole games is used up -> what to say; else None. A clicked map isn't held back by it."""
        if gb <= 0:
            return None
        listed = self.A["parse"](self.text())[1]
        b = sum(self.size(n, L, listed) for n, L in listed.items() if L["draw"].startswith("auto/gs"))
        return "GoldSource maps take %.1f GB, the most you set is %g: the rest waits" % (b / 1e9, gb) if b >= gb * 1e9 else None

    def save(self):
        if self.S.dry:
            return
        tmp = self.path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(self.J, f, indent=1)
        self.A["replace"](tmp, self.path)

    # ---- requests
    def pending(self):
        return any(t for _, t in read_requests(self.S.dir))

    def take(self):
        """The waiting requests: picks go in the list, cancels out of it, removals are done now (never while a step of the converter runs)."""
        gone = []
        for p, todo in read_requests(self.S.dir):
            for action, mid in todo:
                if action == "first":   # the one that is being made is finished first
                    self.tried.discard(mid)
                    self.J["slow"] = [x for x in self.J["slow"] if x != mid]
                    if mid != self.now:
                        self.front = mid
                        self.J["picks"] = [mid] + [x for x in self.J["picks"] if x != mid]
                elif action == "get":
                    self.tried.discard(mid)
                    self.J["slow"] = [x for x in self.J["slow"] if x != mid]   # clicked: no longer behind the others
                    if mid not in self.J["picks"]:
                        self.J["picks"].append(mid)
                elif action == "cancel":
                    self.J["picks"] = [] if mid == "*" else [x for x in self.J["picks"] if x != mid]
                    if self.now and mid in ("*", self.now):
                        self.stop = True
                else:
                    self.J["picks"] = [x for x in self.J["picks"] if x != mid]
                    if mid == self.now:
                        self.stop = True
                    else:
                        gone.append(mid)
            self.save()   # first kept, then the request goes: a crash in between does it twice, not never
            if not self.S.dry:
                try:
                    os.remove(p)
                except OSError:
                    pass
        for mid in gone:
            try:
                self.remove(mid)
            except Exception as e:
                self.S.log("remove %s: didn't finish: %r" % (mid, e))
        return gone

    def check(self):
        """Between the converter's steps."""
        if self.take():
            self.catalog()
        if self.stop:
            raise Cancelled(self.now)

    def done(self, mid):
        self.J["picks"] = [x for x in self.J["picks"] if x != mid]
        self.tried.add(mid)
        self.save()

    def settle(self, todo, plan):
        """Picks that need nothing made: there already, a copy of a map that is here, or no such map. They leave the list, and it is said why."""
        M = self.S.man["maps"]
        for mid in list(self.J["picks"]):
            if mid in todo:
                continue
            rec = M.get(mid, {})
            name = rec.get("list_name") or mid.split(":", 1)[1]
            if mid not in self.found:
                self.note = "%s isn't on this PC any more" % name
            elif mid in plan["duplicate"]:
                o = self.twin(rec)
                self.note = "%s is the same map as %s, which you have" % (name, M.get(o, {}).get("list_name") or (o or "").split(":")[-1])
            elif mid in plan["name_taken"]:
                self.note = "%s: another map already has its name" % name
            elif rec.get("status") == "skipped":
                self.note = "%s: %s" % (name, rec.get("note"))
            else:
                self.note = "%s is there already" % name
            self.S.log("pick %s: %s" % (mid, self.note))
            self.done(mid)

    # ---- the one that is being made, and stopping it
    def begin(self, mid):
        import jobrun
        me = self

        class Sub:   # jobrun starts its programs through this: so a cancel can end the one that runs (its job object ends what that started)
            STDOUT, PIPE, DEVNULL = subprocess.STDOUT, subprocess.PIPE, subprocess.DEVNULL
            TimeoutExpired = subprocess.TimeoutExpired

            @staticmethod
            def Popen(*x, **k):
                p = subprocess.Popen(*x, **k)
                me.child = p
                me.children.append(p)   # several steps run at the same time, each started by a thread of its own
                if me.stop:
                    p.kill()
                return p
        jobrun.subprocess = Sub
        self.now, self.stop, self.child, self.children = mid, False, None, []
        self.priority()
        self.watching = threading.Event()
        threading.Thread(target=self._watch, args=(self.watching,), daemon=True).start()

    def end(self):
        self.watching.set()
        self.now = self.child = None

    def halt(self):
        """Ends every program of ours that runs (its job object ends what that started)."""
        for p in list(self.children):
            if p.poll() is None:
                try:
                    p.kill()
                except OSError:
                    pass

    def priority(self):
        """Below normal while somebody waits for a map, idle for a whole game in the background and for work nobody asked for. The game is above both."""
        import jobrun
        slow, tried = self.J["slow"], self.tried
        waits = (self.now and self.now not in slow and self.now in self.J["picks"]) or any(p not in slow and p not in tried for p in self.queue())
        jobrun.PRIORITY = own = jobrun.BELOW_NORMAL if waits or not getattr(self.a, "idle", False) else jobrun.IDLE
        if own != self.own:
            self.own = own; K = ctypes.windll.kernel32; K.SetPriorityClass(ctypes.c_void_p(-1), own)

    def _watch(self, over):   # only looks: the requests are taken by the main thread between two steps
        seen = None
        while not over.wait(1.0):
            reqs = [x for _, t in read_requests(self.S.dir) for x in t]
            if any(a in ("cancel", "remove") and i in ("*", self.now) for a, i in reqs):
                self.stop = True
                self.halt()
            if reqs != seen:
                seen = reqs
                self.status_again()

    def queue(self):   # what waits, in order, with what was just clicked
        q = list(self.J["picks"])
        for _, todo in read_requests(self.S.dir):
            for a, i in todo:
                if a == "get" and i not in q:
                    q.append(i)
                elif a == "first":
                    q = [i] + [x for x in q if x != i]
                elif a in ("cancel", "remove"):
                    q = [] if i == "*" else [x for x in q if x != i]
        return [x for x in q if x != self.now]

    def status(self, write, state, text, **kw):
        with self.lock:
            self.last = (write, state, text, kw)
            q = self.queue()
            write(state, text, waiting=len(q), queue=",".join(q)[:60000], **kw)

    def status_again(self):
        if self.last:
            write, state, text, kw = self.last
            if state == "adding":
                self.status(write, state, text, **kw)

    def seconds(self, steps):
        """How long each step took on this PC so far (the middle one); a step it never did: 5."""
        t = {k: [] for k in steps}
        for r in self.S.man["maps"].values():
            for k, x in (r.get("steps") or {}).items():
                if k in t and x.get("rc") == 0 and x.get("s") is not None:
                    t[k].append(x["s"])
        return {k: sorted(t[k])[len(t[k]) // 2] if t[k] else 5.0 for k in steps}

    def left(self, rec, so_far):
        """What the time text says, from what this PC's last maps of the same kind of game took; no such map yet: nothing."""
        gold = lambda r: str(r.get("src", "")).startswith("gs")
        last = sorted((r["added"], r["secs"], r.get("size") or 0) for r in self.S.man["maps"].values() if r.get("secs") and r.get("added") and gold(r) == gold(rec))[-12:]
        if len(last) < 2:
            return ""
        if rec.get("size"):   # the three nearest in size say most
            last = sorted(last, key=lambda x: max(x[2], rec["size"]) / max(1, min(x[2], rec["size"])))[:3]
        s = sorted(x[1] for x in last); mid = s[len(s) // 2] - so_far
        if so_far > s[-1]:
            return ", longer than your last maps"
        return ", about %d min left" % round(mid / 60) if mid >= 90 else ", about 1 min left" if mid >= 45 else ", less than a minute left" if mid > 0 else ", nearly there"

    def weights(self, steps):
        """How far along each step is, in percent, from how long the steps took on this PC so far (the middle one); else all the same."""
        t = {k: [] for k in steps}
        for r in self.S.man["maps"].values():
            for k, x in (r.get("steps") or {}).items():
                if k in t and x.get("rc") == 0 and x.get("s"):
                    t[k].append(x["s"])
        w = [sorted(t[k])[len(t[k]) // 2] if t[k] else 5.0 for k in steps]
        out, all_ = {}, sum(w) or 1
        for i, k in enumerate(steps):
            out[k] = int(100 * sum(w[:i]) / all_)
        return out

    # ---- a map's files
    def used_by_others(self, listed, name, rel):
        rel = rel.rstrip("/") + "/"
        return any(n != name and (L["draw"].startswith(rel) or L["pic"].startswith(rel)) for n, L in listed.items())

    def folders(self, name, orig, L, listed):
        """The folders (relative to the mesh folder) that are this listed map's alone. auto/<src>/<tag>, and what the rope and sky steps made
        for it; a map made before automount: the folder with its own name that holds the drawn file (and the one with its picture)."""
        out = []
        p = L["draw"].split("/")
        if p[0] == "auto" and len(p) == 5:
            out = ["/".join(p[:3])] + [x + "/" + "/".join(p[:3]) for x in ("ropes", "sky")]
        else:
            for f in (L["draw"], L["pic"]):
                q = f.split("/")
                if len(q) >= 3 and q[-2] in (name, orig) and "/".join(q[:-1]) not in out:
                    out.append("/".join(q[:-1]))
        return [x for x in out if not self.used_by_others(listed, name, x) and self.ours(x)]

    def ours(self, rel):
        """A real folder, really under the mesh folder, with no link in the way in."""
        root = os.path.realpath(self.root)
        p = os.path.join(self.root, *rel.split("/"))
        if ".." in rel.split("/") or len(rel.split("/")) < 2 or not os.path.isdir(p):
            return False
        q = p
        while os.path.normcase(os.path.abspath(q)) != os.path.normcase(self.root):
            if os.path.islink(q) or os.path.isjunction(q):
                return False
            q = os.path.dirname(q)
        return os.path.normcase(os.path.realpath(p)).startswith(os.path.normcase(root) + os.sep)

    def wipe(self, rel):
        """Deletes one of our folders. A link inside goes as a link: what it points to stays. -> True when all of it is gone."""
        if not self.ours(rel):
            return not os.path.exists(os.path.join(self.root, *rel.split("/")))
        top = os.path.join(self.root, *rel.split("/"))
        ok = True

        def empty(d):   # by hand: os.walk goes into junctions, and what a link points to isn't ours to delete
            nonlocal ok
            with os.scandir(d) as it:
                L = list(it)
            for x in L:
                try:
                    if x.is_symlink() or x.is_junction():
                        os.unlink(x.path)   # the link only
                    elif x.is_dir(follow_symlinks=False):
                        empty(x.path); os.rmdir(x.path)
                    else:
                        os.remove(x.path)
                except OSError:
                    ok = False   # Vodka may still have it open: again next run
        try:
            empty(top); os.rmdir(top)
        except OSError:
            ok = False
        return ok

    def leftovers(self):
        if not self.J["leftover"]:
            return
        _, listed = self.A["parse"](self.text())
        self.J["leftover"] = [x for x in self.J["leftover"] if not self.used_by_others(listed, "", x) and not self.wipe(x)]
        self.save()

    def stopped_half_way(self):
        """A run that died while it made a map: what it wrote goes, and the map waits as before; an older one that is in maps.txt stays, and
        counts as changed again (its new version wasn't finished)."""
        listed = self.A["parse"](self.text())[1]
        for mid, rec in self.S.man["maps"].items():
            if rec.get("status") != "converting":
                continue
            self.S.log("%s: the last run was stopped while it made it: from the start again" % mid)
            L = listed.get(rec.get("list_name") or rec.get("name"), {})
            mine = rec.get("line_by") == "auto" and L.get("draw", "").startswith("auto/%s/" % rec.get("src"))
            self.dropped(rec)
            rec.update(status="available", steps={}, outputs={"glb": L["draw"], "pic": L["pic"]} if mine else {})
            rec.setdefault("tries", 1)   # from before tries were counted
            if mine:
                rec.update(sha="not finished", stamp="")

    def size(self, name, L, listed, orig=None):
        """Bytes on disk, counted once for each drawn file."""
        c = self.J["sizes"].get(name)
        if c and c["draw"] == L["draw"]:
            return c["b"]
        b = 0
        for x in self.folders(name, orig or name, L, listed):
            for d, dirs, files in os.walk(os.path.join(self.root, *x.split("/"))):
                dirs[:] = [q for q in dirs if not os.path.isjunction(os.path.join(d, q))]
                for f in files:
                    try:
                        b += os.path.getsize(os.path.join(d, f))
                    except OSError:
                        pass
        self.J["sizes"][name] = {"draw": L["draw"], "b": b}
        return b

    # ---- maps.txt
    def text(self):
        p = self.a.maps_txt
        return open(p, encoding="ascii").read() if os.path.isfile(p) else "RYKERS MAPS 1\ngame hl2 Half-Life 2\n"

    def write_list(self, text, why):
        """automount's write_list checks everything; a list with no maps left is fine here (the last one was removed)."""
        if "\nmap " in text:
            return self.A["write_list"](self.S, self.a.maps_txt, text, self.root, why)
        if self.S.dry:
            return True
        p = self.a.maps_txt
        shutil.copyfile(p, p + ".bak-auto")
        with open(p + ".new", "w", encoding="ascii", newline="\n") as f:
            f.write(text)
        self.A["swap_list"](self.S, p + ".new", p)
        return True

    def find(self, mid):
        """-> (list name, its first name, its record or {}) for an id; "list:<name>": a listed map whose game isn't there any more."""
        rec = self.S.man["maps"].get(mid, {})
        name = mid.split(":", 1)[1]
        return (rec.get("list_name") or name), name, rec

    def keep(self, mid, lines, listed, name, rec):
        """All of a map's lines as they are, and where they stood: a hand-set place is never lost."""
        L = listed[name]
        order = [n for n, x in sorted(listed.items(), key=lambda kv: kv[1]["i"]) if x["chap"] == L["chap"]]
        heads = [l.split(" ", 2) for l in lines if l.startswith("chapter ")]
        chap = next(([h[1], h[2] if len(h) > 2 else h[1]] for h in heads if h[1] == L["chap"]), [L["chap"], L["chap"]])
        keys = [h[1] for h in heads]
        self.J["kept"][mid] = {
            "name": name, "line": lines[L["i"]], "sha": rec.get("sha"), "chapter": chap,
            "before": order[:order.index(name)], "chapters": keys[:keys.index(chap[0])] if chap[0] in keys else keys,
            "links": [l for l in lines if l[:5] in ("next ", "prev ") and l[5:].split("|")[0] == name],
            "incoming": [l for l in lines if l[:5] in ("next ", "prev ") and l[5:].split("|")[1:2] == [name]], "when": self.A["now"]()}

    def env_files(self, L):
        d = os.path.join(self.root, *L["draw"].split("/")[:-1])
        return [os.path.join(d, f) for f in (os.listdir(d) if os.path.isdir(d) else []) if f.lower().endswith(".env.txt")]

    def remove(self, mid):
        S, A = self.S, self.A
        name, orig, rec = self.find(mid)
        text = self.text()
        lines, listed = A["parse"](text)
        L = listed.get(name)
        if not L:
            S.log("remove %s: it isn't in maps.txt" % mid); return False
        r = self.found.get(mid) or (rec if rec.get("src") else None)
        if r and not A["owns"](L, r) and rec.get("outputs", {}).get("glb") != L["draw"]:
            S.log("remove %s: the map %s in maps.txt is another one: nothing done" % (mid, name)); return False
        self.keep(mid, lines, listed, name, rec)
        folders = self.folders(name, orig, L, listed)
        for f in self.env_files(L):   # the player's own settings of the map
            to = os.path.join(S.dir, "keep", name)
            if not S.dry:
                os.makedirs(to, exist_ok=True)
                shutil.copyfile(f, os.path.join(to, os.path.basename(f)))
        self.save()
        left = A["remove_map"](lines, name)
        if not self.write_list(A["join"](left), "removed " + name):
            return False
        b, wait = 0, []
        for x in folders:
            b += A["size_of"](os.path.join(self.root, *x.split("/")))
            if not S.dry and not self.wipe(x):
                wait.append(x)
        self.J["leftover"] += [x for x in wait if x not in self.J["leftover"]]
        self.J["sizes"].pop(name, None)
        item = rec.get("item")
        if rec.get("src", "").startswith("gw") and item and item != (S.man["maps"].get(self.now) or {}).get("item") and not any(l["draw"].startswith("auto/gw%s/" % item) for n, l in listed.items() if n != name):
            for x in self.unpacked(item):   # the addon, unpacked by us for its maps: no map of it is left
                b += A["size_of"](os.path.join(self.root, *x.split("/")))
                if not S.dry:
                    self.wipe(x)
        if rec:
            rec.update(status="available", line_by=None, outputs={}, note="removed by you: its place is remembered")
            for k in ("error", "why"):
                rec.pop(k, None)
        self.save(); S.save()
        self.note = "%s removed: %.0f MB freed" % (name, b / 1e6)
        S.log("removed %s (%s): %.1f MB in %s%s; its place is kept" % (name, mid, b / 1e6, ", ".join(folders) or "no folder of its own", "; still open, deleted next time: " + ", ".join(wait) if wait else ""))
        return True

    def unpacked(self, item):
        d = os.path.join(self.root, "cache", "gma")
        return ["cache/gma/" + x for x in (os.listdir(d) if os.path.isdir(d) else []) if re.fullmatch(re.escape(item) + r"_[0-9a-f]{8}(_\d+)?", x)]

    def dropped(self, rec):
        """A try that was stopped or failed: what it wrote goes (its folder was new, no list names it)."""
        root = (rec.get("outputs") or {}).get("root", "")
        if not re.fullmatch(r"auto/[a-z0-9]+/[0-9a-f]{10}(_\d+)?", root) or self.S.dry:
            return
        _, listed = self.A["parse"](self.text())
        for x in (root, "ropes/" + root, "sky/" + root):
            if self.ours(x) and not self.used_by_others(listed, "", x) and not self.wipe(x):
                self.J["leftover"].append(x)
        self.save()

    def lines_for(self, mid, lines, src, ln, line_fn, chap):
        """automount's insert_map, but a map that was here before comes back to where it stood, at its own hand-set place."""
        k = self.J["kept"].get(mid)
        if not k:
            return self.A["insert_map"](lines, src, ln, line_fn, None, chap)
        old, new = k["line"][4:].split("|"), line_fn(k["chapter"][0])[4:].split("|")
        if len(old) == 11 and len(new) == 11:
            at, start = [float(x) for x in new[6].split()], [float(x) for x in new[7].split()]
            if k.get("sha") == self.S.man["maps"].get(mid, {}).get("sha"):
                new[6], new[7] = old[6], old[7]
            else:   # the map itself changed since: its place stays, its new start moves along
                a = [float(x) for x in old[6].split()]
                new[7] = "%.2f %.2f %.2f %g" % tuple([start[i] - at[i] + a[i] for i in range(3)] + [start[3]])
                new[6] = old[6]
        lines, line, key = list(lines), "map " + "|".join([ln] + new[1:]), k["chapter"][0]
        s, e = self.A["chapter_range"](lines, key)
        _, maps = self.A["parse"](self.A["join"](lines))
        if s is None:   # its chapter went with it: back after the ones that stood before it
            at_ = next((i for i, l in enumerate(lines) if l.startswith("chapter ") and l.split(" ")[1] not in k["chapters"]), len(lines))
            lines[at_:at_] = ["chapter %s %s" % tuple(k["chapter"]), line, ""]
        else:
            prev = [n for n in k["before"] if n in maps and maps[n]["chap"] == key]
            lines.insert(self.A["block_end"](lines, maps[prev[-1]]["i"]) if prev else s + 1, line)
        _, maps = self.A["parse"](self.A["join"](lines))
        for l in k["links"]:   # its links, and the ones to it, when the other map is there and has none of that kind
            to = l[5:].split("|")
            if to[1] in maps:
                lines.insert(maps[ln]["i"] + 1, l[:5] + "|".join([ln] + to[1:]))
                _, maps = self.A["parse"](self.A["join"](lines))
        for l in k["incoming"]:
            f = l[5:].split("|")
            if f[0] in maps:
                i = maps[f[0]]["i"]
                if not any(x.startswith(l[:5] + f[0] + "|") for x in lines[i + 1:self.A["block_end"](lines, i)]):
                    lines.insert(i + 1, l[:5] + "|".join([f[0], ln] + f[2:]))
                    _, maps = self.A["parse"](self.A["join"](lines))
        return lines

    def came_back(self, mid, rec, ln):
        """Made again: its settings file goes beside the new glb. The place stays remembered until the next removal writes a newer one."""
        d = os.path.join(self.S.dir, "keep", ln)
        if os.path.isdir(d) and rec.get("outputs", {}).get("glb"):
            to = os.path.join(self.root, *rec["outputs"]["glb"].split("/")[:-1])
            for f in os.listdir(d):
                if f.lower().endswith(".env.txt") and not os.path.exists(os.path.join(to, f)):
                    shutil.copyfile(os.path.join(d, f), os.path.join(to, f))

    # ---- the catalogue
    def chapter(self, mid, r, maps, heads):
        k = self.J["kept"].get(mid)
        if k:
            return tuple(k["chapter"])
        src = r["src"]
        if self.A["kind"](src) == "gs":
            return r["chap_key"], r["game"]
        if r.get("chap_key"):
            return r["chap_key"], clean(r.get("game") or r["chap_key"])
        if src == "hl2":
            prev = sorted(n for n, m in maps.items() if m["chap"][:1].isdigit() and n < r["name"])
            return (maps[prev[-1]]["chap"], None) if prev else ("hl2", GAME_NAME["hl2"])
        if src.startswith("ws"):
            return "ws", "Workshop"
        return self.A["CHAP_OF"][self.A["kind"](src)]

    def quick_picks(self):
        """The picked maps at the front of the queue whose own files are still what the last full look saw: nothing else has to be looked through for them."""
        out, M = [], self.S.man["maps"]
        for mid in self.queue():
            r = M.get(mid)
            if mid in self.J["slow"]:
                continue
            if not r or not r.get("stamp") or r.get("status") in ("skipped", "listed", "added", "converting") or not self.unchanged(r):
                break
            out.append(mid)
        return out

    def unchanged(self, r):
        """Is the map's file the one in our notes? As scan, scan_gmod and scan_bm say it."""
        A, src = self.A, r.get("src", "")
        said = lambda p: "%d/%d" % (os.path.getsize(p), int(os.path.getmtime(p)))
        try:
            if A["kind"](src) == "gs":
                return False
            if r.get("gma"):
                return r["stamp"] == r["gma"] + "/" + said(r["gma"])
            if r.get("vpk"):
                e = A["vpk_of"](r["vpk"]).entries[r["entry"]]
                return r["stamp"] == "%s|%08x/%d" % (os.path.basename(r["vpk"]), e.crc, e.size)
            if src.startswith("ws"):
                d = os.path.dirname(r["source"].split(" :: ")[0])
                return r["stamp"] == ";".join("%s/%s" % (f, said(os.path.join(d, f))) for f in sorted(os.listdir(d)) if f.lower().endswith(".vpk"))
            return r["stamp"] == said(r["source"])
        except (OSError, KeyError, ValueError):
            return False

    def noted(self):
        """What scan would say, out of our notes: every map but the GoldSource ones."""
        keep = ("src", "name", "source", "size", "mtime", "stamp", "item", "entry", "gma", "title", "vpk", "game", "chap_key")
        return {m: {k: r[k] for k in keep if k in r} for m, r in self.S.man["maps"].items()
                if r.get("stamp") and r.get("source") and "size" in r and "mtime" in r and r.get("status") not in ("skipped", "removed") and self.A["kind"](r.get("src", "")) != "gs"}

    def catalog(self):
        return self.catalog_marks() if self.quick else self.catalog_whole()

    def catalog_marks(self):
        """After a quick look: only what became of the maps since is changed in the catalogue; the full look that follows writes it whole."""
        p = os.path.join(self.S.dir, "catalog.txt")
        if not os.path.isfile(p):
            return
        with open(p, encoding="ascii", errors="replace") as f:
            rows = f.read().split("\n")
        listed = self.A["parse"](self.text())[1]
        for i, l in enumerate(rows):
            f = l[4:].split("|")
            if not l.startswith("map ") or len(f) != 8:
                continue
            rec, L, was = self.S.man["maps"].get(f[0], {}), listed.get(f[1]), f[2]
            if L and was in ("get", "failed", "again") and rec.get("outputs", {}).get("glb") == L["draw"] and os.path.isfile(os.path.join(self.root, L["draw"])):
                f[2], f[4], f[5], f[6] = "ready", "%.1f" % (self.size(f[1], L, listed, f[0].split(":", 1)[1]) / 1e6), L["pic"], ""
            elif not L and was in ("ready", "again", "newer"):
                f[2], f[4], f[5], f[6] = "get", "0.0", "-", ""
            elif not L and rec.get("status") == "failed":
                f[2], f[6] = "failed", clean(plain(rec.get("error")), 90)
            else:
                continue
            rows[i] = "map " + "|".join(f)
        with open(p + ".tmp", "w", encoding="ascii", errors="replace", newline="\n") as f:
            f.write("\n".join(rows))
        self.A["replace"](p + ".tmp", p)

    def catalog_whole(self):
        """catalog.txt: "chapter <key> <title>" and under it "map <id>|<name>|<state>|<MB of the map file>|<MB on disk>|<picture or ->|<note>|<title>".
        state: ready (in maps.txt), again (its files are gone), newer (the game has a newer one), get, failed."""
        S, A, M = self.S, self.A, self.S.man["maps"]
        lines, listed = A["parse"](self.text())
        heads = [l.split(" ", 2) for l in lines if l.startswith("chapter ")]
        titles = {h[1]: (h[2] if len(h) > 2 else h[1]) for h in heads}
        order = [h[1] for h in heads]
        inside = {k: [n for n, x in sorted(listed.items(), key=lambda kv: kv[1]["i"]) if x["chap"] == k] for k in order}
        by_name, new = {}, []
        for mid, r in self.found.items():
            rec = M.get(mid, {})
            if rec.get("status") == "skipped":
                continue
            name = rec.get("list_name") or r["name"]
            L = listed.get(name)
            if L and (A["owns"](L, r) or rec.get("outputs", {}).get("glb") == L["draw"]):
                by_name.setdefault(name, mid)
            elif rec.get("status") == "duplicate" and self.twin(rec) in self.found and self.twin(rec) != mid:
                continue   # the same map is in the list under its other id
            else:
                new.append(mid)
        rows, total, taken = {}, 0, set(listed)
        for name, L in listed.items():
            mid = by_name.get(name) or "list:" + name
            rec = M.get(mid, {})
            b = self.size(name, L, listed, mid.split(":", 1)[1])
            total += b
            state = "again" if not os.path.isfile(os.path.join(self.root, L["draw"])) else "newer" if rec.get("newer") else "ready"
            rows[name] = (mid, name, state, self.found.get(mid, {}).get("size") or rec.get("size") or 0, b, L["pic"],
                          "its game isn't on this PC any more" if mid.startswith("list:") else "", rec.get("title") or "")
        order_new = sorted(new, key=lambda m: (A["RANK"][A["kind"](self.found[m]["src"])], self.found[m].get("ord", 0), self.found[m]["name"], m))
        played = self.gold.ord if self.gold else {}
        for mid in order_new:
            r, rec = self.found[mid], M.get(mid, {})
            key, title = self.chapter(mid, r, listed, heads)
            if key not in inside:
                k = self.J["kept"].get(mid)
                i = next((i for i, x in enumerate(order) if x not in k["chapters"]), len(order)) if k else len(order)
                if not k and "ord" in r:
                    i = self.gold.place(order, key); i = len(order) if i is None else i
                order.insert(i, key); inside[key] = []; titles[key] = title or key
            name = rec.get("list_name") or r["as"] if "ord" in r else r["name"]
            if name in taken:   # another map of that name is there: its remake name, as automount would give it
                name = next((c for c in (name + A["SUFFIX"][A["kind"](r["src"])], name + A["SUFFIX"][A["kind"](r["src"])] + "_" + (r.get("item") or "2")) if c not in taken), None)
                if not name or len(name) > 64:
                    continue
            taken.add(name)
            row, kept = inside[key], self.J["kept"].get(mid)
            prev = [n for n in kept["before"] if n in row] if kept else [n for n in row if played.get(n, 0) < r["ord"]] if "ord" in r else [n for n in row if n < name]
            row.insert(max((row.index(n) for n in prev), default=-1) + 1, name)
            failed = rec.get("status") == "failed"
            t = self.J["thumbs"].get(mid)
            rows[name] = (mid, name, "failed" if failed else "get", r.get("size") or rec.get("size") or 0, 0, (t or {}).get("pic") or "-",
                          plain(rec.get("error")) if failed else "you had it before: it comes back at the same place" if kept else
                          "its name is taken" if rec.get("status") == "name taken" else "", r.get("title") or rec.get("title") or "")
        out = ["RYKERS CATALOG 1", "made %d" % int(time.time()), "total %.1f" % (total / 1e6), "free %.1f" % (A["free_bytes"](self.root) / 1e9)]
        for k in order:
            if inside[k]:
                out.append("chapter %s %s" % (k, clean(titles[k])))
                out += ["map %s|%s|%s|%.1f|%.1f|%s|%s|%s" % (x[0], x[1], x[2], x[3] / 1e6, x[4] / 1e6, x[5], clean(x[6], 90), clean(x[7])) for x in (rows[n] for n in inside[k])]
        out[4:4] = self.support([k for k in order if inside[k]], inside, rows, listed)
        text = "\n".join(out) + "\n"
        if S.dry:
            return text
        p = os.path.join(S.dir, "catalog.txt")
        with open(p + ".tmp", "w", encoding="ascii", errors="replace", newline="\n") as f:
            f.write(text)
        A["replace"](p + ".tmp", p)
        self.save()
        return text

    def support(self, keys, inside, rows, listed):
        """The lines about every game we support, there or not (gamelist.py), and whose maps each chapter holds."""
        import gamelist
        a, whose, made, can = self.a, {}, set(), set()
        for k in keys:
            mids = [rows[n][0] for n in inside[k]]
            r = next((x for m in mids for x in (self.found.get(m) or self.S.man["maps"].get(m) or {},) if x.get("src")), {})
            g = whose[k] = gamelist.of_chapter(k, self.A["kind"](r.get("src", "")), (r.get("gold") or {}).get("dir", ""))
            if g:
                (made if any(n in listed for n in inside[k]) else can).add(g)
        off = ["gold"] if not getattr(a, "gold", {"on": True}).get("on", True) else []
        states = gamelist.look(getattr(a, "libs", []), made, can, off)
        return gamelist.lines(states) + ["of %s|%s" % (k, g) for k, g in whose.items() if g]

    @staticmethod
    def twin(rec):
        if rec.get("twin"):
            return rec["twin"]
        m = re.match(r"the same map as (\S+) \(", rec.get("note") or "")
        return m.group(1) if m else None

    # ---- thumbnails: a map's own small picture, for the ones that aren't made yet
    def thumbs(self):
        """-> how many new ones. GMod: maps\\thumb\\<map>.png or maps\\<map>.png, loose or in the addon. Each looked for once per version of the map."""
        t0, n = time.time(), 0
        rel = os.path.relpath(self.S.dir, self.root).replace(os.sep, "/")
        if rel.startswith("..") or self.S.dry:
            return 0
        import gma
        groups = {}
        listed = self.A["parse"](self.text())[1]
        for mid, r in self.found.items():
            rec, t = self.S.man["maps"].get(mid, {}), self.J["thumbs"].get(mid)
            name = rec.get("list_name") or r["name"]
            if (t and t.get("stamp") == r["stamp"]) or rec.get("status") in ("skipped", "duplicate") or name in listed:
                continue
            if self.A["kind"](r["src"]) in ("gm", "gw"):
                groups.setdefault(r.get("gma") or "", []).append((mid, r))
        for path, group in sorted(groups.items(), key=lambda kv: (os.path.getsize(kv[0]) if kv[0] else 0)):
            if time.time() - t0 > THUMB_SECONDS or self.pending():
                break   # somebody waits: pictures come later
            want = {}
            for mid, r in group:
                for x in ("maps/thumb/%s.png" % r["name"], "maps/%s.png" % r["name"]):
                    want.setdefault(x, mid)
            got = {}
            try:
                if path:
                    names = {x for x, size in gma.listing(path)[1] if x in want and size < 4 << 20}
                    if names:
                        gma.each(path, names, lambda x, b: got.setdefault(want[x], b))
                else:
                    for mid, r in group:
                        d = os.path.dirname(r["source"])
                        for p in (os.path.join(d, "thumb", r["name"] + ".png"), os.path.join(d, r["name"] + ".png")):
                            if mid not in got and os.path.isfile(p) and os.path.getsize(p) < 4 << 20:
                                got[mid] = open(p, "rb").read()
            except Exception as e:
                self.S.log("thumbnails of %s: %r" % (path or "garrysmod", e))
            for mid, r in group:
                pic = None
                if mid in got:
                    try:
                        img = read_png(got[mid])
                        if img:
                            pic = ("" if rel == "." else rel + "/") + "thumbs/%s_%s.png" % (r["src"], r["name"])
                            write_png(os.path.join(self.root, *pic.split("/")), shrink(img[2])); n += 1
                    except Exception as e:
                        pic = None; self.S.log("thumbnail of %s can't be used: %r" % (mid, e))
                self.J["thumbs"][mid] = {"stamp": r["stamp"], "pic": pic}
        self.save()
        return n
