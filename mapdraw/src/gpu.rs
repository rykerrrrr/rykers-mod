//! The card's side: meshes and pictures put there by a copy queue of our own (nothing of Vodka's lists or queues is
//! used for it), the root signature, the pipelines, and the long table of pictures.

use std::collections::{HashMap, HashSet};
use std::mem::ManuallyDrop;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::sync::{Arc, Mutex, Weak};

use windows::Win32::Graphics::Direct3D12::*;
use windows::Win32::Graphics::Dxgi::Common::*;
use windows::core::{Result, s};

use crate::meshdraw::glb::{EXTRA_STRIDE, Layer, MATERIAL_RECORD, MaterialExtra, Mesh, PERSON_STRIDE, Submesh, Vertex};
use crate::meshdraw::skin::Pose;
use crate::meshdraw::parts::{Bounds, Part, Table, Which};
use crate::meshdraw::{self, Key, Packing};

/// What a part is drawn with: one pipeline each, in this order.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Kind {
    Solid = 0,
    /// Holes by alpha.
    Cut = 1,
    /// Blended on the colour alone.
    Decal = 2,
    /// Multiplies the colour.
    Stain = 3,
    /// A person's part: bent by its joints.
    Person = 4,
    /// The same with holes by alpha (hair).
    PersonCut = 5,
}
pub(crate) const KINDS: usize = 6;
/// The first of them are the map's.
pub(crate) const MAP_KINDS: usize = 4;

/// A person's part has no decals: what a file calls so is drawn with holes.
fn person_kind(s: &Submesh, textures: &[crate::meshdraw::glb::Texture]) -> Option<Kind> {
    if s.blend && s.texture.and_then(|t| textures.get(t as usize)).is_some_and(|t| t.nothing) {
        return None;
    }
    kind_of(s).map(|k| if k == Kind::Solid { Kind::Person } else { Kind::PersonCut })
}

/// `None`: glass and light are laid over the finished picture, which a plugin doesn't have.
pub(crate) fn kind_of(s: &Submesh) -> Option<Kind> {
    let c = crate::config::get();
    if (s.sky && c.sky_skip) || (s.blend && c.blend_skip) {
        return None;
    }
    Some(match s.layer {
        Layer::Glass if c.glass => Kind::Cut,
        Layer::Glass | Layer::Light => return None,
        Layer::Decal => Kind::Decal,
        Layer::Stain => Kind::Stain,
        _ if s.alpha_cutoff > 0.0 => Kind::Cut,
        _ => Kind::Solid,
    })
}

pub(crate) const FORMATS: [DXGI_FORMAT; 8] = [
    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM,
    DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
];
const PICTURES: u32 = 32768;

/// What the card is told for one part: its buffers, its two constant blocks, its draw. The order is the command
/// signature's.
#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct Arg {
    pub(crate) vertices: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) extra: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) indices: D3D12_INDEX_BUFFER_VIEW,
    pub(crate) item: u64,
    pub(crate) material: u64,
    pub(crate) draw: D3D12_DRAW_INDEXED_ARGUMENTS,
    pub(crate) pad: u32,
}
const _: () = assert!(size_of::<Arg>() == 88);

/// The same for a part of a person: one constant block more, its joints.
#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct PersonArg {
    pub(crate) vertices: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) extra: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) indices: D3D12_INDEX_BUFFER_VIEW,
    pub(crate) item: u64,
    pub(crate) material: u64,
    pub(crate) bones: u64,
    pub(crate) draw: D3D12_DRAW_INDEXED_ARGUMENTS,
    pub(crate) pad: u32,
}
const _: () = assert!(size_of::<PersonArg>() == 96);

/// Bytes one draw of kind `k` takes in a recording.
pub(crate) const fn arg_bytes(k: usize) -> usize {
    if k < MAP_KINDS { size_of::<Arg>() } else { size_of::<PersonArg>() }
}

/// What a mesh with a skeleton has more: the file as it was read (its joints and moves), and what each part of each skin
/// is drawn with. Their records come after the mesh's own, skin by skin.
pub(crate) struct Rigged {
    /// The same `Arc<Mesh>` the CPU store holds (an `Arc` clone shares one allocation, not a second mesh copy);
    /// it keeps the skeleton alive after the mod releases the mesh until the last list reading it is gone.
    pub(crate) cpu: Arc<Mesh>,
    pub(crate) kinds: Vec<Vec<Option<Kind>>>,
}

/// A mesh on the card.
pub(crate) struct GpuMesh {
    /// Registry id for accounting its CPU metadata and any CPU mesh/shared pictures it keeps alive.
    id: u64,
    buffer: ID3D12Resource,
    textures: Vec<(ID3D12Resource, u32)>,
    pub(crate) vertices: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) extra: D3D12_VERTEX_BUFFER_VIEW,
    pub(crate) indices: D3D12_INDEX_BUFFER_VIEW,
    /// The parts' records, 256 bytes each.
    pub(crate) records: u64,
    pub(crate) submeshes: Vec<Submesh>,
    pub(crate) kinds: Vec<Option<Kind>>,
    /// Parts of each kind.
    pub(crate) many: [u32; KINDS],
    pub(crate) parts: Table,
    pub(crate) rigged: Option<Rigged>,
    pub(crate) bbox: Bounds,
    pub(crate) bytes: u64,
}
// SAFETY: D3D12 objects are free-threaded.
unsafe impl Send for GpuMesh {}
// SAFETY: as above.
unsafe impl Sync for GpuMesh {}

impl GpuMesh {
    /// The parts a person in this pose is drawn with: number, kind, record.
    pub(crate) fn person<'a>(&'a self, pose: &Pose) -> impl Iterator<Item = (usize, Kind, u64)> + use<'a> {
        let of = self.rigged.as_ref().and_then(|r| {
            let (skin, parts) = r.cpu.rig.as_ref()?.parts(pose);
            Some((skin, r.kinds.get(skin)?, parts))
        });
        of.into_iter().flat_map(move |(skin, kinds, parts)| {
            parts.filter_map(move |i| Some((i, (*kinds.get(i)?)?, self.records + 256 * ((1 + skin) * self.submeshes.len() + i) as u64)))
        })
    }

    pub(crate) fn most(&self, which: &Which) -> [u32; KINDS] {
        if !matches!(which, Which::One(..)) {
            return self.many;
        }
        let mut n = [0; KINDS];
        which.each(&self.submeshes, &self.parts, |i, _| {
            if let Some(k) = self.kinds[i] {
                n[k as usize] += 1;
            }
        });
        n
    }
}

/// How a live GpuMesh's source CPU mesh is kept for the budget: an `Arc` for a rigged mesh (shared with
/// `Rigged::cpu`), or only a `Weak` for an ordinary mesh (the CPU store owns it until release).
enum HeldMesh {
    Rigged(Arc<Mesh>),
    Plain(Weak<Mesh>),
}

struct Held {
    /// CPU metadata of this GpuMesh (its struct, submeshes/kinds/Table, rigged kinds, registry entry).
    meta: u64,
    mesh: HeldMesh,
    /// GPU resources of an ordinary mesh once its CPU mesh is gone: non-shared part and shared texture charges.
    gpu_unshared: u64,
    shared_gpu: Vec<(u64, u64)>,
}

static GPU_IDS: AtomicU64 = AtomicU64::new(1);
static HELD_GPUS: Mutex<Option<HashMap<u64, Held>>> = Mutex::new(None);

