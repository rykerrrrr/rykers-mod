// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Coming to a mounted map in a vehicle, without the game: which place on the map's floor takes the whole vehicle, how it stands there, and how fast it may go
// on. Included by walk.h after mounted_core.h; tested by test/vehicles.cpp. On foot it is mcore::landing, as before.
#pragma once
#include "mounted_core.h"

namespace mcore {
struct Hull { float halfW = .95f, halfL = 2.3f, tall = 1.5f; };                 // metres; the middle of its bottom is the point everything here is about
struct Stand { V at, n = v3(0, 0, 1); int how = 0; float apart = 0; };          // how: 1 there, 2 beside it, 3 further down; apart: how far from where it was asked for
constexpr float kLeastAhead = 4.f;

inline V aheadOf(float heading) { return v3(-sinf(heading), cosf(heading), 0); }
inline V sideOf(float heading) { return v3(cosf(heading), sinf(heading), 0); }
inline bool boxTouches(const Floor& f, V mid, const V ax[3], V half) {  // any face of the map in that box
    if (f.nodes.empty()) return false;
    float lo[3], hi[3];
    for (int k = 0; k < 3; ++k) {
        const float r = fabsf((&ax[0].x)[k]) * half.x + fabsf((&ax[1].x)[k]) * half.y + fabsf((&ax[2].x)[k]) * half.z;
        lo[k] = (&mid.x)[k] - r, hi[k] = (&mid.x)[k] + r;
    }
    uint32_t stack[96];
    int sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        const Node& nd = f.nodes[stack[--sp]];
        if (nd.lo[0] > hi[0] || nd.hi[0] < lo[0] || nd.lo[1] > hi[1] || nd.hi[1] < lo[1] || nd.lo[2] > hi[2] || nd.hi[2] < lo[2]) continue;
        if (!nd.count) {
            if (sp + 2 <= 96) stack[sp++] = nd.start, stack[sp++] = uint32_t(&nd - f.nodes.data()) + 1;
            continue;
        }
        for (uint32_t i = nd.start; i < nd.start + nd.count; ++i) {
            const Tri& t = f.tris[i];
            const V w[3] = {t.a - mid, t.a + t.e1 - mid, t.a + t.e2 - mid};
            V c[3];
            for (int k = 0; k < 3; ++k) c[k] = v3(dot(w[k], ax[0]), dot(w[k], ax[1]), dot(w[k], ax[2]));
            if (triBox(c, half)) return true;
        }
    }
    return false;
}
inline bool inWall(const Floor& f, V p) {  // the first face met going up is one seen from inside
    const V to = p + v3(.037f, .053f, 8);
    const Hit in = ray(f, p, to, BACK);
    if (!in.any) return false;
    const Hit out = ray(f, p, to, FRONT);
    return !out.any || in.t <= out.t + 1e-5f;
}
inline void frameOn(V n, float heading, V ax[3]) {  // right, forward, up of what stands on a slope, its nose that way
    ax[2] = unit(n);
    ax[1] = unit(aheadOf(heading) - ax[2] * dot(aheadOf(heading), ax[2]), v3(0, 1, 0));
    ax[0] = cross(ax[1], ax[2]);
}
// Does the vehicle stand with its middle over q: ground under its wheels, at most 45 degrees steep, nothing of the map in its body. rough: a wheel may hang
// and it may scrape a little
inline bool standsAt(const Floor& f, V q, float heading, const Hull& h, float up, float drop, bool rough, Stand* out) {
    V g;
    if (!groundUnder(f, q, up, drop, &g)) return false;
    const V r = sideOf(heading) * std::max(.2f, h.halfW - .2f), a = aheadOf(heading) * std::max(.4f, h.halfL - .5f);
    const V off[4] = {a - r, a + r, v3(0, 0, 0) - a - r, r - a};
    V w[4];
    int on = 0, gone = -1;
    for (int k = 0; k < 4; ++k) {
        if (groundUnder(f, v3(g.x, g.y, g.z) + off[k], 1.2f, 1.6f, &w[k])) ++on;
        else gone = k;
    }
    if (on < (rough ? 3 : 4)) return false;
    if (on == 3) w[gone] = w[gone ^ 1] + w[(gone + 2) & 3] - w[3 - gone];  // where the fourth would be, level with the others
    V n = unit(cross(w[1] - w[2], w[0] - w[3]));
    if (n.z < 0) n = n * -1.f;
    if (n.z < .7f) return false;
    const V at = v3(g.x, g.y, std::max(g.z, (w[0].z + w[1].z + w[2].z + w[3].z) / 4));
    if (at.z - g.z > .8f) return false;  // over a ditch
    V ax[3];
    frameOn(n, heading, ax);
    const float low = rough ? .5f : .3f, high = std::max(low + .2f, h.tall), k = rough ? .88f : 1;
    if (boxTouches(f, at + ax[2] * ((low + high) / 2), ax, v3(h.halfW * k, h.halfL * k, (high - low) / 2)) || inWall(f, at + ax[2] * low)) return false;
    out->at = at, out->n = n;
    return true;
}
// Where a vehicle comes to stand when it arrives over p. Nearest first, back the way it came before the sides; not through a wall from p, unless p itself is in one
inline bool arriveSpot(const Floor& f, V p, float heading, const Hull& h, float up, float drop, Stand* out) {
    const bool shut = inWall(f, p + v3(0, 0, .8f));
    static const float rings[] = {.5f, 1, 1.5f, 2.2f, 3, 4, 5.5f, 7.5f, 10, 13};
    for (int pass = 0; pass < 3; ++pass) {
        const bool rough = pass == 1;
        const float down = pass == 2 ? 60.f : drop;
        if (standsAt(f, p, heading, h, up, down, rough, out)) return out->how = pass == 2 ? 3 : 1, out->apart = len(out->at - p), true;
        for (const float r : rings) {
            Stand best;
            float least = 1e9f;
            for (int i = 0; i < 16; ++i) {
                const float a = i * .3926991f;  // 0: straight back
                const V q = p - turnZ(aheadOf(heading), a) * r;
                Stand s;
                if (!standsAt(f, q, heading, h, up, std::max(down, std::min(r, 5.f)), rough, &s)) continue;
                if (!shut && ray(f, p + v3(0, 0, .8f), v3(s.at.x, s.at.y, std::max(s.at.z, std::min(p.z, s.at.z + up)) + .8f), FRONT).any) continue;
                const float cost = fabsf(s.at.z - p.z) + .1f * std::min(i, 16 - i);
                if (cost < least) least = cost, best = s;
            }
            if (least < 1e9f) return *out = best, out->how = pass == 2 ? 3 : 2, out->apart = len(best.at - p), true;
        }
    }
    return false;
}
// How far it can roll that way before a wall, along the ground (an edge doesn't stop it)
inline float freeAhead(const Floor& f, const Stand& s, V dir, const Hull& h, float most) {
    dir = unit(flatOf(dir), v3(0, 1, 0));
    const V side = v3(dir.y, -dir.x, 0) * (h.halfW * .85f);
    V at = s.at;
    float gone = 0;
    while (gone < most) {
        V next = at + dir * 2.f, g;
        if (groundUnder(f, next, 1.4f, 2.f, &g)) next.z = g.z;
        for (int k = -1; k <= 1; ++k) {
            const Hit w = ray(f, at + side * float(k) + v3(0, 0, .7f), next + side * float(k) + v3(0, 0, .7f), FRONT);
            if (w.any && w.n.z < .6f) return std::max(0.f, gone + 2 * w.t - h.halfL);
        }
        at = next, gone += 2;
    }
    return most;
}
// The speed it goes on with: as it was, along the ground there (never up into the air), and not into a wall that is less than a second away
inline V goOn(const Floor& f, const Stand& s, V v, const Hull& h) {
    const float flat = len(flatOf(v));
    if (!fin(v) || flat < .5f) return v3(0, 0, 0);
    const float is = std::min(flat, 90.f), may = std::max(kLeastAhead, freeAhead(f, s, v, h, is + 4)), go = std::min(is, may);
    const V along = flatOf(v) * (1 / flat);
    return unit(along - s.n * dot(along, s.n)) * go;
}
}  // namespace mcore
