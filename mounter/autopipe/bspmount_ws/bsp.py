"""Source BSP (VBSP v19-21) reader. Our own code, from the public format description (Valve Developer Community).
Read only: the map is opened 'rb' (or read from a VPK) and never written."""
import io, lzma, re, struct, zipfile
import numpy as np

# lump numbers
ENTITIES, PLANES, TEXDATA, VERTEXES, NODES, TEXINFO, FACES, LEAFS, EDGES, SURFEDGES, MODELS = 0, 1, 2, 3, 5, 6, 7, 10, 12, 13, 14
LEAFBRUSHES, BRUSHES, BRUSHSIDES, DISPINFO, DISP_VERTS, GAME_LUMP, PAKFILE = 17, 18, 19, 26, 33, 35, 40
TEXDATA_STRING_DATA, TEXDATA_STRING_TABLE, DISP_TRIS, FACES_HDR = 43, 44, 48, 58

PLANE = np.dtype([("n", "<f4", 3), ("d", "<f4"), ("type", "<i4")])
TEXINFO_DT = np.dtype([("tv", "<f4", (2, 4)), ("lv", "<f4", (2, 4)), ("flags", "<i4"), ("texdata", "<i4")])
TEXDATA_DT = np.dtype([("refl", "<f4", 3), ("name", "<i4"), ("w", "<i4"), ("h", "<i4"), ("vw", "<i4"), ("vh", "<i4")])
FACE = np.dtype([("plane", "<u2"), ("side", "u1"), ("onnode", "u1"), ("firstedge", "<i4"), ("numedges", "<i2"),
                 ("texinfo", "<i2"), ("dispinfo", "<i2"), ("fog", "<i2"), ("styles", "u1", 4), ("lightofs", "<i4"),
                 ("area", "<f4"), ("lmmins", "<i4", 2), ("lmsize", "<i4", 2), ("origface", "<i4"),
                 ("numprims", "<u2"), ("firstprim", "<u2"), ("smoothing", "<u4")])
BRUSH = np.dtype([("firstside", "<i4"), ("numsides", "<i4"), ("contents", "<i4")])
BRUSHSIDE = np.dtype([("plane", "<u2"), ("texinfo", "<i2"), ("dispinfo", "<i2"), ("bevel", "u1"), ("thin", "u1")])
MODEL = np.dtype([("mins", "<f4", 3), ("maxs", "<f4", 3), ("origin", "<f4", 3), ("headnode", "<i4"),
                  ("firstface", "<i4"), ("numfaces", "<i4")])
NODE = np.dtype([("plane", "<i4"), ("children", "<i4", 2), ("mins", "<i2", 3), ("maxs", "<i2", 3),
                 ("firstface", "<u2"), ("numfaces", "<u2"), ("area", "<i2"), ("pad", "<i2")])
_LEAF_FIELDS = [("contents", "<i4"), ("cluster", "<i2"), ("areaflags", "<i2"), ("mins", "<i2", 3), ("maxs", "<i2", 3),
                ("firstleafface", "<u2"), ("numleaffaces", "<u2"), ("firstleafbrush", "<u2"), ("numleafbrushes", "<u2"),
                ("water", "<i2")]
LEAF_V1 = np.dtype(_LEAF_FIELDS + [("pad", "<i2")])                       # 32 bytes (lump version 1)
LEAF_V0 = np.dtype(_LEAF_FIELDS + [("ambient", "u1", 24), ("pad", "<i2")])  # 56 bytes (lump version 0, old HL2)
DISPINFO_DT = np.dtype({"names": ["start", "vertstart", "tristart", "power", "mintess", "smooth", "contents", "mapface"],
                     "formats": [("<f4", 3), "<i4", "<i4", "<i4", "<i4", "<f4", "<i4", "<u2"],
                     "offsets": [0, 12, 16, 20, 24, 28, 32, 36], "itemsize": 176})
