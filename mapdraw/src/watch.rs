//! The one thread that is there from the start. It takes the steps of a start one after another (see `start`), each only
//! when the one before has gone well, and writes down what came of it, so that one start's log tells what works.

use std::sync::atomic::{AtomicBool, Ordering::Relaxed};
use std::time::{Duration, Instant};

use crate::{draw, log, other, start, title};

unsafe extern "C" {
    fn hook_lists() -> i32;
    fn box_age() -> u64;
    fn box_quiet() -> u64;
    fn box_console_first();
    fn box_faults_last();
    fn box_thread();
}

/// Vodka has made a device.
static DEVICE: AtomicBool = AtomicBool::new(false);
/// All steps of this start have lasted.
static THROUGH: AtomicBool = AtomicBool::new(false);

pub(crate) fn device_made() {
    DEVICE.store(true, Relaxed);
}

pub(crate) fn through() -> bool {
    THROUGH.load(Relaxed)
}

struct Lengths {
    /// Seconds a step must last, and the calls or frames there must be in it.
    step: f32,
    calls: u32,
    /// Seconds after which a start is good that has nothing more to show (no hooks, or the upscaler off).
    alone: f32,
}

fn lengths() -> Lengths {
    // The test programs last seconds, not minutes.
    if let Some(s) = std::env::var("RYKERS_MAPDRAW_SECONDS").ok().and_then(|s| s.parse::<f32>().ok()) {
        return Lengths { step: s, calls: 5, alone: s };
    }
    if std::env::var_os("RYKERS_MAPDRAW_FAST").is_some() { Lengths { step: 0.2, calls: 5, alone: 0.2 } } else { Lengths { step: 20.0, calls: 100, alone: 150.0 } }
}

/// The report card: what this start has shown so far.
#[derive(Clone, Copy, PartialEq, Default)]
struct Card {
    device: bool,
    game: bool,
    upscaler: bool,
    lists: bool,
    passes: bool,
    good: bool,
    drawn: bool,
    lost: bool,
}

impl Card {
    fn now(lists: bool) -> Card {
        let (sent, passes) = draw::seen();
        Card { device: DEVICE.load(Relaxed), game: title::known(), upscaler: draw::calls() > 0, lists: lists && sent > 0, passes: passes > 0, good: draw::GOOD.load(Relaxed), drawn: draw::drawn() > 0, lost: crate::is_off() }
    }

    fn text(self) -> String {
        let m = |ok: bool| if ok { "ok" } else { "not yet" };
        format!(
            "graphics card opened: {} | game found: {} | game calls its upscaler: {} | game's lists looked at: {} | its picture found: {} | camera and frames fit: {} | something of ours drawn: {}{}",
            m(self.device), m(self.game), m(self.upscaler), m(self.lists), m(self.passes), m(self.good), m(self.drawn), if self.lost { " | SWITCHED OFF, see above" } else { "" }
        )
    }
}

pub(crate) fn run() {
    let _ = std::thread::Builder::new().name("rykers-map-start".into()).spawn(|| {
        if std::panic::catch_unwind(rounds).is_err() {
            crate::off("a fault on the thread that watches the start");
        }
    });
}

