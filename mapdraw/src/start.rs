//! A bad start must not come twice. What this file does while the game starts is split into steps, and a small text file,
//! `RykersMapDraw.start`, says which step is being taken: written before the step, taken back once it has gone well for a
//! while. If the game dies in between, the next start finds it there and does less, by itself:
//!
//! | level | what is done |
//! |---|---|
//! | 3 | all of it: maps are drawn |
//! | 2 | only watching: the game's drawing lists are looked at, nothing is drawn |
//! | 1 | only the first hooks: the device and the game's upscaler call; no list is touched |
//! | 0 | nothing at all |
//!
//! The next start goes no higher than what has already been seen to run well, so it starts for certain: that may be more
//! than one level down. The level that died is left out for [`PAUSE`] good starts, then tried once more.
//!
//! That is for a file that has not run well here yet. The launcher's Stop, the Task Manager or a power cut look just like
//! a death, so where all steps have lasted before, the first early end is only noted, the second in a row costs one start,
//! and the third is taken for a death as above. A fault with this file in its stack and a start that hung twice always are.
//! The player can end such a rest from the tab Maps ([`again`]).
//!
//! A start that was ended by hand (the start window closed because nothing showed) is no death if there was still life in
//! it. Drawing a map has a guard of its own (`guard`), as a new map is a new risk each time.

use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed};
use std::sync::{Mutex, OnceLock};

use windows::Win32::Foundation::{ERROR_ALREADY_EXISTS, GetLastError, HANDLE, WAIT_OBJECT_0};
use windows::Win32::System::Threading::{CreateMutexW, WaitForSingleObject};
use windows::core::PCWSTR;

use crate::{config, other};

const PAUSE: u32 = 5;
const VERSION: &str = env!("CARGO_PKG_VERSION");
/// What a level is called in the log.
const NAMES: [&str; 4] = ["nothing at all", "only the first hooks", "only watching", "everything"];

#[derive(Clone, Debug, Default, PartialEq)]
struct State {
    /// The highest level that lasted, of 1 and 2.
    proven: u32,
    /// Good starts to wait before level 1, 2, 3 is tried again.
    wait: [u32; 3],
    /// Starts in a row that were ended by hand before they were through.
    by_hand: u32,
    /// Starts in a row that ended early although all steps had lasted here before.
    early: u32,
    /// Maps that ended the game in their first seconds, in a row.
    maps: u32,
    /// Good starts that people rest, and how often in a row they ended the game while new.
    people: [u32; 2],
    /// The step being taken; 0: none.
    now: u32,
    /// The last start was ended by hand, this long after its last sign of life (ms).
    closed: Option<u64>,
}

impl State {
    fn text(&self) -> String {
        let State { proven, wait: [a, b, c], by_hand, maps, people: [rest, ends], now, early, .. } = self;
        let closed = self.closed.map_or(-1, |q| q as i64);
        format!("RykersMapDraw {VERSION}\r\nproven {proven}\r\nwait {a} {b} {c}\r\nbyhand {by_hand}\r\nmaps {maps}\r\nnow {now}\r\nclosed {closed}\r\nend\r\npeople {rest} {ends}\r\nearly {early}\r\nThis file goes with RykersMapDraw.dll. It may be deleted while the game is closed.\r\n")
    }

    /// `None`: not one of ours, or cut short. `Some(None)`: of another version of this file, so nothing in it counts.
    fn read(text: &str) -> Option<Option<State>> {
        let mut lines = text.lines();
        let version = lines.next()?.strip_prefix("RykersMapDraw ")?;
        let mut s = State::default();
        while let Some(l) = lines.next() {
            let mut w = l.split_whitespace();
            let key = w.next().unwrap_or("");
            let n: Vec<i64> = w.map_while(|n| n.parse().ok()).collect();
            match (key, n.as_slice()) {
                ("proven", [n]) => s.proven = (*n).clamp(0, 2) as u32,
                ("wait", [a, b, c]) => s.wait = [*a, *b, *c].map(|n| n.clamp(0, 99) as u32),
                ("byhand", [n]) => s.by_hand = (*n).clamp(0, 99) as u32,
                ("maps", [n]) => s.maps = (*n).clamp(0, 99) as u32,
                ("now", [n]) => s.now = (*n).clamp(0, 3) as u32,
                ("closed", [n]) => s.closed = u64::try_from(*n).ok(),
                ("end", []) => {
                    // After the end, where the versions before these two don't read on: a line they don't know
                    // would make it a broken one for them.
                    let n: Vec<u32> = lines.next().and_then(|l| l.strip_prefix("people ")).map_or_else(Vec::new, |l| l.split_whitespace().map_while(|n| n.parse().ok()).collect());
                    if let [rest, ends] = n[..] {
                        s.people = [rest.min(99), ends.min(99)];
                    }
                    s.early = lines.next().and_then(|l| l.strip_prefix("early ")).and_then(|n| n.parse::<u32>().ok()).map_or(0, |n| n.min(99));
                    return Some((version == VERSION).then_some(s));
                }
                // A newer file may write more.
                _ if version != VERSION => {}
                _ => return None,
            }
        }
        None
    }