/// Snapshot of live GpuMesh accounting for `meshdraw::all_bytes`.
pub(crate) struct GpuAccounting {
    /// CPU metadata bytes of all live GpuMesh values.
    pub(crate) meta: u64,
    /// Rigged CPU meshes (or transiently still-alive ordinary ones) not present in the caller's live mesh list;
    /// counted once by `chunks::account` for CPU, GPU and shared mip deduplication.
    pub(crate) held_meshes: Vec<Arc<Mesh>>,
    /// GPU resources of ordinary meshes whose CPU mesh is gone.
    pub(crate) gpu_unshared: u64,
    pub(crate) gpu_shared: Vec<(u64, u64)>,
}

fn account_entry_bytes() -> u64 {
    (size_of::<(u64, Held)>() as u64).saturating_mul(2).saturating_add(128)
}

fn table_bytes(table: &Table) -> u64 {
    let cap = table.0.capacity() as u64;
    let buckets = if cap == 0 { 0 } else { cap.saturating_mul(8).div_ceil(7).max(4).next_power_of_two() };
    let mut n = buckets.saturating_mul((size_of::<((u16, u8), Part)>() + 1) as u64);
    for p in table.0.values() {
        n = n.saturating_add((p.submeshes.capacity() as u64).saturating_mul(size_of::<u32>() as u64));
    }
    n
}

fn table_upper(mesh: &Mesh) -> u64 {
    let nonzero = mesh.submeshes.iter().filter(|s| s.part != 0).count();
    if nonzero == 0 {
        return 0;
    }
    // HashMap buckets are a power of two; twice the minimum power of two is a safe upper bound.
    let buckets = (nonzero.saturating_mul(8).div_ceil(7)).max(4).next_power_of_two().saturating_mul(2) as u64;
    buckets
        .saturating_mul((size_of::<((u16, u8), Part)>() + 1) as u64)
        .saturating_add((nonzero as u64).saturating_mul(8))
}

/// CPU metadata bytes actually held by `g`, with `shared_cap` slots of its accounting charge list.
fn meta_of(g: &GpuMesh, shared_cap: usize) -> u64 {
    let mut n = ((size_of::<GpuMesh>() + 2 * size_of::<usize>()) as u64)
        .saturating_add((g.textures.capacity().saturating_mul(size_of::<(ID3D12Resource, u32)>())) as u64)
        .saturating_add((g.submeshes.capacity().saturating_mul(size_of::<Submesh>())) as u64)
        .saturating_add((g.kinds.capacity().saturating_mul(size_of::<Option<Kind>>())) as u64)
        .saturating_add(table_bytes(&g.parts))
        .saturating_add(account_entry_bytes())
        .saturating_add((shared_cap.saturating_mul(size_of::<(u64, u64)>())) as u64);
    if let Some(r) = &g.rigged {
        n = n.saturating_add((r.kinds.capacity().saturating_mul(size_of::<Vec<Option<Kind>>>())) as u64);
        for k in &r.kinds {
            n = n.saturating_add((k.capacity().saturating_mul(size_of::<Option<Kind>>())) as u64);
        }
    }
    n
}

/// Conservative upper bound of [`meta_of`] + accounting entry computed from the source mesh before allocating
/// GpuMesh metadata; the upload path refuses when this peak cannot fit the budget.
fn meta_upper(mesh: &Mesh) -> u64 {
    let n = mesh.submeshes.len();
    let families = mesh.rig.as_ref().map_or(0, |r| r.families.len());
    let fam_parts: usize = mesh.rig.as_ref().map_or(0, |r| r.families.iter().map(Vec::len).sum());
    let shared_slots = if mesh.rig.is_some() { 0 } else { mesh.textures.iter().filter(|t| t.share.is_some()).count() };
    (size_of::<GpuMesh>() + 2 * size_of::<usize>()) as u64
        + (mesh.textures.len().saturating_mul(size_of::<(ID3D12Resource, u32)>())) as u64
        + (n.saturating_mul(size_of::<Submesh>())) as u64
        + (n.saturating_mul(size_of::<Option<Kind>>())) as u64
        + table_upper(mesh)
        + account_entry_bytes()
        + (shared_slots.saturating_mul(size_of::<(u64, u64)>())) as u64
        + (families.saturating_mul(size_of::<Vec<Option<Kind>>>())) as u64
        + (fam_parts.saturating_mul(size_of::<Option<Kind>>())) as u64
}

/// Host buffers `Copier::mesh` creates temporarily (`records`, `extra_stream`) and metadata peak; all checked
/// against the shared budget before allocating them.
fn upload_peak_bytes(mesh: &Mesh) -> (u64, u64) {
    let rig = mesh.rig.as_ref();
    let families: usize = rig.map_or(0, |r| r.families.iter().map(Vec::len).sum());
    let records = (mesh.submeshes.len().saturating_add(families)).saturating_mul(MATERIAL_RECORD) as u64;
    let extra = if !mesh.has_extra() && rig.is_none() {
        0
    } else {
        (mesh.vertices.len().saturating_mul(if rig.is_some() { PERSON_STRIDE } else { EXTRA_STRIDE })) as u64
    };
    let meta = meta_upper(mesh).saturating_add(meta_upper(mesh) / 8).saturating_add(1024);
    (records.saturating_add(extra), meta)
}

fn register_held(g: &GpuMesh, mesh: &Arc<Mesh>, gpu_unshared: u64, shared_gpu: Vec<(u64, u64)>) {
    let meta = meta_of(g, shared_gpu.capacity());
    debug_assert!(meta <= upload_peak_bytes(mesh).1, "GpuMesh metadata {meta} exceeds the checked upload estimate");
    let mesh = if mesh.rig.is_some() { HeldMesh::Rigged(Arc::clone(mesh)) } else { HeldMesh::Plain(Arc::downgrade(mesh)) };
    let held = Held { meta, mesh, gpu_unshared, shared_gpu };
    HELD_GPUS.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(HashMap::new).insert(g.id, held);
}

fn unregister_held(id: u64) {
    let removed = HELD_GPUS.lock().unwrap_or_else(|e| e.into_inner()).as_mut().and_then(|m| m.remove(&id));
    drop(removed);
}

/// Test hook: register a synthetic held GpuMesh (no D3D resources needed) with explicit metadata/GPU charges.
#[cfg(test)]
pub(crate) fn test_hold(mesh: &Arc<Mesh>, meta: u64, rigged: bool, gpu_unshared: u64, shared_gpu: Vec<(u64, u64)>) -> u64 {
    let id = GPU_IDS.fetch_add(1, Relaxed);
    let mesh = if rigged { HeldMesh::Rigged(Arc::clone(mesh)) } else { HeldMesh::Plain(Arc::downgrade(mesh)) };
    HELD_GPUS.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(HashMap::new).insert(id, Held { meta, mesh, gpu_unshared, shared_gpu });
    id
}

/// Test hook: unregister a synthetic held GpuMesh.
#[cfg(test)]
pub(crate) fn test_unhold(id: u64) {
    unregister_held(id);
}

/// CPU metadata of every live GpuMesh plus CPU/GPU bytes not covered by `live` (the caller's CPU/WAITS/extra
/// meshes). `live` holds raw pointers of those meshes so no `Arc<Mesh>` is counted twice.
pub(crate) fn accounting(live: &HashSet<usize>) -> GpuAccounting {
    let mut out = GpuAccounting { meta: 0, held_meshes: Vec::new(), gpu_unshared: 0, gpu_shared: Vec::new() };
    let mut seen: HashSet<usize> = HashSet::new();
    let all = HELD_GPUS.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(all) = all.as_ref() {
        for h in all.values() {
            out.meta = out.meta.saturating_add(h.meta);
            match &h.mesh {
                HeldMesh::Rigged(mesh) => {
                    let ptr = Arc::as_ptr(mesh) as usize;
                    if !live.contains(&ptr) && seen.insert(ptr) {
                        out.held_meshes.push(Arc::clone(mesh));
                    }
                }
                HeldMesh::Plain(weak) => {
                    if let Some(mesh) = weak.upgrade() {
                        let ptr = Arc::as_ptr(&mesh) as usize;
                        if !live.contains(&ptr) && seen.insert(ptr) {
                            out.held_meshes.push(mesh);
                        }
                    } else {
                        out.gpu_unshared = out.gpu_unshared.saturating_add(h.gpu_unshared);
                        out.gpu_shared.extend_from_slice(&h.shared_gpu);
                    }
                }
            }
        }
    }
    out
}

