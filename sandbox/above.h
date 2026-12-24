// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Where a new thing is made on a mounted map, without the game: over everything that lies under the whole of it, so that it comes down from there and never
// starts in the ground. Included by walk.h after
// arrive.h; tested by test\above.cpp.
//
// One ray under its middle says nothing about a kerb, a slope or a crate under a corner. Here every face of the map, of its moving parts and of what else
// was made is cut to the column over the thing's own turned box: what is left says at which heights the column is taken. The lowest free stretch over the
// ground that the thing fits in is where it goes; it is held some way up in it, and under a low roof only as far as it goes.
#pragma once
#include "arrive.h"
namespace mcore {
constexpr float kDropCar = .9f, kDropThing = .7f;    // how far it falls
constexpr float kLeastDrop = .05f, kMostLean = .38f;  // under a low roof; radians it is tilted at most, as the ground is. Steeper: it turns by itself when it lands
struct Solid {
    V mid, ax[3], half;
    bool alive = false;
    bool has(V p) const { return fabsf(dot(p - mid, ax[0])) < half.x && fabsf(dot(p - mid, ax[1])) < half.y && fabsf(dot(p - mid, ax[2])) < half.z; }
};  // something else that is there. alive: a person or a vehicle: nothing is made over it or against it
struct NewThing { float halfW = .5f, halfL = .5f, tall = 1, drop = kDropThing, near_ = 13; bool car = false, level = false; };  // near_: how far off it may go; level: never tilted
struct Above { V on, n = v3(0, 0, 1); float heading = 0, drop = 0, lift = 0, apart = 0; };  // on: the middle of its underside once it is down (lift: how far what is under it reaches over the ground there)
inline bool buried(const Floor& f, V p) {  // inside a solid thing. inWall() alone says so under a bridge whose underside isn't in the map as well: from in there most sides are seen from inside too
    if (!inWall(f, p)) return false;
    int n = 0;
    for (int i = 0; i < 4; ++i) {
        const V to = p + turnZ(v3(120, 2.8f, .5f), i * 1.5707963f);
        const Hit in = ray(f, p, to, BACK), out = in.any ? ray(f, p, to, FRONT) : Hit();
        n += in.any && (!out.any || in.t <= out.t + 1e-5f);
    }
    return n >= 3;
}
struct Span { float lo, hi; };
struct Column { V c, a, b, n; float hw = 0, hl = 0, lo = 0, hi = 0; };  // c, a, b: its underside; heights are straight up from it
inline V inColumn(const Column& k, V p) {
    const V d = p - k.c;
    const float t = dot(d, k.n) / k.n.z;
    const V q = d - v3(0, 0, t);
    return v3(dot(q, k.a), dot(q, k.b), t);
}
inline bool cut(const Column& k, const V* tri, Span* out) {  // the heights at which that triangle is in the column
    V p[12], q[12];
    int n = 3;
    for (int i = 0; i < 3; ++i) p[i] = inColumn(k, tri[i]);
    for (int s = 0; s < 6 && n; ++s) {
        const int x = s >> 1;
        const float way = s & 1 ? -1.f : 1.f, most = x == 0 ? k.hw : x == 1 ? k.hl : s == 4 ? k.hi : -k.lo;
        int m = 0;
        for (int i = 0; i < n; ++i) {
            const V a = p[i], b = p[(i + 1) % n];
            const float da = way * (&a.x)[x] - most, db = way * (&b.x)[x] - most;
            if (da <= 0) q[m++] = a;
            if ((da <= 0) != (db <= 0)) q[m++] = a + (b - a) * (da / (da - db));
        }
        n = m;
        for (int i = 0; i < n; ++i) p[i] = q[i];
    }
    if (!n) return false;
    *out = {p[0].z, p[0].z};
    for (int i = 1; i < n; ++i) out->lo = std::min(out->lo, p[i].z), out->hi = std::max(out->hi, p[i].z);
    return true;
}
struct Scene {  // what is there
    const Floor* f = nullptr;
    std::vector<const Part*> parts;  // the solid ones near
    std::vector<Solid> solids;
    bool has = false;                // you: at your middle
    V you;
    Hit operator()(V a, V b, int mode = FRONT) const {
        Hit h = ray(*f, a, b, mode);
        for (const Part* p : parts) {
            const Hit q = ray(*p, a, b, mode);
            if (q.any && (!h.any || q.t < h.t)) h = q;
        }
        return h;
    }
    bool ground(V p, float up, float down, V* at) const {
        const Hit h = (*this)(p + v3(0, 0, up), p - v3(0, 0, down));
        return h.any && h.n.z > .35f && (*at = h.at, true);
    }
};
inline void taken(const Scene& s, const Column& k, std::vector<Span>* out) {
    out->clear();
    float lo[3], hi[3];
    for (int i = 0; i < 3; ++i) {
        const float r = fabsf((&k.a.x)[i]) * k.hw + fabsf((&k.b.x)[i]) * k.hl;
        lo[i] = (&k.c.x)[i] - r + (i == 2 ? k.lo : 0), hi[i] = (&k.c.x)[i] + r + (i == 2 ? k.hi : 0);
    }
    const auto one = [&](V a, V b, V c) {
        const V t[3] = {a, b, c};
        Span x;
        if (cut(k, t, &x)) out->push_back(x);
    };
    const Floor& f = *s.f;
    uint32_t stack[96];
    int sp = 0;
    if (!f.nodes.empty()) stack[sp++] = 0;
    while (sp > 0) {
        const Node& nd = f.nodes[stack[--sp]];
        if (nd.lo[0] > hi[0] || nd.hi[0] < lo[0] || nd.lo[1] > hi[1] || nd.hi[1] < lo[1] || nd.lo[2] > hi[2] || nd.hi[2] < lo[2]) continue;
        if (!nd.count) {
            if (sp + 2 <= 96) stack[sp++] = nd.start, stack[sp++] = uint32_t(&nd - f.nodes.data()) + 1;
            continue;
        }
        for (uint32_t i = nd.start; i < nd.start + nd.count; ++i) one(f.tris[i].a, f.tris[i].a + f.tris[i].e1, f.tris[i].a + f.tris[i].e2);
    }
    for (const Part* p : s.parts) {
        if (p->lo.x > hi[0] || p->hi.x < lo[0] || p->lo.y > hi[1] || p->hi.y < lo[1] || p->lo.z > hi[2] || p->hi.z < lo[2]) continue;
        for (const Tri& t : p->f.tris) one(place(p->now, t.a), place(p->now, t.a + t.e1), place(p->now, t.a + t.e2));
    }
    for (const Solid& o : s.solids) {
        if (o.alive || len(flatOf(o.mid - k.c)) > len(o.half) + k.hw + k.hl) continue;
        for (int i = 0; i < 3; ++i) for (int w = -1; w <= 1; w += 2) {
            const int u = (i + 1) % 3, v = (i + 2) % 3;
            const V m = o.mid + o.ax[i] * (w * (&o.half.x)[i]), du = o.ax[u] * (&o.half.x)[u], dv = o.ax[v] * (&o.half.x)[v];
            one(m - du - dv, m + du - dv, m + du + dv), one(m - du - dv, m + du + dv, m - du + dv);
        }
    }
}
// The lowest free stretch of that height, over the ground. false: it starts higher than most
inline bool freeOver(std::vector<Span>& v, float need, float most, float* high, float* roof) {
    std::sort(v.begin(), v.end(), [](const Span& a, const Span& b) { return a.lo < b.lo; });
    *high = 0, *roof = 1e9f;
    for (const Span& s : v) {
        if (s.lo - *high >= need) { *roof = s.lo; break; }
        *high = std::max(*high, s.hi);
    }
    return *high <= most;
}
inline float beside(V p, V c, float heading, float hw, float hl) {  // how far that point is from the box, seen from above
    const V d = turnZ(flatOf(p - c), -heading);
    return len(v3(std::max(0.f, fabsf(d.x) - hw), std::max(0.f, fabsf(d.y) - hl), 0));
}
inline bool clearOf(const Solid& o, V c, float heading, const NewThing& w, float gap, float lo, float hi) {  // a person or a vehicle there
    V a = v3(1e9f, 1e9f, 1e9f), b = a * -1.f;
    for (int i = 0; i < 8; ++i) {
        const V q = o.mid + o.ax[0] * (i & 1 ? o.half.x : -o.half.x) + o.ax[1] * (i & 2 ? o.half.y : -o.half.y) + o.ax[2] * (i & 4 ? o.half.z : -o.half.z), d = turnZ(flatOf(q - c), -heading);
        a = v3(std::min(a.x, d.x), std::min(a.y, d.y), std::min(a.z, q.z)), b = v3(std::max(b.x, d.x), std::max(b.y, d.y), std::max(b.z, q.z));
    }
    return a.x > w.halfW + gap || b.x < -w.halfW - gap || a.y > w.halfL + gap || b.y < -w.halfL - gap || a.z > hi || b.z < lo;
}
// May it go there, its middle over q? pass 0: with all it should have, but for a low roof. 1: a wheel may hang, on something higher. 2: just so
inline bool aboveAt(const Scene& s, V q, float heading, const NewThing& w, float up, float down, int pass, Above* out) {
    static const float carLift[] = {.5f, 1.5f, 4}, lift_[] = {3, 4, 4}, least[] = {.15f, .05f, 0}, keep[] = {3, 1.6f, .7f}, gaps[] = {.6f, .4f, .25f};
    V g, at, n = v3(0, 0, 1);
    if (!s.ground(q, up, down, &g)) return false;
    at = g;
    if (!w.level && std::max(w.halfW, w.halfL) > .2f) {  // as the ground is under its wheels, or its corners
        const V r = sideOf(heading) * (w.car ? std::max(.2f, w.halfW - .2f) : w.halfW * .8f), a = aheadOf(heading) * (w.car ? std::max(.4f, w.halfL - .5f) : w.halfL * .8f);
        const V off[4] = {a - r, a + r, v3(0, 0, 0) - a - r, r - a};
        V c[4];
        int on = 0, gone = -1;
        for (int k = 0; k < 4; ++k) {
            if (s.ground(g + off[k], 1.2f, 1.6f, &c[k])) ++on;
            else gone = k;
        }
        if (on < (w.car ? pass ? 3 : 4 : pass ? 0 : 3)) return false;
        if (on == 3) c[gone] = c[gone ^ 1] + c[(gone + 2) & 3] - c[3 - gone];
        if (on > 2) {
            n = unit(cross(c[1] - c[2], c[0] - c[3]));
            if (n.z < 0) n = n * -1.f;
            static const float steep[] = {.96f, .92f, .86f}, uneven[] = {.15f, .3f, 9};  // 16, 23 and 31 degrees: on steeper ground, stairs say, it would only roll off
            if (w.car && (n.z < steep[pass] || fabsf(c[0].z - c[1].z + c[2].z - c[3].z) / 4 > uneven[pass])) return false;
            if (n.z < .7f) n = v3(0, 0, 1);
            at.z = std::max(g.z, (c[0].z + c[1].z + c[2].z + c[3].z) / 4);
            if (at.z - g.z > .8f) { if (w.car) return false; at = g; }
            if (const float flat = len(flatOf(n)); flat > sinf(kMostLean)) n = flatOf(n) * (sinf(kMostLean) / flat) + v3(0, 0, cosf(kMostLean));
        }
    }
    if (w.level && std::max(w.halfW, w.halfL) > .8f) {  // a build: not half over an edge, the map's own least of all
        int on = 0;
        for (int k = 0; k < 4; ++k) {
            V c;
            on += s.ground(g + sideOf(heading) * (k & 1 ? w.halfW : -w.halfW) * .9f + aheadOf(heading) * (k & 2 ? w.halfL : -w.halfL) * .9f, 1.2f, pass < 2 ? 2.5f : 8.f, &c);
        }
        if (on < 4) return false;
    }
    V ax[3];
    frameOn(n, heading, ax);
    static thread_local std::vector<Span> t;
    const float tall = w.tall / n.z + .06f, more = std::max(w.halfW, w.halfL) * len(flatOf(n));
    Column k{at, ax[0], ax[1], n, w.halfW + .06f, w.halfL + .06f, -.5f, tall + lift_[pass] + w.drop + 1 + more};
    taken(s, k, &t);
    float high, roof;
    if (!freeOver(t, tall + kLeastDrop, w.car ? carLift[pass] : lift_[pass], &high, &roof)) return false;
    const float drop = std::min(w.drop, roof - high - tall);
    if (drop < w.drop * least[pass] - .001f) return false;
    if (high > .6f) for (int i = 0; i < 5; ++i) {  // never up through a ceiling, onto the storey over it
        const V c = at + v3(0, 0, .1f) + (i ? ax[0] * (i & 1 ? w.halfW : -w.halfW) + ax[1] * (i & 2 ? w.halfL : -w.halfL) : v3(0, 0, 0));
        const Hit h = s(c, c + v3(0, 0, high + drop + tall));
        if (h.any && h.n.z < -.3f) return false;
    }
    out->on = at + v3(0, 0, high), out->n = n, out->heading = heading, out->drop = drop, out->lift = high;
    if (const int need = w.car || pass < 2 ? 4 : 2) {  // it would lie there, not tip off a railing or the top of the stairs: something close under each quarter
        int on = 0;
        for (int quarter = 0; quarter < 4; ++quarter) for (int i = 0; i < 9; ++i) {
            const V p = out->on + ax[0] * ((quarter & 1 ? 1 : -1) * w.halfW * (.15f + .4f * (i % 3))) + ax[1] * ((quarter & 2 ? 1 : -1) * w.halfL * (.15f + .4f * (i / 3)));
            V c;
            bool any = s.ground(p, .1f, .35f, &c);
            for (size_t k = 0; k < s.solids.size() && !any; ++k) if (!s.solids[k].alive) for (float d = .02f; d < .36f && !any; d += .11f) any = s.solids[k].has(p - v3(0, 0, d));
            if (!any) continue;
            ++on;
            break;
        }
        if (on < need) return false;
    }
    const V held = out->on + v3(0, 0, drop);
    if (buried(*s.f, out->on + n * std::min(.3f, w.tall * .5f)) || buried(*s.f, held + n * (w.tall * .5f))) return false;
    if (std::max(w.halfW, w.halfL) > .8f) for (int i = 0; i < 4; ++i)  // a long one: no end of it in a block that has no wall in the map
        if (buried(*s.f, held + n * (w.tall * .5f) + ax[0] * (i & 1 ? w.halfW : -w.halfW) + ax[1] * (i & 2 ? w.halfL : -w.halfL))) return false;
    if (boxTouches(*s.f, held + n * (w.tall * .5f), ax, v3(w.halfW, w.halfL, w.tall * .5f))) return false;  // it leans: its top isn't over its underside
    if (s.has && s.you.z > out->on.z - 2 && s.you.z < held.z + w.tall + 2 && beside(s.you, out->on, heading, w.halfW, w.halfL) < (w.car ? keep[pass] : std::min(keep[pass], .8f))) return false;
    for (const Solid& o : s.solids) if (o.alive && !clearOf(o, out->on, heading, w, w.car ? gaps[pass] : .25f, out->on.z - .6f, held.z + w.tall + 1.f)) return false;
    return true;
}
// Over p, or the nearest good place round it that isn't behind a wall: turned as asked, a vehicle else a quarter further. One pass (0 to 2): the caller may rest between them
template <typename Rest> bool aboveSpot(const Scene& s, V p, float heading, const NewThing& w, float up, float down, int pass, Above* out, const Rest& rest) {  // rest(is there one already): asked between the places; false: no more places
    static const float rings[] = {0, .5f, 1, 1.5f, 2.2f, 3, 4, 5.5f, 7.5f, 10, 13};
    const bool shut = buried(*s.f, p + v3(0, 0, .8f));
    const V away = s.has ? unit(flatOf(p - s.you), aheadOf(heading)) : aheadOf(heading);  // away from you first
    float least = 1e9f;
    for (const float r : rings) {
        if (r > w.near_ || r >= least) break;
        for (int i = 0; i < (r > 0 ? 16 : 1); ++i) for (int turn = 0; turn < (w.car ? 2 : 1); ++turn) {
            if (!rest(least < 1e9f)) return least < 1e9f;
            const V q = p + turnZ(away, i * .3926991f) * r;
            Above a;
            const float cost0 = r + turn + .05f * std::min(i, 16 - i);
            if (cost0 >= least || !aboveAt(s, q, heading + turn * 1.5707963f, w, up, std::max(down, std::min(r, 5.f)), pass, &a)) continue;
            const float cost = cost0 + (w.drop - a.drop) * 2 + a.lift * .5f + (w.car ? std::max(0.f, acosf(std::min(1.f, a.n.z)) - .14f) * 12 : 0.f) + fabsf(a.on.z - a.lift - p.z) * .3f;
            if (cost >= least || (!shut && r > 0 && s(p + v3(0, 0, .8f), v3(q.x, q.y, a.on.z + .8f)).any)) continue;
            least = cost, *out = a, out->apart = len(flatOf(q - p));
        }
    }
    return least < 1e9f;
}
inline bool aboveSpot(const Scene& s, V p, float heading, const NewThing& w, float up, float down, int pass, Above* out) { return aboveSpot(s, p, heading, w, up, down, pass, out, [](bool) { return true; }); }
}  // namespace mcore
