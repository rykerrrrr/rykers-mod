"""goldsound: a GoldSource game's loose .wav files and sentences.txt -> <map>.sounds.json + the shared 16-bit cache OUT\\sounds (LIVING-MAPS.md 5.1).
Sentences are put together from their words the way the game says them: folder, pauses, and per word volume, pitch, start, end and time. Read only."""
import hashlib, os, re, struct, sys
import numpy as np
RATE_SAY = 22050
PARAM = re.compile(r"\(([^)]*)\)")


def wav(d):
    """(rate, channels, int16 frames, loop start or -1), or why not. 8 and 16 bit PCM of any rate; 4 bit ADPCM (Microsoft's) too"""
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE": raise ValueError("mp3" if d[:3] == b"ID3" or d[:2] in (b"\xff\xfb", b"\xff\xf3", b"\xff\xfa") else "ogg" if d[:4] == b"OggS" else "not a wav")
    p, f, a, loop, block = 12, None, None, -1, b""
    while p + 8 <= len(d):
        k, n = d[p:p + 4], struct.unpack_from("<I", d, p + 4)[0]; b = d[p + 8:p + 8 + n]
        if k == b"fmt " and len(b) >= 16: f = struct.unpack_from("<HHIIHH", b, 0); block = b
        elif k == b"data" and a is None: a = b
        elif k == b"cue " and len(b) >= 28 and struct.unpack_from("<I", b, 0)[0] and loop < 0: loop = struct.unpack_from("<I", b, 24)[0]
        elif k == b"smpl" and len(b) >= 52 and struct.unpack_from("<I", b, 28)[0] and loop < 0: loop = struct.unpack_from("<I", b, 44)[0]
        p += 8 + n + (n & 1)
    if not f or a is None: raise ValueError("it has no sound in it")
    kind, ch, rate, _, step, bits = f
    if kind == 0xFFFE and len(block) >= 26: kind = struct.unpack_from("<H", block, 24)[0]
    if not 1 <= ch <= 2 or not 1000 <= rate <= 192000: raise ValueError("%d channels at %d Hz" % (ch, rate))
    if kind == 1 and bits == 8: x = (np.frombuffer(a, "u1").astype(np.int16) - 128) * 256
    elif kind == 1 and bits == 16: x = np.frombuffer(a[:len(a) // 2 * 2], "<i2")
    elif kind == 1 and bits == 24: y = np.frombuffer(a[:len(a) // 3 * 3], "u1").reshape(-1, 3); x = (y[:, 1].astype(np.int32) | y[:, 2].astype(np.int32) << 8).astype(np.uint16).view(np.int16)
    elif kind == 2 and bits == 4: x = adpcm(a, ch, step, block)
    else: raise ValueError("format %d with %d bits" % (kind, bits))
    x = x[:len(x) // ch * ch].reshape(-1, ch)
    if not len(x): raise ValueError("it is empty")
    return rate, ch, x, loop if -1 <= loop < len(x) else 0


def adpcm(a, ch, step, fmt):
    n, = struct.unpack_from("<H", fmt, 18); co = np.frombuffer(fmt, "<i2", struct.unpack_from("<H", fmt, 20)[0] * 2, 22).reshape(-1, 2); T = (230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230); out = []
    for o in range(0, len(a) - 7 * ch + 1, step):
        b = a[o:o + step]
        if len(b) < 7 * ch: break
        pr = [min(x, len(co) - 1) for x in b[:ch]]; dl = list(struct.unpack_from("<%dh" % ch, b, ch)); s1 = list(struct.unpack_from("<%dh" % ch, b, 3 * ch)); s2 = list(struct.unpack_from("<%dh" % ch, b, 5 * ch)); out += s2 + s1; c = 0; m = (n - 2) * ch
        for y in b[7 * ch:]:
            for v in (y >> 4, y & 15):
                if m <= 0: break
                g = v - 16 if v > 7 else v; w = max(-32768, min(32767, (s1[c] * int(co[pr[c]][0]) + s2[c] * int(co[pr[c]][1]) >> 8) + g * dl[c])); s2[c], s1[c] = s1[c], w; dl[c] = max(16, T[v] * dl[c] >> 8); out.append(w); c = (c + 1) % ch; m -= 1
    return np.array(out, np.int16)


def put(path, rate, x, loop=-1):
    ch = x.shape[1]; b = np.ascontiguousarray(x, "<i2").tobytes(); c = b"" if loop < 0 else b"cue " + struct.pack("<II", 28, 1) + struct.pack("<II4sIII", 1, loop, b"data", 0, 0, loop)
    body = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * ch * 2, ch * 2, 16) + b"data" + struct.pack("<I", len(b)) + b + c; t = "%s.%d.tmp" % (path, os.getpid())
    with open(t, "wb") as f: f.write(b"RIFF" + struct.pack("<I", len(body)) + body)
    os.replace(t, path)


def sentences(text):
    """{NAME: [(file, {v, p, s, e, t})...]}. "dir/word word, word." : the folder counts from its word on; ( ... ) before a word is for all after it, right after a word for that one"""
    out = {}
    for ln in text.splitlines():
        ln = ln.split("//")[0].split("{")[0].strip(); m = re.match(r"(\S+)\s+(.+)", ln)
        if not m: continue
        s, folder, stay, W, i = m.group(2), "vox/", {}, [], 0
        for t in re.findall(r"[^\s(),.]+(?:\([^)]*\))?|\([^)]*\)|[,.]", s):
            if t in ",.": W.append(("_comma" if t == "," else "_period", dict(stay))); continue
            q = PARAM.search(t); now = {k: int(v) for k, v in re.findall(r"([vpset])\s*(\d+)", q.group(1))} if q else {}; w = t[:q.start()] if q else t
            if not w: stay.update(now); continue
            if "/" in w: folder, w = w[:w.rfind("/") + 1], w[w.rfind("/") + 1:]
            if w: W.append((w, {**stay, **now}))
        base = folder; out.setdefault(m.group(1).upper(), [((base + w).lower(), p) for w, p in W])
    return out


class Maker:
    def __init__(s, files, out, write=True):
        s.F, s.dir, s.write = files, os.path.join(out, "sounds"), write; s.got, s.info, s.miss, s.odd, s.todo, s.count = {}, {}, set(), {}, {}, {}
        s.say, s.group = {}, {}
        for n in ["sound/sentences.txt"] + sorted(x for x in files.list("sound/", "sentences.txt") if x.count("/") == 1):     # a mod may call its own list something else
            d = files.read(n)
            for k, v in (sentences(d.decode("latin-1")) if d else {}).items(): s.say.setdefault(k, v)
        for k in s.say: s.group.setdefault(re.sub(r"\d+$", "", k), []).append(k)

    def load(s, w):
        if w.startswith("../") and ".." not in w[3:]: return s.F.read(w[3:])          # "../media/x.mp3": beside the sound folder, still inside the game's
        d = s.F.read("sound/" + w) if ".." not in w else None
        if d is None and w.startswith("media/"): d = s.F.read(w)
        return d

    def keep(s, h, rate, x, loop):
        p = os.path.join(s.dir, h); os.makedirs(s.dir, exist_ok=True) if s.write else None
        if not s.write: pass
        elif os.path.isfile(p): os.utime(p)
        else: put(p, rate, x, loop)
        s.info[h] = (len(x) / rate, loop >= 0)

    def file(s, w):
        if w in s.got: return s.got[w]
        d = s.load(w); r = None
        if d is None and not w.endswith((".wav", ".mp3", ".ogg")): d = s.load(w + ".wav")
        if d is None: s.miss.add(w)
        else:
            h = hashlib.sha1(d).hexdigest()[:16] + ".wav"
            try:
                a = wav(d); s.count["%d Hz" % a[0]] = s.count.get("%d Hz" % a[0], 0) + 1; rate, x = a[0], a[2]; loop = a[3]
                if rate < 4000 or rate > 96000: x = resample(x, rate / 11025 if rate < 4000 else rate / 44100); loop = -1 if loop < 0 else int(loop * (11025 if rate < 4000 else 44100) / rate); rate = 11025 if rate < 4000 else 44100
                s.keep(h, rate, x, loop); r = h
            except ValueError as e:
                if str(e) in ("mp3", "ogg"): s.todo[h] = (w, d); r = h
                else: s.odd[w] = str(e)
        s.got[w] = r; return r

    def sentence(s, name):
        """[cache files] of "!NAME" (one) or a group's name (any of them)"""
        n = name.strip().upper(); L = [n[1:]] if n[:1] == "!" else sorted(s.group.get(n, []), key=lambda k: (len(k), k)) or ([n] if n in s.say else []); out = []
        for k in L[:16]:
            if k not in s.say: s.miss.add("sentence " + k.lower()); continue
            if k in s.got: out += [s.got[k]] if s.got[k] else []; continue
            parts, key = [], hashlib.sha1(repr(s.say[k]).encode())
            for w, p in s.say[k]:
                d = s.load(w + ".wav") or s.load(w.rstrip("!") + ".wav")          # "word!" is a file of its own (said louder); else the plain one
                if d is None: d = s.load("vox/" + w.rsplit("/", 1)[1] + ".wav") if w.rsplit("/", 1)[1] in ("_comma", "_period") else None
                if d is None: s.miss.add(w + ".wav"); continue
                try: rate, ch, x, _ = wav(d)
                except ValueError as e: s.odd[w] = str(e); continue
                key.update(hashlib.sha1(d).digest()); y = x.astype(np.float32).mean(1); a, b = p.get("s", 0), p.get("e", 100) or 100; y = y[int(len(y) * a / 100):max(int(len(y) * a / 100) + 1, int(len(y) * b / 100))]
                y = resample(y[:, None], rate / RATE_SAY * p.get("p", 100) / 100)[:, 0]
                if p.get("t"): y = squeeze(y, p["t"] / 100)
                parts.append(np.clip(y * p.get("v", 100) / 100, -32768, 32767))
            h = None
            if parts: h = key.hexdigest()[:16] + ".wav"; s.keep(h, RATE_SAY, np.concatenate(parts).astype(np.int16)[:, None], -1); s.count["sentences"] = s.count.get("sentences", 0) + 1
            s.got[k] = h
            if h: out.append(h)
        if not L: s.miss.add("sentences " + n.lower())
        return out

    def book(s, want, scapes=None):
        """want: Map.sounds of goldents -> the sounds.json document"""
        S = {}
        for k, q in want.items():
            f = s.sentence(q["say"]) if "say" in q else [x for x in (s.file(w) for w in q["waves"][:16]) if x]
            if not f: continue
            far = 0.0 if q["attn"] <= 0 else round(1000 / q["attn"] * .0254, 1)          # there it is silent; in between it falls in a straight line (SDK)
            S[k] = {"files": f, "vol": [1.0, 1.0], "pitch": [100, 100], "full": round(far / 4, 2), "far": far, "loop": any(s.info.get(x, (0, 0))[1] for x in f), "s": [round(s.info[x][0], 2) if x in s.info else 0 for x in f]}
        return {"format": "RYKERS SOUNDS", "version": 1, "sounds": S, "scapes": scapes or {}}


def resample(x, step):
    """step > 1: faster and higher"""
    if abs(step - 1) < 1e-4: return x
    n = max(1, int(len(x) / step)); t = np.arange(n) * step; return np.stack([np.interp(t, np.arange(len(x)), x[:, c]) for c in range(x.shape[1])], 1).astype(x.dtype)


def squeeze(y, by, win=512):
    """Shorter by that share at the same pitch: windows laid closer together"""
    if not 0 < by < .95 or len(y) < win * 3: return y
    hop = win // 2; step = hop / (1 - by); n = int((len(y) - win) / step) + 1; out = np.zeros(n * hop + win, np.float32); w = np.hanning(win + 1)[:win].astype(np.float32)
    for k in range(n): a = int(k * step); out[k * hop:k * hop + win] += y[a:a + win] * (w if 0 < k else np.where(np.arange(win) < hop, 1, w))
    return out
