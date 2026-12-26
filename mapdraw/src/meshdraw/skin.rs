//! People: meshes with a skeleton (r10 people/FORMAT.md). The reader and the poses are those of our changed Vodka;
//! what differs is who bends the mesh: there the processor, here the card (`shader/map.hlsl`, SKIN), because this runs on
//! the thread that sends the game's lists and must not hold it up.
//!
//! A `.glb` with a chunk `RYPL` has a [`Rig`]: joints, packed sequences, body groups and skins. A bridge item with
//! the PERSON flag is followed by one with the POSE flag ([`Pose`]): two sequences, a time in each and their mix.
//! [`Rig::pose`] makes the joint matrices; the card gets this frame's and last frame's, so the motion vectors are those
//! of every single vertex.
//!
//! A chunk `RYFX` after it has a [`Face`]: small moves of single vertices, by shape. The mod says how strong each shape is
//! (POSE items of the kind POSE_FACE); [`Face::bend`] lays them on the parts they are of, before the skeleton.

use super::glb::{OVER_BUDGET, Submesh, Vertex};

/// A 3x4 matrix, rows, for column vectors (the file's).
pub(crate) type M34 = [[f32; 4]; 3];

pub(crate) const CHUNK: u32 = 0x4C50_5952; // "RYPL"
const VERSION: u32 = 1;
const MAX_JOINTS: usize = 256;
const MAX_SEQS: usize = 4096;
const MAX_PRIMS: usize = 1024;
const MAX_FAMILIES: usize = 64;
/// All sequences unpacked at most (sequences may share bytes of the file, so a small file can ask for far more).
const MAX_MOVES: usize = 256 << 20;
/// People posed in one frame at most (the mod sends the nearest first).
pub(crate) const MOST_PEOPLE: usize = 32;
/// Of those, the faces that move.
pub(crate) const MOST_FACES: usize = 8;
/// Shapes a face may have.
pub(crate) const MOST_SHAPES: usize = 144;

/// How a person stands: the twelve matrix words of a POSE item.
#[derive(Clone, Copy, Debug, PartialEq, Default)]
pub struct Pose {
    pub seq: [u16; 2],
    /// Seconds into each sequence.
    pub time: [f32; 2],
    /// 0 = the first sequence alone, 1 = the second alone.
    pub mix: f32,
    pub skin: u8,
    /// Four bits a body group, the first six groups.
    pub groups: u32,
}

impl Pose {
    pub fn from_words(w: &[u32]) -> Pose {
        let f = |k: usize| Some(f32::from_bits(w[k])).filter(|v| v.is_finite()).unwrap_or(0.0);
        Pose { seq: [w[0] as u16, (w[0] >> 16) as u16], time: [f(1), f(2)], mix: f(3).clamp(0.0, 1.0), skin: w[4] as u8, groups: w[4] >> 8 }
    }

    fn choice(&self, group: u8) -> u32 {
        if group < 6 { self.groups >> (4 * u32::from(group)) & 15 } else { 0 }
    }
}

#[derive(Clone, Debug, PartialEq)]
enum Place {
    Still([f32; 3]),
    Moving { lo: [f32; 3], size: [f32; 3], keys: Vec<[u16; 3]> },
}

#[derive(Clone, Debug, PartialEq)]
struct Track {
    /// One key, or one a frame.
    turn: Vec<[i16; 4]>,
    place: Place,
}

#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Seq {
    pub(crate) name: String,
    frames: usize,
    fps: f32,
    looped: bool,
    tracks: Vec<Track>,
}

#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Rig {
    parents: Vec<i16>,
    /// Mesh space (bind pose) to joint space.
    inverse_bind: Vec<M34>,
    pub(crate) seqs: Vec<Seq>,
    /// Per submesh: body group, choice.
    pub(crate) prims: Vec<(u8, u8)>,
    /// Per skin and submesh: the glTF material; made into `families` by the loader.
    pub(crate) materials: Vec<Vec<u16>>,
    pub(crate) families: Vec<Vec<Submesh>>,
    /// Per vertex of the mesh.
    pub(crate) joints: Vec<[u8; 4]>,
    pub(crate) weights: Vec<[f32; 4]>,
    pub(crate) face: Option<Face>,
}

