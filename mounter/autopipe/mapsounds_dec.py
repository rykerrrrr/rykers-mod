"""Packed sounds of a map -> plain 16-bit wav, without Blender:  python -I mapsounds_dec.py <list.json>     (list: [[file, wav to make], ...])
wav: PCM 8/16/24/32 bit, float, MS-ADPCM; Ogg Vorbis: read here with numpy. mp3 (also inside a wav): by Windows itself (Media Foundation).
A Windows without that (the N editions) leaves the mp3 sounds out and says so. What can't be read is left out with a reason, the rest goes on.
Each file is read in a second process with a limit on its time and memory, so a bad file can't hold up or stop the map maker.
In the result: the file's own rate, at most 2 channels, and the point a looping sound goes back to (as mapsounds.put writes it)."""
import ctypes, json, math, os, queue, struct, subprocess, sys, threading, time
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80
if __name__ == "__main__": os.environ["OPENBLAS_NUM_THREADS"] = "1"       # else numpy keeps 25 MB for each thread of the processor, for sums nobody does here
import numpy as np

FILE_S = 60                 # seconds of processor time for one file; ogg is worked out here, so a big one gets more (OGG_S for each MB)
OGG_S = 15
SLOW = 4                    # so many times that on the clock: the game may be running beside us
WASTE_S = 300               # so long in all for files that had to be stopped; after that each gets SHORT_S
SHORT_S = 5
MEMORY = 1024 << 20         # the reading process
MOST_IN, MOST_S = 512 << 20, 3600   # a sound file's size and length: more is no sound of a map
MOST_HZ = 96000             # what the mod plays; a 192000 Hz one is halved


class NoMF(Exception):
    pass


# ---------------------------------------------------------------- wav
def chunks(d):
    """fmt, data, loop start (-1: none) of a wav, as far as it is there"""
    p, fmt, data, loop = 12, None, None, -1
    while p + 8 <= len(d):
        k, n = d[p:p + 4], struct.unpack_from("<I", d, p + 4)[0]; b = d[p + 8:p + 8 + (n if k == b"data" else min(n, 65536))]
        if k == b"fmt " and len(b) >= 16 and fmt is None: fmt = b
        elif k == b"data" and data is None: data = b
        elif k == b"cue " and len(b) >= 28 and struct.unpack_from("<I", b, 0)[0]: loop = struct.unpack_from("<I", b, 24)[0]
        elif k == b"smpl" and len(b) >= 52 and struct.unpack_from("<I", b, 28)[0] and loop < 0: loop = struct.unpack_from("<I", b, 44)[0]
        p += 8 + n + (n & 1)
    return fmt, data, loop


def loops(d):
    """Does this wav file say it goes round? (mp3 and ogg can't)"""
    return d[:4] == b"RIFF" and d[8:12] == b"WAVE" and chunks(d)[2] >= 0


