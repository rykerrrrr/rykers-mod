//! A PNG reader for the textures in our converted `.glb` files: 8 bits per channel, grey, grey+alpha, RGB, RGBA
//! or palette, not interlaced (what our converter writes: RGBA 8-bit, PROVEN on props and a person
//! and map textures). Inflate is the workspace's `zlib-rs`. Anything else is refused with a reason.

#[derive(Debug)]
pub(crate) struct Image {
    pub(crate) width: u32,
    pub(crate) height: u32,
    /// Width x height x 4 bytes, rows top first.
    pub(crate) rgba: Vec<u8>,
}

const SIGNATURE: [u8; 8] = [0x89, b'P', b'N', b'G', 0x0D, 0x0A, 0x1A, 0x0A];

fn be32(b: &[u8], at: usize) -> Option<u32> {
    b.get(at..at + 4).map(|s| u32::from_be_bytes([s[0], s[1], s[2], s[3]]))
}

/// Decodes `bytes`; each side at most `max_side`.
pub(crate) fn decode(bytes: &[u8], max_side: u32) -> Result<Image, String> {
    if !bytes.starts_with(&SIGNATURE) {
        return Err("PNG: not a PNG (signature)".into());
    }
    let mut at = 8;
    let mut header: Option<(u32, u32, u8, u8, u8)> = None;
    let mut idat: Vec<u8> = Vec::new();
    let mut palette: Vec<[u8; 4]> = Vec::new();
    let mut ended = false;
    while at < bytes.len() {
        let len = be32(bytes, at).ok_or("PNG: cut chunk length")? as usize;
        let kind = bytes.get(at + 4..at + 8).ok_or("PNG: cut chunk type")?;
        let data = bytes.get(at + 8..at + 8 + len).ok_or("PNG: chunk past the end")?;
        if at + 12 + len > bytes.len() {
            return Err("PNG: chunk CRC past the end".into());
        }
        match kind {
            b"IHDR" => {
                if len != 13 || header.is_some() {
                    return Err("PNG: bad IHDR".into());
                }
                let (w, h) = (be32(data, 0).unwrap_or(0), be32(data, 4).unwrap_or(0));
                let (depth, color, compression, filter, interlace) = (data[8], data[9], data[10], data[11], data[12]);
                if w == 0 || h == 0 || w > max_side || h > max_side {
                    return Err(format!("PNG: size {w}x{h} outside 1..{max_side}"));
                }
                if depth != 8 {
                    return Err(format!("PNG: {depth} bits per channel (only 8 is read)"));
                }
                if compression != 0 || filter != 0 {
                    return Err("PNG: unknown compression or filter method".into());
                }
                if interlace != 0 {
                    return Err("PNG: interlaced (not read)".into());
                }
                if !matches!(color, 0 | 2 | 3 | 4 | 6) {
                    return Err(format!("PNG: colour type {color}"));
                }
                header = Some((w, h, depth, color, interlace));
            }
            b"PLTE" => {
                if len % 3 != 0 || len > 768 {
                    return Err("PNG: bad palette".into());
                }
                palette = data.chunks(3).map(|c| [c[0], c[1], c[2], 255]).collect();
            }
            b"tRNS" => {
                if let Some((_, _, _, 3, _)) = header {
                    for (entry, &a) in palette.iter_mut().zip(data) {
                        entry[3] = a;
                    }
                }
            }
            b"IDAT" => {
                if header.is_none() {
                    return Err("PNG: IDAT before IHDR".into());
                }
                if idat.len() + len > 1 << 30 {
                    return Err("PNG: compressed data over 1 GB".into());
                }
                idat.extend_from_slice(data);
            }
            b"IEND" => {
                ended = true;
                break;
            }
            _ => {
                // An unknown chunk: skipped if ancillary (lower-case first letter), refused if critical.
                if kind[0] & 0x20 == 0 {
                    return Err(format!("PNG: unknown critical chunk {}", String::from_utf8_lossy(kind)));
                }
            }
        }
        at += 12 + len;
    }
    let (w, h, _, color, _) = header.ok_or("PNG: no IHDR")?;
    if !ended {
        return Err("PNG: no IEND".into());
    }
    let channels: usize = match color {
        0 => 1,
        2 => 3,
        3 => 1,
        4 => 2,
        _ => 4,
    };
    if color == 3 && palette.is_empty() {
        return Err("PNG: palette image without a palette".into());
    }
    let stride = w as usize * channels;
    let raw_len = (stride + 1).checked_mul(h as usize).ok_or("PNG: too big")?;
    let mut raw = vec![0u8; raw_len];
    let (out, code) = zlib_rs::decompress_slice(&mut raw, &idat, zlib_rs::InflateConfig::default());
    if code != zlib_rs::ReturnCode::Ok || out.len() != raw_len {
        return Err(format!("PNG: inflate failed ({code:?}, {} of {raw_len} bytes)", out.len()));
    }
    let pixels = unfilter(&raw, stride, h as usize, channels)?;
    let mut rgba = Vec::with_capacity(w as usize * h as usize * 4);
    match color {
        0 => pixels.iter().for_each(|&g| rgba.extend_from_slice(&[g, g, g, 255])),
        2 => pixels.chunks(3).for_each(|c| rgba.extend_from_slice(&[c[0], c[1], c[2], 255])),
        3 => {
            for &i in &pixels {
                let p = palette.get(i as usize).ok_or("PNG: palette index out of range")?;
                rgba.extend_from_slice(p);
            }
        }
        4 => pixels.chunks(2).for_each(|c| rgba.extend_from_slice(&[c[0], c[0], c[0], c[1]])),
        _ => rgba = pixels,
    }
    Ok(Image { width: w, height: h, rgba })
}

