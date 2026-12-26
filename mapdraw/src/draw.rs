//! Which frame each recorded draw is of, and what is drawn in it.
//!
//! The game calls its upscaler once a frame, on its own thread, while it records the frame ([`at_dispatch`]): that gives
//! the frame its number, camera, jitter and list of things. The list Vodka records the call in is the frame's end. When
//! Vodka sends its lists in order, the G-buffer pass sent after the end of frame n - 1 is of frame n ([`mp_frame`]), in
//! whatever order the lists were recorded. Only then are the camera and the draws written, into memory the recorded
//! `ExecuteIndirect`s read; a recording that belongs to no known frame draws nothing.

use std::collections::{HashMap, VecDeque};
use std::ffi::{CStr, c_char, c_void};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering::*};
use std::sync::{Arc, Condvar, Mutex, MutexGuard, OnceLock};
use std::time::{Duration, Instant};

use windows::Win32::Graphics::Direct3D12::*;
use windows::Win32::Graphics::Dxgi::Common::DXGI_FORMAT;
use windows::core::Interface;

use crate::config;
use crate::drawbridge::{self, Item, item_flags};
use crate::gpu::{self, Arg, Card, GpuMesh, KINDS, Kind, MAP_KINDS, PersonArg};
use crate::meshdraw::maths::{self, M4};
use crate::meshdraw::glb::Vertex;
use crate::meshdraw::skin::{self, M34, MOST_FACES, MOST_PEOPLE, Pose};
use crate::meshdraw::{self, Key, parts};
use crate::title::{self, Camera};

/// The upscaler's input size, height << 32 | width; 0: nothing is looked at.
#[unsafe(no_mangle)]
static mp_size: AtomicU64 = AtomicU64::new(0);
/// Counters of hook.cpp: candidates, frame ends, passes without draws, sends, lists sent twice, lists.
#[unsafe(no_mangle)]
static mp_count: [AtomicU32; 8] = [const { AtomicU32::new(0) }; 8];

fn lock<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

/// What the game tells its upscaler.
pub(crate) struct Dispatch {
    pub(crate) jitter: [f32; 2],
    pub(crate) vectors_scale: [f32; 2],
    pub(crate) render: [u32; 2],
    pub(crate) upscale: [u32; 2],
    pub(crate) reset: bool,
    pub(crate) planes: [f32; 2],
    pub(crate) fov: f32,
}

struct Frame {
    id: u64,
    camera: Option<Camera>,
    world_to_clip: M4,
    render: [u32; 2],
    upscale: [u32; 2],
    vectors_scale: [f32; 2],
    jitter: [f32; 2],
    reset: bool,
    items: Arc<Vec<(Key, Item)>>,
    faces: Arc<Vec<drawbridge::FaceNow>>,
    /// The mod's list: the tick asked for and the one found.
    ticks: (Option<u32>, Option<u32>),
}

struct Frames {
    all: VecDeque<Arc<Frame>>,
    last: u64,
    at: Option<Instant>,
    /// Jitters of the last frames, newest last, and the length of their cycle once it repeated.
    jitters: VecDeque<[f32; 2]>,
    period: usize,
    /// A frame drawn with a guess: its number, camera and jitter, to be compared when its call comes.
    guessed: Option<(u64, Camera, [f32; 2])>,
    right: u32,
    wrong: u32,
}

static FRAMES: Mutex<Frames> = Mutex::new(Frames { all: VecDeque::new(), last: 0, at: None, jitters: VecDeque::new(), period: 0, guessed: None, right: 0, wrong: 0 });
static CAME: Condvar = Condvar::new();

#[derive(Default)]
struct Counts {
    dispatches: AtomicU32,
    bad_camera: AtomicU32,
    paired: AtomicU32,
    waited: AtomicU32,
    guessed: AtomicU32,
    late: AtomicU32,
    drawn: AtomicU32,
    no_slot: AtomicU32,
    small: AtomicU32,
    size: AtomicU32,
    triangles: AtomicU32,
    parts: AtomicU32,
    fill_us: AtomicU32,
    wait_us: AtomicU32,
    people: AtomicU32,
    people_us: AtomicU32,
}
static N: Counts = Counts {
    dispatches: AtomicU32::new(0), bad_camera: AtomicU32::new(0), paired: AtomicU32::new(0), waited: AtomicU32::new(0), guessed: AtomicU32::new(0), late: AtomicU32::new(0), drawn: AtomicU32::new(0),
    no_slot: AtomicU32::new(0), small: AtomicU32::new(0), size: AtomicU32::new(0), triangles: AtomicU32::new(0), parts: AtomicU32::new(0), fill_us: AtomicU32::new(0), wait_us: AtomicU32::new(0), people: AtomicU32::new(0), people_us: AtomicU32::new(0),
};

/// World to clip for a camera, if it is one: finite, its axes of length one and at right angles, and near, far and field
/// of view those the upscaler was told. (`dlssfg.rs` `View::of_parts` of our changed Vodka.)
fn view(c: &Camera, planes: [f32; 2], fov_told: f32, inverted: bool) -> Option<M4> {
    let m = c.matrix;
    let axis = |i: usize| [f64::from(m[i][0]), f64::from(m[i][1]), f64::from(m[i][2])];
    let (right, up, back, at) = (axis(0), axis(1), axis(2), axis(3));
    let dot = |a: [f64; 3], b: [f64; 3]| a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    if ![right, up, back, at].iter().flatten().all(|v| v.is_finite()) {
        return None;
    }
    let unit = |a: [f64; 3]| (dot(a, a) - 1.0).abs() < 0.02;
    let square = |a: [f64; 3], b: [f64; 3]| dot(a, b).abs() < 0.02;
    if !(unit(right) && unit(up) && unit(back) && square(right, up) && square(up, back) && square(back, right)) {
        return None;
    }
    let (near, far) = (f64::from(c.near.min(c.far)), f64::from(c.near.max(c.far)));
    let (fov, aspect) = (f64::from(c.fov_degrees).to_radians(), f64::from(c.aspect));
    if !(near > 0.0 && far > near && far.is_finite() && fov > 0.01 && fov < 3.1 && aspect > 0.1 && aspect < 10.0) {
        return None;
    }
    let close = |a: f64, b: f64| (a - b).abs() <= 1e-3 * a.abs().max(b.abs());
    let (least, most) = (f64::from(planes[0].min(planes[1])), f64::from(planes[0].max(planes[1])));
    if !(close(near, least) && close(far, most) && close(fov, f64::from(fov_told))) {
        return None;
    }
    let from_world = [
        [right[0], up[0], back[0], 0.0],
        [right[1], up[1], back[1], 0.0],
        [right[2], up[2], back[2], 0.0],
        [-dot(at, right), -dot(at, up), -dot(at, back), 1.0],
    ];
    let sy = 1.0 / (fov / 2.0).tan();
    let (a, b) = if inverted { (near / (far - near), near * far / (far - near)) } else { (far / (near - far), near * far / (near - far)) };
    let to_clip = [[sy / aspect, 0.0, 0.0, 0.0], [0.0, sy, 0.0, 0.0], [0.0, 0.0, a, -1.0], [0.0, 0.0, b, 0.0]];
    Some(maths::mul(&from_world, &to_clip))
}

