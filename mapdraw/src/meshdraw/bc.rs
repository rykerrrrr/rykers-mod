//! Block compression of the extra meshes' textures when they are read (BC1, BC3, BC4, BC5): 4 to 8 times less
//! graphics memory than RGBA8, made once per texture on the loader's thread. Endpoints from the block's principal
//! axis with one least-squares pass; good enough for map textures, and quick.

/// How a texture's texels are stored on the card.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, Default)]
pub(crate) enum Packing {
    #[default]
    Rgba8,
    /// Colour without alpha: 8 bytes a block.
    Bc1,
    /// Colour with alpha: 16 bytes a block.
    Bc3,
    /// One channel: 8 bytes a block; the view shows it in every channel.
    Bc4,
    /// Red and green (normal maps, masks of two numbers): 16 bytes a block.
    Bc5,
}

impl Packing {
    pub(crate) fn block_bytes(self) -> usize {
        match self {
            Packing::Rgba8 => 4,
            Packing::Bc1 | Packing::Bc4 => 8,
            Packing::Bc3 | Packing::Bc5 => 16,
        }
    }
}

fn to565(c: [f32; 3]) -> u16 {
    let q = |v: f32, m: f32| (v.clamp(0.0, 255.0) * m / 255.0 + 0.5) as u16;
    q(c[0], 31.0) << 11 | q(c[1], 63.0) << 5 | q(c[2], 31.0)
}

fn from565(v: u16) -> [f32; 3] {
    let (r, g, b) = (v >> 11 & 31, v >> 5 & 63, v & 31);
    [f32::from(r << 3 | r >> 2), f32::from(g << 2 | g >> 4), f32::from(b << 3 | b >> 2)]
}

/// Indices and squared error of `px` against the four colours between `a` and `b` (a > b: the opaque mode).
fn fit(px: &[[f32; 3]; 16], a: u16, b: u16) -> (u32, f32) {
    let (ca, cb) = (from565(a), from565(b));
    let mix = |t: f32| -> [f32; 3] { std::array::from_fn(|k| ca[k] + (cb[k] - ca[k]) * t) };
    let palette = [ca, cb, mix(1.0 / 3.0), mix(2.0 / 3.0)];
    let (mut bits, mut err) = (0u32, 0.0f32);
    for (i, p) in px.iter().enumerate() {
        let (mut best, mut at) = (f32::MAX, 0u32);
        for (k, c) in palette.iter().enumerate() {
            let d = (p[0] - c[0]).powi(2) + (p[1] - c[1]).powi(2) + (p[2] - c[2]).powi(2);
            if d < best {
                (best, at) = (d, k as u32);
            }
        }
        bits |= at << (2 * i);
        err += best;
    }
    (bits, err)
}

