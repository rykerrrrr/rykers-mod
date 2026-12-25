//! Rykers Map Draw: draws the maps of the mod's tab Maps on the ordinary, unchanged Vodka. One file in the mods folder.
//!
//! Vodka loads it before it makes its Direct3D device. It listens to the Direct3D calls Vodka makes (`hook/hook.cpp`)
//! and to the game's own upscaler call (`title`), and draws the maps (`meshdraw`, taken from our changed Vodka) into the
//! game's G-buffer pass (`draw`, `gpu`), so the game's own sun, lamps and fog light them. The mod asks for maps through
//! the same bridge as in our changed Vodka (`drawbridge`).
//!
//! When anything is not as it was tested (another Vodka, another game, a frame that looks wrong) it draws nothing and
//! says why in its log, `RykersMapDraw.log` beside this file. Local drawing only: nothing here touches a network.
//! GPL-3.0-or-later: most of the drawing comes from a changed Vodka (GPL-3.0-or-later).
#![allow(dead_code)]

#[macro_use]
mod log;
mod cardmem;
mod config;
mod draw;
mod drawbridge;
mod gpu;
mod guard;
mod meshdraw;
mod other;
mod start;
mod title;
mod watch;

use std::ffi::c_void;
use std::sync::{Mutex, OnceLock};
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed};

use windows::Win32::Foundation::HMODULE;
use windows::Win32::System::LibraryLoader::{GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, GET_MODULE_HANDLE_EX_FLAG_PIN, GetModuleHandleExW, GetModuleHandleW, GetProcAddress};
use windows::core::{PCSTR, PCWSTR, s};

unsafe extern "C" {
    fn hook_start(create: *mut c_void, check: i32, no_restore: i32);
    fn hook_dead();
    fn hook_careful();
    fn hook_trip(at: i32);
    fn box_modules(ours: *mut c_void);
    fn box_watch();
    fn box_detach() -> i64;
    fn box_ends_were(terminate: *mut c_void, exit: *mut c_void);
    fn box_exit(code: u32);
    fn box_terminate(process: *mut c_void, code: u32) -> i32;
    fn box_put(at: *mut *mut c_void, new: *mut c_void, was: *mut *mut c_void) -> i32;
    fn hook_create(adapter: *mut c_void, level: i32, id: *const c_void, out: *mut *mut c_void) -> i32;
}

/// What a player can do about it, for the tab Maps ([`RykersMapDrawNeeds`]): 0 nothing known, 1 switch the game's
/// upscaler on, 2 start the game again, 3 nothing: this Vodka doesn't fit (an update of this file may), 4 the game stopped
/// with maps on this Vodka: off until an update (on the tested one: for some starts), or until
/// [`RykersMapDrawTryAgain`]. For 3 and 4, and for some of 2: [`RykersMapDrawTell`].
pub(crate) static NEEDS: AtomicU32 = AtomicU32::new(0);
pub(crate) const NEEDS_UPSCALER: u32 = 1;
pub(crate) const NEEDS_RESTART: u32 = 2;
pub(crate) const NEEDS_UPDATE: u32 = 3;
pub(crate) const NEEDS_ASKING: u32 = 4;

/// Why nothing is drawn for the rest of the run, once known.
static OFF: OnceLock<String> = OnceLock::new();
/// The game's own image is known and its upscaler call is ours: the bridge may be handed out.
pub(crate) static OPEN: AtomicBool = AtomicBool::new(false);

pub(crate) fn off(why: &str) {
    if OFF.set(why.to_string()).is_ok() {
        say!("OFF for this run: {why}. Nothing is drawn; the game goes on as without this file.");
    }
    // SAFETY: sets a flag.
    unsafe { hook_dead() };
    tell_state();
}

/// For the install app, which reads the log while the game is closed: how it stands with maps, one line each time that
/// changes; the last one counts. Its form is agreed with the app ("STATE on ...", "STATE off why=...").
pub(crate) fn tell_state() {
    static SAID: Mutex<(String, u32)> = Mutex::new((String::new(), 0));
    let Some(what) = state() else { return };
    let Ok(mut said) = SAID.try_lock() else { return };
    // A player who switches the upscaler on and off all evening must not fill the log.
    // A menu over the whole screen has no upscaler call either, and many games are closed from one.
    let menu = said.0.starts_with("on ") && what.starts_with("off why=upscaler");
    if said.0 != what && !menu && said.1 < 200 {
        say!("STATE {what}");
        *said = (what, said.1 + 1);
    }
}

