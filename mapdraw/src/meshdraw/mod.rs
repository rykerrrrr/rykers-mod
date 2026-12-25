//! The meshes: read from the mesh folder on a thread of our own, as the bridge asks for them. The readers (`glb`, `json`,
//! `png`, `bc`, `chunks`, `parts`, `skin`, `maths`) are those of our changed Vodka (r10\vodka-all, branch
//! rykers-0.8.1-all), unchanged but for their tests; this file is its `meshdraw.rs` cut to what a plugin needs.

#![allow(unused_imports)]

mod bc;
pub(crate) mod chunks;
pub(crate) mod glb;
mod json;
pub(crate) mod maths;
pub(crate) mod parts;
mod png;
pub(crate) mod skin;

pub(crate) use bc::Packing;

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::atomic::Ordering::{AcqRel, Relaxed};
use std::sync::{Arc, Mutex};

use crate::config;
use crate::drawbridge::{self, Item, mesh_error, mesh_state};

/// A mesh: (bridge entry, its generation). The built-in cube is (0, 0); the test mesh of the ini [`TEST`].
pub(crate) type Key = (u16, u16);
pub(crate) const CUBE: Key = (drawbridge::BUILTIN_CUBE, 0);
pub(crate) const TEST: Key = (u16::MAX, 0);

static CPU: Mutex<Option<HashMap<Key, Arc<glb::Mesh>>>> = Mutex::new(None);

pub(crate) fn all() -> Vec<(Key, Arc<glb::Mesh>)> {
    CPU.lock().unwrap_or_else(|e| e.into_inner()).as_ref().map_or_else(Vec::new, |s| s.iter().map(|(k, m)| (*k, m.clone())).collect())
}

fn has(key: Key) -> bool {
    CPU.lock().unwrap_or_else(|e| e.into_inner()).as_ref().is_some_and(|s| s.contains_key(&key))
}

fn put(key: Key, mesh: glb::Mesh) {
    CPU.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(HashMap::new).insert(key, Arc::new(mesh));
}

/// The file for a bridge name: `mesh_dir/name`, else `mesh_dir/<last part of name>`.
fn resolve(dir: &Path, name: &str) -> Option<PathBuf> {
    let full = name.split('/').fold(dir.to_path_buf(), |p, part| p.join(part));
    if full.is_file() {
        return Some(full);
    }
    let flat = dir.join(name.rsplit('/').next()?);
    flat.is_file().then_some(flat)
}

/// Loads a file: (error code, reason) on failure.
fn load_file(path: &Path, cap: Option<u32>) -> Result<glb::Mesh, (u32, String)> {
    let c = config::get();
    let limits = c.limits();
    let size = std::fs::metadata(path).map_err(|e| (mesh_error::NOT_FOUND, e.to_string()))?.len();
    if size > limits.file_bytes as u64 {
        return Err((mesh_error::TOO_BIG, format!("{size} bytes")));
    }
    let bytes = std::fs::read(path).map_err(|e| (mesh_error::NOT_FOUND, e.to_string()))?;
    let pictures = chunks::Pictures::beside(path, cap);
    let mesh = std::panic::catch_unwind(|| glb::read_with(&bytes, &limits, Some(&pictures)))
        .map_err(|_| (mesh_error::BAD_FILE, "the reader failed on it".to_string()))?
        .map_err(|e| (if glb::too_big(&e) { mesh_error::TOO_BIG } else { mesh_error::BAD_FILE }, e))?;
    let budget = c.budget();
    // What it adds: a picture that is there already costs nothing more.
    let with_it = CPU.lock().unwrap_or_else(|e| e.into_inner()).as_ref().map_or(mesh.gpu_bytes(), |s| chunks::bytes(s.values().map(Arc::as_ref).chain([&mesh])));
    if with_it > budget << 20 {
        return Err((mesh_error::BUDGET, format!("{:.1} MB, over the {budget} MB all maps together may take", mesh.gpu_bytes() as f64 / 1048576.0)));
    }
    Ok(mesh)
}

/// All maps together up to this much go onto the card also when the game has filled it already (the game alone was seen
/// 3 GB over what Windows gives it, on a 16 GB card): Windows moves what is not used out of the way then.
const SMALL: u64 = 256 << 20;
/// How long a bigger one waits for the game to give memory back before the mod is told no.
const PATIENCE: std::time::Duration = std::time::Duration::from_secs(15);

/// The game comes first: a big map never goes into memory the card hasn't got.
fn fits(mesh: &glb::Mesh) -> bool {
    let all = CPU.lock().unwrap_or_else(|e| e.into_inner()).as_ref().map_or(mesh.gpu_bytes(), |s| chunks::bytes(s.values().map(Arc::as_ref).chain([mesh])));
    all <= SMALL || crate::cardmem::fresh_figures().is_none_or(|m| m.used + mesh.gpu_bytes() <= m.budget)
}

