//! The crash guard: a small file that is there while a map is new on the screen. If the game stops by itself then, the
//! file stays, and the next start is without maps.
//!
//! - `first`: a map not seen before in this run is being put on the card or has been drawn for less than ten seconds.
//!   A run that ends so costs the next one its maps, at once.
//! - `later`: the ten minutes after that. A game may also be closed by force or stop for a reason of its own, so only
//!   the second such end in a row counts.
//! - `people`, `people-later`: the same two, with a person among what is new. People are blamed first then: the next run
//!   has its maps but no people (`start` keeps count of that). If it was the map after all, it dies once more without them
//!   and is found out as above.
//! - `waits`: nothing is new; the file only keeps how many ends in a row there were.
//!
//! It lies beside our file, or in the folder for temporary files if nothing can be written there. With no place at all
//! nothing is drawn: a crash could come again at every start.

use std::collections::HashSet;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering::{Relaxed, SeqCst}};
use std::sync::{Mutex, OnceLock};
use std::time::Instant;

use windows::Win32::Storage::FileSystem::DeleteFileW;
use windows::core::PCWSTR;

use crate::config;

#[derive(Clone, Copy, PartialEq, Debug)]
enum Stage {
    Idle,
    First,
    /// On trial, but nobody has looked at it for a minute (a model asked for ahead): the file says `waits` until then.
    Asleep,
    Later,
}

struct Guard {
    stage: Stage,
    /// When this stage began to count: at the first picture with the new map in it.
    since: Option<Instant>,
    armed: Instant,
    /// Frames drawn when it was armed.
    drawn: u32,
    /// Ends in a row in the later stage, this one not counted.
    ends: u32,
    /// What lasted its ten seconds in this run, and what is on trial now.
    proven: HashSet<String>,
    trial: Vec<String>,
    /// A person is or was among them.
    people: bool,
}

impl Guard {
    fn word(&self) -> &'static str {
        match (self.stage == Stage::First, self.people) {
            (true, false) => "first",
            (true, true) => "people",
            (false, false) => "later",
            (false, true) => "people-later",
        }
    }
}

/// What the file of the last run says: ends in a row that count for the maps (`u32::MAX`: at once), and whether people
/// are to blame.
fn judge(text: &str) -> (u32, bool) {
    let mut w = text.split_whitespace();
    let (word, n) = (w.next().unwrap_or(""), w.next().and_then(|n| n.parse::<u32>().ok()).unwrap_or(0));
    match word {
        "waits" => (n, false),
        "later" => (n.saturating_add(1), false),
        "people" => (n, true),
        "people-later" if n >= 1 => (n, true),
        "people-later" => (1, false),
        _ => (u32::MAX, false),
    }
}

static GUARD: Mutex<Option<Guard>> = Mutex::new(None);
/// The file is there and says that a map is on trial (read when the game ends, without a lock).
static UP: AtomicBool = AtomicBool::new(false);
/// The game is ending as it should. Our own threads run on until Windows stops them: what they begin now is nobody's fault.
static ENDING: AtomicBool = AtomicBool::new(false);

pub(crate) fn ending() -> bool {
    ENDING.load(SeqCst)
}

/// Before that end is written down.
pub(crate) fn set_ending() {
    ENDING.store(true, SeqCst);
}

/// The two places as Windows wants them: made ready, as the end of a process is no time to ask for memory.
static WIDE: OnceLock<[Vec<u16>; 2]> = OnceLock::new();

/// Seconds of the two stages (short in the test program, whose runs last seconds).
fn lengths() -> (f32, f32) {
    static FAST: OnceLock<bool> = OnceLock::new();
    if *FAST.get_or_init(|| std::env::var_os("RYKERS_MAPDRAW_FAST").is_some()) { (0.5, 600.0) } else { (10.0, 600.0) }
}

fn places_of(other: bool) -> [PathBuf; 2] {
    let ending = if other { "other.drawing" } else { "drawing" };
    [config::beside(ending), std::env::temp_dir().join(format!("RykersMapDraw.{ending}"))]
}

