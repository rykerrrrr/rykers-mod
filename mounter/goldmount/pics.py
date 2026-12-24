"""Pictures: PNG out (and our own back in), TGA and BMP in. Numpy only."""
import struct, zlib
import numpy as np


def png(a, level=6):
    a = np.ascontiguousarray(a, np.uint8); a = a[..., None] if a.ndim == 2 else a
    h, w, c = a.shape; raw = np.zeros((h, w * c + 1), np.uint8); raw[:, 1:] = a.reshape(h, w * c)
    ch = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, {4: 6, 3: 2, 1: 0}[c], 0, 0, 0)) + ch(b"IDAT", zlib.compress(raw.tobytes(), level)) + ch(b"IEND", b"")


def unpng(b):
    """Only pictures written by png() above (no filters)."""
    w, h, _, t = struct.unpack(">IIBB", b[16:26]); c = {6: 4, 2: 3, 0: 1}[t]; at, d = 8, b""
    while at < len(b):
        n, k = struct.unpack(">I4s", b[at:at + 8])
        if k == b"IDAT": d += b[at + 8:at + 8 + n]
        at += 12 + n
    return np.frombuffer(zlib.decompress(d), np.uint8).reshape(h, w * c + 1)[:, 1:].reshape(h, w, c)


def tga(b):
    n, cm, typ, first, cnt, bits, x, y, w, h, bpp, desc = struct.unpack_from("<BBBHHBHHHHBB", b, 0); at = 18 + n
    if not (0 < w <= 4096 and 0 < h <= 4096) or typ not in (1, 2, 3, 9, 10, 11): raise ValueError("TGA kind %d" % typ)
    pal = None
    if cm: k = (bits + 7) // 8; pal = np.frombuffer(b, np.uint8, cnt * k, at).reshape(-1, k)[:, :3]; at += cnt * k
    k = (bpp + 7) // 8; need = w * h * k
    if typ < 9: a = np.frombuffer(b, np.uint8, need, at)
    else:
        out = bytearray()
        while len(out) < need and at < len(b):
            c = b[at]; at += 1; m = (c & 127) + 1
            if c & 128: out += b[at:at + k] * m; at += k
            else: out += b[at:at + k * m]; at += k * m
        a = np.frombuffer(bytes(out[:need]).ljust(need, b"\0"), np.uint8)
    a = a.reshape(h, w, k)
    if typ in (1, 9): a = pal[np.minimum(a[..., 0].astype(int) - first, len(pal) - 1)]
    elif k == 1: a = np.repeat(a, 3, 2)
    elif k == 2: v = a[..., 0].astype(int) | a[..., 1].astype(int) << 8; a = np.stack([(v >> s & 31) * 255 // 31 for s in (0, 5, 10)], -1).astype(np.uint8)
    a = a[..., :3][..., ::-1]
    if not desc & 32: a = a[::-1]
    return a[:, ::-1] if desc & 16 else a


def bmp(b):
    if b[:2] != b"BM": raise ValueError("not a BMP")
    off, hs, w, h, _, bpp, comp = struct.unpack_from("<IIiiHHI", b, 10)
    if comp or bpp not in (8, 24, 32) or not (0 < w <= 4096 and 0 < abs(h) <= 4096): raise ValueError("BMP kind")
    k = bpp // 8; s = (w * k + 3) // 4 * 4; a = np.frombuffer(b, np.uint8, s * abs(h), off).reshape(abs(h), s)[:, :w * k].reshape(abs(h), w, k)
    if k == 1:
        n = struct.unpack_from("<I", b, 46)[0] or 256; p = np.zeros((256, 4), np.uint8); q = np.frombuffer(b, np.uint8, n * 4, 14 + hs).reshape(-1, 4); p[:n] = q; a = p[a[..., 0]]
    a = a[..., :3][..., ::-1]
    return a[::-1] if h > 0 else a


def shrink(a, most):
    while max(a.shape[:2]) > most and min(a.shape[:2]) > 1:
        h, w = a.shape[0] // 2 * 2, a.shape[1] // 2 * 2; q = a[:h, :w].astype(np.uint16)
        a = ((q[0::2, 0::2] + q[1::2, 0::2] + q[0::2, 1::2] + q[1::2, 1::2] + 2) // 4).astype(np.uint8)
    return a