impl Drop for GpuMesh {
    fn drop(&mut self) {
        unregister_held(self.id);
        // The card is done with it (draw.rs keeps every mesh a sent list may read), so its places are free at once.
        {
            let mut free = FREE.lock().unwrap_or_else(|e| e.into_inner());
            for (t, slot) in &self.textures {
                if meshdraw::chunks::last_user(t) {
                    free.push(*slot);
                }
            }
        }
        // Drop the CPU reference first: `Drop::drop` runs before other fields, so while `rigged` is alive its
        // `Arc<Mesh>`/shared pictures would look live and `sweep` would keep their cache entry.
        drop(self.rigged.take());
        meshdraw::chunks::sweep();
    }
}

static FREE: Mutex<Vec<u32>> = Mutex::new(Vec::new());
pub(crate) static MESHES: Mutex<Option<HashMap<Key, Arc<GpuMesh>>>> = Mutex::new(None);
pub(crate) static BYTES: AtomicU64 = AtomicU64::new(0);

pub(crate) struct Card {
    pub(crate) device: ID3D12Device,
    pub(crate) root: ID3D12RootSignature,
    pub(crate) sig: ID3D12CommandSignature,
    pub(crate) person_sig: ID3D12CommandSignature,
    pub(crate) heap: ID3D12DescriptorHeap,
    pub(crate) table: u64,
    pub(crate) fence: ID3D12Fence,
    cpu: usize,
    step: usize,
    next: Mutex<u32>,
    zero: ID3D12Resource,
    zero_view: D3D12_VERTEX_BUFFER_VIEW,
}
// SAFETY: D3D12 objects are free-threaded.
unsafe impl Send for Card {}
// SAFETY: as above.
unsafe impl Sync for Card {}

pub(crate) fn committed(device: &ID3D12Device, heap: D3D12_HEAP_TYPE, desc: &D3D12_RESOURCE_DESC, state: D3D12_RESOURCE_STATES) -> Result<ID3D12Resource> {
    let heap = D3D12_HEAP_PROPERTIES { Type: heap, ..Default::default() };
    let mut out: Option<ID3D12Resource> = None;
    // SAFETY: live descriptions; the out pointer is ours.
    unsafe { device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, desc, state, None, &mut out)? };
    out.ok_or_else(windows::core::Error::empty)
}

pub(crate) fn buffer(device: &ID3D12Device, heap: D3D12_HEAP_TYPE, bytes: u64) -> Result<ID3D12Resource> {
    let desc = D3D12_RESOURCE_DESC {
        Dimension: D3D12_RESOURCE_DIMENSION_BUFFER,
        Width: bytes.max(256),
        Height: 1,
        DepthOrArraySize: 1,
        MipLevels: 1,
        SampleDesc: DXGI_SAMPLE_DESC { Count: 1, Quality: 0 },
        Layout: D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        ..Default::default()
    };
    committed(device, heap, &desc, if heap == D3D12_HEAP_TYPE_UPLOAD { D3D12_RESOURCE_STATE_GENERIC_READ } else { D3D12_RESOURCE_STATE_COMMON })
}

/// Our own upload memory, open for writing for as long as it lives.
pub(crate) struct Upload {
    pub(crate) r: ID3D12Resource,
    pub(crate) p: *mut u8,
    pub(crate) va: u64,
}
// SAFETY: a mapped upload buffer; who writes where is the caller's order.
unsafe impl Send for Upload {}
// SAFETY: as above.
unsafe impl Sync for Upload {}

pub(crate) fn upload(device: &ID3D12Device, bytes: u64) -> Result<Upload> {
    let r = buffer(device, D3D12_HEAP_TYPE_UPLOAD, bytes)?;
    let mut p = std::ptr::null_mut();
    // SAFETY: an upload buffer, mapped whole; the card reads it, we never do.
    unsafe {
        r.Map(0, Some(&D3D12_RANGE { Begin: 0, End: 0 }), Some(&mut p))?;
        let va = r.GetGPUVirtualAddress();
        Ok(Upload { r, p: p.cast(), va })
    }
}

fn null_view() -> D3D12_SHADER_RESOURCE_VIEW_DESC {
    D3D12_SHADER_RESOURCE_VIEW_DESC {
        Format: DXGI_FORMAT_R8G8B8A8_UNORM,
        ViewDimension: D3D12_SRV_DIMENSION_TEXTURE2D,
        Shader4ComponentMapping: D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
        Anonymous: D3D12_SHADER_RESOURCE_VIEW_DESC_0 { Texture2D: D3D12_TEX2D_SRV { MipLevels: 1, ..Default::default() } },
    }
}

fn texture_format(srgb: bool, packing: Packing) -> DXGI_FORMAT {
    match (packing, srgb) {
        (Packing::Rgba8, true) => DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
        (Packing::Rgba8, false) => DXGI_FORMAT_R8G8B8A8_UNORM,
        (Packing::Bc1, true) => DXGI_FORMAT_BC1_UNORM_SRGB,
        (Packing::Bc1, false) => DXGI_FORMAT_BC1_UNORM,
        (Packing::Bc3, true) => DXGI_FORMAT_BC3_UNORM_SRGB,
        (Packing::Bc3, false) => DXGI_FORMAT_BC3_UNORM,
        (Packing::Bc4, _) => DXGI_FORMAT_BC4_UNORM,
        (Packing::Bc5, _) => DXGI_FORMAT_BC5_UNORM,
    }
}

/// The view of a whole texture. A one-channel texture shows its number in red, green and blue.
fn texture_view(format: DXGI_FORMAT, mips: u32) -> D3D12_SHADER_RESOURCE_VIEW_DESC {
    const RED_EVERYWHERE: u32 = 5 << 9 | 1 << 12;
    D3D12_SHADER_RESOURCE_VIEW_DESC {
        Format: format,
        ViewDimension: D3D12_SRV_DIMENSION_TEXTURE2D,
        Shader4ComponentMapping: if format == DXGI_FORMAT_BC4_UNORM { RED_EVERYWHERE } else { D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING },
        Anonymous: D3D12_SHADER_RESOURCE_VIEW_DESC_0 { Texture2D: D3D12_TEX2D_SRV { MipLevels: mips, ..Default::default() } },
    }
}

