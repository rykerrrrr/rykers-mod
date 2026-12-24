"""VTF reader (versions 7.0-7.5): top mip of frame 0 / face 0 / slice 0 to an RGBA numpy array."""
import concurrent.futures, hashlib, os, struct, threading, zlib
import numpy as np

FMT = {0: "RGBA8888", 1: "ABGR8888", 2: "RGB888", 3: "BGR888", 4: "RGB565", 5: "I8", 6: "IA88", 7: "P8",
       8: "A8", 9: "RGB888_BLUESCREEN", 10: "BGR888_BLUESCREEN", 11: "ARGB8888", 12: "BGRA8888",
       13: "DXT1", 14: "DXT3", 15: "DXT5", 16: "BGRX8888", 17: "BGR565", 18: "BGRX5551", 19: "BGRA4444",
       20: "DXT1_ONEBITALPHA", 21: "BGRA5551", 22: "UV88", 23: "UVWQ8888", 24: "RGBA16161616F",
       25: "RGBA16161616", 26: "UVLX8888"}
BPP = {0: 4, 1: 4, 2: 3, 3: 3, 4: 2, 5: 1, 6: 2, 8: 1, 9: 3, 10: 3, 11: 4, 12: 4, 16: 4, 17: 2,
       18: 2, 19: 2, 21: 2, 22: 2, 23: 4, 24: 8, 25: 8, 26: 4}
DXT = {13: 8, 20: 8, 14: 16, 15: 16}  # bytes per 4x4 block


def mip_size(fmt, w, h):
    if fmt in DXT:
        return max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * DXT[fmt]
    if fmt not in BPP:
        raise ValueError("VTF format %s not supported" % FMT.get(fmt, fmt))
    return w * h * BPP[fmt]


def _565(c):
    r = ((c >> 11) & 31).astype(np.uint32); g = ((c >> 5) & 63).astype(np.uint32); b = (c & 31).astype(np.uint32)
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], -1).astype(np.int32)