    fn level(&self) -> u32 {
        self.wait.iter().position(|&w| w > 0).unwrap_or(3) as u32
    }

    /// The log of the last start ends with a fault that has this file in its stack (`ours`), but the note says all was
    /// well: the log knows better.
    fn named(&mut self, ours: bool) {
        if ours && self.now == 0 {
            // Where the lists rested already, it can only have been the first hooks.
            self.now = if self.wait[1] > 0 { 1 } else { 2 };
        }
    }

    /// Looks at how the last start ended: this start's level, and what to say of the last one. `ours`: with a fault that
    /// has this file in its stack.
    fn judge(&mut self, ours: bool) -> (u32, String) {
        let (now, closed) = (std::mem::take(&mut self.now), self.closed.take());
        if now == 0 {
            return (self.level(), "the last start went well, or there was none".into());
        }
        let step = ["", "the first hooks", "watching the game's lists", "drawing"][now as usize];
        if let Some(quiet) = closed {
            self.by_hand += 1;
            // Closed at once after a sign of life: it was slow, not stuck. Not more than twice in a row, though.
            if quiet < 5000 && self.by_hand < 3 {
                return (self.level(), format!("the last start was ended by hand before it was through, and was still alive ({:.1} s after the last sign of life): that counts as slow, not as broken", quiet as f32 / 1000.0));
            }
            // Once only: with a start that does less in between it would otherwise hang every second time, for ever.
            if quiet >= 5000 && self.by_hand < 2 {
                return (self.level().min(self.safe(now)), format!("the last start was ended by hand after {:.0} s without a sign of life, at the step \"{step}\": it may have hung, so this start does less, once", quiet as f32 / 1000.0));
            }
        }
        self.by_hand = 0;
        if self.proven >= 2 && !ours && closed.is_none_or(|quiet| quiet < 5000) {
            self.early += 1;
            if self.early == 1 {
                return (self.level(), format!("the last start ended early at the step \"{step}\", without a word (stopped from outside, the power gone, or a crash). This file has run well here before, so that is only noted, once"));
            }
            if self.early == 2 {
                // Nothing, not only less: the step before may be what does it, and a third one in a row is too many.
                return (0, format!("two starts in a row ended early, now at the step \"{step}\", where this file has run well before: this start does nothing, once"));
            }
        }
        self.early = 0;
        self.wait[now as usize - 1] = PAUSE;
        self.proven = self.proven.min(now - 1);
        (self.level(), format!("THE LAST START DIED at the step \"{step}\". That step is left out now, and tried again after {PAUSE} good starts"))
    }

    /// The highest level below `now` that has lasted before.
    fn safe(&self, now: u32) -> u32 {
        self.proven.min(now.saturating_sub(1))
    }

    /// This start went well on `level`.
    fn good(&mut self, level: u32) {
        // A start that is already drawing keeps step 3 written down, so a fault while a map is drawn stays step 3.
        let drawing = self.now == 3 && level >= 3;
        (self.now, self.closed) = (if drawing { 3 } else { 0 }, None);
        // A start that did less than it might says nothing of the one that hung.
        if level >= self.level() {
            (self.by_hand, self.early) = (0, 0);
        }
        self.proven = self.proven.max(level.min(2));
        self.wait.iter_mut().for_each(|w| *w = w.saturating_sub(1));
        self.people[0] = self.people[0].saturating_sub(1);
    }
}

struct Now {
    state: State,
    place: Option<PathBuf>,
    level: u32,
    well: bool,
}

