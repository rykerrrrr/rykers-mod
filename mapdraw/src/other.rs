//! A Vodka this file was not tested with: a newer one, or a fork such as Vodka-RDNA. It is not turned away by its
//! version number any more, but nothing about it is taken for granted either:
//!
//! 1. the first hooks, as always; the game's camera has to fit what its upscaler is told;
//! 2. watching: each upscaler call has to be sent as a frame's end, each frame has to have its number, camera and
//!    G-buffer pass, and that pass has to lie on lists whose whole state is known ([`Checks`]);
//! 3. an empty draw: our draw is recorded into the pass with nothing in it, for some hundred frames;
//! 4. the first map, under the crash guard.
//!
//! One bad end anywhere in this and maps are off for that version of Vodka: until there is another version of this file,
//! or until the player asks for another try ([`again`]). There is no second try by itself, so the game never stops twice.
//!
//! Only where a map has lasted its ten minutes, a start that ends early in 1 or 2 is forgiven once: the game itself stops
//! there now and then, without this file too. The second one in a row counts.
//!
//! All this is kept in files of its own (`RykersMapDraw.other.start`, `RykersMapDraw.other.drawing`): what is noted for the
//! tested Vodka (`start`, `guard`) is neither read nor changed.

use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering::Relaxed};
use std::sync::{Mutex, OnceLock};

use crate::{Image, config, draw};

const HEAD: &str = concat!("RykersMapDraw ", env!("CARGO_PKG_VERSION"), " other");
/// In the line of the log that names such a Vodka; what is before it is the name and version.
pub(crate) const MARK: &str = ": every step is checked first, as only";
/// The most versions kept.
const MOST: usize = 32;

/// The one sentence for the player, whatever the reason was (that is in the log).
pub(crate) const TELL: &str = "Maps are off because they don't work with this version of Vodka yet. Everything else does.";

static CAREFUL: AtomicBool = AtomicBool::new(false);
/// Nothing (more) is done in this run: how it ends says nothing about this file.
static OVER: AtomicBool = AtomicBool::new(false);
static LASTED: AtomicU32 = AtomicU32::new(0);
static PASSED: AtomicBool = AtomicBool::new(false);
static STUCK: AtomicBool = AtomicBool::new(false);
static KEY: OnceLock<String> = OnceLock::new();
static NOTE: Mutex<Option<Note>> = Mutex::new(None);

/// The Vodka that runs is not the tested one.
pub(crate) fn careful() -> bool {
    CAREFUL.load(Relaxed)
}

fn fast() -> bool {
    std::env::var_os("RYKERS_MAPDRAW_FAST").is_some() || std::env::var_os("RYKERS_MAPDRAW_SECONDS").is_some()
}

/// Which Vodka this is: is it the tested one, and its name and version as the notes and the log have it.
pub(crate) fn identify(image: &Image, path: &str) -> (bool, String) {
    let version = crate::vodka_version(image);
    let rdna = path.to_ascii_lowercase().contains("vodka-rdna") || crate::sections(image).into_iter().any(names_rdna);
    let name = if rdna { "Vodka-RDNA" } else { "Vodka" };
    match version {
        Some(v) => (!rdna && v == crate::VODKA, format!("{name} {v}")),
        // Told apart by the file itself, so that another one gets a try of its own.
        None => (false, format!("{name} of no known version ({:08x}-{:x})", image.stamp, image.size)),
    }
}

/// Does this data name the program itself Vodka-RDNA (its data folder is called so)? The ordinary Vodka has the word too,
/// in notes about where a fix came from: "by/vodka-rdna 1d86ea3", "vodka-rdna #164".
fn names_rdna(data: &[u8]) -> bool {
    const W: &[u8] = b"vodka-rdna";
    let mut from = 0;
    while let Some(i) = data[from..].windows(W.len()).position(|w| w == W).map(|i| i + from) {
        let (before, after) = (if i == 0 { 0 } else { data[i - 1] }, data.get(i + W.len()).copied().unwrap_or(0));
        if !b"/ (,`\"\n".contains(&before) && !b" ,.;:')`\"#\n".contains(&after) {
            return true;
        }
        from = i + W.len();
    }
    false
}

#[derive(Clone, Debug, Default, PartialEq)]
struct Note {
    bad: Vec<String>,
    /// Versions a map has lasted its ten minutes on.
    good: Vec<String>,
    /// The step being taken (0: none), and the version that ran last.
    now: u32,
    key: String,
    /// The version whose last start ended early, and that was forgiven.
    once: String,
}