/// A Vodka that wasn't tested has a file of its own: how its runs end says nothing of the tested one.
fn places() -> [PathBuf; 2] {
    places_of(crate::other::careful())
}

/// Did the last run on a Vodka that wasn't tested end while something was new? There the first time counts.
pub(crate) fn other_trial() -> bool {
    places_of(true).iter().filter_map(|p| std::fs::read(p).ok()).any(|t| !t.starts_with(b"waits"))
}

pub(crate) fn other_clear() {
    for p in places_of(true) {
        let _ = std::fs::remove_file(p);
    }
}

fn remove() {
    for p in places() {
        let _ = std::fs::remove_file(p);
    }
}

/// Writes the file; false: nowhere.
fn write(word: &str, ends: u32) -> bool {
    let ok = !ending() && put(word, ends);
    // The end may have come in the middle of it, and found nothing yet to take away.
    if ending() {
        remove();
        return false;
    }
    ok
}

fn put(word: &str, ends: u32) -> bool {
    let text = format!("{word} {ends}\r\nRykers Map Draw shows a map that is new in this run. If the game stops by itself now, a start without maps follows. This file goes by itself.\r\n");
    let [a, b] = places();
    if std::fs::write(&a, &text).is_ok() {
        return true;
    }
    static TOLD: AtomicBool = AtomicBool::new(false);
    let ok = std::fs::write(&b, &text).is_ok();
    if ok && !TOLD.swap(true, Relaxed) {
        say!("the crash guard can't be written beside this file; it is in the folder for temporary files now");
    }
    ok
}

/// At the start: may this run draw? `Err`: why not.
pub(crate) fn look() -> Result<(), &'static str> {
    WIDE.get_or_init(|| places().map(|p| p.as_os_str().to_string_lossy().encode_utf16().chain([0]).collect()));
    let text = places().iter().find_map(|p| std::fs::read_to_string(p).ok());
    let mut ends = 0;
    if let Some(t) = text {
        let (n, people) = judge(&t);
        ends = n;
        remove();
        if people {
            ends = ends.min(1);
            crate::draw::people_off(if crate::start::people_died() {
                "the game stopped again while new people were shown; they come back by themselves after some good starts"
            } else {
                "the last run stopped while new people were shown; the next one tries again"
            });
        } else if ends >= 2 {
            crate::NEEDS.store(crate::NEEDS_RESTART, Relaxed);
            // The same thing twice in a row, with a good start between: not a third time so soon.
            if ends == u32::MAX && crate::start::map_died() {
                return Err("the game stopped twice in the first seconds of a map, so maps are off now; they come back by themselves after some good starts");
            }
            return Err(if ends == u32::MAX { "the last run stopped in the first seconds of a map, so this run is without maps; the next one tries again" } else { "the last two runs stopped while a map was shown, so this run is without maps; the next one tries again" });
        }
        if ends > 0 {
            say!("the last run stopped by itself, or was closed by force, within ten minutes of a new map; once more in a row and the run after is without maps");
            write("waits", ends);
        }
    }
    *GUARD.lock().unwrap_or_else(|e| e.into_inner()) = Some(Guard { stage: Stage::Idle, since: None, armed: Instant::now(), drawn: 0, ends, proven: HashSet::new(), trial: Vec::new(), people: false });
    if crate::start::people_rest() {
        crate::draw::people_off("they rest for some starts, because the game stopped twice while they were shown");
    }
    Ok(())
}

/// The file that a mesh stands for: a big map's pieces are one thing.
fn thing(file: &str) -> String {
    match file.find("/chunks/") {
        Some(i) => file[..i].to_string(),
        None => file.to_string(),
    }
}

