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
/// The pictures the meshes in the store share. An entry whose last mesh went is dropped at the next look.
static PICTURES: Mutex<Option<HashMap<PictureKey, Kept>>> = Mutex::new(None);
static NEXT: AtomicU64 = AtomicU64::new(1);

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

    pub(crate) fn get(&self, name: &str, kind: glb::Use, limits: &glb::Limits) -> Result<glb::Texture, String> {
        if !picture_name(name) {
            return Err("glb: a shared picture's name is not allowed".into());
        }
        let key = (self.dir.join(format!("{name}.png")), self.cap.unwrap_or(0), kind as usize, (limits.compress, limits.data_half, limits.keep_side));
        let mut all = PICTURES.lock().unwrap_or_else(|e| e.into_inner());
        let all = all.get_or_insert_with(HashMap::new);
        if let Some(k) = all.get(&key)
            && let Some(share) = k.share.upgrade()
        {
            return Ok(glb::Texture { share: Some(share), ..k.texture.clone() });
        }
        all.retain(|_, k| k.share.strong_count() > 0);
        let bytes = std::fs::read(&key.0).map_err(|e| format!("glb: shared picture {name}: {e}"))?;
        let pic = png::decode(&bytes, limits.texture_side).map_err(|e| format!("glb: shared picture {name}: {e}"))?;
        let t = glb::texture(&pic, kind, limits, self.cap);
        let share = Arc::new(Share(NEXT.fetch_add(1, Relaxed)));
        all.insert(key, Kept { share: Arc::downgrade(&share), texture: t.clone() });
        Ok(glb::Texture { share: Some(share), ..t })
    }
}

/// What `meshes` take on the card, each shared picture counted once.
pub(crate) fn bytes<'a>(meshes: impl Iterator<Item = &'a glb::Mesh>) -> u64 {
    let mut seen = std::collections::HashSet::new();
    meshes
        .map(|m| m.gpu_bytes() - m.textures.iter().filter(|t| t.share.as_ref().is_some_and(|s| !seen.insert(s.0))).map(|t| t.bytes() as u64).sum::<u64>())
        .sum()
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