fn inverted() -> bool {
    // Bit 3 of the upscaler's flags; before it was seen made (we came late), as the title has always had it.
    match title::UPSCALER_FLAGS.load(Relaxed) {
        u32::MAX => true,
        f => f & 8 != 0,
    }
}

/// The game calls its upscaler: this frame's data, and its number (0: this call is not one to go by).
pub(crate) fn at_dispatch(d: &Dispatch) -> u64 {
    if crate::is_off() {
        return 0;
    }
    if !(64..=16384).contains(&d.render[0]) || !(64..=16384).contains(&d.render[1]) || !d.jitter.iter().all(|j| j.is_finite() && j.abs() <= 2.0) {
        return 0;
    }
    N.dispatches.fetch_add(1, Relaxed);
    // SAFETY: notes the time.
    unsafe { box_life() };
    LAST_CALL.store(drawbridge::now_ms(), Relaxed);
    let camera = title::camera();
    let good = camera.and_then(|c| view(&c, d.planes, d.fov, inverted()));
    if good.is_none() {
        if N.bad_camera.fetch_add(1, Relaxed) == 0 {
            say!("camera not taken: the record says {camera:?}, the upscaler was told planes {:?}, field of view {}", d.planes, d.fov.to_degrees());
        }
    }
    mp_size.store(u64::from(d.render[1]) << 32 | u64::from(d.render[0]), Relaxed);
    let tick = drawbridge::render_tick();
    let (items, faces, picked) = if config::drawing() { meshdraw::items_for(tick, camera.as_ref()) } else { (Vec::new(), Vec::new(), None) };
    let mut f = lock(&FRAMES);
    f.last += 1;
    let id = f.last;
    if let Some((g, c, j)) = f.guessed.take()
        && g == id
    {
        let far = |a: [f32; 4], b: [f32; 4]| (0..3).any(|k| (a[k] - b[k]).abs() > 1e-4 * (1.0 + a[k].abs()));
        let ok = camera.is_some_and(|n| !(0..4).any(|r| far(n.matrix[r], c.matrix[r])) && (n.fov_degrees - c.fov_degrees).abs() < 1e-3) && (0..2).all(|k| (j[k] - d.jitter[k]).abs() < 1e-3);
        if ok { f.right += 1 } else { f.wrong += 1 }
    }
    f.at = Some(Instant::now());
    f.jitters.push_back(d.jitter);
    if f.jitters.len() > 256 {
        f.jitters.pop_front();
    }
    if id % 32 == 0 {
        f.period = period(f.jitters.make_contiguous());
    }
    f.all.push_back(Arc::new(Frame {
        id,
        camera: camera.filter(|_| good.is_some()),
        world_to_clip: good.unwrap_or(maths::IDENTITY),
        render: d.render,
        upscale: d.upscale,
        vectors_scale: d.vectors_scale,
        jitter: d.jitter,
        reset: d.reset,
        items: Arc::new(items),
        faces: Arc::new(faces),
        ticks: (tick, picked),
    }));
    while f.all.len() > 12 {
        f.all.pop_front();
    }
    drop(f);
    CAME.notify_all();
    id
}

/// The length of the cycle the newest jitters repeat with; 0: none seen twice over.
fn period(j: &[[f32; 2]]) -> usize {
    let same = |a: [f32; 2], b: [f32; 2]| (a[0] - b[0]).abs() < 1e-4 && (a[1] - b[1]).abs() < 1e-4;
    (1..=72).find(|&p| j.len() >= 2 * p + 8 && (1..=p + 8).all(|k| same(j[j.len() - k], j[j.len() - k - p]))).unwrap_or(0)
}

// ---------------------------------------------------------------------------------------------------------------
// The recordings

const MOST: [u32; KINDS] = [6144, 3072, 2048, 1024, 1024, 256];
/// A recording's memory for people: their joints now and before, and the parts of the faces that move. As much as
/// [`MOST_PEOPLE`] of 256 joints and [`MOST_FACES`] big faces take.
const PEOPLE_BYTES: usize = 2 << 20;
const ITEMS: usize = 2048;
const SLOTS: usize = 64;
const AT_ITEMS: usize = 256;
const AT_ARGS: usize = AT_ITEMS + ITEMS * 256;
const fn args_at(k: usize) -> usize {
    let (mut at, mut i) = (AT_ARGS, 0);
    while i < k {
        at += MOST[i] as usize * gpu::arg_bytes(i);
        i += 1;
    }
    at
}
const SLOT_BYTES: usize = args_at(KINDS);

#[derive(Clone, Copy, PartialEq)]
enum State {
    Free,
    /// In a list that is being recorded or waits.
    Recorded,
    /// Sent: free once the fence is there.
    Sent(u64),
}

struct Slot {
    memory: gpu::Upload,
    /// Only there once there are people.
    people: Option<gpu::Upload>,
    state: State,
    most: [u32; KINDS],
    size: [u32; 2],
    /// What the card may still read.
    holds: Vec<Arc<GpuMesh>>,
}

#[derive(Clone, Copy)]
struct Rule {
    depth: D3D12_DEPTH_STENCIL_DESC,
    reference: u32,
    dsv: u32,
}
// SAFETY: plain numbers.
unsafe impl Send for Rule {}

struct Ready {
    depth: D3D12_DEPTH_STENCIL_DESC,
    dsv: u32,
    /// People's come a moment after the map's.
    pso: [Option<ID3D12PipelineState>; KINDS],
}
// SAFETY: D3D12 objects are free-threaded.
unsafe impl Send for Ready {}

static CARD: OnceLock<Card> = OnceLock::new();
static SLOT: Mutex<Vec<Slot>> = Mutex::new(Vec::new());
static GRAVE: Mutex<Vec<Arc<GpuMesh>>> = Mutex::new(Vec::new());
static NEW_RULE: Mutex<Option<Rule>> = Mutex::new(None);
/// Every pipeline ever made stays: a recorded list may name it, and the title's rule may come back.
static READY: Mutex<Vec<Ready>> = Mutex::new(Vec::new());
/// What people are drawn with is made: the mod is told that they can be drawn.
static PEOPLE: AtomicBool = AtomicBool::new(false);
static PEOPLE_OFF: OnceLock<String> = OnceLock::new();

/// No people for the rest of the run; the maps stay.
pub(crate) fn people_off(why: &str) {
    if PEOPLE_OFF.set(why.to_string()).is_ok() {
        say!("no people in this run: {why}. The maps are drawn as always");
    }
    PEOPLE.store(false, Relaxed);
}

/// People may be read and made ready.
pub(crate) fn people_wanted() -> bool {
    config::get().people && PEOPLE_OFF.get().is_none()
}

/// People can be drawn now.
pub(crate) fn people_ok() -> bool {
    PEOPLE.load(Relaxed) && people_wanted()
}

