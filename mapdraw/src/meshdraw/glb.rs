//! Reads a binary glTF (`.glb`) into a [`Mesh`] Vodka can draw: one vertex and one index list, one submesh per
//! glTF primitive (its material's colour, texture and alpha test), the textures decoded with their mips.
//!
//! What it reads is what our converter writes (PROVEN on props, a person and a whole map):
//! one GLB binary buffer, float positions / normals / UVs, u8/u16/u32 indices, triangle lists, PNG base colour
//! textures, node trees with TRS or matrix transforms. Skins are not applied (a skinned mesh is drawn in its bind
//! pose) unless the file has the people chunk (`super::skin`). External buffers or images (`uri`), sparse accessors and other primitive modes are refused or skipped.
//!
//! Blend terrain (Source's WorldVertexTransition): a material with `extras.rykers_blend` and a
//! primitive with a VEC4 `COLOR_0` become a blend ([`BlendLayers`]), two textures mixed by `COLOR_0.a`, read whether
//! [`Limits::materials`] is on or not. Everything else reads as before (no `COLOR_0` read, no second texture decoded).
//!
//! Parts (`super::parts`): a node named `part:<id>` and everything under it is that part of the mesh; more skins of a
//! part are nodes outside the scene, named by the root's `extras.rykers_parts`. The vertices are where the file has
//! them, parts and all, so a file with parts drawn whole is the picture it is without them.
//!
//! Axes: glTF is Y up, +Z front, metres; GTA is Z up, metres. GTA (x, y, z) = glTF (-x, z, y), a pure rotation
//! (determinant +1, so the winding stays), done once here (BRIDGE.md 4; `bridge\check_layout.py`).
//!
//! Every size is bounded ([`Limits`]), every offset is checked against its buffer, every index against the vertex
//! count, every float for being finite: the GPU never reads outside a buffer of ours.

use super::json::{self, Json};
use super::parts::{self, Bounds};
use super::bc::{self, Packing};
use super::png;

#[derive(Clone, Copy, Debug, PartialEq, Default)]
#[repr(C)]
pub(crate) struct Vertex {
    pub(crate) pos: [f32; 3],
    pub(crate) normal: [f32; 3],
    pub(crate) uv: [f32; 2],
}
const _: () = assert!(size_of::<Vertex>() == 32);

#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Submesh {
    pub(crate) first: u32,
    pub(crate) count: u32,
    /// Into [`Mesh::textures`]; `None`: the base colour alone.
    pub(crate) texture: Option<u32>,
    /// Linear RGBA multiplier (glTF `baseColorFactor`).
    pub(crate) base: [f32; 4],
    /// Alpha test threshold (glTF `MASK`, and `BLEND` drawn as a mask in v1); 0 = opaque.
    pub(crate) alpha_cutoff: f32,
    pub(crate) two_sided: bool,
    /// glTF `roughnessFactor` ([`DEFAULT_ROUGH`] when the file has none) and `metallicFactor` (0): what the
    /// G-buffer draw writes as gloss and F0 (`crate::meshlight`).
    pub(crate) rough: f32,
    pub(crate) metal: f32,
    /// glTF `alphaMode` `BLEND` (drawn as a mask; `blend = skip` leaves it out of the G-buffer draw).
    pub(crate) blend: bool,
    /// A part of a Source map's 3D skybox (its glTF mesh is named `sky: ...`, the gamelight build's mark): km-scale
    /// scenery, drawn the way the ini's `sky` / F10 "Mesh sky parts" says (`crate::meshlight::SkyMode`) and left
    /// out of the shadow structure unless `sky_shadows = on`.
    pub(crate) sky: bool,
    /// How the part is laid over the picture ([`Layer`]); [`Layer::Solid`] unless materials are read.
    pub(crate) layer: Layer,
    /// The middle of the part (GTA axes, object space): see-through parts are drawn far to near by it.
    pub(crate) mid: [f32; 3],
    /// The part it belongs to (`super::parts`; 0: the map itself) and that part's skin (0: the scene's).
    pub(crate) part: u16,
    pub(crate) variant: u8,
    /// Its box, mesh space.
    pub(crate) bounds: Bounds,
}

impl Default for Submesh {
    fn default() -> Submesh {
        Submesh {
            first: 0,
            count: 0,
            texture: None,
            base: [1.0; 4],
            alpha_cutoff: 0.0,
            two_sided: false,
            rough: DEFAULT_ROUGH,
            metal: 0.0,
            blend: false,
            sky: false,
            layer: Layer::Solid,
            mid: [0.0; 3],
            part: 0,
            variant: 0,
            // Not known: never left out.
            bounds: ([-1e9; 3], [1e9; 3]),
        }
    }
}

/// How a part goes onto the picture (`extras.rykers_look.kind`; without it, `alphaMode` `BLEND` is glass and
/// `extras.additive` is light).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Default)]
pub(crate) enum Layer {
    /// Drawn with depth, lit (with a cutoff: leaves, fences).
    #[default]
    Solid,
    /// Lit like a solid part, its own colour made dark and smooth, its ripples moving.
    Water,
    /// Laid on the ground or wall behind it: its colour goes into the G-buffer's albedo by its alpha.
    Decal,
    /// Colours what is behind it and adds a little of its own.
    Glass,
    /// Adds light (beams, glows, sprites); never hides anything.
    Light,
    /// Multiplies what is behind it by twice its colour (0.5 = no change).
    Stain,
    /// Its colour as it is, no light on it (screens, signs).
    Unlit,
}

impl Layer {
    /// Drawn over the finished picture (after the game's lighting), with depth tested but not written.
    pub(crate) fn over(self) -> bool {
        matches!(self, Layer::Glass | Layer::Light | Layer::Stain)
    }

    fn of(kind: &str) -> Option<Layer> {
        Some(match kind {
            "solid" => Layer::Solid,
            "water" => Layer::Water,
            "decal" => Layer::Decal,
            "glass" => Layer::Glass,
            "light" => Layer::Light,
            "stain" => Layer::Stain,
            _ => return None,
        })
    }
}

/// Whether a glTF mesh name marks a part of the 3D skybox ([`Submesh::sky`]): `sky:` at its start, any case.
pub(crate) fn sky_name(name: &str) -> bool {
    name.trim_start().get(..4).is_some_and(|p| p.eq_ignore_ascii_case("sky:"))
}

/// A submesh's roughness when its material says nothing about it.
pub(crate) const DEFAULT_ROUGH: f32 = 0.8;

/// Bytes a vertex of the second vertex stream takes on the card (`meshdraw::pass`): the tangent as 4 x SNORM16 and
/// the blend weight and the baked darkness as UNORM8 (+ 2 bytes unused), then the baked shade's UV as 2 x UNORM16.
pub(crate) const EXTRA_STRIDE: usize = 16;
/// A person's second stream: the same, then four joints (u8) and their weights (UNORM16).
pub(crate) const PERSON_STRIDE: usize = 28;
/// Bytes of one submesh's material record on the card (a constant buffer view: 256-byte steps).
pub(crate) const MATERIAL_RECORD: usize = 256;

/// What a texture is used as: how its mips are made and how it is packed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Use {
    Colour = 0,
    /// Plain numbers in RGB (detail).
    Data = 1,
    /// A normal map: mips made unit length again.
    Normal = 2,
    /// Colour with an alpha test: its mips keep the share of texels that pass (leaves do not thin out far away).
    Cutout = 3,
    /// Roughness, in green.
    Rough = 4,
    /// Two plain numbers (a blend's modulate mask).
    Pair = 5,
    /// Baked shade, in red: few mips, so its neighbours do not bleed in.
    Shade = 6,
}
const USES: usize = 7;

/// RGBA8 with a full mip chain, largest first, each level tightly packed. `srgb`: colour (base colour, glow), to be
/// sampled through an sRGB view; `false`: data (normal map, roughness, detail), to be sampled as plain UNORM.
#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Texture {
    pub(crate) width: u32,
    pub(crate) height: u32,
    pub(crate) mips: std::sync::Arc<Vec<Vec<u8>>>,
    pub(crate) srgb: bool,
    /// A picture several meshes use ([`super::chunks`]); `None`: this mesh's own.
    pub(crate) share: Option<std::sync::Arc<super::chunks::Share>>,
    /// How each level is stored (`crate::meshdraw::bc`); RGBA8 unless [`Limits::compress`].
    pub(crate) packing: Packing,
    /// Black all over with no hole in it. On a see-through part that is light added on top, and there is none: the clear
    /// glass of a pair of spectacles.
    pub(crate) nothing: bool,
}