static NOW: Mutex<Option<Now>> = Mutex::new(None);
static LEVEL: AtomicU32 = AtomicU32::new(3);
/// Another game runs with this file: it is that one's log and marker.
static SECOND: AtomicBool = AtomicBool::new(false);
static WHY: OnceLock<String> = OnceLock::new();

/// The sentences for the player ([`tell`]); each has to be true with what the tab Maps offers beside it.
const TELLS: [&str; 5] = [
    "",
    "Maps are off for this start, because the game stopped early last time. Start the game again to get them back.",
    "Maps are off for now, because the game stopped early. Click a map, then Try Maps Again.",
    "Maps are off for now, because the game stopped twice while a map was new. Click a map, then Try Maps Again.",
    "Maps get one more try. Start the game again.",
];
static TELL: AtomicU32 = AtomicU32::new(0);

pub(crate) fn tell() -> &'static str {
    TELLS[TELL.load(Relaxed) as usize]
}

/// Maps rest for some starts, but not if the player asks for them.
fn ask(tell: u32) {
    TELL.store(tell, Relaxed);
    crate::NEEDS.store(crate::NEEDS_ASKING, Relaxed);
}

/// The player asks for maps now: the next start does everything. False: nothing rests, or it can't be written down.
pub(crate) fn again() -> bool {
    if crate::NEEDS.load(Relaxed) != crate::NEEDS_ASKING {
        return false;
    }
    let done = with(|n| {
        let was = n.state.clone();
        (n.state.wait, n.state.early, n.state.maps, n.state.by_hand) = ([0; 3], 0, 0, 0);
        let kept = write(n);
        if !kept {
            n.state = was;
        }
        kept
    })
    .unwrap_or(false);
    if done {
        TELL.store(4, Relaxed);
        crate::NEEDS.store(crate::NEEDS_RESTART, Relaxed);
        crate::tell_state();
        say!("the player asked for maps again: the next start does everything");
    }
    done
}

/// What this start may do.
pub(crate) fn level() -> u32 {
    LEVEL.load(Relaxed)
}

/// Why this start does less than all; empty when it doesn't.
pub(crate) fn why() -> &'static str {
    WHY.get().map_or("", String::as_str)
}

fn places() -> [PathBuf; 2] {
    [config::beside("start"), std::env::temp_dir().join("RykersMapDraw.start")]
}

fn write(n: &mut Now) -> bool {
    let text = n.state.text();
    let put = |p: &PathBuf| -> std::io::Result<()> {
        use std::io::Write;
        let mut f = std::fs::File::create(p)?;
        f.write_all(text.as_bytes())?;
        // On the disk before the step is taken: the PC itself may stop.
        f.sync_data()
    };
    if let Some(p) = &n.place
        && put(p).is_ok()
    {
        return true;
    }
    n.place = places().into_iter().find(|p| put(p).is_ok());
    n.place.is_some()
}

/// False: a game that runs already has this very file in it.
pub(crate) fn alone() -> bool {
    // Vodka starting itself again: the old one still ends while this one loads its mods, and its log and note are the same
    // files. Vodka itself waits for it a moment later, just as long; its variable and the handle are left for that.
    let gone = std::env::var("LARP_RELAUNCHED_FROM").ok().and_then(|h| h.trim().parse::<usize>().ok()).is_some_and(|h| {
        // SAFETY: waits for a process; a handle that is none is answered at once.
        unsafe { WaitForSingleObject(HANDLE(h as *mut _), 30_000) == WAIT_OBJECT_0 }
    });
    let path = config::beside("dll").to_string_lossy().to_lowercase();
    let hash = path.bytes().fold(0xcbf2_9ce4_8422_2325u64, |h, b| (h ^ u64::from(b)).wrapping_mul(0x100_0000_01b3));
    let name: Vec<u16> = format!("Local\\RykersMapDraw-{hash:016x}").encode_utf16().chain([0]).collect();
    // SAFETY: a named mutex, kept until the process ends (Windows lets it go with the process).
    let there = unsafe { CreateMutexW(None, false, PCWSTR(name.as_ptr())).is_ok() && GetLastError() == ERROR_ALREADY_EXISTS };
    let second = there && !gone;
    SECOND.store(second, Relaxed);
    !second
}