impl Card {
    pub(crate) fn new(device: ID3D12Device) -> Result<Card> {
        let range = D3D12_DESCRIPTOR_RANGE { RangeType: D3D12_DESCRIPTOR_RANGE_TYPE_SRV, NumDescriptors: u32::MAX, ..Default::default() };
        let block = |register: u32, seen: D3D12_SHADER_VISIBILITY| D3D12_ROOT_PARAMETER {
            ParameterType: D3D12_ROOT_PARAMETER_TYPE_CBV,
            Anonymous: D3D12_ROOT_PARAMETER_0 { Descriptor: D3D12_ROOT_DESCRIPTOR { ShaderRegister: register, RegisterSpace: 0 } },
            ShaderVisibility: seen,
        };
        let params = [
            block(0, D3D12_SHADER_VISIBILITY_ALL),
            block(1, D3D12_SHADER_VISIBILITY_ALL),
            D3D12_ROOT_PARAMETER {
                ParameterType: D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                Anonymous: D3D12_ROOT_PARAMETER_0 { DescriptorTable: D3D12_ROOT_DESCRIPTOR_TABLE { NumDescriptorRanges: 1, pDescriptorRanges: &range } },
                ShaderVisibility: D3D12_SHADER_VISIBILITY_PIXEL,
            },
            // People's joints; the map's shaders don't have it.
            block(2, D3D12_SHADER_VISIBILITY_VERTEX),
        ];
        let sampler = D3D12_STATIC_SAMPLER_DESC {
            Filter: D3D12_FILTER_ANISOTROPIC,
            AddressU: D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            AddressV: D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            AddressW: D3D12_TEXTURE_ADDRESS_MODE_WRAP,
            MaxAnisotropy: 8,
            ComparisonFunc: D3D12_COMPARISON_FUNC_NEVER,
            MaxLOD: f32::MAX,
            ShaderVisibility: D3D12_SHADER_VISIBILITY_PIXEL,
            ..Default::default()
        };
        let desc = D3D12_ROOT_SIGNATURE_DESC {
            NumParameters: params.len() as u32,
            pParameters: params.as_ptr(),
            NumStaticSamplers: 1,
            pStaticSamplers: &sampler,
            Flags: D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT,
        };
        // SAFETY: plain object creation from live descriptions.
        unsafe {
            let mut blob = None;
            D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &mut blob, None)?;
            let blob = blob.ok_or_else(windows::core::Error::empty)?;
            let root: ID3D12RootSignature = device.CreateRootSignature(0, std::slice::from_raw_parts(blob.GetBufferPointer().cast(), blob.GetBufferSize()))?;
            let vb = |slot: u32| D3D12_INDIRECT_ARGUMENT_DESC { Type: D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW, Anonymous: D3D12_INDIRECT_ARGUMENT_DESC_0 { VertexBuffer: D3D12_INDIRECT_ARGUMENT_DESC_0_0 { Slot: slot } } };
            let cb = |i: u32| D3D12_INDIRECT_ARGUMENT_DESC { Type: D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW, Anonymous: D3D12_INDIRECT_ARGUMENT_DESC_0 { ConstantBufferView: D3D12_INDIRECT_ARGUMENT_DESC_0_2 { RootParameterIndex: i } } };
            let args = [
                vb(0),
                vb(1),
                D3D12_INDIRECT_ARGUMENT_DESC { Type: D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW, ..Default::default() },
                cb(0),
                cb(1),
                D3D12_INDIRECT_ARGUMENT_DESC { Type: D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, ..Default::default() },
            ];
            let mut sig: Option<ID3D12CommandSignature> = None;
            device.CreateCommandSignature(&D3D12_COMMAND_SIGNATURE_DESC { ByteStride: size_of::<Arg>() as u32, NumArgumentDescs: args.len() as u32, pArgumentDescs: args.as_ptr(), NodeMask: 0 }, &root, &mut sig)?;
            let args = [args[0], args[1], args[2], args[3], args[4], cb(3), args[5]];
            let mut person_sig: Option<ID3D12CommandSignature> = None;
            device.CreateCommandSignature(&D3D12_COMMAND_SIGNATURE_DESC { ByteStride: size_of::<PersonArg>() as u32, NumArgumentDescs: args.len() as u32, pArgumentDescs: args.as_ptr(), NodeMask: 0 }, &root, &mut person_sig)?;
            let kind = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            let heap: ID3D12DescriptorHeap = device.CreateDescriptorHeap(&D3D12_DESCRIPTOR_HEAP_DESC { Type: kind, NumDescriptors: PICTURES, Flags: D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, NodeMask: 0 })?;
            let (cpu, step) = (heap.GetCPUDescriptorHandleForHeapStart().ptr, device.GetDescriptorHandleIncrementSize(kind) as usize);
            for i in 0..PICTURES as usize {
                device.CreateShaderResourceView(None::<&ID3D12Resource>, Some(&null_view()), D3D12_CPU_DESCRIPTOR_HANDLE { ptr: cpu + i * step });
            }
            // 256 zero bytes: the second vertex stream of a mesh without one (stride 0: every vertex reads the same).
            let zero = upload(&device, 256)?;
            std::ptr::write_bytes(zero.p, 0, 256);
            Ok(Card {
                root,
                sig: sig.ok_or_else(windows::core::Error::empty)?,
                person_sig: person_sig.ok_or_else(windows::core::Error::empty)?,
                table: heap.GetGPUDescriptorHandleForHeapStart().ptr,
                heap,
                fence: device.CreateFence(0, D3D12_FENCE_FLAG_NONE)?,
                cpu,
                step,
                next: Mutex::new(1),
                zero_view: D3D12_VERTEX_BUFFER_VIEW { BufferLocation: zero.va, SizeInBytes: 256, StrideInBytes: 0 },
                zero: zero.r,
                device,
            })
        }
    }

    fn place(&self) -> Result<u32> {
        if let Some(s) = FREE.lock().unwrap_or_else(|e| e.into_inner()).pop() {
            return Ok(s);
        }
        let mut n = self.next.lock().unwrap_or_else(|e| e.into_inner());
        if *n >= PICTURES {
            return Err(windows::core::Error::new(windows::Win32::Foundation::E_OUTOFMEMORY, "no place left in the table of pictures"));
        }
        *n += 1;
        Ok(*n - 1)
    }

    /// The four pipelines for the title's own depth and stencil rule. Decals and stains don't write depth or stencil.
    /// `people`: people's two (else the map's four, the rest empty).
    pub(crate) fn pipelines(&self, rule: &D3D12_DEPTH_STENCIL_DESC, dsv: DXGI_FORMAT, people: bool) -> Result<[Option<ID3D12PipelineState>; KINDS]> {
        let vs: &[u8] = if people { include_bytes!(concat!(env!("OUT_DIR"), "/skin.cso")) } else { include_bytes!(concat!(env!("OUT_DIR"), "/vs.cso")) };
        let ps: [&[u8]; MAP_KINDS] = [include_bytes!(concat!(env!("OUT_DIR"), "/solid.cso")), include_bytes!(concat!(env!("OUT_DIR"), "/cut.cso")), include_bytes!(concat!(env!("OUT_DIR"), "/decal.cso")), include_bytes!(concat!(env!("OUT_DIR"), "/stain.cso"))];
        let code = |b: &[u8]| D3D12_SHADER_BYTECODE { pShaderBytecode: b.as_ptr().cast(), BytecodeLength: b.len() };
        let element = |name, index, format, slot, at| D3D12_INPUT_ELEMENT_DESC { SemanticName: name, SemanticIndex: index, Format: format, InputSlot: slot, AlignedByteOffset: at, InputSlotClass: D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, InstanceDataStepRate: 0 };
        let inputs = [
            element(s!("POSITION"), 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0),
            element(s!("NORMAL"), 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12),
            element(s!("TEXCOORD"), 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24),
            element(s!("TANGENT"), 0, DXGI_FORMAT_R16G16B16A16_SNORM, 1, 0),
            element(s!("COLOR"), 0, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 8),
            element(s!("TEXCOORD"), 1, DXGI_FORMAT_R16G16_UNORM, 1, 12),
            element(s!("BLENDINDICES"), 0, DXGI_FORMAT_R8G8B8A8_UINT, 1, 16),
            element(s!("BLENDWEIGHT"), 0, DXGI_FORMAT_R16G16B16A16_UNORM, 1, 20),
        ];
        let inputs = &inputs[..if people { 8 } else { 6 }];
        let inverted = inverted(rule);
        let make = |k: usize| -> Result<ID3D12PipelineState> {
            let laid = k >= Kind::Decal as usize;
            let mut blend = D3D12_BLEND_DESC { IndependentBlendEnable: true.into(), ..Default::default() };
            // The sixth target is left as the title cleared it; the fifth (motion) has two channels.
            let masks: [u8; 8] = if laid { [7, 0, 0, 0, 0, 0, 0, 0] } else { [15, 15, 15, 15, 3, 0, 0, 0] };
            for (i, t) in blend.RenderTarget.iter_mut().enumerate() {
                t.BlendEnable = (laid && i == 0).into();
                (t.SrcBlend, t.DestBlend) = match k {
                    2 => (D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA),
                    3 => (D3D12_BLEND_DEST_COLOR, D3D12_BLEND_SRC_COLOR),
                    _ => (D3D12_BLEND_ONE, D3D12_BLEND_ZERO),
                };
                (t.BlendOp, t.SrcBlendAlpha, t.DestBlendAlpha, t.BlendOpAlpha, t.LogicOp) = (D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP);
                t.RenderTargetWriteMask = masks[i];
            }
            let bias = if !laid { 0 } else if inverted { 16 } else { -16 };
            let mut depth = *rule;
            depth.DepthEnable = true.into();
            depth.DepthWriteMask = if laid { D3D12_DEPTH_WRITE_MASK_ZERO } else { D3D12_DEPTH_WRITE_MASK_ALL };
            depth.DepthFunc = if inverted { D3D12_COMPARISON_FUNC_GREATER_EQUAL } else { D3D12_COMPARISON_FUNC_LESS_EQUAL };
            if laid {
                depth.StencilWriteMask = 0;
            }
            let desc = D3D12_GRAPHICS_PIPELINE_STATE_DESC {
                // SAFETY: a borrowed pointer for the call.
                pRootSignature: unsafe { std::mem::transmute_copy(&self.root) },
                VS: code(vs),
                PS: code(ps[k]),
                BlendState: blend,
                SampleMask: u32::MAX,
                RasterizerState: D3D12_RASTERIZER_DESC { FillMode: D3D12_FILL_MODE_SOLID, CullMode: D3D12_CULL_MODE_NONE, DepthBias: bias, SlopeScaledDepthBias: bias.signum() as f32, DepthClipEnable: true.into(), ..Default::default() },
                DepthStencilState: depth,
                InputLayout: D3D12_INPUT_LAYOUT_DESC { pInputElementDescs: inputs.as_ptr(), NumElements: inputs.len() as u32 },
                PrimitiveTopologyType: D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
                NumRenderTargets: 6,
                RTVFormats: FORMATS,
                DSVFormat: dsv,
                SampleDesc: DXGI_SAMPLE_DESC { Count: 1, Quality: 0 },
                ..Default::default()
            };
            // SAFETY: the description points at live data through the call.
            unsafe { self.device.CreateGraphicsPipelineState(&desc) }
        };
        Ok(if people { [None, None, None, None, Some(make(0)?), Some(make(1)?)] } else { [Some(make(0)?), Some(make(1)?), Some(make(2)?), Some(make(3)?), None, None] })
    }
}