/// The rest of a submesh's glTF material (MATERIALS.md), read only when [`Limits::materials`] is on; one per
/// submesh, same order as [`Mesh::submeshes`]. Texture numbers index [`Mesh::textures`].
#[derive(Clone, Debug, PartialEq)]
pub(crate) struct MaterialExtra {
    /// `normalTexture`: tangent-space normal map, linear, glTF style (+Y = up the image); with [`Mesh::tangents`]:
    /// `N' = normalize(T x + B y + N z)`, `B = cross(N, T.xyz) * T.w`. `normal_scale` scales x and y.
    pub(crate) normal: Option<u32>,
    pub(crate) normal_scale: f32,
    /// `metallicRoughnessTexture`, linear: G x [`Submesh::rough`] = roughness, B x [`Submesh::metal`] = metal.
    pub(crate) rough_metal: Option<u32>,
    /// `emissiveTexture` (sRGB) x `emissiveFactor` (linear RGB; all 0 = no glow).
    pub(crate) emissive: Option<u32>,
    pub(crate) emissive_factor: [f32; 3],
    /// `KHR_materials_unlit`: the base colour as it is, no lighting.
    pub(crate) unlit: bool,
    /// `RYKERS_blend`: lerp(layer 1, layer 2, [`Mesh::blend_weights`]) for base colour, normal and roughness.
    pub(crate) blend: Option<BlendLayers>,
    /// `RYKERS_detail`: (texture, uv scale, factor): albedo x lerp(1, 2 x detail, factor), detail read linear.
    pub(crate) detail: Option<(u32, f32, f32)>,
    /// `occlusionTexture` on `TEXCOORD_1` ([`Mesh::shade_uv`]): the map's baked light as a shade, 1 = open sky.
    pub(crate) shade: Option<u32>,
    /// `extras.rykers_look`: how the maps move and what the part is.
    pub(crate) motion: Motion,
    pub(crate) layer: Layer,
}

/// Moving textures (`extras.rykers_look`).
#[derive(Clone, Copy, Debug, PartialEq, Default)]
pub(crate) struct Motion {
    /// UV a second of the base (and its maps), and of water's second ripple.
    pub(crate) scroll: [f32; 2],
    pub(crate) scroll2: [f32; 2],
    /// Pictures of an animation in one texture: columns, rows, pictures, pictures a second. Columns 0: none.
    pub(crate) frames: [f32; 4],
}

impl Default for MaterialExtra {
    fn default() -> MaterialExtra {
        MaterialExtra { normal: None, normal_scale: 1.0, rough_metal: None, emissive: None, emissive_factor: [0.0; 3], unlit: false, blend: None, detail: None, shade: None, motion: Motion::default(), layer: Layer::Solid }
    }
}

/// Both layers of a `RYKERS_blend` pair (index 0 = layer 1 = weight 0, index 1 = layer 2 = weight 1).
#[derive(Clone, Debug, PartialEq)]
pub(crate) struct BlendLayers {
    pub(crate) base: [Option<u32>; 2],
    pub(crate) base_factor: [[f32; 4]; 2],
    pub(crate) normal: [Option<u32>; 2],
    pub(crate) rough_metal: [Option<u32>; 2],
    pub(crate) rough: [f32; 2],
    /// `$blendmodulatetexture` (plain numbers): sharpens the weight, `smoothstep(g - r, g + r, w)`.
    pub(crate) modulate: Option<u32>,
    /// Each layer's own UV transform (`None`: the vertex UV as it is).
    pub(crate) uv: [Option<UvTransform>; 2],
}

impl Texture {
    pub(crate) fn bytes(&self) -> usize {
        self.mips.iter().map(Vec::len).sum()
    }
}

#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Mesh {
    pub(crate) vertices: Vec<Vertex>,
    pub(crate) indices: Vec<u32>,
    pub(crate) submeshes: Vec<Submesh>,
    pub(crate) textures: Vec<Texture>,
    /// GTA axes, metres.
    pub(crate) bbox: ([f32; 3], [f32; 3]),
    /// glTF `TANGENT` in GTA axes (xyz unit, w = +-1 handedness), one per vertex; empty when no primitive has one
    /// or [`Limits::materials`] is off. A vertex of a primitive without tangents holds [0, 0, 0, 1]: the shaders
    /// then leave its normal map out (the converter writes tangents for every primitive with a normal map).
    pub(crate) tangents: Vec<[f32; 4]>,
    /// `COLOR_0.a` (the `RYKERS_blend` weight), one per vertex; empty when no primitive has a VEC4 `COLOR_0` or
    /// [`Limits::materials`] is off.
    pub(crate) blend_weights: Vec<f32>,
    /// `TEXCOORD_1` (0..1, the baked shade's place) and the attribute `_SHADE` as a darkness (0 = open sky), one per
    /// vertex; empty when no primitive has either or [`Limits::materials`] is off.
    pub(crate) shade_uv: Vec<[f32; 2]>,
    pub(crate) darkness: Vec<f32>,
    /// One per submesh when [`Limits::materials`] is on or a part is a blend, else empty.
    pub(crate) materials: Vec<MaterialExtra>,
    /// A part is see-through, unlit or glows (`crate::meshdraw::pass::over_kind`).
    pub(crate) over_parts: bool,
    /// A person's skeleton, sequences, skins and body groups (the file has a `RYPL` chunk, [`super::skin`]).
    pub(crate) rig: Option<super::skin::Rig>,
}

impl Mesh {
    pub(crate) fn triangles(&self) -> u32 {
        (self.indices.len() / 3) as u32
    }

    /// Whether the mesh has anything for the second vertex stream.
    pub(crate) fn has_extra(&self) -> bool {
        !(self.tangents.is_empty() && self.blend_weights.is_empty() && self.shade_uv.is_empty() && self.darkness.is_empty())
    }

    /// What the GPU copies take: vertices, indices and every mip of every texture; with materials, the second vertex
    /// stream ([`EXTRA_STRIDE`] bytes a vertex: tangent and blend weight) and one material record per submesh.
    pub(crate) fn gpu_bytes(&self) -> u64 {
        let (extra, records) = match &self.rig {
            // A person: joints and weights as well, and records for every skin.
            Some(r) => (self.vertices.len() * PERSON_STRIDE, self.submeshes.len() * MATERIAL_RECORD * (1 + r.families.len())),
            None => (if !self.has_extra() { 0 } else { self.vertices.len() * EXTRA_STRIDE }, if self.materials.is_empty() { 0 } else { self.submeshes.len() * MATERIAL_RECORD }),
        };
        (self.vertices.len() * size_of::<Vertex>() + self.indices.len() * 4 + extra + records) as u64
            + self.textures.iter().map(|t| t.bytes() as u64).sum::<u64>()
            + self.textures.iter().skip(UNCOUNTED).map(|t| (t.bytes() as u64).next_multiple_of(STEP) - t.bytes() as u64).sum::<u64>()
    }

    /// Mesh 0: a 1 m cube centred on its origin, each face its own colour (+X red, -X dark red, +Y green, -Y dark
    /// green, +Z blue, -Z dark blue), no texture: the first placement test needs no file.
    pub(crate) fn cube() -> Mesh {
        let faces: [([f32; 3], [f32; 3], [f32; 3], [f32; 4]); 6] = [
            ([1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0], [0.9, 0.1, 0.1, 1.0]),
            ([-1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [0.0, 0.0, 1.0], [0.35, 0.05, 0.05, 1.0]),
            ([0.0, 1.0, 0.0], [-1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.1, 0.9, 0.1, 1.0]),
            ([0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.05, 0.35, 0.05, 1.0]),
            ([0.0, 0.0, 1.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.1, 0.2, 0.95, 1.0]),
            ([0.0, 0.0, -1.0], [1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [0.05, 0.05, 0.35, 1.0]),
        ];
        let mut mesh = Mesh {
            vertices: vec![],
            indices: vec![],
            submeshes: vec![],
            textures: vec![],
            bbox: ([-0.5; 3], [0.5; 3]),
            tangents: vec![],
            blend_weights: vec![],
            shade_uv: vec![],
            darkness: vec![],
            materials: vec![],
            over_parts: false,
            rig: None,
        };
        for (n, u, v, colour) in faces {
            let base = mesh.vertices.len() as u32;
            for (su, sv) in [(-1.0f32, -1.0f32), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0)] {
                let pos = std::array::from_fn(|k| 0.5 * n[k] + 0.5 * su * u[k] + 0.5 * sv * v[k]);
                mesh.vertices.push(Vertex { pos, normal: n, uv: [(su + 1.0) * 0.5, (1.0 - sv) * 0.5] });
            }
            let mut bounds = parts::EMPTY;
            mesh.vertices[base as usize..].iter().for_each(|v| parts::grow(&mut bounds, v.pos));
            let first = mesh.indices.len() as u32;
            // Counter-clockwise seen from outside (u x v = n).
            mesh.indices.extend_from_slice(&[base, base + 1, base + 2, base, base + 2, base + 3]);
            mesh.submeshes.push(Submesh {
                first,
                count: 6,
                texture: None,
                base: colour,
                alpha_cutoff: 0.0,
                two_sided: false,
                bounds,
                ..Submesh::default()
            });
        }
        mesh
    }
}

/// How every refusal for size starts: the loader tells the mod "too big" then, not "broken" ([`too_big`]).
const BIG: &str = "glb: too big: ";

/// A reason of this reader that is about the file's size: making the same file again doesn't help.
pub(crate) fn too_big(why: &str) -> bool {
    why.starts_with(BIG)
}

/// Every texture is a piece of the card's memory of its own, and Windows gives those out in steps of this.
const STEP: u64 = 64 << 10;
/// So many textures were allowed before; what the steps waste is counted for those beyond (a map that fitted
/// before still does).
const UNCOUNTED: usize = 1024;

/// Size limits a file must keep (DESIGN.md 4.2 / 7.1).
#[derive(Clone, Copy, Debug)]
pub(crate) struct Limits {
    pub(crate) file_bytes: usize,
    pub(crate) vertices: usize,
    pub(crate) indices: usize,
    /// Counted once for each picture in each of its uses ([`Use`]). Each takes one place of the table of pictures
    /// (32768 for everything on the card, `gpu.rs`), nothing else has a size that goes by it: the bytes are what
    /// protects the card ([`Limits::texture_bytes`], then the budget all maps share).
    pub(crate) textures: usize,
    pub(crate) texture_side: u32,
    pub(crate) nodes_visited: usize,
    /// All decoded texels with their mips, in bytes: small PNGs can decode to gigabytes (a solid 4096 x 4096
    /// image is a few kB), checked as each image is decoded, before the budget is.
    pub(crate) texture_bytes: usize,
    /// Read the rest of the material too ([`MaterialExtra`], [`Mesh::tangents`], [`Mesh::blend_weights`]): normal,
    /// roughness, glow and detail textures are decoded as well (more memory: MATERIALS.md 6). Off: exactly
    /// what was read before.
    pub(crate) materials: bool,
    /// With [`Limits::materials`]: data textures (normal, roughness, detail) of 64 x 64 and more lose their top
    /// mip (half size, a quarter of the memory). Colour (base, glow) stays whole.
    pub(crate) data_half: bool,
    /// Pack textures into blocks (BC1/3/4/5) as they are read: 4 to 8 times less graphics memory.
    pub(crate) compress: bool,
    /// Textures larger than this lose top mips until they fit.
    pub(crate) keep_side: u32,
}

impl Default for Limits {
    fn default() -> Limits {
        Limits {
            file_bytes: 512 << 20,
            vertices: 4_000_000,
            indices: 12_000_000,
            textures: 4096,
            texture_side: 4096,
            nodes_visited: 100_000,
            texture_bytes: 1 << 30,
            materials: false,
            data_half: false,
            compress: false,
            keep_side: 4096,
        }
    }
}

const GLB_MAGIC: u32 = 0x4654_6C67; // "glTF"
const CHUNK_JSON: u32 = 0x4E4F_534A;
const CHUNK_BIN: u32 = 0x004E_4942;

fn le32(b: &[u8], at: usize) -> Option<u32> {
    b.get(at..at + 4).map(|s| u32::from_le_bytes([s[0], s[1], s[2], s[3]]))
}

type M4 = [[f64; 4]; 4];
const IDENTITY: M4 = [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]];

