//! The draw bridge, Vodka's side (protocol 1.1; design in `vodkadraw\BRIDGE.md`, mod side in
//! `vodka_draw_bridge.h`).
//!
//! A mod in this process (Sandbox.asi) finds the block through the exe's export `VodkaDrawBridgeV1`
//! (`apps/larp/src/drawbridge_export.rs`) and writes a list of meshes and their places in the world, once per game
//! tick. At the title's upscaler dispatch, on the thread that records it, [`crate::meshdraw`] takes the list made
//! for the tick that frame shows and draws it with the title's own camera (the read frame generation uses).
//!
//! Vodka never follows a pointer the mod wrote: only counts, ids, floats and a relative file name, each checked.
//! Nothing here is networked: the block is plain memory of this process; no other process can open it.
//!
//! The block is made on the first call of the export (heap, zeroed, 1,311,232 bytes), not in the exe's image, so
//! a run with no mod costs nothing but this file's code. Without a block [`frame`] is `None` at once.

use std::sync::OnceLock;

use crate::meshdraw::skin::{MOST_SHAPES, Pose};
use std::sync::atomic::{AtomicU16, AtomicU32, AtomicU64, AtomicUsize, Ordering::*, fence};

pub const MAGIC: u32 = 0x4244_4B56; // "VKDB"
pub const MAJOR: u16 = 1;
/// 1.1: parts of a mesh ([`item_flags::SPLIT`], [`item_flags::PART`]) and a map's lights ([`item_flags::LIGHT`]). No
/// size or offset changed: a 1.0 mod never sets the new bits and is drawn exactly as before, and a 1.1 mod sets them
/// only when it sees minor 1 and the matching flag of [`vodka_flags`].
pub const MINOR: u16 = 1;
pub const SLOTS: usize = 4;
pub const MAX_ITEMS: usize = 4096;
pub const MAX_MESHES: usize = 1024;
pub const NAME_BYTES: usize = 192;
pub const NO_SLOT: u32 = u32::MAX;
/// Mesh 0: Vodka's own 1 m cube with coloured faces, always READY with generation 0.
pub const BUILTIN_CUBE: u16 = 0;

