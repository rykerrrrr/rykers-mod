// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// keepcore.h: no made thing goes through a mounted map, whatever the slabs do. Included by walk.h after mounted_core.h; no game call in it (test\drop.cpp).
//
// A slab has to be made, and in time, and the game has to take it; the
// map's own faces are known exactly in every frame. So every loose thing's box is looked at against them once a frame, held ones and far ones too, slab or no slab:
// - its middle, from where it was a frame ago to where it is now: a floor or a wall in between was gone through. Back to the side it came from;
// - its middle straight down and its corners: what is under a floor that it was over a moment ago goes back on it. A corner that came in from the side (a step)
//   is not under it: the wall there holds it;
// - the corners against walls, seen from the middle.
// Only its speed into the map is taken; what it does along the floor is kept, and rubs off. While no slab holds it, it stays on the floor this way, lies down flat
// and is put to rest. A slab that does hold it leaves nothing to do here. Where the map has no floor nothing is held: over an edge, in a shaft, beside the map.
#pragma once
#include "mounted_core.h"
namespace mcore {
struct Shape { V mid, ax[3], half; bool car = false, person = false, limp = false, driven = false; };  // a box as it is turned; a person: a line from their middle (half.z) down to their feet
struct Keep { bool has = false, on = false; V mid, c[8], local, calmAt; int part = 0; float hold = 0, calm = 0; unsigned at = 0; };  // on: it lies on the map by our hand; local: its middle in the part's rest place; at: the frame of the last look (mapkeep.h)
struct Kept { bool put = false, floor = false, wall = false; V by, v, n; float deep = 0; };
inline float reachOf(const Shape& s, V n) { return s.person ? s.half.z * fabsf(n.z) : s.half.x * fabsf(dot(s.ax[0], n)) + s.half.y * fabsf(dot(s.ax[1], n)) + s.half.z * fabsf(dot(s.ax[2], n)); }
inline float belowOf(const Shape& s) {  // from its middle straight down to its underside
    if (s.person) return s.half.z;
    float d = 1e9f;
    for (int i = 0; i < 3; ++i) d = std::min(d, (&s.half.x)[i] / std::max(.001f, fabsf(s.ax[i].z)));
    return d;
}
// Its box says it is deeper that way than a round thing of that size is: a barrel, a ball or a tyre that rolls turns the corners of its box through the floor
inline float roundUnder(const Shape& s) {  // straight down from its middle
    float q = 0;
    for (int i = 0; i < 3; ++i) q += (s.ax[i].z / std::max(.001f, (&s.half.x)[i])) * (s.ax[i].z / std::max(.001f, (&s.half.x)[i]));
    return s.car || s.person ? 0 : std::max(0.f, belowOf(s) - 1 / sqrtf(std::max(q, 1e-6f)));
}
inline float roundOf(const Shape& s, V n) {  // its lowest point along n
    float q = 0;
    for (int i = 0; i < 3; ++i) q += (&s.half.x)[i] * dot(s.ax[i], n) * (&s.half.x)[i] * dot(s.ax[i], n);
    return s.car || s.person ? 0 : std::max(0.f, reachOf(s, n) - sqrtf(q));
}
inline V cornerOf(const Shape& s, int i, float high = 1) { return s.mid + s.ax[0] * (i & 1 ? s.half.x : -s.half.x) + s.ax[1] * (i & 2 ? s.half.y : -s.half.y) + s.ax[2] * ((i & 4 ? s.half.z : -s.half.z) * high); }
inline V layTurn(const Shape& s, V n) {  // the turn that lays it on the side it is closest to
    int b = 0;
    for (int i = 1; i < 3; ++i) if (fabsf(dot(s.ax[i], n)) > fabsf(dot(s.ax[b], n))) b = i;
    const V a = s.ax[b] * (dot(s.ax[b], n) < 0 ? -1.f : 1.f), c = cross(a, n);
    const float l = len(c);
    return l > 1e-4f ? c * (atan2f(l, dot(a, n)) / l) : v3(0, 0, 0);
}
// The part under it moved: it was that far on already. The way to take it along (nothing while a slab or a hand does)
inline V keepRide(Keep& k, const Pose& now, bool carried) {
    const V to = place(now, k.local), by = to - k.mid;
    if (len(by) >= 3) return V();
    for (V& c : k.c) c = c + by;
    k.mid = to, k.calmAt = k.calmAt + by;
    return k.on && !carried ? by : V();
}
constexpr float kKeepRub = 5.9f, kKeepStep = .12f;  // m/s2 along the floor; how far under a floor a corner may have been already
// One frame of one thing. ray(a, b, mode): the map with its moving parts. held: by a gun. ahead: where it is to go is asked, not where it is
template <typename Ray> Kept keepOver(const Ray& ray, Keep& k, Shape s, V v, float dt, bool held, bool ahead = false) {
    Kept o;
    o.v = v, o.n = v3(0, 0, 1);
    const V p0 = s.mid;
    if (!fin(s.mid)) return k = Keep{}, o;
    if (k.has && !ahead && len(s.mid - k.mid) > 4 + len(v) * .5f) k = Keep{};  // brought there
    const auto strike = [&](V n, float bounce) {
        const float in = dot(o.v, n);
        if (in < 0) o.v = o.v - n * (in * (1 + (in < -2.5f && !held ? bounce : 0)));
    };
    const auto onto = [&](const Hit& h) {
        const float in = dot(h.at - s.mid, h.n) + reachOf(s, h.n), up = in / h.n.z;
        s.mid = s.mid + (h.n.z > .75f ? v3(0, 0, up) : h.n * in), o.deep = std::max(o.deep, in), o.floor = true, o.n = h.n;  // thrown at a steep slope: back off it, not up it
        strike(h.n, .2f);
    };
    if (!k.has) {  // first seen: is it in the floor already? Then the first face over its middle is a floor, seen from behind. No higher than itself: a thin floor over it is no reason to lift it
        const Hit h = ray(s.mid, s.mid + v3(0, 0, belowOf(s) + .1f), BOTH);
        if (h.any && h.n.z > .35f) onto(h);
    } else for (int i = 0; i < 4; ++i) {
        const Hit h = ray(k.mid + v3(0, 0, .02f), s.mid, FRONT);
        if (!h.any) break;
        if (i == 3) { s.mid = k.mid, o.v = v3(0, 0, 0); break; }  // a corner with no way out: where it was
        if (h.n.z > .35f) { onto(h); continue; }
        s.mid = s.mid + h.n * (dot(h.at - s.mid, h.n) + std::min(reachOf(s, h.n), std::max(.05f, dot(k.mid - h.at, h.n))));
        strike(h.n, .3f), o.wall = true;
    }
    // Somebody who sits has their middle low and isn't in the floor: only who falls. A car with a driver goes on its springs, which take its box into the floor
    const bool rolls = !held && !k.on && v.z > -2;
    const float tol = held ? .015f : s.person && !s.limp ? (v.z < -1 ? .3f : 1e9f) : s.person && !k.on ? .3f : s.driven ? .4f : k.on ? .004f : s.car ? .15f : .05f;
    if (!s.person) {  // walls: the deepest corner, unless the other side is a wall as well
        const auto deepest = [&](V* n) {
            const float most_ = held ? .02f : s.car ? .12f : .06f;
            float most = 0, d = 0;
            for (int i = 0; i < 8; ++i) {
                const V c = cornerOf(s, i, s.car ? .3f : 1);
                const Hit h = ray(s.mid, c, FRONT);
                if (h.any && h.n.z <= .35f && dot(h.at - c, h.n) > std::max(most, most_ + (rolls ? roundOf(s, h.n * -1) : 0))) most = d = dot(h.at - c, h.n), *n = h.n;
            }
            return d;
        };
        V n, m;
        if (const float d = deepest(&n)) {
            const V was = s.mid;
            s.mid = s.mid + n * d;
            if (ray(was, s.mid, FRONT).any || (deepest(&m) && dot(m, n) < -.3f)) s.mid = was;
            else strike(n, .3f), o.wall = true;
        }
    }
    const float d = belowOf(s);
    const Hit u = ray(s.mid, s.mid - v3(0, 0, d + 1), FRONT);
    k.part = 0;
    if (u.any && u.n.z > .35f) {  // with nothing under its middle it goes over the edge
        float most = u.at.z - (s.mid.z - d);
        V n = u.n;
        if (most <= (s.car && !held && !k.on ? std::max(tol, .3f) : tol + (rolls ? roundUnder(s) : 0))) most = 0;  // a car's belly is higher than its box over a hump
        const float low = tol + (rolls ? roundOf(s, v3(0, 0, -1)) : 0);
        if (!s.person) for (int i = 0; i < 8; ++i) {
            const V c = cornerOf(s, i), top = v3(c.x, c.y, s.mid.z);
            if (c.z > s.mid.z - .01f || ray(s.mid, top, FRONT).any) continue;
            const Hit h = ray(top, c, FRONT);
            if (!h.any || h.n.z <= .35f || h.at.z - c.z <= std::max(low, most) || (k.has && dot(k.c[i] - h.at, h.n) < -kKeepStep)) continue;
            most = h.at.z - c.z, n = h.n;
        }
        if (most > 0) s.mid.z += most, o.deep = std::max(o.deep, most), o.floor = true, o.n = n, strike(n, .2f);
        k.part = s.mid.z - d - u.at.z < .3f ? u.part : 0;
    }
    if (k.has) if (const Hit h = ray(k.mid, s.mid, FRONT); h.any) s.mid = k.mid, strike(h.n, 0), o.wall = true;  // put out of one face through the next: where it was
    const bool lies = !held && !s.driven && (s.limp || !s.person);
    if (o.floor && lies) {
        const V along = o.v - o.n * dot(o.v, o.n);
        const float l = len(along);
        if (l > 1e-4f) o.v = o.v - along * std::min(1.f, kKeepRub * dt / l);
    }
    if (o.floor && lies) k.on = true, k.hold = .4f;
    else if (k.on && ((k.hold -= dt) <= 0 || !lies)) k.on = false;
    if (!k.on || len(s.mid - k.calmAt) > .03f) k.calmAt = s.mid, k.calm = 0;
    else k.calm += std::min(dt, .1f);
    k.has = true, k.mid = s.mid;
    for (int i = 0; i < 8; ++i) k.c[i] = cornerOf(s, i);
    o.by = s.mid - p0;
    o.put = o.floor || o.wall || len(o.by) > .001f;
    return o;
}
}  // namespace mcore