pub(crate) fn inverted(rule: &D3D12_DEPTH_STENCIL_DESC) -> bool {
    rule.DepthFunc == D3D12_COMPARISON_FUNC_GREATER_EQUAL || rule.DepthFunc == D3D12_COMPARISON_FUNC_GREATER
}

// ---------------------------------------------------------------------------------------------------------------
// The second vertex stream and the records, as our changed Vodka's `meshdraw/pass.rs` makes them.

fn snorm16(x: f32) -> i16 {
    (x.clamp(-1.0, 1.0) * 32767.0).round() as i16
}

/// Four weights as whole numbers that make 65535 together.
fn whole(w: [f32; 4]) -> [u16; 4] {
    let w = w.map(|w| if w.is_finite() { w.max(0.0) } else { 0.0 });
    let sum: f32 = w.iter().sum();
    if !(sum > 1e-6 && sum.is_finite()) {
        return [65535, 0, 0, 0];
    }
    let mut left = 65535u32;
    let mut q = w.map(|w| {
        let n = ((w / sum * 65535.0) as u32).min(left);
        left -= n;
        n as u16
    });
    let most = (0..4).max_by_key(|&k| q[k]).unwrap_or(0);
    q[most] += left as u16;
    q
}

/// Per vertex the tangent (4 x SNORM16), the blend weight and baked darkness (UNORM8, then 2 bytes 0) and the shade's UV.
/// A person's has its joints and weights after that ([`PERSON_STRIDE`]).
fn extra_stream(mesh: &Mesh) -> Option<Vec<u8>> {
    let rig = mesh.rig.as_ref();
    if !mesh.has_extra() && rig.is_none() {
        return None;
    }
    let mut out = Vec::with_capacity(mesh.vertices.len() * if rig.is_some() { PERSON_STRIDE } else { EXTRA_STRIDE });
    for i in 0..mesh.vertices.len() {
        for c in mesh.tangents.get(i).copied().unwrap_or([0.0; 4]) {
            out.extend_from_slice(&snorm16(c).to_le_bytes());
        }
        let w = mesh.blend_weights.get(i).copied().unwrap_or(0.0);
        let dark = mesh.darkness.get(i).copied().unwrap_or(0.0);
        out.extend_from_slice(&[(w.clamp(0.0, 1.0) * 255.0).round() as u8, (dark.clamp(0.0, 1.0) * 255.0).round() as u8, 0, 0]);
        for c in mesh.shade_uv.get(i).copied().unwrap_or([0.0; 2]) {
            out.extend_from_slice(&((c.clamp(0.0, 1.0) * 65535.0).round() as u16).to_le_bytes());
        }
        if let Some(r) = rig {
            out.extend_from_slice(&r.joints[i]);
            // Whole numbers that make 65535 together: a vertex must not shrink towards the middle.
            whole(r.weights[i]).iter().for_each(|q| out.extend_from_slice(&q.to_le_bytes()));
        }
    }
    Some(out)
}

const M_NORMAL: u32 = 1;
const M_ROUGH: u32 = 2;
const M_GLOW: u32 = 4;
const M_DETAIL: u32 = 8;
const M_BLEND: u32 = 16;
const M_GLOW_MAP: u32 = 64;
const M_BASE2: u32 = 128;
const M_NORMAL2: u32 = 256;
const M_ROUGH2: u32 = 512;
const M_MASK: u32 = 1024;
const M_UV: u32 = 2048;
const M_SCROLL: u32 = 4096;
const M_FRAMES: u32 = 8192;
const M_SHADE: u32 = 16384;
const M_WATER: u32 = 32768;
const FLAG_TEXTURED: u32 = 1;
const FLAG_MAT_ROUGH: u32 = 128;
/// The material's baked shade (darkness and `M_SHADE`'s map) goes into the G-buffer's indirect light byte.
const FLAG_SHADE_FULL: u32 = 256;
const FLAG_DOTS: u32 = 512;
const MAPS: usize = 9;
const IDENTITY_UV: [[f32; 3]; 2] = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0]];

/// What PS_DeferredTextured writes for an F0.
fn f0enc(f0: f32) -> f32 {
    (1.0 - (1.0 - f0.clamp(0.0, 1.0)).sqrt()).sqrt()
}

