"""Source model readers: MDL (studiohdr_t v44-49), VVD (IDSV v4), VTX (v7, .dx90.vtx). LOD 0 only."""
import struct
import numpy as np


def _u(fmt, d, off):
    """struct.unpack_from that refuses negative or past-the-end offsets (Python would wrap a negative one)."""
    if off < 0 or off + struct.calcsize(fmt) > len(d):
        raise ValueError("bad offset %d for %s in a %d byte file" % (off, fmt, len(d)))
    return struct.unpack_from(fmt, d, off)


def _arr(d, dtype, count, off):
    """np.frombuffer with the same checks (count -1 would silently mean 'all the rest')."""
    n = np.dtype(dtype).itemsize * count
    if count < 0 or off < 0 or off + n > len(d):
        raise ValueError("bad array %d x %s at %d in a %d byte file" % (count, dtype, off, len(d)))
    return np.frombuffer(d, dtype, count, off)


def _count(n, what, cap):
    if not 0 <= n <= cap:
        raise ValueError("%s count %d out of range (0..%d)" % (what, n, cap))
    return n


def _cstr(buf, pos):
    if not 0 <= pos < len(buf):
        raise ValueError("bad string offset %d" % pos)
    end = buf.index(b"\0", pos)
    return buf[pos:end].decode("latin-1")


class Bone:
    __slots__ = ("name", "parent", "pos", "quat", "pose_to_bone", "flags")


class Mesh:
    __slots__ = ("material", "numvertices", "vertexoffset", "meshid", "materialtype", "materialparam")


class Eyeball:
    __slots__ = ("bone", "org", "radius", "up", "forward", "iris_scale")


class Model:
    __slots__ = ("name", "numvertices", "vertexindex", "meshes", "numeyeballs", "eyeballs")


class BodyPart:
    __slots__ = ("name", "base", "models")


class MDL:
    def __init__(self, data):
        d = data
        self.id, self.version, self.checksum = _u("<4sii", d, 0)
        if self.id != b"IDST":
            raise ValueError("not an MDL (id %r)" % self.id)
        if not 44 <= self.version <= 49:
            raise ValueError("MDL version %d not supported (44-49)" % self.version)
        self.name = d[12:76].split(b"\0")[0].decode("latin-1")
        self.length, = _u("<i", d, 76)
        self.flags, = _u("<i", d, 152)
        (numbones, boneindex, _nbc, _bci, _nhb, _hbi, _nla, _lai, self.numlocalseq, _lsi,
         _alv, _ei, numtex, texindex, numcd, cdindex, self.numskinref, self.numskinfamilies,
         skinindex, numbp, bpindex) = _u("<21i", d, 156)

        _count(numbones, "bone", 256); _count(numtex, "texture", 1024); _count(numcd, "cd path", 64)
        _count(numbp, "body part", 256); _count(self.numskinref, "skin ref", 1024); _count(self.numskinfamilies, "skin family", 1024)
        self.bones = []
        for i in range(numbones):
            o = boneindex + i * 216
            b = Bone()
            b.name = _cstr(d, o + _u("<i", d, o)[0])
            b.parent, = _u("<i", d, o + 4)
            b.pos = _u("<3f", d, o + 32)
            b.quat = _u("<4f", d, o + 44)  # x y z w
            m = _u("<12f", d, o + 96)      # matrix3x4, row major
            b.pose_to_bone = np.array(m + (0.0, 0.0, 0.0, 1.0), dtype=np.float64).reshape(4, 4)
            b.flags, = _u("<i", d, o + 160)
            self.bones.append(b)

        self.textures = []
        for i in range(numtex):
            o = texindex + i * 64
            self.textures.append(_cstr(d, o + _u("<i", d, o)[0]))
        self.cdtextures = []
        for i in range(numcd):
            off, = _u("<i", d, cdindex + i * 4)
            self.cdtextures.append(_cstr(d, off))
        n = self.numskinref * self.numskinfamilies
        self.skins = _arr(d, "<i2", n, skinindex).reshape(self.numskinfamilies, self.numskinref) \
            if n else np.zeros((1, 0), np.int16)

        self.bodyparts = []
        for i in range(numbp):
            o = bpindex + i * 16
            sn, nmodels, base, modelindex = _u("<4i", d, o)
            bp = BodyPart()
            bp.name, bp.base, bp.models = _cstr(d, o + sn), base, []
            _count(nmodels, "model", 256)
            for j in range(nmodels):
                mo = o + modelindex + j * 148
                md = Model()
                md.name = d[mo:mo + 64].split(b"\0")[0].decode("latin-1")
                (_typ, _rad, nmesh, meshindex, md.numvertices, md.vertexindex, _ti, _na, _ai,
                 md.numeyeballs, eyeindex) = _u("<ifiiiiiiiii", d, mo + 64)
                _count(nmesh, "mesh", 1024); _count(md.numeyeballs, "eyeball", 8)
                md.meshes = []
                for k in range(nmesh):
                    me = mo + meshindex + k * 116
                    mesh = Mesh()
                    mesh.material, _mi, mesh.numvertices, mesh.vertexoffset = _u("<4i", d, me)
                    mesh.materialtype, mesh.materialparam, mesh.meshid = _u("<3i", d, me + 24)  # type 1 = eyeball
                    md.meshes.append(mesh)
                md.eyeballs = []
                for k in range(md.numeyeballs):  # mstudioeyeball_t, 172 bytes
                    eo = mo + eyeindex + k * 172
                    e = Eyeball()
                    e.bone, = _u("<i", d, eo + 4)
                    e.org = np.array(_u("<3f", d, eo + 8), np.float64)
                    e.radius, = _u("<f", d, eo + 24)
                    e.up = np.array(_u("<3f", d, eo + 28), np.float64)
                    e.forward = np.array(_u("<3f", d, eo + 40), np.float64)
                    e.iris_scale, = _u("<f", d, eo + 60)  # 1 / (iris width in units), as stored by studiomdl
                    md.eyeballs.append(e)
                bp.models.append(md)
            self.bodyparts.append(bp)


