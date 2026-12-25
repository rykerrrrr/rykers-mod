//! The game's side: which build of the game it is, its upscaler call (wrapped where Vodka put its own function, and
//! passed on unchanged), its camera and its two tick counters. All places belong to the game's build 1.0.2.1, as our
//! changed Vodka's `larp-game/hooks.rs` has them; with any other build nothing is touched.

use std::ffi::c_void;
use std::sync::atomic::{AtomicU32, AtomicUsize, Ordering::*};

use windows::Win32::Foundation::UNICODE_STRING;
use windows::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows::core::{s, w};

use crate::Image;

/// The game's image as Vodka maps it: its link time and size.
const STAMP: u32 = 0x6AF7_83D4;
const SIZE: u32 = 0x0B06_D000;
const LOADER: &str = "amd_fidelityfx_loader_xbox.dll";

// g_frame_viewports_q and what picks from it (hooks.rs `Viewports`), and the tick counters (`WatchedRings`).
const VIEWPORTS: usize = 0x0A94_BBB0;
const VIEWPORT: usize = 0x730;
const INDEX: [usize; 2] = [0x0A21_0D10, 0x0A21_0D14];
const THREAD_FLAGS: usize = 0x12D8;
const THREAD_MASK: u32 = 0x26;
const CAMERA: usize = 0xC0;
const PERSPECTIVE: usize = 0x6D0;
const LIVE_TICK: usize = 0x0ABC_E29C;
const SNAPSHOT_TICK: usize = 0x0ABC_E2A8;

static BASE: AtomicUsize = AtomicUsize::new(0);
/// The game's place in a thread's list of static thread data (Vodka sets the image's own copy of the number to 0 soon
/// after; it is right in the moment Windows says the file is loaded). `u32::MAX`: not known.
static TLS: AtomicU32 = AtomicU32::new(u32::MAX);
static NEXT: AtomicUsize = AtomicUsize::new(0);
static NEXT_CREATE: AtomicUsize = AtomicUsize::new(0);
/// Which camera record the upscaler's thread picked last.
static PICKED: AtomicU32 = AtomicU32::new(1);
/// The upscaler was made for motion vectors that hold the jitter (bit 2 of its flags); `u32::MAX`: not seen.
pub(crate) static UPSCALER_FLAGS: AtomicU32 = AtomicU32::new(u32::MAX);

#[repr(C)]
struct Loaded {
    flags: u32,
    full: *const UNICODE_STRING,
    name: *const UNICODE_STRING,
    base: *mut u8,
    size: u32,
}

/// Asks Windows to tell of every file loaded from now on.
pub(crate) fn listen() -> bool {
    type Register = unsafe extern "system" fn(u32, unsafe extern "system" fn(u32, *const Loaded, *mut c_void), *mut c_void, *mut *mut c_void) -> i32;
    // SAFETY: a documented function of ntdll; the callback lives as long as the process (we are pinned).
    unsafe {
        let Ok(nt) = GetModuleHandleW(w!("ntdll.dll")) else { return false };
        let Some(f) = GetProcAddress(nt, s!("LdrRegisterDllNotification")) else { return false };
        let mut cookie = std::ptr::null_mut();
        std::mem::transmute::<_, Register>(f)(0, told, std::ptr::null_mut(), &mut cookie) >= 0
    }
}

unsafe extern "C" {
    fn box_module(name: *const u16, chars: u32, base: *const u8, size: u32);
    fn box_module_gone(base: *const u8);
    fn box_life();
}

static FILES: AtomicU32 = AtomicU32::new(0);

/// Files loaded since this one.
pub(crate) fn files() -> u32 {
    FILES.load(Relaxed)
}