fn state() -> Option<String> {
    let c = config::get();
    let by_hand = c.mode != config::Mode::Draw || switched_off();
    let needs = RykersMapDrawNeeds();
    let why = match needs {
        NEEDS_UPDATE => "vodka",
        NEEDS_ASKING if other::careful() => "stopped",
        NEEDS_ASKING => "early",
        NEEDS_UPSCALER => "upscaler",
        NEEDS_RESTART => "again",
        _ if by_hand => "ini",
        _ if is_off() || !config::drawing() => "other",
        _ if OPEN.load(Relaxed) && draw::ready() => "",
        _ => return None,
    };
    let version = other::version();
    Some(if why.is_empty() { format!("on vodka={version} untested={}", RykersMapDrawUntested()) } else { format!("off why={why} vodka={version}") })
}

/// What was never tried in the real game: 1 this Vodka, 2 a card of AMD's (3 both); 0 none of it, or not known yet.
#[unsafe(no_mangle)]
pub extern "C" fn RykersMapDrawUntested() -> u32 {
    u32::from(other::careful()) | u32::from(cardmem::amd()) << 1
}

/// Off because of the Vodka that runs, as far as this is one that wasn't tested. (Another program in the way, or another
/// build of the game, is not its fault: those go to [`off`].)
pub(crate) fn off_unfit(why: &str) {
    if other::careful() {
        let _ = NEEDS.compare_exchange(0, NEEDS_UPDATE, Relaxed, Relaxed);
    }
    off(why);
}

pub(crate) fn is_off() -> bool {
    OFF.get().is_some()
}

/// The bridge for the mod: the same name and block as our changed Vodka has. Null while there is nothing to draw with.
#[unsafe(no_mangle)]
pub extern "C" fn VodkaDrawBridgeV1() -> *const c_void {
    if is_off() || !OPEN.load(Relaxed) || !config::drawing() {
        return std::ptr::null();
    }
    std::panic::catch_unwind(drawbridge::block).unwrap_or(std::ptr::null())
}

/// Not 0: maps can be drawn (the mod's marker, as in our changed Vodka). 0: they can't.
#[unsafe(no_mangle)]
pub extern "C" fn VodkaRykersMapDrawing() -> u32 {
    if is_off() || !OPEN.load(Relaxed) || !config::drawing() { 0 } else { 1 }
}

/// Why maps can't be drawn, as plain text (for the mod's log and the app's Fix); empty while all is well.
#[unsafe(no_mangle)]
pub extern "C" fn RykersMapDrawWhy(out: *mut u8, room: u32) -> u32 {
    let text = match OFF.get() {
        Some(w) => w.as_str(),
        None if config::get().mode == config::Mode::Draw && !config::drawing() => start::why(),
        None if !OPEN.load(Relaxed) && !title::known() => "the game has not started yet",
        None if !OPEN.load(Relaxed) => "the game is there, but Vodka has not set up its upscaler call yet",
        None if config::get().mode == config::Mode::Draw && draw::upscaler_off() => UPSCALER_OFF,
        None if config::get().mode != config::Mode::Draw => "switched off in RykersMapDraw.ini",
        None => "",
    };
    give(text, out, room)
}

fn give(text: &str, out: *mut u8, room: u32) -> u32 {
    let n = text.len().min((room as usize).saturating_sub(1));
    if !out.is_null() && room > 0 {
        // SAFETY: the caller gives `room` bytes.
        unsafe {
            std::ptr::copy_nonoverlapping(text.as_ptr(), out, n);
            *out.add(n) = 0;
        }
    }
    n as u32
}

/// One plain sentence for the player: maps stay off because of the Vodka that runs, or rest on the tested one because the
/// game stopped early; else empty.
#[unsafe(no_mangle)]
pub extern "C" fn RykersMapDrawTell(out: *mut u8, room: u32) -> u32 {
    let needs = RykersMapDrawNeeds();
    give(if !other::careful() && matches!(needs, NEEDS_RESTART | NEEDS_ASKING) { start::tell() } else if needs >= NEEDS_UPDATE { other::TELL } else { "" }, out, room)
}