struct Waits {
    key: Key,
    file: String,
    mesh: glb::Mesh,
    since: std::time::Instant,
}
static WAITS: Mutex<Vec<Waits>> = Mutex::new(Vec::new());

/// Into the store; the card has it next (gpu.rs). False: the drawing is off now.
fn take(key: Key, file: &str, mesh: glb::Mesh) -> bool {
    // From here on it may crash the game: the guard first.
    if !crate::guard::arm(file, crate::draw::drawn(), mesh.rig.is_some()) {
        crate::off("there is no place to write the crash guard");
        return false;
    }
    // READY once it is on the card: the mod waits for that before it moves you there.
    READY.lock().unwrap_or_else(|e| e.into_inner()).push((key, mesh.bbox, mesh.triangles()));
    put(key, mesh);
    true
}

/// One round of the loader, about ten times a second: what the mod let go, what it asks for, the ini's test mesh.
pub(crate) fn round() {
    let c = config::get();
    if let Some(b) = drawbridge::bridge() {
        tell(b, c);
        for (id, generation) in drawbridge::take_releases(b) {
            if let Some(store) = CPU.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
                store.remove(&(id, generation));
            }
            say!("mesh {id} let go by the mod");
        }
        let mut waits = std::mem::take(&mut *WAITS.lock().unwrap_or_else(|e| e.into_inner()));
        let mut still = Vec::new();
        for w in waits.drain(..) {
            if fits(&w.mesh) {
                say!("mesh {}: the card has room for it now, after {:.1} s", w.key.0, w.since.elapsed().as_secs_f32());
                if !take(w.key, &w.file, w.mesh) {
                    return;
                }
            } else if w.since.elapsed() >= PATIENCE {
                drawbridge::set_failed(b, w.key.0, mesh_error::BUDGET);
                say!("mesh {} not loaded (reason {}): the graphics card has too little memory left, also after {} s", w.key.0, mesh_error::BUDGET, PATIENCE.as_secs());
            } else {
                still.push(w);
            }
        }
        WAITS.lock().unwrap_or_else(|e| e.into_inner()).append(&mut still);
        for (id, generation, name) in drawbridge::take_requests(b) {
            let started = std::time::Instant::now();
            let outcome = match name {
                Some(name) if drawbridge::name_ok(&name) => {
                    let (file, cap) = chunks::split_cap(&name);
                    if !c.mesh_dir.is_dir() {
                        Err((mesh_error::NO_FOLDER, format!("no mesh folder ({})", c.mesh_dir.display())))
                    } else {
                        match resolve(&c.mesh_dir, &file) {
                            None => Err((mesh_error::NOT_FOUND, format!("{file} is not in {}", c.mesh_dir.display()))),
                            Some(path) => load_file(&path, cap).map(|m| (m, file)),
                        }
                    }
                }
                other => Err((mesh_error::NAME, format!("this name is not allowed: {other:?}"))),
            };
            // Without people in this run nothing of theirs goes to the card.
            let outcome = outcome.and_then(|m| if m.0.rig.is_some() && !crate::draw::people_wanted() { Err((mesh_error::BAD_FILE, "a person, and there are none in this run".to_string())) } else { Ok(m) });
            match outcome {
                Ok((mesh, file)) => {
                    say!("mesh {id}: {file}, {} triangles in {} parts, {:.1} MB, read in {:.2} s", mesh.triangles(), mesh.submeshes.len(), mesh.gpu_bytes() as f64 / 1048576.0, started.elapsed().as_secs_f32());
                    if !fits(&mesh) {
                        say!("mesh {id}: the graphics card is full now; it waits up to {} s", PATIENCE.as_secs());
                        WAITS.lock().unwrap_or_else(|e| e.into_inner()).push(Waits { key: (id, generation), file, mesh, since: std::time::Instant::now() });
                    } else if !take((id, generation), &file, mesh) {
                        return;
                    }
                }
                Err((code, why)) => {
                    drawbridge::set_failed(b, id, code);
                    say!("mesh {id} not loaded (reason {code}): {why}");
                }
            }
        }
    }
    if c.test_mesh() && !has(TEST) && !TRIED.swap(true, Relaxed) {
        match c.mesh_file.as_deref() {
            None | Some("cube") => {
                if !crate::guard::arm("cube", crate::draw::drawn(), false) {
                    return crate::off("there is no place to write the crash guard");
                }
                put(TEST, glb::Mesh::cube());
            }
            Some(f) => match load_file(&if Path::new(f).is_relative() { c.mesh_dir.join(f) } else { PathBuf::from(f) }, None) {
                Ok(m) => {
                    say!("test mesh {f}: {} triangles", m.triangles());
                    if !crate::guard::arm(f, crate::draw::drawn(), m.rig.is_some()) {
                        return crate::off("there is no place to write the crash guard");
                    }
                    put(TEST, m);
                }
                Err((_, why)) => say!("test mesh {f} not loaded: {why}"),
            },
        }
    }
    if drawbridge::bridge().is_some() && !has(CUBE) {
        put(CUBE, glb::Mesh::cube());
    }
}

