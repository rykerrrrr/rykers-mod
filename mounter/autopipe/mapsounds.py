"""<map>.sounds.json + the shared cache OUT\\sounds (LIVING-MAPS.md 5.1): the sounds a map's own entities name, looked up in the player's installed
files the way the engine does (sound scripts, then sound/<file>), as plain 16-bit wav on this PC. Only the files this map names are read."""
import glob, hashlib, json, os, re, struct, time
import numpy as np
import mapsounds_dec
from bspmount_ws import parts
from hl2mount.vpk import VPK

KEYS = re.compile(r"^(message|noise\d?|.*sound.*|startsound|stopsound|movesound|soundscape)$")
MARKS = "*#@<>^)($!?}~`+%"
CACHE_MOST = 4 << 30
LEVELS = {"snd_lvl_none": 0, "snd_lvl_idle": 60, "snd_lvl_static": 66, "snd_lvl_norm": 75, "snd_lvl_talking": 80, "snd_lvl_gunfire": 140}
PITCH = {"pitch_norm": 100, "pitch_low": 95, "pitch_high": 120}


def blocks(text):
    """Valve's text format -> [(key, value or [(key, value)...])]"""
    text = re.sub(r"//[^\n]*", "", text)
    tok = re.compile(r'"([^"]*)"|([{}])|([^\s{}"]+)')
    top = []; stack = [top]; key = None
    for m in tok.finditer(text):
        if m.group(2) == "{":
            new = []; stack[-1].append(((key or "").lower(), new)); stack.append(new); key = None
        elif m.group(2) == "}":
            if len(stack) > 1:
                stack.pop()
            key = None
        else:
            w = m.group(1) if m.group(1) is not None else m.group(3)
            if key is None:
                key = w
            else:
                stack[-1].append((key.lower(), w)); key = None
    return top


def pair(s, d, names={}):
    v = [names.get(x.strip().lower(), None if not re.match(r"\s*[-+.\d]", x) else parts.atof(x)) for x in str(s).split(",")]
    v = [x for x in v if x is not None] or [d]
    return [round(min(v), 4), round(max(v), 4)]


def level(s):
    s = str(s or "").strip().lower()
    if s in LEVELS:
        return LEVELS[s]
    m = re.search(r"(\d+)", s)
    return float(m.group(1)) if m else 75.0


def full_m(db):
    return round(0.914 * 10 ** ((db - 60) / 20), 3) if db > 0 else 0.0   # 0: no fall-off


def add_sound_vpks(fs, dirs):
    n = 0
    for d in dirs:
        for p in sorted(glob.glob(os.path.join(glob.escape(d), "*.vpk"))):
            f = os.path.basename(p).lower()
            if "sound" in f and f.endswith("_dir.vpk"):
                try:
                    fs.add_vpk(VPK(p)); n += 1
                except (OSError, ValueError):
                    pass
    return n


def text(fs, p):
    b = fs.read(p)
    return None if b is None else b.decode("utf-16" if b[:2] in (b"\xff\xfe", b"\xfe\xff") else "latin-1", "replace")


def _manifest_file(f, prefix="scripts/"):
    p = str(f or "").strip().replace("\\", "/").lower()
    if "\x00" in p or ":" in p or not p.startswith(prefix) or any(x in ("", ".", "..") for x in p.split("/")):
        return None
    return p


def scripts(fs, name):
    """sound script name -> its block, the map's own file last (it wins)"""
    files = re.findall(r'"(?:precache_file|preload_file|autocache_file|declare_file)"\s+"([^"]+)"', text(fs, "scripts/game_sounds_manifest.txt") or "", re.I)
    out = {}
    for f in [p for p in (_manifest_file(x) for x in files) if p] + ["maps/%s_level_sounds.txt" % name]:
        for k, v in blocks(text(fs, f) or ""):
            if isinstance(v, list):
                out[k] = v
    return out


def soundscapes(fs, name):
    files = re.findall(r'"file"\s+"([^"]+)"', text(fs, "scripts/soundscapes_manifest.txt") or "", re.I)
    out = {}
    for f in [p for p in (_manifest_file(x) for x in files) if p] + ["scripts/soundscapes_%s.txt" % name]:
        for k, v in blocks(text(fs, f) or ""):
            if isinstance(v, list):
                out.setdefault(k, v)
    return out