/// The player asks for maps once more where they were switched off (needs 4). 1: they come at the next start.
#[unsafe(no_mangle)]
pub extern "C" fn RykersMapDrawTryAgain() -> u32 {
    std::panic::catch_unwind(|| if other::careful() { other::again() } else { start::again() }).map_or(0, u32::from)
}

pub(crate) const UPSCALER_OFF: &str = "the game doesn't call its upscaler: maps need DLSS, FSR or XeSS switched on in the game's graphics settings";

/// What would bring the maps back: 0 nothing the player can do here (or all is well), 1 DLSS, FSR or XeSS switched on in
/// the game's settings, 2 the game started once more (this run is without maps because the last one stopped).
#[unsafe(no_mangle)]
pub extern "C" fn RykersMapDrawNeeds() -> u32 {
    if !is_off() && OPEN.load(Relaxed) && config::get().mode == config::Mode::Draw && draw::upscaler_off() {
        return NEEDS_UPSCALER;
    }
    if !is_off() && !OPEN.load(Relaxed) && other::stuck() {
        return NEEDS_UPDATE;
    }
    if is_off() || !config::drawing() { NEEDS.load(Relaxed) } else { 0 }
}

pub(crate) fn exe() -> *mut u8 {
    // SAFETY: the program's own module.
    unsafe { GetModuleHandleW(PCWSTR::null()) }.map_or(std::ptr::null_mut(), |m| m.0.cast())
}

/// The bytes of a mapped image's headers that say where things are.
pub(crate) struct Image {
    pub(crate) base: *mut u8,
    pub(crate) size: u32,
    pub(crate) stamp: u32,
    pub(crate) imports: u32,
}

impl Image {
    /// # Safety
    /// `base` is a mapped image.
    pub(crate) unsafe fn at(base: *mut u8) -> Image {
        // SAFETY: the headers of a mapped 64-bit image.
        unsafe {
            let nt = base.add(base.add(0x3C).cast::<u32>().read() as usize);
            Image { base, stamp: nt.add(8).cast::<u32>().read(), size: nt.add(24 + 56).cast::<u32>().read(), imports: nt.add(24 + 112 + 8).cast::<u32>().read() }
        }
    }

    pub(crate) fn has(&self, p: usize) -> bool {
        p >= self.base as usize && p < self.base as usize + self.size as usize
    }

    /// A short text in the image at `rva`.
    pub(crate) fn text(&self, rva: u32) -> &[u8] {
        if rva == 0 || rva >= self.size.saturating_sub(256) {
            return &[];
        }
        // SAFETY: 256 bytes inside the mapped image.
        let b = unsafe { std::slice::from_raw_parts(self.base.add(rva as usize), 256) };
        &b[..b.iter().position(|&c| c == 0).unwrap_or(0)]
    }

    /// The slot of import `symbol` (or number `ordinal`) of `dll`. The game's list ends at an emptied entry that its
    /// header names, so it is walked back from there; an ordinary list is walked on.
    pub(crate) fn import(&self, dll: &str, symbol: &str, ordinal: u16) -> Option<*mut usize> {
        let word = |rva: u32| -> u32 {
            if rva as u64 + 4 > u64::from(self.size) { 0 } else { unsafe { self.base.add(rva as usize).cast::<u32>().read_unaligned() } }
        };
        let is_dll = |d: u32| {
            let n = self.text(word(d + 12));
            n.len() > 4 && n.len() < 100 && n.is_ascii() && n[n.len() - 4..].eq_ignore_ascii_case(b".dll")
        };
        if self.imports == 0 {
            return None;
        }
        let mut start = self.imports;
        while start >= 20 && is_dll(start - 20) {
            start -= 20;
        }
        let mut d = start;
        while is_dll(d) {
            if self.text(word(d + 12)).eq_ignore_ascii_case(dll.as_bytes()) {
                let (names, slots) = (word(d), word(d + 16));
                for k in 0..4096u32 {
                    let at = names + 8 * k;
                    if names == 0 || u64::from(at) + 8 > u64::from(self.size) {
                        break;
                    }
                    // SAFETY: inside the image.
                    let t = unsafe { self.base.add(at as usize).cast::<u64>().read_unaligned() };
                    if t == 0 {
                        break;
                    }
                    let hit = if t >> 63 != 0 { ordinal != 0 && t as u16 == ordinal } else { self.text(t as u32 + 2) == symbol.as_bytes() };
                    if hit {
                        // SAFETY: as above.
                        return Some(unsafe { self.base.add((slots + 8 * k) as usize) }.cast());
                    }
                }
            }
            d += 20;
        }
        None
    }
}