/// Called by Windows under its loader lock: looks and notes, nothing more.
unsafe extern "system" fn told(why: u32, d: *const Loaded, _: *mut c_void) {
    if d.is_null() {
        return;
    }
    // SAFETY: Windows' own record; the name is copied.
    unsafe {
        let d = &*d;
        box_life();
        if why != 1 {
            return box_module_gone(d.base);
        }
        if let Some(n) = d.name.as_ref() {
            FILES.fetch_add(1, Relaxed);
            box_module(n.Buffer.0, u32::from(n.Length) / 2, d.base, d.size);
        }
    }
    if BASE.load(Relaxed) != 0 {
        return;
    }
    // SAFETY: Windows' own record of the file.
    let (name, base) = unsafe {
        let d = &*d;
        let Some(n) = d.name.as_ref() else { return };
        (String::from_utf16_lossy(std::slice::from_raw_parts(n.Buffer.0, usize::from(n.Length) / 2)), d.base)
    };
    if !name.starts_with("larp-image-") {
        return;
    }
    // SAFETY: a mapped image.
    let image = unsafe { Image::at(base) };
    // Vodka maps the game's few helper files the same way, under such names too: they are small.
    if image.size < 0x0400_0000 {
        return;
    }
    if image.stamp != STAMP || image.size != SIZE {
        BASE.store(1, Relaxed);
        crate::off(&format!("this is another build of the game (made {:08x}, {:x} bytes) than the one tested, 1.0.2.1", image.stamp, image.size));
        return;
    }
    // SAFETY: the image's thread-data directory, whose number Windows has just written.
    unsafe {
        let nt = base.add(base.add(0x3C).cast::<u32>().read() as usize);
        let tls = nt.add(24 + 112 + 8 * 9).cast::<u32>().read() as usize;
        if tls != 0 {
            let at = base.add(tls + 16).cast::<usize>().read();
            if image.has(at) {
                TLS.store((at as *const u32).read(), Relaxed);
            }
        }
    }
    BASE.store(base as usize, Release);
}

/// The game's image is there, and is the build this was made for.
pub(crate) fn known() -> bool {
    BASE.load(Relaxed) > 1
}

/// Puts our function before Vodka's in the game's upscaler import, once both are there. Rounds of the thread of `watch`.
#[derive(Default)]
pub(crate) struct Wrap {
    slots: Option<(usize, usize)>,
    done: bool,
}

impl Wrap {
    /// True: the game's call comes to us.
    pub(crate) fn round(&mut self) -> bool {
        let base = BASE.load(Acquire);
        if base < 2 {
            return false;
        }
        // SAFETY: mapped until the process ends.
        let (image, exe) = unsafe { (Image::at(base as *mut u8), Image::at(crate::exe())) };
        if self.slots.is_none() {
            let Some(slot) = image.import(LOADER, "ffxDispatch", 0) else {
                crate::off("the game's upscaler import is not where it was");
                return false;
            };
            crate::drawbridge::set_ticks(base + LIVE_TICK, base + SNAPSHOT_TICK);
            say!("the game is build 1.0.2.1, as tested; thread data number {}", TLS.load(Relaxed) as i32);
            self.slots = Some((slot as usize, image.import(LOADER, "ffxCreateContext", 0).map_or(0, |c| c as usize)));
        }
        let Some((slot, create)) = self.slots else { return false };
        let (slot, create) = (slot as *mut usize, create as *mut usize);
        // SAFETY: import slots of the mapped image.
        let (now, now_create) = unsafe { (slot.read_volatile(), if create.is_null() { 0 } else { create.read_volatile() }) };
        if exe.has(now_create) {
            NEXT_CREATE.store(now_create, Release);
            crate::swap(create, ffx_create as *const () as usize);
        }
        if exe.has(now) {
            NEXT.store(now, Release);
            if crate::swap(slot, ffx_dispatch as *const () as usize).is_none() {
                crate::off_unfit("the game's upscaler import can't be written");
                return false;
            }
            self.done = true;
            crate::OPEN.store(true, Release);
        }
        self.done
    }
}

unsafe extern "C" {
    fn hook_upscaling(frame: u64);
}

const UPSCALE: u64 = 0x10001;

unsafe extern "C" fn ffx_create(context: *mut *mut c_void, desc: *const u8, memory: *const c_void) -> u32 {
    // SAFETY: the game's own description: its type, then (for an upscaler, 0x10000) its flags at 0x10.
    unsafe {
        if !desc.is_null() && desc.cast::<u64>().read_unaligned() == 0x10000 {
            UPSCALER_FLAGS.store(desc.add(0x10).cast::<u32>().read_unaligned(), Relaxed);
        }
        let next: unsafe extern "C" fn(*mut *mut c_void, *const u8, *const c_void) -> u32 = std::mem::transmute(NEXT_CREATE.load(Acquire));
        next(context, desc, memory)
    }
}

