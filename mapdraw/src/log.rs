//! The log: `RykersMapDraw.log` beside the file, new at each start; the two before it are kept as `.1.log` and `.2.log`.
//! The writing itself is in hook/box.cpp, so that it also works in a fault and at the very end.

use std::path::PathBuf;

use crate::config;

unsafe extern "C" {
    fn box_open(path: *const u16) -> i32;
    fn box_line(text: *const u8, n: u32, kept: i32);
    fn box_step(text: *const std::ffi::c_char);
    fn box_note(text: *const std::ffi::c_char);
}

fn folder(second: bool, ending: &str) -> PathBuf {
    if second { std::env::temp_dir().join("RykersMapDraw").with_extension(ending) } else { config::beside(ending) }
}

/// How the log before this one ends.
#[derive(Debug, Default)]
pub(crate) struct Last {
    /// With a fault, and no end after it.
    pub(crate) fault: bool,
    /// That fault had this file in its stack.
    pub(crate) ours: bool,
    /// The name and version of a Vodka this was not tested with, if it was of such a one and something was hooked.
    pub(crate) other: Option<String>,
}

/// Opens the log, and reads how the one before ends.
pub(crate) fn open() -> Last {
    // Beside our file; in the folder for temporary files if nothing can be written there.
    for second in [false, true] {
        let p = |e: &str| folder(second, e);
        let last = std::fs::read(p("log")).unwrap_or_default();
        if !last.is_empty() {
            let _ = std::fs::rename(p("1.log"), p("2.log"));
            let _ = std::fs::rename(p("log"), p("1.log"));
        }
        let w: Vec<u16> = p("log").as_os_str().to_string_lossy().encode_utf16().chain([0]).collect();
        // SAFETY: a text with a zero at its end.
        if unsafe { box_open(w.as_ptr()) } != 0 {
            let tail = String::from_utf8_lossy(&last[last.len().saturating_sub(16384)..]).into_owned();
            let head = String::from_utf8_lossy(&last[..last.len().min(4096)]).into_owned();
            return Last { fault: died(&tail, "FAULT seen"), ours: died_of_us(&tail), other: other(&head) };
        }
    }
    Last::default()
}

fn died(tail: &str, by: &str) -> bool {
    tail.rfind(by).is_some_and(|f| tail.rfind(" END").is_none_or(|e| e < f))
}

fn died_of_us(tail: &str) -> bool {
    died(tail, "is in that stack: YES")
}

/// The time of the line, then the name.
fn other(head: &str) -> Option<String> {
    let l = head.lines().find(|l| l.contains(crate::other::MARK))?;
    Some(l[..l.find(crate::other::MARK)?].split_once(' ')?.1.into())
}

pub(crate) fn line(text: &str) {
    // SAFETY: a text and its length.
    unsafe { box_line(text.as_ptr(), text.len() as u32, 0) };
}

/// A step of the start: on the disk at once, and named by a fault that comes after it.
pub(crate) fn step(text: &str) {
    let t = std::ffi::CString::new(text).unwrap_or_default();
    // SAFETY: copied by the call.
    unsafe { box_step(t.as_ptr()) };
}

/// What the last line of the log says besides how it ended.
pub(crate) fn note(text: &str) {
    let t = std::ffi::CString::new(text).unwrap_or_default();
    // SAFETY: copied by the call.
    unsafe { box_note(t.as_ptr()) };
}

macro_rules! say {
    ($($t:tt)*) => { $crate::log::line(&format!($($t)*)) };
}

#[cfg(test)]
mod tests {
    use super::{died_of_us, other};

    #[test]
    fn only_a_fault_of_ours_with_no_end_after_it_counts() {
        let yes = "1 FAULT seen: x\n  this file (RykersMapDraw) is in that stack: YES\n";
        assert!(died_of_us(yes));
        assert!(!died_of_us(&format!("{yes}08:00:00.000 END: the game was closed\n")));
        assert!(!died_of_us(&yes.replace("YES", "no")));
        assert!(!died_of_us(""));
    }

    #[test]
    fn the_log_names_a_vodka_that_was_not_tested() {
        let l = format!("01:01:08.332 Rykers\r\n01:01:08.333 Vodka-RDNA 1.5.0{} x\r\n", crate::other::MARK);
        assert_eq!(other(&l).as_deref(), Some("Vodka-RDNA 1.5.0"));
        assert_eq!(other("01:01:08.332 Vodka 0.8.1: the one this was made for\r\n"), None);
    }
}