/// Column-vector matrices as glTF writes them (`matrix` column-major): m[row][col].
fn mul(a: &M4, b: &M4) -> M4 {
    std::array::from_fn(|i| std::array::from_fn(|j| (0..4).map(|k| a[i][k] * b[k][j]).sum()))
}

fn node_matrix(node: &Json) -> Result<M4, String> {
    if let Some(m) = node.get("matrix") {
        let v = m.floats::<16>().ok_or("glb: node matrix not 16 numbers")?;
        return Ok(std::array::from_fn(|r| std::array::from_fn(|c| v[c * 4 + r])));
    }
    let t = node.get("translation").map(|t| t.floats::<3>().ok_or("glb: bad translation")).transpose()?.unwrap_or([0.0; 3]);
    let q = node.get("rotation").map(|r| r.floats::<4>().ok_or("glb: bad rotation")).transpose()?.unwrap_or([0.0, 0.0, 0.0, 1.0]);
    let s = node.get("scale").map(|s| s.floats::<3>().ok_or("glb: bad scale")).transpose()?.unwrap_or([1.0; 3]);
    let [x, y, z, w] = q;
    let rot = [
        [1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)],
        [2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)],
        [2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)],
    ];
    let mut m = IDENTITY;
    for r in 0..3 {
        for c in 0..3 {
            m[r][c] = rot[r][c] * s[c];
        }
        m[r][3] = t[r];
    }
    Ok(m)
}

/// The cofactor matrix of the upper 3x3 (det x inverse-transpose): what normals transform by, sign included.
fn normal_matrix(m: &M4) -> [[f64; 3]; 3] {
    let a = |r: usize, c: usize| m[r][c];
    [
        [a(1, 1) * a(2, 2) - a(1, 2) * a(2, 1), a(1, 2) * a(2, 0) - a(1, 0) * a(2, 2), a(1, 0) * a(2, 1) - a(1, 1) * a(2, 0)],
        [a(0, 2) * a(2, 1) - a(0, 1) * a(2, 2), a(0, 0) * a(2, 2) - a(0, 2) * a(2, 0), a(0, 1) * a(2, 0) - a(0, 0) * a(2, 1)],
        [a(0, 1) * a(1, 2) - a(0, 2) * a(1, 1), a(0, 2) * a(1, 0) - a(0, 0) * a(1, 2), a(0, 0) * a(1, 1) - a(0, 1) * a(1, 0)],
    ]
}

fn det3(m: &M4) -> f64 {
    m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
        + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])
}

/// glTF axes to GTA's: (x, y, z) -> (-x, z, y).
fn to_game(v: [f64; 3]) -> [f32; 3] {
    [-v[0] as f32, v[2] as f32, v[1] as f32]
}

struct Doc<'a> {
    j: Json,
    bin: &'a [u8],
}

impl Doc<'_> {
    fn list(&self, key: &str) -> &[Json] {
        self.j.get(key).map_or(&[], Json::arr)
    }

    /// The bytes of buffer view `i` (inside the GLB binary chunk) and its stride.
    fn view(&self, i: usize) -> Result<(&[u8], Option<usize>), String> {
        let v = self.list("bufferViews").get(i).ok_or(format!("glb: no bufferView {i}"))?;
        let buffer = v.get("buffer").and_then(Json::index).ok_or("glb: bufferView without buffer")?;
        if buffer != 0 {
            return Err("glb: a second buffer (only the GLB binary chunk is read)".into());
        }
        let off = v.get("byteOffset").map_or(Some(0), Json::index).ok_or("glb: bad byteOffset")?;
        let len = v.get("byteLength").and_then(Json::index).ok_or("glb: bad byteLength")?;
        let end = off.checked_add(len).ok_or("glb: bufferView overflows")?;
        let bytes = self.bin.get(off..end).ok_or(format!("glb: bufferView {i} outside the binary chunk"))?;
        let stride = v.get("byteStride").map(|s| s.index().filter(|&s| (4..=252).contains(&s) && s % 4 == 0)).map(|s| s.ok_or("glb: bad byteStride")).transpose()?;
        Ok((bytes, stride))
    }

    /// Accessor `i`: its elements as `comps` numbers each (floats, or normalised integers), checked inside its view.
    fn floats(&self, i: usize, comps: usize, max: usize) -> Result<Vec<f32>, String> {
        let a = self.list("accessors").get(i).ok_or(format!("glb: no accessor {i}"))?;
        if a.get("sparse").is_some() {
            return Err("glb: sparse accessor (not read)".into());
        }
        let count = a.get("count").and_then(Json::index).ok_or("glb: accessor without count")?;
        if count > max {
            return Err(format!("glb: accessor {i} has {count} elements (limit {max})"));
        }
        let want = match comps {
            1 => "SCALAR",
            2 => "VEC2",
            3 => "VEC3",
            _ => "VEC4",
        };
        if a.get("type").and_then(Json::str) != Some(want) {
            return Err(format!("glb: accessor {i} is not {want}"));
        }
        let kind = a.get("componentType").and_then(Json::index).ok_or("glb: no componentType")?;
        let normalized = a.get("normalized").and_then(Json::bool).unwrap_or(false);
        let size = match (kind, normalized) {
            (5126, _) => 4,
            (5121, true) => 1,
            (5123, true) => 2,
            _ => return Err(format!("glb: accessor {i} component type {kind} (float or normalised u8/u16 read)")),
        };
        let view = a.get("bufferView").and_then(Json::index).ok_or("glb: accessor without bufferView")?;
        let (bytes, stride) = self.view(view)?;
        let off = a.get("byteOffset").map_or(Some(0), Json::index).ok_or("glb: bad accessor byteOffset")?;
        let elem = size * comps;
        let stride = stride.unwrap_or(elem);
        if count > 0 {
            let last_end = off.checked_add((count - 1).checked_mul(stride).ok_or("glb: overflow")?).and_then(|v| v.checked_add(elem));
            if last_end.is_none_or(|e| e > bytes.len()) {
                return Err(format!("glb: accessor {i} reaches outside its bufferView"));
            }
        }
        let mut out = Vec::with_capacity(count * comps);
        for e in 0..count {
            let at = off + e * stride;
            for c in 0..comps {
                let p = at + c * size;
                let v = match size {
                    4 => f32::from_le_bytes([bytes[p], bytes[p + 1], bytes[p + 2], bytes[p + 3]]),
                    2 => f32::from(u16::from_le_bytes([bytes[p], bytes[p + 1]])) / 65535.0,
                    _ => f32::from(bytes[p]) / 255.0,
                };
                if !v.is_finite() {
                    return Err(format!("glb: accessor {i} holds a number that is not finite"));
                }
                out.push(v);
            }
        }
        Ok(out)
    }

    /// A primitive's joints (u8) and weights, one set a vertex, the joints inside the rig and the weights a whole.
    #[allow(clippy::type_complexity)]
    fn skin(&self, attrs: &Json, count: usize, rig: &super::skin::Rig) -> Result<(Vec<[u8; 4]>, Vec<[f32; 4]>), String> {
        let (Some(j), Some(w)) = (attrs.get("JOINTS_0").and_then(Json::index), attrs.get("WEIGHTS_0").and_then(Json::index)) else {
            return Err("glb: a person's part without joints or weights".into());
        };
        let a = self.list("accessors").get(j).ok_or("glb: no joints accessor")?;
        let good = a.get("type").and_then(Json::str) == Some("VEC4") && a.get("componentType").and_then(Json::index) == Some(5121) && a.get("sparse").is_none();
        let (bytes, stride) = self.view(a.get("bufferView").and_then(Json::index).ok_or("glb: joints without bufferView")?)?;
        let off = a.get("byteOffset").map_or(Some(0), Json::index).ok_or("glb: bad joints offset")?;
        if !good || stride.is_some_and(|s| s != 4) || a.get("count").and_then(Json::index) != Some(count) {
            return Err("glb: joints are not four bytes a vertex".into());
        }
        let bytes = off.checked_add(count * 4).and_then(|e| bytes.get(off..e)).ok_or("glb: joints reach outside their bufferView")?;
        let joints: Vec<[u8; 4]> = bytes.chunks_exact(4).map(|b| [b[0], b[1], b[2], b[3]]).collect();
        let weights = self.floats(w, 4, count)?;
        if weights.len() != count * 4 || joints.iter().flatten().any(|&j| usize::from(j) >= rig.joint_count()) {
            return Err("glb: a vertex on a joint that isn't there, or without weights".into());
        }
        let weights = weights.chunks_exact(4).map(|w| {
            let w: [f32; 4] = std::array::from_fn(|k| w[k].max(0.0));
            let sum: f32 = w.iter().sum();
            if sum > 1e-6 { w.map(|v| v / sum) } else { [1.0, 0.0, 0.0, 0.0] }
        });
        Ok((joints, weights.collect()))
    }

    fn indices(&self, i: usize, max: usize) -> Result<Vec<u32>, String> {
        let a = self.list("accessors").get(i).ok_or(format!("glb: no accessor {i}"))?;
        if a.get("sparse").is_some() || a.get("type").and_then(Json::str) != Some("SCALAR") {
            return Err(format!("glb: index accessor {i} not a plain SCALAR"));
        }
        let count = a.get("count").and_then(Json::index).ok_or("glb: accessor without count")?;
        if count > max {
            return Err(format!("{BIG}{count} indices (limit {max})"));
        }
        let size = match a.get("componentType").and_then(Json::index) {
            Some(5121) => 1,
            Some(5123) => 2,
            Some(5125) => 4,
            k => return Err(format!("glb: index type {k:?}")),
        };
        let view = a.get("bufferView").and_then(Json::index).ok_or("glb: accessor without bufferView")?;
        let (bytes, stride) = self.view(view)?;
        let off = a.get("byteOffset").map_or(Some(0), Json::index).ok_or("glb: bad accessor byteOffset")?;
        let stride = stride.unwrap_or(size);
        if count > 0 {
            let last_end = off.checked_add((count - 1).checked_mul(stride).ok_or("glb: overflow")?).and_then(|v| v.checked_add(size));
            if last_end.is_none_or(|e| e > bytes.len()) {
                return Err(format!("glb: index accessor {i} reaches outside its bufferView"));
            }
        }
        Ok((0..count)
            .map(|e| {
                let p = off + e * stride;
                match size {
                    1 => u32::from(bytes[p]),
                    2 => u32::from(u16::from_le_bytes([bytes[p], bytes[p + 1]])),
                    _ => u32::from_le_bytes([bytes[p], bytes[p + 1], bytes[p + 2], bytes[p + 3]]),
                }
            })
            .collect())
    }
}