/// Puts `new` into an import slot; what was there.
pub(crate) fn swap(slot: *mut usize, new: usize) -> Option<usize> {
    let mut was = std::ptr::null_mut();
    // SAFETY: an import slot of a mapped image, written as one word.
    unsafe { box_put(slot.cast(), new as *mut c_void, &mut was) != 0 }.then_some(was as usize)
}

/// Vodka's version, as its file has it: the text just before its build marks. Only 0.8.1 was read and tested.
pub(crate) const VODKA: &str = "0.8.1";

/// The read-only data of a mapped image.
pub(crate) fn sections(image: &Image) -> Vec<&'static [u8]> {
    // SAFETY: the program's own mapped image; sections are read one by one so that no hole is touched.
    unsafe {
        let nt = image.base.add(image.base.add(0x3C).cast::<u32>().read() as usize);
        let n = nt.add(6).cast::<u16>().read() as usize;
        let first = nt.add(24 + nt.add(20).cast::<u16>().read() as usize);
        (0..n)
            .map(|i| first.add(40 * i))
            .filter(|s| s.add(36).cast::<u32>().read() & 0x4000_0000 != 0 && s.add(36).cast::<u32>().read() & 0x2000_0000 == 0)
            .map(|s| std::slice::from_raw_parts(image.base.add(s.add(12).cast::<u32>().read() as usize), s.add(8).cast::<u32>().read() as usize))
            .collect()
    }
}

pub(crate) fn vodka_version(image: &Image) -> Option<String> {
    for data in sections(image) {
        for mark in [&b"VODKA-CPU:"[..], b"VODKA-BUILD-ID:"] {
            let mut from = 0;
            while let Some(i) = data[from..].windows(mark.len()).position(|w| w == mark).map(|i| i + from) {
                let before = &data[i.saturating_sub(200)..i];
                // The last a.b.c in it.
                let mut found = None;
                let mut k = 0;
                while k < before.len() {
                    if before[k].is_ascii_digit() && (k == 0 || !(before[k - 1].is_ascii_digit() || before[k - 1] == b'.')) {
                        let end = before[k..].iter().position(|c| !(c.is_ascii_digit() || *c == b'.')).map_or(before.len(), |n| k + n);
                        let t = String::from_utf8_lossy(&before[k..end]).into_owned();
                        if t.split('.').count() == 3 && t.split('.').all(|p| !p.is_empty() && p.len() < 4) {
                            found = Some(t);
                        }
                        k = end;
                    } else {
                        k += 1;
                    }
                }
                if found.is_some() {
                    return found;
                }
                from = i + mark.len();
            }
        }
    }
    None
}

/// By the player, in the launcher's settings.
fn switched_off() -> bool {
    ["LARP_MESHDRAW", "LARP_DRAW_BRIDGE"].iter().any(|name| std::env::var(name).is_ok_and(|v| v.trim() == "0"))
}

/// Where this Vodka lies and keeps its things: its launcher gives a fork folders with the fork's name.
fn places() -> String {
    let mut all = std::env::current_exe().map_or_else(|_| String::new(), |p| p.to_string_lossy().into_owned());
    for name in ["LARP_DATA_DIR", "LARP_MODS_DIR"] {
        all += "|";
        all += &std::env::var_os(name).map_or_else(String::new, |v| v.to_string_lossy().into_owned());
    }
    all
}

