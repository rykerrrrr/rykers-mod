//! `RykersMapDraw.ini` beside the file (not needed: all keys have defaults), and the mesh folder's `meshdraw.ini` that
//! the mod reads too (`%LOCALAPPDATA%\larp\meshdraw.ini`, or `LARP_MESHDRAW_CONFIG`). Ours wins.

use std::path::{Path, PathBuf};
use std::sync::OnceLock;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

use windows::Win32::Foundation::HMODULE;
use windows::Win32::System::LibraryLoader::GetModuleFileNameW;

use crate::meshdraw::glb;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Mode {
    /// Maps are drawn.
    Draw,
    /// Everything is looked at and written to the log; nothing is drawn.
    Watch,
    Off,
}

#[derive(Clone, Debug)]
pub(crate) struct Config {
    pub(crate) mode: Mode,
    /// Also with a Vodka this was not tested with, step by step (`other`). Off: only with the tested one.
    pub(crate) any_vodka: bool,
    /// How long a frame's list may wait for the game's upscaler call, ms (0: not at all).
    pub(crate) wait_ms: f32,
    /// A late frame is drawn with the camera as the game has it now, not left out.
    pub(crate) guess: bool,
    pub(crate) mesh_dir: PathBuf,
    /// A test without the mod: a mesh (`cube`: a box) at x, y, z, heading.
    pub(crate) mesh_file: Option<String>,
    pub(crate) at: Option<[f32; 4]>,
    /// `at = front`: 8 m in front of the camera, and there again each time you are more than 40 m away.
    pub(crate) front: bool,
    /// Seconds of good frames before anything is drawn.
    pub(crate) draw_after: f32,
    pub(crate) jitter_sign: f64,
    pub(crate) budget_mb: u64,
    pub(crate) materials: bool,
    pub(crate) material_half: bool,
    pub(crate) compress: bool,
    pub(crate) keep_side: u32,
    pub(crate) parts: bool,
    pub(crate) cells: bool,
    /// People with a skeleton. Off: nothing at all is made for them, and the mod is told that there are none.
    pub(crate) people: bool,
    pub(crate) brightness: f32,
    pub(crate) roughness: Option<f32>,
    pub(crate) blend_skip: bool,
    /// Glass as fine dots, as the game fades things (the finished picture, where glass belongs, is out of reach here).
    /// Off until it was looked at in the real game.
    pub(crate) glass: bool,
    pub(crate) sky_skip: bool,
    pub(crate) material_id: u8,
    pub(crate) object_word: u16,
    /// 0 as it is, 1 grey, 2 the normals as colours.
    pub(crate) debug: u8,
}

static MODULE: AtomicUsize = AtomicUsize::new(0);
static CONFIG: OnceLock<Config> = OnceLock::new();

pub(crate) fn set_module(m: HMODULE) {
    MODULE.store(m.0 as usize, Relaxed);
}

pub(crate) fn module() -> *mut std::ffi::c_void {
    MODULE.load(Relaxed) as *mut _
}

/// Maps may be drawn: the ini wants it and the start is not one that does less.
pub(crate) fn drawing() -> bool {
    get().mode == Mode::Draw && crate::start::level() >= 3
}

/// This file's own path with another ending.
pub(crate) fn beside(ending: &str) -> PathBuf {
    let mut b = [0u16; 1024];
    // SAFETY: our own module.
    let n = unsafe { GetModuleFileNameW(Some(HMODULE(MODULE.load(Relaxed) as *mut _)), &mut b) } as usize;
    PathBuf::from(String::from_utf16_lossy(&b[..n])).with_extension(ending)
}

pub(crate) fn get() -> &'static Config {
    CONFIG.get_or_init(|| {
        let local = std::env::var_os("LOCALAPPDATA").map(PathBuf::from);
        let mut c = Config {
            mode: Mode::Draw,
            any_vodka: true,
            wait_ms: 2.0,
            guess: true,
            mesh_dir: local.as_ref().map_or(PathBuf::new(), |l| l.join("larp").join("meshes")),
            mesh_file: None,
            at: None,
            front: false,
            draw_after: 3.0,
            jitter_sign: 1.0,
            budget_mb: 0,
            materials: true,
            material_half: false,
            compress: true,
            keep_side: 4096,
            parts: true,
            cells: true,
            people: true,
            brightness: 1.0,
            roughness: None,
            blend_skip: false,
            glass: false,
            sky_skip: false,
            material_id: 0,
            object_word: 0,
            debug: 0,
        };
        let shared = std::env::var_os("LARP_MESHDRAW_CONFIG").map(PathBuf::from).or_else(|| local.map(|l| l.join("larp").join("meshdraw.ini")));
        // From the shared file only what the mod goes by as well: the folder, the budget and the picture sizes. Its other
        // keys are for our changed Vodka.
        for (path, all) in shared.iter().map(|p| (p.clone(), false)).chain([(beside("ini"), true)]) {
            if let Ok(text) = std::fs::read_to_string(&path) {
                read(&mut c, &text, all);
            }
        }
        if let Some(d) = std::env::var_os("LARP_DRAW_MESHES") {
            c.mesh_dir = PathBuf::from(d);
        }
        c
    })
}