impl Note {
    fn text(&self) -> String {
        let mut t = format!("{HEAD}\r\n");
        self.bad.iter().for_each(|b| t += &format!("bad {b}\r\n"));
        self.good.iter().for_each(|g| t += &format!("good {g}\r\n"));
        if !self.once.is_empty() {
            t += &format!("once {}\r\n", self.once);
        }
        t + &format!("now {} {}\r\nend\r\nThis file goes with RykersMapDraw.dll. To try maps again, it may be deleted while the game is closed.\r\n", self.now, self.key)
    }

    /// As `start::State::read`: `None` broken, `Some(None)` of another version of this file, so nothing in it counts.
    fn read(text: &str) -> Option<Option<Note>> {
        let mut lines = text.lines();
        let head = lines.next()?;
        if !(head.starts_with("RykersMapDraw ") && head.ends_with(" other")) {
            return None;
        }
        let mut n = Note::default();
        for l in lines {
            match l.split_once(' ') {
                Some(("bad", k)) => n.bad.push(k.into()),
                Some(("good", k)) => n.good.push(k.into()),
                Some(("once", k)) => n.once = k.into(),
                Some(("now", r)) => {
                    let (step, key) = r.split_once(' ').unwrap_or((r, ""));
                    (n.now, n.key) = (step.parse().ok()?, key.into());
                }
                None if l == "end" => return Some((head == HEAD).then_some(n)),
                // A newer file may write more.
                _ if head != HEAD => {}
                _ => return None,
            }
        }
        None
    }

    fn blame(&mut self, key: &str) {
        self.good.retain(|k| k != key);
        self.once.clear();
        if !key.is_empty() && !self.bad.iter().any(|k| k == key) {
            self.bad.push(key.into());
            let more = self.bad.len().saturating_sub(MOST);
            self.bad.drain(..more);
        }
    }

    /// The step has lasted. True: there is something new to write down.
    fn lasted(&mut self) -> bool {
        let was = (std::mem::take(&mut self.now), std::mem::take(&mut self.once));
        was.0 != 0 || !was.1.is_empty()
    }

    /// How the last run on such a Vodka ended. `trial`: the crash guard's file still says that something was new.
    fn judge(&mut self, trial: bool, last: &crate::log::Last) {
        if self.now != 0 || trial {
            let key = self.key.clone();
            if (1..=2).contains(&self.now) && !trial && !last.ours && self.once != key && self.good.contains(&key) {
                self.once = key;
            } else {
                self.blame(&key);
            }
        }
        if let Some(k) = last.other.as_deref()
            && last.fault
            && (last.ours || !self.good.iter().any(|g| g == k))
        {
            self.blame(k);
        }
        self.now = 0;
    }
}

fn places() -> [PathBuf; 2] {
    [config::beside("other.start"), std::env::temp_dir().join("RykersMapDraw.other.start")]
}

/// The whole note or the old one is there, never half of one: written beside it, then put in its place.
fn write(n: &Note) -> bool {
    let text = n.text();
    let put = |p: &PathBuf| -> std::io::Result<()> {
        use std::io::Write;
        let new = p.with_extension("new");
        let mut f = std::fs::File::create(&new)?;
        f.write_all(text.as_bytes())?;
        f.sync_data()?;
        drop(f);
        std::fs::rename(&new, p).inspect_err(|_| {
            let _ = std::fs::remove_file(&new);
        })
    };
    places().iter().any(|p| put(p).is_ok())
}

/// At every start, on any Vodka, before anything is hooked: did the last run on a Vodka that wasn't tested end badly?
/// `Err`: this one may not go on.
pub(crate) fn look(tested: bool, key: &str, last: &crate::log::Last) -> Result<(), &'static str> {
    let _ = KEY.set(key.into());
    let text = places().iter().filter_map(|p| Some((std::fs::metadata(p).ok()?.modified().ok()?, std::fs::read(p).ok()?))).reduce(|a, b| if b.0 > a.0 { b } else { a }).map(|(_, b)| String::from_utf8_lossy(&b).into_owned());
    let trial = crate::guard::other_trial();
    let read = text.as_deref().map(Note::read);
    if tested {
        // Only what went wrong is written down, and only if something did.
        if let None | Some(Some(_)) = read {
            let was = read.flatten().flatten().unwrap_or_default();
            let mut n = was.clone();
            n.judge(trial, last);
            if n != was && write(&n) {
                crate::guard::other_clear();
            }
        }
        return Ok(());
    }
    CAREFUL.store(true, Relaxed);
    let mut n = match read {
        // Not to be read: whatever it said, no try of this one before the player asks.
        Some(None) => Note { bad: vec![key.into()], ..Note::default() },
        r => r.flatten().flatten().unwrap_or_default(),
    };
    n.judge(trial, last);
    n.key = key.into();
    let bad = n.bad.iter().any(|b| b == key);
    let kept = write(&n);
    if kept {
        crate::guard::other_clear();
    }
    *NOTE.lock().unwrap_or_else(|e| e.into_inner()) = Some(n);
    if bad {
        OVER.store(true, Relaxed);
        crate::NEEDS.store(crate::NEEDS_ASKING, Relaxed);
        return Err("the game stopped with maps on this version of Vodka before, so they stay off for it until there is another version of this file, or until the player asks for another try");
    }
    if !kept {
        OVER.store(true, Relaxed);
        return Err("nothing can be written beside this file or in the folder for temporary files, so a bad start could not be told apart");
    }
    Ok(())
}