DISPVERT = np.dtype([("vec", "<f4", 3), ("dist", "<f4"), ("alpha", "<f4")])
# one object of the game lump 'dprp' (version 4, 52 bytes): grass and small things the map compiler strews over the ground
DETAIL_SPRITE = np.dtype([("ul", "<f4", 2), ("lr", "<f4", 2), ("tul", "<f4", 2), ("tlr", "<f4", 2)])
DETAIL = np.dtype([("origin", "<f4", 3), ("angles", "<f4", 3), ("model", "<u2"), ("leaf", "<u2"), ("light", "u1", 4), ("styles", "<u4"), ("nstyles", "u1"),
                   ("sway", "u1"), ("shape_angle", "u1"), ("shape_size", "u1"), ("orient", "u1"), ("p1", "u1", 3), ("type", "u1"), ("p2", "u1", 3), ("scale", "<f4")])

# texinfo flags
SURF = {"LIGHT": 0x1, "SKY2D": 0x2, "SKY": 0x4, "WARP": 0x8, "TRANS": 0x10, "NOPORTAL": 0x20, "TRIGGER": 0x40,
        "NODRAW": 0x80, "HINT": 0x100, "SKIP": 0x200}
# brush contents
CONTENTS = {"SOLID": 0x1, "WINDOW": 0x2, "AUX": 0x4, "GRATE": 0x8, "SLIME": 0x10, "WATER": 0x20, "MIST": 0x40,
            "OPAQUE": 0x80, "TESTFOGVOLUME": 0x100, "MOVEABLE": 0x4000, "AREAPORTAL": 0x8000,
            "PLAYERCLIP": 0x10000, "MONSTERCLIP": 0x20000, "ORIGIN": 0x1000000, "MONSTER": 0x2000000,
            "DEBRIS": 0x4000000, "DETAIL": 0x8000000, "TRANSLUCENT": 0x10000000, "LADDER": 0x20000000,
            "HITBOX": 0x40000000}


MAX_UNPACKED = 256 << 20   # a packed lump may not unpack to more than 256 MB
MAX_LZMA_MEM = 128 << 20   # decoder memory (dictionary etc.)
MAX_CACHE = 256 << 20      # all raw lumps kept in memory together


def unlzma(b):
    """Valve's LZMA lump header: 'LZMA', actual size, lzma size, 5 property bytes, then raw LZMA data."""
    if len(b) < 17 or b[:4] != b"LZMA":
        return b
    actual, packed = struct.unpack_from("<II", b, 4)
    if actual > MAX_UNPACKED or 17 + packed > len(b):
        raise ValueError("LZMA lump: sizes out of range (unpacked %d, packed %d, have %d)" % (actual, packed, len(b)))
    alone = b[12:17] + struct.pack("<Q", actual) + b[17:17 + packed]
    try:
        d = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE, memlimit=MAX_LZMA_MEM)
        out = d.decompress(alone, max_length=actual + 1)   # bounded even when the header lies
    except lzma.LZMAError as e:
        raise ValueError("LZMA lump: %s" % e)
    if len(out) != actual or not d.eof:
        raise ValueError("LZMA lump: unpacked size differs from the header (%d vs %d)" % (len(out), actual))
    return out


class Window(io.RawIOBase):
    """A part of a mapped file as a file of its own (for zipfile)."""

    def __init__(self, data, ofs, ln):
        super().__init__()
        self.d, self.o, self.n, self.p = data, ofs, ln, 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.p

    def seek(self, at, whence=0):
        self.p = max(0, at + (0, self.p, self.n)[whence])
        return self.p

    def read(self, k=-1):
        k = self.n - self.p if k is None or k < 0 else min(k, self.n - self.p)
        if k <= 0:
            return b""
        b = self.d[self.o + self.p:self.o + self.p + k]
        self.p += k
        return b