/// A part's record (`cbuffer Material`): the look of `pass.rs` `look_of`, then where its pictures are in the table, then
/// the part's own colour, cutoff, gloss and F0 (`gpass.rs` `submesh_constants`).
fn record_of(sub: &Submesh, x: Option<&MaterialExtra>, tangents: bool, weights: bool, baked: bool, at: impl Fn(u32) -> Option<u32>) -> [u32; MATERIAL_RECORD / 4] {
    let mut r = [0u32; MATERIAL_RECORD / 4];
    let mut maps = [None; MAPS];
    let mut t0 = sub.texture;
    let mut sflags = 0;
    if baked || x.is_some_and(|x| x.shade.is_some()) {
        sflags |= FLAG_SHADE_FULL;
    }
    if let Some(x) = x {
        let mut flags = 0u32;
        let mut rough = sub.rough;
        let (mut rough2, mut rel1, mut rel2) = (0.0f32, [0.0f32; 4], [0.0f32; 4]);
        let mut uv = [IDENTITY_UV; 2];
        let mut put = |flags: &mut u32, slot: usize, t: Option<u32>, bit: u32| {
            if t.is_some() {
                maps[slot] = t;
                *flags |= bit;
            }
        };
        match x.blend.as_ref().filter(|_| weights) {
            Some(b) => {
                flags |= M_BLEND;
                t0 = b.base[0];
                put(&mut flags, 0, b.normal[0].filter(|_| tangents), M_NORMAL);
                put(&mut flags, 1, b.rough_metal[0], M_ROUGH);
                put(&mut flags, 4, b.base[1], M_BASE2);
                put(&mut flags, 5, b.normal[1].filter(|_| tangents), M_NORMAL2);
                put(&mut flags, 6, b.rough_metal[1], M_ROUGH2);
                let rel = |f: [f32; 4]| -> [f32; 4] { std::array::from_fn(|k| if sub.base[k] > 1e-4 { f[k] / sub.base[k] } else { 0.0 }) };
                (rough, rough2, rel1, rel2) = (b.rough[0], b.rough[1], rel(b.base_factor[0]), rel(b.base_factor[1]));
                put(&mut flags, 7, b.modulate, M_MASK);
                if b.uv.iter().any(Option::is_some) {
                    flags |= M_UV;
                    uv = b.uv.map(|t| t.map_or(IDENTITY_UV, |t| t.map(|r| r.map(|v| v as f32))));
                }
            }
            None => {
                put(&mut flags, 0, x.normal.filter(|_| tangents), M_NORMAL);
                put(&mut flags, 1, x.rough_metal, M_ROUGH);
            }
        }
        if x.emissive_factor.iter().any(|&f| f > 0.0) {
            flags |= M_GLOW;
            put(&mut flags, 2, x.emissive, M_GLOW_MAP);
        }
        let (mut detail_scale, mut detail_factor) = (0.0f32, 0.0f32);
        if let Some((t, scale, factor)) = x.detail {
            put(&mut flags, 3, Some(t), M_DETAIL);
            (detail_scale, detail_factor) = (scale, factor);
        }
        put(&mut flags, 8, x.shade, M_SHADE);
        if x.motion.scroll != [0.0; 2] {
            flags |= M_SCROLL;
        }
        if x.motion.frames[0] > 0.0 {
            flags |= M_FRAMES;
        }
        if x.layer == Layer::Water {
            flags |= M_WATER;
        }
        let mut f = |k: usize, v: &[f32]| v.iter().enumerate().for_each(|(i, v)| r[k + i] = v.to_bits());
        f(1, &[x.normal_scale, detail_scale, detail_factor]);
        f(4, &x.emissive_factor);
        f(7, &[rough]);
        f(8, &rel1);
        f(12, &rel2);
        f(16, &[rough2, sub.metal]);
        for (k, row) in uv.iter().flatten().enumerate() {
            f(20 + 4 * k, row);
        }
        f(36, &[x.motion.scroll[0], x.motion.scroll[1], x.motion.scroll2[0], x.motion.scroll2[1]]);
        f(40, &x.motion.frames);
        r[0] = flags;
        if crate::config::get().roughness.is_none() {
            sflags |= FLAG_MAT_ROUGH;
        }
    }
    if sub.layer == Layer::Glass {
        sflags |= FLAG_DOTS;
    }
    if t0.and_then(&at).is_some() {
        sflags |= FLAG_TEXTURED;
    }
    for (k, t) in std::iter::once(t0).chain(maps).enumerate() {
        r[44 + k] = t.and_then(&at).unwrap_or(0);
    }
    let metal = sub.metal.clamp(0.0, 1.0);
    let base_max = sub.base[..3].iter().copied().fold(0.0, f32::max).clamp(0.0, 1.0);
    let rough = crate::config::get().roughness.unwrap_or(sub.rough).clamp(0.0, 1.0);
    let base: [f32; 4] = std::array::from_fn(|k| if k < 3 { sub.base[k] * (1.0 - metal) } else { sub.base[k] });
    for (k, v) in base.into_iter().chain([sub.alpha_cutoff, 1.0 - rough, f0enc(0.04 + (base_max - 0.04) * metal)]).enumerate() {
        r[56 + k] = v.to_bits();
    }
    r[63] = sflags;
    r
}

// ---------------------------------------------------------------------------------------------------------------
// The way onto the card

fn bytes_of<T>(v: &[T]) -> &[u8] {
    // SAFETY: plain numbers.
    unsafe { std::slice::from_raw_parts(v.as_ptr().cast(), size_of_val(v)) }
}

const STAGE: u64 = 32 << 20;

/// Our copy queue, its list and 32 MB to go through: filled, sent and waited for, again and again, on our own thread.
pub(crate) struct Copier {
    queue: ID3D12CommandQueue,
    allocator: ID3D12CommandAllocator,
    list: ID3D12GraphicsCommandList,
    fence: ID3D12Fence,
    sent: u64,
    stage: Upload,
    at: u64,
}

impl Copier {
    pub(crate) fn new(device: &ID3D12Device) -> Result<Copier> {
        // SAFETY: plain object creation.
        unsafe {
            let kind = D3D12_COMMAND_LIST_TYPE_COPY;
            let queue = device.CreateCommandQueue(&D3D12_COMMAND_QUEUE_DESC { Type: kind, ..Default::default() })?;
            let allocator: ID3D12CommandAllocator = device.CreateCommandAllocator(kind)?;
            let list = device.CreateCommandList(0, kind, &allocator, None)?;
            Ok(Copier { queue, allocator, list, fence: device.CreateFence(0, D3D12_FENCE_FLAG_NONE)?, sent: 0, stage: upload(device, STAGE)?, at: 0 })
        }
    }

    fn send(&mut self) -> Result<()> {
        // SAFETY: our own list and queue; the wait is on our own thread.
        unsafe {
            self.list.Close()?;
            self.queue.ExecuteCommandLists(&[Some(windows::core::Interface::cast(&self.list)?)]);
            self.sent += 1;
            self.queue.Signal(&self.fence, self.sent)?;
            let started = std::time::Instant::now();
            while self.fence.GetCompletedValue() < self.sent {
                if started.elapsed().as_secs() > 20 {
                    return Err(windows::core::Error::new(windows::Win32::Foundation::E_FAIL, "the card doesn't finish our copies"));
                }
                std::thread::sleep(std::time::Duration::from_micros(500));
            }
            self.allocator.Reset()?;
            self.list.Reset(&self.allocator, None)?;
        }
        self.at = 0;
        Ok(())
    }

    /// Room for `n` bytes in the stage, at a multiple of 512.
    fn room(&mut self, n: u64) -> Result<u64> {
        let at = self.at.next_multiple_of(512);
        if at + n > STAGE {
            self.send()?;
            self.at = n;
            return Ok(0);
        }
        self.at = at + n;
        Ok(at)
    }