/// A 2x3 UV transform `[[a, b, c], [d, e, f]]`: (u, v) -> (a u + b v + c, d u + e v + f).
pub(crate) type UvTransform = [[f64; 3]; 2];

/// What this reader uses of a material's `extras.rykers_blend` (hl2blend `FORMAT.md`, version 1).
#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct BlendSpec {
    /// glTF texture indices.
    pub(crate) texture: usize,
    pub(crate) modulate: Option<usize>,
    pub(crate) uv1: Option<UvTransform>,
    pub(crate) uv2: Option<UvTransform>,
}

/// A material's blend, `None` when it has none or it is not one this reader knows (another version, another
/// factor, a texCoord other than 0, a malformed transform): the part is then drawn as before, texture 1 alone.
pub(crate) fn blend_spec(mat: &Json) -> Option<BlendSpec> {
    let b = mat.get("extras")?.get("rykers_blend")?;
    if b.get("version").and_then(Json::num) != Some(1.0) {
        return None;
    }
    if b.get("factor").is_some_and(|f| f.str() != Some("COLOR_0.a")) {
        return None;
    }
    let tex_ref = |t: &Json| -> Option<usize> {
        if t.get("texCoord").is_some_and(|c| c.index() != Some(0)) {
            return None;
        }
        t.get("index")?.index()
    };
    let transform = |t: Option<&Json>| -> Option<Option<UvTransform>> {
        let Some(t) = t else { return Some(None) };
        let rows = t.arr();
        if rows.len() != 2 {
            return None;
        }
        let r0 = rows[0].floats::<3>()?;
        let r1 = rows[1].floats::<3>()?;
        let m = [r0, r1];
        m.iter().flatten().all(|v| v.is_finite()).then_some(Some(m))
    };
    let blend_texture = b.get("blendTexture")?;
    let texture = tex_ref(blend_texture)?;
    let modulate = match b.get("modulateTexture") {
        None | Some(Json::Null) => None,
        Some(m) => Some(tex_ref(m)?),
    };
    Some(BlendSpec { texture, modulate, uv1: transform(b.get("baseUvTransform"))?, uv2: transform(blend_texture.get("uvTransform"))? })
}

/// `uv` through `t` (or as it is).
#[cfg(test)]
pub(crate) fn apply_uv(t: Option<&UvTransform>, uv: [f32; 2]) -> [f32; 2] {
    let Some(t) = t else { return uv };
    let (u, v) = (f64::from(uv[0]), f64::from(uv[1]));
    [(t[0][0] * u + t[0][1] * v + t[0][2]) as f32, (t[1][0] * u + t[1][1] * v + t[1][2]) as f32]
}

/// Mips of an RGBA8 image, box-filtered (in sRGB bytes: close enough for v1), down to 1x1.
#[cfg(test)]
pub(crate) fn mips(img: &png::Image) -> Vec<Vec<u8>> {
    mips_of(img, Use::Colour)
}

/// Mips of an alpha-tested texture: each level's alpha is scaled until as many texels pass 0.5 as in the top one.
fn keep_coverage(levels: &mut [Vec<u8>]) {
    let share = |l: &[u8], scale: f32| l.chunks_exact(4).filter(|p| f32::from(p[3]) * scale >= 127.5).count() as f32 / (l.len() / 4).max(1) as f32;
    let Some(want) = levels.first().map(|l| share(l, 1.0)) else { return };
    if want <= 0.0 || want >= 1.0 {
        return;
    }
    for l in &mut levels[1..] {
        let (mut lo, mut hi) = (0.25f32, 4.0f32);
        for _ in 0..10 {
            let m = 0.5 * (lo + hi);
            if share(l, m) < want { lo = m } else { hi = m }
        }
        for p in l.chunks_exact_mut(4) {
            p[3] = (f32::from(p[3]) * hi).ceil().min(255.0) as u8;
        }
    }
}

/// [`mips`] for a texture used as `kind`: a normal map's xyz is made unit length again at each level (an average
/// of normals is shorter than 1; the next level is made from the renormalised one).
pub(crate) fn mips_of(img: &png::Image, kind: Use) -> Vec<Vec<u8>> {
    let mut levels = vec![img.rgba.clone()];
    let (mut w, mut h) = (img.width as usize, img.height as usize);
    while w > 1 || h > 1 {
        let (nw, nh) = ((w / 2).max(1), (h / 2).max(1));
        let src = levels.last().map_or(&[][..], Vec::as_slice);
        let mut dst = vec![0u8; nw * nh * 4];
        for y in 0..nh {
            for x in 0..nw {
                for c in 0..4 {
                    let mut sum = 0u32;
                    let mut n = 0u32;
                    for (dy, dx) in [(0, 0), (0, 1), (1, 0), (1, 1)] {
                        let (sx, sy) = ((x * 2 + dx).min(w - 1), (y * 2 + dy).min(h - 1));
                        sum += u32::from(src[(sy * w + sx) * 4 + c]);
                        n += 1;
                    }
                    dst[(y * nw + x) * 4 + c] = ((sum + n / 2) / n) as u8;
                }
            }
        }
        if kind == Use::Normal {
            renormalise(&mut dst);
        }
        levels.push(dst);
        (w, h) = (nw, nh);
    }
    levels
}

/// A glTF mesh as a node has it: its node-to-root transform, and the part it is of.
struct Placed {
    mesh: usize,
    m: M4,
    part: u16,
    variant: u8,
    /// The place's own shade (`extras.rykers_shade`, 1 = open sky).
    shade: f32,
}

/// More skins of parts: (part, skin, node) from the root's `extras.rykers_parts` (version 1), whose `variants` are
/// `{"<part>": {"<skin>": node}}`. What is not of that form is left out: the part then has its own skin alone.
fn variant_nodes(doc: &Doc) -> Vec<(u16, u8, usize)> {
    let mut out = Vec::new();
    let Some(p) = doc.j.get("extras").and_then(|e| e.get("rykers_parts")) else { return out };
    if p.get("version").and_then(Json::num) != Some(1.0) {
        return out;
    }
    let Some(Json::Obj(of_part)) = p.get("variants") else { return out };
    for (part, skins) in of_part {
        let (Some(part), Json::Obj(skins)) = (parts::part_name(&format!("part:{part}")), skins) else { continue };
        for (skin, node) in skins {
            if let (Ok(skin @ 1..), Some(node)) = (skin.parse::<u8>(), node.index()) {
                out.push((part, skin, node));
            }
        }
    }
    out
}