/// Which of them is drawn with now, and the stencil reference.
static NOW: Mutex<Option<(usize, u32)>> = Mutex::new(None);
/// The most rules pipelines are made for; the title was seen with six.
const RULES: usize = 32;
/// How often the title's rule was another one than before.
static CHANGES: AtomicU32 = AtomicU32::new(0);
/// Draws a frame needs of each kind, all in sight: how much the next recordings leave room for.
static NEEDED: [AtomicU32; KINDS] = [const { AtomicU32::new(0) }; KINDS];
/// There is something to draw and the frames are as they should be.
static MAY_DRAW: AtomicBool = AtomicBool::new(false);
/// Frames have been as expected for long enough (`draw_after`); how good the last ones were, 0..1000.
pub(crate) static GOOD: AtomicBool = AtomicBool::new(false);
static SCORE: AtomicU32 = AtomicU32::new(0);
static GOOD_SINCE: Mutex<Option<Instant>> = Mutex::new(None);
static WANTS: AtomicBool = AtomicBool::new(false);
static SENT: AtomicU64 = AtomicU64::new(0);
static QUEUE_SEEN: AtomicBool = AtomicBool::new(false);

/// As hook.cpp has it.
#[repr(C)]
pub struct Rec {
    slot: i32,
    reference: u32,
    pso: [*mut c_void; KINDS],
    most: [u32; KINDS],
    args: [u64; KINDS],
    counts: [u64; KINDS],
    root: *mut c_void,
    heap: *mut c_void,
    sig: [*mut c_void; KINDS],
    memory: *mut c_void,
    table: u64,
}

unsafe extern "C" {
    fn box_life();
}

/// All the checks of a Vodka that wasn't tested are made from these.
pub(crate) fn tally() -> crate::other::Tally {
    let c = |a: &AtomicU32| a.load(Relaxed);
    crate::other::Tally { calls: c(&N.dispatches), bad_cameras: c(&N.bad_camera), ends: c(&mp_count[1]), passes: c(&mp_count[0]), frames: FRAMES_KNOWN.load(Relaxed), unknown: c(&mp_count[6]) }
}

/// Frames that got their number, each once (a frame may have many passes), and the last of them.
static FRAMES_KNOWN: AtomicU32 = AtomicU32::new(0);
static LAST_KNOWN: AtomicU64 = AtomicU64::new(0);
/// The empty draw of a Vodka that wasn't tested: recorded and sent, with nothing in it; and how often.
static EMPTY: AtomicBool = AtomicBool::new(false);
static EMPTIES: AtomicU32 = AtomicU32::new(0);

fn guard<T>(what: &str, or: T, f: impl FnOnce() -> T) -> T {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(f)).unwrap_or_else(|_| {
        crate::off(what);
        or
    })
}

#[unsafe(no_mangle)]
extern "C" fn mp_say(text: *const c_char) {
    // SAFETY: a text of hook.cpp's.
    guard("a fault in the log", (), || say!("{}", unsafe { CStr::from_ptr(text) }.to_string_lossy()));
}

#[unsafe(no_mangle)]
extern "C" fn mp_off(why: *const c_char) {
    // SAFETY: as above.
    guard("a fault in the log", (), || {
        let why = unsafe { CStr::from_ptr(why) }.to_string_lossy();
        if why.starts_with("another program") { crate::off(&why) } else { crate::off_unfit(&why) }
    });
}

/// Vodka made its first device: the game's image comes soon.
#[unsafe(no_mangle)]
extern "C" fn mp_opened() {
    guard("a fault at the first device", (), || {
        // The thread of `watch` does the rest: nothing is done on Vodka's own while it opens the card.
        crate::watch::device_made();
    });
}

/// The device of the first list with the game's G-buffer pass on it: the one we draw with. (Vodka may have opened others
/// before and let them go: a card that is too old, or the one built into the processor.)
#[unsafe(no_mangle)]
unsafe extern "C" fn mp_device(d: *mut c_void) {
    guard("a fault at the device", (), || {
        // SAFETY: a live device, borrowed for the clone.
        let Some(device) = (unsafe { ID3D12Device::from_raw_borrowed(&d) }).cloned() else { return };
        struct Send_(ID3D12Device);
        // SAFETY: devices are free-threaded.
        unsafe impl Send for Send_ {}
        let device = Send_(device);
        let _ = std::thread::Builder::new().name("rykers-map-draw".into()).spawn(move || {
            let device = device;
            guard("a fault in the loader", (), || worker(device.0));
        });
    });
}

/// Upscaler calls so far.
pub(crate) fn calls() -> u32 {
    N.dispatches.load(Relaxed)
}

/// Drawing lists sent, and passes of the game's picture found in them, so far.
pub(crate) fn seen() -> (u32, u32) {
    (mp_count[5].load(Relaxed), mp_count[0].load(Relaxed))
}

/// Frames with a map in them so far.
pub(crate) fn drawn() -> u32 {
    N.drawn.load(Relaxed)
}

/// Milliseconds (of Windows' clock) of the game's last upscaler call; 0: none yet.
static LAST_CALL: AtomicU64 = AtomicU64::new(0);
/// Since when lists are sent without a call, as [`watch_upscaler`] sees it every 2 seconds.
static SILENT: AtomicBool = AtomicBool::new(false);

/// Drawing is allowed, or only a map is missing for it.
pub(crate) fn ready() -> bool {
    MAY_DRAW.load(Relaxed) || GOOD.load(Relaxed) && crate::watch::through() && (!crate::other::careful() || crate::other::passed())
}

/// The game draws, but has not called its upscaler for a while: it is switched off (or a menu fills the screen).
pub(crate) fn upscaler_off() -> bool {
    SILENT.load(Relaxed) && LAST_CALL.load(Relaxed).saturating_add(3000) < drawbridge::now_ms()
}

/// Every 2 seconds: does the game draw, and does it call its upscaler? `never`: for so many seconds that call could have been
/// seen, and the lists are not looked at yet (that comes with the first call).
pub(crate) fn watch_upscaler(never: f32) {
    static LISTS: AtomicU32 = AtomicU32::new(0);
    static TOLD: AtomicU32 = AtomicU32::new(0);
    let lists = mp_count[5].load(Relaxed);
    if lists.wrapping_sub(LISTS.swap(lists, Relaxed)) < 20 && never < if std::env::var_os("RYKERS_MAPDRAW_FAST").is_some() { 3.0 } else { 30.0 } {
        return;
    }
    let silent = LAST_CALL.load(Relaxed).saturating_add(3000) < drawbridge::now_ms() && title::known();
    if silent != SILENT.swap(silent, Relaxed) && TOLD.fetch_add(1, Relaxed) < 20 {
        if silent {
            say!("{} (or a menu or a loading screen fills the picture)", crate::UPSCALER_OFF);
        } else {
            say!("the game calls its upscaler");
        }
    }
}

fn done() -> u64 {
    // SAFETY: a live fence.
    CARD.get().map_or(0, |c| unsafe { c.fence.GetCompletedValue() })
}

