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
        MaterialExtra { normal: None, normal_scale: 1.0, rough_metal: None, emissive: None, emissive_factor: [0.0; 3], blend: None, detail: None, shade: None, motion: Motion::default(), layer: Layer::Solid }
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

    /// Bytes on the CPU: the `Arc` allocation of the mip table and each level's real reserved capacity.
    pub(crate) fn cpu_bytes(&self) -> u64 {
        let table = size_of::<Vec<Vec<u8>>>() + 2 * size_of::<usize>()
            + self.mips.capacity() * size_of::<Vec<u8>>();
        let levels: usize = self.mips.iter().map(Vec::capacity).sum();
        (table + levels) as u64
    }

    /// Bytes on the card for this texture at `index` in its mesh's list (the driver rounds some allocations to
    /// [`STEP`]; the first [`UNCOUNTED`] pictures keep the old count).
    pub(crate) fn gpu_bytes_at(&self, index: usize) -> u64 {
        let bytes = self.bytes() as u64;
        bytes + if index >= UNCOUNTED { bytes.next_multiple_of(STEP) - bytes } else { 0 }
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
    /// A part is see-through or glows (`crate::meshdraw::pass::over_kind`).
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
            + self.textures.iter().enumerate().map(|(i, t)| t.gpu_bytes_at(i)).sum::<u64>()
    }

    /// CPU bytes of the mesh itself (its arrays, the `Arc<Mesh>` header and every byte of its rig), without mip data.
    pub(crate) fn buffers_cpu_bytes(&self) -> u64 {
        let own = size_of::<Self>() + 2 * size_of::<usize>();
        let arrays = self.vertices.capacity() * size_of::<Vertex>()
            + self.indices.capacity() * size_of::<u32>()
            + self.submeshes.capacity() * size_of::<Submesh>()
            + self.materials.capacity() * size_of::<MaterialExtra>()
            + self.tangents.capacity() * size_of::<[f32; 4]>()
            + self.blend_weights.capacity() * size_of::<f32>()
            + self.shade_uv.capacity() * size_of::<[f32; 2]>()
            + self.darkness.capacity() * size_of::<f32>();
        (own + arrays) as u64 + self.rig.as_ref().map_or(0, super::skin::Rig::bytes)
    }

    /// CPU-resident bytes of this mesh: all its arrays, the rig and the mip buffers its textures point at.
    /// Shared pictures (`Texture::share`) are charged once by [`super::chunks::bytes`]; an `Arc<Mesh>` clone
    /// (the GPU side of a rigged person) is the same allocation, not a second copy.
    pub(crate) fn cpu_bytes(&self) -> u64 {
        let slots = self.textures.capacity() * size_of::<Texture>();
        self.buffers_cpu_bytes() + slots as u64 + self.textures.iter().map(Texture::cpu_bytes).sum::<u64>()
    }

    /// What the budget of the maps counts: every live CPU copy ([`Mesh::cpu_bytes`]) plus the card's copies
    /// ([`Mesh::gpu_bytes`]). Shared mip Arc and shared pictures are subtracted once in [`super::chunks::bytes`].
    pub(crate) fn memory_bytes(&self) -> u64 {
        self.cpu_bytes().saturating_add(self.gpu_bytes())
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
/// How a refusal for the shared memory budget starts (the loader tells the mod "no room").
pub(crate) const OVER_BUDGET: &str = "glb: budget: ";

/// A reason of this reader that is about the file's size: making the same file again doesn't help.
pub(crate) fn too_big(why: &str) -> bool {
    why.starts_with(BIG)
}

/// A refusal because decoding/the file would exceed the shared memory budget.
pub(crate) fn over_budget(why: &str) -> bool {
    why.starts_with(OVER_BUDGET)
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
    /// The most the JSON chunk's tree may take in memory (a small file can hold millions of tiny values).
    pub(crate) json_bytes: usize,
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
            json_bytes: 64 << 20,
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
/// Stops at `max` entries (the remaining node budget) before the list can grow past the limit; `reserve` checks each
/// growth against the load budget before it allocates.
fn variant_nodes(
    doc: &Doc,
    max: usize,
    limit: usize,
    out: &mut Vec<(u16, u8, usize)>,
    mut reserve: impl FnMut(&mut Vec<(u16, u8, usize)>, usize) -> Result<(), String>,
) -> Result<(), String> {
    let Some(p) = doc.j.get("extras").and_then(|e| e.get("rykers_parts")) else { return Ok(()) };
    if p.get("version").and_then(Json::num) != Some(1.0) {
        return Ok(());
    }
    let Some(Json::Obj(of_part)) = p.get("variants") else { return Ok(()) };
    for (part, skins) in of_part {
        let (Some(part), Json::Obj(skins)) = (parts::part_number(part), skins) else { continue };
        for (skin, node) in skins {
            if let (Ok(skin @ 1..), Some(node)) = (skin.parse::<u8>(), node.index()) {
                if out.len() >= max {
                    return Err(format!("{BIG}more than {limit} nodes"));
                }
                reserve(out, 1)?;
                out.push((part, skin, node));
            }
        }
    }
    Ok(())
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
    read_within(bytes, limits, pictures, None)
}

/// [`read_with`] while checking that the loading peak (file, JSON tree, decoded pictures, mesh and rig) stays
/// within `budget` bytes left for this load. Refusals use [`OVER_BUDGET`].
pub(crate) fn read_with_budget(bytes: &[u8], limits: &Limits, pictures: Option<&super::chunks::Pictures>, budget: u64) -> Result<Mesh, String> {
    read_within(bytes, limits, pictures, Some(budget))
}

/// Loading peak measured against the budget left for this load; with `budget = None` it only measures.
struct Load {
    limit: u64,
    peak: std::cell::Cell<u64>,
}

impl Load {
    fn new(budget: Option<u64>) -> Load {
        Load { limit: budget.unwrap_or(u64::MAX), peak: std::cell::Cell::new(0) }
    }

    fn room(&self, used: u64) -> Option<u64> {
        (self.limit != u64::MAX).then(|| self.limit.saturating_sub(used))
    }

    fn check(&self, need: u64) -> Result<(), String> {
        let peak = self.peak.get().max(need);
        self.peak.set(peak);
        if need > self.limit {
            Err(format!("{OVER_BUDGET}loading peak {:.1} MB over the {:.1} MB limit", peak as f64 / 1048576.0, self.limit as f64 / 1048576.0))
        } else {
            Ok(())
        }
    }

    /// `base` is the file bytes plus JSON tree (and any other retained bytes); `out`, mip data and temp are the new
    /// mesh being built.
    fn check_parts(&self, base: u64, out: u64, texture_slots: u64, texture_mips: u64, extra: u64) -> Result<(), String> {
        self.check(base.saturating_add(out).saturating_add(texture_slots).saturating_add(texture_mips).saturating_add(extra))
    }
}

/// Peak bytes of a `Vec` growth: the new buffer is allocated while the old one is still live, and the old capacity
/// is already in the live mesh charge.
fn grow_peak<T>(v: &Vec<T>, add: usize) -> u64 {
    let need = v.len().saturating_add(add);
    if need > v.capacity() {
        (need.saturating_mul(size_of::<T>())) as u64
    } else {
        0
    }
}

fn reserve_exact_vec<T>(v: &mut Vec<T>, add: usize) {
    if v.len().saturating_add(add) > v.capacity() {
        v.reserve_exact(add);
    }
}

/// Reserves room in a temporary traversal Vec under the load budget before it grows: the check covers the old buffer
/// and the new allocation being live together (`old + new`), then records the actual capacity in `extra`.
fn temp_reserve<T>(v: &mut Vec<T>, add: usize, extra: &std::cell::Cell<u64>, live: &impl Fn(u64) -> u64, load: &Load) -> Result<(), String> {
    let need = v.len().saturating_add(add);
    if need <= v.capacity() {
        return Ok(());
    }
    let elem = size_of::<T>();
    let old = (v.capacity().saturating_mul(elem)) as u64;
    let new = (need.saturating_mul(elem)) as u64;
    load.check(live(extra.get()).saturating_add(new))?;
    v.reserve_exact(add);
    let now = (v.capacity().saturating_mul(elem)) as u64;
    extra.set(extra.get().saturating_add(now.saturating_sub(old)));
    load.check(live(extra.get()).saturating_add(old))
}

fn read_within(bytes: &[u8], limits: &Limits, pictures: Option<&super::chunks::Pictures>, budget: Option<u64>) -> Result<Mesh, String> {
    let file_len = bytes.len() as u64;
    if bytes.len() > limits.file_bytes {
        return Err(format!("{BIG}{} bytes (limit {})", bytes.len(), limits.file_bytes));
    }
    let load = Load::new(budget);
    if file_len > load.limit {
        return Err(format!("{OVER_BUDGET}file is {:.1} MB, budget left {:.1} MB", file_len as f64 / 1048576.0, load.limit as f64 / 1048576.0));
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
            let body = body.ok_or("glb: the people chunk is cut")?;
            let room = load.room(file_len.saturating_add(rig.as_ref().map_or(0, super::skin::Rig::bytes)));
            rig = Some(super::skin::Rig::read_within(body, room)?);
            let used = file_len.saturating_add(rig.as_ref().map_or(0, super::skin::Rig::bytes));
            load.check(used)?;
        } else if kind == super::skin::FACE_CHUNK {
            face = body;
        } else if body.is_none() {
            break; // not ours: bytes after the file's end, left alone as before
        }
        at += 8 + (len as usize).next_multiple_of(4);
    }
    let rig_live = rig.as_ref().map_or(0, super::skin::Rig::bytes);
    let json_allow = load.limit.saturating_sub(file_len.saturating_add(rig_live));
    let json_budget = usize::try_from((limits.json_bytes as u64).min(json_allow)).unwrap_or(usize::MAX);
    let (json_tree, json_used, json_peak) = json::parse_counting(json_bytes, json_budget).map_err(|e| match e.strip_prefix("JSON: too big: ") {
        Some(_) if (limits.json_bytes as u64) > json_allow => format!("{OVER_BUDGET}JSON tree exceeds the memory budget left"),
        Some(rest) => format!("{BIG}{rest}"),
        None => e,
    })?;
    load.check(file_len.saturating_add(rig_live).saturating_add(json_peak as u64))?;
    let base = file_len.saturating_add(json_used as u64);
    load.check(base.saturating_add(rig_live))?;
    let doc = Doc { j: json_tree, bin };
    let mut part_vertices: Vec<(u32, u32)> = Vec::new();
    if doc.list("buffers").iter().any(|b| b.get("uri").is_some()) {
        return Err("glb: a buffer with a uri (external files are not read)".into());
    }

    // Images: decoded once each (once as colour, once as a plain mask), lazily, and only those a used material
    // names.
    let images = doc.list("images");
    if images.len() > limits.textures {
        return Err(format!("{BIG}more than {} images", limits.textures));
    }
    let decoded_bytes = (images.len() * size_of::<[Option<u32>; USES]>()) as u64;
    load.check_parts(base, 0, 0, 0, rig_live.saturating_add(decoded_bytes))?;
    let mut decoded: Vec<[Option<u32>; USES]> = vec![[None; USES]; images.len()]; // by [`Use`]
    let extra_live = std::cell::Cell::new(decoded_bytes.saturating_add(rig_live));
    let mut textures: Vec<Texture> = Vec::new();
    let mut texel_bytes = 0usize;
    // Bookkeeping for the loading peak while the mesh is being built (shared with the texture closure below).
    let textures_cpu = std::cell::Cell::new(0u64);
    let textures_slots = std::cell::Cell::new(0u64);
    let out_cpu = std::cell::Cell::new(0u64);
    let live = |extra: u64| {
        base.saturating_add(out_cpu.get())
            .saturating_add(textures_slots.get())
            .saturating_add(textures_cpu.get())
            .saturating_add(extra)
    };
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
            let room = load.room(live(extra_live.get()));
            let (t, fresh) = from.get(name, kind, limits, room)?;
            texel_bytes = texel_bytes.saturating_add(t.bytes());
            if texel_bytes > limits.texture_bytes {
                drop(t);
                super::chunks::sweep();
                return Err(format!("{BIG}textures decode to more than {} MB", limits.texture_bytes >> 20));
            }
            if fresh {
                textures_cpu.set(textures_cpu.get().saturating_add(t.cpu_bytes()));
            }
            if textures.len() == textures.capacity() {
                let old = textures_slots.get();
                let new = ((textures.len() + 1) * size_of::<Texture>()) as u64;
                load.check(live(extra_live.get()).saturating_add(new))?;
                textures.reserve_exact(1);
                textures_slots.set((textures.capacity() * size_of::<Texture>()) as u64);
                load.check(live(extra_live.get()).saturating_add(old))?;
            }
            textures.push(t);
            load.check(live(extra_live.get()))?;
            let t = (textures.len() - 1) as u32;
            decoded[img][kind as usize] = Some(t);
            return Ok(t);
        }
        let view = image.get("bufferView").and_then(Json::index).ok_or("glb: image without bufferView")?;
        let (png_bytes, _) = doc.view(view)?;
        if budget.is_some() {
            let need = png::peak_bytes(png_bytes, limits.texture_side);
            let live = live(extra_live.get());
            if let Some(room) = load.room(live)
                && need > room
            {
                return Err(format!("{OVER_BUDGET}image {img} needs {:.1} MB to decode, {:.1} MB left", need as f64 / 1048576.0, room as f64 / 1048576.0));
            }
            load.check(live.saturating_add(need))?;
        }
        let pic = png::decode(png_bytes, limits.texture_side).map_err(|e| format!("glb: image {img}: {e}"))?;
        // Counted by what the texture actually takes after packing, as the shared pictures are.
        let t = texture(&pic, kind, limits, pictures.and_then(super::chunks::Pictures::cap));
        texel_bytes = texel_bytes.saturating_add(t.bytes());
        if texel_bytes > limits.texture_bytes {
            return Err(format!("{BIG}textures decode to more than {} MB", limits.texture_bytes >> 20));
        }
        textures_cpu.set(textures_cpu.get().saturating_add(t.cpu_bytes()));
        if textures.len() == textures.capacity() {
            let old = textures_slots.get();
            let new = ((textures.len() + 1) * size_of::<Texture>()) as u64;
            load.check(live(extra_live.get()).saturating_add(new))?;
            textures.reserve_exact(1);
            textures_slots.set((textures.capacity() * size_of::<Texture>()) as u64);
            load.check(live(extra_live.get()).saturating_add(old))?;
        }
        textures.push(t);
        load.check(live(extra_live.get()))?;
        let t = (textures.len() - 1) as u32;
        decoded[img][kind as usize] = Some(t);
        Ok(t)
    };

    // Nodes: from the scene's roots (or every node no other names as a child), with their parents' transforms.
    // Every temporary list checks the load budget (including the old+new buffer during growth) before allocating.
    let node_error = || format!("{BIG}more than {} nodes", limits.nodes_visited);
    let nodes = doc.list("nodes");
    let mut roots: Vec<usize> = Vec::new();
    match doc.j.get("scenes").and_then(|s| s.at(doc.j.get("scene").and_then(Json::index).unwrap_or(0))) {
        Some(scene) => {
            for r in scene.get("nodes").map_or(&[][..], Json::arr).iter().filter_map(Json::index) {
                if roots.len() >= limits.nodes_visited {
                    return Err(node_error());
                }
                temp_reserve(&mut roots, 1, &extra_live, &live, &load)?;
                roots.push(r);
            }
        }
        None => {
            let mark_bytes = nodes.len() as u64;
            load.check(live(extra_live.get()).saturating_add(mark_bytes))?;
            let mut has_parent = vec![0u8; nodes.len()];
            let mark_used = (has_parent.capacity() * size_of::<u8>()) as u64;
            extra_live.set(extra_live.get().saturating_add(mark_used));
            for n in nodes {
                for c in n.get("children").map_or(&[][..], Json::arr).iter().filter_map(Json::index) {
                    if c < nodes.len() {
                        has_parent[c] = 1;
                    }
                }
            }
            for i in 0..nodes.len() {
                if has_parent[i] == 0 {
                    if roots.len() >= limits.nodes_visited {
                        return Err(node_error());
                    }
                    temp_reserve(&mut roots, 1, &extra_live, &live, &load)?;
                    roots.push(i);
                }
            }
            drop(has_parent);
            extra_live.set(extra_live.get().saturating_sub(mark_used));
        }
    }
    let mut placed: Vec<Placed> = Vec::new();
    // More skins of the parts first on the stack, so after the scene in the file's order.
    let mut extra_nodes: Vec<(u16, u8, usize)> = Vec::new();
    variant_nodes(&doc, limits.nodes_visited.saturating_sub(roots.len()), limits.nodes_visited, &mut extra_nodes, |v, add| {
        temp_reserve(v, add, &extra_live, &live, &load)
    })?;
    if extra_nodes.len().saturating_add(roots.len()) > limits.nodes_visited {
        return Err(node_error());
    }
    let extra_bytes = (extra_nodes.capacity() * size_of::<(u16, u8, usize)>()) as u64;
    let roots_bytes = (roots.capacity() * size_of::<usize>()) as u64;
    let mut stack: Vec<(usize, M4, usize, u16, u8)> = Vec::new();
    temp_reserve(&mut stack, extra_nodes.len().saturating_add(roots.len()), &extra_live, &live, &load)?;
    for &(part, variant, n) in extra_nodes.iter().rev() {
        stack.push((n, IDENTITY, 0, part, variant));
    }
    for &r in roots.iter().rev() {
        stack.push((r, IDENTITY, 0, 0, 0));
    }
    extra_live.set(extra_live.get().saturating_sub(extra_bytes).saturating_sub(roots_bytes));
    drop(extra_nodes);
    drop(roots);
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
            temp_reserve(&mut placed, 1, &extra_live, &live, &load)?;
            placed.push(Placed { mesh, m, part, variant, shade: shade.map_or(1.0, |s| s.clamp(0.0, 1.0) as f32) });
        }
        // The budget is checked before the children go on the stack: a wide or cyclic node must not make it grow.
        let children = node.get("children").map_or(&[][..], Json::arr);
        if !children.is_empty() {
            if depth >= 256 {
                return Err("glb: node tree too deep or cyclic".into());
            }
            if visited.saturating_add(stack.len()).saturating_add(children.len()) > limits.nodes_visited {
                return Err(format!("{BIG}more than {} nodes", limits.nodes_visited));
            }
            temp_reserve(&mut stack, children.len(), &extra_live, &live, &load)?;
            for c in children.iter().rev() {
                stack.push((c.index().ok_or("glb: bad child")?, m, depth + 1, part, variant));
            }
        }
    }
    let stack_bytes = (stack.capacity() * size_of::<(usize, M4, usize, u16, u8)>()) as u64;
    drop(stack);
    extra_live.set(extra_live.get().saturating_sub(stack_bytes));
    let placed_bytes = (placed.capacity() * size_of::<Placed>()) as u64;
    load.check(live(extra_live.get()))?;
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
    // The rig is now part of `out` (charged by `out.buffers_cpu_bytes`); the temporary list stays live until the loop ends.
    extra_live.set(extra_live.get().saturating_sub(rig_live));
    out_cpu.set(out.buffers_cpu_bytes());
    load.check_parts(base, out_cpu.get(), 0, 0, extra_live.get())?;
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
            let pos_count = doc.list("accessors").get(pos_acc).and_then(|a| a.get("count")).and_then(Json::index);
            if pos_count.is_some_and(|n| n > room) {
                return Err(format!("{BIG}more than {} vertices", limits.vertices));
            }
            // Refuse before reading the primitive's temporary streams or growing any existing array if the whole
            // primitive (inputs, output growth with old+new buffers, smooth normals, rig skin copies) cannot fit.
            if let Some(count) = pos_count {
                let acc_count = |name: &str| {
                    attrs
                        .get(name)
                        .and_then(Json::index)
                        .and_then(|a| doc.list("accessors").get(a))
                        .and_then(|x| x.get("count"))
                        .and_then(Json::index)
                        .filter(|&n| n <= room)
                };
                let room_idx = limits.indices.saturating_sub(out.indices.len());
                let idx_est = match prim.get("indices").and_then(Json::index) {
                    Some(a) => doc.list("accessors").get(a).and_then(|x| x.get("count")).and_then(Json::index).filter(|&n| n <= room_idx),
                    None => Some(count),
                };
                let idx_out = idx_est.unwrap_or(0);
                let mut growth = grow_peak(&out.vertices, count)
                    .saturating_add(grow_peak(&out.tangents, count))
                    .saturating_add(grow_peak(&out.shade_uv, count))
                    .saturating_add(grow_peak(&out.darkness, count))
                    .saturating_add(grow_peak(&out.blend_weights, count))
                    .saturating_add(grow_peak(&out.indices, idx_out));
                if idx_out > 0 {
                    growth = growth
                        .saturating_add(grow_peak(&out.submeshes, 1))
                        .saturating_add(grow_peak(&out.materials, 1))
                        .saturating_add(grow_peak(&part_vertices, 1));
                }
                if let Some(rig) = out.rig.as_ref() {
                    growth = growth
                        .saturating_add(grow_peak(&rig.joints, count))
                        .saturating_add(grow_peak(&rig.weights, count));
                }
                let attr_bytes = |name: &str, comps: usize, wanted: bool| -> u64 {
                    if wanted {
                        acc_count(name).map_or(0, |n| (n as u64).saturating_mul((comps * 4) as u64))
                    } else {
                        0
                    }
                };
                let has_normal = attrs.get("NORMAL").and_then(Json::index).is_some();
                let weights_wanted = limits.materials || prim.get("material").and_then(Json::index).is_some();
                let mut temp = (count as u64).saturating_mul(12)
                    .saturating_add(attr_bytes("NORMAL", 3, true))
                    .saturating_add(attr_bytes("TEXCOORD_0", 2, true))
                    .saturating_add(attr_bytes("TANGENT", 4, limits.materials))
                    .saturating_add(attr_bytes("COLOR_0", 4, weights_wanted))
                    .saturating_add(attr_bytes("TEXCOORD_1", 2, limits.materials))
                    .saturating_add(attr_bytes("_SHADE", 1, limits.materials))
                    .saturating_add((idx_out as u64).saturating_mul(4));
                if !has_normal {
                    temp = temp.saturating_add((count as u64).saturating_mul(12));
                }
                if out.rig.is_some() {
                    temp = temp.saturating_add((count as u64).saturating_mul(20));
                }
                load.check(live(extra_live.get()).saturating_add(growth).saturating_add(temp))?;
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
            // Grow existing output arrays with exact capacities; their old+new peak was checked before the inputs.
            if count > 0 {
                reserve_exact_vec(&mut out.vertices, count);
                reserve_exact_vec(&mut out.tangents, count);
                reserve_exact_vec(&mut out.shade_uv, count);
                reserve_exact_vec(&mut out.darkness, count);
                reserve_exact_vec(&mut out.blend_weights, count);
                if let Some(rig) = out.rig.as_mut() {
                    reserve_exact_vec(&mut rig.joints, count);
                    reserve_exact_vec(&mut rig.weights, count);
                }
            }
            reserve_exact_vec(&mut out.indices, idx.len());
            if !idx.is_empty() {
                reserve_exact_vec(&mut out.submeshes, 1);
                reserve_exact_vec(&mut out.materials, 1);
                let old_pv = (part_vertices.capacity() * size_of::<(u32, u32)>()) as u64;
                reserve_exact_vec(&mut part_vertices, 1);
                let new_pv = (part_vertices.capacity() * size_of::<(u32, u32)>()) as u64;
                extra_live.set(extra_live.get().saturating_add(new_pv.saturating_sub(old_pv)));
            }
            let vbase = out.vertices.len() as u32;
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
                smooth_normals(&mut out.vertices[vbase as usize..], &idx);
            }
            let first = out.indices.len() as u32;
            out.indices.extend(idx.iter().map(|i| i + vbase));
            out_cpu.set(out.buffers_cpu_bytes());
            load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get())?;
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
                    if sub.layer != Layer::Solid {
                        // A mask only where the file asks for one: these are laid over by their alpha.
                        sub.alpha_cutoff = 0.0;
                    }
                    extra.layer = sub.layer;
                    // KHR_materials_unlit is not supported: only the game's lit G-buffer is written here.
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
                let pv_before = (part_vertices.capacity() * size_of::<(u32, u32)>()) as u64;
                part_vertices.push((vbase, count as u32));
                let pv_after = (part_vertices.capacity() * size_of::<(u32, u32)>()) as u64;
                extra_live.set(extra_live.get().saturating_add(pv_after.saturating_sub(pv_before)));
                out_cpu.set(out.buffers_cpu_bytes());
                load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get())?;
            }
        }
    }
    // The placed iterator (and its Vec allocation) is gone after the loop.
    extra_live.set(extra_live.get().saturating_sub(placed_bytes));
    out_cpu.set(out.buffers_cpu_bytes());
    if out.vertices.is_empty() || out.indices.is_empty() {
        return Err("glb: no triangles".into());
    }
    if let Some(rig) = out.rig.as_ref()
        && rig.prims.len() != out.submeshes.len()
    {
        return Err(format!("glb: {} parts, the people chunk has {}", out.submeshes.len(), rig.prims.len()));
    }
    let family_count = out.rig.as_ref().map_or(0, |r| r.materials.len());
    for fi in 0..family_count {
        let family = out.rig.as_ref().and_then(|r| r.materials.get(fi)).ok_or("glb: missing skin")?.clone();
        // A family holds a copy of every submesh; refuse before cloning if all of them cannot fit.
        let family_est = (out.submeshes.len() * size_of::<Submesh>()) as u64;
        let fam_growth = out.rig.as_ref().map_or(0, |r| grow_peak(&r.families, family_count - fi));
        extra_live.set(extra_live.get().saturating_add(family_est));
        load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get().saturating_add(fam_growth))?;
        let mut subs = out.submeshes.clone();
        for (sub, &mi) in subs.iter_mut().zip(&family) {
            let mat = doc.list("materials").get(usize::from(mi)).ok_or(format!("glb: no material {mi}"))?;
            *sub = Submesh { texture: None, base: [1.0; 4], rough: DEFAULT_ROUGH, metal: 0.0, layer: Layer::Solid, ..sub.clone() };
            plain_material(mat, sub, |t| texture_of(&doc, t, Use::Colour, &mut textures))?;
        }
        if let Some(rig) = out.rig.as_mut() {
            reserve_exact_vec(&mut rig.families, family_count - fi);
            rig.families.push(subs);
        }
        extra_live.set(extra_live.get().saturating_sub(family_est));
        out_cpu.set(out.buffers_cpu_bytes());
        load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get())?;
    }
    if out.rig.is_some()
        && let Some(chunk) = face
    {
        // A face that can't be read is a face that doesn't move, no reason to leave the person out.
        let room = load.room(live(extra_live.get()));
        match super::skin::Face::read_within(chunk, &part_vertices, room) {
            Ok(f) => {
                if let Some(rig) = out.rig.as_mut() {
                    rig.face = Some(f);
                }
                out_cpu.set(out.buffers_cpu_bytes());
                load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get())?;
            }
            Err(e) if over_budget(&e) => return Err(e),
            Err(e) => say!("{e}; it doesn't move"),
        }
    }
    drop(texture_of);
    out.textures = textures;
    load.check(live(extra_live.get()))?;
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
    out.over_parts = out.submeshes.iter().zip(&out.materials).any(|(s, m)| s.layer.over() || m.emissive_factor.iter().any(|&f| f > 0.0));
    // Nothing beyond the base colour anywhere: no records, no tables, as before.
    if !limits.materials && out.materials.iter().all(|x| *x == MaterialExtra::default()) {
        out.materials.clear();
    }
    load.check_parts(base, out_cpu.get(), textures_slots.get(), textures_cpu.get(), extra_live.get())?;
    if budget.is_some() {
        say!(
            "mesh load peak {:.1} MB of the {:.1} MB budget left",
            load.peak.get() as f64 / 1048576.0,
            load.limit as f64 / 1048576.0
        );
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

    fn glb_of(json: &str, bin: &[u8]) -> Vec<u8> {
        let mut j = json.as_bytes().to_vec();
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

    fn one_triangle(material: &str) -> Vec<u8> {
        let bin: Vec<u8> = [0.0f32, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0].iter().flat_map(|v| v.to_le_bytes()).collect();
        let json = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[0]}}],\"nodes\":[{{\"mesh\":0}}],\"meshes\":[{{\"primitives\":[{{\"attributes\":{{\"POSITION\":0}},\"material\":0}}]}}],\"materials\":[{material}],\"accessors\":[{{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}}],\"bufferViews\":[{{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36}}],\"buffers\":[{{\"byteLength\":36}}]}}"
        );
        glb_of(&json, &bin)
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

    #[test]
    fn a_picture_whose_size_is_not_a_multiple_of_4_is_counted_whole() {
        // 5 x 5 is packed as RGBA8: 100 + 16 + 4 = 120 bytes of mips, not the 34 a quarter of the estimate gives.
        let one = read(&many(1, 5, false), &limits()).unwrap();
        assert_eq!(one.textures[0].bytes(), 120);
        let l = Limits { texture_bytes: 200, ..limits() };
        let why = read(&many(2, 5, false), &l).unwrap_err();
        assert!(too_big(&why), "{why}");
    }

    #[test]
    fn too_many_images_are_refused_before_their_table() {
        let l = Limits { textures: 2, ..limits() };
        let why = read(&many(3, 4, false), &l).unwrap_err();
        assert!(too_big(&why) && why.contains("more than 2 images"), "{why}");
    }

    #[test]
    fn a_json_tree_over_its_budget_is_too_big() {
        let l = Limits { json_bytes: 100, ..limits() };
        let why = read(&one_triangle(r#"{"pbrMetallicRoughness":{"baseColorFactor":[1,1,1,1]}}"#), &l).unwrap_err();
        assert!(too_big(&why) && why.contains("more than 100 bytes"), "{why}");
    }

    #[test]
    fn a_wide_or_cyclic_node_tree_is_refused_before_it_grows() {
        let children = vec!["0"; 100].join(",");
        let wide = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[0]}}],\"nodes\":[{{\"children\":[{children}]}}]}}"
        );
        let l = Limits { nodes_visited: 10, ..limits() };
        let why = read(&glb_of(&wide, &[]), &l).unwrap_err();
        assert!(too_big(&why) && why.contains("more than 10 nodes"), "{why}");
        let cyclic = r#"{"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"children":[1]},{"children":[0]}]}"#;
        let why = read(&glb_of(cyclic, &[]), &limits()).unwrap_err();
        assert!(why.contains("too deep or cyclic"), "{why}");
    }

    #[test]
    fn a_rig_and_the_cpu_copies_count_in_the_budget() {
        let mut c = Vec::new();
        for v in [super::super::skin::CHUNK, 1, 1, 1, 1, 1, 24] {
            c.extend(v.to_le_bytes());
        }
        c.extend((-1i16).to_le_bytes());
        while c.len() % 4 != 0 {
            c.push(0);
        }
        c.extend([0u8; 48]);
        c.extend([0u8; 4]);
        c.extend([0u8; 2]);
        while c.len() % 4 != 0 {
            c.push(0);
        }
        let base = c.len();
        c.resize(base + 64, 0);
        c[base + 40..base + 42].copy_from_slice(&1u16.to_le_bytes());
        c[base + 44..base + 48].copy_from_slice(&30.0f32.to_le_bytes());
        c[base + 56..base + 60].copy_from_slice(&24u32.to_le_bytes());
        c.resize(c.len() + 24, 0);
        let rig = super::super::skin::Rig::read(&c).unwrap();
        let rig_bytes = rig.bytes();
        assert!(rig_bytes > 0);
        let why = super::super::skin::Rig::read_within(&c, Some(1)).unwrap_err();
        assert!(over_budget(&why), "{why}");
        let mut mesh = Mesh::cube();
        let plain_cpu = mesh.cpu_bytes();
        let plain = mesh.memory_bytes();
        assert_eq!(plain, plain_cpu + mesh.gpu_bytes());
        mesh.rig = Some(rig);
        let with_cpu = mesh.cpu_bytes();
        let with_mem = mesh.memory_bytes();
        assert_eq!(with_cpu, plain_cpu + rig_bytes);
        assert_eq!(with_mem, mesh.cpu_bytes() + mesh.gpu_bytes());
        mesh.tangents = vec![[0.0; 4]; 3];
        assert_eq!(mesh.cpu_bytes(), with_cpu + (mesh.tangents.capacity() * size_of::<[f32; 4]>()) as u64);
        assert_eq!(mesh.memory_bytes(), mesh.cpu_bytes() + mesh.gpu_bytes());
    }

    #[test]
    fn a_load_over_its_budget_is_refused_before_decoding() {
        let bytes = one_triangle(r#"{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]}}"#);
        let why = read_with_budget(&bytes, &limits(), None, bytes.len() as u64 - 1).unwrap_err();
        assert!(over_budget(&why), "{why}");
        let why = read_with_budget(&bytes, &limits(), None, bytes.len() as u64 + 16).unwrap_err();
        assert!(over_budget(&why), "{why}");
        // Many small JSON keys fit, but a 512x512 PNG does not fit the transient decode/mip estimate.
        let full = many(1, 512, false);
        let budget = full.len() as u64 + 200_000;
        let why = read_with_budget(&full, &limits(), None, budget).unwrap_err();
        assert!(over_budget(&why) && why.contains("image"), "{why}");
        assert!(read_with_budget(&full, &limits(), None, 16 << 20).is_ok());
    }

    #[test]
    fn variant_nodes_stop_at_the_node_limit_before_filling_the_list() {
        let variants = r#"{"1":{"1":0,"2":0,"3":0}}"#;
        let json = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[0]}}],\"nodes\":[{{}}],\"extras\":{{\"rykers_parts\":{{\"version\":1,\"variants\":{variants}}}}}}}"
        );
        let l = Limits { nodes_visited: 2, ..limits() };
        let why = read(&glb_of(&json, &[]), &l).unwrap_err();
        assert!(too_big(&why) && why.contains("more than 2 nodes"), "{why}");
    }

    #[test]
    fn reallocation_peak_of_existing_arrays_is_checked_before_growing() {
        let n = 1023usize;
        let add = 501usize;
        let total = n + add;
        let bin: Vec<u8> = (0..total * 3).flat_map(|_| 0.0f32.to_le_bytes()).collect();
        let json = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[0]}}],\"nodes\":[{{\"mesh\":0}}],\"meshes\":[{{\"primitives\":[{{\"attributes\":{{\"POSITION\":0}}}},{{\"attributes\":{{\"POSITION\":1}}}}]}}],\"accessors\":[{{\"bufferView\":0,\"componentType\":5126,\"count\":{n},\"type\":\"VEC3\"}},{{\"bufferView\":0,\"byteOffset\":{},\"componentType\":5126,\"count\":{add},\"type\":\"VEC3\"}}],\"bufferViews\":[{{\"buffer\":0,\"byteOffset\":0,\"byteLength\":{}}}],\"buffers\":[{{\"byteLength\":{}}}]}}",
            n * 12,
            total * 12,
            total * 12
        );
        let bytes = glb_of(&json, &bin);
        // The retained result fits, while the old 1023-capacity arrays and the new 1524-capacity buffers peak above.
        assert!(read_with_budget(&bytes, &limits(), None, bytes.len() as u64 + 300_000).is_ok());
        let why = read_with_budget(&bytes, &limits(), None, bytes.len() as u64 + 150_000).unwrap_err();
        assert!(over_budget(&why), "{why}");
    }

    #[test]
    fn node_traversal_lists_are_charged_before_allocation() {
        let nodes = vec!["0"; 1000].join(",");
        let json = format!(
            "{{\"asset\":{{\"version\":\"2.0\"}},\"scene\":0,\"scenes\":[{{\"nodes\":[{nodes}]}}],\"nodes\":[{{}}]}}"
        );
        let bytes = glb_of(&json, &[]);
        // Enough for the file and the JSON tree, not for the 1000-entry roots/stack lists.
        let budget = bytes.len() as u64 + 1100 * size_of::<Json>() as u64 + 20_000;
        let why = read_with_budget(&bytes, &limits(), None, budget).unwrap_err();
        assert!(over_budget(&why), "{why}");
    }

    #[test]
    fn an_unlit_extension_does_not_claim_special_rendering() {
        let m = read(&one_triangle(r#"{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]},"extensions":{"KHR_materials_unlit":{}}}"#), &limits()).unwrap();
        assert_eq!(m.submeshes[0].layer, Layer::Solid);
        assert_eq!(m.materials[0].layer, Layer::Solid);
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