/// Before anything is hooked: how did the last start end, and what may this one do? `Err`: nothing can be written down,
/// so a bad start could come again and again.
pub(crate) fn look(ours_last: bool) -> Result<u32, &'static str> {
    // The newest of the two: where the mods folder was locked later on, an old note may still lie beside this file.
    let text = places().iter().filter_map(|p| Some((std::fs::metadata(p).ok()?.modified().ok()?, std::fs::read(p).ok()?))).reduce(|a, b| if b.0 > a.0 { b } else { a }).map(|(_, b)| String::from_utf8_lossy(&b).into_owned());
    // A fault in the log of a start that no note of this version tells of was another file's, or the note was taken away
    // on purpose (the app's Fix).
    let mut ours = ours_last;
    let (mut state, broken) = match text.as_deref().map(State::read) {
        None | Some(Some(None)) => {
            ours = false;
            (State::default(), false)
        }
        Some(None) => (State::default(), true),
        Some(Some(Some(s))) => (s, false),
    };
    if ours && state.now == 0 {
        state.named(ours);
        say!("the last log ends with a fault that has this file in its stack");
    }
    let (mut level, said) = state.judge(ours);
    if broken {
        // Cut short: the PC may have stopped in the middle of it.
        level = 0;
        say!("the note of the last start can't be read, so this start does nothing");
    } else {
        say!("{said}");
    }
    let mut n = Now { state, place: None, level, well: false };
    // A start on level 0 is noted too: if that one dies as well, it was not this file.
    if !write(&mut n) {
        return Err("nothing can be written beside this file or in the folder for temporary files, so a bad start could not be told apart");
    }
    if n.place.as_ref() == places().get(1) {
        say!("the note of the start can't be written beside this file; it is in the folder for temporary files now");
    }
    if level < 3 {
        let when = n.state.wait.iter().copied().max().filter(|&w| w > 0);
        let _ = WHY.set(match when {
            Some(w) => format!("maps are off for now, because the game stopped while it started or while a map was shown; they come back by themselves after {w} good starts"),
            None => "maps are off this time, because the last start did not get through; start the game again to get them back".into(),
        });
        if when.is_none() {
            TELL.store(1, Relaxed);
            crate::NEEDS.store(crate::NEEDS_RESTART, Relaxed);
        } else {
            ask(2);
        }
    }
    LEVEL.store(level, Relaxed);
    say!("this start does: {} (level {level} of 3)", NAMES[level as usize]);
    *NOW.lock().unwrap_or_else(|e| e.into_inner()) = Some(n);
    Ok(level)
}

fn with<T>(f: impl FnOnce(&mut Now) -> T) -> Option<T> {
    NOW.lock().unwrap_or_else(|e| e.into_inner()).as_mut().map(f)
}

/// Before step `k` is taken. False: it can't be written down, so it may not be taken.
pub(crate) fn step(k: u32) -> bool {
    if other::careful() {
        return other::step(k);
    }
    with(|n| {
        if crate::guard::ending() {
            return false;
        }
        (n.state.now, n.state.closed) = (k, None);
        write(n)
    })
    .unwrap_or(false)
}

/// Has level `k` been seen to last, in this start or an earlier one?
pub(crate) fn proven(k: u32) -> bool {
    if other::careful() {
        return other::proven(k);
    }
    with(|n| n.state.proven >= k).unwrap_or(false)
}

/// Level `k` has lasted. More steps may follow; `last`: for now none does (the upscaler is off), so the start is through.
pub(crate) fn lasts(k: u32, last: bool) {
    if other::careful() {
        return other::lasts(k, last);
    }
    with(|n| {
        if last {
            (n.state.by_hand, n.state.early) = (0, 0);
        }
        n.state.proven = n.state.proven.max(k);
        (n.state.now, n.state.closed) = (0, None);
        write(n)
    });
}

/// All this start is to do has lasted: it was a good one.
pub(crate) fn well() -> bool {
    if other::careful() {
        other::well();
        return true;
    }
    with(|n| {
        if std::mem::replace(&mut n.well, true) {
            return false;
        }
        let level = n.level;
        n.state.good(level);
        write(n);
        true
    })
    .unwrap_or(false)
}

/// The last start ended in the first seconds of a map. True: that was the second time in a row, and maps rest for a while.
pub(crate) fn map_died() -> bool {
    with(|n| {
        n.state.maps += 1;
        let again = n.state.maps >= 2;
        if again {
            (n.state.maps, n.state.wait[2]) = (0, PAUSE);
            ask(3);
        }
        write(n);
        again
    })
    .unwrap_or(false)
}

