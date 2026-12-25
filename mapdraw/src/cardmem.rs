//! What Windows says of the card's memory for this program.

use std::sync::Mutex;
use std::sync::atomic::{AtomicU32, Ordering::Relaxed};
use std::sync::OnceLock;

use windows::Win32::Graphics::Direct3D12::ID3D12Device;
use windows::Win32::Graphics::Dxgi::{CreateDXGIFactory2, DXGI_CREATE_FACTORY_FLAGS, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, DXGI_QUERY_VIDEO_MEMORY_INFO, IDXGIAdapter3, IDXGIFactory4};

#[derive(Clone, Copy, Debug)]
pub(crate) struct Figures {
    pub(crate) budget: u64,
    pub(crate) used: u64,
}

struct Card(IDXGIAdapter3);
// SAFETY: DXGI adapters may be used from any thread.
unsafe impl Send for Card {}
// SAFETY: as above.
unsafe impl Sync for Card {}

/// Who made the card (1002: AMD, 10DE: NVIDIA); 0: not known yet.
static MAKER: AtomicU32 = AtomicU32::new(0);

pub(crate) fn amd() -> bool {
    MAKER.load(Relaxed) == 0x1002
}

static CARD: OnceLock<Option<Card>> = OnceLock::new();
static LAST: Mutex<Option<Figures>> = Mutex::new(None);

/// The device's card; its name and memory for the log.
pub(crate) fn set(device: &ID3D12Device) -> String {
    let made = CARD.get_or_init(|| {
        // SAFETY: plain queries.
        unsafe {
            let f: IDXGIFactory4 = CreateDXGIFactory2(DXGI_CREATE_FACTORY_FLAGS(0)).ok()?;
            f.EnumAdapterByLuid::<IDXGIAdapter3>(device.GetAdapterLuid()).ok().map(Card)
        }
    });
    let Some(c) = made else { return "a card Windows doesn't name".into() };
    // SAFETY: as above.
    let d = unsafe { c.0.GetDesc() }.unwrap_or_default();
    MAKER.store(d.VendorId, Relaxed);
    let name = String::from_utf16_lossy(&d.Description).trim_end_matches('\0').to_string();
    let f = fresh_figures();
    format!("{name}, {} MB of its own, {} MB for this program", d.DedicatedVideoMemory >> 20, f.map_or(0, |f| f.budget >> 20))
}

/// The test program's own figures (`RYKERS_MAPDRAW_CARD=budget,used,seconds`: in MB, the use falls to 0 after so long).
fn pretend() -> Option<Figures> {
    static SAID: OnceLock<Option<(u64, u64, f32, std::time::Instant)>> = OnceLock::new();
    let (budget, used, for_, since) = (*SAID.get_or_init(|| {
        let t = std::env::var("RYKERS_MAPDRAW_CARD").ok()?;
        let n: Vec<f32> = t.split(',').filter_map(|n| n.parse().ok()).collect();
        (n.len() == 3).then(|| ((n[0] as u64) << 20, (n[1] as u64) << 20, n[2], std::time::Instant::now()))
    }))?;
    Some(Figures { budget, used: if since.elapsed().as_secs_f32() < for_ { used } else { 0 } })
}

pub(crate) fn fresh_figures() -> Option<Figures> {
    if let Some(f) = pretend() {
        return Some(f);
    }
    let c = CARD.get()?.as_ref()?;
    let mut i = DXGI_QUERY_VIDEO_MEMORY_INFO::default();
    // SAFETY: as above.
    unsafe { c.0.QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &mut i) }.ok()?;
    let f = Figures { budget: i.Budget, used: i.CurrentUsage };
    *LAST.lock().unwrap_or_else(|e| e.into_inner()) = Some(f);
    Some(f)
}

pub(crate) fn figures() -> Option<Figures> {
    let last = *LAST.lock().unwrap_or_else(|e| e.into_inner());
    last.or_else(fresh_figures)
}