struct Cur<'a>(&'a [u8], usize);

impl<'a> Cur<'a> {
    fn take(&mut self, n: usize) -> Result<&'a [u8], String> {
        let end = self.1.checked_add(n).ok_or("people: a size overflows")?;
        let b = self.0.get(self.1..end).ok_or("people: the chunk is cut")?;
        self.1 = end;
        Ok(b)
    }
    fn align(&mut self) {
        self.1 = self.1.next_multiple_of(4);
    }
    fn u32(&mut self) -> Result<u32, String> {
        self.take(4).map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
    }
    fn f32s<const N: usize>(&mut self) -> Result<[f32; N], String> {
        let b = self.take(4 * N)?;
        let v: [f32; N] = std::array::from_fn(|k| f32::from_le_bytes([b[4 * k], b[4 * k + 1], b[4 * k + 2], b[4 * k + 3]]));
        if v.iter().all(|x| x.is_finite() && x.abs() < 1e6) { Ok(v) } else { Err("people: a number out of range".into()) }
    }
    fn count(&mut self, most: usize, what: &str) -> Result<usize, String> {
        let n = self.u32()? as usize;
        if n <= most { Ok(n) } else { Err(format!("people: {n} {what} (limit {most})")) }
    }
}

impl Rig {
    /// Reads the chunk; the loader adds the vertices' joints and the skins' materials.
    #[cfg(test)]
    pub(crate) fn read(chunk: &[u8]) -> Result<Rig, String> {
        Rig::read_within(chunk, None)
    }

    /// [`Rig::read`] under the bytes left for allocating sequence moves; refuses before a sequence's arrays grow.
    pub(crate) fn read_within(chunk: &[u8], budget: Option<u64>) -> Result<Rig, String> {
        let mut c = Cur(chunk, 0);
        if c.u32()? != CHUNK || c.u32()? != VERSION {
            return Err("people: not a version 1 chunk".into());
        }
        let nj = c.count(MAX_JOINTS, "joints")?;
        let ns = c.count(MAX_SEQS, "sequences")?;
        let np = c.count(MAX_PRIMS, "parts")?;
        let nf = c.count(MAX_FAMILIES, "skins")?;
        let blob = c.u32()? as usize;
        if nj == 0 || np == 0 || nf == 0 {
            return Err("people: no joints, parts or skins".into());
        }
        // The fixed tables and vectors allocated before the sequence loop, plus per-seq records/names/Seq entries.
        let fixed = (nj * 2
            + nj * size_of::<M34>()
            + np * size_of::<(u8, u8)>()
            + nf * size_of::<Vec<u16>>()
            + nf * np * 2
            + ns * 64
            + ns * size_of::<Seq>()
            + ns * 64) as u64;
        if budget.is_some_and(|b| fixed > b) {
            return Err(format!("{OVER_BUDGET}people: header tables would exceed the memory budget"));
        }
        let parents: Vec<i16> = c.take(nj * 2)?.chunks_exact(2).map(|b| i16::from_le_bytes([b[0], b[1]])).collect();
        c.align();
        if parents.iter().enumerate().any(|(i, &p)| p < -1 || i32::from(p) >= i as i32) {
            return Err("people: a joint before its parent".into());
        }
        let inverse_bind = (0..nj)
            .map(|_| c.f32s::<12>().map(|m| std::array::from_fn(|r| std::array::from_fn(|k| m[r * 4 + k]))))
            .collect::<Result<Vec<M34>, _>>()?;
        let prims = c.take(np * 4)?.chunks_exact(4).map(|b| (b[0], b[1])).collect();
        let materials = c.take(nf * np * 2)?.chunks_exact(2 * np).map(|f| f.chunks_exact(2).map(|b| u16::from_le_bytes([b[0], b[1]])).collect()).collect();
        c.align();
        let records = c.take(ns * 64)?.to_vec();
        let data = c.take(blob)?;
        let word = |r: &[u8], at: usize| u32::from_le_bytes([r[at], r[at + 1], r[at + 2], r[at + 3]]);
        let mut seqs = Vec::with_capacity(ns);
        let mut moves = 0usize;
        for r in records.chunks_exact(64) {
            let name = String::from_utf8_lossy(&r[..40]).trim_end_matches('\0').to_string();
            let frames = usize::from(u16::from_le_bytes([r[40], r[41]]));
            let fps = f32::from_bits(word(r, 44));
            if frames == 0 || !(0.0..=1000.0).contains(&fps) {
                return Err(format!("people: sequence {name}: {frames} frames, {fps} a second"));
            }
            let (off, len) = (word(r, 52) as usize, word(r, 56) as usize);
            let bytes = off.checked_add(len).and_then(|e| data.get(off..e)).ok_or(format!("people: sequence {name} is outside the chunk"))?;
            moves = moves.saturating_add(len).saturating_add(nj * size_of::<Track>());
            if moves > MAX_MOVES {
                return Err(format!("people: more than {} MB of sequences", MAX_MOVES >> 20));
            }
            if budget.is_some_and(|b| fixed.saturating_add(moves as u64).saturating_add(nj as u64) > b) {
                return Err(format!("{OVER_BUDGET}people: sequences would exceed the memory budget"));
            }
            let mut s = Cur(bytes, 0);
            let flags = s.take(nj)?.to_vec();
            s.align();
            let mut tracks = Vec::with_capacity(nj);
            for f in flags {
                let turn = s.take(8 * if f & 1 != 0 { frames } else { 1 })?;
                let turn = turn.chunks_exact(8).map(|b| std::array::from_fn(|k| i16::from_le_bytes([b[2 * k], b[2 * k + 1]]))).collect();
                let place = if f & 2 != 0 {
                    let (lo, size) = (s.f32s::<3>()?, s.f32s::<3>()?);
                    let keys = s.take(6 * frames)?.chunks_exact(6).map(|b| std::array::from_fn(|k| u16::from_le_bytes([b[2 * k], b[2 * k + 1]]))).collect();
                    s.align();
                    Place::Moving { lo, size, keys }
                } else {
                    Place::Still(s.f32s::<3>()?)
                };
                tracks.push(Track { turn, place });
            }
            seqs.push(Seq { name, frames, fps, looped: r[42] & 1 != 0, tracks });
        }
        Ok(Rig { parents, inverse_bind, seqs, prims, materials, families: vec![], joints: vec![], weights: vec![], face: None })
    }

