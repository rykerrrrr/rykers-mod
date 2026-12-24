// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Ladders of a mounted map, without a single game call (as mapcore.h and mounted_core.h), so test\ladders.cpp can climb them alone. ladders.h is the game side.
// Two kinds: func_useableladder (kv point0 and point1: where the feet are at both ends; info_ladder_dismount near an end: where to step off) and a ladder
// brush ("vol": you climb in front of it). Frame: the map's, metres, z up; a ladder that hangs on a moving thing is kept at rest and turned by World::at.
#pragma once
#include "mapcore.h"

namespace mladder {
using namespace mcore;
struct Cfg {  // Rykers\ladders.txt
    float up = 2.2f, down = 2.6f, fast = 2, reach = .6f, useReach = 1.2f, topReach = 1.3f, lookDown = 20, gap = .4f, step = .6f;
};
using Solid = std::function<Hit(V, V)>;  // the first face between two points, the map's or a moving part's

struct Ladder {
    int ent = -1;
    V a, b;             // your feet at the bottom and at the top, at rest
    V n;                // flat, from the ladder to you; 0: no wall tells
    float half = 0;     // how far to the side you may be (a wide brush)
    std::vector<V> steps;  // info_ladder_dismount near it
    bool brush = false;
    float drop = 0;     // from the bottom end down to a floor, 1000: none
    bool top = false;   // somewhere to step off up there
    float hop = 1;      // and how far down that may be
    V off;              // where that is
    float high() const { return b.z - a.z; }
    V at(float s) const { const float h = high(); return a + (b - a) * (h > .01f ? s / h : 0); }
    V side() const { return cross(v3(0, 0, 1), n); }
};
constexpr float kFar = 900;  // metres: no Source map goes further out
inline bool sane(V p) { return fin(p) && fabsf(p.x) < kFar && fabsf(p.y) < kFar && fabsf(p.z) < kFar; }
// The first face from a to b that is (part) or isn't a moving part's, whatever of the other kind is before it
inline Hit only(bool part, V a, V b, const Solid& hit) {
    for (int i = 0; i < 12; ++i) {
        const Hit h = hit(a, b);
        if (!h.any || (h.part != 0) == part) return h;
        const V d = b - h.at;
        const float l = len(d);
        if (l < .02f) break;
        a = h.at + d * (.01f / l);
    }
    return Hit();
}
inline V flatUnit(V v) { v.z = 0; const float l = len(v); return l > 1e-4f ? v * (1 / l) : V(); }

// Room for somebody to stand at g (their feet)
inline bool standRoom(V g, const Solid& hit, float tall) {
    if (hit(g + v3(0, 0, .12f), g + v3(0, 0, tall)).any) return false;
    for (int i = 0; i < 4; ++i) if (hit(g + v3(0, 0, .8f), g + v3(0, 0, .8f) + turnZ(v3(.24f, 0, 0), i * 1.5708f)).any) return false;
    return true;
}
// Where to step off near `from` (the feet on the ladder): the map's own points first, the one most the way you look; else the nearest floor round it.
// A floor under `low` (the one the ladder stands on) only counts on the other side of the wall
inline bool landing(V from, V ahead, const std::vector<V>& steps, const Solid& hit, float up, float down, V* to, float low = -1e9f, V wall = V()) {
    const auto good = [&](V p, float tall, float down, V* g) {
        const Hit h = hit(p + v3(0, 0, up), p - v3(0, 0, down));
        if (!h.any || h.n.z < .6f || !standRoom(h.at, hit, tall)) return false;
        const float z = std::max(h.at.z, from.z);  // up first, then over
        const V c = v3(from.x, from.y, z);
        if (hit(from + v3(0, 0, .9f), c + v3(0, 0, tall)).any || hit(c + v3(0, 0, .6f), v3(h.at.x, h.at.y, z + .6f)).any || hit(c + v3(0, 0, 1.1f), v3(h.at.x, h.at.y, z + 1.1f)).any) return false;
        *g = h.at;
        return true;
    };
    float best = -9;
    for (const V& p : steps) {
        V g;
        if (fabsf(p.z - from.z) > 1.6f || len(flatOf(p - from)) > 2.6f || !good(p, 1.7f, std::max(down, 2.f), &g)) continue;  // the map says so: also when it is a hop down
        const float k = dot(flatUnit(p - from), ahead);
        if (k > best) best = k, *to = g;
    }
    if (best > -9) return true;
    for (const float tall : {1.75f, 1.2f})  // a low hatch only when there is nothing better
        for (const float r : {.75f, 1.05f, 1.4f})
            for (const int k : {0, 1, -1, 2, -2, 3, -3, 4}) if (good(from + turnZ(ahead, k * .7854f) * r, tall, down, to) && (to->z > low || dot(flatOf(*to - from), wall) > .4f)) return true;
    return false;
}
// The way to the wall the ladder is on, from the line you climb: most rays that meet something near, the nearest of those
inline V wallOf(V a, V b, const Solid& hit, V hint) {
    V best;
    float top = 0;
    for (int k = 0; k < 16; ++k) {
        const V d = turnZ(v3(0, 1, 0), k * .3927f);
        float sum = 0;
        for (int i = 1; i <= 5; ++i) {
            const V p = a + (b - a) * (i / 6.f) + v3(0, 0, .5f);
            const Hit h = hit(p, p + d * 1.2f);
            if (h.any) sum += (1.3f - h.t * 1.2f) * std::max(.2f, -dot(h.n, d));
        }
        sum *= 1 + .15f * dot(d, hint);  // two walls as near: the one you came at
        if (sum > top + 1e-3f) top = sum, best = d;
    }
    return top > .8f ? best : V();
}

inline float toFloor(const V& p, const Solid& hit) {  // from the bottom end down to where you can stand
    const Hit h = hit(p + v3(0, 0, .5f), p - v3(0, 0, 60));
    return h.any && h.n.z > .35f ? p.z - h.at.z : 1000.f;
}
inline void ends(Ladder* l, const Solid& hit) {
    const V mid = l->at(l->high() / 2);
    if (l->brush) {  // through a floor or a ceiling nobody climbs
        int in = 0;  // the back of a wall
        for (const V& d : {v3(1, 0, 0), v3(0, 1, 0), v3(0, 0, 1), v3(-1, 0, 0), v3(0, -1, 0)}) { const Hit h = hit(mid + v3(0, 0, .5f), mid + v3(0, 0, .5f) + d * 60); in += h.any && dot(h.n, d) > .01f; }
        if (in > 2) return void(l->b = l->a);
        const Hit u = hit(mid + v3(0, 0, .5f), l->b + v3(0, 0, 1.85f));
        if (u.any && u.at.z - 1.85f < l->b.z) l->b = l->at(std::max(0.f, u.at.z - 1.85f - l->a.z));
        const Hit d = hit(mid + v3(0, 0, .5f), l->a);
        if (d.any) l->a = l->at(std::max(0.f, d.at.z - l->a.z));
    }
    if (l->high() < .8f) return;
    l->drop = toFloor(l->a, hit);
    if (l->drop > -.5f && l->drop < 1.05f) l->a.z -= l->drop, l->drop = 0;  // down to the floor itself
    V& g = l->off;
    const V ahead = len(l->n) > .5f ? l->n * -1 : wallOf(l->a, l->b, hit, V());
    const Solid still = [&hit](V a, V b) { return only(false, a, b, hit); };  // what is shut now may be open later
    for (const float hop : {1.f, 3.f})  // 3: over a wall, or rails that go on over the floor
        for (const Solid* s : {&hit, &still}) if (!l->top) l->hop = hop, l->top = landing(l->b, len(ahead) > .5f ? ahead : v3(0, 1, 0), l->steps, *s, .8f, hop, &g, l->a.z + 1, ahead);
    if (l->brush && l->top)  // off as soon as it goes, over a parapet if there is one
        for (float z = std::max(g.z, l->a.z + .8f); z < l->b.z; z += .2f) { V k; if (landing(l->at(z - l->a.z), ahead, l->steps, hit, .8f, 1.f, &k)) { l->hop = 1, l->off = k, l->b = l->at(z - l->a.z); break; } }
}

// All ladders of a map, at rest. `flat`, if given: how many ladder brushes are no ladder (sheets on the water)
inline std::vector<Ladder> find(mlife::World& w, const Solid& hit, const Cfg& cfg, int* flat = nullptr) {
    std::vector<Ladder> out;
    std::vector<V> steps;
    for (const mlife::Ent& x : w.e) if (x.cls == "info_ladder_dismount") steps.push_back(x.pos);
    struct Slab { int ent; V n, c; float thick, half, lo, hi, lean; };  // n: flat; c: its middle at height 0; lean: how far it goes along n a metre up
    std::vector<Slab> slabs;
    for (size_t i = 0; i < w.e.size() && out.size() + slabs.size() < 600; ++i) {
        const mlife::Ent& x = w.e[i];
        if (x.c != mlife::C_LADDER) continue;
        if (x.has("point0") && x.has("point1")) {
            Ladder l;
            l.ent = int(i);
            const auto in = [&](const char* k) { const V v = mlife::numbers(x.str(k)); return v3(-v.y, v.x, v.z) * mlife::kInch; };
            l.a = in("point0"), l.b = in("point1");
            if (!sane(l.a) || !sane(l.b)) continue;
            if (l.a.z > l.b.z) std::swap(l.a, l.b);
            for (const V& p : steps) if (len(p - l.a) < 2.6f || len(p - l.b) < 2.6f) l.steps.push_back(p);
            if (l.high() > .5f) l.n = wallOf(l.a, l.b, hit, V()) * -1, ends(&l, hit), out.push_back(std::move(l));
            continue;
        }
        for (const mlife::Vol& v : x.vol) {
            const V mid = (v.lo + v.hi) * .5f, d = v.hi - v.lo;
            if (!sane(v.lo) || !sane(v.hi) || d.x < 0 || d.y < 0 || slabs.size() >= 600) continue;
            if (d.z < 1) { if (flat) ++*flat; continue; }
            Slab s{int(i), d.x < d.y ? v3(1, 0, 0) : v3(0, 1, 0), mid, std::min(d.x, d.y), std::max(d.x, d.y) / 2, v.lo.z, v.hi.z, 0};
            for (const auto& p : v.planes) for (const auto& q : v.planes) {  // turned or leaning: by its two nearest faces
                const float l = len(flatOf(p.first));
                if (l < .8f || dot(p.first, q.first) > -.999f) continue;
                const float thick = (p.second + q.second) / l;
                if (thick > .001f && thick < s.thick - .001f) {
                    s.n = flatUnit(p.first), s.thick = thick, s.lean = -p.first.z / l;
                    s.half = 0;
                    const V side = cross(v3(0, 0, 1), s.n);
                    for (const auto& r : v.planes) if (fabsf(dot(r.first, side)) > .999f) s.half = std::max(s.half, fabsf(r.second - dot(r.first, mid)));
                    if (s.half <= 0) s.half = std::max(d.x, d.y) / 2;
                }
            }
            bool with = false;
            for (Slab& o : slabs) {  // two brushes back to back, or one on the other, are one ladder
                if (o.ent != s.ent && w.e[size_t(o.ent)].parent != x.parent) continue;
                const V by = s.c - o.c;
                const float along = fabsf(dot(by, o.n)), side = fabsf(dot(by, cross(v3(0, 0, 1), o.n)));
                if (fabsf(dot(o.n, s.n)) < .99f || o.lean != 0 || s.lean != 0 || side > .15f || fabsf(o.half - s.half) > .2f) continue;
                if (along < (o.thick + s.thick) / 2 + .1f && fabsf(o.lo - s.lo) < .2f && fabsf(o.hi - s.hi) < .2f) {
                    const float p0 = std::min(-o.thick / 2, dot(by, o.n) - s.thick / 2), p1 = std::max(o.thick / 2, dot(by, o.n) + s.thick / 2);
                    o.c = o.c + o.n * ((p0 + p1) / 2), o.thick = p1 - p0, with = true;
                } else if (along < .05f && fabsf(o.thick - s.thick) < .05f && std::max(o.lo, s.lo) - std::min(o.hi, s.hi) < .1f) o.lo = std::min(o.lo, s.lo), o.hi = std::max(o.hi, s.hi), o.c.z = (o.lo + o.hi) / 2, with = true;
                if (with) break;
            }
            if (!with) slabs.push_back(s);
        }
    }
    for (const Slab& s : slabs)
        for (const float way : {1.f, -1.f}) {
            Ladder l;
            l.ent = s.ent, l.brush = true, l.n = s.n * way;
            const auto on = [&](float z) { const V p = s.c + s.n * (s.lean * (z - s.c.z)) + l.n * (s.thick / 2); return v3(p.x, p.y, z); };
            float free = 9;  // a wall right behind it: that side is none
            for (int i = 1; i <= 5; ++i) {
                const V p = on(s.lo + (s.hi - s.lo) * i / 6) + l.n * .02f;
                const Hit h = hit(p, p + l.n * (cfg.gap + .3f));
                free = std::min(free, h.any ? h.t * (cfg.gap + .3f) : 9.f);
            }
            if (free < .4f) continue;
            const float gap = std::min(cfg.gap, std::max(.2f, free - .25f));
            l.half = std::max(0.f, s.half - .3f);
            l.a = on(s.lo) + l.n * gap, l.b = on(s.hi) + l.n * gap;
            for (const V& p : steps) if (len(p - l.a) < 2.6f || len(p - l.b) < 2.6f) l.steps.push_back(p);
            ends(&l, hit);
            if (l.high() >= .8f) out.push_back(std::move(l));
        }
    return out;
}

struct In {
    bool there = false, may = false;  // there: on foot on the map; may: the keys are yours
    V feet, look;                     // look: the camera's way
    float ahead = 0, aside = 0;       // W and S, D and A
    bool use = false, jump = false, fast = false, ground = false;  // ground: the hidden floor is under where you step off
    std::function<bool(V)> taken;  // a car stands there, where you would step off
    float dt = 0;
};
enum State { NONE, GETTING_ON, ON, STEPPING_OFF, LANDED };
struct Do {
    bool hold = false, started = false, ended = false;
    V feet, face, kick;    // hold: be there, turned to face; ended: let go with this speed
    const char* why = "";  // how it ended
};

class Climber {
public:
    std::vector<Ladder> all;
    State state = NONE;
    int which = -1;
    float s = 0, side = 0, moving = 0;  // up the ladder; beside its middle; metres a second just now (down: under 0)
    V face;                             // to the ladder, now
    bool canGrab = false;               // one is right by you (the hint)
    bool on() const { return state != NONE; }
    bool hanging() const { return state == GETTING_ON || state == ON || state == STEPPING_OFF; }  // no floor may catch you
    V landAt() const { return to_; }
    int ladder() const { return which; }