fn start() {
    if !start::alone() {
        // The log and the note of the start belong to the game that runs.
        off("a game that runs already has this file");
        return;
    }
    let last = log::open();
    let c = config::get();
    say!("Rykers Map Draw {} starts, mode {:?}. Times are of this PC's clock; no names, saves or codes are in this file", env!("CARGO_PKG_VERSION"), c.mode);
    let base = exe();
    if base.is_null() {
        return;
    }
    // SAFETY: the program's own image.
    let image = unsafe { Image::at(base) };
    let (tested, vodka) = other::identify(&image, &places());
    // Before any reason to stop: a bad end of the last run is written down in any case.
    let may = other::look(tested, &vodka, &last);
    if c.mode == config::Mode::Off {
        off("switched off in RykersMapDraw.ini");
        return;
    }
    if switched_off() {
        off("switched off by LARP_MESHDRAW or LARP_DRAW_BRIDGE");
        return;
    }
    // Our changed Vodka draws maps itself: two drawers would fight.
    // SAFETY: looks a name up.
    if unsafe { [s!("VodkaRykersMapDrawing"), s!("VodkaDrawBridgeV1")].iter().any(|n: &PCSTR| GetProcAddress(HMODULE(base.cast()), *n).is_some()) } {
        off("this Vodka draws maps by itself");
        return;
    }
    if tested {
        say!("{vodka}: the one this was made for");
    } else if !c.any_vodka {
        return off_unfit(&format!("this is {vodka}, only {VODKA} was tested, and any_vodka is off in RykersMapDraw.ini"));
    } else if let Err(why) = may {
        say!("this is {vodka}");
        return off_unfit(why);
    } else {
        say!("{vodka}{} {VODKA} was tested (it is made for Direct3D {})", other::MARK, sdk(base));
    }
    let Some(slot) = image.import("d3d12.dll", "D3D12CreateDevice", 101) else {
        off_unfit("vodka.exe doesn't take D3D12CreateDevice by name");
        return;
    };
    // Nothing was touched up to here. How did the last start end?
    let mut level = if other::careful() {
        // SAFETY: sets a flag, before anything is hooked.
        unsafe { hook_careful() };
        3
    } else {
        match start::look(last.ours && last.other.is_none()) {
            Ok(l) => l,
            Err(why) => return off(why),
        }
    };
    if c.mode == config::Mode::Draw
        && level > 0
        && let Err(why) = guard::look()
    {
        // The map was at fault, not the watching: that goes on if it has been fine before.
        level = if start::proven(2) { level.min(2) } else { 0 };
        start::at_most(level, why);
    }
    if level == 0 {
        off(start::why());
        return watch::run();
    }
    if !start::step(1) {
        return off("the step can't be written down, so it is not taken");
    }
    log::step("1 of 3: the first hooks: the call that opens the graphics card, and later the game's upscaler call");
    // SAFETY: the black box first: a fault of anything after this line is in the log.
    unsafe {
        box_modules(config::module());
        box_watch();
        let ends = ["TerminateProcess", "ExitProcess"].map(|n| image.import("kernel32.dll", n, 0));
        let was = ends.map(|e| e.map_or(std::ptr::null_mut(), |e| e.read() as *mut c_void));
        box_ends_were(was[0], was[1]);
        let ours = [box_terminate as *const () as usize, box_exit as *const () as usize];
        if !(0..2).all(|i| ends[i].is_some_and(|e| swap(e, ours[i]).is_some())) {
            say!("vodka.exe ends itself in a way this file doesn't know: a game closed the ordinary way may look like one that died");
        }
    }
    if !title::listen() {
        off("Windows doesn't tell when files are loaded");
        return watch::run();
    }
    let test = |name: &str| i32::from(std::env::var_os(name).is_some());
    start::SLOW_END.store(std::env::var("RYKERS_MAPDRAW_SLOW_END").ok().and_then(|t| t.parse().ok()).unwrap_or(0), Relaxed);
    // The test program is over before the seconds of proof are.
    draw::GOOD.store(test("RYKERS_MAPDRAW_FAST") != 0, Relaxed);
    // SAFETY: the slot holds the import's address already (the program runs); written before the swap so the hook can use it.
    unsafe {
        hook_trip(std::env::var("RYKERS_MAPDRAW_TRIP").ok().and_then(|t| t.parse().ok()).unwrap_or(0));
        hook_start(slot.read() as *mut c_void, test("RYKERS_MAPDRAW_CHECK"), test("RYKERS_MAPDRAW_NO_RESTORE"));
        if swap(slot, hook_create as *const () as usize).is_none() {
            off("the import of D3D12CreateDevice can't be written");
        }
    }
    watch::run();
}