    pub(crate) fn joint_count(&self) -> usize {
        self.parents.len()
    }

    /// Bytes in ordinary memory (nothing of a rig is on the card): every field, array and name kept.
    pub(crate) fn bytes(&self) -> u64 {
        let mut n = self.parents.capacity() * size_of::<i16>()
            + self.inverse_bind.capacity() * size_of::<M34>()
            + self.seqs.capacity() * size_of::<Seq>()
            + self.prims.capacity() * size_of::<(u8, u8)>()
            + self.materials.capacity() * size_of::<Vec<u16>>()
            + self.families.capacity() * size_of::<Vec<Submesh>>()
            + self.joints.capacity() * size_of::<[u8; 4]>()
            + self.weights.capacity() * size_of::<[f32; 4]>();
        for s in &self.seqs {
            n += s.name.capacity() + s.tracks.capacity() * size_of::<Track>();
            for t in &s.tracks {
                n += t.turn.capacity() * size_of::<[i16; 4]>();
                if let Place::Moving { keys, .. } = &t.place {
                    n += keys.capacity() * size_of::<[u16; 3]>();
                }
            }
        }
        for m in &self.materials {
            n += m.capacity() * size_of::<u16>();
        }
        for f in &self.families {
            n += f.capacity() * size_of::<Submesh>();
        }
        (n as u64).saturating_add(self.face.as_ref().map_or(0, Face::bytes))
    }

