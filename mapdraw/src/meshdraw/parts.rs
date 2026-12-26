//! Parts of a mesh that move by themselves (protocol 1.1, `r10\LIVING-MAPS.md` 2.1 and 3): a map's doors, lifts and
//! loose things stay in the map's one `.glb` as nodes named `part:<id>`, so they share its buffers and textures. A
//! list may hold the map ([`item_flags::SPLIT`]) and items for single parts ([`item_flags::PART`]) with matrices of
//! their own; a part without an item is drawn where the file has it.
//!
//! Which submeshes an item draws is a [`Which`], made once per frame by [`resolve`] and used by both draws (the
//! forward one and the G-buffer one). A mesh without parts, or an item without the new bits, is [`Which::Scene`]:
//! the walk over all submeshes that it always was.
//!
//! What cannot be seen is not drawn ([`Seen`]): a map with a thousand loose things is a thousand items.

use std::collections::{HashMap, HashSet};
use std::sync::Arc;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

use super::Key;
use super::glb::Submesh;
use super::maths::M4;
use crate::drawbridge::{Item, MAX_PART, item_flags};

pub(crate) type Bounds = ([f32; 3], [f32; 3]);

pub(crate) const EMPTY: Bounds = ([f32::MAX; 3], [f32::MIN; 3]);

pub(crate) fn grow(b: &mut Bounds, p: [f32; 3]) {
    for k in 0..3 {
        b.0[k] = b.0[k].min(p[k]);
        b.1[k] = b.1[k].max(p[k]);
    }
}

/// The part id itself: digits (with Blender's optional `.001`) in `1..=MAX_PART`.
pub(crate) fn part_number(digits: &str) -> Option<u16> {
    let digits = digits.split('.').next()?;
    if digits.is_empty() || !digits.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    digits.parse::<u16>().ok().filter(|id| (1..=MAX_PART).contains(id))
}

/// The part id in a node's name (`part:<id>`, 1..=[`MAX_PART`]).
pub(crate) fn part_name(name: &str) -> Option<u16> {
    part_number(name.strip_prefix("part:")?)
}

/// One part (in one skin) of a mesh: its submeshes and its box at the rest place, mesh space.
#[derive(Clone, Debug, PartialEq)]
pub(crate) struct Part {
    pub(crate) submeshes: Vec<u32>,
    pub(crate) bounds: Bounds,
}

/// Every part of a mesh, by (part, skin). Empty for a mesh without parts.
#[derive(Clone, Debug, PartialEq, Default)]
pub(crate) struct Table(pub(crate) HashMap<(u16, u8), Part>);

impl Table {
    pub(crate) fn of(submeshes: &[Submesh]) -> Table {
        let mut t: HashMap<(u16, u8), Part> = HashMap::new();
        for (i, s) in submeshes.iter().enumerate().filter(|(_, s)| s.part != 0) {
            let p = t.entry((s.part, s.variant)).or_insert_with(|| Part { submeshes: Vec::new(), bounds: EMPTY });
            p.submeshes.push(i as u32);
            grow(&mut p.bounds, s.bounds.0);
            grow(&mut p.bounds, s.bounds.1);
        }
        Table(t)
    }

    pub(crate) fn get(&self, part: u16, variant: u8) -> Option<&Part> {
        self.0.get(&(part, variant))
    }
}

/// Which submeshes of its mesh an item draws.
#[derive(Clone, Debug, PartialEq)]
pub(crate) enum Which {
    /// The scene as the file has it (every part at rest, skin 0).
    Scene,
    /// The scene without these parts.
    Without(Arc<HashSet<u16>>),
    One(u16, u8),
}

impl Which {
    /// Calls `f` with each submesh drawn and its number, in the file's order.
    pub(crate) fn each<'a>(&self, submeshes: &'a [Submesh], table: &Table, mut f: impl FnMut(usize, &'a Submesh)) {
        match self {
            Which::Scene => submeshes.iter().enumerate().filter(|(_, s)| s.variant == 0).for_each(|(i, s)| f(i, s)),
            Which::Without(own) => submeshes.iter().enumerate().filter(|(_, s)| s.variant == 0 && (s.part == 0 || !own.contains(&s.part))).for_each(|(i, s)| f(i, s)),
            Which::One(part, variant) => {
                if let Some(p) = table.get(*part, *variant) {
                    p.submeshes.iter().filter_map(|&i| Some((i as usize, submeshes.get(i as usize)?))).for_each(|(i, s)| f(i, s));
                }
            }
        }
    }