    fn bytes(&mut self, to: &ID3D12Resource, mut at: u64, mut b: &[u8]) -> Result<()> {
        while !b.is_empty() {
            let n = b.len().min((STAGE / 2) as usize);
            let from = self.room(n as u64)?;
            // SAFETY: room of our own; live buffers.
            unsafe {
                std::ptr::copy_nonoverlapping(b.as_ptr(), self.stage.p.add(from as usize), n);
                self.list.CopyBufferRegion(to, at, &self.stage.r, from, n as u64);
            }
            at += n as u64;
            b = &b[n..];
        }
        Ok(())
    }

    fn texture(&mut self, card: &Card, t: &crate::meshdraw::glb::Texture) -> Result<ID3D12Resource> {
        let mips = t.mips.len() as u32;
        let desc = D3D12_RESOURCE_DESC {
            Dimension: D3D12_RESOURCE_DIMENSION_TEXTURE2D,
            Width: u64::from(t.width),
            Height: t.height,
            DepthOrArraySize: 1,
            MipLevels: mips as u16,
            Format: texture_format(t.srgb, t.packing),
            SampleDesc: DXGI_SAMPLE_DESC { Count: 1, Quality: 0 },
            ..Default::default()
        };
        // COMMON: read and written without barriers, as each list may take it from there and gives it back so.
        let texture = committed(&card.device, D3D12_HEAP_TYPE_DEFAULT, &desc, D3D12_RESOURCE_STATE_COMMON)?;
        for (level, data) in t.mips.iter().enumerate() {
            let mut l = D3D12_PLACED_SUBRESOURCE_FOOTPRINT::default();
            let (mut rows, mut row, mut total) = (0u32, 0u64, 0u64);
            // SAFETY: out values of ours.
            unsafe { card.device.GetCopyableFootprints(&desc, level as u32, 1, 0, Some(&mut l), Some(&mut rows), Some(&mut row), Some(&mut total)) };
            let (pitch, row) = (l.Footprint.RowPitch as usize, row as usize);
            if data.len() < rows as usize * row {
                return Err(windows::core::Error::new(windows::Win32::Foundation::E_INVALIDARG, "a picture is shorter than its size"));
            }
            // The biggest picture (4096 a side, 4 bytes a pixel) is 64 MB: it goes in bands of rows.
            let unit = if matches!(t.packing, Packing::Rgba8) { 1 } else { 4 };
            let band = ((STAGE / 2) as usize / pitch).max(1);
            let mut y = 0usize;
            while y < rows as usize {
                let n = band.min(rows as usize - y);
                let from = self.room((n * pitch) as u64)?;
                let mut part = l;
                part.Offset = from;
                part.Footprint.Height = (n * unit) as u32;
                let dst = D3D12_TEXTURE_COPY_LOCATION { pResource: ManuallyDrop::new(Some(texture.clone())), Type: D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, Anonymous: D3D12_TEXTURE_COPY_LOCATION_0 { SubresourceIndex: level as u32 } };
                let src = D3D12_TEXTURE_COPY_LOCATION { pResource: ManuallyDrop::new(Some(self.stage.r.clone())), Type: D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, Anonymous: D3D12_TEXTURE_COPY_LOCATION_0 { PlacedFootprint: part } };
                // SAFETY: room of our own; live resources; footprints the device gave, cut to whole rows.
                unsafe {
                    for i in 0..n {
                        std::ptr::copy_nonoverlapping(data[(y + i) * row..].as_ptr(), self.stage.p.add(from as usize + i * pitch), row);
                    }
                    self.list.CopyTextureRegion(&dst, 0, (y * unit) as u32, 0, &src, None);
                }
                drop((ManuallyDrop::into_inner(dst.pResource), ManuallyDrop::into_inner(src.pResource)));
                y += n;
            }
        }
        Ok(texture)
    }

    /// Puts a whole mesh on the card and waits for it.
    pub(crate) fn mesh(&mut self, card: &Card, mesh: &Arc<Mesh>) -> Result<GpuMesh> {
        let rig = mesh.rig.as_ref();
        if rig.is_some_and(|r| r.joints.len() != mesh.vertices.len() || r.weights.len() != mesh.vertices.len()) {
            return Err(windows::core::Error::new(windows::Win32::Foundation::E_INVALIDARG, "a person whose vertices have no joints"));
        }
        // The host buffers built during the upload and the GpuMesh CPU metadata are extra beyond the mesh itself:
        // verify both peaks fit the shared budget before any of them is allocated.
        let (temp_peak, meta_peak) = upload_peak_bytes(mesh);
        let budget = crate::config::get().budget() << 20;
        let used = crate::meshdraw::memory_used();
        if used.saturating_add(temp_peak.max(meta_peak)) > budget {
            return Err(windows::core::Error::new(
                windows::Win32::Foundation::E_OUTOFMEMORY,
                "the mesh does not fit the map memory budget",
            ));
        }
        let records_count = mesh.submeshes.len().saturating_add(rig.map_or(0, |r| r.families.iter().map(Vec::len).sum()));
        let mut m = Coming(Vec::with_capacity(mesh.textures.len()));
        for t in &mesh.textures {
            // Another cell of the map brought this picture.
            if let Some(there) = meshdraw::chunks::reuse(t.share.as_ref()) {
                m.0.push(there);
                continue;
            }
            let slot = card.place()?;
            let texture = match self.texture(card, t) {
                Ok(x) => x,
                Err(e) => {
                    FREE.lock().unwrap_or_else(|e| e.into_inner()).push(slot);
                    return Err(e);
                }
            };
            let view = texture_view(texture_format(t.srgb, t.packing), t.mips.len() as u32);
            // SAFETY: a place of our table nothing on the card reads now; a live texture.
            unsafe { card.device.CreateShaderResourceView(&texture, Some(&view), D3D12_CPU_DESCRIPTOR_HANDLE { ptr: card.cpu + slot as usize * card.step }) };
            meshdraw::chunks::placed(t.share.as_ref(), &texture, slot);
            m.0.push((texture, slot));
        }
        let (tangents, weights) = (!mesh.tangents.is_empty(), !mesh.blend_weights.is_empty());
        let baked = !mesh.darkness.is_empty();
        let mut records: Vec<[u32; MATERIAL_RECORD / 4]> = Vec::with_capacity(records_count);
        records.extend(mesh.submeshes.iter().enumerate().map(|(i, s)| record_of(s, mesh.materials.get(i), tangents, weights, baked, |t| m.0.get(t as usize).map(|t| t.1))));
        for s in rig.iter().flat_map(|r| &r.families) {
            // Another skin has a picture of its own, and the maps that go with the first one's don't fit it.
            records.extend(s.iter().zip(&mesh.submeshes).enumerate().map(|(i, (s, first))| {
                record_of(s, mesh.materials.get(i).filter(|_| s.texture == first.texture), tangents, weights, baked, |t| m.0.get(t as usize).map(|t| t.1))
            }));
        }
        let extra = extra_stream(mesh).unwrap_or_default();
        let (v, x) = (bytes_of(&mesh.vertices), bytes_of(&mesh.indices));
        let at_extra = (v.len() as u64).next_multiple_of(256);
        let at_index = at_extra + (extra.len() as u64).next_multiple_of(256);
        let at_records = at_index + (x.len() as u64).next_multiple_of(256);
        let all = buffer(&card.device, D3D12_HEAP_TYPE_DEFAULT, at_records + size_of_val(records.as_slice()) as u64)?;
        self.bytes(&all, 0, v)?;
        self.bytes(&all, at_extra, &extra)?;
        self.bytes(&all, at_index, x)?;
        self.bytes(&all, at_records, bytes_of(&records))?;
        self.send()?;
        let (extra_len, extra_empty) = (extra.len() as u32, extra.is_empty());
        drop(extra);
        drop(records);
        // Re-check the metadata allocation after the temporary host buffers are gone.
        if crate::meshdraw::memory_used().saturating_add(meta_peak) > budget {
            return Err(windows::core::Error::new(
                windows::Win32::Foundation::E_OUTOFMEMORY,
                "the mesh metadata does not fit the map memory budget",
            ));
        }
        // SAFETY: a live buffer.
        let va = unsafe { all.GetGPUVirtualAddress() };
        let kinds: Vec<Option<Kind>> = mesh.submeshes.iter().map(kind_of).collect();
        let mut many = [0; KINDS];
        kinds.iter().flatten().for_each(|k| many[*k as usize] += 1);
        let gpu = GpuMesh {
            id: GPU_IDS.fetch_add(1, Relaxed),
            vertices: D3D12_VERTEX_BUFFER_VIEW { BufferLocation: va, SizeInBytes: v.len() as u32, StrideInBytes: size_of::<Vertex>() as u32 },
            extra: if extra_empty { card.zero_view } else { D3D12_VERTEX_BUFFER_VIEW { BufferLocation: va + at_extra, SizeInBytes: extra_len, StrideInBytes: if rig.is_some() { PERSON_STRIDE } else { EXTRA_STRIDE } as u32 } },
            indices: D3D12_INDEX_BUFFER_VIEW { BufferLocation: va + at_index, SizeInBytes: x.len() as u32, Format: DXGI_FORMAT_R32_UINT },
            records: va + at_records,
            buffer: all,
            textures: std::mem::take(&mut m.0),
            submeshes: mesh.submeshes.clone(),
            kinds,
            many,
            parts: Table::of(&mesh.submeshes),
            rigged: rig.map(|r| Rigged { cpu: Arc::clone(mesh), kinds: r.families.iter().map(|f| f.iter().map(|s| person_kind(s, &mesh.textures)).collect()).collect() }),
            bbox: mesh.bbox,
            bytes: mesh.gpu_bytes(),
        };
        let (gpu_unshared, shared_gpu) = if rig.is_some() {
            (0u64, Vec::new())
        } else {
            let count = mesh.textures.iter().filter(|t| t.share.is_some()).count();
            let mut shared = Vec::with_capacity(count);
            let mut sum = 0u64;
            for (i, t) in mesh.textures.iter().enumerate() {
                if let Some(share) = &t.share {
                    let charge = t.gpu_bytes_at(i);
                    sum = sum.saturating_add(charge);
                    shared.push((share.0, charge));
                }
            }
            (mesh.gpu_bytes().saturating_sub(sum), shared)
        };
        register_held(&gpu, mesh, gpu_unshared, shared_gpu);
        Ok(gpu)
    }
}