/// Each texel's xyz (bytes 0..255 for -1..1) scaled back to unit length; a texel at the middle (length under 0.02:
/// all three bytes 127 or 128, no direction) becomes flat (0, 0, 1).
fn renormalise(texels: &mut [u8]) {
    for t in texels.chunks_exact_mut(4) {
        let v = [0, 1, 2].map(|c| f32::from(t[c]) / 127.5 - 1.0);
        let l = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]).sqrt();
        let n = if l > 0.02 { v.map(|x| x / l) } else { [0.0, 0.0, 1.0] };
        for c in 0..3 {
            t[c] = ((n[c] + 1.0) * 127.5).round().clamp(0.0, 255.0) as u8;
        }
    }
}

/// A decoded picture as the texture of its use: its mips, halved until it fits (`cap`: a big map's cells ask for
/// smaller ones, [`super::chunks`]; a baked shade is left at its size), packed when asked for.
pub(crate) fn texture(pic: &png::Image, kind: Use, limits: &Limits, cap: Option<u32>) -> Texture {
    let mut levels = mips_of(pic, kind);
    let (mut width, mut height) = (pic.width, pic.height);
    let colour = matches!(kind, Use::Colour | Use::Cutout);
    let mut halvings = u32::from(limits.data_half && !colour && kind != Use::Shade && width >= 64 && height >= 64);
    let most = limits.keep_side.max(64).min(cap.filter(|_| kind != Use::Shade).unwrap_or(u32::MAX));
    while (width >> halvings).max(height >> halvings) > most {
        halvings += 1;
    }
    for _ in 0..halvings {
        levels.remove(0);
        (width, height) = ((width / 2).max(1), (height / 2).max(1));
    }
    if kind == Use::Cutout {
        keep_coverage(&mut levels);
    }
    if kind == Use::Shade {
        levels.truncate(3);
    }
    let nothing = colour && levels[0].chunks_exact(4).all(|p| p[0].max(p[1]).max(p[2]) <= 4 && p[3] == 255);
    // Blocks need a top level of whole blocks.
    let packing = if !limits.compress || width % 4 != 0 || height % 4 != 0 {
        Packing::Rgba8
    } else {
        match kind {
            Use::Colour if levels[0].chunks_exact(4).all(|p| p[3] == 255) => Packing::Bc1,
            Use::Colour | Use::Cutout => Packing::Bc3,
            Use::Data => Packing::Bc1,
            Use::Normal | Use::Pair => Packing::Bc5,
            Use::Rough | Use::Shade => Packing::Bc4,
        }
    };
    // One number a texel: roughness is green in the file, shade red; the shader reads either from any channel.
    let channel = usize::from(kind == Use::Rough);
    if packing != Packing::Rgba8 {
        for (level, l) in levels.iter_mut().enumerate() {
            *l = bc::pack(packing, channel, (width >> level).max(1), (height >> level).max(1), l);
        }
    }
    Texture { width, height, mips: std::sync::Arc::new(levels), srgb: colour, packing, share: None, nothing }
}

/// Reads a `.glb` file's bytes.
#[cfg(test)]
pub(crate) fn read(bytes: &[u8], limits: &Limits) -> Result<Mesh, String> {
    read_with(bytes, limits, None)
}

