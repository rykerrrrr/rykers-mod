"""automount: read Garry's Mod addons (GMA) without unpacking them into Steam folders (Steam files are only opened "rb").
A GMA is 'GMAD', version, steamid u64, time u64, [required content strings], name, description, author, version i32,
then the file table (u32 number (0 = end), name, size i64, crc u32), then the files' bytes in table order.
Workshop items of app 4000 are '<id>\\*.bin' = the same GMA, LZMA "alone" compressed (Python lzma FORMAT_ALONE).
An addon is made by a stranger: every size and count in it is only a claim, so all of them have a limit here (refused: ValueError).
  python -I gma.py <file.gma|file.bin> [--extract DIR]     lists the files (or extracts them all under DIR)"""
import os, re, sys, struct, lzma
import ctypes as _c, sys as _s
if _s.platform == "win32" and _s.getwindowsversion().build >= 15063:   # paths of more than 260 letters, for this process only (Windows' switch is off on most PCs); as Go's programs do it
    _p = _c.WinDLL("ntdll").RtlGetCurrentPeb; _p.restype = _c.c_void_p; _c.c_ubyte.from_address(_p() + 3).value |= 0x80

CHUNK = 1 << 20
MAX_FILES = 200_000        # files in one addon
MAX_NAME = 1024            # bytes of a file's name
MAX_TEXT = 1 << 20         # bytes of the addon's name, description, author
MAX_FILE = 4 << 30         # one file
MAX_ALL = 32 << 30         # all files together
MAX_BSP = 2 << 30          # one map: a BSP's own offsets end there
LZMA_MEM = 256 << 20       # Workshop addons ask for 16 or 32 MB
BAD_NAME = re.compile(r'[\x00-\x1f<>:"|?*]|[ .]$')   # a part of a path Windows doesn't take, or takes for something else (':' = a hidden stream)
DEVICE = re.compile(r"(con|prn|aux|nul|conin\$|conout\$|com[0-9\u00b9\u00b2\u00b3]|lpt[0-9\u00b9\u00b2\u00b3]) *(\.|$)")


class Stream:
    """Reads a .gma (plain) or .bin (LZMA alone) from the start, forward only."""

    def __init__(self, path):
        self.f = open(path, "rb")
        head = self.f.read(4); self.f.seek(0)
        self.lz = None if head == b"GMAD" else lzma.LZMADecompressor(format=lzma.FORMAT_ALONE, memlimit=LZMA_MEM)
        self.step = CHUNK   # how much is read at a time
        self.buf, self.at, self.pos = b"", 0, 0   # at = what of buf is used up; pos = stream offset of buf[at]

    def _more(self):   # only when buf is used up, or has less than is asked for: never more than two pieces in memory
        if self.lz is None:
            b = self.f.read(self.step)
        else:
            if self.lz.eof:
                return False
            raw = self.f.read(self.step) if self.lz.needs_input else b""
            if self.lz.needs_input and not raw:
                return False
            b = self.lz.decompress(raw, max_length=4 * self.step)
            if not b and not self.lz.eof:
                return True   # it only took the input: once more
        if not b:
            return False
        self.buf, self.at = self.buf[self.at:] + b, 0
        return True

    def read(self, n):
        out = []; left = n
        while left > 0:
            if self.at == len(self.buf) and not self._more():
                break
            b = self.buf[self.at:self.at + left]
            self.at += len(b); left -= len(b); out.append(b)
        self.pos += n - left
        return b"".join(out)

    def need(self, n):   # exactly n bytes
        b = self.read(n)
        if len(b) != n:
            raise ValueError("cut off")
        return b

    def skip(self, n):
        while n > 0:
            if self.at == len(self.buf):
                if self.lz is None:   # a plain GMA: seek over the rest
                    self.f.seek(n, 1); self.pos += n; return
                if not self._more():
                    return
            k = min(n, len(self.buf) - self.at); self.at += k; self.pos += k; n -= k

    def cstr(self, most=MAX_TEXT):
        out = b""
        while True:
            i = self.buf.find(b"\0", self.at)
            b = self.buf[self.at:i if i >= 0 else len(self.buf)]
            out += b; self.at += len(b); self.pos += len(b)
            if len(out) > most:
                raise ValueError("a text of more than %d bytes" % most)
            if i >= 0:
                self.at += 1; self.pos += 1
                return out.decode("utf-8", "replace")
            if not self._more():
                raise ValueError("cut off")

    def close(self):
        self.f.close()