def wav(d):
    """PCM wav bytes -> (rate, channels, int16 array, loop start or -1), or None when it isn't plain PCM"""
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        return None
    p, fmt, data, loop = 12, None, None, -1
    while p + 8 <= len(d):
        k, n = d[p:p + 4], struct.unpack_from("<I", d, p + 4)[0]
        b = d[p + 8:p + 8 + n]
        if k == b"fmt " and len(b) >= 16:
            fmt = struct.unpack_from("<HHIIHH", b, 0)
        elif k == b"data" and data is None:
            data = b
        elif k == b"cue " and len(b) >= 28 and struct.unpack_from("<I", b, 0)[0]:
            loop = struct.unpack_from("<I", b, 24)[0]
        elif k == b"smpl" and len(b) >= 52 and struct.unpack_from("<I", b, 28)[0] and loop < 0:
            loop = struct.unpack_from("<I", b, 44)[0]
        p += 8 + n + (n & 1)
    if not fmt or data is None or fmt[0] != 1 or fmt[5] not in (8, 16) or not 1 <= fmt[1] <= 2 or not 4000 <= fmt[2] <= 96000:
        return None
    if fmt[5] == 8:
        a = (np.frombuffer(data, "u1").astype(np.int16) - 128) * 256
    else:
        a = np.frombuffer(data[:len(data) // 2 * 2], "<i2")
    a = a[:len(a) // fmt[1] * fmt[1]]
    return fmt[2], fmt[1], a, loop if 0 <= loop < len(a) // fmt[1] else (-1 if loop < 0 else 0)


def put(path, rate, ch, a, loop):
    b = np.asarray(a, "<i2").tobytes()
    x = b"" if loop < 0 else b"cue " + struct.pack("<II", 28, 1) + struct.pack("<II4sIII", 1, loop, b"data", 0, 0, loop)
    body = b"WAVE" + b"fmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2, ch * 2, 16) + b"data" + struct.pack("<I", len(b)) + b + x
    with open(path + ".tmp", "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)
    os.replace(path + ".tmp", path)


class Maker:
    def __init__(self, fs, name, out, log=print):
        self.fs, self.name, self.dir, self.log = fs, name, os.path.join(out, "sounds"), log
        os.makedirs(self.dir, exist_ok=True)
        self.tab, self.sc = scripts(fs, name), soundscapes(fs, name)
        self.files, self.todo, self.miss = {}, {}, set()   # source file -> cache name; cache name -> bytes for mapsounds_dec.py

    def file(self, w):
        w = w.lower().replace("\\", "/").strip().lstrip(MARKS)
        if w in self.files:
            return self.files[w]
        bad = not w or w.startswith("/") or ":" in w or "\x00" in w or any(x in ("", ".", "..") for x in w.split("/"))
        d = self.fs.read("sound/" + w) if not bad else None
        r = None
        if d:
            h = hashlib.sha1(d).hexdigest()[:16] + ".wav"; p = os.path.join(self.dir, h)
            a = wav(d)
            if os.path.isfile(p):
                os.utime(p)
            elif a:
                put(p, *a)
            else:
                self.todo[h] = (os.path.splitext(w)[1] or ".wav", d)
            r = (h, a[3] >= 0 if a else mapsounds_dec.loops(d))
        else:
            self.miss.add(w)
        self.files[w] = r
        return r

    def sound(self, name, radius=0.0):
        """a file name or a sound script's name -> its entry of the "sounds" table, or None"""
        n = name.strip().lower().replace("\\", "/")
        s = {"vol": [1.0, 1.0], "pitch": [100, 100]}
        if n.lstrip(MARKS).endswith((".wav", ".mp3", ".ogg")):
            waves, db = [n], 75.0
        else:
            b = self.tab.get(n)
            if b is None:
                self.miss.add(n); return None
            kv = {k: v for k, v in b if isinstance(v, str)}
            waves = [kv["wave"]] if "wave" in kv else [v for k, bl in b if k == "rndwave" and isinstance(bl, list) for kk, v in bl if kk == "wave" and isinstance(v, str)]
            db = level(kv.get("soundlevel"))
            if "attenuation" in kv and "soundlevel" not in kv:
                x = parts.atof(kv["attenuation"]); db = 50 + 20 / x if x > 0 else 0
            s["vol"], s["pitch"] = pair(kv.get("volume", "1"), 1.0, {"vol_norm": 1.0}), pair(kv.get("pitch", "100"), 100, PITCH)
        got = [g for g in (self.file(w) for w in waves[:16]) if g]
        if not got:
            return None
        s.update(files=[g[0] for g in got], full=full_m(db), loop=any(g[1] for g in got))
        s["far"] = round(radius * 0.0254, 2) if radius else round(min(s["full"] * 50, 400.0), 1)
        return s

    def scape(self, name, seen=()):
        b = self.sc.get(name)
        if b is None or len(seen) > 8 or name in seen:
            return None
        o = {"loops": [], "randoms": [], "scapes": [], "dsp": 0}
        for k, v in b:
            if k == "dsp" and isinstance(v, str):
                o["dsp"] = int(parts.atof(v))
            if not isinstance(v, list):
                continue
            kv = {a: x for a, x in v if isinstance(x, str)}
            if k == "playsoundscape":
                if kv.get("name"):
                    o["scapes"].append({"name": kv["name"].lower(), "vol": pair(kv.get("volume", "1"), 1.0)[1]})
                    self.need.append(kv["name"].lower())
                continue
            if k not in ("playlooping", "playrandom"):
                continue
            waves = [kv["wave"]] if "wave" in kv else [x for a, bl in v if a == "rndwave" and isinstance(bl, list) for aa, x in bl if aa == "wave" and isinstance(x, str)]
            fl = [g[0] for g in (self.file(w) for w in waves[:32]) if g]
            if not fl:
                continue
            e = {"files": fl, "vol": pair(kv.get("volume", "1"), 1.0), "pitch": pair(kv.get("pitch", "100"), 100, PITCH), "full": full_m(level(kv["soundlevel"]) if "soundlevel" in kv else 0)}
            if "attenuation" in kv and "soundlevel" not in kv and parts.atof(kv["attenuation"]) > 0:
                e["full"] = full_m(50 + 20 / parts.atof(kv["attenuation"]))
            if "position" in kv:
                e["pos"] = -1 if kv["position"].lower() == "random" else int(parts.atof(kv["position"]))
            if k == "playrandom":
                e["time"] = pair(kv.get("time", "10"), 10.0)
            o["loops" if k == "playlooping" else "randoms"].append(e)
        return o

    def all(self, ents, more=()):
        """more: names besides those in the map's own entities (what breaks and falls: breaks.py)"""
        S, Z, self.need = {}, {}, []
        for n in more:
            s = self.sound(n)
            if s:
                S[n] = s
        for e in ents:
            c = e.get("classname", "").lower()
            if c.startswith(("env_soundscape", "trigger_soundscape", "func_soundscape")):
                if e.get("soundscape"):
                    self.need.append(e["soundscape"].strip().lower())
                continue
            rad = parts.num(e, "radius") if c == "ambient_generic" else 0
            for k, v in e.items():
                if k == "_more" or not isinstance(v, str) or parts.is_output(k, v) or not KEYS.match(k) or (k == "message" and c != "ambient_generic"):
                    continue
                n = v.strip().lower().replace("\\", "/")
                if len(n) < 3 or n in S or re.fullmatch(r"[-\d. ]+", n):
                    continue
                s = self.sound(n, rad)
                if s:
                    S[n] = s
            for o in parts.outputs(e):   # "PlaySound"-like inputs that carry a sound's name
                n = o["arg"].lower().replace("\\", "/")
                if o["in"] in ("playsound", "command") and n.startswith(("play ", "playgamesound ")):
                    n = n.split(None, 1)[1]
                    s = S.get(n) or self.sound(n)
                    if s:
                        S[n] = s
        while self.need:
            n = self.need.pop()
            if n not in Z:
                z = self.scape(n)
                if z is None:
                    self.miss.add("soundscape " + n); continue
                Z[n] = z
        return {"format": "RYKERS SOUNDS", "version": 1, "sounds": S, "scapes": Z}

    def leftovers(self, tmp):
        """What our own reader can't take (mp3, ogg, packed wav): files + a list for mapsounds_dec.py"""
        if not self.todo:
            return None
        os.makedirs(tmp, exist_ok=True)
        lst = []
        for h, (ext, d) in self.todo.items():
            p = os.path.join(tmp, h[:-4] + re.sub(r"[^.a-z0-9]", "", ext)); open(p, "wb").write(d)
            lst.append([p, os.path.join(self.dir, h)])
        q = os.path.join(tmp, "list.json"); json.dump(lst, open(q, "w"))
        return q


def drop_missing(doc, folder):
    """After mapsounds_dec.py: names without a file leave the lists; an entry without files goes."""
    ok = lambda f: os.path.isfile(os.path.join(folder, f))
    n = 0
    for tab in (doc["sounds"],):
        for k in list(tab):
            tab[k]["files"] = [f for f in tab[k]["files"] if ok(f)]
            if not tab[k]["files"]:
                del tab[k]; n += 1
    for z in doc["scapes"].values():
        for lk in ("loops", "randoms"):
            for e in z[lk]:
                e["files"] = [f for f in e["files"] if ok(f)]
            z[lk] = [e for e in z[lk] if e["files"]]
    return n


def trim(folder, most=CACHE_MOST):
    fs = sorted(((os.path.getmtime(p), os.path.getsize(p), p) for p in glob.glob(os.path.join(glob.escape(folder), "*.wav"))), reverse=True)
    t = 0
    for m, n, p in fs:
        t += n
        if t > most and time.time() - m > 86400:
            os.remove(p)