/// [`read`], for a cell of a big map: where its shared pictures are, and the cap on every picture's size.
pub(crate) fn read_with(bytes: &[u8], limits: &Limits, pictures: Option<&super::chunks::Pictures>) -> Result<Mesh, String> {
    if bytes.len() > limits.file_bytes {
        return Err(format!("{BIG}{} bytes (limit {})", bytes.len(), limits.file_bytes));
    }
    if le32(bytes, 0) != Some(GLB_MAGIC) {
        return Err("glb: not a binary glTF (magic)".into());
    }
    if le32(bytes, 4) != Some(2) {
        return Err("glb: not glTF version 2".into());
    }
    let total = le32(bytes, 8).ok_or("glb: cut header")? as usize;
    if total > bytes.len() || total < 20 {
        return Err("glb: length in the header is wrong".into());
    }
    let bytes = &bytes[..total];
    let json_len = le32(bytes, 12).ok_or("glb: cut")? as usize;
    if le32(bytes, 16) != Some(CHUNK_JSON) {
        return Err("glb: first chunk is not JSON".into());
    }
    let json_bytes = bytes.get(20..20 + json_len).ok_or("glb: JSON chunk past the end")?;
    let mut bin: &[u8] = &[];
    let next = 20 + json_len;
    if next + 8 <= bytes.len() {
        let bin_len = le32(bytes, next).ok_or("glb: cut")? as usize;
        if le32(bytes, next + 4) == Some(CHUNK_BIN) {
            bin = bytes.get(next + 8..next + 8 + bin_len).ok_or("glb: binary chunk past the end")?;
        }
    }
    // The people chunk, after the binary one (a reader that doesn't know it skips it).
    let (mut rig, mut face) = (None, None);
    let mut at = next;
    while let (Some(len), Some(kind)) = (le32(bytes, at), le32(bytes, at + 4)) {
        let body = bytes.get(at + 8..(at + 8).saturating_add(len as usize));
        if kind == super::skin::CHUNK {
            rig = Some(super::skin::Rig::read(body.ok_or("glb: the people chunk is cut")?)?);
        } else if kind == super::skin::FACE_CHUNK {
            face = body;
        } else if body.is_none() {
            break; // not ours: bytes after the file's end, left alone as before
        }
        at += 8 + (len as usize).next_multiple_of(4);
    }
    let doc = Doc { j: json::parse(json_bytes)?, bin };
    let mut part_vertices: Vec<(u32, u32)> = Vec::new();
    if doc.list("buffers").iter().any(|b| b.get("uri").is_some()) {
        return Err("glb: a buffer with a uri (external files are not read)".into());
    }

    // Images: decoded once each (once as colour, once as a plain mask), lazily, and only those a used material
    // names.
    let images = doc.list("images");
    let mut decoded: Vec<[Option<u32>; USES]> = vec![[None; USES]; images.len()]; // by [`Use`]
    let mut textures: Vec<Texture> = Vec::new();
    let mut texel_bytes = 0usize;
    let mut texture_of = |doc: &Doc, tex_index: usize, kind: Use, textures: &mut Vec<Texture>| -> Result<u32, String> {
        let tex = doc.list("textures").get(tex_index).ok_or(format!("glb: no texture {tex_index}"))?;
        let img = tex.get("source").and_then(Json::index).ok_or("glb: texture without source")?;
        let image = images.get(img).ok_or(format!("glb: no image {img}"))?;
        if let Some(t) = decoded[img][kind as usize] {
            return Ok(t);
        }
        if image.get("uri").is_some() {
            return Err("glb: an image with a uri (external files are not read)".into());
        }
        if let Some(mime) = image.get("mimeType").and_then(Json::str)
            && mime != "image/png"
        {
            return Err(format!("glb: image {img} is {mime} (only PNG is read)"));
        }
        if textures.len() >= limits.textures {
            return Err(format!("{BIG}more than {} textures", limits.textures));
        }
        let shared = image.get("extras").and_then(|e| e.get("rykers_tex")).and_then(Json::str);
        if let (Some(name), Some(from)) = (shared, pictures) {
            let t = from.get(name, kind, limits)?;
            texel_bytes += t.bytes();
            if texel_bytes > limits.texture_bytes {
                return Err(format!("{BIG}textures decode to more than {} MB", limits.texture_bytes >> 20));
            }
            textures.push(t);
            let t = (textures.len() - 1) as u32;
            decoded[img][kind as usize] = Some(t);
            return Ok(t);
        }
        let view = image.get("bufferView").and_then(Json::index).ok_or("glb: image without bufferView")?;
        let (png_bytes, _) = doc.view(view)?;
        let pic = png::decode(png_bytes, limits.texture_side).map_err(|e| format!("glb: image {img}: {e}"))?;
        // Its RGBA texels and their mips (a third more), counted before the mips are made.
        let level0 = pic.width as usize * pic.height as usize * 4;
        let whole = level0 + level0 / 3 + 4;
        texel_bytes += if limits.compress { whole / 4 } else { whole };
        if texel_bytes > limits.texture_bytes {
            return Err(format!("{BIG}textures decode to more than {} MB", limits.texture_bytes >> 20));
        }
        textures.push(texture(&pic, kind, limits, pictures.and_then(super::chunks::Pictures::cap)));
        let t = (textures.len() - 1) as u32;
        decoded[img][kind as usize] = Some(t);
        Ok(t)
    };

    // Nodes: from the scene's roots (or every node no other names as a child), with their parents' transforms.
    let nodes = doc.list("nodes");
    let roots: Vec<usize> = match doc.j.get("scenes").and_then(|s| s.at(doc.j.get("scene").and_then(Json::index).unwrap_or(0))) {
        Some(scene) => scene.get("nodes").map_or(&[][..], Json::arr).iter().filter_map(Json::index).collect(),
        None => {
            let children: std::collections::HashSet<usize> =
                nodes.iter().flat_map(|n| n.get("children").map_or(&[][..], Json::arr).iter().filter_map(Json::index)).collect();
            (0..nodes.len()).filter(|i| !children.contains(i)).collect()
        }
    };
    let mut placed: Vec<Placed> = Vec::new();
    // More skins of the parts first on the stack, so after the scene in the file's order.
    let mut stack: Vec<(usize, M4, usize, u16, u8)> = variant_nodes(&doc).into_iter().rev().map(|(part, variant, n)| (n, IDENTITY, 0, part, variant)).collect();
    stack.extend(roots.into_iter().rev().map(|r| (r, IDENTITY, 0, 0, 0)));
    let mut visited = 0;
    while let Some((n, parent, depth, part, variant)) = stack.pop() {
        visited += 1;
        if visited > limits.nodes_visited || depth > 256 {
            return Err(if depth > 256 { "glb: node tree too deep or cyclic".into() } else { format!("{BIG}more than {} nodes", limits.nodes_visited) });
        }
        let node = nodes.get(n).ok_or(format!("glb: no node {n}"))?;
        let m = mul(&parent, &node_matrix(node)?);
        // The nearest `part:<id>` above it (a skin's nodes are its part's, whatever they are called).
        let part = if variant == 0 { node.get("name").and_then(Json::str).and_then(parts::part_name).unwrap_or(part) } else { part };
        if let Some(mesh) = node.get("mesh").and_then(Json::index) {
            let shade = node.get("extras").and_then(|e| e.get("rykers_shade")).and_then(Json::num).filter(|s| limits.materials && s.is_finite());
            placed.push(Placed { mesh, m, part, variant, shade: shade.map_or(1.0, |s| s.clamp(0.0, 1.0) as f32) });
        }
        for c in node.get("children").map_or(&[][..], Json::arr).iter().rev() {
            stack.push((c.index().ok_or("glb: bad child")?, m, depth + 1, part, variant));
        }
    }

    let mut out = Mesh {
        vertices: vec![],
        indices: vec![],
        submeshes: vec![],
        textures: vec![],
        bbox: ([f32::MAX; 3], [f32::MIN; 3]),
        tangents: vec![],
        blend_weights: vec![],
        shade_uv: vec![],
        darkness: vec![],
        materials: vec![],
        over_parts: false,
        rig,
    };
    let (mut any_tangent, mut any_weight, mut any_shade_uv, mut any_darkness) = (false, false, false, false);
    for Placed { mesh: mesh_index, m, part, variant, shade: place_shade } in placed {
        let mesh = doc.list("meshes").get(mesh_index).ok_or(format!("glb: no mesh {mesh_index}"))?;
        let nm = normal_matrix(&m);
        let flip = det3(&m) < 0.0;
        let sky = mesh.get("name").and_then(Json::str).is_some_and(sky_name);
        for prim in mesh.get("primitives").map_or(&[][..], Json::arr) {
            if prim.get("mode").and_then(Json::index).is_some_and(|mode| mode != 4) {
                continue; // lines and points: not drawn
            }
            let attrs = prim.get("attributes").ok_or("glb: primitive without attributes")?;
            let room = limits.vertices - out.vertices.len();
            let Some(pos_acc) = attrs.get("POSITION").and_then(Json::index) else { continue };
            if doc.list("accessors").get(pos_acc).and_then(|a| a.get("count")).and_then(Json::index).is_some_and(|n| n > room) {
                return Err(format!("{BIG}more than {} vertices", limits.vertices));
            }
            let pos = doc.floats(pos_acc, 3, room)?;
            let count = pos.len() / 3;
            let normals = attrs.get("NORMAL").and_then(Json::index).map(|a| doc.floats(a, 3, room)).transpose()?;
            let uvs = attrs.get("TEXCOORD_0").and_then(Json::index).map(|a| doc.floats(a, 2, room)).transpose()?;
            if normals.as_ref().is_some_and(|n| n.len() != count * 3) || uvs.as_ref().is_some_and(|u| u.len() != count * 2) {
                return Err("glb: attribute counts differ".into());
            }
            // The part's own blend (`extras.rykers_blend`): read with materials off too. It needs texture 1 and a
            // VEC4 `COLOR_0` (a part without one is texture 1 alone, FORMAT.md 3: not glTF's default colour of 1).
            let spec = prim
                .get("material")
                .and_then(Json::index)
                .and_then(|mi| doc.list("materials").get(mi))
                .filter(|m| m.get("pbrMetallicRoughness").and_then(|p| p.get("baseColorTexture")).and_then(|t| t.get("index")).is_some())
                .and_then(blend_spec);
            // TANGENT and COLOR_0 (blend weight in .a), read only as VEC4 and only when asked for.
            let vec4 = |name: &str, wanted: bool| -> Result<Option<Vec<f32>>, String> {
                let Some(a) = attrs.get(name).and_then(Json::index).filter(|_| wanted) else { return Ok(None) };
                if doc.list("accessors").get(a).and_then(|x| x.get("type")).and_then(Json::str) != Some("VEC4") {
                    return Ok(None); // e.g. an RGB COLOR_0 from another tool: not a blend weight
                }
                let v = doc.floats(a, 4, room)?;
                if v.len() != count * 4 {
                    return Err("glb: attribute counts differ".into());
                }
                Ok(Some(v))
            };
            let tangents = vec4("TANGENT", limits.materials)?;
            let weights = vec4("COLOR_0", limits.materials || spec.is_some())?;
            let shade_uv = attrs.get("TEXCOORD_1").and_then(Json::index).filter(|_| limits.materials).map(|a| doc.floats(a, 2, room)).transpose()?;
            let shade = attrs.get("_SHADE").and_then(Json::index).filter(|_| limits.materials).map(|a| doc.floats(a, 1, room)).transpose()?;
            if shade_uv.as_ref().is_some_and(|u| u.len() != count * 2) || shade.as_ref().is_some_and(|d| d.len() != count) {
                return Err("glb: attribute counts differ".into());
            }
            any_shade_uv |= shade_uv.is_some();
            any_darkness |= shade.is_some() || place_shade < 1.0;
            any_tangent |= tangents.is_some();
            any_weight |= weights.is_some();
            let mut idx = match prim.get("indices").and_then(Json::index) {
                Some(a) => doc.indices(a, limits.indices - out.indices.len())?,
                None => (0..count as u32).collect(),
            };
            if idx.len() % 3 != 0 {
                return Err("glb: index count is not a multiple of 3".into());
            }
            if let Some(bad) = idx.iter().find(|&&i| i as usize >= count) {
                return Err(format!("glb: index {bad} >= vertex count {count}"));
            }
            if out.indices.len() + idx.len() > limits.indices {
                return Err(format!("{BIG}more than {} indices", limits.indices));
            }
            if flip {
                for t in idx.chunks_mut(3) {
                    t.swap(1, 2);
                }
            }
            let base = out.vertices.len() as u32;
            let mut bounds = parts::EMPTY;
            for v in 0..count {
                let p = [f64::from(pos[v * 3]), f64::from(pos[v * 3 + 1]), f64::from(pos[v * 3 + 2])];
                let wp: [f64; 3] = std::array::from_fn(|r| m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3]);
                let n = normals.as_ref().map_or([0.0; 3], |n| {
                    let n = [f64::from(n[v * 3]), f64::from(n[v * 3 + 1]), f64::from(n[v * 3 + 2])];
                    let t: [f64; 3] = std::array::from_fn(|r| nm[r][0] * n[0] + nm[r][1] * n[1] + nm[r][2] * n[2]);
                    let l = (t[0] * t[0] + t[1] * t[1] + t[2] * t[2]).sqrt();
                    if l > 1e-12 { t.map(|x| x / l) } else { [0.0, 1.0, 0.0] }
                });
                let gp = to_game(wp);
                if !gp.iter().all(|x| x.is_finite()) {
                    return Err("glb: a transformed position is not finite".into());
                }
                parts::grow(&mut bounds, gp);
                let uv = uvs.as_ref().map_or([0.0; 2], |u| [u[v * 2], u[v * 2 + 1]]);
                out.vertices.push(Vertex { pos: gp, normal: to_game(n), uv });
                {
                    // A tangent is a direction along the surface: the node's 3x3 (not the normal matrix), then the
                    // axis swap (a rotation). A mirroring node (det < 0) turns the handedness round.
                    let t4 = tangents.as_ref().map_or([0.0, 0.0, 0.0, 1.0], |t| {
                        let d = [f64::from(t[v * 4]), f64::from(t[v * 4 + 1]), f64::from(t[v * 4 + 2])];
                        let w: [f64; 3] = std::array::from_fn(|r| m[r][0] * d[0] + m[r][1] * d[1] + m[r][2] * d[2]);
                        let l = (w[0] * w[0] + w[1] * w[1] + w[2] * w[2]).sqrt();
                        let g = to_game(if l > 1e-12 { w.map(|x| x / l) } else { [0.0; 3] });
                        let sign = if t[v * 4 + 3] < 0.0 { -1.0 } else { 1.0 } * if flip { -1.0 } else { 1.0 };
                        [g[0], g[1], g[2], sign]
                    });
                    out.tangents.push(t4);
                    out.shade_uv.push(shade_uv.as_ref().map_or([0.0; 2], |u| [u[v * 2], u[v * 2 + 1]]));
                    out.darkness.push(1.0 - place_shade * shade.as_ref().map_or(1.0, |d| d[v].clamp(0.0, 1.0)));
                    out.blend_weights.push(weights.as_ref().map_or(0.0, |w| w[v * 4 + 3].clamp(0.0, 1.0)));
                }
            }
            if count > 0 && variant == 0 {
                parts::grow(&mut out.bbox, bounds.0);
                parts::grow(&mut out.bbox, bounds.1);
            }
            if let Some(rig) = out.rig.as_mut() {
                let (joints, weights) = doc.skin(attrs, count, rig)?;
                rig.joints.extend(joints);
                rig.weights.extend(weights);
            }
            if normals.is_none() {
                smooth_normals(&mut out.vertices[base as usize..], &idx);
            }
            let first = out.indices.len() as u32;
            out.indices.extend(idx.iter().map(|i| i + base));
            // The material.
            let mut extra = MaterialExtra::default();
            let mut sub = Submesh {
                first,
                count: idx.len() as u32,
                sky,
                part,
                variant,
                bounds,
                mid: if count > 0 { std::array::from_fn(|k| 0.5 * (bounds.0[k] + bounds.1[k])) } else { [0.0; 3] },
                ..Submesh::default()
            };
            if let Some(mi) = prim.get("material").and_then(Json::index) {
                let mat = doc.list("materials").get(mi).ok_or(format!("glb: no material {mi}"))?;
                let pbr = mat.get("pbrMetallicRoughness");
                plain_material(mat, &mut sub, |t| {
                    let cutout = limits.materials && mat.get("alphaMode").and_then(Json::str) == Some("MASK");
                    texture_of(&doc, t, if cutout { Use::Cutout } else { Use::Colour }, &mut textures)
                })?;
                if limits.materials {
                    let tex = |j: Option<&Json>| j.and_then(|t| t.get("index")).and_then(Json::index);
                    let ext = mat.get("extensions");
                    if let Some(t) = tex(mat.get("normalTexture")) {
                        extra.normal = Some(texture_of(&doc, t, Use::Normal, &mut textures)?);
                        extra.normal_scale = mat.get("normalTexture").and_then(|n| n.get("scale")).and_then(Json::num).map_or(1.0, |s| s as f32);
                    }
                    if let Some(t) = tex(pbr.and_then(|p| p.get("metallicRoughnessTexture"))) {
                        extra.rough_metal = Some(texture_of(&doc, t, Use::Rough, &mut textures)?);
                    }
                    if let Some(t) = tex(mat.get("emissiveTexture")) {
                        extra.emissive = Some(texture_of(&doc, t, Use::Colour, &mut textures)?);
                    }
                    if let Some(f) = mat.get("emissiveFactor").and_then(|f| f.floats::<3>()) {
                        extra.emissive_factor = f.map(|v| v.clamp(0.0, 1.0) as f32);
                    }
                    if let Some(t) = tex(mat.get("occlusionTexture"))
                        && mat.get("occlusionTexture").and_then(|o| o.get("texCoord")).and_then(Json::index) == Some(1)
                        && shade_uv.is_some()
                    {
                        extra.shade = Some(texture_of(&doc, t, Use::Shade, &mut textures)?);
                    }
                    let extras = mat.get("extras");
                    let look = extras.and_then(|e| e.get("rykers_look")).filter(|l| l.get("version").and_then(Json::num) == Some(1.0));
                    let pair = |k: &str| look.and_then(|l| l.get(k)).and_then(|v| v.floats::<2>()).filter(|v| v.iter().all(|x| x.is_finite() && x.abs() <= 64.0)).map_or([0.0; 2], |v| v.map(|x| x as f32));
                    extra.motion = Motion {
                        scroll: pair("scroll"),
                        scroll2: pair("scroll2"),
                        frames: look
                            .and_then(|l| l.get("frames"))
                            .and_then(|v| v.floats::<4>())
                            .filter(|f| (1.0..=64.0).contains(&f[0]) && (1.0..=64.0).contains(&f[1]) && (1.0..=f[0] * f[1]).contains(&f[2]) && (0.0..=120.0).contains(&f[3]))
                            .map_or([0.0; 4], |f| f.map(|x| x as f32)),
                    };
                    sub.layer = look
                        .and_then(|l| l.get("kind"))
                        .and_then(Json::str)
                        .and_then(Layer::of)
                        .unwrap_or(match (sub.blend, extras.and_then(|e| e.get("additive")).and_then(Json::bool)) {
                            (_, Some(true)) => Layer::Light,
                            (true, _) => Layer::Glass,
                            _ => Layer::Solid,
                        });
                    if ext.and_then(|e| e.get("KHR_materials_unlit")).is_some() && !sub.layer.over() {
                        sub.layer = Layer::Unlit;
                    }
                    if sub.layer != Layer::Solid && sub.layer != Layer::Unlit {
                        // A mask only where the file asks for one: these are laid over by their alpha.
                        sub.alpha_cutoff = 0.0;
                    }
                    extra.layer = sub.layer;
                    extra.unlit = ext.and_then(|e| e.get("KHR_materials_unlit")).is_some();
                    if let Some(d) = ext.and_then(|e| e.get("RYKERS_detail"))
                        && let Some(t) = tex(d.get("texture"))
                    {
                        let num = |k: &str, def: f64| d.get(k).and_then(Json::num).unwrap_or(def) as f32;
                        extra.detail = Some((texture_of(&doc, t, Use::Data, &mut textures)?, num("scale", 4.0), num("blendFactor", 1.0)));
                    }
                    if let Some(b) = ext.and_then(|e| e.get("RYKERS_blend")) {
                        let mut layers = BlendLayers { base: [None; 2], base_factor: [[1.0; 4]; 2], normal: [None; 2], rough_metal: [None; 2], rough: [DEFAULT_ROUGH; 2], modulate: None, uv: [None; 2] };
                        for (k, key) in ["layer1", "layer2"].into_iter().enumerate() {
                            let li = b.get(key).and_then(Json::index).ok_or("glb: RYKERS_blend without its layers")?;
                            let lm = doc.list("materials").get(li).ok_or(format!("glb: no material {li}"))?;
                            let lp = lm.get("pbrMetallicRoughness");
                            if let Some(t) = tex(lp.and_then(|p| p.get("baseColorTexture"))) {
                                layers.base[k] = Some(texture_of(&doc, t, Use::Colour, &mut textures)?);
                            }
                            if let Some(f) = lp.and_then(|p| p.get("baseColorFactor")).and_then(|f| f.floats::<4>()) {
                                layers.base_factor[k] = f.map(|v| v.clamp(0.0, 1.0) as f32);
                            }
                            if let Some(t) = tex(lm.get("normalTexture")) {
                                layers.normal[k] = Some(texture_of(&doc, t, Use::Normal, &mut textures)?);
                            }
                            if let Some(t) = tex(lp.and_then(|p| p.get("metallicRoughnessTexture"))) {
                                layers.rough_metal[k] = Some(texture_of(&doc, t, Use::Rough, &mut textures)?);
                            }
                            if let Some(r) = lp.and_then(|p| p.get("roughnessFactor")).and_then(Json::num) {
                                layers.rough[k] = r.clamp(0.0, 1.0) as f32;
                            }
                        }
                        extra.blend = Some(layers);
                    }
                }
                if let Some(spec) = spec.filter(|_| weights.is_some() && extra.blend.is_none()) {
                    let texture2 = texture_of(&doc, spec.texture, Use::Colour, &mut textures)?;
                    let modulate = spec.modulate.map(|m| texture_of(&doc, m, Use::Pair, &mut textures)).transpose()?;
                    // Both layers share the part's factor, roughness and maps: the file names only a second texture.
                    extra.blend = Some(BlendLayers {
                        base: [sub.texture, Some(texture2)],
                        base_factor: [sub.base; 2],
                        normal: [extra.normal; 2],
                        rough_metal: [extra.rough_metal; 2],
                        rough: [sub.rough; 2],
                        modulate,
                        uv: [spec.uv1, spec.uv2],
                    });
                }
            }
            if sub.count > 0 {
                out.submeshes.push(sub);
                out.materials.push(extra);
                part_vertices.push((base, count as u32));
            }
        }
    }
    if out.vertices.is_empty() || out.indices.is_empty() {
        return Err("glb: no triangles".into());
    }
    if let Some(rig) = out.rig.as_mut() {
        if rig.prims.len() != out.submeshes.len() {
            return Err(format!("glb: {} parts, the people chunk has {}", out.submeshes.len(), rig.prims.len()));
        }
        for family in &rig.materials {
            let mut subs = out.submeshes.clone();
            for (sub, &mi) in subs.iter_mut().zip(family) {
                let mat = doc.list("materials").get(usize::from(mi)).ok_or(format!("glb: no material {mi}"))?;
                *sub = Submesh { texture: None, base: [1.0; 4], rough: DEFAULT_ROUGH, metal: 0.0, layer: Layer::Solid, ..sub.clone() };
                plain_material(mat, sub, |t| texture_of(&doc, t, Use::Colour, &mut textures))?;
            }
            rig.families.push(subs);
        }
    }
    if let (Some(rig), Some(chunk)) = (out.rig.as_mut(), face) {
        // A face that can't be read is a face that doesn't move, no reason to leave the person out.
        match super::skin::Face::read(chunk, &part_vertices) {
            Ok(f) => rig.face = Some(f),
            Err(e) => say!("{e}; it doesn't move"),
        }
    }
    out.textures = textures;
    if !any_tangent {
        out.tangents.clear();
    }
    if !any_weight {
        out.blend_weights.clear();
    }
    if !any_shade_uv {
        out.shade_uv.clear();
    }
    if !any_darkness {
        out.darkness.clear();
    }
    out.over_parts = out.submeshes.iter().zip(&out.materials).any(|(s, m)| s.layer.over() || s.layer == Layer::Unlit || m.emissive_factor.iter().any(|&f| f > 0.0));
    // Nothing beyond the base colour anywhere: no records, no tables, as before.
    if !limits.materials && out.materials.iter().all(|x| *x == MaterialExtra::default()) {
        out.materials.clear();
    }
    Ok(out)
}