fn with<T>(f: impl FnOnce(&mut Note) -> T) -> Option<T> {
    NOTE.lock().unwrap_or_else(|e| e.into_inner()).as_mut().map(f)
}

/// Before step `k` is taken. False: it can't be written down, so it may not be taken.
pub(crate) fn step(k: u32) -> bool {
    with(|n| {
        // The end of the game has been written down, or is just about to be.
        if crate::guard::ending() {
            return false;
        }
        n.now = k;
        write(n)
    })
    .unwrap_or(false)
}

/// The a.b.c of this Vodka, or "?".
pub(crate) fn version() -> &'static str {
    let last = KEY.get().and_then(|k| k.rsplit(' ').next()).unwrap_or("?");
    if last.split('.').count() == 3 && last.bytes().all(|b| b.is_ascii_digit() || b == b'.') { last } else { "?" }
}

pub(crate) fn proven(k: u32) -> bool {
    LASTED.load(Relaxed) >= k
}

fn rest() {
    with(|n| {
        if n.lasted() {
            write(n);
        }
    });
}

/// Step `k` has lasted; `last`: for now none follows. Else it still counts until the next one is written down.
pub(crate) fn lasts(k: u32, last: bool) {
    LASTED.fetch_max(k, Relaxed);
    if last {
        rest();
    }
}

/// Watching has lasted, or the first map its first seconds.
pub(crate) fn well() {
    rest();
}

/// A map has lasted its ten minutes.
pub(crate) fn proved() {
    let key = KEY.get().map_or("", String::as_str);
    with(|n| {
        if careful() && !n.good.iter().any(|g| g == key) {
            n.good.push(key.into());
            write(n);
        }
    });
}

/// The end of the process, perhaps with a lock held by a thread that is gone.
fn at_end(f: impl FnOnce(&mut Note)) {
    if !careful() || OVER.load(Relaxed) {
        return;
    }
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        for _ in 0..100 {
            if let Ok(mut g) = NOTE.try_lock() {
                if let Some(n) = g.as_mut() {
                    let was = n.clone();
                    f(n);
                    if *n != was {
                        write(n);
                    }
                }
                return;
            }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
    }));
}

/// Closed as a game is closed, `quiet` ms after its last sign of life. After 5 s without one it may have hung.
pub(crate) fn closed(quiet: u64) {
    if quiet < 5000 {
        at_end(|n| n.now = 0);
    }
}

/// The game ended itself with an error. Until a map has lasted, that counts whoever was at fault.
pub(crate) fn crashed() {
    let key = KEY.get().map_or("", String::as_str);
    at_end(|n| {
        if n.now == 0 && !n.good.iter().any(|g| g == key) {
            n.blame(key);
        }
    });
}

/// The graphics card was lost: there is no stack that could say whose fault it was.
pub(crate) fn lost() {
    if careful() {
        let key = KEY.get().map_or("", String::as_str);
        with(|n| {
            n.blame(key);
            n.now = 0;
            write(n);
        });
        OVER.store(true, Relaxed);
        crate::NEEDS.store(crate::NEEDS_ASKING, Relaxed);
    }
}

/// The player asks for another try on this version: from the next start on. False: there is nothing to try again.
pub(crate) fn again() -> bool {
    if !careful() || !crate::is_off() {
        return false;
    }
    let key = KEY.get().map_or("", String::as_str);
    let done = with(|n| {
        let there = n.bad.len();
        n.bad.retain(|b| b != key);
        n.now = 0;
        n.bad.len() != there && write(n)
    })
    .unwrap_or(false);
    if done {
        OVER.store(true, Relaxed);
        crate::guard::other_clear();
        crate::NEEDS.store(crate::NEEDS_RESTART, Relaxed);
        crate::tell_state();
        say!("the player asked for another try with this Vodka: at the next start");
    }
    done
}

