"""mapprops: props of the player's own installed Source games for the spawn menu (Props > <game>), made when first picked.
  python -I mapprops.py --out <mesh folder> [--steam-root DIR] [--serve | --list | --get GAME:NAME,...]
--serve: lists the games' props (only when a game changed), then waits for clicks (propqueue\\*.req, one small file each) and ends
after two minutes without one: so the second prop of a game comes at once. Any game with a gameinfo.txt and VPKs in a Steam library
is found; no game is named here. Listed: models under a models\\props... folder that have a collision model.
Writes, all in the mesh folder (files of the player, never packed or shared; game files are only read):
  mounted\\games.txt        "RYKERS PROPGAMES 1", then "game <id> <how many> <title>"
  mounted\\<id>.txt         "RYKERS PROPS 1", "stamp ...", then "p <name>|<model path>"; name: the path below models\\ with dots
  <id>\\props\\<name>.glb    the prop, with <name>.json (its size); <name>.fail: why it can't be made
  icons\\<id>\\<name>.png    its picture, 128 x 128, see-through
See MAPMAN.md."""
import argparse, ctypes, hashlib, json, os, re, shutil, struct, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
AP = os.path.join(os.path.dirname(HERE), "autopipe")
sys.dont_write_bytecode = True   # nothing is written among these files
if sys.stdout: sys.stdout.reconfigure(errors="replace")
sys.path.insert(2, AP); sys.path.append(HERE)   # autopipe's hl2mount, not the one beside this file
import drawpic, gamelist, mapman

GAME = re.compile(r"^[a-z0-9]{1,12}$")
NAME = re.compile(r"^[a-z0-9_][a-z0-9_.\-]{0,59}$")
IDLE_SECONDS = 120
MOST_PROPS = 20000        # of one game
TEXTURE_SIDE = 512



def flat(path):
    """models/props_x/thing01.mdl -> props_x.thing01: plain letters, 60 at most, the same for the same path."""
    n = re.sub(r"[^a-z0-9_.\-]", "_", path[len("models/"):-len(".mdl")].replace("/", ".")).strip(".-")
    while ".." in n:
        n = n.replace("..", "._")
    return n if len(n) <= 60 else n[:49].rstrip(".-") + "-" + hashlib.sha1(path.encode()).hexdigest()[:10]


def is_prop(path):
    return path.startswith("models/") and path.endswith(".mdl") and any(x.startswith("props") for x in path.split("/")[1:-1])


def heads(d):
    """A game folder's VPKs, not the sound ones."""
    return [os.path.join(d, f) for f in sorted(os.listdir(d)) if f.lower().endswith("_dir.vpk") and "sound" not in f.lower()] if os.path.isdir(d) else []


def search_dirs(d):
    """The folders a game reads from: its own, then the ones its gameinfo.txt names, in that order."""
    out = [d]
    root = os.path.dirname(d)
    try:
        text = open(os.path.join(d, "gameinfo.txt"), "rb").read(1 << 18).decode("utf-8", "replace")
    except OSError:
        return out
    text = re.sub(r"//[^\n]*", "", text)
    m = re.search(r'"?SearchPaths"?\s*\{(.*?)\}', text, re.S | re.I)
    for a, b in re.findall(r'^\s*"?([^"\s]+)"?\s+"?([^"\n]+?)"?\s*$', m.group(1) if m else "", re.M):
        p = b.strip().lower().replace("\\", "/")
        base = d if "|gameinfo_path|" in p else root
        p = re.sub(r"\|[a-z_]+\|", "", p).strip("/")
        if p.endswith(".vpk"):
            p = os.path.dirname(p)
        if "*" in p or ".." in p.split("/"):
            continue
        q = os.path.normpath(os.path.join(base, *p.split("/"))) if p and p != "." else base
        if os.path.isdir(q) and os.path.normcase(q) != os.path.normcase(root) and os.path.normcase(q) not in [os.path.normcase(x) for x in out]:
            out.append(q)
    return out