class BSP:
    def __init__(self, data, name="map"):
        self.name = name
        self.data = data
        ident, self.version = struct.unpack_from("<4si", data, 0)
        if ident != b"VBSP":
            raise ValueError("not a Source BSP (ident %r)" % ident)
        if not 19 <= self.version <= 21:
            raise ValueError("BSP version %d not supported (need 19-21)" % self.version)
        self.lumps = [struct.unpack_from("<iii4s", data, 8 + 16 * i) for i in range(64)]
        self.revision, = struct.unpack_from("<i", data, 8 + 16 * 64)
        self.compressed = []
        self._cache = {}
        self._cached = 0

    def span(self, ofs, ln, what):
        """Bounds check: [ofs, ofs+ln) must lie inside the file (Python slices would silently cut or wrap)."""
        if ofs < 0 or ln < 0 or ofs + ln > len(self.data):
            raise ValueError("%s: offset %d + length %d is outside the file (%d bytes)" % (what, ofs, ln, len(self.data)))
        return self.data[ofs:ofs + ln]

    def raw(self, i):
        if i in self._cache:
            return self._cache[i]
        ofs, ln, ver, fourcc = self.lumps[i]
        b = self.span(ofs, ln, "lump %d" % i) if ln else b""
        if b[:4] == b"LZMA" and i != GAME_LUMP:
            b = unlzma(b); self.compressed.append(i)
        if self._cached + len(b) <= MAX_CACHE:   # keep the cache within a total budget
            self._cache[i] = b; self._cached += len(b)
        return b

    def arr(self, i, dt):
        b = self.raw(i)
        n = len(b) // dt.itemsize
        if len(b) % dt.itemsize:
            raise ValueError("lump %d: %d bytes is not a multiple of %d" % (i, len(b), dt.itemsize))
        return np.frombuffer(b, dt, n)

    def lump_version(self, i):
        return self.lumps[i][2]

    # ---- the tables
    def load(self):
        self.planes = self.arr(PLANES, PLANE)
        self.verts = self.arr(VERTEXES, np.dtype(("<f4", 3)))
        self.edges = self.arr(EDGES, np.dtype(("<u2", 2)))
        self.surfedges = self.arr(SURFEDGES, np.dtype("<i4"))
        self.texinfo = self.arr(TEXINFO, TEXINFO_DT)
        self.texdata = self.arr(TEXDATA, TEXDATA_DT)
        self.faces = self.arr(FACES, FACE)
        self.faces_lump = "FACES"
        if len(self.faces) == 0:
            self.faces = self.arr(FACES_HDR, FACE); self.faces_lump = "FACES_HDR"
        self.models = self.arr(MODELS, MODEL)
        self.brushes = self.arr(BRUSHES, BRUSH)
        self.brushsides = self.arr(BRUSHSIDES, BRUSHSIDE)
        self.nodes = self.arr(NODES, NODE)
        lb = self.raw(LEAFS)
        lv = self.lump_version(LEAFS)
        dt = LEAF_V1 if lv >= 1 else LEAF_V0
        if len(lb) % dt.itemsize:
            dt = LEAF_V0 if dt is LEAF_V1 else LEAF_V1
        self.leafs = self.arr(LEAFS, dt)
        self.leafbrushes = self.arr(LEAFBRUSHES, np.dtype("<u2"))
        self.dispinfo = self.arr(DISPINFO, DISPINFO_DT)
        self.dispverts = self.arr(DISP_VERTS, DISPVERT)
        self.disptris = self.arr(DISP_TRIS, np.dtype("<u2"))
        sd = self.raw(TEXDATA_STRING_DATA)
        st = self.arr(TEXDATA_STRING_TABLE, np.dtype("<i4"))
        self.texnames = [sd[o:sd.index(b"\0", o)].decode("latin-1") if 0 <= o < len(sd) else "?bad_name_%d" % o
                         for o in st]
        self.validate()
        return self

    def validate(self):
        """Every index one table keeps into another must be in range. numpy would wrap a negative index or cut a
        slice short without a word, so check all of them once here (vectorised) and stop with a clear message."""
        def rng(what, first, count, size):
            first = np.asarray(first, np.int64); count = np.asarray(count, np.int64)
            bad = (first < 0) | (count < 0) | (first + count > size)
            if bad.any():
                raise ValueError("%s: %d entries point outside a table of %d" % (what, int(bad.sum()), size))

        def idx(what, a, size, allow_neg1=False):
            a = np.asarray(a, np.int64)
            bad = (a >= size) | ((a < -1) if allow_neg1 else (a < 0))
            if bad.any():
                raise ValueError("%s: %d indices outside a table of %d" % (what, int(bad.sum()), size))

        f = self.faces
        rng("faces -> surfedges", f["firstedge"], f["numedges"], len(self.surfedges))
        idx("faces -> planes", f["plane"], len(self.planes))
        idx("faces -> texinfo", f["texinfo"], len(self.texinfo), True)
        idx("faces -> dispinfo", f["dispinfo"], len(self.dispinfo), True)
        idx("surfedges -> edges", np.abs(self.surfedges), len(self.edges))
        self.mend_edges()
        idx("edges -> vertexes", self.edges.ravel(), len(self.verts))
        idx("texinfo -> texdata", self.texinfo["texdata"], len(self.texdata), True)
        idx("texdata -> name table", self.texdata["name"], len(self.texnames))
        rng("models -> faces", self.models["firstface"], self.models["numfaces"], len(self.faces))
        idx("models -> head node", self.models["headnode"], len(self.nodes))
        idx("nodes -> planes", self.nodes["plane"], len(self.planes))
        ch = self.nodes["children"].astype(np.int64).ravel()
        idx("nodes -> nodes", ch[ch >= 0], len(self.nodes))
        idx("nodes -> leafs", -1 - ch[ch < 0], len(self.leafs))
        self.check_tree()
        rng("leafs -> leafbrushes", self.leafs["firstleafbrush"], self.leafs["numleafbrushes"], len(self.leafbrushes))
        idx("leafbrushes -> brushes", self.leafbrushes, len(self.brushes))
        rng("brushes -> brushsides", self.brushes["firstside"], self.brushes["numsides"], len(self.brushsides))
        idx("brushsides -> planes", self.brushsides["plane"], len(self.planes))
        idx("brushsides -> texinfo", self.brushsides["texinfo"], len(self.texinfo), True)
        d = self.dispinfo
        idx("dispinfo -> faces", d["mapface"], len(self.faces))
        p = d["power"].astype(np.int64)
        if ((p < 2) | (p > 4)).any():
            raise ValueError("dispinfo: power outside 2..4")
        rng("dispinfo -> disp verts", d["vertstart"], ((1 << p) + 1) ** 2, len(self.dispverts))
        df = f[d["mapface"].astype(np.int64)]
        if len(d) and (df["texinfo"] < 0).any():
            raise ValueError("dispinfo: base face without texinfo")

    def mend_edges(self, most=0.001):
        """Edges that name a corner past the table (seen: 3 of 100,000+, never on a face or on a few): they are set to corner 0 and
        every face that uses one is made empty (no corners). More than `most` of the edges bad: a damaged file, validate() stops."""
        self.mended = {"edges": 0, "faces": 0}
        bad = (self.edges >= len(self.verts)).any(1)
        n = int(bad.sum())
        if not n or n > max(16, most * len(self.edges)) or not len(self.verts):
            return
        se = np.concatenate([[0], np.cumsum(bad[np.abs(self.surfedges)])])
        f = self.faces.copy()
        first = f["firstedge"].astype(np.int64)
        hit = se[first + f["numedges"]] - se[first] > 0
        f["numedges"][hit] = 0
        self.faces = f
        e = self.edges.copy(); e[bad] = 0; self.edges = e
        self.mended = {"edges": n, "faces": int(hit.sum())}

    def check_tree(self):
        """No node may be reached twice from a model's head node: a tree that leads back into itself would keep every walk down it
        (nosky.leaf_of, collision.py, clip.py) going for ever."""
        kids = self.nodes["children"].tolist()
        walk = [-1] * len(kids)   # the model that came by here last; what an earlier one went through is known to be good
        for m, head in enumerate(self.models["headnode"].tolist()):
            stack = [head]
            while stack:
                n = stack.pop()
                if n < 0:
                    continue
                if walk[n] == m:
                    raise ValueError("nodes: node %d is reached twice from model %d" % (n, m))
                new = walk[n] < 0; walk[n] = m
                if new:
                    stack.extend(kids[n])

    def texname(self, texdata_id):
        return self.texnames[self.texdata[texdata_id]["name"]]

    def face_points(self, fi):
        f = self.faces[fi]
        se = self.surfedges[f["firstedge"]:f["firstedge"] + f["numedges"]]
        idx = np.where(se >= 0, self.edges[np.abs(se), 0], self.edges[np.abs(se), 1])
        return self.verts[idx].astype(np.float64)

    # ---- entities
    dressed = None   # the list with what the map doesn't say itself (things.py)

    def entities(self):
        if self.dressed is not None:
            return self.dressed
        text = self.raw(ENTITIES).decode("latin-1").rstrip("\0")
        ents = []
        for blk in re.finditer(r"\{(.*?)\}", text, re.S):
            kv = {}
            for m in re.finditer(r'"([^"]*)"\s+"([^"]*)"', blk.group(1)):
                k = m.group(1).lower()
                if k in kv:  # outputs (OnTrigger ...) repeat; keep them as a list
                    kv.setdefault("_more", []).append((k, m.group(2)))
                else:
                    kv[k] = m.group(2)
            ents.append(kv)
        return ents

    # ---- game lumps
    def game_lumps(self):
        ofs, ln, _, _ = self.lumps[GAME_LUMP]
        d = self.data
        if ln < 4:
            return {}
        hdr = self.span(ofs, ln, "game lump directory")
        n, = struct.unpack_from("<i", hdr, 0)
        if n < 0 or 4 + 16 * n > ln:
            raise ValueError("game lump: %d entries do not fit in %d bytes" % (n, ln))
        out, total = {}, 0
        entries = [struct.unpack_from("<iHHii", hdr, 4 + 16 * i) for i in range(n)]
        for k, (gid, flags, ver, gofs, glen) in enumerate(entries):
            tag = struct.pack(">i", gid).decode("latin-1")
            b = self.span(gofs, glen, "game lump %r" % tag)  # offsets are from the start of the file
            if flags & 1:
                b = unlzma(b)
            total += len(b)
            if total > MAX_CACHE:
                raise ValueError("game lumps: more than %d bytes together" % MAX_CACHE)
            out[tag] = (ver, flags, b)
        return out

    def static_props(self):
        """'sprp': model names, leaf list, then one record per prop. Record size depends on the lump version, so it is
        worked out from the bytes left; only the first fields (same in every version) are used."""
        gl = self.game_lumps()
        if "sprp" not in gl:
            return [], None, {}
        ver, flags, b = gl["sprp"]
        p = 0
        nd, = struct.unpack_from("<i", b, p); p += 4
        if nd < 0 or p + 128 * nd > len(b):
            raise ValueError("sprp: %d model names do not fit" % nd)
        names = [b[p + 128 * i:p + 128 * (i + 1)].split(b"\0")[0].decode("latin-1") for i in range(nd)]
        p += 128 * nd
        nl, = struct.unpack_from("<i", b, p); p += 4 + 2 * nl
        if nl < 0 or p + 4 > len(b):
            raise ValueError("sprp: leaf list of %d does not fit" % nl)
        n, = struct.unpack_from("<i", b, p); p += 4
        stride = (len(b) - p) // n if n > 0 else 0
        if n < 0 or (n and stride < 40):
            raise ValueError("sprp: %d props do not fit in %d bytes" % (n, len(b) - p))
        props = []
        for i in range(n):
            q = p + i * stride
            ox, oy, oz, ax, ay, az, ptype, fl, lc, solid, pflags, skin = struct.unpack_from("<6fHHHBBi", b, q)
            props.append({"model": names[ptype] if ptype < len(names) else "?%d" % ptype,
                          "origin": [ox, oy, oz], "angles": [ax, ay, az], "solid": solid, "skin": skin,
                          "flags": pflags})
        info = {"version": ver, "record_bytes": stride, "names": nd, "count": n,
                "left_over_bytes": (len(b) - p) - stride * n}
        return props, info, {k: (v[0], len(v[2])) for k, v in gl.items()}

    def detail_props(self):
        """'dprp' (grass and small sprites placed by the compiler): model names, sprite dictionary, then the objects."""
        gl = self.game_lumps()
        if "dprp" not in gl:
            return None
        ver, flags, b = gl["dprp"]
        try:
            p = 0
            nd, = struct.unpack_from("<i", b, p); p += 4
            if nd < 0 or p + 128 * nd > len(b):
                raise ValueError("dprp: %d model names do not fit" % nd)
            names = [b[p + 128 * i:p + 128 * (i + 1)].split(b"\0")[0].decode("latin-1") for i in range(nd)]
            p += 128 * nd
            ns, = struct.unpack_from("<i", b, p); p += 4 + 32 * ns
            if ns < 0 or p + 4 > len(b):
                raise ValueError("dprp: %d sprites do not fit" % ns)
            n, = struct.unpack_from("<i", b, p); p += 4
            return {"version": ver, "models": names, "sprite_types": ns, "count": n,
                    "record_bytes": (len(b) - p) // n if n else 0}
        except Exception as e:
            return {"error": str(e)}

    def detail_objects(self):
        """'dprp' in full -> (model names, sprite dictionary, objects), or None when the map has none. Another version than 4: ValueError."""
        gl = self.game_lumps()
        if "dprp" not in gl:
            return None
        ver, _, b = gl["dprp"]
        p, out = 0, []
        for size in (128, 32, DETAIL.itemsize):
            if p + 4 > len(b):
                if not out:
                    return None   # an empty lump
                raise ValueError("dprp: cut off")
            n, = struct.unpack_from("<i", b, p); p += 4
            if n < 0 or p + n * size > len(b):
                raise ValueError("dprp: %d records of %d bytes do not fit" % (n, size))
            out.append(b[p:p + n * size]); p += n * size
        names = [out[0][i:i + 128].split(b"\0")[0].decode("latin-1").lower().replace("\\", "/") for i in range(0, len(out[0]), 128)]
        S, O = np.frombuffer(out[1], DETAIL_SPRITE), np.frombuffer(out[2], DETAIL)
        if len(O) and (ver != 4 or p != len(b)):
            raise ValueError("dprp: version %d with %d bytes left over is not known" % (ver, len(b) - p))
        return names, S, O

    # ---- packed files (PAK lump = a zip)
    def pak(self):
        ofs, ln, _, _ = self.lumps[PAKFILE]
        if ln and not isinstance(self.data, (bytes, bytearray, memoryview)):   # a mapped map (fs.py): the zip is read where it lies
            if ofs < 0 or ofs + ln > len(self.data):
                raise ValueError("PAK lump is outside the file")
            if self.data[ofs:ofs + 4] != b"LZMA":
                return zipfile.ZipFile(Window(self.data, ofs, ln))
        b = self.raw(PAKFILE)
        if not b:
            return None
        return zipfile.ZipFile(io.BytesIO(b))