def header(s):
    """-> (info, [(name, size)]) ; s is left at the first file's bytes."""
    if s.read(4) != b"GMAD":
        raise ValueError("not a GMA")
    ver = s.need(1)[0]
    s.need(16)
    if ver > 1:
        for _ in range(10_000):
            if not s.cstr():
                break
        else:
            raise ValueError("too many required content names")
    info = {"version": ver, "name": s.cstr(), "desc": s.cstr()[:200], "author": s.cstr()}
    s.need(4)
    files, tot = [], 0
    while True:
        num = struct.unpack("<I", s.need(4))[0]
        if num == 0:
            break
        n = s.cstr(MAX_NAME).lower().replace("\\", "/")
        size = struct.unpack("<q", s.need(8))[0]
        s.need(4)
        tot += size
        if not 0 <= size <= MAX_FILE or tot > MAX_ALL or len(files) >= MAX_FILES:   # a size below 0 would hide a big one from the disk guard
            raise ValueError("its file table can't be right (file %d, %d bytes)" % (len(files) + 1, size))
        files.append((n, size))
    return info, files


def listing(path):
    s = Stream(path); s.step = 1 << 14   # only the file table: a few KB are enough
    try:
        return header(s)
    finally:
        s.close()


def pieces(s, name, size):
    """The next file's bytes, 4 MB at most at a time."""
    while size > 0:
        b = s.read(min(size, 4 * CHUNK))
        if not b:
            raise ValueError("cut off in " + name)
        size -= len(b)
        yield b


def pour(path, want, fn):
    """fn(name, its bytes in pieces) for each name in `want` (one pass, never a whole map in memory). fn has to take them all."""
    s = Stream(path); left = set(want)
    try:
        _, files = header(s)
        for n, size in files:
            if not left:
                break
            if n in left:
                if size > MAX_BSP:
                    raise ValueError("%s: %d bytes is more than a map can have" % (n, size))
                fn(n, pieces(s, n, size)); left.discard(n)
            else:
                s.skip(size)
    finally:
        s.close()


def each(path, want, fn):
    """fn(name, bytes) for each name in `want`, one file in memory at a time (one pass). For small files; maps go through pour()."""
    pour(path, want, lambda n, p: fn(n, b"".join(p)))


def good_name(n):
    parts = [x for x in n.split("/") if x]
    return parts and not any(BAD_NAME.search(x) or DEVICE.match(x) for x in parts)


def extract(path, dest, room=None, left_out=None):
    """All files under dest (only plain relative names; nothing outside dest). A name Windows doesn't take is left out, not the whole
    addon. room() is asked every 64 MB and raises when the disk gets full. Returns the count; left_out gets the names left out."""
    s = Stream(path); k = since = 0; left_out = [] if left_out is None else left_out
    root = os.path.abspath(dest)
    try:
        _, files = header(s)
        for n, size in files:
            p = os.path.abspath(os.path.join(root, *[x for x in n.split("/") if x]))
            if not good_name(n) or not p.startswith(root + os.sep):
                s.skip(size); left_out.append(n); continue
            try:   # too long a path, or a file where a folder has to be
                os.makedirs(os.path.dirname(p), exist_ok=True)
                f = open(p, "wb")
            except OSError:
                s.skip(size); left_out.append(n); continue
            with f:
                for b in pieces(s, n, size):
                    f.write(b); since += len(b)
                    if room and since >= 64 << 20:
                        room(); since = 0
            k += 1
    finally:
        s.close()
    return k


if __name__ == "__main__":
    if "--extract" in sys.argv:
        print(extract(sys.argv[1], sys.argv[sys.argv.index("--extract") + 1]), "files")
    else:
        info, files = listing(sys.argv[1])
        print(info)
        for n, sz in files:
            print(sz, n)