def games(libs):
    """-> {id: (title, folder)}: every <library>\\steamapps\\common\\<x>\\<mod> with a gameinfo.txt and at least one VPK."""
    out = {}
    for L in libs:
        c = os.path.join(L, "steamapps", "common")
        for x in sorted(os.listdir(c)) if os.path.isdir(c) else []:
            try:
                mods = sorted(os.listdir(os.path.join(c, x)))
            except OSError:
                continue
            for mod in mods:
                d = os.path.join(c, x, mod)
                gi = os.path.join(d, "gameinfo.txt")
                if not os.path.isfile(gi) or not heads(d):
                    continue
                m = re.search(r'^\s*"?game"?\s+"([^"]+)"', open(gi, "rb").read(1 << 18).decode("utf-8", "replace"), re.M | re.I)
                title = mapman.clean(m.group(1) if m else x, 40) or mod
                gid = "".join(ch for ch in mod.lower() if ch.isascii() and ch.isalnum())[:12]
                if not gid:
                    continue
                if gid in out:   # the same folder name in another game: with the game's own letters behind it
                    gid = (gid[:7] + hashlib.sha1((x + "/" + mod).lower().encode()).hexdigest()[:5])
                if title in [t for t, _ in out.values()]:
                    title = mapman.clean("%s (%s)" % (title, mod), 40)
                out.setdefault(gid, (title, d))
    return out


def stamp_of(d):
    x = ["%s/%d/%d" % (os.path.basename(p), os.path.getsize(p), int(os.path.getmtime(p))) for p in heads(d)]
    m = os.path.join(d, "models")
    return hashlib.sha1((";".join(x) + "|%d" % (int(os.path.getmtime(m)) if os.path.isdir(m) else 0)).encode()).hexdigest()[:16]


def models_of(d):
    """The props of a game folder itself (not of the games it borrows from): {name: model path}. Only file names are read."""
    from hl2mount.vpk import VPK
    have = set()
    for p in heads(d):
        try:
            have.update(n for n in VPK(p).entries if n.startswith("models/"))
        except Exception as e:
            print("%s can't be read: %r" % (p, e))
    top = os.path.join(d, "models")
    for a, dirs, files in os.walk(top) if os.path.isdir(top) else []:
        r = "models/" + os.path.relpath(a, top).replace(os.sep, "/").lower() + "/"
        have.update((r + f.lower()).replace("/./", "/") for f in files)
    out = {}
    for n in sorted(have):
        b = n[:-4]
        if is_prop(n) and b + ".vvd" in have and b + ".dx90.vtx" in have and b + ".phy" in have:
            f = flat(n)
            if NAME.match(f):
                out.setdefault(f, n)
            if len(out) >= MOST_PROPS:
                break
    return out


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "w", encoding="ascii", errors="replace", newline="\n") as f:
        f.write(text)
    for i in range(20):   # the game may be reading it
        try:
            return os.replace(path + ".tmp", path)
        except PermissionError:
            time.sleep(.1)


# ---------------------------------------------------------------- one prop
def without_bones(path):
    """The glb with its rest pose only: no skin, no joints (Vodka draws it as one solid thing)."""
    b = open(path, "rb").read()
    n = struct.unpack_from("<I", b, 12)[0]
    j, rest = json.loads(b[20:20 + n]), b[20 + n:]
    if not j.get("skins"):
        return
    j.pop("skins")
    j["nodes"] = [{k: v for k, v in j["nodes"][0].items() if k not in ("skin", "children")}]
    j["scenes"] = [{"nodes": [0]}]
    for m in j["meshes"]:
        for p in m["primitives"]:
            p["attributes"].pop("JOINTS_0", None); p["attributes"].pop("WEIGHTS_0", None)
    t = json.dumps(j, separators=(",", ":")).encode()
    t += b" " * (-len(t) % 4)
    open(path, "wb").write(struct.pack("<4sII", b"glTF", 2, 20 + len(t) + len(rest)) + struct.pack("<I4s", len(t), b"JSON") + t + rest)