pub mod mesh_state {
    pub const FREE: u32 = 0;
    pub const REQUESTED: u32 = 1;
    pub const LOADING: u32 = 2;
    pub const READY: u32 = 3;
    pub const FAILED: u32 = 4;
    pub const RELEASE: u32 = 5;
}
pub mod item_flags {
    pub const MOVING: u32 = 1 << 0;
    pub const NO_DEPTH_TEST: u32 = 1 << 1;
    pub const HIDDEN: u32 = 1 << 2;
    /// A map with parts: the whole mesh, but not the parts that have a [`PART`] item of their own in the same list.
    pub const SPLIT: u32 = 1 << 3;
    /// One part of the mesh alone (`Item::part`, `Item::variant`), at the item's matrix (the map's matrix x how the
    /// part stands now). With [`HIDDEN`]: that part is not drawn at all.
    pub const PART: u32 = 1 << 4;
    /// No mesh is drawn: the map's own lights (`crate::meshdraw::lights`). Part 0: the lights of the mesh's lights file
    /// are lit by Vodka, at the item's matrix, `key` the strength (f32 bits), `tint` a colour. Part n: line n - 1 of that
    /// file alone, with these values instead; with [`HIDDEN`] it is off.
    pub const LIGHT: u32 = 1 << 5;
    pub const VARIANT_SHIFT: u32 = 8;
    pub const PART_SHIFT: u32 = 16;
    /// A mesh with a skeleton; the next item is its POSE (same key). Only sent to a Vodka with PEOPLE_OK.
    pub const PERSON: u32 = 1 << 6;
    /// Not a thing to draw: the matrix words are the pose of the PERSON just before ([`crate::meshdraw::skin::Pose`]).
    pub const POSE: u32 = 1 << 7;
    /// In bits 8-15 of a POSE item that comes after the first one (which has 0 there): how strong the shapes of the face
    /// are, 48 bytes of 0..=255, bits 16-31 the first one's number. Only sent to a drawer with FACES_OK. (1 there is
    /// taken: the joints of limp bodies in our changed Vodka, which this drawer does not know.)
    pub const POSE_FACE: u32 = 2;
}
/// The most different parts of one list (the mod sends the nearest first; the rest are left at rest).
pub const MAX_PART_ITEMS: usize = 1024;
/// Part ids are 1..=this (0: not a part).
pub const MAX_PART: u16 = 4095;
pub mod vodka_flags {
    pub const CAMERA_OK: u32 = 1 << 0;
    pub const DRAWING: u32 = 1 << 1;
    pub const UPSCALER_SEEN: u32 = 1 << 2;
    pub const TICKS_OK: u32 = 1 << 3;
    pub const LOADER_OK: u32 = 1 << 4;
    /// This Vodka draws parts (from protocol 1.1 on; not with `parts = off`).
    pub const PARTS_OK: u32 = 1 << 5;
    /// This Vodka lights a map from its lights file by itself, and could in the last seconds: the mod needs no lamps of
    /// the game's then. Taken back when the light pass cannot run.
    pub const LIGHTS_OK: u32 = 1 << 6;
    /// PERSON and POSE items are drawn (`people = on`).
    pub const PEOPLE_OK: u32 = 1 << 7;
    /// A PERSON's face moves (`item_flags::POSE_FACE`; 1 << 8 and 1 << 9 are screens and limp bodies elsewhere).
    pub const FACES_OK: u32 = 1 << 10;
}
/// `vodka_error` values (the last refusal; also logged once each).
pub mod refusal {
    pub const TORN: u32 = 1; // the slot changed while copied, twice
    pub const COUNT: u32 = 2; // count above MAX_ITEMS
    pub const BAD_ITEM: u32 = 3; // a matrix not finite or out of range, or an unknown mesh
    pub const NO_CAMERA: u32 = 4; // the viewport record did not match the dispatch
    pub const STALE: u32 = 5; // heartbeat older than STALE_MS
    pub const NAME: u32 = 6; // a mesh name outside the rules
    pub const TARGETS: u32 = 7; // colour / depth / motion vectors cannot be drawn into (see vodka.log)
}
/// `MeshEntry::error` values, why a mesh is FAILED.
pub mod mesh_error {
    pub const NAME: u32 = 1; // outside `name_ok`
    pub const NOT_FOUND: u32 = 2; // no such file in the mesh folder
    pub const BAD_FILE: u32 = 3; // the file failed a check (the first failed check is in vodka.log)
    pub const BUDGET: u32 = 4; // over the extra-mesh memory budget, or the card over its own
    pub const TOO_BIG: u32 = 5; // above a size limit
    pub const NO_FOLDER: u32 = 6; // no mesh folder configured
}

/// Every field written by one side only (see the C header for which). All atomics, so both sides may touch the
/// memory at once without undefined behaviour; Relaxed loads are plain moves on x64.
#[repr(C)]
pub struct Header {
    pub magic: AtomicU32,
    pub major: AtomicU16,
    pub minor: AtomicU16,
    pub header_bytes: AtomicU32,
    pub item_bytes: AtomicU32,
    pub mesh_bytes: AtomicU32,
    pub slot_count: AtomicU32,
    pub max_items: AtomicU32,
    pub max_meshes: AtomicU32,
    pub game_tick_addr: AtomicU64,
    pub vodka_flags: AtomicU32,
    pub vodka_error: AtomicU32,
    pub render_tick: AtomicU32,
    pub drawn_items: AtomicU32,
    pub picked_tick: AtomicU32,
    pub frames_drawn: AtomicU32,
    pub client_claim: AtomicU32,
    pub client_version: AtomicU32,
    pub client_enable: AtomicU32,
    pub latest_slot: AtomicU32,
    pub client_heartbeat_ms: AtomicU64,
    pub mesh_requests: AtomicU32,
    pub reserved0: AtomicU32,
    pub reserved: [AtomicU32; 40],
}