/// A G-buffer pass is about to end on some list: 0 nothing, 1 record our draw as `out` says, 2 only note the pass.
#[unsafe(no_mangle)]
unsafe extern "C" fn mp_begin(w: u32, h: u32, out: *mut Rec) -> i32 {
    guard("a fault at a recording", 0, || {
        if crate::is_off() {
            return 0;
        }
        let mut need: [u32; KINDS] = std::array::from_fn(|k| NEEDED[k].load(Relaxed));
        if !config::drawing() || !(MAY_DRAW.load(Relaxed) || EMPTY.load(Relaxed)) || need.iter().all(|&n| n == 0) {
            return 2;
        }
        let Some(card) = CARD.get() else { return 2 };
        let (pso, reference) = {
            let Some((i, reference)) = *lock(&NOW) else { return 2 };
            (lock(&READY)[i].pso.each_ref().map(|p| p.as_ref().map_or(std::ptr::null_mut(), |p| p.as_raw())), reference)
        };
        if !people_ok() || pso[Kind::Person as usize].is_null() {
            need[MAP_KINDS..].fill(0);
        }
        let done = done();
        let mut slots = lock(&SLOT);
        let i = match slots.iter().position(|s| match s.state { State::Free => true, State::Sent(v) => v <= done, State::Recorded => false }) {
            Some(i) => i,
            None if slots.len() < SLOTS => match gpu::upload(&card.device, SLOT_BYTES as u64) {
                Ok(memory) => {
                    slots.push(Slot { memory, people: None, state: State::Free, most: [0; KINDS], size: [0; 2], holds: Vec::new() });
                    slots.len() - 1
                }
                Err(_) => {
                    N.no_slot.fetch_add(1, Relaxed);
                    return 2;
                }
            },
            None => {
                N.no_slot.fetch_add(1, Relaxed);
                return 2;
            }
        };
        let s = &mut slots[i];
        if !s.holds.is_empty() {
            lock(&GRAVE).append(&mut s.holds);
        }
        // Made ahead by our own thread, but for a recording more than there ever were.
        if need[MAP_KINDS..].iter().any(|&n| n != 0) && s.people.is_none() {
            s.people = gpu::upload(&card.device, PEOPLE_BYTES as u64).ok();
        }
        s.state = State::Recorded;
        s.size = [w, h];
        // A quarter more than now, in steps of 64, so that a door opened or a prop placed has room at once.
        s.most = std::array::from_fn(|k| if need[k] == 0 { 0 } else { (need[k] + need[k] / 4).next_multiple_of(64).min(MOST[k]) });
        // SAFETY: our own memory, which the card is done with; `out` is hook.cpp's.
        unsafe {
            std::ptr::write_bytes(s.memory.p, 0, 4 * KINDS);
            out.write(Rec {
                slot: i as i32,
                reference,
                pso,
                most: s.most,
                args: std::array::from_fn(|k| args_at(k) as u64),
                counts: std::array::from_fn(|k| 4 * k as u64),
                root: card.root.as_raw(),
                heap: card.heap.as_raw(),
                sig: std::array::from_fn(|k| if k < MAP_KINDS { card.sig.as_raw() } else { card.person_sig.as_raw() }),
                memory: s.memory.r.as_raw(),
                table: card.table,
            });
        }
        1
    })
}

/// The depth and stencil rule most of the title's own draws in the pass have.
#[unsafe(no_mangle)]
unsafe extern "C" fn mp_learned(d: *const D3D12_DEPTH_STENCIL_DESC, reference: u32, dsv: u32, of: u32, seen: u32) {
    guard("a fault at the stencil rule", (), || {
        // SAFETY: hook.cpp's, for the call.
        let depth = unsafe { d.read() };
        // Said a few times; how often it changed is in the line of every ten seconds.
        if CHANGES.fetch_add(1, Relaxed) < 12 {
          say!(
            "the title's own draws ({seen} of {of}): depth test {}, stencil {} write {:#x} ops {:?} reference {reference}",
            depth.DepthFunc.0, depth.StencilEnable.as_bool(), depth.StencilWriteMask, [depth.FrontFace.StencilFailOp.0, depth.FrontFace.StencilDepthFailOp.0, depth.FrontFace.StencilPassOp.0, depth.FrontFace.StencilFunc.0]
          );
        }
        *lock(&NEW_RULE) = Some(Rule { depth, reference, dsv });
    });
}

/// Waits for a late call that ended without it, in a row.
static VAIN: AtomicU32 = AtomicU32::new(0);

/// The frame with this number: there, or in a moment, or guessed.
fn frame_of(id: u64) -> Option<(Arc<Frame>, Option<Arc<Frame>>)> {
    let c = config::get();
    let mut f = lock(&FRAMES);
    let there = |f: &Frames, id: u64| f.all.iter().find(|x| x.id == id).cloned();
    if there(&f, id).is_none() {
        // Too old: this pass's frame went by (more lists wait than ever seen).
        if id <= f.last {
            return None;
        }
        // Only wait while the game calls its upscaler: in a menu, or with the upscaler off, no call will come.
        if id != f.last + 1 || f.at.is_none_or(|t| t.elapsed() > Duration::from_millis(250)) {
            N.late.fetch_add(1, Relaxed);
            return None;
        }
        let started = Instant::now();
        // Four waits in vain in a row: the calls are not a little late but always after the pass. Then it is guessed at
        // once, and only every 32nd frame waits again to see. The lists behind this one wait too, so this counts.
        let vain = VAIN.load(Relaxed);
        let most = if vain >= 4 && vain % 32 != 0 && f.period != 0 { Duration::ZERO } else { Duration::from_micros((c.wait_ms * 1000.0) as u64) };
        while there(&f, id).is_none() && started.elapsed() < most {
            f = CAME.wait_timeout(f, most.saturating_sub(started.elapsed())).unwrap_or_else(|e| e.into_inner()).0;
        }
        N.wait_us.fetch_add(started.elapsed().as_micros() as u32, Relaxed);
        if there(&f, id).is_some() {
            VAIN.store(0, Relaxed);
            N.waited.fetch_add(1, Relaxed);
        } else {
            VAIN.fetch_add(1, Relaxed);
        }
    }
    if let Some(x) = there(&f, id) {
        let before = there(&f, id - 1);
        return Some((x, before));
    }
    // Still not there: the game's camera as it is now, and the jitter the cycle has next. Kept only while it proves right.
    let guess = (|| {
        if !c.guess || f.wrong > 3 + f.right / 50 || f.period == 0 {
            return None;
        }
        let last = there(&f, id - 1)?;
        let old = last.camera.as_ref()?;
        let camera = title::camera_shared()?;
        let world_to_clip = view(&camera, [camera.near, camera.far], camera.fov_degrees.to_radians(), inverted()).filter(|_| camera.near == old.near && camera.far == old.far)?;
        let jitter = f.jitters[f.jitters.len() - f.period];
        let (items, faces, picked) = meshdraw::items_for(drawbridge::render_tick(), Some(&camera));
        f.guessed = Some((id, camera, jitter));
        let x = Frame { id, camera: Some(camera), world_to_clip, render: last.render, upscale: last.upscale, vectors_scale: last.vectors_scale, jitter, reset: false, items: Arc::new(items), faces: Arc::new(faces), ticks: (None, picked) };
        Some((Arc::new(x), Some(last)))
    })();
    if guess.is_some() { N.guessed.fetch_add(1, Relaxed) } else { N.late.fetch_add(1, Relaxed) };
    guess
}