    Do tick(mlife::World& w, const Solid& hit, const In& in, const Cfg& cfg) {
        Do d;
        const float dt = std::max(0.f, std::min(.1f, in.dt));
        moving = 0, canGrab = false;
        if (rest_ > 0) rest_ -= dt;
        if (state == NONE) {
            if (in.there && find(w, hit, in, cfg)) d.started = true, w.fire(all[size_t(which)].ent, "onplayergotonladder", mlife::kYou);
            else return d;
        }
        const Ladder& l = all[size_t(which)];
        const mlife::Ent& x = w.e[size_t(l.ent)];
        if (!in.there) return letGo(w, "you were taken off it");
        if ((x.dead || x.off) && state < STEPPING_OFF) return letGo(w, "it was switched off");
        const mlife::Xf m = w.at(l.ent);
        if (state <= ON) face = flatUnit(m.turn(face0_));
        const auto point = [&](float at) { return m.to(l.at(at) + l.side() * side); };
        const auto off = [&](V ahead, float up, float down, V* g) {
            std::vector<V> steps = l.steps;
            for (V& p : steps) p = m.to(p);
            return landing(point(s), ahead, steps, hit, up, down, g, down > 1 ? m.to(l.a).z + 1 : -1e9f, len(l.n) > .5f ? face : V()) && !(in.taken && in.taken(*g));
        };
        d.hold = true, d.face = face;
        clock_ += dt;
        if (state == GETTING_ON) {
            const V p = point(s), over = flatOf(p - from_);
            const float lift = down_ ? std::max(0.f, m.to(l.b).z + .05f - from_.z) * (from_.z < m.to(l.b).z - .5f) : 0, flat = len(over), sink = from_.z + lift - p.z;
            const float all_ = std::max(.2f, (lift + flat + fabsf(sink)) / 2.8f), k = std::min(1.f, clock_ / all_), e = k * k * (3 - 2 * k), run = e * (lift + flat + sink);
            if (down_) {  // from the top: up over what stands there, over the edge, then down
                const float a = flat > 0 ? within((run - lift) / flat, 0, 1) : 1;
                d.feet = v3(from_.x + over.x * a, from_.y + over.y * a, from_.z + std::min(run, lift) - within(run - lift - flat, 0, sink));
            } else d.feet = from_ + (p - from_) * e;
            if (k >= 1) state = ON, phase_ = 0;
            return at_ = d.feet, d;
        }
        if (state == ON) {
            if (down_ && in.ahead <= 0) down_ = false;  // still pushing since you came over the top: on down; from then on W is up
            const float want = in.may ? down_ ? -in.ahead : in.ahead : 0;
            if (in.may && in.jump) return letGo(w, "a jump", face * -3.2f + v3(0, 0, 1.6f));
            if (in.may && in.use) { V g; if (off(face, .5f, .8f, &g)) return stepOff(g), d.feet = at_, d; }
            if (fabsf(want) > .2f) {
                const float v = (want > 0 ? cfg.up : cfg.down) * (in.fast ? cfg.fast : 1) * std::min(1.f, fabsf(want)), beat = in.fast || cfg.step <= 0 ? 1 : 1 + within(cfg.step, 0, .9f) * cosf(phase_ * 6.2831853f * 2);
                phase_ += v * dt / .6f;  // hand over hand: a pull each .3 m
                const float by = (want > 0 ? v : -v) * beat * dt * l.high() / std::max(.01f, len(l.b - l.a)), next = within(s + by, 0, l.high());
                const V p = point(s), q = point(next);
                const Hit h = want > 0 ? hit(p + v3(0, 0, 1), q + v3(0, 0, 1.8f)) : hit(p + v3(0, 0, .6f), q + v3(0, 0, .02f));
                if (!h.any || (!l.brush && !h.part)) s = next, moving = dt > 0 ? by / dt : 0;  // a lid or a lift in the way: you wait. The map itself never stops the line it gave
                if (want > 0 && s >= l.high() - .001f) {
                    V g;
                    const V look = flatUnit(in.look), way = len(look) > .5f && dot(look, face) > -.3f ? look : face;
                    if (off(way, .8f, 1, &g)) return stepOff(g), d.feet = at_, d;
                    if (goesOn(w, hit, point(s), true)) return d.feet = at_, d;
                    if (l.hop > 1 && off(way, .8f, l.hop, &g)) return stepOff(g), d.feet = at_, d;
                    stuck = true;
                } else if (want < 0 && s <= .001f) {
                    const bool taken = in.taken && in.taken(point(0));
                    if (l.drop < 1.05f && !taken) return stepOff(point(0)), d.feet = at_, d;
                    if (l.drop >= 1.05f && goesOn(w, hit, point(s), false)) return d.feet = at_, d;
                    if (l.drop < 3.5f && !taken) return letGo(w, "its lower end");
                    stuck = true;
                } else stuck = false;
            }
            return d.feet = at_ = point(s), d;
        }
        if (state == STEPPING_OFF) {
            const float lift = std::max(0.f, to_.z - from_.z + .03f), flat = len(flatOf(to_ - from_)), fall = std::max(0.f, from_.z - to_.z), all_ = std::max(.12f, (lift + flat + fall) / 2.8f), run = std::min(1.f, clock_ / all_) * (lift + flat + fall);
            const float over = flat > 0 ? within((run - lift) / flat, 0, 1) : 1;
            d.feet = v3(from_.x + (to_.x - from_.x) * over, from_.y + (to_.y - from_.y) * over, from_.z + std::min(run, lift) - std::max(0.f, run - lift - flat));
            if (clock_ >= all_) state = LANDED, clock_ = 0, d.feet = to_;
            return at_ = d.feet, d;
        }
        d.feet = to_ + v3(0, 0, .02f);  // LANDED: held till the floor is there
        if (clock_ > .05f && (in.ground || clock_ > 1.5f)) { const bool sure = in.ground; d = letGo(w, sure ? "stepped off" : "stepped off, no floor seen"); }
        return d;
    }
    Do letGo(mlife::World& w, const char* why, V kick = V()) {
        Do d;
        if (state == NONE) return d;
        w.fire(all[size_t(which)].ent, "onplayergotoffladder", mlife::kYou);
        state = NONE, which = -1, rest_ = .7f, stuck = false, moving = 0;
        d.ended = true, d.why = why, d.kick = kick, d.face = face;
        return d;
    }
    bool stuck = false;  // at an end without a floor
    void forget() { *this = Climber{}; }

private:
    V face0_, from_, to_, at_;
    float clock_ = 0, rest_ = 0, phase_ = 0;
    bool down_ = false;
    static float within(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
    void stepOff(V g) { from_ = at_, to_ = g, state = STEPPING_OFF, clock_ = 0; }
    bool goesOn(mlife::World& w, const Solid& hit, V p, bool up) {  // an end in the air, and another ladder takes over there: onto that one
        float best = .9f;
        int to = -1;
        for (size_t i = 0; i < all.size(); ++i) {
            const Ladder& o = all[i];
            const mlife::Ent& x = w.e[size_t(o.ent)];
            if (int(i) == which || x.dead || x.off || o.high() < .8f) continue;
            const mlife::Xf m = w.at(o.ent);
            const V q = m.back(p);
            const float at = within(q.z - o.a.z, 0, o.high()), aside = within(dot(q - o.at(at), o.side()), -o.half, o.half);
            const V g = m.to(o.at(at) + o.side() * aside);
            if ((up ? o.high() - at : at) < .8f || fabsf(g.z - p.z) > 1.6f || len(flatOf(g - p)) >= best || (len(o.n) > .5f && dot(m.turn(o.n * -1), face) < -.3f)) continue;
            if (hit(p + v3(0, 0, 1), g + v3(0, 0, 1)).any) continue;
            best = len(flatOf(g - p)), to = int(i), s = at, side = aside;
        }
        if (to < 0) return false;
        w.fire(all[size_t(which)].ent, "onplayergotoffladder", mlife::kYou), w.fire(all[size_t(to)].ent, "onplayergotonladder", mlife::kYou);
        const mlife::Xf m = w.at(all[size_t(to)].ent);
        const V n = all[size_t(to)].n;
        which = to, face0_ = len(n) > .5f ? n * -1 : flatUnit(m.turnBack(face)), from_ = at_, state = GETTING_ON, clock_ = 0, stuck = false;
        return true;
    }
    bool find(mlife::World& w, const Solid& hit, const In& in, const Cfg& cfg) {
        const V look = flatUnit(in.look), push = flatUnit(look * in.ahead + cross(look, v3(0, 0, 1)) * in.aside);
        const bool pushing = in.may && len(push) > .5f, looksDown = in.look.z < -sinf(cfg.lookDown * mlife::kDeg);
        float best = 1e9f;
        for (size_t i = 0; i < all.size(); ++i) {
            const Ladder& l = all[i];
            const mlife::Ent& x = w.e[size_t(l.ent)];
            if (x.dead || x.off || l.high() < .8f) continue;
            const mlife::Xf m = w.at(l.ent);
            const V q = m.back(in.feet);
            if (q.z < l.a.z - .8f || q.z > l.b.z + 1.f) continue;
            const float up = within(q.z - l.a.z, 0, l.high()), aside = l.half > 0 ? within(dot(q - l.at(up), l.side()), -l.half, l.half) : 0;
            const V p = l.at(up) + l.side() * aside, way = flatOf(p - q);
            const float dist = len(way), nearTop = l.b.z - q.z;
            const bool top = l.top && nearTop < .9f && l.high() > 1.2f;
            const float reach = std::max(cfg.topReach, len(flatOf(l.off - l.b)) + .4f);  // from where you step off up there you get back on
            const bool behind = l.top && !top && l.off.z < l.b.z - .9f && len(q - l.off) < 1.f && l.high() > 1.2f;  // where you hopped down to: E takes you back over
            if (dist > std::max(cfg.useReach, top || behind ? reach : 0.f) || dist - .5f >= best) continue;
            const auto lidded = [&] {  // on the way down onto it: a hatch that is shut
                const V o = m.to(p), d = m.to(l.at(std::max(0.f, l.high() - 1.1f)) + l.side() * aside);
                return only(true, v3(o.x, o.y, std::max(in.feet.z, o.z) + .5f), d + v3(0, 0, .05f), hit).any;
            };
            const V pw = m.to(p);
            if (behind) {
                canGrab = true;
                if (!in.may || !in.use || rest_ > 0 || dot(look, flatUnit(m.turn(way))) < .3f || dist >= best || lidded()) continue;
                best = dist, which = int(i), side = aside, face0_ = len(l.n) > .5f ? l.n * -1 : flatUnit(way) * -1, down_ = true, s = std::max(0.f, l.high() - 1.1f);
                continue;
            }
            bool shut = false;
            for (const float z : {.6f, 1.1f}) shut |= hit(in.feet + v3(0, 0, z), v3(pw.x, pw.y, in.feet.z + z)).any;
            if (shut) continue;
            V wall = m.turn(l.n * -1);
            if (len(wall) < .5f) wall = dist > .15f ? flatUnit(m.turn(way)) : look;
            const V to = dist > .2f ? flatUnit(m.turn(way)) : top ? push : wall;
            const bool front = !l.brush || dot(way * -1, l.n) > -cfg.gap - .1f;
            bool go = false, down = false;
            if (top) {  // you stand over it
                canGrab = true;
                go = pushing && looksDown && dot(push, to) > .5f && dist < reach;
                go |= in.may && in.use && (dist < .5f || dot(look, to) > .3f);
                down = go = go && !lidded();
            }
            if (!go && front && nearTop > .5f) {
                canGrab |= dist < cfg.useReach;
                go = pushing && dist < cfg.reach && dot(push, wall) > .6f;
                go |= in.may && in.use && dist < cfg.useReach && dot(look, wall) > .3f;
                if (go && top && looksDown) go = false;
            }
            const float rank = dist - (down ? .5f : 0);  // you look down: rather that one than one that goes on up from here
            if (!go || rest_ > 0 || rank >= best) continue;
            best = rank, down_ = down, which = int(i), side = aside, face0_ = len(l.n) > .5f ? l.n * -1 : flatUnit(m.turnBack(wall));
            s = down_ ? std::max(0.f, l.high() - 1.1f) : std::min(up, std::max(0.f, l.high() - .3f));
            if (!down_) s = std::max(s, std::min(.3f, l.high() / 2));
        }
        if (best > 1e8f) return false;
        state = GETTING_ON, clock_ = 0, from_ = at_ = in.feet, stuck = false;
        return true;
    }
};
}  // namespace mladder
