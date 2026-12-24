// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The water of a mounted map, and what floats on it, without the game. <map>.water.json (autopipe/mapwater.py) says where water is: flat tops with an outline,
// how deep it goes, which entity takes it up and down, what is GTA's own sea. A boat is held up at nine points of its underside; the game does the rest
// (falling, bumping). Used by boats.h, tested by test/vehicles.cpp. Map frame, metres.
#pragma once
#include "arrive.h"
#include "mapjson.h"

namespace mcore {
struct Pool { float z = 0, lo = 0; V boxLo, boxHi; std::vector<V> out; int ent = -1, body = 0; bool slime = false, sea = false; float up = 0, rate = 0; };  // up: where its entity took it, from its place in the file; rate: how fast it goes there
struct Water {
    std::vector<Pool> all;
    std::string load(const std::string& text) {  // "" or why not
        mjson::Value v;
        if (const char* why = mjson::open(text, "RYKERS WATER", &v)) return why;
        const mjson::Value* list = v.get("water");
        if (!list || !list->is(mjson::ARR)) return "it has no list of waters";
        std::vector<Pool> got;
        for (const mjson::Value& j : list->arr) {
            if (!j.is(mjson::OBJ) || got.size() >= 4096) continue;
            const auto num = [&](const char* k, float els) { const mjson::Value* q = j.get(k); return q && q->is(mjson::NUM) ? float(q->num) : els; };
            Pool p;
            p.z = num("z", NAN), p.lo = num("lo", NAN), p.ent = int(num("ent", -1)), p.body = int(num("body", 0));
            if (const mjson::Value* s = j.get("sea")) p.sea = s->num != 0;
            if (const mjson::Value* k = j.get("kind")) p.slime = k->str == "slime";
            if (const mjson::Value* o = j.get("out"))
                for (const mjson::Value& c : o->arr) if (c.arr.size() == 2 && p.out.size() < 256) p.out.push_back(v3(float(c.arr[0].num), float(c.arr[1].num), 0));
            bool ok = fin(p.z) && fin(p.lo) && p.lo < p.z && p.out.size() > 2;
            p.boxLo = v3(1e9f, 1e9f, 0), p.boxHi = v3(-1e9f, -1e9f, 0);
            for (const V& c : p.out) ok = ok && fin(c.x) && fin(c.y), p.boxLo.x = std::min(p.boxLo.x, c.x), p.boxLo.y = std::min(p.boxLo.y, c.y), p.boxHi.x = std::max(p.boxHi.x, c.x), p.boxHi.y = std::max(p.boxHi.y, c.y);
            if (ok) got.push_back(std::move(p));
        }
        all = std::move(got);
        return "";
    }
    static bool over(const Pool& p, float x, float y) {
        if (x < p.boxLo.x || y < p.boxLo.y || x > p.boxHi.x || y > p.boxHi.y) return false;
        for (size_t i = 0; i < p.out.size(); ++i) {
            const V &a = p.out[i], &b = p.out[(i + 1) % p.out.size()];
            if ((b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x) < -.01f * len(b - a)) return false;
        }
        return true;
    }
    // The water p is in: its surface over p. Waters on top of each other count as one
    const Pool* in(V p) const {
        const Pool* at = nullptr;
        for (int k = 0; k < 8; ++k) {
            const Pool* next = nullptr;
            for (const Pool& w : all) {
                const float top = w.z + w.up;
                if (p.z < w.lo + w.up - .05f || p.z > top || (at && top <= at->z + at->up + .001f) || !over(w, p.x, p.y)) continue;
                if (!next || top > next->z + next->up) next = &w;
            }
            if (!next) break;
            at = next, p.z = at->z + at->up;
        }
        return at;
    }
    // The first water under p (or the one it is in), at most that far down: where a boat is put
    const Pool* under(V p, float most) const {
        if (const Pool* w = in(p)) return w;
        const Pool* best = nullptr;
        for (const Pool& w : all) if (w.z + w.up <= p.z && w.z + w.up > p.z - most && over(w, p.x, p.y) && (!best || w.z + w.up > best->z + best->up)) best = &w;
        return best;
    }
    // Looking from a to b: the first surface met from above
    const Pool* seen(V a, V b, V* at) const {
        const Pool* best = nullptr;
        float least = 2;
        for (const Pool& w : all) {
            const float top = w.z + w.up, t = a.z > top && b.z < top ? (a.z - top) / (a.z - b.z) : 2;
            const V p = a + (b - a) * t;
            if (t < least && over(w, p.x, p.y)) least = t, best = &w, *at = v3(p.x, p.y, top);
        }
        return best;
    }
};

// What only the real game can show, live from Rykers\boats.txt (boats.h)
struct BoatSet {
    float on = 1, draught = .35f, height = 0, bounce = .55f, rock = .03f, power = 7, top = 0, turn = 1.1f, grip = 1.4f, drag = .12f, lean = .12f, sink = .75f, keys = 1, spin = 0;
};
struct Drive { float gas = 0, steer = 0; bool has = false; };                     // -1..1; steer: left is positive
struct Hulk { V at; V ax[3]; V v, w; float bottom = .5f; Hull h; };              // at: its own middle; ax: right, forward, up; bottom: from there down to its keel; w: how it turns (world's axes, rad/s)
struct Floats { int wet = 0; float share = 0, surface = 0, rate = 0; bool slime = false, sea = false; };  // share: of its underside, 0..1
constexpr float kFall = 9.81f;

inline float wave(const BoatSet& s, V p, float t) {  // the drawn water is flat: a little life under the hull only
    return s.rock * (.6f * sinf(.35f * p.x + 1.1f * t) + .4f * sinf(.27f * p.y - .8f * t + 1.7f));
}
// One frame of a boat: its speed and turning, with what the water does to them. The game's own pull stays on, so this only adds the lift
inline Floats floatOn(const Water& w, const BoatSet& s, const Drive& d, float maxSpeed, float dt, float t, Hulk* b) {
    Floats f;
    dt = std::max(0.f, std::min(dt, .1f));
    const float deep = std::max(.1f, s.draught), g = kFall, hw = std::max(.2f, b->h.halfW * .8f), hl = std::max(.4f, b->h.halfL * .8f);
    const V keel = b->at - b->ax[2] * (b->bottom + s.height);
    float lift = 0, pitch = 0, roll = 0;
    int seen = 0;
    for (int i = 0; i < 9; ++i) {
        const float x = float(i % 3 - 1) * hw, y = float(i / 3 - 1) * hl;
        const V q = keel + b->ax[0] * x + b->ax[1] * y;
        const Pool* p = w.in(q);
        if (!p) continue;
        ++seen;
        if (p->sea) { f.sea = true; continue; }
        const float top = p->z + p->up;
        f.surface += top, f.rate += p->rate, f.slime = f.slime || p->slime;
        const float up = std::max(0.f, std::min(2.6f, (top + wave(s, q, t) - q.z) / deep)) / 9;
        ++f.wet, lift += up, pitch += up * y, roll -= up * x;                     // about right: the nose up; about forward: the right side down
    }
    if (f.sea || !f.wet) return f.wet = 0, f;                                      // GTA's sea: GTA's own boats
    f.surface /= f.wet, f.rate /= f.wet, f.share = f.wet / 9.f;
    // Lift where it is under, softened by how fast it goes up or down: never more than it takes to stop it there, at any frame rate
    const float own = sqrtf(g / deep), soft = 1 - expf(-(2 * s.bounce * own + .6f * fabsf(b->v.z - f.rate)) * f.share * dt);  // a hard fall is broken harder
    V v = b->v;
    v.z += g * lift * dt;
    v.z -= (v.z - f.rate - g * f.share * dt / 2) * soft;                             // half a frame of the pull still to come: else it lies lower the slower the game runs
    const float kp = (hl * hl + .3f) / 1.9f, kr = (hw * hw + .15f) / 1.3f;
    V turn = b->w;
    float wr = dot(turn, b->ax[0]), wf = dot(turn, b->ax[1]), wu = dot(turn, b->ax[2]);
    wr += g * pitch / kp * dt, wf += g * roll / kr * dt;
    // It lies on its side or its back: it comes round again
    if (b->ax[2].z < .5f) wf += (b->ax[0].z > 0 ? 1.f : -1.f) * 5 * dt * f.share;
    const float calm = 1 - expf(-2 * std::max(.5f, s.bounce) * own * f.share * dt);
    wr -= wr * calm, wf -= wf * calm;
    // Along and across: it glides ahead, and hardly goes sideways
    const V ahead = unit(v3(b->ax[1].x, b->ax[1].y, 0), v3(0, 1, 0)), side = v3(ahead.y, -ahead.x, 0);
    float go = v.x * ahead.x + v.y * ahead.y, slip = v.x * side.x + v.y * side.y;
    slip *= expf(-s.grip * f.share * dt);
    const float most = s.top > 0 ? s.top : maxSpeed > 3 ? maxSpeed : 18;
    if (d.has && fabsf(d.gas) > .02f) {
        const float to = d.gas > 0 ? most * d.gas : most * .3f * d.gas;
        if ((to > 0) == (to > go)) go += (to - go) * (1 - expf(-s.power * f.share / most * 2 * dt));
    } else go *= expf(-s.drag * (1 + fabsf(go) * .06f) * f.share * dt);
    v.x = ahead.x * go + side.x * slip, v.y = ahead.y * go + side.y * slip;
    // The rudder: nothing at a stand, all of it from a quarter of its speed on, less when it runs fast
    const float bite = std::min(1.f, fabsf(go) / (most * .25f) + (d.has ? fabsf(d.gas) * .35f : 0)), at = d.has ? d.steer * s.turn * bite * (go < -.5f ? -1.f : 1.f) * (1 - .35f * std::min(1.f, fabsf(go) / most)) : 0;
    wu += (at - wu) * (1 - expf(-3 * f.share * dt));
    if (d.has) wf -= d.steer * bite * s.lean * g * dt * f.share, wr += (d.gas > 0 ? d.gas : 0) * s.lean * .5f * g * dt * f.share * (1 - std::min(1.f, fabsf(go) / most));
    const auto lim = [](float a, float m) { return std::max(-m, std::min(m, a)); };
    b->w = b->ax[0] * lim(wr, 3) + b->ax[1] * lim(wf, 3) + b->ax[2] * lim(wu, 3);
    b->v = v;
    return f;
}
// Anything else on wheels: the water slows it and carries part of its weight, so it goes down to the bed and can crawl out
inline Floats sinkIn(const Water& w, const BoatSet& s, float dt, Hulk* b) {
    Floats f;
    const V q = b->at - b->ax[2] * (b->bottom * .5f);
    const Pool* p = w.in(q);
    if (!p || p->sea) return f.sea = p != nullptr, f;
    dt = std::max(0.f, std::min(dt, .1f));
    f.wet = 1, f.surface = p->z + p->up, f.rate = p->rate, f.slime = p->slime;
    f.share = std::max(0.f, std::min(1.f, (f.surface - q.z) / std::max(.5f, b->h.tall * .7f)));
    b->v.z += kFall * std::max(0.f, std::min(.95f, s.sink)) * f.share * dt * (b->v.z < 0 ? 1.f : 0.f);
    b->v = b->v - v3(b->v.x, b->v.y, std::min(b->v.z, 0.f)) * (1 - expf(-.9f * f.share * dt));
    b->w = b->w * expf(-1.5f * f.share * dt);
    return f;
}
// Where a boat lies still on that water: the height of its own middle
inline float restsAt(const Pool& p, const BoatSet& s, float bottom) { return p.z + p.up - s.draught + bottom + s.height; }
// A boat put near p: on the water there, nothing of the map in its hull. heading kept. there: only when p itself is over water (made on dry land, it stays there)
inline bool afloat(const Floor* f, const Water& w, V p, float heading, const Hull& h, float down, V* on, const Pool** pool, bool there = false) {
    V ax[3];
    frameOn(v3(0, 0, 1), heading, ax);
    for (float r = 0; r < 14; r += r < 2 ? .5f : 1.f)
        for (int k = 0; k < (r > 0 ? 16 : 1); ++k) {
            const float a = heading + 3.14159265f + (k & 1 ? 1.f : -1.f) * ((k + 1) / 2) * .3926991f;  // straight back first
            const V q = p + aheadOf(a) * r;
            const Pool* x = w.under(q + v3(0, 0, .5f), down);
            const V top = v3(q.x, q.y, x ? x->z + x->up : 0);
            if (!x || x->sea || (f && q.z + .5f > top.z + .1f && ray(*f, q + v3(0, 0, .5f), top + v3(0, 0, .05f), FRONT).any)) {  // ground between: the water runs under it
                if (there && r == 0) return false;
                continue;
            }
            bool ok = true;
            for (int c = 0; c < 4 && ok; ++c) ok = w.under(top + ax[0] * ((c & 1 ? .7f : -.7f) * h.halfW) + ax[1] * ((c & 2 ? .7f : -.7f) * h.halfL) + v3(0, 0, .1f), .3f) != nullptr;
            if (!ok) continue;
            if (f && (boxTouches(*f, top + v3(0, 0, h.tall * .5f), ax, v3(h.halfW, h.halfL, h.tall * .5f - .05f)) || inWall(*f, top + v3(0, 0, .4f)) || (r > 0 && ray(*f, p + v3(0, 0, .8f), top + v3(0, 0, .8f), FRONT).any))) continue;
            return *on = top, *pool = x, true;
        }
    return false;
}
}  // namespace mcore