/// The version of Direct3D this Vodka asks for, for the log; 0: none.
fn sdk(base: *mut u8) -> u32 {
    // SAFETY: looks a name up; the address is that of a number in the mapped image.
    unsafe { GetProcAddress(HMODULE(base.cast()), s!("D3D12SDKVersion")).map_or(0, |p| (p as *const u32).read_unaligned()) }
}

static STARTED: AtomicU32 = AtomicU32::new(0);

/// # Safety
/// Called by Windows.
#[unsafe(no_mangle)]
pub unsafe extern "system" fn DllMain(module: HMODULE, why: u32, _: *mut c_void) -> i32 {
    if why == 1 && STARTED.swap(1, Relaxed) == 0 {
        let mut pin = HMODULE::default();
        // Never unloaded: Vodka and the driver hold addresses of ours from here on.
        // SAFETY: our own address.
        let _ = unsafe { GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, PCWSTR(module.0 as *const u16), &mut pin) };
        config::set_module(module);
        if std::panic::catch_unwind(start).is_err() {
            off("a fault at the start");
        }
    } else if why == 0 && !start::second() {
        // SAFETY: writes a line; asks what the process ends with.
        start::detach(u32::try_from(unsafe { box_detach() }).ok());
    }
    1
}

#[cfg(test)]
mod tests {
    use super::*;
    use windows::Win32::System::LibraryLoader::{LOAD_LIBRARY_AS_IMAGE_RESOURCE, LoadLibraryExW};

    fn mapped(p: &str) -> Image {
        let w: Vec<u16> = p.encode_utf16().chain([0]).collect();
        // SAFETY: maps the file as data: nothing in it runs.
        let m = unsafe { LoadLibraryExW(PCWSTR(w.as_ptr()), None, LOAD_LIBRARY_AS_IMAGE_RESOURCE) }.expect(p);
        // SAFETY: a mapped image (the low bits of the handle say how it was mapped).
        unsafe { Image::at((m.0 as usize & !3) as *mut u8) }
    }

    /// The real files, only read: RYKERS_STOCK (the ordinary vodka.exe), RYKERS_OURS (a changed one), RYKERS_TITLE.
    #[test]
    fn the_real_files_are_known() {
        if let Ok(p) = std::env::var("RYKERS_STOCK") {
            let i = mapped(&p);
            let t = std::time::Instant::now();
            assert_eq!(vodka_version(&i).as_deref(), Some(VODKA));
            println!("version found in {:?}", t.elapsed());
            let t = std::time::Instant::now();
            assert_eq!(other::identify(&i, "C:\\x\\vodka\\target\\release\\vodka.exe"), (true, format!("Vodka {VODKA}")));
            println!("name and version found in {:?}", t.elapsed());
            assert_eq!(other::identify(&i, "C:\\x\\vodka-rdna\\vodka.exe"), (false, format!("Vodka-RDNA {VODKA}")));
            assert!(i.import("d3d12.dll", "D3D12CreateDevice", 101).is_some());
        }
        // A Vodka-RDNA as its launcher builds it: it holds no version of its own, but its name.
        if let Ok(p) = std::env::var("RYKERS_RDNA") {
            let i = mapped(&p);
            let (tested, name) = other::identify(&i, "C:\\x\\vodka.exe");
            println!("that one is {name}");
            assert!(!tested && name.starts_with("Vodka-RDNA "));
            assert!(i.import("d3d12.dll", "D3D12CreateDevice", 101).is_some());
            assert!(["TerminateProcess", "ExitProcess"].iter().all(|n| i.import("kernel32.dll", n, 0).is_some()));
        }
        if let Ok(p) = std::env::var("RYKERS_OURS") {
            println!("ours says {:?}", vodka_version(&mapped(&p)));
        }
        if let Ok(p) = std::env::var("RYKERS_TITLE") {
            let i = mapped(&p);
            println!("title stamp {:x} size {:x}", i.stamp, i.size);
            assert!(i.import("amd_fidelityfx_loader_xbox.dll", "ffxDispatch", 0).is_some());
            assert!(i.import("amd_fidelityfx_loader_xbox.dll", "ffxCreateContext", 0).is_some());
        }
    }
}