/// A map lasted its first seconds; `people`: with people in it.
pub(crate) fn map_lasts(people: bool) {
    if other::careful() {
        return other::well();
    }
    with(|n| {
        let ends = if people { 0 } else { n.state.people[1] };
        if n.state.maps != 0 || n.state.people[1] != ends {
            (n.state.maps, n.state.people[1]) = (0, ends);
            write(n);
        }
    });
}

/// The last run ended while people were new. True: not for the first time in a row, so they rest longer than this start.
pub(crate) fn people_died() -> bool {
    with(|n| {
        let again = n.state.people[1] >= 1;
        n.state.people = if again { [PAUSE, 0] } else { [1, 1] };
        write(n);
        again
    })
    .unwrap_or(false)
}

/// All steps have lasted here before, and the last start didn't end early.
pub(crate) fn known() -> bool {
    !other::careful() && with(|n| n.state.proven >= 2 && n.state.early == 0).unwrap_or(false)
}

/// People rest in this start.
pub(crate) fn people_rest() -> bool {
    with(|n| n.state.people[0] > 0).unwrap_or(false)
}

/// This start does no more than `most`, for a reason that is in the log already.
pub(crate) fn at_most(most: u32, why: &str) {
    let _ = WHY.set(why.to_string());
    say!("this start does: {} (level {most} of 3): {why}", NAMES[most as usize]);
    LEVEL.fetch_min(most, Relaxed);
    with(|n| n.level = n.level.min(most));
}