#[repr(C)]
pub struct MeshEntry {
    pub state: AtomicU32,
    pub generation: AtomicU16,
    pub reserved0: AtomicU16,
    pub error: AtomicU32,
    pub radius: AtomicU32, // f32 bits
    pub center: [AtomicU32; 3],
    pub triangles: AtomicU32,
    /// Bounding box in mesh space (GTA axes, metres), f32 bits: the mod stands a mesh on the ground with
    /// `-bbox_min[2]`.
    pub bbox_min: [AtomicU32; 3],
    pub bbox_max: [AtomicU32; 3],
    pub reserved: [AtomicU32; 2],
    pub name: [AtomicU32; NAME_BYTES / 4], // UTF-8 bytes, little-endian words
}

#[repr(C)]
pub struct SlotHeader {
    pub seq: AtomicU32,
    pub count: AtomicU32,
    pub game_tick: AtomicU32,
    pub flags: AtomicU32,
    pub written_ms: AtomicU64,
    pub reserved: [AtomicU32; 10],
}

/// One item as sixteen words: mesh | generation << 16, flags, key, tint, then m[4][3] as f32 bits.
#[repr(C)]
pub struct Slot {
    pub h: SlotHeader,
    pub items: [[AtomicU32; 16]; MAX_ITEMS],
}

#[repr(C, align(64))]
pub struct Bridge {
    pub header: Header,
    pub meshes: [MeshEntry; MAX_MESHES],
    pub slots: [Slot; SLOTS],
}

const _: () = {
    assert!(size_of::<Header>() == 256);
    assert!(size_of::<MeshEntry>() == 256);
    assert!(size_of::<SlotHeader>() == 64);
    assert!(size_of::<Slot>() == 262_208);
    assert!(std::mem::offset_of!(Header, game_tick_addr) == 32);
    assert!(std::mem::offset_of!(Header, client_claim) == 64);
    assert!(std::mem::offset_of!(Header, client_heartbeat_ms) == 80);
    assert!(std::mem::offset_of!(MeshEntry, bbox_min) == 32);
    assert!(std::mem::offset_of!(MeshEntry, bbox_max) == 44);
    assert!(std::mem::offset_of!(MeshEntry, name) == 64);
    assert!(std::mem::offset_of!(Bridge, meshes) == 256);
    assert!(std::mem::offset_of!(Bridge, slots) == 262_400);
    assert!(size_of::<Bridge>() == 1_311_232);
};

/// The block's address once made (0 before; never freed: a mod may hold it until the process ends).
static BLOCK: AtomicUsize = AtomicUsize::new(0);

/// A new block, zeroed (every field is an atomic, for which all-zero is a valid value), its header filled in.
fn make() -> &'static Bridge {
    let layout = std::alloc::Layout::new::<Bridge>();
    // SAFETY: a non-zero-sized layout; the zeroed memory is a valid `Bridge` (atomics only); leaked on purpose.
    let b = unsafe {
        let p = std::alloc::alloc_zeroed(layout).cast::<Bridge>();
        if p.is_null() {
            std::alloc::handle_alloc_error(layout);
        }
        &*p
    };
    let h = &b.header;
    h.major.store(MAJOR, Relaxed);
    h.minor.store(MINOR, Relaxed);
    h.header_bytes.store(256, Relaxed);
    h.item_bytes.store(64, Relaxed);
    h.mesh_bytes.store(256, Relaxed);
    h.slot_count.store(SLOTS as u32, Relaxed);
    h.max_items.store(MAX_ITEMS as u32, Relaxed);
    h.max_meshes.store(MAX_MESHES as u32, Relaxed);
    h.latest_slot.store(NO_SLOT, Relaxed);
    h.game_tick_addr.store(GAME_TICK.load(Relaxed), Relaxed);
    h.vodka_flags.fetch_or(vodka_flags::PARTS_OK, Relaxed);
    if GAME_TICK.load(Relaxed) != 0 {
        h.vodka_flags.fetch_or(vodka_flags::TICKS_OK, Relaxed);
    }
    let cube = &b.meshes[BUILTIN_CUBE as usize];
    for k in 0..3 {
        cube.bbox_min[k].store((-0.5f32).to_bits(), Relaxed);
        cube.bbox_max[k].store(0.5f32.to_bits(), Relaxed);
    }
    cube.radius.store(0.866f32.to_bits(), Relaxed);
    cube.triangles.store(12, Relaxed);
    cube.state.store(mesh_state::READY, Relaxed);
    // The magic last: a reader that sees it sees the rest.
    h.magic.store(MAGIC, Release);
    b
}