/// Everything about this Vodka was as it has to be: our draw may be recorded.
pub(crate) fn passed() -> bool {
    PASSED.load(Relaxed)
}

/// Long after the game is there, its card or its upscaler call still never came by here.
pub(crate) fn stuck() -> bool {
    STUCK.load(Relaxed)
}

pub(crate) fn set_stuck(on: bool, what: &str) {
    if on && !STUCK.swap(true, Relaxed) {
        say!("{what}: with this Vodka that may never come. Nothing is drawn until it does");
    } else if !on {
        STUCK.store(false, Relaxed);
    }
}

/// Recordings of the empty draw that have to go by, and for how long, before a map is put into it.
pub(crate) fn empties() -> (u32, f32) {
    if fast() { (5, 0.0) } else { (300, 5.0) }
}

/// What came by in some seconds.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub(crate) struct Tally {
    pub(crate) calls: u32,
    pub(crate) bad_cameras: u32,
    pub(crate) ends: u32,
    pub(crate) passes: u32,
    pub(crate) frames: u32,
    pub(crate) unknown: u32,
}

impl Tally {
    fn since(self, b: Tally) -> Tally {
        let d = |a: u32, b: u32| a.wrapping_sub(b);
        Tally { calls: d(self.calls, b.calls), bad_cameras: d(self.bad_cameras, b.bad_cameras), ends: d(self.ends, b.ends), passes: d(self.passes, b.passes), frames: d(self.frames, b.frames), unknown: d(self.unknown, b.unknown) }
    }

    /// `None`: as it has to be. A few frames are on their way at any moment.
    fn wrong(self) -> Option<&'static str> {
        let nearly = |a: u32, of: u32| (a + 4) * 20 >= of * 19;
        if self.bad_cameras * 20 > self.calls {
            Some("the game's camera is not the one its upscaler is told of")
        } else if !nearly(self.ends, self.calls) || !nearly(self.calls, self.ends) {
            Some("the ends of the game's frames are not seen when they are sent")
        } else if self.passes == 0 {
            Some("the game's picture is not put together from the parts this file knows")
        } else if self.unknown * 20 > self.passes {
            Some("the game's picture is drawn in a way this file doesn't know")
        } else if !nearly(self.frames, self.calls) {
            Some("the game's picture and its frames don't fit together")
        } else {
            None
        }
    }
}

/// The checks while watching.
#[derive(Default)]
pub(crate) struct Checks {
    last: Option<Tally>,
    fine: u32,
    wrong: u32,
}