    /// The box of what is drawn, mesh space (`whole`: the mesh's own).
    pub(crate) fn bounds(&self, table: &Table, whole: Bounds) -> Bounds {
        match self {
            Which::One(part, variant) => table.get(*part, *variant).map_or(EMPTY, |p| p.bounds),
            _ => whole,
        }
    }
}

/// The items of a frame that draw something, each with what it draws: hidden parts and lights fall out (the hidden
/// ones after they took their part out of the map).
pub(crate) fn resolve(items: Vec<(Key, Item)>) -> Vec<(Key, Item, Which)> {
    let mut own: HashMap<Key, HashSet<u16>> = HashMap::new();
    for (k, it) in items.iter().filter(|(_, it)| it.is(item_flags::PART) && !it.is(item_flags::LIGHT)) {
        own.entry(*k).or_default().insert(it.part());
    }
    let own: HashMap<Key, Arc<HashSet<u16>>> = own.into_iter().map(|(k, s)| (k, Arc::new(s))).collect();
    items
        .into_iter()
        .filter(|(_, it)| !it.is(item_flags::HIDDEN | item_flags::LIGHT))
        .map(|(k, it)| {
            let which = if it.is(item_flags::PART) {
                Which::One(it.part(), it.variant())
            } else {
                match own.get(&k) {
                    Some(set) if it.is(item_flags::SPLIT) => Which::Without(set.clone()),
                    _ => Which::Scene,
                }
            };
            (k, it, which)
        })
        .collect()
}

static UNKNOWN: AtomicU64 = AtomicU64::new(0);

/// An item names a part or a skin its mesh does not have: nothing is drawn for it. Counted, said once.
pub(crate) fn unknown(k: Key, part: u16, variant: u8) {
    if UNKNOWN.fetch_add(1, Relaxed) == 0 {
        say!("the mod names part {part} (skin {variant}) of mesh {k:?}, which has none; nothing is drawn for it (said once a part)");
    }
}

/// What of an item can be on screen: its box against the sides of the view, in clip space.
pub(crate) struct Seen {
    /// Object to clip.
    m: M4,
    /// Half the target's height in pixels.
    half_height: f64,
}

/// A thing whose box is smaller than this on screen (pixels, its longest side) is left out.
const LEAST_PIXELS: f64 = 1.0;
/// The view is taken this much wider: the jitter (under a pixel) and rounding never cut a visible edge.
const WIDER: f64 = 1.02;

impl Seen {
    pub(crate) fn new(object_to_clip: &M4, render: [u32; 2]) -> Seen {
        Seen { m: *object_to_clip, half_height: 0.5 * f64::from(render[1].max(1)) }
    }

    /// `false` only when no pixel of the box can be drawn (or, with `small`, all of it is under a pixel).
    pub(crate) fn sees(&self, b: &Bounds, small: bool) -> bool {
        if b.0[0] > b.1[0] {
            return false;
        }
        // Outside when all eight corners are past the same side.
        let mut past = [0u32; 5];
        let (mut lo, mut hi) = ([f64::MAX; 2], [f64::MIN; 2]);
        let mut behind = false;
        for i in 0..8 {
            let p: [f64; 3] = std::array::from_fn(|k| f64::from(if i >> k & 1 == 0 { b.0[k] } else { b.1[k] }));
            let c = |j: usize| p[0] * self.m[0][j] + p[1] * self.m[1][j] + p[2] * self.m[2][j] + self.m[3][j];
            let (x, y, w) = (c(0), c(1), c(3));
            let side = w * WIDER;
            past[0] += u32::from(x < -side);
            past[1] += u32::from(x > side);
            past[2] += u32::from(y < -side);
            past[3] += u32::from(y > side);
            past[4] += u32::from(w <= 0.0);
            if w <= 1e-6 {
                behind = true;
            } else {
                for (k, v) in [x / w, y / w].into_iter().enumerate() {
                    lo[k] = lo[k].min(v);
                    hi[k] = hi[k].max(v);
                }
            }
        }
        if past.contains(&8) {
            return false;
        }
        // (its width in NDC is a wide screen's pixels at least: the height's scale is the smaller one)
        !(small && !behind && (hi[0] - lo[0]).max(hi[1] - lo[1]) * self.half_height < LEAST_PIXELS)
    }
}