def _color_blocks(blk, dxt1):
    """blk: (N, 8) uint8 colour part. Returns (N, 16, 4) uint8 RGBA."""
    c0 = blk[:, 0].astype(np.uint16) | (blk[:, 1].astype(np.uint16) << 8)
    c1 = blk[:, 2].astype(np.uint16) | (blk[:, 3].astype(np.uint16) << 8)
    p0, p1 = _565(c0), _565(c1)
    n = len(blk)
    pal = np.zeros((n, 4, 4), np.int32)
    pal[:, 0, :3], pal[:, 1, :3] = p0, p1
    pal[:, :, 3] = 255
    four = (c0 > c1) | (not dxt1)
    pal[:, 2, :3] = np.where(four[:, None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
    pal[:, 3, :3] = np.where(four[:, None], (p0 + 2 * p1) // 3, 0)
    if dxt1:
        pal[:, 3, 3] = np.where(four, 255, 0)
    bits = blk[:, 4:8].astype(np.uint32)
    bits = bits[:, 0] | (bits[:, 1] << 8) | (bits[:, 2] << 16) | (bits[:, 3] << 24)
    sel = (bits[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
    return np.take_along_axis(pal, sel[:, :, None].astype(np.int64).repeat(4, 2), 1).astype(np.uint8)


def _dxt5_alpha(blk):
    a0 = blk[:, 0].astype(np.int32); a1 = blk[:, 1].astype(np.int32)
    n = len(blk)
    pal = np.zeros((n, 8), np.int32)
    pal[:, 0], pal[:, 1] = a0, a1
    big = a0 > a1
    for i in range(1, 7):
        pal[:, i + 1] = np.where(big, ((7 - i) * a0 + i * a1) // 7, 0)
    for i in range(1, 5):
        pal[:, i + 1] = np.where(big, pal[:, i + 1], ((5 - i) * a0 + i * a1) // 5)
    pal[:, 6] = np.where(big, pal[:, 6], 0)
    pal[:, 7] = np.where(big, pal[:, 7], 255)
    bits = np.zeros(n, np.uint64)
    for i in range(6):
        bits |= blk[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
    sel = (bits[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)
    return np.take_along_axis(pal, sel.astype(np.int64), 1).astype(np.uint8)


def _unblock(px, w, h):
    bw, bh = max(1, (w + 3) // 4), max(1, (h + 3) // 4)
    img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return img[:h, :w]


def decode(fmt, w, h, buf):
    if fmt in DXT:
        bs = DXT[fmt]
        blk = np.frombuffer(buf, np.uint8, mip_size(fmt, w, h)).reshape(-1, bs)
        if bs == 8:
            px = _color_blocks(blk, True)
        else:
            px = _color_blocks(blk[:, 8:], False)
            if fmt == 15:
                px[:, :, 3] = _dxt5_alpha(blk[:, :8])
            else:  # DXT3: explicit 4 bit alpha
                a = blk[:, :8]
                nib = np.stack([a & 15, a >> 4], -1).reshape(-1, 16)
                px[:, :, 3] = nib * 17
        return _unblock(px, w, h)
    n = w * h
    a = np.frombuffer(buf, np.uint8, n * BPP[fmt]).reshape(h, w, BPP[fmt])
    out = np.full((h, w, 4), 255, np.uint8)
    if fmt == 0: out[:] = a
    elif fmt == 1: out[..., 0], out[..., 1], out[..., 2], out[..., 3] = a[..., 3], a[..., 2], a[..., 1], a[..., 0]
    elif fmt in (2, 9): out[..., :3] = a
    elif fmt in (3, 10): out[..., :3] = a[..., ::-1]
    elif fmt == 11: out[..., :3], out[..., 3] = a[..., 1:4], a[..., 0]
    elif fmt == 12: out[..., :3], out[..., 3] = a[..., 2::-1], a[..., 3]
    elif fmt == 16: out[..., :3] = a[..., 2::-1]
    elif fmt == 5: out[..., :3] = a[..., :1]
    elif fmt == 6: out[..., :3], out[..., 3] = a[..., :1], a[..., 1]
    elif fmt == 8: out[..., 3] = a[..., 0]
    elif fmt in (4, 17):
        c = _565(a[..., 0].astype(np.uint16) | (a[..., 1].astype(np.uint16) << 8)).astype(np.uint8)
        out[..., :3] = c if fmt == 4 else c[..., ::-1]
    elif fmt == 22: out[..., :2] = a; out[..., 2] = 0
    elif fmt in (23, 26): out[:] = a
    elif fmt == 24:  # HDR half floats: clamp to 0..1 (no tone mapping)
        f = np.frombuffer(buf, "<f2", n * 4).reshape(h, w, 4).astype(np.float32)
        out[:] = (np.clip(f, 0, 1) * 255 + 0.5).astype(np.uint8)
    elif fmt == 25:
        out[:] = (np.frombuffer(buf, "<u2", n * 4).reshape(h, w, 4) >> 8).astype(np.uint8)
    else:
        raise ValueError("VTF format %s not decoded" % FMT.get(fmt, fmt))
    return out


class VTF:
    def __init__(self, data):
        d = data
        if d[:4] != b"VTF\0":
            raise ValueError("not a VTF")
        self.version = struct.unpack_from("<2I", d, 4)
        hsize, = struct.unpack_from("<I", d, 12)
        self.width, self.height, self.flags, self.frames, _ff = struct.unpack_from("<HHIHH", d, 16)
        if not (1 <= self.width <= 16384 and 1 <= self.height <= 16384 and 1 <= self.frames <= 1024):
            raise ValueError("VTF size %dx%d, %d frames is not sane" % (self.width, self.height, self.frames))
        if len(d) < 80 or hsize > len(d):
            raise ValueError("VTF header runs past the file")
        self.fmt, = struct.unpack_from("<i", d, 52)
        self.mips = d[56]
        lfmt, = struct.unpack_from("<i", d, 57)
        lw, lh = d[61], d[62]
        minor = self.version[1]
        self.depth = struct.unpack_from("<H", d, 63)[0] if minor >= 2 else 1
        self.depth = max(1, self.depth)
        faces = 1
        if self.flags & 0x4000:  # environment map
            faces = 6
        hi_off = None
        if minor >= 3:
            nres, = struct.unpack_from("<I", d, 68)
            if nres > 32:
                raise ValueError("VTF has %d resources" % nres)
            for i in range(nres):
                tag, off = struct.unpack_from("<3sxI", d, 80 + i * 8)
                if tag == b"\x30\0\0":
                    hi_off = off
        if hi_off is None:
            hi_off = hsize + (mip_size(lfmt, lw, lh) if lfmt >= 0 and lw and lh else 0)
        # mips are stored smallest first; the full size image is last
        off = hi_off
        for m in range(self.mips - 1, 0, -1):
            mw, mh, md = max(1, self.width >> m), max(1, self.height >> m), max(1, self.depth >> m)
            off += mip_size(self.fmt, mw, mh) * md * faces * self.frames
        self.offset = off
        if off + mip_size(self.fmt, self.width, self.height) > len(d):
            raise ValueError("VTF image data runs past the end of the file")
        self.rgba = decode(self.fmt, self.width, self.height, d[off:off + mip_size(self.fmt, self.width, self.height)])

    @property
    def format_name(self):
        return FMT.get(self.fmt, str(self.fmt))


KEEP = os.path.join(os.environ["RYKERS_MAPS_OUT"], "cache", "png") if os.environ.get("RYKERS_MAPS_OUT") else None   # packed pictures, kept for the next step and the next map


def kept(name, make):
    """The packed picture of that name (a hash of its raw bytes), or make() it and keep it. Written whole, then renamed: two steps at once can't spoil it."""
    p = os.path.join(KEEP, name[:2], name)
    try:
        with open(p, "rb") as f: d = f.read()
        if len(d) > 60 and struct.pack("<I", zlib.crc32(d[:-4])) == d[-4:]:
            try: os.utime(p)   # used now: the oldest go first when it gets big (automount.trim_pictures)
            except OSError: pass
            return d[:-4]
    except OSError: pass
    d = make(); t = "%s.%d_%d" % (p, os.getpid(), threading.get_ident())
    try:
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(t, "wb") as f: f.write(d + struct.pack("<I", zlib.crc32(d)))
        os.replace(t, p)
    except OSError:   # disk full, or another step has it open: only not kept
        try: os.remove(t)
        except OSError: pass
    return d


def pool():
    """The step's own few threads (AUTOPIPE_THREADS, set by the driver from this PC's cores), or None: packing and unpacking pictures lets others run."""
    global _pool
    if _pool is None:
        n = int(os.environ.get("AUTOPIPE_THREADS") or 1)
        _pool = concurrent.futures.ThreadPoolExecutor(n) if n > 1 else False
    return _pool or None


_pool = None


def png_later(rgba):
    """png_bytes() by one of the threads: gltf.Builder.image() takes it as it is."""
    p = pool()
    return p.submit(png_bytes, rgba) if p else png_bytes(rgba)


def png_bytes(rgba, keep=True):
    h, w, c = rgba.shape
    raw = np.zeros((h, w * c + 1), np.uint8)
    raw[:, 1:] = rgba.reshape(h, w * c)
    raw = raw.reshape(-1)
    ctype = {4: 6, 3: 2, 1: 0}[c]

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)

    def make():
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, ctype, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
    if keep and KEEP and raw.size >= 1 << 16:
        return kept(hashlib.blake2b(raw, digest_size=20, salt=struct.pack("<IIB", h, w, c)).hexdigest(), make)
    return make()
