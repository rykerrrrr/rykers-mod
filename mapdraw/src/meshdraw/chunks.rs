//! Big maps in cells (`LIVING-MAPS.md` 8.2): what Vodka does for them. The mod picks the cells and asks for them by
//! distance through the draw bridge as for any mesh; here is only what many files with the same pictures need:
//!
//! - **Shared pictures.** An image of a cell names a file, `"extras": {"rykers_tex": "<40 hex>[_128]"}`, read from
//!   `tex/<name>.png` beside the `.glb`. Each is decoded once and lies on the card once, however many cells use it
//!   ([`Share`]). A map cut into cells took 1.3 to 4 GB without this, 0.4 to 1.5 GB with it.
//! - **A cap on their size.** A mesh name may hold one folder `px<N>` that is not on the disk: `a/chunks/px512/x.glb`
//!   is the file `a/chunks/x.glb` with its pictures at most N wide and high (the largest mips are left out).
//! - **The budget by card** (`budget_mb = auto`), told to the mod in the bridge header's `reserved0` (MB).
//!
//! A `.glb` without `rykers_tex` and a name without `px<N>` are read exactly as before.

use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::sync::{Arc, Mutex, Weak};

use windows::Win32::Graphics::Direct3D12::ID3D12Resource;

use super::{glb, png};

/// A picture used by several meshes: its number (never used twice in a run). Alive as long as one mesh in the store
/// has it.
#[derive(Debug, PartialEq, Eq)]
pub(crate) struct Share(pub(crate) u64);

/// The name of a shared picture: 40 lower-case hex digits, and `_128` for the far copy's. Nothing else is opened.
pub(crate) fn picture_name(s: &str) -> bool {
    let h = s.strip_suffix("_128").unwrap_or(s);
    h.len() == 40 && h.bytes().all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}

/// A mesh name without its `px<N>` folder, and N (a power of two, 32 to 4096). Any other folder stays.
pub(crate) fn split_cap(name: &str) -> (String, Option<u32>) {
    let mut cap = None;
    let kept: Vec<&str> = name
        .split('/')
        .filter(|p| {
            let n = p.strip_prefix("px").and_then(|n| n.parse::<u32>().ok()).filter(|n| n.is_power_of_two() && (32..=4096).contains(n));
            if cap.is_none() && n.is_some() {
                cap = n;
                return false;
            }
            true
        })
        .collect();
    (kept.join("/"), cap)
}

/// File, cap, use, and what the config makes of it (packed, data at half size, the largest side).
type PictureKey = (PathBuf, u32, usize, (bool, bool, u32));
struct Kept {
    share: Weak<Share>,
    texture: glb::Texture,
}
/// The pictures the meshes in the store share. An entry whose last mesh went is dropped on a mesh release, on
/// `meshdraw::clear`, and at the next look.
static PICTURES: Mutex<Option<HashMap<PictureKey, Kept>>> = Mutex::new(None);
static NEXT: AtomicU64 = AtomicU64::new(1);

/// Drops the pictures no mesh uses any more, with their CPU mip levels.
pub(crate) fn sweep() {
    if let Some(all) = PICTURES.lock().unwrap_or_else(|e| e.into_inner()).as_mut() {
        all.retain(|_, k| k.share.strong_count() > 0);
    }
}

/// Where a cell's pictures are, and their cap: what [`glb::read_with`] asks for an image with `rykers_tex`.
pub(crate) struct Pictures {
    dir: PathBuf,
    cap: Option<u32>,
}

impl Pictures {
    pub(crate) fn beside(file: &Path, cap: Option<u32>) -> Pictures {
        Pictures { dir: file.parent().unwrap_or(Path::new("")).join("tex"), cap }
    }

    pub(crate) fn cap(&self) -> Option<u32> {
        self.cap
    }