/// Worst-case transient bytes a `decode` + `texture()` of `bytes` can allocate, without allocating the image:
/// compressed IDAT copy, inflate/filter scratch, the RGBA image and its full mip chain while packing.
/// For malformed headers it returns a safe worst case (up to double the input/file for the IDAT copy), never `None`.
pub(crate) fn peak_bytes(bytes: &[u8], max_side: u32) -> u64 {
    let fallback = (bytes.len() as u64).saturating_mul(2).saturating_add(1024);
    if !bytes.starts_with(&SIGNATURE) {
        return fallback;
    }
    let (mut at, mut idat) = (8usize, 0u64);
    let mut header = None;
    while let Some(len) = be32(bytes, at) {
        let len = len as usize;
        let (Some(kind), Some(end)) = (bytes.get(at + 4..at + 8), at.checked_add(8).and_then(|v| v.checked_add(len))) else { break };
        let Some(data) = bytes.get(at + 8..end) else { break };
        at = at.checked_add(12).and_then(|v| v.checked_add(len)).unwrap_or(bytes.len());
        match kind {
            b"IHDR" => {
                if len != 13 {
                    return fallback;
                }
                let (Some(w), Some(h)) = (be32(data, 0), be32(data, 4)) else { return fallback };
                let (depth, color) = (data[8], data[9]);
                let channels: u64 = match color {
                    0 | 3 => 1,
                    2 => 3,
                    4 => 2,
                    6 => 4,
                    _ => return fallback,
                };
                if depth != 8 || w == 0 || h == 0 || w > max_side || h > max_side {
                    return fallback;
                }
                header = Some((u64::from(w), u64::from(h), channels, color));
            }
            b"IDAT" => idat = idat.saturating_add(len as u64),
            b"IEND" => break,
            _ => {}
        }
    }
    let Some((w, h, channels, color)) = header else { return fallback };
    let Some(stride) = w.checked_mul(channels) else { return fallback };
    let Some(raw) = stride.checked_add(1).and_then(|v| v.checked_mul(h)) else { return fallback };
    let Some(pixels) = stride.checked_mul(h) else { return fallback };
    let Some(rgba) = w.checked_mul(h).and_then(|v| v.checked_mul(4)) else { return fallback };
    // `idat` grows by doubling; `raw` and `pixels` live while the RGBA copy is made (colour type 6 reuses pixels).
    let idat_cap = idat.saturating_mul(2).saturating_add(1024);
    let rgba_copy = if color == 6 { 0 } else { rgba };
    let decode = idat_cap.saturating_add(raw).saturating_add(pixels).saturating_add(rgba_copy);
    // `pic.rgba` + full mip chain (~4/3) + one packed level's replacement while the old level is still live.
    let texture = rgba.saturating_mul(4).saturating_add(4096);
    decode.max(texture).max(fallback)
}