/// Called by the black box (hook/box.cpp), on a thread of Windows' own: the start window is closed.
#[unsafe(no_mangle)]
extern "C" fn start_closed(event: u32, quiet_ms: u64) {
    // 5 and 6: Windows signs out or shuts down.
    let quiet = if event <= 2 { quiet_ms } else { 0 };
    // After Ctrl+C or Ctrl+Break (0 and 1) a program may go on.
    if event >= 2 && quiet < 5000 {
        crate::guard::set_ending();
    }
    // A picture that stands still is closed by hand too: then a map on trial has not passed.
    if quiet < 5000 { crate::guard::good_end() } else { crate::guard::bad_end() }
    if other::careful() {
        return other::closed(quiet);
    }
    let _ = std::panic::catch_unwind(|| {
        // The thread that holds the lock may be the one that hangs.
        for _ in 0..100 {
            if let Ok(mut g) = NOW.try_lock() {
                if let Some(n) = g.as_mut().filter(|n| n.state.now != 0) {
                    n.state.closed = Some(quiet);
                    write(n);
                }
                return;
            }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
    });
}

pub(crate) static SLOW_END: AtomicU32 = AtomicU32::new(0);

/// Vodka ends itself: 0 is a game closed as it should be.
#[unsafe(no_mangle)]
extern "C" fn start_ends(code: u32) {
    if code == 0 {
        crate::guard::set_ending();
        start_closed(5, 0);
        crate::guard::good_end();
        // The test program's: time for our other threads to do something wrong.
        std::thread::sleep(std::time::Duration::from_millis(SLOW_END.load(Relaxed).into()));
    } else {
        crate::guard::bad_end();
        other::crashed();
    }
}

/// Windows takes the process down with this code (`None`: how it ended was seen already); the other threads are gone, and
/// one may have held the lock.
pub(crate) fn detach(code: Option<u32>) {
    match code {
        Some(0) => crate::guard::good_end(),
        Some(_) => {
            crate::guard::bad_end();
            return other::crashed();
        }
        None => return,
    }
    if other::careful() {
        return other::closed(0);
    }
    if let Ok(mut g) = NOW.try_lock()
        && let Some(n) = g.as_mut().filter(|n| n.state.now != 0 && n.state.closed.is_none())
    {
        n.state.closed = Some(0);
        write(n);
    }
}

pub(crate) fn second() -> bool {
    SECOND.load(Relaxed)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// One start: what it was allowed, and how it ends. `None`: dead at step `at`.
    fn start(file: &mut String, at: u32, closed: Option<u64>) -> u32 {
        let mut s = State::read(file).unwrap().unwrap_or_default();
        let (level, _) = s.judge(false);
        if at <= level && at > 0 {
            if at > 1 {
                s.proven = s.proven.max(1);
            }
            (s.now, s.closed) = (at, closed);
        } else {
            s.good(level);
        }
        *file = s.text();
        level
    }

    #[test]
    fn a_text_is_read_as_written() {
        let s = State { proven: 2, wait: [0, 4, 0], by_hand: 1, early: 2, maps: 1, people: [4, 1], now: 2, closed: Some(7000) };
        assert_eq!(State::read(&s.text()), Some(Some(s.clone())));
        assert_eq!(State::read(&s.text().replace(VERSION, "0.0.1")), Some(None));
        let t = s.text();
        for cut in 0..t.find("end").unwrap() + 2 {
            assert_eq!(State::read(&t[..cut]), None, "{cut}");
        }
    }

    #[test]
    fn a_death_never_comes_twice_in_a_row() {
        // Whatever step kills the game, each time it is taken: the start after a dead one never takes it.
        for deadly in 1..=2 {
            let mut f = State::default().text();
            let mut dead = Vec::new();
            for _ in 0..40 {
                let level = start(&mut f, deadly, None);
                dead.push(level >= deadly);
            }
            assert!(dead[0] && !dead.windows(2).any(|w| w[0] && w[1]), "{deadly}: {dead:?}");
            assert_eq!(dead.iter().filter(|d| **d).count(), 40usize.div_ceil(PAUSE as usize + 1), "{deadly}");
        }
    }

    #[test]
    fn after_the_first_hooks_died_nothing_is_done_and_it_comes_back() {
        let mut f = State::default().text();
        assert_eq!(start(&mut f, 1, None), 3);
        for _ in 0..PAUSE {
            assert_eq!(start(&mut f, 0, None), 0);
        }
        assert_eq!(start(&mut f, 0, None), 3);
    }

    #[test]
    fn a_slow_start_closed_by_hand_costs_nothing_but_not_for_ever() {
        let mut f = State::default().text();
        assert_eq!(start(&mut f, 1, Some(600)), 3);
        assert_eq!(start(&mut f, 1, Some(600)), 3);
        assert_eq!(start(&mut f, 1, Some(600)), 3);
        assert_eq!(start(&mut f, 0, None), 0);
    }

    #[test]
    fn a_hang_does_not_come_every_second_time() {
        let mut f = State::default().text();
        let levels: Vec<u32> = (0..12).map(|_| start(&mut f, 1, Some(30_000))).collect();
        assert_eq!(levels, [3, 0, 3, 0, 0, 0, 0, 0, 3, 0, 3, 0]);
    }

    #[test]
    fn a_hang_closed_by_hand_makes_the_next_start_do_less() {
        let mut f = State::default().text();
        assert_eq!(start(&mut f, 1, Some(30_000)), 3);
        assert_eq!(start(&mut f, 0, None), 0);
        assert_eq!(start(&mut f, 0, None), 3);
    }

    /// A note as it is after a start in which all steps lasted.
    fn ran_well() -> String {
        let mut f = State::default().text();
        assert_eq!(start(&mut f, 0, None), 3);
        f
    }

    #[test]
    fn where_it_ran_well_one_early_end_is_forgiven() {
        // The real game: a good run, then a start stopped after some seconds. The next one had no maps, five times.
        for step in 1..=2 {
            let mut f = ran_well();
            assert_eq!(start(&mut f, step, None), 3);
            assert_eq!(State::read(&f).unwrap().unwrap().proven, 2, "what was learned good stays");
            assert_eq!(start(&mut f, 0, None), 3, "{step}");
            // A good start in between: the next early end is a first one again.
            assert_eq!(start(&mut f, step, None), 3);
            assert_eq!(start(&mut f, 0, None), 3, "{step}");
        }
    }

    #[test]
    fn two_early_ends_in_a_row_cost_one_start_and_three_cost_five() {
        for step in 1..=2 {
            let mut f = ran_well();
            assert_eq!([start(&mut f, step, None), start(&mut f, step, None)], [3, 3]);
            let once = f.clone();
            assert_eq!([start(&mut f, 0, None), start(&mut f, 0, None), start(&mut f, step, None), start(&mut f, 0, None)], [0, 3, 3, 3], "{step}");
            // The start with less in between says nothing of the one that ended early.
            f = once;
            assert_eq!([start(&mut f, 0, None), start(&mut f, step, None)], [0, 3]);
            for _ in 0..PAUSE {
                assert_eq!(start(&mut f, 0, None), step - 1);
            }
            assert_eq!(start(&mut f, 0, None), 3, "{step}");
        }
    }

    #[test]
    fn a_fault_while_drawing_is_step_3_not_step_2() {
        // The note written before the first map is drawn (after the start itself went well).
        let mut f = ran_well();
        let mut s = State::read(&f).unwrap().unwrap();
        assert_eq!(s.now, 0);
        s.now = 3;
        f = s.text();
        for started_before_finish in [false, true] {
            let mut s = State::read(&f).unwrap().unwrap();
            if started_before_finish {
                // The start's own finish came while the map was already being drawn: it must not take step 3 back.
                s.good(3);
                assert_eq!(s.now, 3);
            }
            s.named(true);
            assert_eq!(s.now, 3);
            let (level, why) = s.judge(true);
            assert_eq!(level, 2, "{why}");
            assert!(why.contains("drawing"), "{why}");
            assert_eq!(s.wait, [0, 0, PAUSE]);
        }
    }

    #[test]
    fn a_note_of_another_version_counts_for_nothing_not_even_off() {
        for old in ["0.3.2", "0.4.0"] {
            let t = format!("RykersMapDraw {old}\r\nproven 0\r\nwait 5 0 0\r\nbyhand 0\r\nmaps 0\r\nnow 0\r\nclosed -1\r\nend\r\npeople 0 0\r\n");
            assert_eq!(State::read(&t), Some(None), "{old}");
        }
    }

    #[test]
    fn a_fault_of_ours_and_a_start_that_hung_twice_are_never_forgiven() {
        let mut s = State { proven: 2, now: 1, ..State::default() };
        assert_eq!((s.judge(true).0, s.proven, s.wait), (0, 0, [PAUSE, 0, 0]));
        let mut f = ran_well();
        assert_eq!([start(&mut f, 1, Some(30_000)), start(&mut f, 0, None), start(&mut f, 1, Some(30_000)), start(&mut f, 0, None), start(&mut f, 0, None)], [3, 0, 3, 0, 0]);
    }

    /// As the versions 0.3.2 and 0.4.0 read a note: any line before the end that they don't know makes it a broken one.
    #[test]
    fn a_player_who_goes_back_to_an_older_file_gets_no_broken_note() {
        let t = State { proven: 2, early: 1, ..State::default() }.text();
        let known = ["RykersMapDraw", "proven", "wait", "byhand", "maps", "now", "closed"];
        let before: Vec<&str> = t.lines().take_while(|l| *l != "end").collect();
        assert!(before.iter().all(|l| known.contains(&l.split(' ').next().unwrap())), "{before:?}");
        assert!(t.lines().skip_while(|l| *l != "end").nth(1).unwrap().starts_with("people "));
    }

    #[test]
    fn a_note_of_a_newer_file_with_lines_unknown_here_is_not_a_broken_one() {
        let t = "RykersMapDraw 9.0.0\r\nproven 2\r\nwait 0 0 0\r\nmoon 3 full\r\nend\r\n";
        assert_eq!(State::read(t), Some(None));
        assert_eq!(State::read(&t[..t.len() - 5]), None, "cut short");
        assert_eq!(State::read(&t.replace("9.0.0", VERSION)), None);
    }

    /// Something that breaks the game each time from step `from` on, but only when step `now` is being taken (0: later,
    /// with a fault that names this file). At most two bad starts in a row, whatever it is.
    #[test]
    fn whatever_breaks_the_game_never_does_it_three_times_in_a_row() {
        for (from, now) in [(1, 1), (1, 2), (2, 2), (1, 0), (2, 0)] {
            let (mut f, mut ours, mut row, mut line) = (ran_well(), false, 0, String::new());
            for _ in 0..40 {
                let mut s = State::read(&f).unwrap().unwrap();
                s.named(ours);
                let (level, _) = s.judge(ours);
                ours = false;
                if level < from {
                    s.good(level);
                    (row, line) = (0, line + &level.to_string());
                } else {
                    // With less to do, the step it does is watched for as long as a whole start is.
                    if now == 0 {
                        s.good(level);
                        ours = true;
                    } else {
                        s.now = now.min(level);
                    }
                    (row, line) = (row + 1, line + "X");
                }
                f = s.text();
                assert!(row <= 2, "from {from}, at {now}: {line}");
            }
        }
    }
}