    /// Gets a shared picture; `peak` is this load's transient ceiling for new allocations (None: measures only).
    /// Returns the texture and whether its mips were just decoded (false: another live mesh already holds them).
    pub(crate) fn get(&self, name: &str, kind: glb::Use, limits: &glb::Limits, peak: Option<u64>) -> Result<(glb::Texture, bool), String> {
        if !picture_name(name) {
            return Err("glb: a shared picture's name is not allowed".into());
        }
        let key = (self.dir.join(format!("{name}.png")), self.cap.unwrap_or(0), kind as usize, (limits.compress, limits.data_half, limits.keep_side));
        let mut all = PICTURES.lock().unwrap_or_else(|e| e.into_inner());
        let all = all.get_or_insert_with(HashMap::new);
        all.retain(|_, k| k.share.strong_count() > 0);
        if let Some(k) = all.get(&key)
            && let Some(share) = k.share.upgrade()
        {
            // Same mips Arc as the first mesh: no copy, only this Texture header.
            return Ok((glb::Texture { share: Some(share), ..k.texture.clone() }, false));
        }
        // Refuse before reading/decoding a picture that alone would peak over what the load budget leaves.
        if let Some(limit) = peak {
            if let Ok(m) = std::fs::metadata(&key.0) {
                if m.len() > limit {
                    return Err(format!("{}shared picture {name} is {} bytes", glb::OVER_BUDGET, m.len()));
                }
            }
        }
        let bytes = std::fs::read(&key.0).map_err(|e| format!("glb: shared picture {name}: {e}"))?;
        if let Some(limit) = peak {
            let file_bytes = bytes.len() as u64;
            let need = file_bytes.saturating_add(png::peak_bytes(&bytes, limits.texture_side));
            if file_bytes > limit || need > limit {
                return Err(format!("{}shared picture {name} would need {:.1} MB to load", glb::OVER_BUDGET, need as f64 / 1048576.0));
            }
        }
        let pic = png::decode(&bytes, limits.texture_side).map_err(|e| format!("glb: shared picture {name}: {e}"))?;
        let t = glb::texture(&pic, kind, limits, self.cap);
        if let Some(limit) = peak && t.cpu_bytes() > limit {
            return Err(format!("{}shared picture {name} takes {:.1} MB", glb::OVER_BUDGET, t.cpu_bytes() as f64 / 1048576.0));
        }
        let share = Arc::new(Share(NEXT.fetch_add(1, Relaxed)));
        all.insert(key, Kept { share: Arc::downgrade(&share), texture: t.clone() });
        // `t` and the cache clone share one mips Arc (the cache keeps it alive while any mesh uses the share).
        Ok((glb::Texture { share: Some(share), ..t }, true))
    }
}

/// CPU and GPU charges of `meshes` plus extra GPU-only resources (released meshes kept on the card as GpuMesh).
/// Shared pictures are counted once with the largest occurrence charge, deterministic regardless of iteration order.
pub(crate) fn account<'a>(
    meshes: impl Iterator<Item = &'a glb::Mesh>,
    extra_gpu_shared: impl Iterator<Item = (u64, u64)>,
    extra_gpu_unshared: u64,
) -> (u64, u64) {
    let (mut cpu, mut gpu) = (0u64, 0u64);
    let mut shared_cpu: HashMap<u64, u64> = HashMap::new();
    let mut shared_gpu: HashMap<u64, u64> = HashMap::new();
    for m in meshes {
        let mut c = m.cpu_bytes();
        let mut g = m.gpu_bytes();
        for (i, t) in m.textures.iter().enumerate() {
            if let Some(share) = &t.share {
                let (tc, tg) = (t.cpu_bytes(), t.gpu_bytes_at(i));
                c = c.saturating_sub(tc);
                g = g.saturating_sub(tg);
                shared_cpu.entry(share.0).and_modify(|v| *v = (*v).max(tc)).or_insert(tc);
                shared_gpu.entry(share.0).and_modify(|v| *v = (*v).max(tg)).or_insert(tg);
            }
        }
        cpu = cpu.saturating_add(c);
        gpu = gpu.saturating_add(g);
    }
    for (id, charge) in extra_gpu_shared {
        shared_gpu.entry(id).and_modify(|v| *v = (*v).max(charge)).or_insert(charge);
    }
    gpu = gpu.saturating_add(extra_gpu_unshared);
    cpu = cpu.saturating_add(shared_cpu.values().copied().sum::<u64>());
    gpu = gpu.saturating_add(shared_gpu.values().copied().sum::<u64>());
    (cpu, gpu)
}

fn charges<'a>(meshes: impl Iterator<Item = &'a glb::Mesh>) -> (u64, u64) {
    account(meshes, std::iter::empty(), 0)
}

/// What `meshes` take on CPU in the process (arrays, materials, rigs and mip data), each shared picture once.
pub(crate) fn cpu_bytes<'a>(meshes: impl Iterator<Item = &'a glb::Mesh>) -> u64 {
    charges(meshes).0
}