/// Undoes PNG's per-row filters (bytes per pixel = `channels`, 8-bit).
fn unfilter(raw: &[u8], stride: usize, rows: usize, bpp: usize) -> Result<Vec<u8>, String> {
    let mut out = vec![0u8; stride * rows];
    for y in 0..rows {
        let line = &raw[y * (stride + 1)..(y + 1) * (stride + 1)];
        let (kind, src) = (line[0], &line[1..]);
        let (done, rest) = out.split_at_mut(y * stride);
        let prev = if y == 0 { None } else { Some(&done[(y - 1) * stride..]) };
        let cur = &mut rest[..stride];
        for x in 0..stride {
            let a = if x >= bpp { cur[x - bpp] } else { 0 };
            let b = prev.map_or(0, |p| p[x]);
            let c = if x >= bpp { prev.map_or(0, |p| p[x - bpp]) } else { 0 };
            let add = match kind {
                0 => 0,
                1 => a,
                2 => b,
                3 => ((u16::from(a) + u16::from(b)) / 2) as u8,
                4 => paeth(a, b, c),
                k => return Err(format!("PNG: filter type {k} in row {y}")),
            };
            cur[x] = src[x].wrapping_add(add);
        }
    }
    Ok(out)
}

fn paeth(a: u8, b: u8, c: u8) -> u8 {
    let p = i16::from(a) + i16::from(b) - i16::from(c);
    let (pa, pb, pc) = ((p - i16::from(a)).abs(), (p - i16::from(b)).abs(), (p - i16::from(c)).abs());
    if pa <= pb && pa <= pc {
        a
    } else if pb <= pc {
        b
    } else {
        c
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn peak_has_safe_fallback_for_malformed_png() {
        let bad = b"not a png at all";
        assert_eq!(peak_bytes(bad, 4096), bad.len() as u64 * 2 + 1024);
        let png = encode(4, 4, &[255u8; 4 * 4 * 4], 0);
        let cut = &png[..png.len() - 6];
        assert!(peak_bytes(cut, 4096) >= cut.len() as u64 * 2 + 1024);
        assert!(peak_bytes(&png, 4096) >= 4 * 4 * 4 * 4);
    }
}

/// A PNG of `rgba` (`w` x `h`), every row with filter `filter` (for the tests of this module and of the glb
/// reader; zlib-rs compresses).
#[cfg(test)]
pub(crate) fn encode(w: u32, h: u32, rgba: &[u8], filter: u8) -> Vec<u8> {
    fn chunk(out: &mut Vec<u8>, kind: &[u8; 4], data: &[u8]) {
        out.extend_from_slice(&(data.len() as u32).to_be_bytes());
        out.extend_from_slice(kind);
        out.extend_from_slice(data);
        out.extend_from_slice(&[0, 0, 0, 0]); // CRC not checked by the reader
    }
    let stride = w as usize * 4;
    let mut raw = Vec::new();
    for y in 0..h as usize {
        raw.push(filter);
        let row = &rgba[y * stride..(y + 1) * stride];
        let prev = (y > 0).then(|| &rgba[(y - 1) * stride..y * stride]);
        for x in 0..stride {
            let a = if x >= 4 { row[x - 4] } else { 0 };
            let b = prev.map_or(0, |p| p[x]);
            let c = if x >= 4 { prev.map_or(0, |p| p[x - 4]) } else { 0 };
            let pred = match filter {
                0 => 0,
                1 => a,
                2 => b,
                3 => ((u16::from(a) + u16::from(b)) / 2) as u8,
                _ => paeth(a, b, c),
            };
            raw.push(row[x].wrapping_sub(pred));
        }
    }
    let mut packed = vec![0u8; zlib_rs::compress_bound(raw.len())];
    let (packed, code) = zlib_rs::compress_slice(&mut packed, &raw, zlib_rs::DeflateConfig::default());
    assert_eq!(code, zlib_rs::ReturnCode::Ok);
    let mut out = SIGNATURE.to_vec();
    let mut ihdr = Vec::new();
    ihdr.extend_from_slice(&w.to_be_bytes());
    ihdr.extend_from_slice(&h.to_be_bytes());
    ihdr.extend_from_slice(&[8, 6, 0, 0, 0]);
    chunk(&mut out, b"IHDR", &ihdr);
    chunk(&mut out, b"tEXt", b"made by a test");
    chunk(&mut out, b"IDAT", packed);
    chunk(&mut out, b"IEND", &[]);
    out
}