static TRIED: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);
static READY: Mutex<Vec<(Key, parts::Bounds, u32)>> = Mutex::new(Vec::new());

/// A mesh is on the card, or can't be put there: the mod is told.
pub(crate) fn on_card(key: Key, ok: bool) {
    let mut ready = READY.lock().unwrap_or_else(|e| e.into_inner());
    let Some(i) = ready.iter().position(|r| r.0 == key) else { return };
    let (_, bbox, tris) = ready.swap_remove(i);
    if let Some(b) = drawbridge::bridge() {
        if ok {
            drawbridge::set_ready(b, key.0, bbox, tris);
        } else {
            drawbridge::set_failed(b, key.0, mesh_error::BUDGET);
        }
    }
}

/// Everything goes (the drawing is off for the run).
pub(crate) fn clear() {
    if let Some(s) = CPU.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
        s.clear();
    }
    WAITS.lock().unwrap_or_else(|e| e.into_inner()).clear();
}

/// What to draw for a frame: the mod's list for this tick (with the tick it was written for), and the ini's test mesh.
/// The faces that move, for the items' keys.
#[allow(clippy::type_complexity)]
pub(crate) fn items_for(render_tick: Option<u32>, camera: Option<&crate::title::Camera>) -> (Vec<(Key, Item)>, Vec<drawbridge::FaceNow>, Option<u32>) {
    let c = config::get();
    let frame = drawbridge::frame(render_tick);
    let mut items: Vec<(Key, Item)> = frame.as_ref().map_or_else(Vec::new, |f| f.items.iter().map(|it| ((it.mesh, it.generation), *it)).collect());
    if let Some(at) = c.at.or_else(|| c.front.then(|| front(camera)).flatten()) {
        let m = maths::heading_item([at[0], at[1], at[2]], at[3]);
        items.push((TEST, Item { mesh: u16::MAX, generation: 0, flags: 0, key: u32::MAX, tint: u32::MAX, m, pose: None }));
    }
    use drawbridge::item_flags::{LIGHT, PART, PERSON};
    // The map's own lamps stay with the mod.
    let people = crate::draw::people_ok();
    items.retain(|(_, it)| !it.is(LIGHT) && (people || !it.is(PERSON)) && (c.parts || !it.is(PART)));
    let picked = frame.as_ref().map(|f| f.game_tick);
    (items, frame.map_or_else(Vec::new, |f| f.faces), picked)
}

/// `at = front`: where the test mesh stands now.
fn front(camera: Option<&crate::title::Camera>) -> Option<[f32; 4]> {
    static PLACE: Mutex<Option<[f32; 4]>> = Mutex::new(None);
    let mut p = PLACE.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(m) = camera.map(|c| &c.matrix) {
        let far = p.is_none_or(|p| (0..3).map(|k| (p[k] - m[3][k]).powi(2)).sum::<f32>() > 40.0 * 40.0);
        // The camera looks down its negative third axis; level with it unless it looks straight up or down.
        let (x, y) = (-m[2][0], -m[2][1]);
        let l = x.hypot(y);
        if far && l > 0.3 {
            *p = Some([m[3][0] + 8.0 * x / l, m[3][1] + 8.0 * y / l, m[3][2] - 0.7, 30.0]);
            say!("the test mesh stands 8 m in front of the camera now");
        }
    }
    *p
}

/// Tells the mod what this drawer does: parts that move, people (once what they are drawn with is made), no lamps of its
/// own; and the budget for big maps in pieces (`reserved0`).
fn tell(b: &drawbridge::Bridge, c: &config::Config) {
    use drawbridge::vodka_flags::{FACES_OK, LIGHTS_OK, LOADER_OK, PARTS_OK, PEOPLE_OK};
    b.header.vodka_flags.fetch_or(LOADER_OK, Relaxed);
    b.header.vodka_flags.fetch_and(!LIGHTS_OK, Relaxed);
    if crate::draw::people_ok() {
        b.header.vodka_flags.fetch_or(PEOPLE_OK | FACES_OK, Relaxed);
    } else {
        b.header.vodka_flags.fetch_and(!(PEOPLE_OK | FACES_OK), Relaxed);
    }
    if c.parts {
        b.header.vodka_flags.fetch_or(PARTS_OK, Relaxed);
    } else {
        b.header.vodka_flags.fetch_and(!PARTS_OK, Relaxed);
    }
    b.header.reserved0.store(if c.cells { c.budget() as u32 } else { 0 }, Relaxed);
}

/// Seconds for moving textures (they start again every hour: a float keeps the milliseconds).
pub(crate) fn seconds() -> f32 {
    (drawbridge::now_ms() % 3_600_000) as f32 / 1000.0
}