VVD_DTYPE = np.dtype([("w", "<f4", 3), ("b", "u1", 3), ("nb", "u1"),
                      ("pos", "<f4", 3), ("nrm", "<f4", 3), ("uv", "<f4", 2)])
assert VVD_DTYPE.itemsize == 48


class VVD:
    def __init__(self, data, lod=0):
        d = data
        ident, ver, self.checksum, nlods = _u("<4siii", d, 0)
        if ident != b"IDSV" or ver != 4:
            raise ValueError("not a VVD v4 (%r v%d)" % (ident, ver))
        self.lod_counts = _u("<8i", d, 16)
        if not 0 <= lod < nlods <= 8:
            raise ValueError("VVD has %d LODs, wanted LOD %d" % (nlods, lod))
        nfix, fixstart, vstart, _tstart = _u("<4i", d, 48)
        allv = _arr(d, VVD_DTYPE, self.lod_counts[0], vstart)
        self.num_fixups = _count(nfix, "VVD fixup", 4096)
        if nfix:
            parts = []
            for i in range(nfix):
                flod, src, cnt = _u("<3i", d, fixstart + i * 12)
                if src < 0 or cnt < 0 or src + cnt > len(allv):
                    raise ValueError("VVD fixup %d points outside the vertex list" % i)
                if flod >= lod:
                    parts.append(allv[src:src + cnt])
            self.verts = np.concatenate(parts)
        else:
            self.verts = allv


class VTXStripGroup:
    __slots__ = ("verts", "indices", "strips", "flags")


class VTX:
    """Returns per body part / model / mesh a list of strip groups (LOD 0)."""

    def __init__(self, data, mdl):
        d = data
        ver, = _u("<i", d, 0)
        if ver != 7:
            raise ValueError("VTX version %d not supported (7)" % ver)
        self.checksum, nlods, _mrl, nbp, bpoff = _u("<5i", d, 16)
        # Newer (2013+ SDK) strip group / strip headers carry 2 more ints; HL2 files are the old 25/27 byte kind.
        self.sg_size, self.strip_size = 25, 27
        self.bodyparts = []
        _count(nbp, "VTX body part", 256)
        for i in range(nbp):
            bo = bpoff + i * 8
            nm, moff = _u("<2i", d, bo)
            models = []
            _count(nm, "VTX model", 256)
            for j in range(nm):
                mo = bo + moff + j * 8
                nl, loff = _u("<2i", d, mo)
                lo = mo + loff  # LOD 0
                nmesh, meshoff, _sw = _u("<2if", d, lo)
                meshes = []
                _count(nmesh, "VTX mesh", 1024)
                for k in range(nmesh):
                    me = lo + meshoff + k * 9
                    nsg, sgoff = _u("<2i", d, me)
                    groups = []
                    _count(nsg, "VTX strip group", 64)
                    for g in range(nsg):
                        so = me + sgoff + g * self.sg_size
                        nv, voff, ni, ioff, ns, stoff = _u("<6i", d, so)
                        sg = VTXStripGroup()
                        sg.flags = _u("<B", d, so + 24)[0]
                        raw = _arr(d, np.uint8, nv * 9, so + voff).reshape(nv, 9)
                        sg.verts = raw[:, 4].astype(np.int32) | (raw[:, 5].astype(np.int32) << 8)  # origMeshVertID
                        sg.indices = _arr(d, "<u2", ni, so + ioff).astype(np.int32)
                        sg.strips = []
                        _count(ns, "VTX strip", 65536)
                        for s in range(ns):
                            st = so + stoff + s * self.strip_size
                            sni, sio, snv, svo = _u("<4i", d, st)
                            sflags = _u("<B", d, st + 18)[0]
                            sg.strips.append((sni, sio, snv, svo, sflags))
                        groups.append(sg)
                    meshes.append(groups)
                models.append(meshes)
            self.bodyparts.append(models)


def strip_group_triangles(sg):
    """Triangles as indices into the strip group's vertex list."""
    tris = []
    for sni, sio, snv, svo, sflags in sg.strips:
        if sio < 0 or sni < 0 or sio + sni > len(sg.indices):
            raise ValueError("VTX strip points outside its index list")
        idx = sg.indices[sio:sio + sni]
        if sflags & 2:  # triangle strip
            for i in range(len(idx) - 2):
                a, b, c = idx[i], idx[i + 1], idx[i + 2]
                if a == b or b == c or a == c:
                    continue
                tris.append((a, b, c) if i % 2 == 0 else (b, a, c))
        else:          # triangle list (flag 1, or 0 in some files)
            tris.extend(idx[:len(idx) // 3 * 3].reshape(-1, 3).tolist())
    tris = np.array(tris, np.int32).reshape(-1, 3)
    if len(tris) and (tris.min() < 0 or tris.max() >= len(sg.verts)):
        raise ValueError("VTX index points past its strip group's vertices")
    return tris