    fn sample(&self, seq: u16, time: f32, out: &mut Vec<([f32; 4], [f32; 3])>) {
        out.clear();
        let Some(s) = self.seqs.get(usize::from(seq)) else { return };
        let last = (s.frames - 1) as f32;
        let at = time * s.fps;
        let at = if last <= 0.0 { 0.0 } else if s.looped { at.rem_euclid(last) } else { at.clamp(0.0, last) };
        let (a, t) = (at as usize, at.fract());
        let b = (a + 1).min(s.frames - 1);
        out.extend(s.tracks.iter().map(|k| {
            let key = |i: usize| k.turn[i.min(k.turn.len() - 1)].map(f32::from);
            let turn = if k.turn.len() == 1 { unit(key(0)) } else { between(key(a), key(b), t) };
            let place = match &k.place {
                Place::Still(p) => *p,
                Place::Moving { lo, size, keys } => std::array::from_fn(|i| {
                    let (p, q) = (f32::from(keys[a][i]), f32::from(keys[b][i]));
                    lo[i] + size[i] * (p + (q - p) * t) / 65535.0
                }),
            };
            (turn, place)
        }));
    }

    /// The joints' matrices for a pose: bind-pose mesh space to posed mesh space. A sequence that isn't there is left
    /// out; with none at all the mesh stays in its bind pose.
    pub(crate) fn pose(&self, p: &Pose) -> Vec<M34> {
        let (mut a, mut b) = (Vec::new(), Vec::new());
        if p.mix < 1.0 {
            self.sample(p.seq[0], p.time[0], &mut a);
        }
        if p.mix > 0.0 {
            self.sample(p.seq[1], p.time[1], &mut b);
        }
        if a.is_empty() {
            std::mem::swap(&mut a, &mut b);
        } else if !b.is_empty() {
            for (x, y) in a.iter_mut().zip(&b) {
                x.0 = between(x.0, y.0, p.mix);
                x.1 = std::array::from_fn(|i| x.1[i] + (y.1[i] - x.1[i]) * p.mix);
            }
        }
        if a.is_empty() {
            return vec![[[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0]]; self.parents.len()];
        }
        let mut world: Vec<M34> = Vec::with_capacity(a.len());
        for (i, (q, at)) in a.iter().enumerate() {
            let local = matrix(*q, *at);
            world.push(match usize::try_from(self.parents[i]) {
                Ok(up) => mul(&world[up], &local),
                Err(_) => local,
            });
        }
        world.iter().zip(&self.inverse_bind).map(|(w, b)| mul(w, b)).collect()
    }

    /// The parts to draw for a pose's skin and body groups: which skin's records they have, and their numbers.
    pub(crate) fn parts<'a>(&'a self, p: &Pose) -> (usize, impl Iterator<Item = usize> + use<'a>) {
        let family = if usize::from(p.skin) < self.families.len() { usize::from(p.skin) } else { 0 };
        let p = *p;
        (family, self.prims.iter().enumerate().filter(move |(_, g)| p.choice(g.0) == u32::from(g.1)).map(|(i, _)| i))
    }
}

/// How far a pose may take a person out of the box of its bind pose: its longest side, each way.
pub(crate) fn reach(b: &super::parts::Bounds) -> super::parts::Bounds {
    let more = (0..3).map(|k| b.1[k] - b.0[k]).fold(0.0, f32::max);
    (b.0.map(|v| v - more), b.1.map(|v| v + more))
}

fn unit(q: [f32; 4]) -> [f32; 4] {
    let l = q.iter().map(|v| v * v).sum::<f32>().sqrt();
    if l > 1e-6 { q.map(|v| v / l) } else { [0.0, 0.0, 0.0, 1.0] }
}

/// The short way from `a` to `b` (straight, then made a unit again).
fn between(a: [f32; 4], b: [f32; 4], t: f32) -> [f32; 4] {
    let (a, b) = (unit(a), unit(b));
    let s = if a.iter().zip(&b).map(|(x, y)| x * y).sum::<f32>() < 0.0 { -t } else { t };
    unit(std::array::from_fn(|k| a[k] * (1.0 - t) + b[k] * s))
}

fn matrix([x, y, z, w]: [f32; 4], p: [f32; 3]) -> M34 {
    [
        [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w), p[0]],
        [2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w), p[1]],
        [2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y), p[2]],
    ]
}

fn mul(a: &M34, b: &M34) -> M34 {
    std::array::from_fn(|r| std::array::from_fn(|c| a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + if c == 3 { a[r][3] } else { 0.0 }))
}