/// What `meshes` take in the process, each shared picture once: CPU copies plus graphics resources.
pub(crate) fn bytes<'a>(meshes: impl Iterator<Item = &'a glb::Mesh>) -> u64 {
    let (cpu, gpu) = charges(meshes);
    cpu.saturating_add(gpu)
}

/// What `meshes` take on the card, each shared picture counted once.
pub(crate) fn gpu_bytes<'a>(meshes: impl Iterator<Item = &'a glb::Mesh>) -> u64 {
    charges(meshes).1
}

/// The shared pictures on the card: number -> (texture, view slot, how many meshes on the card use it).
static ON_CARD: Mutex<Option<HashMap<u64, (ID3D12Resource, u32, u32)>>> = Mutex::new(None);

/// The picture if it is on the card already, with one user more.
pub(crate) fn reuse(share: Option<&Arc<Share>>) -> Option<(ID3D12Resource, u32)> {
    let mut all = ON_CARD.lock().unwrap_or_else(|e| e.into_inner());
    let e = all.as_mut()?.get_mut(&share?.0)?;
    e.2 += 1;
    Some((e.0.clone(), e.1))
}

/// A picture was put on the card by its first user.
pub(crate) fn placed(share: Option<&Arc<Share>>, texture: &ID3D12Resource, slot: u32) {
    if let Some(s) = share {
        ON_CARD.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_with(HashMap::new).insert(s.0, (texture.clone(), slot, 1));
    }
}

/// One user of `texture` less: true when it was the last (or the picture is not shared), so its view slot is free.
pub(crate) fn last_user(texture: &ID3D12Resource) -> bool {
    let mut all = ON_CARD.lock().unwrap_or_else(|e| e.into_inner());
    let Some(all) = all.as_mut() else { return true };
    let Some(id) = all.iter().find(|(_, e)| e.0 == *texture).map(|(id, _)| *id) else { return true };
    let e = all.get_mut(&id).expect("found above");
    e.2 -= 1;
    if e.2 == 0 {
        all.remove(&id);
        return true;
    }
    false
}

/// The extra meshes' budget for a card, MB, by what the system gives this process (a card's memory less what
/// Windows keeps). The game itself comes first: about a twentieth to a tenth of the card. TEST NUMBERS.
pub(crate) fn budget_for(system_mb: u64) -> u64 {
    match system_mb {
        0..=6_143 => 256,          // 6 GB and less
        6_144..=9_215 => 384,      // 8 GB
        9_216..=13_311 => 768,     // 10 and 12 GB
        13_312..=18_431 => 1_536,  // 16 GB
        _ => 2_048,                // 20 GB and more
    }
}

/// The budget of `budget_mb = auto` (256 until the card is known). It never goes down again in a session: what Windows
/// allows changes with other programs, and a map chosen for the larger one would get holes.
pub(crate) fn budget_by_card() -> u64 {
    static MOST: AtomicU64 = AtomicU64::new(256);
    let now = crate::cardmem::figures().map_or(256, |f| budget_for(f.budget >> 20));
    MOST.fetch_max(now, Relaxed).max(now)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sweep_drops_shared_cache_after_last_holder() {
        let dir = std::env::temp_dir().join(format!("rykers-mapdraw-chunks-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let tex_dir = dir.join("tex");
        std::fs::create_dir_all(&tex_dir).unwrap();
        let name = "0123456789abcdef0123456789abcdef01234567";
        let png = png::encode(4, 4, &[255u8; 4 * 4 * 4], 0);
        let path = tex_dir.join(format!("{name}.png"));
        std::fs::write(&path, &png).unwrap();
        let from = Pictures::beside(&dir.join("cell.glb"), None);
        let limits = glb::Limits::default();
        let (a, fresh) = from.get(name, glb::Use::Colour, &limits, None).unwrap();
        assert!(fresh);
        let (b, fresh) = from.get(name, glb::Use::Colour, &limits, None).unwrap();
        assert!(!fresh);
        assert!(Arc::ptr_eq(&a.mips, &b.mips));
        let key = (path, 0, glb::Use::Colour as usize, (limits.compress, limits.data_half, limits.keep_side));
        let has = || PICTURES.lock().unwrap_or_else(|e| e.into_inner()).as_ref().is_some_and(|m| m.contains_key(&key));
        assert!(has());
        drop(a);
        sweep();
        assert!(has());
        drop(b);
        sweep();
        assert!(!has());
        let _ = std::fs::remove_dir_all(&dir);
    }
}