class Maker:
    def __init__(self, out, libs):
        self.out, self.libs = out, libs
        self.games, self.fs, self.names = games(libs), {}, {}

    def lists(self):
        """The games' lists, each only when its files changed. -> how many props in all."""
        L, total = ["RYKERS PROPGAMES 1"], 0
        for gid, (title, d) in self.games.items():
            p, st = os.path.join(self.out, "mounted", gid + ".txt"), stamp_of(d)
            old = self.read(gid)
            if old is None or old[0] != st:
                m = models_of(d)
                put(p, "RYKERS PROPS 1\nstamp %s\n" % st + "".join("p %s|%s\n" % x for x in sorted(m.items())))
            else:
                m = old[1]
            self.names[gid] = m
            if m:
                L.append("game %s %d %s" % (gid, len(m), title)); total += len(m)
        ids = {}   # every game we support, there or not (gamelist.py), and the id it has here
        for g in gamelist.KNOWN:
            for gid, (_, d) in self.games.items():
                a, b = os.path.split(os.path.normpath(d))
                if g.props and g.key not in ids and b.lower() == g.mod and os.path.basename(a).lower() == g.folder.lower():
                    ids[g.key] = gid
        L[1:1] = gamelist.lines(gamelist.look(self.libs, {k for k, gid in ids.items() if self.names.get(gid)}), ids)
        text = "\n".join(L) + "\n"
        p = os.path.join(self.out, "mounted", "games.txt")
        if not os.path.isfile(p) or open(p, encoding="ascii").read() != text:
            put(p, text)
        return total

    def read(self, gid):
        p = os.path.join(self.out, "mounted", gid + ".txt")
        try:
            L = open(p, encoding="ascii").read().split("\n")
        except (OSError, ValueError):
            return None
        if len(L) < 2 or L[0] != "RYKERS PROPS 1" or not L[1].startswith("stamp "):
            return None
        return L[1][6:], dict(x[2:].split("|", 1) for x in L[2:] if x.startswith("p ") and "|" in x)

    def files(self, gid):
        if gid not in self.fs:
            from bspmount_ws.fs import FileSystem
            f = FileSystem(log=lambda s: None)
            for d in search_dirs(self.games[gid][1]):
                f.add_game(d)
            self.fs[gid] = f
        return self.fs[gid]

    def convert(self, gid, path, tmp):
        """-> the glb it made in tmp. (The tests put their own in here.)"""
        import contextlib, io
        import numpy as np
        from hl2mount.convert import Converter
        from hl2mount.vtf import VTF, png_bytes
        from bspmount_ws.world import downscale
        c = Converter.__new__(Converter)
        c.lines, c._tex_cache, c.fs = [], {}, self.files(gid)

        def texture_png(p):
            if p not in c._tex_cache:
                r, data = None, c.fs.read(p)
                if data is not None:
                    try:
                        v = VTF(data)
                        r = (png_bytes(np.ascontiguousarray(downscale(v.rgba, TEXTURE_SIDE))), v)
                    except Exception as e:
                        c.log("texture %s: %s" % (p, e))
                c._tex_cache[p] = r
            return c._tex_cache[p]
        c.texture_png = texture_png
        with contextlib.redirect_stdout(io.StringIO()):
            r = c.convert(path, tmp, 0, "0", True)
        if not r["ok"]:
            raise ValueError("the made file isn't right: %s" % str(r["problems"])[:120])
        return r["glb"]

    def make(self, gid, name):
        """-> "" when <gid>\\props\\<name>.glb is there, else why not."""
        if not GAME.match(gid) or not NAME.match(name) or gid not in self.games:
            return "that game isn't on this PC"
        if gid not in self.names:
            r = self.read(gid)
            self.names[gid] = r[1] if r else models_of(self.games[gid][1])
        path = self.names[gid].get(name)
        if not path:
            return "that game has no such prop"
        d = os.path.join(self.out, gid, "props")
        glb = os.path.join(d, name + ".glb")
        if os.path.isfile(glb):
            return ""
        os.makedirs(d, exist_ok=True)
        tmp = os.path.join(d, ".tmp_%d" % os.getpid())
        try:
            shutil.rmtree(tmp, ignore_errors=True); os.makedirs(tmp)
            if shutil.disk_usage(d).free < 2e9:
                raise ValueError("the disk is nearly full")
            made = self.convert(gid, path, tmp)
            without_bones(made)
            try:
                import cutouts
                cutouts.fix(made, made)   # a fence or a plant that is only cut out is no glass
            except Exception as e:   # it stays as it was
                print("cut-outs of %s:%s: %r" % (gid, name, e))
            lo, hi = drawpic.Glb(made).bounds()
            size = (hi - lo).tolist()
            if not (max(size) > .005 and max(size) < 100):
                raise ValueError("its size is odd: %s" % [round(x, 2) for x in size])
            try:
                mapman.write_png(os.path.join(self.out, "icons", gid, name + ".png"), drawpic.prop(made))
            except Exception as e:   # no picture: its name shows
                print("no picture of %s:%s: %r" % (gid, name, e))
            put(os.path.join(d, name + ".json"), json.dumps({"size_m": size, "joints": 0, "model": path}))
            os.replace(made, glb)   # last: once it is there, all of it is
            if os.path.isfile(os.path.join(d, name + ".fail")):
                os.remove(os.path.join(d, name + ".fail"))
            return ""
        except Exception as e:
            why = mapman.clean("%s" % e, 120) or type(e).__name__
            put(os.path.join(d, name + ".fail"), why + "\n")
            return why
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def requests(self):
        """The clicks that wait, oldest first; each file goes as it is read."""
        d = os.path.join(self.out, "propqueue")
        out = []
        for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            if not f.endswith(".req"):
                continue
            p = os.path.join(d, f)
            try:
                L = open(p, encoding="ascii", errors="replace").read(mapman.MAX_REQ).split("\n")
                os.remove(p)
            except OSError:
                continue
            if L[0].strip() == "RYKERS PROPQUEUE 1":
                out += [tuple(x[4:].strip().split(":", 1)) for x in L[1:] if x.startswith("get ") and x.count(":") == 1]
        return out


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--steam-root", default="")
    ap.add_argument("--idle", action="store_true")
    ap.add_argument("--serve", action="store_true")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--get", default="")
    ap.add_argument("--wait", type=float, default=IDLE_SECONDS, help="--serve ends after this many seconds without a click")
    a = ap.parse_args(argv)
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    K = ctypes.windll.kernel32
    K.SetPriorityClass(K.GetCurrentProcess(), 0x4000)   # below normal: somebody waits for a prop, so not idle
    import automount   # its Steam and library finding
    root = os.path.abspath(a.steam_root or automount.STEAM)
    if not a.serve:
        M = Maker(a.out, automount.libraries(root))
        if a.get:
            for x in a.get.split(","):
                why = M.make(*x.strip().split(":", 1)) if x.count(":") == 1 else "not <game>:<name>"
                print("%s: %s" % (x, why or "made"))
            return 0
        print("%d props of %d games" % (M.lists(), len(M.games))); return 0
    while True:
        lock = mapman.Lock(os.path.join(a.out, "mapprops.lock"), automount.take_lock)
        if not lock.take():
            return 3   # one is there already: it takes the clicks
        try:
            M = Maker(a.out, automount.libraries(root))
            for r in M.requests():   # what is waited for first, the lists after it
                why = M.make(*r); print("%s:%s: %s" % (r + (why or "made",)), flush=True)
            M.lists()
            last = time.time()
            while time.time() - last < a.wait:
                R = M.requests()
                for r in R:
                    why = M.make(*r); print("%s:%s: %s" % (r + (why or "made",)), flush=True)
                if R:
                    last = time.time()
                else:
                    time.sleep(.1)
        finally:
            lock.drop()
        d = os.path.join(a.out, "propqueue")   # a click between the last look and letting go of the lock
        if not (os.path.isdir(d) and any(f.endswith(".req") for f in os.listdir(d))):
            return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
