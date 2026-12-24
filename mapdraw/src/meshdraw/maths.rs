//! The matrices of the draw. Row vectors and matrices to their right, as the title's camera record and
//! `dlssfg::View` use: a point p of the mesh is at `[p, 1] * object` in the world and at
//! `[p, 1] * object * world_to_clip` in clip space.

pub(crate) type M4 = [[f64; 4]; 4];

pub(crate) const IDENTITY: M4 = [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]];

pub(crate) fn mul(a: &M4, b: &M4) -> M4 {
    std::array::from_fn(|i| std::array::from_fn(|j| (0..4).map(|k| a[i][k] * b[k][j]).sum()))
}

#[cfg(test)]
pub(crate) fn apply(p: [f64; 4], m: &M4) -> [f64; 4] {
    std::array::from_fn(|j| (0..4).map(|i| p[i] * m[i][j]).sum())
}

/// An item's 4x3 (rows: the mesh's X, Y, Z axes in the world, then its position) as a 4x4.
pub(crate) fn object(m: &[[f32; 3]; 4]) -> M4 {
    std::array::from_fn(|r| {
        let w = if r == 3 { 1.0 } else { 0.0 };
        [f64::from(m[r][0]), f64::from(m[r][1]), f64::from(m[r][2]), w]
    })
}

/// The jitter as a matrix to the right of a clip-space point: clip.xy += jitter_ndc * clip.w, with
/// jitter_ndc = (2 jx / w, -2 jy / h) for a jitter in pixels (+x right, +y down: FidelityFX's convention, so y
/// flips). GUESS on the sign until in-game test T4 (DESIGN.md 12).
pub(crate) fn jitter(jitter_px: [f32; 2], render: [u32; 2], sign: f64) -> M4 {
    let mut m = IDENTITY;
    m[3][0] = sign * 2.0 * f64::from(jitter_px[0]) / f64::from(render[0].max(1));
    m[3][1] = sign * -2.0 * f64::from(jitter_px[1]) / f64::from(render[1].max(1));
    m
}

/// What the pixel shader multiplies (previous NDC - current NDC) by to give the title's motion vector: NDC to
/// pixels (x * w/2, y * -h/2: NDC y is up, pixels down), then divided by the dispatch's motion vector scale (the
/// upscaler multiplies by it), as DLSS's `MV.Scale` reads it: 0 means 1. Pointing from this frame to the last.
/// GUESS on sign and units until in-game test T7.
pub(crate) fn motion_factor(render: [u32; 2], scale: [f32; 2]) -> [f32; 2] {
    let s = |v: f32| if v == 0.0 || !v.is_finite() { 1.0 } else { v };
    [0.5 * render[0] as f32 / s(scale[0]), -0.5 * render[1] as f32 / s(scale[1])]
}

/// An item's matrix for a mesh standing at (x, y, z) turned `heading_degrees` (GTA heading: 0 = north (+Y),
/// counter-clockwise seen from above): X row (cos h, sin h, 0), Y row (-sin h, cos h, 0), Z up.
pub(crate) fn heading_item(at: [f32; 3], heading_degrees: f32) -> [[f32; 3]; 4] {
    let h = heading_degrees.to_radians();
    let (s, c) = h.sin_cos();
    [[c, s, 0.0], [-s, c, 0.0], [0.0, 0.0, 1.0], at]
}

/// A world direction in an item's own axes (for lighting in mesh space): each axis row normalised, dotted with
/// `d`. Exact for rotations with uniform scale; fine for v1's props.
pub(crate) fn to_object_dir(m: &[[f32; 3]; 4], d: [f32; 3]) -> [f32; 3] {
    let out: [f32; 3] = std::array::from_fn(|r| {
        let row = m[r];
        let l = (row[0] * row[0] + row[1] * row[1] + row[2] * row[2]).sqrt().max(1e-6);
        (row[0] * d[0] + row[1] * d[1] + row[2] * d[2]) / l
    });
    let l = (out[0] * out[0] + out[1] * out[1] + out[2] * out[2]).sqrt().max(1e-6);
    out.map(|v| v / l)
}

/// A direction from elevation and azimuth in degrees (azimuth from +Y (north) towards +X (east)), pointing TO
/// the light.
pub(crate) fn sun_dir(elevation: f32, azimuth: f32) -> [f32; 3] {
    let (e, a) = (elevation.to_radians(), azimuth.to_radians());
    [e.cos() * a.sin(), e.cos() * a.cos(), e.sin()]
}

/// A 4x4 as 16 f32 in row order, for the shader's `row_major float4x4`.
pub(crate) fn words(m: &M4) -> [f32; 16] {
    std::array::from_fn(|k| m[k / 4][k % 4] as f32)
}