fn rounds() {
    let (l, level) = (lengths(), start::level());
    // SAFETY: keeps a handle of this thread.
    unsafe { box_thread() };
    if level == 0 {
        std::thread::sleep(Duration::from_secs_f32(l.alone));
        if start::well() {
            log::step("this start went well (without anything of this file)");
        }
        return;
    }
    say!("the game may show nothing at all for up to a minute now. That is normal: leave its black start window open");
    let (mut wrap, mut first_told) = (title::Wrap::default(), false);
    let (mut open, mut calling) = (None::<Instant>, None::<Instant>);
    let (mut device, mut game, mut wrapped, mut lists) = (false, false, None::<Instant>, None::<(Instant, u32)>);
    // Only for a Vodka that wasn't tested: its checks, and calls with a camera that fits (from, bad ones from, fits, rounds in vain).
    let (mut checks, mut lens) = (other::Checks::default(), (0u32, 0u32, false, 0u32));
    let (mut second, mut noted) = (l.step, false);
    let (mut card, mut next_word, mut slow) = (Card::default(), 10u64, Instant::now());
    loop {
        let busy = wrapped.is_none() && DEVICE.load(Relaxed) && title::known();
        std::thread::sleep(Duration::from_millis(if busy { 5 } else if through() { 500 } else { 20 }));
        // SAFETY: plain calls into the black box.
        let (age, quiet) = unsafe { (box_age() as f32 / 1000.0, box_quiet() as f32 / 1000.0) };
        if DEVICE.load(Relaxed) && !std::mem::replace(&mut device, true) {
            // Vodka has set up its own answer to a closed window by now.
            // SAFETY: as above.
            unsafe {
                box_console_first();
                box_faults_last();
            }
            open = Some(Instant::now());
            log::step(&format!("the graphics card is open, {age:.1} s after the start"));
        }
        if title::known() && !std::mem::replace(&mut game, true) {
            log::step(&format!("the game's own file is there, {age:.1} s after the start"));
        }
        if !crate::is_off() && device && game && (wrapped.is_none() || slow.elapsed().as_secs() >= 2) {
            slow = Instant::now();
            if wrap.round() && wrapped.is_none() {
                wrapped = Some(Instant::now());
                log::step("the game's upscaler call is seen from now on");
            }
            if let Some(w) = wrapped {
                draw::watch_upscaler(if lists.is_none() { w.elapsed().as_secs_f32() } else { 0.0 });
            }
        }
        if other::careful() && !crate::is_off() {
            let t = draw::tally();
            if !lens.2 && t.calls.wrapping_sub(lens.0) >= l.calls {
                lens.2 = t.bad_cameras.wrapping_sub(lens.1) * 20 <= t.calls.wrapping_sub(lens.0);
                (lens.0, lens.1, lens.3) = (t.calls, t.bad_cameras, lens.3 + 1);
                if !lens.2 && lens.3 >= if l.calls < 100 { 20 } else { 150 } {
                    crate::off_unfit("the game's camera is not the one its upscaler is told of");
                }
            }
            if lists.is_some()
                && let Err(why) = checks.round()
            {
                crate::off_unfit(why);
            }
            other::set_stuck(age >= l.alone.max(5.0) && title::known() && wrapped.is_none(), if device { "the game's upscaler call has not come by" } else { "the graphics card was not opened by the call this file knows" });
        }
        // The first hooks: fine when they have lasted a while with the game drawing, or for long without.
        // Counted from the game's first picture, not from the start: a card may be lost when a queue is made in the first
        // moments of the game's window (seen without this file too, NVIDIA), and the next step makes one of ours.
        let calls = draw::calls();
        if calls > 0 && calling.is_none() {
            calling = Some(Instant::now());
        }
        // A start that does no more than this step watches it for as long as a whole start is: if what broke the game in
        // the step after it was this one, it is found out here.
        let long = if level == 1 { 2.0 } else { 1.0 };
        let settled = calling.is_some_and(|c| c.elapsed().as_secs_f32() >= l.step * long) && calls >= l.calls;
        let first = settled || open.is_some_and(|o| o.elapsed().as_secs_f32() >= l.alone);
        if !through() && lists.is_none() {
            // Also when an earlier start has shown it: the note must not say for hours that this step is being taken.
            if first && !std::mem::replace(&mut first_told, true) {
                start::lasts(1, calls == 0);
                log::step("1 of 3 has lasted: the first hooks do no harm");
            }
            if first && (level == 1 || crate::is_off()) {
                finish(level);
            } else if level >= 2 && settled && start::proven(1) && !crate::is_off() && (lens.2 || !other::careful()) {
                if start::step(2) {
                    log::step("2 of 3: the game's drawing lists are looked at from now on");
                    // SAFETY: called once, from here.
                    if unsafe { hook_lists() } == 0 {
                        crate::off_unfit("the game's queue was not seen being made");
                    }
                    // Where it has lasted before, and nothing went wrong since, a map may come after some hundred frames.
                    // The note stays for the whole step: what breaks the game later in it must not come again for ever.
                    // (The step before keeps its length: it is there for the first moments of the game's window.)
                    if start::known() {
                        second = l.step.min(8.0);
                    }
                    lists = Some((Instant::now(), draw::seen().0));
                } else {
                    crate::off("the step can't be written down, so it is not taken");
                }
            }
        }
        if let Some((since, sent)) = lists
            && !noted
            && (crate::is_off() || draw::seen().0.wrapping_sub(sent) >= l.calls)
        {
            let lasted = since.elapsed().as_secs_f32();
            if lasted >= if crate::is_off() { l.alone } else { l.step } {
                noted = true;
                finish(level);
            } else if !crate::is_off() && lasted >= second && !THROUGH.swap(true, Relaxed) {
                log::step("2 of 3 goes well, as it did before: a map may come from now on");
            }
        }
        crate::tell_state();
        let now = Card::now(lists.is_some());
        if now != card {
            card = now;
            say!("RESULT so far: {}", card.text());
            log::note(&card.text());
        }
        if age as u64 >= next_word && !through() {
            say!("{age:.0} s since the start; the last sign of life of the game was {quiet:.1} s ago ({} files loaded, {} upscaler calls)", title::files(), calls);
            next_word += if next_word < 60 { 10 } else { 60 };
        }
    }
}

fn finish(level: u32) {
    if start::well() {
        log::step(match level {
            1 => "this start went well with only the first hooks",
            2 => "this start went well, only watching",
            _ => "2 of 3 has lasted: this start went well. 3 of 3, drawing, comes when there is a map and everything fits",
        });
    }
    THROUGH.store(true, Relaxed);
}