fn colour_block(px: &[[u8; 4]; 16]) -> [u8; 8] {
    let p: [[f32; 3]; 16] = std::array::from_fn(|i| std::array::from_fn(|k| f32::from(px[i][k])));
    let mean: [f32; 3] = std::array::from_fn(|k| p.iter().map(|c| c[k]).sum::<f32>() / 16.0);
    let mut cov = [[0.0f32; 3]; 3];
    for c in &p {
        for i in 0..3 {
            for j in 0..3 {
                cov[i][j] += (c[i] - mean[i]) * (c[j] - mean[j]);
            }
        }
    }
    let mut axis = [cov[0][0] + 1e-3, cov[1][1] + 2e-3, cov[2][2] + 1e-3];
    // Start on the widest channel's row, so opposed channels keep their signs.
    if let Some(k) = (0..3).max_by(|&a, &b| cov[a][a].total_cmp(&cov[b][b])) && cov[k][k] > 0.0 {
        axis = cov[k];
    }
    for _ in 0..4 {
        let n: [f32; 3] = std::array::from_fn(|i| (0..3).map(|j| cov[i][j] * axis[j]).sum());
        let l = n.iter().fold(0.0f32, |a, v| a.max(v.abs()));
        if l < 1e-6 {
            break;
        }
        axis = n.map(|v| v / l);
    }
    let len2 = axis.iter().map(|v| v * v).sum::<f32>().max(1e-12);
    let (mut lo, mut hi) = (f32::MAX, f32::MIN);
    for c in &p {
        let t = (0..3).map(|k| (c[k] - mean[k]) * axis[k]).sum::<f32>() / len2;
        (lo, hi) = (lo.min(t), hi.max(t));
    }
    let end = |t: f32| -> [f32; 3] { std::array::from_fn(|k| mean[k] + axis[k] * t) };
    let order = |a: u16, b: u16| if a >= b { (a, b) } else { (b, a) };
    let (mut a, mut b) = order(to565(end(hi)), to565(end(lo)));
    let (mut bits, err) = fit(&p, a, b);
    if a != b {
        // One least-squares pass: the ends that suit the indices best.
        let (mut aa, mut bb, mut ab) = (0.0f32, 0.0f32, 0.0f32);
        let (mut ax, mut bx) = ([0.0f32; 3], [0.0f32; 3]);
        for (i, c) in p.iter().enumerate() {
            let w = [1.0, 0.0, 2.0 / 3.0, 1.0 / 3.0][(bits >> (2 * i) & 3) as usize];
            let v = 1.0 - w;
            aa += w * w;
            bb += v * v;
            ab += w * v;
            for k in 0..3 {
                ax[k] += w * c[k];
                bx[k] += v * c[k];
            }
        }
        let det = aa * bb - ab * ab;
        if det.abs() > 1e-4 {
            let ea = std::array::from_fn(|k| (ax[k] * bb - bx[k] * ab) / det);
            let eb = std::array::from_fn(|k| (bx[k] * aa - ax[k] * ab) / det);
            let (a2, b2) = order(to565(ea), to565(eb));
            let (bits2, err2) = fit(&p, a2, b2);
            if a2 != b2 && err2 < err {
                (a, b, bits) = (a2, b2, bits2);
            }
        }
    }
    if a == b {
        bits = 0; // one colour: index 0 is right in either mode
    }
    let (a, b, i) = (a.to_le_bytes(), b.to_le_bytes(), bits.to_le_bytes());
    [a[0], a[1], b[0], b[1], i[0], i[1], i[2], i[3]]
}

fn single_block(v: &[u8; 16]) -> [u8; 8] {
    let (hi, lo) = (*v.iter().max().unwrap_or(&0), *v.iter().min().unwrap_or(&0));
    let mut out = [hi, lo, 0, 0, 0, 0, 0, 0];
    if hi == lo {
        return out;
    }
    let span = u32::from(hi - lo);
    let mut bits = 0u64;
    for (i, &x) in v.iter().enumerate() {
        // Steps down from hi, in sevenths: 0 is index 0, 7 is index 1, the rest index step + 1.
        let step = (u32::from(hi - x) * 7 + span / 2) / span;
        let index = match step {
            0 => 0,
            7 => 1,
            s => u64::from(s) + 1,
        };
        bits |= index << (3 * i);
    }
    out[2..].copy_from_slice(&bits.to_le_bytes()[..6]);
    out
}

/// One mip level (`rgba`, tightly packed) as blocks; `channel`: what [`Packing::Bc4`] keeps.
pub(crate) fn pack(packing: Packing, channel: usize, width: u32, height: u32, rgba: &[u8]) -> Vec<u8> {
    if packing == Packing::Rgba8 {
        return rgba.to_vec();
    }
    let (w, h) = (width.max(1) as usize, height.max(1) as usize);
    let mut out = Vec::with_capacity(w.div_ceil(4) * h.div_ceil(4) * packing.block_bytes());
    for by in 0..h.div_ceil(4) {
        for bx in 0..w.div_ceil(4) {
            let px: [[u8; 4]; 16] = std::array::from_fn(|i| {
                let at = ((by * 4 + i / 4).min(h - 1) * w + (bx * 4 + i % 4).min(w - 1)) * 4;
                [rgba[at], rgba[at + 1], rgba[at + 2], rgba[at + 3]]
            });
            let one = |k: usize| single_block(&px.map(|c| c[k]));
            match packing {
                Packing::Rgba8 => {}
                Packing::Bc1 => out.extend(colour_block(&px)),
                Packing::Bc3 => {
                    out.extend(one(3));
                    // BC3's colour is always the four-colour mode, whatever the ends' order.
                    out.extend(colour_block(&px));
                }
                Packing::Bc4 => out.extend(one(channel)),
                Packing::Bc5 => {
                    out.extend(one(0));
                    out.extend(one(1));
                }
            }
        }
    }
    out
}