fn read(c: &mut Config, text: &str, all: bool) {
    for line in text.trim_start_matches('\u{feff}').lines() {
        let line = line.split([';', '#']).next().unwrap_or("").trim();
        let Some((k, v)) = line.split_once('=') else { continue };
        let (k, v) = (k.trim().to_ascii_lowercase(), v.trim().trim_matches('"'));
        let on = matches!(v.to_ascii_lowercase().as_str(), "on" | "1" | "yes" | "true");
        let number = v.parse::<f32>().ok().filter(|n| n.is_finite());
        match k.as_str() {
            "mesh_dir" if !v.is_empty() => c.mesh_dir = PathBuf::from(v),
            "budget_mb" => c.budget_mb = v.parse().ok().filter(|b| (16..=4096).contains(b)).unwrap_or(0),
            "max_texture" => c.keep_side = v.parse().ok().filter(|s| (64..=4096).contains(s)).unwrap_or(c.keep_side),
            "material_maps" => c.material_half = v == "half",
            "compress" => c.compress = on,
            _ if !all => {}
            "mode" | "maps" => {
                c.mode = match v.to_ascii_lowercase().as_str() {
                    "off" | "0" => Mode::Off,
                    "watch" => Mode::Watch,
                    _ => Mode::Draw,
                }
            }
            "any_vodka" => c.any_vodka = on,
            "wait_ms" => c.wait_ms = number.unwrap_or(c.wait_ms).clamp(0.0, 8.0),
            "guess" => c.guess = on,
            "mesh_file" => c.mesh_file = Some(v.to_string()),
            "draw_after" => c.draw_after = number.unwrap_or(c.draw_after).clamp(1.0, 600.0),
            "at" if v == "front" => c.front = true,
            "at" => {
                let n: Vec<f32> = v.split(',').filter_map(|p| p.trim().parse().ok()).filter(|n: &f32| n.is_finite()).collect();
                if n.len() == 3 || n.len() == 4 {
                    c.at = Some(std::array::from_fn(|i| n.get(i).copied().unwrap_or(0.0)));
                }
            }
            "jitter_sign" => c.jitter_sign = if v == "-1" { -1.0 } else { 1.0 },
            "materials" => c.materials = on,
            "parts" => c.parts = on,
            "cells" => c.cells = on,
            "people" => c.people = on,
            "brightness" => c.brightness = number.unwrap_or(1.0).clamp(0.05, 20.0),
            "roughness" => c.roughness = number.map(|r| r.clamp(0.0, 1.0)),
            "blend" => c.blend_skip = v == "skip",
            "glass" => c.glass = on || v == "dots",
            "sky" => c.sky_skip = v == "skip",
            "material_id" => c.material_id = v.parse().unwrap_or(0),
            "object_word" => c.object_word = v.parse().unwrap_or(0),
            "debug" => c.debug = if v == "grey" { 1 } else if v == "normals" { 2 } else { 0 },
            _ => {}
        }
    }
}

impl Config {
    /// The ini asks for a mesh of its own.
    pub(crate) fn test_mesh(&self) -> bool {
        self.at.is_some() || self.front
    }

    pub(crate) fn budget(&self) -> u64 {
        if self.budget_mb != 0 { self.budget_mb } else { crate::meshdraw::chunks::budget_by_card() }
    }

    pub(crate) fn limits(&self) -> glb::Limits {
        glb::Limits { materials: self.materials, data_half: self.material_half, compress: self.compress, keep_side: self.keep_side, ..glb::Limits::default() }
    }
}

pub(crate) fn exists(p: &Path) -> bool {
    p.is_file()
}