/// The game's upscaler call: this frame's camera, jitter and sizes are noted, and the list Vodka records the upscaler
/// into (on this very thread, inside the call) is marked as the frame's end. The call itself goes on unchanged.
unsafe extern "C" fn ffx_dispatch(context: *mut *mut c_void, desc: *const u8) -> u32 {
    // SAFETY: the game's own description, as our changed Vodka's `dlss.rs` reads it.
    unsafe {
        let next: unsafe extern "C" fn(*mut *mut c_void, *const u8) -> u32 = std::mem::transmute(NEXT.load(Acquire));
        if desc.is_null() || desc.cast::<u64>().read_unaligned() != UPSCALE {
            return next(context, desc);
        }
        let f = |at: usize| desc.add(at).cast::<f32>().read_unaligned();
        let u = |at: usize| desc.add(at).cast::<u32>().read_unaligned();
        let d = crate::draw::Dispatch {
            jitter: [f(0x168), f(0x16C)],
            vectors_scale: [f(0x170), f(0x174)],
            render: [u(0x178), u(0x17C)],
            upscale: [u(0x180), u(0x184)],
            reset: desc.add(0x198).read() != 0,
            planes: [f(0x19C), f(0x1A0)],
            fov: f(0x1A4),
        };
        let frame = std::panic::catch_unwind(|| crate::draw::at_dispatch(&d)).unwrap_or_else(|_| {
            crate::off("a fault at the upscaler call");
            0
        });
        hook_upscaling(frame);
        let r = next(context, desc);
        hook_upscaling(0);
        r
    }
}

/// A camera as the game's record has it: rows right, up, back and position.
#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct Camera {
    pub(crate) matrix: [[f32; 4]; 4],
    pub(crate) near: f32,
    pub(crate) far: f32,
    pub(crate) fov_degrees: f32,
    pub(crate) aspect: f32,
}

fn camera_at(k: usize) -> Option<Camera> {
    let base = BASE.load(Acquire);
    if base < 2 {
        return None;
    }
    // SAFETY: the game's globals in its mapped image; the index is checked, so the record is inside it.
    unsafe {
        let index = ((base + INDEX[k]) as *const i32).read_volatile();
        if !(0..16).contains(&index) {
            return None;
        }
        let record = base + VIEWPORTS + index as usize * VIEWPORT;
        let matrix = ((record + CAMERA) as *const [[f32; 4]; 4]).read_volatile();
        let [near, far, fov_degrees, aspect] = ((record + PERSPECTIVE) as *const [f32; 4]).read_volatile();
        Some(Camera { matrix, near, far, fov_degrees, aspect })
    }
}

/// The camera of the frame this thread of the game draws, picked as the game picks it (by the thread's flags).
pub(crate) fn camera() -> Option<Camera> {
    let index = TLS.load(Relaxed);
    let mut k = 1;
    if index != u32::MAX {
        // SAFETY: the calling thread's list of thread data, which has a place for every number given out; a thread of the
        // game's has the game's block there.
        unsafe {
            let array: usize;
            std::arch::asm!("mov {}, gs:[0x58]", out(reg) array, options(nostack, readonly, preserves_flags));
            if array != 0 {
                let block = ((array + 8 * index as usize) as *const usize).read();
                if block != 0 {
                    k = u32::from(((block + THREAD_FLAGS) as *const u32).read_unaligned() & THREAD_MASK != 0);
                }
            }
        }
    }
    PICKED.store(k, Relaxed);
    camera_at(k as usize)
}

/// The camera record the upscaler's thread picked last, as it is now, from any thread.
pub(crate) fn camera_shared() -> Option<Camera> {
    camera_at(PICKED.load(Relaxed) as usize & 1)
}

pub(crate) fn thread_data_known() -> bool {
    TLS.load(Relaxed) != u32::MAX
}