/// The list with this recording (-1: a pass that was only noted) is sent now, and is the first G-buffer pass of `id`.
#[unsafe(no_mangle)]
extern "C" fn mp_frame(slot: i32, id: u64) -> i32 {
    guard("a fault at a frame", 0, || {
        if crate::is_off() {
            return 0;
        }
        let got = frame_of(id);
        if !GOOD.load(Relaxed) {
            prove(got.as_ref().is_some_and(|(f, _)| f.camera.is_some()));
        }
        let Some((f, before)) = got else { return 0 };
        N.paired.fetch_add(1, Relaxed);
        if LAST_KNOWN.swap(id, Relaxed) != id {
            FRAMES_KNOWN.fetch_add(1, Relaxed);
        }
        if f.camera.is_none() {
            return 0;
        }
        let started = Instant::now();
        let r = fill(slot, &f, before.as_deref());
        N.fill_us.fetch_add(started.elapsed().as_micros() as u32, Relaxed);
        i32::from(r)
    })
}

/// Before the first draw: nine of ten frames must have their number and a camera that fits, for `draw_after` seconds.
fn prove(good: bool) {
    let s = SCORE.load(Relaxed);
    let s = s - s / 50 + if good { 20 } else { 0 };
    SCORE.store(s, Relaxed);
    let mut since = lock(&GOOD_SINCE);
    if s < 900 {
        *since = None;
    } else if since.get_or_insert_with(Instant::now).elapsed().as_secs_f32() >= config::get().draw_after {
        GOOD.store(true, Relaxed);
        say!("frames and camera were as expected for {} s: maps may be drawn from now on", config::get().draw_after);
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
struct ItemBlock {
    clip_now: [f32; 16],
    clip_before: [f32; 16],
    normal: [f32; 12],
    cam: [f32; 3],
    flags: u32,
    jitter_now: [f32; 2],
    jitter_before: [f32; 2],
    mv_mul: [f32; 2],
    lod_bias: f32,
    albedo_scale: f32,
    time: f32,
    words: u32,
    frame: u32,
    /// A person's: how many joints it has.
    joints: u32,
    tint: [f32; 4],
}
const _: () = assert!(size_of::<ItemBlock>() == 256);

const FLAG_NO_MOTION: u32 = 2;
const FLAG_VECTORS_JITTERED: u32 = 4;
const FLAG_FACE_CAMERA: u32 = 8;
const FLAG_GREY: u32 = 16;
const FLAG_NORMALS: u32 = 32;
const FLAG_PERSON: u32 = 64;

fn cofactor(m: &M4) -> [[f64; 3]; 3] {
    let a = |r: usize, c: usize| m[r][c];
    std::array::from_fn(|r| {
        let (r1, r2) = ((r + 1) % 3, (r + 2) % 3);
        std::array::from_fn(|c| {
            let (c1, c2) = ((c + 1) % 3, (c + 2) % 3);
            a(r1, c1) * a(r2, c2) - a(r1, c2) * a(r2, c1)
        })
    })
}

/// The joints of last frame's people, so that a pose is worked out once.
#[derive(Default)]
struct Poses {
    frame: u64,
    of: HashMap<(u32, Key), (Pose, Vec<M34>)>,
}

impl Poses {
    fn take(&mut self, frame: u64, key: u32, mesh: Key, pose: &Pose) -> Option<Vec<M34>> {
        (self.frame == frame).then(|| self.of.remove(&(key, mesh)))?.filter(|(p, _)| p == pose).map(|(_, m)| m)
    }
}

thread_local! {
    static LAST_POSES: std::cell::RefCell<Poses> = std::cell::RefCell::default();
}

/// The people part of one recording being written.
struct People<'a> {
    s: &'a mut Slot,
    used: usize,
    n: &'a mut [u32; KINDS],
    /// Bytes of the people memory used.
    room: usize,
    faces: usize,
    triangles: u32,
    on_card: u32,
    full: bool,
}

impl People<'_> {
    /// `bytes` of the people memory, begun at a multiple of 256: the place to write to and its address on the card.
    fn take(&mut self, bytes: usize) -> Option<(*mut u8, u64)> {
        let m = self.s.people.as_ref()?;
        let at = self.room;
        if at + bytes > PEOPLE_BYTES {
            self.full = true;
            return None;
        }
        self.room = (at + bytes).next_multiple_of(256);
        // SAFETY: inside the memory.
        Some((unsafe { m.p.add(at) }, m.va + at as u64))
    }

    /// One person: joints now and before (`was`, or worked out from `old`), the parts of a face that moves, the draws.
    fn draw(&mut self, mesh: &Arc<GpuMesh>, pose: &Pose, old: Option<Pose>, was: Option<Vec<M34>>, face: Option<&[u8]>, mut block: ItemBlock) -> (Pose, Vec<M34>) {
        let cpu = &mesh.rigged.as_ref().expect("asked before").cpu;
        let rig = cpu.rig.as_ref().expect("a mesh with joints");
        let now = rig.pose(pose);
        let was = was.or_else(|| old.map(|old| rig.pose(&old)));
        let size = now.len() * size_of::<M34>();
        if self.used == ITEMS {
            self.full = true;
            return (*pose, now);
        }
        let Some((p, bones)) = self.take(2 * size) else { return (*pose, now) };
        // SAFETY: `take` gave 2 x size bytes; both have as many joints as the rig.
        unsafe {
            std::ptr::copy_nonoverlapping(now.as_ptr().cast::<u8>(), p, size);
            std::ptr::copy_nonoverlapping(was.as_ref().unwrap_or(&now).as_ptr().cast::<u8>(), p.add(size), size);
        }
        block.joints = now.len() as u32;
        let at = AT_ITEMS + 256 * self.used;
        // SAFETY: used < ITEMS.
        unsafe { self.s.memory.p.add(at).cast::<ItemBlock>().write(block) };
        self.used += 1;
        // The parts of the face as they are now, each with its own vertices instead of the mesh's.
        let mut bent: Vec<(usize, u64)> = Vec::new();
        if let (Some(f), Some(w)) = (rig.face.as_ref(), face)
            && self.faces < MOST_FACES
        {
            self.faces += 1;
            f.bend(w, &cpu.vertices, |part, vertices| {
                if let Some((p, va)) = self.take(size_of_val(vertices)) {
                    // SAFETY: as above.
                    unsafe { std::ptr::copy_nonoverlapping(vertices.as_ptr().cast::<u8>(), p, size_of_val(vertices)) };
                    bent.push((part, va));
                }
            });
        }
        for (i, kind, record) in mesh.person(pose) {
            let kind = kind as usize;
            if self.n[kind] >= self.s.most[kind] {
                self.full = true;
                continue;
            }
            let sub = &mesh.submeshes[i];
            let (mut vertices, mut extra, mut base) = (mesh.vertices, mesh.extra, 0);
            if let (Some((_, va)), Some((first, count))) = (bent.iter().find(|b| b.0 == i), rig.face.as_ref().map(|f| f.prims[i])) {
                (vertices.BufferLocation, vertices.SizeInBytes) = (*va, count * size_of::<Vertex>() as u32);
                (extra.BufferLocation, extra.SizeInBytes) = (extra.BufferLocation + u64::from(first) * u64::from(extra.StrideInBytes), count * extra.StrideInBytes);
                base = -(first as i32);
            }
            let arg = PersonArg {
                vertices,
                extra,
                indices: mesh.indices,
                item: self.s.memory.va + at as u64,
                material: record,
                bones,
                draw: D3D12_DRAW_INDEXED_ARGUMENTS { IndexCountPerInstance: sub.count, InstanceCount: 1, StartIndexLocation: sub.first, BaseVertexLocation: base, StartInstanceLocation: 0 },
                pad: 0,
            };
            // SAFETY: inside the slot's memory (n < most <= MOST), which only this send writes.
            unsafe { self.s.memory.p.add(args_at(kind) + self.n[kind] as usize * size_of::<PersonArg>()).cast::<PersonArg>().write_unaligned(arg) };
            self.n[kind] += 1;
            self.triangles += sub.count / 3;
        }
        self.s.holds.push(mesh.clone());
        (*pose, now)
    }
}