/// Pictures of a mesh that is not all there yet: given back if it never is.
struct Coming(Vec<(ID3D12Resource, u32)>);
impl Drop for Coming {
    fn drop(&mut self) {
        let mut free = FREE.lock().unwrap_or_else(|e| e.into_inner());
        for (t, slot) in &self.0 {
            if meshdraw::chunks::last_user(t) {
                free.push(*slot);
            }
        }
    }
}

/// Brings the card in line with what is loaded: new meshes on, gone ones off. What a sent list may still read is kept
/// by draw.rs and dropped there.
pub(crate) fn round(card: &Card, copier: &mut Copier) {
    let want = meshdraw::all();
    let mut gone = Vec::new();
    {
        let mut on = MESHES.lock().unwrap_or_else(|e| e.into_inner());
        let on = on.get_or_insert_with(HashMap::new);
        on.retain(|k, m| {
            let keep = want.iter().any(|(w, _)| w == k);
            if !keep {
                gone.push(m.clone());
            }
            keep
        });
    }
    drop(gone);
    for (k, cpu) in want {
        if MESHES.lock().unwrap_or_else(|e| e.into_inner()).as_ref().is_some_and(|m| m.contains_key(&k)) || BAD.lock().unwrap_or_else(|e| e.into_inner()).contains(&k) {
            continue;
        }
        let started = std::time::Instant::now();
        match copier.mesh(card, &cpu) {
            Ok(m) => {
                if let Some(r) = cpu.rig.as_ref() {
                    say!("mesh {} on the card: a person, {} joints, {} moves, {} parts, {} skins, a face of {} shapes, {:.2} s", k.0, r.joint_count(), r.seqs.len(), m.submeshes.len(), r.families.len(), r.face.as_ref().map_or(0, |f| f.shapes), started.elapsed().as_secs_f32());
                } else if k != meshdraw::CUBE {
                    say!("mesh {} on the card: {} solid parts, {} with holes, {} decals, {} stains, {:.2} s", k.0, m.many[0], m.many[1], m.many[2], m.many[3], started.elapsed().as_secs_f32());
                }
                MESHES.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(HashMap::new).insert(k, Arc::new(m));
                meshdraw::on_card(k, true);
            }
            Err(e) => {
                say!("mesh {} can't be put on the card: {e}", k.0);
                BAD.lock().unwrap_or_else(|e| e.into_inner()).push(k);
                meshdraw::on_card(k, false);
                // A list of ours that failed halfway is not used again.
                match Copier::new(&card.device) {
                    Ok(c) => *copier = c,
                    Err(e) => crate::off(&format!("no copy queue ({e})")),
                }
            }
        }
    }
    BYTES.store(MESHES.lock().unwrap_or_else(|e| e.into_inner()).as_ref().map_or(0, |m| m.values().map(|m| m.bytes).sum()), Relaxed);
}

static BAD: Mutex<Vec<Key>> = Mutex::new(Vec::new());

/// A mesh whose put on the card failed: it will not become pending again until its key is gone/recreated.
pub(crate) fn bad(k: Key) -> bool {
    BAD.lock().unwrap_or_else(|e| e.into_inner()).contains(&k)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn upload_peak_covers_records_extra_and_metadata() {
        let mut mesh = Mesh::cube();
        let (temp, meta) = upload_peak_bytes(&mesh);
        let records = (mesh.submeshes.len() * MATERIAL_RECORD) as u64;
        assert_eq!(temp, records);
        assert!(meta >= size_of::<GpuMesh>() as u64);
        // A non-zero part creates Table entries: the metadata estimate must include them.
        mesh.submeshes[0].part = 1;
        mesh.submeshes[1].part = 2;
        let (_, meta_table) = upload_peak_bytes(&mesh);
        assert!(meta_table > meta);
        let table = Table::of(&mesh.submeshes);
        assert!(table_upper(&mesh) >= table_bytes(&table));
        // The extra vertex stream is part of the temporary host peak.
        mesh.tangents = vec![[0.0; 4]; 3];
        let (temp_extra, _) = upload_peak_bytes(&mesh);
        assert_eq!(temp_extra, records + (mesh.vertices.len() * EXTRA_STRIDE) as u64);
    }

    #[test]
    fn weights_always_make_one() {
        for w in [[1.0, 0.0, 0.0, 0.0], [0.25; 4], [1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0, 0.0], [0.7, 0.2, 0.09, 0.01], [2.0, 1.0, 1.0, 0.5], [0.0; 4], [f32::NAN, 0.5, 0.0, 0.5], [-1.0, 0.0, 0.0, 1.0], [1e30, 1e30, 1e38, 3e38]] {
            assert_eq!(whole(w).iter().map(|&q| u32::from(q)).sum::<u32>(), 65535, "{w:?}");
        }
        assert_eq!(whole([0.0, 1.0, 0.0, 0.0]), [0, 65535, 0, 0]);
    }
}