// ---------------------------------------------------------------------------------------------------------------
// Faces

pub(crate) const FACE_CHUNK: u32 = 0x5846_5952; // "RYFX"
const MAX_RECORDS: usize = 4096;
const MAX_DELTAS: usize = 1 << 20;

#[derive(Clone, Copy, Debug, PartialEq)]
struct Record {
    prim: usize,
    shape: usize,
    /// The weights where it begins, is whole, stays whole to, and is gone.
    targets: [f32; 4],
    scale: f32,
    first: usize,
    count: usize,
}

/// A vertex of its part, its move (times the record's scale) and the normal's, in the game's axes.
type Delta = (u32, [i16; 3], [i16; 3]);

/// A face's shapes: which vertices of which part each one moves.
#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Face {
    pub(crate) shapes: usize,
    records: Vec<Record>,
    deltas: Vec<Delta>,
    /// Per part of the mesh: its first vertex and how many it has.
    pub(crate) prims: Vec<(u32, u32)>,
}

impl Face {
    /// Reads the chunk; `prims` as above. Everything it names is there, or it is refused.
    pub(crate) fn read(chunk: &[u8], prims: &[(u32, u32)]) -> Result<Face, String> {
        Face::read_within(chunk, prims, None)
    }

    /// [`Face::read`] under a memory budget: refuses before copying a big records/deltas block.
    pub(crate) fn read_within(chunk: &[u8], prims: &[(u32, u32)], budget: Option<u64>) -> Result<Face, String> {
        let mut c = Cur(chunk, 0);
        if c.u32()? != FACE_CHUNK || c.u32()? != VERSION {
            return Err("face: not a version 1 chunk".into());
        }
        let shapes = c.count(MOST_SHAPES, "face shapes")?;
        let n = c.count(MAX_RECORDS, "face records")?;
        let bytes = c.u32()? as usize;
        let record_bytes = c.take(n.saturating_mul(36))?;
        let data = c.take(bytes)?;
        let short = |b: &[u8], at: usize| i16::from_le_bytes([b[at], b[at + 1]]);
        let mut total = 0usize;
        for r in record_bytes.chunks_exact(36) {
            let count = u32::from_le_bytes([r[32], r[33], r[34], r[35]]) as usize;
            total = total.checked_add(count).ok_or("face: too many moves")?;
            if total > MAX_DELTAS {
                return Err("face: too many moves".into());
            }
        }
        let need = (record_bytes.len() as u64)
            .saturating_add((n.saturating_mul(size_of::<Record>())) as u64)
            .saturating_add((total.saturating_mul(size_of::<Delta>())) as u64)
            .saturating_add((prims.len().saturating_mul(size_of::<(u32, u32)>())) as u64);
        if budget.is_some_and(|b| need > b) {
            return Err(format!("{}face would exceed the memory budget", super::glb::OVER_BUDGET));
        }
        let records = record_bytes.to_vec();
        let (mut out, mut deltas) = (Vec::with_capacity(n), Vec::with_capacity(total));
        for r in records.chunks_exact(36) {
            let word = |at: usize| u32::from_le_bytes([r[at], r[at + 1], r[at + 2], r[at + 3]]);
            let (prim, shape) = (usize::from(short(r, 0) as u16), usize::from(short(r, 2) as u16));
            let targets: [f32; 4] = std::array::from_fn(|k| f32::from_bits(word(8 + 4 * k)));
            let (scale, at, count) = (f32::from_bits(word(24)), word(28) as usize, word(32) as usize);
            let of = prims.get(prim).ok_or("face: a part that isn't there")?;
            // Written so that a number that is none is refused as well.
            let good = targets.iter().all(|t| t.is_finite()) && targets.windows(2).all(|w| w[0] <= w[1]) && (0.0..=1.0).contains(&scale) && shape < shapes;
            if !good {
                return Err("face: a record that makes no sense".into());
            }
            let first = deltas.len();
            let its = count.checked_mul(16).and_then(|n| at.checked_add(n)).and_then(|e| data.get(at..e)).ok_or("face: a record outside the chunk")?;
            for d in its.chunks_exact(16) {
                let v = u32::from_le_bytes([d[0], d[1], d[2], d[3]]);
                if v >= of.1 {
                    return Err("face: a vertex that isn't there".into());
                }
                // glTF's axes to the game's: (x, y up, z front) is (-x, z, y).
                let turned = |at: usize| [short(d, at).saturating_neg(), short(d, at + 4), short(d, at + 2)];
                deltas.push((v, turned(4), turned(10)));
            }
            out.push(Record { prim, shape, targets, scale, first, count });
        }
        Ok(Face { shapes, records: out, deltas, prims: prims.to_vec() })
    }