/// Writes frame `f` into recording `slot`; true: this pass is the frame's (drawn, or nothing to draw in it).
fn fill(slot: i32, f: &Frame, before: Option<&Frame>) -> bool {
    let c = config::get();
    let (people, things): (Vec<_>, Vec<_>) = f.items.iter().copied().partition(|(_, it)| it.is(item_flags::PERSON));
    let items = parts::resolve(things);
    if items.is_empty() && people.is_empty() {
        NEEDED.iter().for_each(|n| n.store(0, Relaxed));
        return true;
    }
    WANTS.store(true, Relaxed);
    let meshes: HashMap<Key, Arc<GpuMesh>> = lock(&gpu::MESHES).as_ref().map_or_else(HashMap::new, |m| m.iter().map(|(k, m)| (*k, m.clone())).collect());
    let mut need = [0u32; KINDS];
    for (k, _, which) in &items {
        if let Some(m) = meshes.get(k) {
            let n = m.most(which);
            (0..MAP_KINDS).for_each(|i| need[i] += n[i]);
        }
    }
    // Bodies with joints; a PERSON of a mesh without is a thing like any other.
    let (people, plain): (Vec<_>, Vec<_>) = people.into_iter().filter_map(|(k, it)| Some((k, it, meshes.get(&k)?.clone()))).partition(|(_, _, m)| m.rigged.is_some());
    for (_, _, m) in &plain {
        let n = m.most(&parts::Which::Scene);
        (0..MAP_KINDS).for_each(|i| need[i] += n[i]);
    }
    let items: Vec<_> = items.into_iter().chain(plain.into_iter().map(|(k, it, _)| (k, it, parts::Which::Scene))).collect();
    for (_, it, m) in people.iter().take(MOST_PEOPLE) {
        it.pose.iter().flat_map(|p| m.person(p)).for_each(|(_, kind, _)| need[kind as usize] += 1);
    }
    (0..KINDS).for_each(|i| NEEDED[i].store(need[i].min(MOST[i]), Relaxed));
    if slot < 0 {
        // Nothing was recorded in this pass; a later pass of the frame may have been.
        return false;
    }
    if !MAY_DRAW.load(Relaxed) {
        // The empty draw: its counts are 0 from the recording on.
        EMPTIES.fetch_add(1, Relaxed);
        return true;
    }
    let mut slots = lock(&SLOT);
    let s = &mut slots[slot as usize];
    if s.size != f.render {
        N.size.fetch_add(1, Relaxed);
        return false;
    }
    let before = before.filter(|b| !f.reset && b.camera.is_some());
    let ndc = |j: [f32; 2]| {
        let m = maths::jitter(j, f.render, c.jitter_sign);
        [m[3][0] as f32, m[3][1] as f32]
    };
    let jitter_now = ndc(f.jitter);
    let mut flags = FLAG_FACE_CAMERA;
    if before.is_none() {
        flags |= FLAG_NO_MOTION;
    }
    if title::UPSCALER_FLAGS.load(Relaxed) != u32::MAX && title::UPSCALER_FLAGS.load(Relaxed) & 4 != 0 {
        flags |= FLAG_VECTORS_JITTERED;
    }
    flags |= match c.debug { 1 => FLAG_GREY, 2 => FLAG_NORMALS, _ => 0 };
    let lod_bias = if f.upscale[0] > 0 { (f.render[0] as f32 / f.upscale[0] as f32).log2() } else { 0.0 };
    let cam = f.camera.map_or([0.0; 3], |c| [0, 1, 2].map(|k| f64::from(c.matrix[3][k])));
    let mv_mul = maths::motion_factor(f.render, f.vectors_scale);
    let time = meshdraw::seconds();
    let words = u32::from(c.material_id) | 128 << 8 | u32::from(c.object_word) << 16;
    let block_of = |it: &Item, obj: &M4, clip_now: &M4| {
        let person = it.pose.is_some();
        let obj_before = before
            .filter(|_| person || it.is(item_flags::MOVING))
            .and_then(|b| b.items.iter().find(|(_, o)| o.key == it.key))
            .map_or(*obj, |(_, o)| maths::object(&o.m));
        let cof = cofactor(obj);
        let det: f64 = (0..3).map(|c| obj[0][c] * cof[0][c]).sum();
        let sign = if det < 0.0 { -1.0 } else { 1.0 };
        let d: [f64; 3] = std::array::from_fn(|k| cam[k] - obj[3][k]);
        ItemBlock {
            clip_now: maths::words(clip_now),
            clip_before: maths::words(&maths::mul(&obj_before, before.map_or(&f.world_to_clip, |b| &b.world_to_clip))),
            normal: std::array::from_fn(|i| if i % 4 == 3 { 0.0 } else { (cof[i / 4][i % 4] * sign) as f32 }),
            cam: std::array::from_fn(|j| if det.abs() < 1e-12 { 0.0 } else { ((0..3).map(|i| d[i] * cof[j][i]).sum::<f64>() / det) as f32 }),
            flags: flags | if person { FLAG_PERSON } else { 0 },
            jitter_now,
            jitter_before: before.map_or(jitter_now, |b| ndc(b.jitter)),
            mv_mul,
            lod_bias,
            albedo_scale: c.brightness,
            time,
            words,
            frame: f.id as u32,
            joints: 0,
            tint: std::array::from_fn(|k| ((it.tint >> (8 * k)) & 255) as f32 / 255.0),
        }
    };
    let (mut n, mut used, mut triangles, mut on_card, mut full) = ([0u32; KINDS], 0usize, 0u32, 0u32, false);
    for (k, it, which) in items {
        let Some(mesh) = meshes.get(&k) else { continue };
        let bounds = which.bounds(&mesh.parts, mesh.bbox);
        if let parts::Which::One(part, variant) = &which
            && bounds == parts::EMPTY
        {
            parts::unknown(k, *part, *variant);
            continue;
        }
        on_card += 1;
        let obj = maths::object(&it.m);
        let clip_now = maths::mul(&obj, &f.world_to_clip);
        let sight = parts::Seen::new(&clip_now, f.render);
        if !sight.sees(&bounds, true) {
            continue;
        }
        if used == ITEMS {
            full = true;
            break;
        }
        let block = block_of(&it, &obj, &clip_now);
        let at = AT_ITEMS + 256 * used;
        let mut any = false;
        which.each(&mesh.submeshes, &mesh.parts, |i, sub| {
            let Some(kind) = mesh.kinds[i] else { return };
            let kind = kind as usize;
            if !sight.sees(&sub.bounds, false) {
                return;
            }
            if n[kind] >= s.most[kind] {
                full = true;
                return;
            }
            let arg = Arg {
                vertices: mesh.vertices,
                extra: mesh.extra,
                indices: mesh.indices,
                item: s.memory.va + at as u64,
                material: mesh.records + 256 * i as u64,
                draw: D3D12_DRAW_INDEXED_ARGUMENTS { IndexCountPerInstance: sub.count, InstanceCount: 1, StartIndexLocation: sub.first, BaseVertexLocation: 0, StartInstanceLocation: 0 },
                pad: 0,
            };
            // SAFETY: inside the slot's memory (n < most <= MOST), which only this send writes.
            unsafe { s.memory.p.add(args_at(kind) + n[kind] as usize * size_of::<Arg>()).cast::<Arg>().write_unaligned(arg) };
            n[kind] += 1;
            triangles += sub.count / 3;
            any = true;
        });
        if any {
            // SAFETY: used < ITEMS.
            unsafe { s.memory.p.add(at).cast::<ItemBlock>().write(block) };
            used += 1;
            s.holds.push(mesh.clone());
        }
    }
    // A fault in here costs the people, not the map.
    if !people.is_empty() && s.people.is_some() && s.most[Kind::Person as usize] | s.most[Kind::PersonCut as usize] != 0 {
        let started = Instant::now();
        let drawn = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            let mut n = [0u32; KINDS];
            let mut to = People { s: &mut *s, used, n: &mut n, room: 0, faces: 0, triangles: 0, on_card: 0, full: false };
            LAST_POSES.with_borrow_mut(|last| {
                let mut now = Poses { frame: f.id, of: HashMap::with_capacity(people.len()) };
                for (k, it, mesh) in people.iter().take(MOST_PEOPLE) {
                    let Some(pose) = it.pose else { continue };
                    to.on_card += 1;
                    let obj = maths::object(&it.m);
                    let clip_now = maths::mul(&obj, &f.world_to_clip);
                    let sight = parts::Seen::new(&clip_now, f.render);
                    let there = sight.sees(&skin::reach(&mesh.bbox), true);
                    // How it stood last frame: the same body, with the same key, in that frame's own list.
                    let old = before.and_then(|b| b.items.iter().find(|(ok, o)| o.key == it.key && ok == k)?.1.pose).filter(|_| there);
                    if there {
                        let face = f.faces.iter().find(|w| w.0 == it.key).map(|w| &w.1[..]);
                        let was = old.map(|old| last.take(before.map_or(0, |b| b.id), it.key, *k, &old));
                        now.of.insert((it.key, *k), to.draw(mesh, &pose, old, was.flatten(), face, block_of(it, &obj, &clip_now)));
                    }
                }
                *last = now;
            });
            let (more, tris, full) = (to.on_card, to.triangles, to.full);
            (n, (more, tris, full))
        }));
        match drawn {
            Ok((p, (more, tris, full_too))) => {
                (MAP_KINDS..KINDS).for_each(|k| n[k] = p[k]);
                on_card += more;
                triangles += tris;
                full |= full_too;
                N.people.store(more, Relaxed);
            }
            Err(_) => people_off("a fault while they were drawn"),
        }
        N.people_us.fetch_add(started.elapsed().as_micros() as u32, Relaxed);
    }
    // SAFETY: the slot's counts; the card reads them only after the send that follows.
    unsafe { s.memory.p.cast::<[u32; KINDS]>().write(n) };
    drop(slots);
    if full {
        N.small.fetch_add(1, Relaxed);
    }
    if on_card > 0 {
        N.drawn.fetch_add(1, Relaxed);
        N.triangles.store(triangles, Relaxed);
        N.parts.store(n.iter().sum(), Relaxed);
        if let Some(b) = drawbridge::bridge() {
            drawbridge::note_drawn(b, f.ticks.0, f.ticks.1.unwrap_or(0), on_card);
        }
    }
    true
}