/// A material's colour, texture, roughness, metalness and alpha into `sub` (`texture(i)`: glTF texture `i`, decoded).
fn plain_material(mat: &Json, sub: &mut Submesh, mut texture: impl FnMut(usize) -> Result<u32, String>) -> Result<(), String> {
    let pbr = mat.get("pbrMetallicRoughness");
    if let Some(f) = pbr.and_then(|p| p.get("baseColorFactor")).and_then(|f| f.floats::<4>()) {
        sub.base = f.map(|v| v.clamp(0.0, 1.0) as f32);
    }
    if let Some(r) = pbr.and_then(|p| p.get("roughnessFactor")).and_then(Json::num) {
        sub.rough = r.clamp(0.0, 1.0) as f32;
    }
    if let Some(m) = pbr.and_then(|p| p.get("metallicFactor")).and_then(Json::num) {
        sub.metal = m.clamp(0.0, 1.0) as f32;
    }
    if let Some(t) = pbr.and_then(|p| p.get("baseColorTexture")).and_then(|t| t.get("index")).and_then(Json::index) {
        sub.texture = Some(texture(t)?);
    }
    sub.alpha_cutoff = match mat.get("alphaMode").and_then(Json::str) {
        Some("MASK") => mat.get("alphaCutoff").and_then(Json::num).map_or(0.5, |c| c.clamp(0.0, 1.0) as f32),
        Some("BLEND") => 0.5,
        _ => 0.0,
    };
    sub.blend = mat.get("alphaMode").and_then(Json::str) == Some("BLEND");
    sub.two_sided = mat.get("doubleSided").and_then(Json::bool).unwrap_or(false);
    Ok(())
}