/// The block if a mod has asked for it (else `None`: nothing to draw, nothing to load).
pub fn bridge() -> Option<&'static Bridge> {
    let at = BLOCK.load(Acquire);
    // SAFETY: set once from a leaked `&'static Bridge`.
    (at != 0).then(|| unsafe { &*(at as *const Bridge) })
}

/// Whether the export hands the block out: not with `LARP_DRAW_BRIDGE=0` or `LARP_MESHDRAW=0`.
fn allowed() -> bool {
    static ON: OnceLock<bool> = OnceLock::new();
    *ON.get_or_init(|| {
        let off = |name: &str| std::env::var(name).is_ok_and(|v| v.trim() == "0");
        !(off("LARP_DRAW_BRIDGE") || off("LARP_MESHDRAW"))
    })
}

/// What the export returns: the block (made on the first call), or null when switched off (then a mod sees
/// "no bridge" and keeps its old ways).
pub fn block() -> *const std::ffi::c_void {
    if !allowed() {
        return std::ptr::null();
    }
    static MADE: OnceLock<usize> = OnceLock::new();
    let at = *MADE.get_or_init(|| {
        let b = make() as *const Bridge as usize;
        BLOCK.store(b, Release);
        say!("a mod opened the draw bridge (protocol {MAJOR}.{MINOR}, local drawing only)");
        b
    });
    at as *const std::ffi::c_void
}

/// The two counters the title itself chooses between (`larp_game::hooks::WatchedRings`, 1.0.2.1:
/// live `title+0xABC_E29C`, snapshot pointer `title+0xABC_E2A8`): the game thread's tick, and the tick the
/// render side is drawing. Called from apps/larp once the title is mapped.
static SNAPSHOT_PTR: AtomicU64 = AtomicU64::new(0);
static GAME_TICK: AtomicU64 = AtomicU64::new(0);
pub fn set_ticks(live_counter: usize, snapshot_counter: usize) {
    SNAPSHOT_PTR.store(snapshot_counter as u64, Release);
    GAME_TICK.store(live_counter as u64, Release);
    if let Some(b) = bridge() {
        b.header.game_tick_addr.store(live_counter as u64, Release);
        b.header.vodka_flags.fetch_or(vodka_flags::TICKS_OK, Relaxed);
    }
}