/// The lists with these recordings go to the queue: the value the queue is to signal after them.
#[unsafe(no_mangle)]
unsafe extern "C" fn mp_sent(slots: *const i32, n: u32) -> u64 {
    guard("a fault at a send", 0, || {
        let v = SENT.fetch_add(1, Relaxed) + 1;
        let mut all = lock(&SLOT);
        // SAFETY: hook.cpp's array.
        for &i in unsafe { std::slice::from_raw_parts(slots, n as usize) } {
            if let Some(s) = all.get_mut(i as usize) {
                s.state = State::Sent(v);
            }
        }
        QUEUE_SEEN.store(true, Relaxed);
        v
    })
}

#[unsafe(no_mangle)]
extern "C" fn mp_fence() -> *mut c_void {
    CARD.get().map_or(std::ptr::null_mut(), |c| c.fence.as_raw())
}

#[unsafe(no_mangle)]
extern "C" fn mp_dropped(slot: i32) {
    guard("a fault at a dropped list", (), || {
        if let Some(s) = lock(&SLOT).get_mut(slot as usize) {
            s.state = State::Free;
        }
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Our own thread

fn worker(device: ID3D12Device) {
    say!("the card: {}", crate::cardmem::set(&device));
    let card = match Card::new(device.clone()) {
        Ok(c) => c,
        Err(e) => return crate::off(&format!("the drawing can't be set up ({e})")),
    };
    let mut copier = match gpu::Copier::new(&device) {
        Ok(c) => c,
        Err(e) => return crate::off(&format!("no copy queue ({e})")),
    };
    let _ = CARD.set(card);
    let card = CARD.get().expect("just set");
    let (mut told, mut first, mut many) = (Instant::now(), true, false);
    let mut empty_since = None::<Instant>;
    loop {
        std::thread::sleep(Duration::from_millis(50));
        // SAFETY: a plain query.
        if let Err(e) = unsafe { device.GetDeviceRemovedReason() } {
            crate::guard::bad_end();
            crate::other::lost();
            crate::off(&format!("the graphics device was lost ({e})"));
            return;
        }
        if crate::is_off() {
            meshdraw::clear();
            crate::guard::rest();
            if crate::other::careful() {
                crate::other::well();
            }
            break;
        }
        let rule = lock(&NEW_RULE).take();
        if let Some(r) = rule
            && config::drawing()
        {
            // A rule seen before has its pipelines already; the reference is not part of them.
            let there = lock(&READY).iter().position(|m| m.dsv == r.dsv && m.depth == r.depth);
            if let Some(i) = there {
                *lock(&NOW) = Some((i, r.reference));
            } else if lock(&READY).len() >= RULES {
                if !std::mem::replace(&mut many, true) {
                    say!("the title has more than {RULES} stencil rules; maps stay with the last one made");
                }
            } else {
                match card.pipelines(&r.depth, DXGI_FORMAT(r.dsv as i32), false) {
                    Ok(pso) => {
                        let mut all = lock(&READY);
                        all.push(Ready { depth: r.depth, dsv: r.dsv, pso });
                        let n = all.len();
                        drop(all);
                        *lock(&NOW) = Some((n - 1, r.reference));
                        if n == 1 {
                            say!("the pipelines are made; maps can be drawn");
                        }
                        if people_wanted() {
                            let made = if std::env::var_os("RYKERS_MAPDRAW_NO_PEOPLE_PIPE").is_some() { Err(windows::core::Error::empty()) } else { card.pipelines(&r.depth, DXGI_FORMAT(r.dsv as i32), true) };
                            match made {
                                Ok(p) => {
                                    lock(&READY)[n - 1].pso.iter_mut().zip(p).skip(MAP_KINDS).for_each(|(to, p)| *to = p);
                                    if !PEOPLE.swap(true, Relaxed) {
                                        say!("people can be drawn");
                                    }
                                }
                                Err(e) => people_off(&format!("no pipeline for them ({e})")),
                            }
                        }
                    }
                    Err(e) => return crate::off(&format!("no pipeline for the drawing ({e})")),
                }
            }
        }
        if config::drawing() {
            meshdraw::round();
            gpu::round(card, &mut copier);
            if people_ok() && lock(&gpu::MESHES).as_ref().is_some_and(|m| m.values().any(|m| m.rigged.is_some())) {
                // Made here, one a round and without the lock, not on the thread that sends.
                let bare = lock(&SLOT).iter().position(|s| s.people.is_none());
                if let Some(i) = bare
                    && let Ok(m) = gpu::upload(&device, PEOPLE_BYTES as u64)
                {
                    lock(&SLOT)[i].people.get_or_insert(m);
                }
            }
            // The crash guard is written before a mesh goes onto the card (meshdraw).
            if WANTS.load(Relaxed) && GOOD.load(Relaxed) && crate::watch::through() && !MAY_DRAW.load(Relaxed) && (!crate::other::careful() || emptied(&mut empty_since)) {
                if !crate::other::careful() && !crate::start::step(3) {
                    crate::off("the step can't be written down, so it is not taken");
                } else {
                    crate::log::step("3 of 3: drawing starts now");
                    MAY_DRAW.store(true, Relaxed);
                }
            }
            if first && drawn() > 0 {
                first = false;
                crate::log::step("3 of 3: the first map is drawn");
            }
            crate::guard::round(drawn());
        }
        sweep();
        if told.elapsed().as_secs() >= if !config::drawing() { 5 } else { 10 } {
            told = Instant::now();
            report();
        }
    }
    // Off: what the card may still read stays; the rest goes.
    for _ in 0..50 {
        std::thread::sleep(Duration::from_millis(100));
        sweep();
    }
    *lock(&gpu::MESHES) = None;
}

/// On a Vodka that wasn't tested, a map only comes after all its checks and a while of draws with nothing in them. That
/// step is noted before it is taken, and stays so until the first map has lasted its first seconds (`guard`).
fn emptied(since: &mut Option<Instant>) -> bool {
    let (frames, seconds) = crate::other::empties();
    match since {
        None => {
            if crate::other::passed() && lock(&NOW).is_some() && NEEDED.iter().any(|n| n.load(Relaxed) != 0) {
                if !crate::start::step(3) {
                    crate::off("the step can't be written down, so it is not taken");
                    return false;
                }
                crate::log::step("3 of 3: a draw with nothing in it goes into the game's picture first");
                *since = Some(Instant::now());
                EMPTY.store(true, Relaxed);
            }
            false
        }
        Some(s) if EMPTIES.load(Relaxed) >= frames && s.elapsed().as_secs_f32() >= seconds => {
            say!("{} empty draws did no harm", EMPTIES.load(Relaxed));
            true
        }
        _ => false,
    }
}

/// Meshes nothing on the card reads any more are dropped here, not on the game's threads.
fn sweep() {
    let done = done();
    let mut gone = std::mem::take(&mut *lock(&GRAVE));
    for s in lock(&SLOT).iter_mut() {
        if let State::Sent(v) = s.state
            && v <= done
        {
            s.state = State::Free;
            gone.append(&mut s.holds);
        }
    }
    drop(gone);
}

fn report() {
    static LAST: Mutex<[u32; 16]> = Mutex::new([0; 16]);
    let now = [
        &mp_count[1], &N.dispatches, &N.bad_camera, &mp_count[0], &mp_count[2], &N.paired, &N.waited, &N.guessed, &N.late, &N.drawn, &N.no_slot, &N.small, &N.size, &N.fill_us, &N.wait_us, &mp_count[5],
    ]
    .map(|a| a.load(Relaxed));
    let mut last = lock(&LAST);
    let d: [u32; 16] = std::array::from_fn(|i| now[i].wrapping_sub(last[i]));
    *last = now;
    if d.iter().all(|&n| n == 0) {
        return;
    }
    let people = N.people_us.swap(0, Relaxed);
    if people > 0 {
        say!("people: {} in the last frame, {:.0} us a frame of the filling", N.people.load(Relaxed), f64::from(people) / f64::from(d[9].max(1)));
    }
    let f = lock(&FRAMES);
    let size = mp_size.load(Relaxed);
    say!(
        "upscaler calls {} (frame ends sent {}, camera wrong {}), picture {}x{}, G-buffer passes {} (empty {}), frames known {} (after a wait {}, guessed {}, too late {}), drawn {} [{} parts, {} triangles], no room {}/{}, other size {}, guesses right {} wrong {}, jitter cycle {}, a frame costs {:.0} us to fill and {:.0} us of waiting; lists {}, map memory {} MB, stencil rule changed {} times ({} rules)",
        d[1], d[0], d[2], size as u32, size >> 32, d[3], d[4], d[5], d[6], d[7], d[8], d[9], N.parts.load(Relaxed), N.triangles.load(Relaxed), d[10], d[11], d[12], f.right, f.wrong, f.period,
        f64::from(d[13]) / f64::from(d[5].max(1)), f64::from(d[14]) / f64::from(d[1].max(1)), d[15], gpu::BYTES.load(Relaxed) >> 20, CHANGES.load(Relaxed).saturating_sub(1), lock(&READY).len()
    );
}