    /// The parts these strengths change, each with its vertices as they are then: `put(part, vertices)`.
    pub(crate) fn bend(&self, weights: &[u8], vertices: &[Vertex], mut put: impl FnMut(usize, &[Vertex])) {
        let how = |r: &Record| {
            let ([a, b, c, d], w) = (r.targets, weights.get(r.shape).map_or(0.0, |&w| f32::from(w) / 255.0));
            if w <= a || w >= d {
                0.0
            } else if w < b {
                (w - a) / (b - a)
            } else if w <= c {
                1.0
            } else {
                (d - w) / (d - c)
            }
        };
        let mut on: Vec<(&Record, f32)> = self.records.iter().map(|r| (r, how(r))).filter(|(_, s)| *s > 0.0).collect();
        on.sort_by_key(|(r, _)| r.prim);
        let mut work: Vec<Vertex> = Vec::new();
        for of_part in on.chunk_by(|a, b| a.0.prim == b.0.prim) {
            let part = of_part[0].0.prim;
            let (base, count) = self.prims[part];
            work.clear();
            work.extend_from_slice(&vertices[base as usize..(base + count) as usize]);
            for (r, s) in of_part {
                let (place, normal) = (s * r.scale, s * 2.0 / 32767.0);
                for (v, p, n) in &self.deltas[r.first..r.first + r.count] {
                    let v = &mut work[*v as usize];
                    for k in 0..3 {
                        v.pos[k] += place * f32::from(p[k]);
                        v.normal[k] += normal * f32::from(n[k]);
                    }
                }
            }
            put(part, &work);
        }
    }