/// The tick of the frame the calling (render) thread records.
pub fn render_tick() -> Option<u32> {
    let at = SNAPSHOT_PTR.load(Acquire) as usize;
    if at == 0 {
        return None;
    }
    // SAFETY: a global of the title's image holding a pointer to its render-side counter (rings.rs reads it the
    // same way).
    let p = unsafe { (at as *const usize).read_volatile() };
    // SAFETY: the title's own counter, alive while the title runs.
    (p != 0).then(|| unsafe { (p as *const u32).read_volatile() })
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Item {
    pub mesh: u16,
    pub generation: u16,
    pub flags: u32,
    pub key: u32,
    pub tint: u32,
    /// Rows: mesh X, Y, Z axes in the world, then the position. A point p of the mesh is at p * M (row vector),
    /// the convention of the title's camera matrix and of `dlssfg::View`.
    pub m: [[f32; 3]; 4],
    /// A PERSON's pose, from the POSE item after it (not in this item's own words).
    pub pose: Option<Pose>,
}

impl Item {
    /// The sixteen words of an item as the block holds them.
    pub fn from_words(w: &[u32; 16]) -> Item {
        let f = |k: usize| f32::from_bits(w[k]);
        Item {
            mesh: w[0] as u16,
            generation: (w[0] >> 16) as u16,
            flags: w[1],
            key: w[2],
            tint: w[3],
            m: std::array::from_fn(|r| std::array::from_fn(|c| f(4 + r * 3 + c))),
            pose: None,
        }
    }

    /// The part a [`item_flags::PART`] item names (0: none, a bad item).
    pub fn part(&self) -> u16 {
        (self.flags >> item_flags::PART_SHIFT) as u16
    }

    /// Its skin (0: the one in the scene).
    pub fn variant(&self) -> u8 {
        (self.flags >> item_flags::VARIANT_SHIFT) as u8
    }

    pub fn is(&self, flag: u32) -> bool {
        self.flags & flag != 0
    }

    pub fn to_words(&self) -> [u32; 16] {
        let mut w = [0u32; 16];
        w[0] = u32::from(self.mesh) | u32::from(self.generation) << 16;
        w[1] = self.flags;
        w[2] = self.key;
        w[3] = self.tint;
        for r in 0..4 {
            for c in 0..3 {
                w[4 + r * 3 + c] = self.m[r][c].to_bits();
            }
        }
        w
    }
}

/// The strengths of a face's shapes, by the key of its PERSON.
pub type FaceNow = (u32, [u8; MOST_SHAPES]);

pub struct Frame {
    pub game_tick: u32,
    pub tick_valid: bool,
    pub items: Vec<Item>,
    pub faces: Vec<FaceNow>,
    pub skipped: u32,
}

pub const STALE_MS: u64 = 10_000;
const MAX_COORD: f32 = 100_000.0;

pub(crate) fn now_ms() -> u64 {
    // SAFETY: no arguments.
    unsafe { windows::Win32::System::SystemInformation::GetTickCount64() }
}

/// Which slot to draw for the frame of `render_tick`: the one written for that tick; else the newest older one
/// (the game had no script tick for it); else the newest. Ticks compared with wrapping arithmetic.
pub fn pick(slots: &[(u32, bool, u32)], latest: u32, render_tick: Option<u32>) -> Option<usize> {
    // (game_tick, tick_valid, seq) per slot; seq 0 = never written.
    let written = |i: usize| slots[i].2 != 0 && slots[i].2 & 1 == 0;
    if let Some(rt) = render_tick {
        if let Some(i) = (0..slots.len()).find(|&i| written(i) && slots[i].1 && slots[i].0 == rt) {
            return Some(i);
        }
        let older = (0..slots.len())
            .filter(|&i| written(i) && slots[i].1 && (rt.wrapping_sub(slots[i].0) as i32) > 0)
            .min_by_key(|&i| rt.wrapping_sub(slots[i].0));
        if older.is_some() {
            return older;
        }
    }
    (latest != NO_SLOT && (latest as usize) < slots.len()).then_some(latest as usize).filter(|&i| written(i))
}

/// An item's matrix and flags are drawable (finite, inside 100 km, sane axis lengths, not hidden). The mesh is
/// checked separately ([`mesh_ready`]). A hidden part or light passes: it says that something is NOT drawn or lit, and
/// left out it would come back.
pub fn item_shape_ok(it: &Item) -> bool {
    if it.is(item_flags::PART) && !it.is(item_flags::LIGHT) && !(1..=MAX_PART).contains(&it.part()) {
        return false;
    }
    if it.is(item_flags::HIDDEN) && it.is(item_flags::PART | item_flags::LIGHT) {
        return true;
    }
    let finite = it.m.iter().flatten().all(|v| v.is_finite());
    let pos = it.m[3].iter().all(|v| v.abs() < MAX_COORD);
    let axes = it.m[..3].iter().all(|r| {
        let l = (r[0] * r[0] + r[1] * r[1] + r[2] * r[2]).sqrt();
        (1e-3..=1e3).contains(&l)
    });
    finite && pos && axes && it.flags & item_flags::HIDDEN == 0
}

/// The mesh an item names is READY and has the generation the item names (a reused entry can't draw the wrong
/// mesh).
pub fn mesh_ready(b: &Bridge, mesh: u16, generation: u16) -> bool {
    (mesh as usize) < MAX_MESHES && {
        let e = &b.meshes[mesh as usize];
        e.state.load(Acquire) == mesh_state::READY && e.generation.load(Relaxed) == generation
    }
}

/// The list for this frame, copied out and checked; None: nothing to draw (no block, no client, client off,
/// stale, torn).
pub fn frame(render_tick: Option<u32>) -> Option<Frame> {
    frame_at(bridge()?, render_tick, now_ms())
}

pub(crate) fn frame_at(b: &Bridge, render_tick: Option<u32>, now: u64) -> Option<Frame> {
    let h = &b.header;
    if h.client_claim.load(Acquire) == 0 || h.client_enable.load(Acquire) != 1 {
        return None;
    }
    if now.saturating_sub(h.client_heartbeat_ms.load(Relaxed)) > STALE_MS {
        h.vodka_error.store(refusal::STALE, Relaxed);
        return None;
    }
    for _attempt in 0..2 {
        let marks: Vec<(u32, bool, u32)> = b
            .slots
            .iter()
            .map(|s| (s.h.game_tick.load(Relaxed), s.h.flags.load(Relaxed) & 1 != 0, s.h.seq.load(Acquire)))
            .collect();
        let i = pick(&marks, h.latest_slot.load(Acquire), render_tick)?;
        let s = &b.slots[i];
        let seq = s.h.seq.load(Acquire);
        if seq & 1 != 0 {
            continue;
        }
        let count = s.h.count.load(Relaxed) as usize;
        if count > MAX_ITEMS {
            h.vodka_error.store(refusal::COUNT, Relaxed);
            return None;
        }
        let (game_tick, tick_valid) = (s.h.game_tick.load(Relaxed), s.h.flags.load(Relaxed) & 1 != 0);
        let mut items: Vec<Item> = Vec::with_capacity(count);
        let mut skipped = 0;
        let mut parts = 0;
        // The key of the PERSON just before, and whether it is drawn.
        let mut person: Option<(u32, bool)> = None;
        // The person whose pose was read just now: its face may follow.
        let mut posed: Option<u32> = None;
        let mut faces: Vec<FaceNow> = Vec::new();
        for w in &s.items[..count] {
            let w: [u32; 16] = std::array::from_fn(|k| w[k].load(Relaxed));
            let it = Item::from_words(&w);
            if it.flags & item_flags::POSE != 0 {
                let kind = it.flags >> item_flags::VARIANT_SHIFT & 0xFF;
                if kind != 0 {
                    let first = (it.flags >> item_flags::PART_SHIFT) as usize;
                    if kind == item_flags::POSE_FACE && posed == Some(it.key) && first < MOST_SHAPES {
                        if faces.last().is_none_or(|f| f.0 != it.key) {
                            faces.push((it.key, [0; MOST_SHAPES]));
                        }
                        let to = &mut faces.last_mut().expect("just there").1[first..];
                        to.iter_mut().zip(w[4..].iter().flat_map(|w| w.to_le_bytes())).for_each(|(a, b)| *a = b);
                    }
                    continue;
                }
                match (person.take(), items.last_mut()) {
                    (Some((key, true)), Some(who)) if key == it.key => {
                        who.pose = Some(Pose::from_words(&w[4..]));
                        posed = Some(key);
                    }
                    (Some((key, false)), _) if key == it.key => {} // counted with its person
                    _ => skipped += 1,
                }
                continue;
            }
            posed = None;
            if item_shape_ok(&it) && mesh_ready(b, it.mesh, it.generation) {
                if it.is(item_flags::PART) {
                    parts += 1;
                    // Over the limit: that part stays at rest in its map, never a hole.
                    if parts > MAX_PART_ITEMS {
                        skipped += 1;
                        continue;
                    }
                }
                items.push(it);
            } else {
                skipped += 1;
            }
            person = (it.flags & item_flags::PERSON != 0).then_some((it.key, items.last() == Some(&it)));
        }
        fence(Acquire);
        if s.h.seq.load(Relaxed) != seq {
            continue; // the mod wrote this slot while it was copied
        }
        if skipped != 0 {
            h.vodka_error.store(refusal::BAD_ITEM, Relaxed);
        }
        return Some(Frame { game_tick, tick_valid, items, faces, skipped });
    }
    h.vodka_error.store(refusal::TORN, Relaxed);
    None
}

/// A mesh name as the mod may give it: relative, plain characters, `.glb`, no way out of the mesh folder.
pub fn name_ok(name: &str) -> bool {
    !name.is_empty()
        && name.len() < NAME_BYTES
        && name.ends_with(".glb")
        && !name.starts_with('/')
        && !name.split('/').any(|part| part.is_empty() || part == "." || part == "..")
        && name.bytes().all(|b| b.is_ascii_alphanumeric() || b"_-./ ".contains(&b))
}

/// The name of mesh entry `i` as the mod wrote it (up to the first zero byte), if it is UTF-8.
pub fn entry_name(e: &MeshEntry) -> Option<String> {
    let mut bytes = Vec::with_capacity(NAME_BYTES);
    for w in &e.name {
        bytes.extend_from_slice(&w.load(Relaxed).to_le_bytes());
    }
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    bytes.truncate(end);
    String::from_utf8(bytes).ok()
}

/// What the loader does with the table (`crate::meshdraw` store): the entries the mod asked to load, then each
/// outcome; the entries the mod let go, then freed.
pub(crate) fn take_requests(b: &Bridge) -> Vec<(u16, u16, Option<String>)> {
    let mut out = Vec::new();
    for (i, e) in b.meshes.iter().enumerate().skip(1) {
        if e.state.compare_exchange(mesh_state::REQUESTED, mesh_state::LOADING, AcqRel, Relaxed).is_ok() {
            out.push((i as u16, e.generation.load(Relaxed), entry_name(e)));
        }
    }
    out
}

pub(crate) fn set_ready(b: &Bridge, id: u16, bbox: ([f32; 3], [f32; 3]), triangles: u32) {
    let e = &b.meshes[id as usize];
    let (lo, hi) = bbox;
    let center: [f32; 3] = std::array::from_fn(|k| (lo[k] + hi[k]) * 0.5);
    let half: [f32; 3] = std::array::from_fn(|k| (hi[k] - lo[k]) * 0.5);
    let radius = (half[0] * half[0] + half[1] * half[1] + half[2] * half[2]).sqrt();
    for k in 0..3 {
        e.bbox_min[k].store(lo[k].to_bits(), Relaxed);
        e.bbox_max[k].store(hi[k].to_bits(), Relaxed);
        e.center[k].store(center[k].to_bits(), Relaxed);
    }
    e.radius.store(radius.to_bits(), Relaxed);
    e.triangles.store(triangles, Relaxed);
    e.error.store(0, Relaxed);
    // Only from LOADING: if the mod let go meanwhile (it can't: RELEASE is from READY/FAILED only) nothing changes.
    let _ = e.state.compare_exchange(mesh_state::LOADING, mesh_state::READY, AcqRel, Relaxed);
}

pub(crate) fn set_failed(b: &Bridge, id: u16, error: u32) {
    let e = &b.meshes[id as usize];
    e.error.store(error, Relaxed);
    let _ = e.state.compare_exchange(mesh_state::LOADING, mesh_state::FAILED, AcqRel, Relaxed);
}

/// The entries the mod let go: each made FREE with its generation one higher (so items naming the old
/// generation are refused). Returns (id, old generation).
pub(crate) fn take_releases(b: &Bridge) -> Vec<(u16, u16)> {
    let mut out = Vec::new();
    for (i, e) in b.meshes.iter().enumerate().skip(1) {
        if e.state.load(Acquire) == mesh_state::RELEASE {
            let old = e.generation.load(Relaxed);
            e.generation.store(old.wrapping_add(1), Relaxed);
            e.error.store(0, Relaxed);
            e.state.store(mesh_state::FREE, Release);
            out.push((i as u16, old));
        }
    }
    out
}

/// Vodka's counters for the mod (and test T1): what was drawn for which tick.
pub(crate) fn note_drawn(b: &Bridge, render_tick: Option<u32>, picked_tick: u32, items: u32) {
    let h = &b.header;
    h.render_tick.store(render_tick.unwrap_or(0), Relaxed);
    h.picked_tick.store(picked_tick, Relaxed);
    h.drawn_items.store(items, Relaxed);
    h.frames_drawn.fetch_add(1, Relaxed);
    h.vodka_flags.fetch_or(vodka_flags::DRAWING | vodka_flags::CAMERA_OK | vodka_flags::UPSCALER_SEEN, Relaxed);
}

/// Whether Vodka can light a map by itself right now ([`vodka_flags::LIGHTS_OK`]).
pub(crate) fn set_lights_ok(b: &Bridge, ok: bool) {
    if ok {
        b.header.vodka_flags.fetch_or(vodka_flags::LIGHTS_OK, Relaxed);
    } else {
        b.header.vodka_flags.fetch_and(!vodka_flags::LIGHTS_OK, Relaxed);
    }
}

pub(crate) fn note_refusal(b: &Bridge, why: u32) {
    b.header.vodka_error.store(why, Relaxed);
}


#[cfg(test)]
mod tests {
    use super::*;

    /// A block with one list in it, and mesh 5 (generation 2) ready.
    fn block_with(items: &[[u32; 16]]) -> Box<Bridge> {
        // SAFETY: atomics only, for which zeros are values.
        let b: Box<Bridge> = unsafe { Box::new_zeroed().assume_init() };
        b.header.client_claim.store(1, Relaxed);
        b.header.client_enable.store(1, Relaxed);
        b.header.client_heartbeat_ms.store(1000, Relaxed);
        b.header.latest_slot.store(0, Relaxed);
        b.meshes[5].generation.store(2, Relaxed);
        b.meshes[5].state.store(mesh_state::READY, Relaxed);
        for (to, from) in b.slots[0].items.iter().zip(items) {
            to.iter().zip(from).for_each(|(a, b)| a.store(*b, Relaxed));
        }
        b.slots[0].h.count.store(items.len() as u32, Relaxed);
        b.slots[0].h.seq.store(2, Relaxed);
        b
    }

    fn item(flags: u32, key: u32) -> [u32; 16] {
        Item { mesh: 5, generation: 2, flags, key, tint: u32::MAX, m: [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0], [4.0, 5.0, 6.0]], pose: None }.to_words()
    }

    fn words(flags: u32, key: u32, w: [u32; 12]) -> [u32; 16] {
        let mut i = item(flags, key);
        i[4..].copy_from_slice(&w);
        i
    }

    #[test]
    fn a_person_gets_its_pose_and_its_face() {
        use item_flags::{PERSON, POSE, POSE_FACE};
        let pose = words(POSE, 9, [3 | 4 << 16, 1.5f32.to_bits(), 2.5f32.to_bits(), 0.25f32.to_bits(), 7 | 0x21 << 8, 0, 0, 0, 0, 0, 0, 0]);
        let face = |kind: u32, first: u32, key: u32| words(POSE | kind << 8 | first << 16, key, [0x0403_0201; 12]);
        let b = block_with(&[item(0, 8), item(PERSON, 9), pose, face(POSE_FACE, 48, 9), face(1, 0, 9), face(POSE_FACE, 9999, 9), face(POSE_FACE, 0, 8), item(PERSON, 10), item(0, 11), face(POSE_FACE, 0, 9)]);
        let f = frame_at(&b, None, 1000).unwrap();
        assert_eq!(f.items.iter().map(|i| i.key).collect::<Vec<_>>(), [8, 9, 10, 11]);
        assert_eq!(f.items[1].pose, Some(Pose { seq: [3, 4], time: [1.5, 2.5], mix: 0.25, skin: 7, groups: 0x21 }));
        // A person without a pose has none: it is not drawn.
        assert!(f.items[0].pose.is_none() && f.items[2].pose.is_none());
        // Only the face that came right after its person's pose, in its place; other kinds and other keys say nothing.
        assert_eq!(f.faces.len(), 1);
        assert_eq!(f.faces[0].0, 9);
        let want: Vec<u8> = [vec![0; 48], [1, 2, 3, 4].repeat(12), vec![0; MOST_SHAPES - 96]].concat();
        assert_eq!(f.faces[0].1.to_vec(), want);
        assert_eq!(f.skipped, 0);
    }

    #[test]
    fn a_list_of_an_older_mod_is_read_as_before() {
        let b = block_with(&[item(0, 1), item(item_flags::MOVING, 2)]);
        let f = frame_at(&b, None, 1000).unwrap();
        assert_eq!((f.items.len(), f.faces.len(), f.skipped), (2, 0, 0));
        assert!(f.items.iter().all(|i| i.pose.is_none()));
    }
}