/// Normals for a primitive that has none: each vertex the normalised sum of its triangles' (area-weighted).
fn smooth_normals(vs: &mut [Vertex], idx: &[u32]) {
    let mut acc = vec![[0.0f32; 3]; vs.len()];
    for t in idx.chunks(3) {
        let (a, b, c) = (vs[t[0] as usize].pos, vs[t[1] as usize].pos, vs[t[2] as usize].pos);
        let (u, v) = ([b[0] - a[0], b[1] - a[1], b[2] - a[2]], [c[0] - a[0], c[1] - a[1], c[2] - a[2]]);
        let n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]];
        for &i in t {
            for k in 0..3 {
                acc[i as usize][k] += n[k];
            }
        }
    }
    for (v, n) in vs.iter_mut().zip(acc) {
        let l = (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]).sqrt();
        v.normal = if l > 1e-12 { n.map(|x| x / l) } else { [0.0, 0.0, 1.0] };
    }
}


#[cfg(test)]
mod tests {
    use super::*;

    fn limits() -> Limits {
        Limits { materials: true, compress: true, ..Limits::default() }
    }

    /// A file of one triangle a material, `n` materials with a picture of their own each; `rough`: the same picture as
    /// the roughness too.
    fn many(n: usize, side: u32, rough: bool) -> Vec<u8> {
        let mut bin: Vec<u8> = [0.0f32, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0].iter().flat_map(|v| v.to_le_bytes()).collect();
        let (mut views, mut images, mut textures, mut materials, mut prims) = (vec!["{\"buffer\":0,\"byteLength\":36}".to_string()], vec![], vec![], vec![], vec![]);
        for i in 0..n {
            let texel = [(i & 255) as u8, (i >> 8) as u8, 7, 255];
            let png = png::encode(side, side, &texel.repeat((side * side) as usize), 0);
            views.push(format!("{{\"buffer\":0,\"byteOffset\":{},\"byteLength\":{}}}", bin.len(), png.len()));
            bin.extend(png);
            bin.resize(bin.len().next_multiple_of(4), 0);
            images.push(format!("{{\"bufferView\":{},\"mimeType\":\"image/png\"}}", i + 1));
            textures.push(format!("{{\"source\":{i}}}"));
            let r = if rough { format!(",\"metallicRoughnessTexture\":{{\"index\":{i}}}") } else { String::new() };
            materials.push(format!("{{\"pbrMetallicRoughness\":{{\"baseColorTexture\":{{\"index\":{i}}}{r}}}}}"));
            prims.push(format!("{{\"attributes\":{{\"POSITION\":0}},\"material\":{i}}}"));
        }
        let mut j = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[0]}}],\"nodes\":[{{\"mesh\":0}}],\"meshes\":[{{\"primitives\":[{}]}}],\"materials\":[{}],\"textures\":[{}],\"images\":[{}],\"accessors\":[{{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}}],\"bufferViews\":[{}],\"buffers\":[{{\"byteLength\":{}}}]}}",
            prims.join(","), materials.join(","), textures.join(","), images.join(","), views.join(","), bin.len()
        )
        .into_bytes();
        j.resize(j.len().next_multiple_of(4), b' ');
        let mut out = Vec::new();
        for v in [GLB_MAGIC, 2, (28 + j.len() + bin.len()) as u32, j.len() as u32, CHUNK_JSON] {
            out.extend(v.to_le_bytes());
        }
        out.extend(j);
        out.extend((bin.len() as u32).to_le_bytes());
        out.extend(CHUNK_BIN.to_le_bytes());
        out.extend(bin);
        out
    }

    #[test]
    fn a_map_with_more_than_1024_pictures_loads() {
        assert_eq!(read(&many(1038, 4, false), &limits()).unwrap().textures.len(), 1038);
        assert_eq!(read(&many(4096, 4, false), &limits()).unwrap().textures.len(), 4096);
    }

    #[test]
    fn a_picture_counts_once_for_each_use() {
        assert_eq!(read(&many(2048, 4, true), &limits()).unwrap().textures.len(), 4096);
        let why = read(&many(2049, 4, true), &limits()).unwrap_err();
        assert!(too_big(&why) && why.contains("more than 4096 textures"), "{why}");
        // Without materials only the colour is read.
        assert_eq!(read(&many(2049, 4, true), &Limits { materials: false, ..limits() }).unwrap().textures.len(), 2049);
    }

    #[test]
    fn too_big_and_broken_are_told_apart() {
        let few = many(3, 4, false);
        for l in [Limits { file_bytes: 100, ..limits() }, Limits { vertices: 8, ..limits() }, Limits { indices: 8, ..limits() }, Limits { textures: 2, ..limits() }, Limits { texture_bytes: 60, ..limits() }, Limits { nodes_visited: 0, ..limits() }] {
            let why = read(&few, &l).unwrap_err();
            assert!(too_big(&why), "{why}");
        }
        assert!(!too_big(&read(&few[..few.len() / 2], &limits()).unwrap_err()));
        assert!(!too_big(&read(b"nothing of the kind", &limits()).unwrap_err()));
    }

    #[test]
    fn the_bytes_still_protect_the_card() {
        // Refused while the pictures are read, before the card hears of it.
        let l = Limits { texture_bytes: 4 << 20, ..limits() };
        assert!(too_big(&read(&many(64, 512, false), &l).unwrap_err()));
        // The steps the card's memory is given out in count from the 1025th picture on: what fitted before still does.
        let plain = |m: &Mesh| (m.vertices.len() * size_of::<Vertex>() + m.indices.len() * 4 + m.submeshes.len() * MATERIAL_RECORD + m.textures.iter().map(Texture::bytes).sum::<usize>()) as u64;
        let (a, b) = (read(&many(1024, 4, false), &limits()).unwrap(), read(&many(1026, 4, false), &limits()).unwrap());
        assert_eq!(a.gpu_bytes(), plain(&a));
        assert_eq!(b.gpu_bytes(), plain(&b) + 2 * (STEP - b.textures[0].bytes() as u64));
    }

    /// `RYKERS_TEST_GLB=<file>[;<file>...] cargo test real_files -- --ignored --nocapture`: reads finished maps as the game does.
    #[test]
    #[ignore = "needs files"]
    fn real_files() {
        for p in std::env::var("RYKERS_TEST_GLB").expect("RYKERS_TEST_GLB").split(';') {
            let started = std::time::Instant::now();
            match read(&std::fs::read(p).unwrap(), &limits()) {
                Ok(m) => println!("COUNT {} textures={} vertices={} indices={} parts={} gpu={} picture_bytes={} s={:.1}", p, m.textures.len(), m.vertices.len(), m.indices.len(), m.submeshes.len(), m.gpu_bytes(), m.textures.iter().map(Texture::bytes).sum::<usize>(), started.elapsed().as_secs_f32()),
                Err(e) => println!("REFUSED {p} too_big={} {e}", too_big(&e)),
            }
        }
    }
}