def wav(d):
    fmt, a, loop = chunks(d)
    if fmt is None or a is None: raise ValueError("it has no sound in it")
    kind, ch, rate, _, step, bits = struct.unpack_from("<HHIIHH", fmt, 0)
    if kind == 0xFFFE and len(fmt) >= 26: kind = struct.unpack_from("<H", fmt, 24)[0]
    if kind == 0x55: return mp3(a)
    if not 1 <= ch <= 8 or not 1000 <= rate <= 192000: raise ValueError("%d channels at %d Hz" % (ch, rate))
    if kind == 2 and bits == 4: x = adpcm(a, ch, step, fmt)
    elif kind == 1 and bits == 8: x = (np.frombuffer(a, "u1").astype(np.int16) - 128) * 256
    elif kind == 1 and bits == 16: x = np.frombuffer(a[:len(a) // 2 * 2], "<i2")
    elif kind == 1 and bits in (24, 32): n = bits // 8; x = np.frombuffer(a[:len(a) // n * n], "u1").reshape(-1, n)[:, -2:].copy().view("<i2")[:, 0]
    elif kind == 3 and bits in (32, 64): n = bits // 8; x = short(np.frombuffer(a[:len(a) // n * n], "<f%d" % n))
    else: raise ValueError("a kind of wav we can't read (format %d, %d bits)" % (kind, bits))
    return rate, x[:len(x) // ch * ch].reshape(-1, ch), loop


ADAPT = np.array((230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230), np.int64)
COEF = ((256, 0), (512, -256), (0, 0), (192, 64), (240, 0), (460, -208), (392, -232))


def adpcm(a, ch, step, fmt):
    """Microsoft's 4 bit ADPCM: every block stands on its own, so all blocks go through it side by side. A last block that is cut short: what is there"""
    if ch > 2 or step < 7 * ch + 1: raise ValueError("a packed wav with blocks of %d bytes" % step)
    co = COEF
    if len(fmt) >= 22:
        n = struct.unpack_from("<H", fmt, 20)[0]
        if 7 <= n <= 256 and len(fmt) >= 22 + 4 * n: co = np.frombuffer(fmt, "<i2", n * 2, 22).reshape(-1, 2)
    co = np.array(co, np.int64); n = len(a) // step; out = []
    for b in (np.frombuffer(a, "u1", n * step).reshape(n, step), np.frombuffer(a, "u1", -1, n * step)[None]):
        if not len(b) or b.shape[1] < 7 * ch: continue
        if b[:, :ch].max() >= len(co): b = b[:max(1, int(np.argmax((b[:, :ch] >= len(co)).any(1))))]   # nonsense from here on
        if b[:, :ch].max() >= len(co): break
        c = co[b[:, :ch]]; h = b[:, ch:7 * ch].copy().view("<i2").astype(np.int64); dl, s1, s2 = h[:, :ch], h[:, ch:2 * ch], h[:, 2 * ch:]
        y = b[:, 7 * ch:]; q = np.stack([y >> 4, y & 15], 2).reshape(len(b), -1).astype(np.int64); m = q.shape[1] // ch; q = q[:, :m * ch].reshape(len(b), m, ch)
        g = np.where(q > 7, q - 16, q); t = ADAPT[q]; x = np.empty((len(b), m + 2, ch), np.int16); x[:, 0], x[:, 1] = s2, s1
        for k in range(m):
            v = s1 * c[:, :, 0] + s2 * c[:, :, 1]; v = (v + ((v < 0) * 255) >> 8) + g[:, k] * dl      # rounds to 0
            s2 = s1; s1 = np.minimum(np.maximum(v, -32768), 32767); x[:, k + 2] = s1; dl = np.maximum(t[:, k] * dl >> 8, 16)
        out.append(x.reshape(-1, ch))
    if not out: raise ValueError("it is empty")
    return np.concatenate(out).reshape(-1)


# ---------------------------------------------------------------- mp3: Windows' own decoder
KBIT = ((0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320), (0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160))


def frame(d, o):
    """(length, what has to stay the same) of the mp3 frame at o, or None"""
    if o + 4 > len(d) or d[o] != 0xFF or d[o + 1] & 0xE6 != 0xE2 or d[o + 1] & 0x18 == 8: return None
    v, br, sr = d[o + 1] >> 3 & 3, d[o + 2] >> 4, d[o + 2] >> 2 & 3
    if br in (0, 15) or sr == 3: return None
    hz = (44100, 48000, 32000)[sr] >> (0 if v == 3 else 1 if v == 2 else 2)
    return (144 if v == 3 else 72) * KBIT[v != 3][br] * 1000 // hz + (d[o + 2] >> 1 & 1), (v, hz, 1 if d[o + 3] >> 6 == 3 else 2)


def mp3(d):
    """Only whole frames of one kind go to Windows, so tags, covers and rubbish between them don't matter. Lame's note says how much to cut off"""
    o = 0; n = len(d); kind = None; at = []; skip = cut = 0
    while d[o:o + 3] == b"ID3" and o + 10 <= n: o += 10 + (d[o + 6] << 21 | d[o + 7] << 14 | d[o + 8] << 7 | d[o + 9]) + (10 if d[o + 5] & 16 else 0)
    while o + 4 <= n:
        f = frame(d, o)
        if f and (kind is None or f[1] == kind) and o + f[0] <= n:
            g = frame(d, o + f[0])
            if g and g[1] == f[1] or (kind and (o + f[0] + 4 > n or d[o + f[0]:o + f[0] + 3] == b"TAG" or at[-1][1] == o)):
                if kind is None: kind = f[1]
                at.append((o, o + f[0])); o += f[0]; continue
        o = d.find(b"\xff", o + 1)
        if o < 0: break
    if not at: raise ValueError("no mp3 sound in it")
    v, hz, ch = kind; per = 1152 if v == 3 else 576; a, b = at[0]; i = a + 4 + ((32 if ch == 2 else 17) if v == 3 else (17 if ch == 2 else 9))
    if d[i:i + 4] in (b"Xing", b"Info"):
        fl = struct.unpack_from(">I", d, i + 4)[0]; j = i + 8 + 4 * (fl & 1) + 4 * (fl >> 1 & 1) + 100 * (fl >> 2 & 1) + 4 * (fl >> 3 & 1)
        if j + 24 <= b and d[j:j + 4] in (b"LAME", b"Lavf", b"Lavc", b"L3.9"): x = int.from_bytes(d[j + 21:j + 24], "big"); skip, cut = (x >> 12) + 529, max(0, (x & 4095) - 529)
        at = at[1:]
    elif d[a + 36:a + 40] == b"VBRI": at = at[1:]
    if len(at) * per > MOST_S * hz: raise ValueError("it is longer than an hour")
    x = mf(b"".join(d[p:q] for p, q in at), ch, hz)
    if skip: skip = max(0, skip - (len(at) * per - len(x)) % per)      # Windows has left out the decoder's own delay already (528)
    if len(x) > skip + cut: x = x[skip:len(x) - cut]
    return hz, x, -1


def guid(s):
    h = bytes.fromhex(s.replace("-", "")); return ctypes.create_string_buffer(h[3::-1] + h[5:3:-1] + h[7:5:-1] + h[8:], 16)


def call(p, k, *a, ok=True):
    """Method k of a COM thing"""
    t = [ctypes.c_void_p] + [type(x) if isinstance(x, ctypes._SimpleCData) else ctypes.c_void_p for x in a]
    r = ctypes.WINFUNCTYPE(ctypes.c_long, *t)(ctypes.cast(p, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p)))[0][k])(p, *a)
    if ok and r < 0: raise ValueError("Windows can't read it (0x%08X)" % (r & 0xFFFFFFFF))
    return r


_mf = None


def mf_start():
    """Media Foundation, or NoMF"""
    global _mf
    if _mf is None:
        try:
            if os.environ.get("RYKERS_NO_MF"): raise OSError("switched off for a test")
            sysd = os.path.join(os.environ.get("SystemRoot") or r"C:\Windows", "System32"); L = {n: ctypes.WinDLL(os.path.join(sysd, n + ".dll")) for n in ("ole32", "shlwapi", "mfplat", "mfreadwrite")}
            L["shlwapi"].SHCreateMemStream.restype = ctypes.c_void_p; L["shlwapi"].SHCreateMemStream.argtypes = [ctypes.c_char_p, ctypes.c_uint]
            L["ole32"].CoInitializeEx(None, 0); r = L["mfplat"].MFStartup(0x20070, 1)
            if r < 0: raise OSError("0x%08X" % (r & 0xFFFFFFFF))
            n, p, k = ctypes.c_uint(), ctypes.c_void_p(), ctypes.create_string_buffer(AUDIO.raw + b"\x55\0\0\0" + AUDIO.raw[4:], 32)       # is there a decoder for mp3?
            r = L["mfplat"].MFTEnumEx(ctypes.byref(DECODER), 0x3F, ctypes.byref(k), None, ctypes.byref(p), ctypes.byref(n))
            if r < 0 or not n.value: raise OSError("it has no decoder for it")
            _mf = L
        except (OSError, AttributeError) as e: _mf = NoMF(str(e))
    if isinstance(_mf, NoMF): raise _mf
    return _mf


MAJOR, SUB, AUDIO, FLOAT = guid("48eba18e-f8c9-4687-bf11-0a74c9f96a8f"), guid("f7e34c9a-42e8-4714-b74b-cb29d72c35e5"), guid("73647561-0000-0010-8000-00aa00389b71"), guid("00000003-0000-0010-8000-00aa00389b71")
CHANNELS, HERTZ, MIME, ATTR = guid("37e48bf5-645e-4c5b-89de-ada9e29b696a"), guid("5faeeae7-0290-4c31-9e8a-c534f68d9dba"), guid("fc358289-3cb6-460c-a424-b6681260375a"), guid("2cd2d921-c447-44a7-a13c-4adabfc247e3")
DECODER = guid("9ea73fb4-ef7a-4559-8d5d-719d8f0426c7")


def mf(d, ch, hz):
    L = mf_start(); P = ctypes.c_void_p; D = ctypes.c_uint; have = []; out = []; got = 0

    def new(f, *a):
        p = P(); r = f(*a, ctypes.byref(p))
        if r < 0: raise ValueError("Windows can't read it (0x%08X)" % (r & 0xFFFFFFFF))
        have.append(p); return p
    try:
        st = P(L["shlwapi"].SHCreateMemStream(d, len(d)))
        if not st: raise MemoryError
        have.append(st); bs = new(L["mfplat"].MFCreateMFByteStreamOnStream, st); at = P(); call(bs, 0, ctypes.byref(ATTR), ctypes.byref(at)); have.append(at)
        call(at, 25, ctypes.byref(MIME), ctypes.c_wchar_p("audio/mpeg"))
        rd = new(L["mfreadwrite"].MFCreateSourceReaderFromByteStream, bs, None); mt = new(L["mfplat"].MFCreateMediaType)
        call(mt, 24, ctypes.byref(MAJOR), ctypes.byref(AUDIO)); call(mt, 24, ctypes.byref(SUB), ctypes.byref(FLOAT)); call(rd, 7, D(0xFFFFFFFD), None, mt)
        now = P(); call(rd, 6, D(0xFFFFFFFD), ctypes.byref(now)); have.append(now); a, b = D(), D(); call(now, 7, ctypes.byref(CHANNELS), ctypes.byref(a)); call(now, 7, ctypes.byref(HERTZ), ctypes.byref(b)); wch, whz = a.value, b.value
        if whz != hz or not 1 <= wch <= 2: raise ValueError("Windows reads it as %d channels at %d Hz" % (wch, whz))
        while True:
            i, fl, t, s = D(), D(), ctypes.c_longlong(), P(); r = call(rd, 9, D(0xFFFFFFFD), D(0), ctypes.byref(i), ctypes.byref(fl), ctypes.byref(t), ctypes.byref(s), ok=False)
            if s:
                buf = P()
                try:
                    call(s, 41, ctypes.byref(buf)); q, n = P(), D(); call(buf, 3, ctypes.byref(q), None, ctypes.byref(n))
                    try: out.append(short(np.frombuffer(ctypes.string_at(q, n.value // 4 * 4), "<f4"))); got += len(out[-1])
                    finally: call(buf, 4, ok=False)
                finally:
                    if buf: call(buf, 2, ok=False)
                    call(s, 2, ok=False)
            if r < 0 or fl.value & 0x33 or got > MOST_S * hz * wch: break      # error, end, another kind of sound from here on: what we have
    finally:
        for p in reversed(have): call(p, 2, ok=False)
    if not got: raise ValueError("Windows found no sound in it")
    x = np.concatenate(out); x = x[:len(x) // wch * wch].reshape(-1, wch); return x[:, :1] if ch == 1 else x


# ---------------------------------------------------------------- Ogg Vorbis (written from the public specification, xiph.org "Vorbis I")
def packets(d):
    """[(packet, position in samples told by the page it ends on, or -1)] of the first Vorbis stream"""
    o, mine, part, out = 0, None, None, []
    while True:
        if d[o:o + 4] != b"OggS":
            o = d.find(b"OggS", o)
            if o < 0: break
            part = None
        if o + 27 > len(d): break
        fl, pos, ser, k = d[o + 5], struct.unpack_from("<q", d, o + 6)[0], d[o + 14:o + 18], d[o + 26]; seg = d[o + 27:o + 27 + k]; p = o + 27 + k; o = p + sum(seg)
        if mine is None and fl & 2 and d[p:p + 7] == b"\x01vorbis": mine = ser
        if ser != mine or mine is None: continue
        if not fl & 1: part = b""
        last = -1
        for s in seg:
            if part is not None: part += d[p:p + s]
            p += s
            if s < 255:
                if part is not None: out.append([part, -1]); last = len(out) - 1
                part = b""
        if last >= 0 and pos >= 0: out[last][1] = pos
        if fl & 4: break
    return out


class Bits:
    """For the headers"""
    def __init__(s, b): s.v, s.p, s.n = int.from_bytes(b, "little"), 0, len(b) * 8
    def __call__(s, n):
        if s.p + n > s.n: raise ValueError("its header is cut off")
        r = s.v >> s.p & (1 << n) - 1; s.p += n; return r


LOOK = 10


class Book:
    def __init__(s, r):
        if r(24) != 0x564342: raise ValueError("its header is damaged")
        s.dims, n = r(16), r(24); L = [0] * n if n <= 65536 else None
        if L is None or not s.dims: raise ValueError("its header is damaged")
        if r(1):
            i, l = 0, r(5) + 1
            while i < n:
                k = r((n - i).bit_length()); L[i:i + k] = [l] * k; i += k; l += 1
                if i > n or l > 33: raise ValueError("its header is damaged")
        else:
            some = r(1)
            for i in range(n):
                if not some or r(1): L[i] = r(5) + 1
        t = r(4); s.vq = None
        if t in (1, 2):
            f = lambda x: math.ldexp((x & 0x1FFFFF) * (-1 if x >> 31 else 1), (x >> 21 & 1023) - 788)
            lo, dl, vb, seq = f(r(32)), f(r(32)), r(4) + 1, r(1); k = n * s.dims
            if k > 1 << 21 or not math.isfinite(lo) or not math.isfinite(dl): raise ValueError("its header is damaged")
            if t == 1:
                k = int(round(n ** (1 / s.dims)))
                while k ** s.dims > n: k -= 1
                while (k + 1) ** s.dims <= n: k += 1
            m = np.array([r(vb) for _ in range(k)], np.float64); e = np.arange(n)
            ix = np.stack([e // k ** j % k for j in range(s.dims)], 1) if t == 1 else e[:, None] * s.dims + np.arange(s.dims)
            v = m[ix] * dl + lo; s.vq = np.concatenate([np.cumsum(v, 1) if seq else v, np.zeros((1, s.dims))]).astype(np.float32)      # word -1: nothing
        elif t: raise ValueError("its header is damaged")
        s.tab, s.len, s.long = [-1] * (1 << LOOK), [0] * (1 << LOOK), {}; mark = [0] * 34; used = [i for i in range(n) if L[i]]
        for i in used:                                        # the codes, in the order the specification gives them out
            l = L[i]; c = mark[l]
            if c >> l: raise ValueError("its header is damaged")
            j = l
            while j > 0:
                if mark[j] & 1:
                    if j == 1: mark[1] += 1
                    else: mark[j] = mark[j - 1] << 1
                    break
                mark[j] += 1; j -= 1
            e = c
            for j in range(l + 1, 33):
                if mark[j] >> 1 != e: break
                e = mark[j]; mark[j] = mark[j - 1] << 1
            w = int(format(c, "0%db" % l)[::-1], 2)
            if l <= LOOK: s.tab[w::1 << l] = [i] * len(range(w, 1 << LOOK, 1 << l)); s.len[w::1 << l] = [l] * len(range(w, 1 << LOOK, 1 << l))
            else: s.long.setdefault(l, {})[w] = i
        if len(used) == 1: s.tab, s.len = [used[0]] * (1 << LOOK), [1] * (1 << LOOK)      # a book of one word: one bit, whatever it is
        s.longs = sorted(s.long.items())

    def slow(s, w):
        """A code longer than LOOK bits: (entry, its length); entry -1: none has it"""
        for l, t in s.longs:
            i = t.get(w & (1 << l) - 1)
            if i is not None: return i, l
        return -1, 0


class Short(Exception):
    pass


ilog = int.bit_length
DB = 10 ** ((np.arange(256) - 255) * 0.02734375)        # floor1_inverse_dB_table: 140 dB in 256 steps


def line(x0, y0, x1, y1, x):
    k = abs(y1 - y0) * (x - x0) // (x1 - x0); return y0 - k if y1 < y0 else y0 + k


class Vorbis:
    def __init__(s, pk):
        if len(pk) < 3 or pk[0][:7] != b"\x01vorbis" or len(pk[0]) < 30 or pk[2][:7] != b"\x05vorbis": raise ValueError("an ogg without its header")
        v, s.ch, s.hz = struct.unpack_from("<IBI", pk[0], 7); s.size = 1 << (pk[0][28] & 15), 1 << (pk[0][28] >> 4)
        if v or not 1 <= s.ch <= 8 or not 1000 <= s.hz <= 192000 or not 64 <= s.size[0] <= s.size[1] <= 8192: raise ValueError("an ogg of a kind we can't read")
        r = Bits(pk[2][7:]); s.books = [Book(r) for _ in range(r(8) + 1)]; bk = lambda i: s.books[i]
        for _ in range(r(6) + 1): r(16)
        s.floors, s.res, s.maps = [], [], []
        try:
            for _ in range(r(6) + 1):
                if r(16) != 1: raise ValueError("an ogg from a very old maker (floor 0)")
                pc = [r(4) for _ in range(r(5))]; C = []
                for _ in range(max(pc, default=-1) + 1): dim, sub = r(3) + 1, r(2); m = bk(r(8)) if sub else None; C.append((dim, sub, m, [(lambda k: bk(k - 1) if k else None)(r(8)) for _ in range(1 << sub)]))
                mul, rb = r(2) + 1, r(4); X = [0, 1 << rb]
                for c in pc: X += [r(rb) for _ in range(C[c][0])]
                if len(set(X)) != len(X) or len(X) > 65: raise ValueError("its header is damaged")
                lo = [max((j for j in range(i) if X[j] < X[i]), key=lambda j: X[j], default=0) for i in range(len(X))]; hi = [min((j for j in range(i) if X[j] > X[i]), key=lambda j: X[j], default=0) for i in range(len(X))]
                s.floors.append(([C[c] for c in pc], mul, X, lo, hi, sorted(range(len(X)), key=lambda i: X[i])))
            for _ in range(r(6) + 1):
                t, a, b, size, n, cb = r(16), r(24), r(24), r(24) + 1, r(6) + 1, r(8); cas = []
                for _ in range(n): k = r(3); cas.append(k | r(5) << 3 if r(1) else k)
                B = [[bk(r(8)) if c >> p & 1 else None for p in range(8)] for c in cas]; cb = bk(cb)
                if t > 2 or b < a or any(x is not None and (x.vq is None or size % x.dims) for y in B for x in y) or not cb.len or n ** cb.dims > 1 << 40: raise ValueError("its header is damaged")
                s.res.append((t, a, b, size, n, cb, B, max((p + 1 for y in B for p in range(8) if y[p]), default=0)))
            for _ in range(r(6) + 1):
                if r(16): raise ValueError("its header is damaged")
                sub = r(4) + 1 if r(1) else 1; k = ilog(s.ch - 1); cp = [(r(k), r(k)) for _ in range(r(8) + 1)] if r(1) else []; r(2); mux = [r(4) for _ in range(s.ch)] if sub > 1 else [0] * s.ch
                S = [(r(8), s.floors[r(8)], s.res[r(8)]) for _ in range(sub)]
                if any(m == a or m >= s.ch or a >= s.ch for m, a in cp): raise ValueError("its header is damaged")
                s.maps.append((cp, mux, [S[m] for m in mux], S))
            s.modes = [(r(1), r(32), s.maps[r(8)]) for _ in range(r(6) + 1)]
        except IndexError: raise ValueError("its header is damaged") from None
        s.mb = ilog(len(s.modes) - 1); s.win, s.rot = {}, {}

    def one(s, b):
        """A packet -> (block size, size before, size after, spectrum [channel, half]), or None"""
        nb = len(b) * 8
        if not nb or b[0] & 1: return None
        a = np.frombuffer(b + b"\0" * 12, "u1").astype(np.uint64); w = a[:-3] | a[1:-2] << np.uint64(8) | a[2:-1] << np.uint64(16) | a[3:] << np.uint64(24)
        W = (w[:, None] >> np.arange(8, dtype=np.uint64) & np.uint64(0xFFFFFF)).ravel().tolist(); M = (1 << LOOK) - 1; top = nb + 32      # the next 24 bits at every bit
        big = W[1] & (1 << s.mb) - 1; p = 1 + s.mb
        if big >= len(s.modes): return None
        flag, _, (cp, mux, of, S) = s.modes[big]; n = s.size[flag]; bf = af = n
        if flag: bf, af = s.size[W[p] & 1], s.size[W[p] >> 1 & 1]; p += 2
        h = n // 2; Y = []

        def word(k):
            nonlocal p
            if p >= nb: raise Short
            x = W[p]; e = k.tab[x & M]
            if e >= 0: p += k.len[x & M]
            else:
                e, l = k.slow(x | (W[p + 16] >> 8 << 24 if p + 16 < len(W) else 0)); p += l
                if e < 0: raise Short
            if p > nb: raise Short
            return e
        for c in range(s.ch):
            C, mul, X, lo, hi, order = of[c][1]; y = None
            try:
                if p < nb and W[p] & 1:
                    p += 1; rg = (256, 128, 86, 64)[mul - 1]; k = ilog(rg - 1); y = [W[p] & (1 << k) - 1, W[p + k] & (1 << k) - 1]; p += 2 * k
                    if p > nb: raise Short
                    for dim, sub, m, sb in C:
                        v = word(m) if sub else 0
                        for _ in range(dim): q = sb[v & (1 << sub) - 1]; v >>= sub; y.append(word(q) if q else 0)
                else: p += 1
            except Short: y = None; p = top
            if y is None: Y.append(None); continue
            on = [True, True] + [False] * (len(X) - 2)
            for i in range(2, len(X)):
                a_, b_ = lo[i], hi[i]; pr = line(X[a_], y[a_], X[b_], y[b_], X[i]); v = y[i]; up, dn = rg - pr, pr
                if v:
                    on[a_] = on[b_] = on[i] = True
                    if v >= 2 * min(up, dn): y[i] = v - dn + pr if up > dn else pr - v + up - 1
                    else: y[i] = pr - (v + 1) // 2 if v & 1 else pr + v // 2
                else: y[i] = pr
            xs = [X[i] for i in order if on[i]]; ys = [min(255, max(0, y[i] * mul)) for i in order if on[i]]
            if xs[-1] < h: xs.append(h); ys.append(ys[-1])
            Y.append((xs, ys))
        go = [y is not None for y in Y]
        for m, a_ in cp:
            if go[m] or go[a_]: go[m] = go[a_] = True
        R = np.zeros((s.ch, h), np.float32)
        for k, (_, _, rs) in enumerate(S):
            cs = [c for c in range(s.ch) if mux[c] == k]
            if not cs or not any(go[c] for c in cs): continue
            t, beg, end, size, ncl, cb, B, passes = rs; group = [go[c] for c in cs]; q = len(cs)
            if t == 2: group, lim = [True], h * q
            else: lim = h
            beg, end = min(beg, lim), min(end, lim); parts = (end - beg) // size; cw = cb.dims; T = np.zeros((len(group), lim), np.float32); hits = {}; cl = [[0] * (parts + cw) for _ in group]
            try:
                for ps in range(passes):
                    i = 0
                    while i < parts:
                        if ps == 0:
                            for j, g in enumerate(group):
                                if g:
                                    v = word(cb); z = cl[j]
                                    for u in range(cw - 1, -1, -1): z[i + u] = v % ncl; v //= ncl
                        for i in range(i, min(i + cw, parts)):
                            for j, g in enumerate(group):
                                if g:
                                    k2 = B[cl[j][i]][ps]
                                    if k2 is None: continue
                                    f = hits.get((ps, k2))
                                    if f is None: f = hits[ps, k2] = ([], [])
                                    f[0].append(j * lim + beg + i * size); e_ = f[1]; tab, ln = k2.tab, k2.len
                                    for _ in range(size // k2.dims):          # nearly all the time goes here: word(), written out
                                        x = W[p]; e = tab[x & M]
                                        if e >= 0: p += ln[x & M]
                                        else:
                                            e, l = k2.slow(x | (W[p + 16] >> 8 << 24 if p + 16 < len(W) else 0)); p += l
                                            if e < 0: raise Short
                                        if p > nb: raise Short
                                        e_.append(e)
                        i += 1
            except (Short, IndexError): p = top
            F = T.reshape(-1)
            for (_, k2), (o, e) in hits.items():
                per = size // k2.dims; e += [-1] * (len(o) * per - len(e))          # the partition the packet ended in
                v = k2.vq[e].reshape(len(o), per, k2.dims); v = v.transpose(0, 2, 1).reshape(len(o), size) if t == 0 else v.reshape(len(o), size)
                F[(np.array(o)[:, None] + np.arange(size))] += v            # partitions of one pass never lie over each other
            if t == 2: R[cs] = T.reshape(h, q).T
            else: R[[c for c, g in zip(cs, group) if g]] = T[[j for j, g in enumerate(group) if g]]
        for m, a_ in reversed(cp):
            x, y = R[m].copy(), R[a_].copy(); up = x > 0; on = y > 0
            R[m] = np.where(on, x, np.where(up, x + y, x - y)); R[a_] = np.where(on, np.where(up, x - y, x + y), x)
        for c, y in enumerate(Y):
            if y is None: R[c] = 0; continue
            xs, ys = np.array(y[0]), np.array(y[1]); d = np.diff(xs); g = np.repeat(np.arange(len(d)), d); k = np.arange(len(g)) - xs[g]; dy = np.diff(ys)
            R[c] *= DB[(ys[g] + np.sign(dy)[g] * (np.abs(dy)[g] * k // d[g]))[:h]].astype(np.float32)
        return n, bf, af, R

    def window(s, n, bf, af):
        w = s.win.get((n, bf, af))
        if w is None:
            def rise(k):
                k = min(n, k); x = np.ones(n // 2, np.float32); a = n // 4 - k // 4; x[:a] = 0; x[a:a + k // 2] = np.sin(np.pi / 2 * np.sin((np.arange(k // 2) + .5) / k * np.pi) ** 2); return x
            s.win[n, bf, af] = w = np.concatenate([rise(bf), rise(af)[::-1]])
        return w

    def back(s, n, X):
        """[blocks * channels, n / 2] -> [.., n]"""
        if n not in s.rot: n0 = .5 + n / 4; k = np.arange(n // 2); s.rot[n] = np.exp(2j * np.pi * k * n0 / n).astype(np.complex64), (n * np.exp(1j * np.pi * (np.arange(n) + n0) / n)).astype(np.complex64)
        a, b = s.rot[n]; return (np.fft.ifft(X * a, n, axis=1).astype(np.complex64) * b).real


def ogg(d):
    pk = packets(d); V = Vorbis([p for p, _ in pk[:3]]); out, end, group = [], -1, []; prev = 0; carry = np.zeros((V.ch, 0), np.float32); made = 0

    def flush():
        """All blocks of the group: the inverse transform side by side, then laid over each other"""
        nonlocal carry, made, prev
        at, mid = [], 0          # the middle of each block, counted from the middle of the last block before
        for n, _, _, _ in group: mid += prev // 4 + n // 4 if prev else 0; at.append(mid); prev = n
        first = group[0][0] // 2 if not carry.shape[1] else 0; buf = np.zeros((V.ch, first + mid + V.size[1]), np.float32); buf[:, first:first + carry.shape[1]] = carry
        for n in {g[0] for g in group}:
            I = [i for i, g in enumerate(group) if g[0] == n]; y = V.back(n, np.concatenate([group[i][3] for i in I])).reshape(len(I), V.ch, n)
            for i, z in zip(I, y): o = first + at[i] - n // 2; q = max(0, -o); buf[:, o + q:o + n] += (z * V.window(n, *group[i][1:3]))[:, q:]
        out.append(short(buf[:min(V.ch, 2), first:first + mid].T)); made += mid; carry = buf[:, first + mid:].copy(); group.clear()
    for p, pos in pk[3:]:
        g = V.one(p)
        if g: group.append(g)
        if pos >= 0: end = pos
        if len(group) >= 64: flush()
        if made > MOST_S * V.hz: raise ValueError("it is longer than an hour")
    if group: flush()
    if not made: raise ValueError("no sound in it")
    x = np.concatenate(out); return V.hz, x[:end] if 0 < end < len(x) else x, -1


# ---------------------------------------------------------------- all together
def short(x):
    return (np.clip(np.nan_to_num(x), -1, 1) * 32767).astype(np.int16)


def slower(x, k):
    """Every k-th sample, with what is too high for that taken out first"""
    n = np.arange(-24 * k, 24 * k + 1); h = np.sinc(n * .92 / k) * np.hanning(len(n) + 2)[1:-1]; h /= h.sum()
    return np.clip(np.rint(np.stack([np.convolve(x[:, c], h, "same")[::k] for c in range(x.shape[1])], 1)), -32768, 32767).astype(np.int16)


SIX = np.array(((.866, .5), (.5, .866), (.707, .707), (0, 0), (.98, .174), (.174, .98)))      # front, front, middle, bass, back, back -> two, as Blender mixed them


def decode(d):
    """A sound file's bytes -> (rate, frames as int16 [n, 1 or 2], loop start or -1). ValueError: why not. NoMF: an mp3 on a Windows without its decoder"""
    if d[:4] == b"RIFF" and d[8:12] == b"WAVE": hz, x, loop = wav(d)
    elif d[:4] == b"OggS": hz, x, loop = ogg(d)
    elif d[:3] == b"ID3" or b"\xff" in d[:4096]: hz, x, loop = mp3(d)
    else: raise ValueError("not a sound file we know")
    x = short(x @ SIX / 32767) if x.shape[1] == 6 else x[:, :2]
    if hz > MOST_HZ and hz % 2 == 0: x = slower(x, 2); loop = loop // 2 if loop > 0 else loop; hz //= 2
    if not 4000 <= hz <= MOST_HZ: raise ValueError("%d Hz" % hz)
    if not len(x): raise ValueError("it is empty")
    return hz, x, loop if -1 <= loop < len(x) else 0


def put(path, hz, x, loop):
    """As mapsounds.put"""
    ch = x.shape[1]; b = np.ascontiguousarray(x, "<i2").tobytes(); c = b"" if loop < 0 else b"cue " + struct.pack("<II", 28, 1) + struct.pack("<II4sIII", 1, loop, b"data", 0, 0, loop)
    body = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, ch, hz, hz * ch * 2, ch * 2, 16) + b"data" + struct.pack("<I", len(b)) + b + c
    with open(path + ".tmp", "wb") as f: f.write(b"RIFF" + struct.pack("<I", len(body)) + body)
    os.replace(path + ".tmp", path)


def limit(p):
    """Seconds of processor time this file may take"""
    try:
        with open(p, "rb") as f: return FILE_S + (OGG_S * os.path.getsize(p) / 1e6 if f.read(4) == b"OggS" else 0)
    except OSError: return FILE_S


def worker():
    """The second process: a line [file, wav, seconds] in, a line [result, reason] out. Ends itself when a file takes too long, or when nobody asks any more"""
    K = ctypes.WinDLL("kernel32"); K.SetErrorMode(3)          # no message box when it falls over
    lim = (ctypes.c_ulonglong * 18)(); lim[2] = 0x1100; lim[14] = MEMORY; K.CreateJobObjectW.restype = ctypes.c_void_p; K.GetCurrentProcess.restype = ctypes.c_void_p; job = K.CreateJobObjectW(None, None)
    if K.SetInformationJobObject(ctypes.c_void_p(job), 9, lim, 144): K.AssignProcessToJobObject(ctypes.c_void_p(job), ctypes.c_void_p(K.GetCurrentProcess()))
    due = [None]

    def watch():
        while True:
            time.sleep(.2); t = due[0]
            if t and (time.process_time() > t[0] or time.monotonic() > t[1]): os._exit(9)
    threading.Thread(target=watch, daemon=True).start(); say = sys.stdout; sys.stdout = sys.stderr
    for ln in sys.stdin:
        src, dst, s = json.loads(ln); due[0] = (time.process_time() + s, time.monotonic() + s * SLOW)
        try:
            if os.path.getsize(src) > MOST_IN: raise ValueError("it is too big for a sound")
            with open(src, "rb") as f: d = f.read()
            put(dst, *decode(d)); r = ["ok", ""]
        except NoMF as e: r = ["no mf", str(e)]
        except MemoryError: r = ["bad", "it needs too much memory"]
        except Exception as e:
            if "access violation" in str(e): os._exit(5)          # Windows' reader broke something in here: a fresh process for the next one
            r = ["bad", str(e) if isinstance(e, ValueError) and str(e) else "%s: %s" % (type(e).__name__, e)]
        d = None; due[0] = None; say.write(json.dumps(r) + "\n"); say.flush()


class Reader:
    """The second process, seen from here; it is started again when it had to be stopped"""
    def __init__(s): s.p = None

    def start(s):
        s.p = subprocess.Popen([sys.executable, "-I", "-B", os.path.abspath(__file__), "--worker"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8", creationflags=0x08000000); s.q = queue.Queue()
        threading.Thread(target=lambda p, q: ([q.put(l) for l in p.stdout], q.put(None)), args=(s.p, s.q), daemon=True).start()

    def make(s, src, dst, most):
        """(result, reason): ok, bad, slow, no mf"""
        if not s.p or s.p.poll() is not None: s.start()
        late = False
        try:
            s.p.stdin.write(json.dumps([src, dst, most]) + "\n"); s.p.stdin.flush(); a = s.q.get(timeout=most * SLOW + 20)
        except OSError: a = None
        except queue.Empty: a = None; late = True
        if a: return json.loads(a)
        s.p.kill(); rc = s.p.wait(); s.p = None
        return ["slow", "it took too long"] if late or rc == 9 else ["bad", "the reader fell over (0x%X)" % (rc & 0xFFFFFFFF)]

    def stop(s):
        if s.p:
            try: s.p.stdin.close(); s.p.wait(10)
            except (OSError, subprocess.TimeoutExpired): s.p.kill()


def main(lst):
    L = json.load(open(lst, encoding="utf-8")); R = Reader(); left = 0; silent = 0; lost = 0.0; t0 = time.perf_counter()
    for src, dst in L:
        t = time.perf_counter(); r, why = R.make(src, dst, limit(src) if lost < WASTE_S else SHORT_S)
        if r == "ok": continue
        for p in (dst + ".tmp",):
            if os.path.isfile(p): os.remove(p)
        if r == "no mf":
            if not silent: print("This Windows can't read mp3 (%s): those sounds are left out. On a Windows N, the Media Feature Pack (Settings, Optional features) adds it." % why)
            silent += 1; continue
        if r == "slow": lost += time.perf_counter() - t
        left += 1; print("left out: %s: %s" % (os.path.basename(src), why), flush=True)
    R.stop(); print("SOUNDS done, %d of %d made, %d could not be read, %d mp3 left out, %.1f s" % (len(L) - left - silent, len(L), left, silent, time.perf_counter() - t0)); return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--worker"]: worker()
    elif len(sys.argv) == 2: sys.exit(main(sys.argv[1]))
    else: print(__doc__); sys.exit(2)