/// Before `file` goes onto the card. False: the guard can't be written anywhere, so nothing may be drawn.
pub(crate) fn arm(file: &str, drawn: u32, person: bool) -> bool {
    let mut g = GUARD.lock().unwrap_or_else(|e| e.into_inner());
    let Some(g) = g.as_mut() else { return false };
    let t = thing(file);
    if g.proven.contains(&t) || g.trial.contains(&t) {
        return true;
    }
    let was = (g.stage, g.people);
    (g.stage, g.people) = (Stage::First, g.people || person);
    if !write(g.word(), g.ends) {
        (g.stage, g.people) = was;
        return false;
    }
    UP.store(true, Relaxed);
    g.trial.push(t);
    (g.since, g.armed, g.drawn) = (None, Instant::now(), drawn);
    true
}

/// About twenty times a second: `drawn` is how many frames had a map so far.
pub(crate) fn round(drawn: u32) {
    let mut g = GUARD.lock().unwrap_or_else(|e| e.into_inner());
    let Some(g) = g.as_mut() else { return };
    let (first, later) = lengths();
    if g.stage != Stage::Idle && g.since.is_none() && drawn != g.drawn {
        g.since = Some(Instant::now());
    }
    let lasted = g.since.map_or(0.0, |s| s.elapsed().as_secs_f32());
    match g.stage {
        Stage::Idle => {}
        // It is there but nobody looks at it (a model asked for ahead): not on trial, but not proven either.
        Stage::First if g.since.is_none() && g.armed.elapsed().as_secs() >= 60 => {
            g.stage = Stage::Asleep;
            UP.store(false, Relaxed);
            write("waits", g.ends);
        }
        Stage::Asleep if g.since.is_some() => {
            g.stage = Stage::First;
            write(g.word(), g.ends);
            UP.store(true, Relaxed);
        }
        Stage::First if lasted >= first => {
            let trial = std::mem::take(&mut g.trial);
            g.proven.extend(trial);
            g.stage = Stage::Later;
            crate::start::map_lasts(g.people);
            write(g.word(), g.ends);
        }
        Stage::Later if lasted >= later => {
            g.stage = Stage::Idle;
            (g.ends, g.people) = (0, false);
            UP.store(false, Relaxed);
            remove();
            crate::other::proved();
        }
        _ => {}
    }
}

/// The game ends as it should: that is no crash (a crash doesn't come by here). Only two calls of Windows', no memory
/// asked for: Vodka has ended the other threads by now, and one of them may have held a lock.
pub(crate) fn good_end() {
    if UP.load(Relaxed)
        && let Some(w) = WIDE.get()
    {
        UP.store(false, Relaxed);
        for p in w {
            // SAFETY: a text with a zero at its end that lives as long as the process.
            let _ = unsafe { DeleteFileW(PCWSTR(p.as_ptr())) };
        }
    }
}

/// The drawing is off for the rest of the run: nothing is on trial any more.
pub(crate) fn rest() {
    if UP.swap(false, Relaxed) {
        remove();
    }
}

/// The graphics device was lost: the file stays as it is, also when the game then ends as it should.
pub(crate) fn bad_end() {
    UP.store(false, Relaxed);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_pieces_of_a_big_map_are_one_thing() {
        assert_eq!(thing("gmod/town/chunks/px512/a.glb"), thing("gmod/town/chunks/b.glb"));
        assert_ne!(thing("hl2/a.glb"), thing("hl2/b.glb"));
    }

    #[test]
    fn people_are_blamed_before_the_maps() {
        assert_eq!(judge("first 0\r\nx"), (u32::MAX, false));
        assert_eq!(judge("later 1\r\nx"), (2, false));
        assert_eq!(judge("waits 1\r\nx"), (1, false));
        assert_eq!(judge("people 0\r\nx"), (0, true));
        // Once within ten minutes says nothing yet; twice in a row costs the people, never the maps.
        assert_eq!(judge("people-later 0\r\nx"), (1, false));
        assert_eq!(judge("people-later 1\r\nx"), (1, true));
        assert_eq!(judge("").0, u32::MAX);
    }
}