    fn bytes(&self) -> u64 {
        (self.deltas.capacity() * size_of::<Delta>()
            + self.records.capacity() * size_of::<Record>()
            + self.prims.capacity() * size_of::<(u32, u32)>()) as u64
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn chunk(records: &[(u16, u16, [f32; 4], f32, u32, u32)], deltas: &[(u32, [i16; 3], [i16; 3])]) -> Vec<u8> {
        let mut c: Vec<u8> = [FACE_CHUNK, 1, 3, records.len() as u32, deltas.len() as u32 * 16].iter().flat_map(|v| v.to_le_bytes()).collect();
        for (prim, shape, t, scale, at, n) in records {
            c.extend([*prim, *shape, 0xFFFF, 0].iter().flat_map(|v| v.to_le_bytes()));
            c.extend(t.iter().chain([scale]).flat_map(|v| v.to_le_bytes()));
            c.extend([*at, *n].iter().flat_map(|v| v.to_le_bytes()));
        }
        for (v, p, n) in deltas {
            c.extend(v.to_le_bytes());
            c.extend(p.iter().chain(n).flat_map(|v| v.to_le_bytes()));
        }
        c
    }

    const WHOLE: [f32; 4] = [0.0, 1.0, 1.0, 2.0];

    #[test]
    fn rig_bytes_counts_every_kept_field() {
        fn grew(before: &mut u64, r: &Rig) {
            let n = r.bytes();
            assert!(n > *before, "{} <= {}", n, *before);
            *before = n;
        }
        let mut r = Rig { parents: vec![], inverse_bind: vec![], seqs: vec![], prims: vec![], materials: vec![], families: vec![], joints: vec![], weights: vec![], face: None };
        assert_eq!(r.bytes(), 0);
        let mut n = 0;
        r.parents.push(-1);
        grew(&mut n, &r);
        r.inverse_bind.push([[0.0; 4]; 3]);
        grew(&mut n, &r);
        r.prims.push((0, 0));
        grew(&mut n, &r);
        r.materials.push(vec![0]);
        grew(&mut n, &r);
        r.families.push(vec![Submesh::default()]);
        grew(&mut n, &r);
        r.joints.push([0; 4]);
        grew(&mut n, &r);
        r.weights.push([0.0; 4]);
        grew(&mut n, &r);
        r.seqs.push(Seq { name: "walk".into(), frames: 1, fps: 30.0, looped: false, tracks: vec![] });
        grew(&mut n, &r);
        r.seqs[0].tracks.push(Track { turn: vec![[0; 4]], place: Place::Moving { lo: [0.0; 3], size: [1.0; 3], keys: vec![[0; 3]] } });
        grew(&mut n, &r);
    }

    #[test]
    fn a_face_moves_only_its_own_vertices() {
        let vertices: Vec<Vertex> = (0..5).map(|i| Vertex { pos: [i as f32, 0.0, 0.0], normal: [0.0, 0.0, 1.0], uv: [0.0; 2] }).collect();
        // Part 1 has the vertices 2, 3 and 4. glTF's (x, up, front) is the game's (-x, front, up).
        let f = Face::read(&chunk(&[(1, 2, WHOLE, 0.001, 0, 1)], &[(1, [10, 20, 30], [0, 0, 0])]), &[(0, 2), (2, 3)]).unwrap();
        assert!(f.bytes() > 0);
        let mut got = Vec::new();
        f.bend(&[0, 0, 255], &vertices, |part, v| got.push((part, v.iter().map(|v| v.pos).collect::<Vec<_>>())));
        assert_eq!(got.len(), 1);
        assert_eq!(got[0].0, 1);
        let want = [[2.0, 0.0, 0.0], [3.0 - 0.01, 0.03, 0.02], [4.0, 0.0, 0.0]];
        assert!(got[0].1.iter().flatten().zip(want.iter().flatten()).all(|(a, b)| (a - b).abs() < 1e-6), "{got:?}");
        // At rest, by another shape, or with too short a list of strengths nothing is written.
        for w in [&[0u8, 0, 0][..], &[255, 255, 0], &[]] {
            f.bend(w, &vertices, |_, _| panic!("moved by {w:?}"));
        }
    }

    #[test]
    fn face_budget_covers_capacity_and_prims_copy() {
        let chunk = chunk(&[(0, 0, WHOLE, 0.001, 0, 1000)], &vec![(1u32, [0i16; 3], [0i16; 3]); 1000]);
        let prims = vec![(0u32, 2u32)];
        assert!(Face::read_within(&chunk, &prims, Some(4)) .is_err());
        assert!(Face::read_within(&chunk, &prims, None).is_ok());
        let size = (36 + size_of::<Record>() + 1000 * size_of::<Delta>() + prims.len() * size_of::<(u32, u32)>()) as u64;
        assert!(Face::read_within(&chunk, &prims, Some(size)).is_ok());
        assert!(super::super::glb::over_budget(&Face::read_within(&chunk, &prims, Some(size - 1)).unwrap_err()));
    }

    #[test]
    fn a_bad_face_is_refused() {
        let good = (0, 0, WHOLE, 0.001, 0, 1);
        let d = [(1, [0; 3], [0; 3])];
        let read = |c: &[u8]| Face::read(c, &[(0, 2)]);
        assert!(read(&chunk(&[good], &d)).is_ok());
        for r in [(1, 0, WHOLE, 0.001, 0, 1), (0, 3, WHOLE, 0.001, 0, 1), (0, 0, [0.0, f32::NAN, 1.0, 2.0], 0.001, 0, 1), (0, 0, WHOLE, f32::NAN, 0, 1), (0, 0, WHOLE, 0.001, 16, 1), (0, 0, WHOLE, 0.001, 0, u32::MAX)] {
            assert!(read(&chunk(&[r], &d)).is_err(), "{r:?}");
        }
        assert!(read(&chunk(&[good], &[(2, [0; 3], [0; 3])])).is_err());
        let whole = chunk(&[good], &d);
        for cut in 0..whole.len() {
            assert!(read(&whole[..cut]).is_err(), "{cut}");
        }
    }
}