impl Checks {
    /// Every round of `watch` once the lists are looked at. `Err`: this Vodka doesn't fit.
    pub(crate) fn round(&mut self) -> Result<(), &'static str> {
        let (calls, frames, most) = if fast() { (8, 16, 20) } else { (60, 300, 200) };
        let now = draw::tally();
        let last = *self.last.get_or_insert(now);
        let d = now.since(last);
        if passed() || d.calls < calls {
            return Ok(());
        }
        self.last = Some(now);
        match d.wrong() {
            None => {
                self.fine += d.calls;
                if self.fine >= frames {
                    PASSED.store(true, Relaxed);
                    crate::log::step(&format!("all checks of this Vodka passed over {} frames; the last ones: {d:?}", self.fine));
                }
                Ok(())
            }
            Some(why) => {
                self.fine = 0;
                self.wrong += 1;
                // A menu, a loading screen or a film has no such picture either: it gets minutes of frames.
                if matches!(self.wrong, 1 | 10 | 100) {
                    say!("not as it has to be yet: {why} ({d:?})");
                }
                if self.wrong >= most { Err(why) } else { Ok(()) }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::log::Last;

    fn last(other: Option<&str>, fault: bool, ours: bool) -> Last {
        Last { other: other.map(Into::into), fault, ours }
    }

    #[test]
    fn a_note_is_read_as_written_and_a_new_file_starts_afresh() {
        let n = Note { bad: vec!["Vodka-RDNA 1.5.0".into(), "Vodka of no known version (1-2)".into()], good: vec!["Vodka 0.9.0".into()], now: 3, key: "Vodka 0.9.1".into(), once: "Vodka 0.9.0".into() };
        let t = n.text();
        assert_eq!(Note::read(&t), Some(Some(n.clone())));
        assert_eq!(Note::read(&t.replace(env!("CARGO_PKG_VERSION"), "0.0.1")), Some(None));
        for cut in 0..t.find("\nend").unwrap() + 3 {
            assert_eq!(Note::read(&t[..cut]), None, "{cut}");
        }
    }

    #[test]
    fn one_bad_end_is_the_last_one_for_that_version_only() {
        let mut n = Note { now: 1, key: "Vodka 0.9.0".into(), ..Note::default() };
        n.judge(false, &last(None, false, false));
        assert_eq!((n.bad.as_slice(), n.now), (&["Vodka 0.9.0".to_string()][..], 0));
        n.key = "Vodka 0.9.1".into();
        n.judge(false, &last(None, false, false));
        assert_eq!(n.bad.len(), 1);
        n.judge(true, &last(None, false, false));
        assert_eq!(n.bad.len(), 2);
    }

    #[test]
    fn where_a_map_has_lasted_one_early_end_is_forgiven_and_no_more() {
        let k = "Vodka 0.9.2";
        let proven = Note { good: vec![k.into()], key: k.into(), ..Note::default() };
        let quiet = last(None, false, false);
        for step in 1..=2 {
            let mut n = Note { now: step, ..proven.clone() };
            n.judge(false, &quiet);
            assert!(n.bad.is_empty() && n.good.len() == 1, "{step}");
            let mut n = Note::read(&n.text()).unwrap().unwrap();
            // The next start lasts: then it is a first time again. If it ends early too, that was the last one.
            let mut fine = n.clone();
            fine.lasted();
            fine.now = step;
            fine.judge(false, &quiet);
            assert!(fine.bad.is_empty(), "{step}");
            n.now = step;
            n.judge(false, &quiet);
            assert_eq!(n.bad, [k], "{step}");
        }
        // Not where no map has lasted, not while drawing begins, not with a map on trial, not with a fault of ours.
        for (note, trial, end) in [(Note { good: vec![], now: 1, ..proven.clone() }, false, last(None, false, false)), (Note { now: 3, ..proven.clone() }, false, last(None, false, false)), (Note { now: 1, ..proven.clone() }, true, last(None, false, false)), (Note { now: 1, ..proven.clone() }, false, last(Some(k), true, true))] {
            let mut n = note;
            n.judge(trial, &end);
            assert_eq!(n.bad, [k]);
        }
    }

    #[test]
    fn a_note_of_a_newer_file_is_not_a_broken_one() {
        assert_eq!(Note::read("RykersMapDraw 9.0.0 other\r\nmoon full\r\nnow 0 x\r\nend\r\n"), Some(None));
        assert_eq!(Note::read("RykersMapDraw 9.0.0 other\r\nmoon full\r\nno"), None);
    }

    #[test]
    fn a_fault_counts_until_a_map_has_lasted_and_ours_always() {
        let k = "Vodka 0.9.0";
        for (good, ours, blamed) in [(false, false, true), (false, true, true), (true, false, false), (true, true, true)] {
            let mut n = Note { key: k.into(), good: if good { vec![k.into()] } else { vec![] }, ..Note::default() };
            n.judge(false, &last(Some(k), true, ours));
            assert_eq!(n.bad.len() == 1, blamed, "{good} {ours}");
        }
        let mut n = Note::default();
        n.judge(false, &last(None, true, true));
        assert!(n.bad.is_empty(), "a fault on the tested Vodka is not this note's");
    }

    #[test]
    fn the_word_in_a_note_about_a_fix_is_not_the_name() {
        for t in ["/// VGLALALA, vodka-rdna #164 (x)", "via VGLALALA/vodka-rdna 6b35050", "(vodka-rdna #159)", "nothing"] {
            assert!(!names_rdna(t.as_bytes()), "{t}");
        }
        for t in ["app.vglalala.vodka-rdna", "LARP_DATA_DIRvodka-rdnadata", "x\\vodka-rdna\\data"] {
            assert!(names_rdna(t.as_bytes()), "{t}");
        }
    }

    #[test]
    fn only_frames_that_fit_pass() {
        // As in the real game on 0.8.1 (log: ten seconds of watching).
        let good = Tally { calls: 375, bad_cameras: 0, ends: 375, passes: 3375, frames: 375, unknown: 0 };
        assert_eq!(good.wrong(), None);
        for bad in [Tally { bad_cameras: 40, ..good }, Tally { ends: 100, ..good }, Tally { ends: 900, ..good }, Tally { passes: 0, frames: 0, ..good }, Tally { frames: 200, ..good }, Tally { unknown: 1000, ..good }] {
            assert!(bad.wrong().is_some(), "{bad:?}");
        }
    }
}
