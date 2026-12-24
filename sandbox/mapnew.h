// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// mapnew.h: above.h in the game. Included by walk.h inside its namespace mfloor, after rest(). What the menu and the dupes make on a mounted map is made over
// everything that lies there, held still until the hidden slabs are really under it, then let go to come down softly.
//   making: mapOver() finds the place before anything is made; it is made there and mapHold() holds it. Held: thingBodies() asks for slabs where it will come
//   down (Body::lands), never into it. Let go: once a ray has met a slab under its middle, its corners and its wheels, twice.
//   For kSafeFor after that a vehicle takes no harm (guardMe: its own reason, menu.h keptSafe), nor do you while you are near it; what it lost all the same is
//   given back. Still in the map: it is lifted out and comes down again, at most three times. One that lies calm is put to rest as ever.
// Only on a mounted map with its floor. Nothing here is saved or sent.
constexpr ULONGLONG kSafeFor = 3000;
constexpr float kSafeNear = 10.f;
struct Newly {
    Entity e; Kind kind = PROP; uint32_t group = 0;
    mcore::Above to;
    Vector3 at, turn; Axes ax; float halfW = .5f, halfL = .5f, tall = 1, foot = 0;  // at, ax: how it is held; foot: its own middle over its underside
    bool held = true, down = false, hands = false, asks = true;      // down: it has come to the ground; hands: somebody else has it now (a gun, a driver, frozen); asks: slabs are laid for it
    int ready = 0, tries = 0, inside = 0;
    float engine = 0, tank = 0;
    ULONGLONG made = 0, asked = 0, letGo = 0, next = 0, calm = 0;
};
std::vector<Newly> g_newly;
Entity g_safeYou;  // your body, while a new vehicle comes down near you
ULONGLONG g_newLast = 0;  // when newGuards() ran last
Newly* newlyOf(const Entity& e) {
    for (Newly& w : g_newly) if (w.e == e) return &w;
    return nullptr;
}
bool isHeld(const Entity& e) { const Newly* const w = newlyOf(e); return w && w->held; }
bool newSafe(const Entity& body) {  // menu.h keptSafe
    return (g_safeYou.valid() && body == g_safeYou) || std::any_of(g_newly.begin(), g_newly.end(), [&](const Newly& w) { return w.kind == CAR && w.e == body; });
}
void sceneAt(const mcore::V& p, float r, const Entity& not_, mcore::Scene* s) {  // the map and what else is there, r metres round p
    s->f = g_floor.get(), s->parts.clear(), s->solids.clear();
    if (g_parts) for (const auto& q : g_parts->all)
        if (q->solid && p.x > q->lo.x - r && p.x < q->hi.x + r && p.y > q->lo.y - r && p.y < q->hi.y + r && p.z > q->lo.z - r && p.z < q->hi.z + r) s->parts.push_back(q.get());
    const Entity you = me();
    s->has = exists(you);
    if (s->has) s->you = toMap(ENTITY::GET_ENTITY_COORDS(you, FALSE));
    std::vector<Entity> had = {you, not_};
    const auto add = [&](const Entity& e, bool alive, bool person) {
        if (!e.valid() || has(had, e) || piece(e) || !exists(e)) return;
        had.push_back(e);
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        const mcore::V m = toMap(at);
        Vector3 lo = vec(-.35f, -.35f, -1), hi = vec(.35f, .35f, .9f);
        if (!finite(at) || mcore::len(m - p) > r + 30 || (!person && !places::sizes(keyOf(e), &lo, &hi))) return;
        const Axes a = person ? kUpright : axesOf(e);
        const Vector3 mid = at + a.out((lo + hi) * .5f), half = (hi - lo) * .5f;
        mcore::Solid o;
        o.mid = toMap(mid), o.half = mcore::v3(half.x, half.y, half.z), o.alive = alive;
        o.ax[0] = mcore::v3(a.r.x, a.r.y, a.r.z), o.ax[1] = mcore::v3(a.f.x, a.f.y, a.f.z), o.ax[2] = mcore::v3(a.u.x, a.u.y, a.u.z);
        s->solids.push_back(o);
    };
    for (const Thing& m : g_made) if ((m.kind == PROP || m.kind == CAR || m.kind == PERSON) && m.there()) add(m.e, m.kind != PROP, m.kind == PERSON);
    for (const Newly& w : g_newly) add(w.e, w.kind != PROP, w.kind == PERSON);  // made a moment ago: on no list yet
    for (const Entity& e : g_loose) add(e, false, false);
    for (const Entity& e : g_towed) add(e, isCar(e), false);
    for (const Entity& e : g_guests) add(e, true, true);
    std::vector<Entity> friends;
    friendsHere(&friends);
    for (const Entity& e : friends) add(e, true, isPed(e));
    if (!s->has) return;
    const Ped who = me();
    if (PED::IS_PED_IN_ANY_VEHICLE(who, FALSE, FALSE, FALSE)) add(PED::GET_VEHICLE_PED_IS_USING(who, FALSE), true, false);  // one you didn't make: the game's list may leave out your own
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(who, buf, -1); }, [&](const Entity& e) { add(e, true, true); });
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(who, buf); }, [&](const Entity& e) { add(e, true, false); });
}
struct Breath {  // the search on the worker fiber: about 8 ms in a frame (a jet or a big build looks through half a city block), and half a second in all
    using Clock = std::chrono::steady_clock;
    uint32_t gen = g_gen;
    const Clock::time_point began = Clock::now();
    mutable Clock::time_point from = began;
    mutable float spent = 0;  // ms; a pause of the game counts as one slow frame
    bool same() const { return gen == g_gen && here(); }
    float took() const { return std::chrono::duration<float, std::milli>(Clock::now() - began).count(); }
    float bite() const { return std::chrono::duration<float, std::milli>(Clock::now() - from).count(); }
    bool operator()(bool found) const {
        if (const float b = bite(); b >= 8) {
            WAIT(0);
            spent += std::min(bite(), 100.f), from = Clock::now();
        }
        return same() && spent < (found ? 200 : 450);
    }
};
mcore::NewThing newThing(Kind kind, const Vector3& lo, const Vector3& hi) {
    mcore::NewThing w;
    w.halfW = within((hi.x - lo.x) / 2, .05f, 60.f), w.halfL = within((hi.y - lo.y) / 2, .05f, 60.f), w.tall = within(hi.z - lo.z, .05f, 120.f);
    w.car = kind == CAR, w.level = kind == PERSON, w.drop = w.car ? mcore::kDropCar : mcore::kDropThing, w.near_ = w.car ? 13.f : 6.f;
    return w;
}
void sizesNew(Kind kind, uint64_t key, Vector3* lo, Vector3* hi) {
    const bool known = places::sizes(key, lo, hi);
    if (kind == PERSON) {  // an animal lies lower than a person; a body with odd sizes counts as a person
        if (!known || lo->z > -.05f || lo->z < -1.5f) *lo = vec(-.3f, -.3f, -kHip), *hi = vec(.3f, .3f, .85f);
        const Vector3 h = vec(within((hi->x - lo->x) / 2, .25f, 1.5f), within((hi->y - lo->y) / 2, .25f, 1.5f), 0);
        *lo = vec(-h.x, -h.y, lo->z), *hi = vec(h.x, h.y, std::max(hi->z, lo->z + .3f));
    } else if (!known) *lo = kind == CAR ? vec(-1, -2.4f, -.5f) : vec(-.4f, -.4f, -.4f), *hi = kind == CAR ? vec(1, 2.4f, 1) : vec(.4f, .4f, .4f);
}
void heldAt(Newly* w, const Vector3& lo, const Vector3& hi) {  // how it is held over the place found
    mcore::V a[3];
    mcore::frameOn(w->to.n, w->to.heading, a);
    w->ax = {vec(a[0].x, a[0].y, a[0].z), vec(a[1].x, a[1].y, a[1].z), vec(a[2].x, a[2].y, a[2].z)};
    w->at = toWorld(w->to.on) + vec(0, 0, w->to.drop) - w->ax.out(vec((lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, lo.z));
    w->turn = places::anglesOf(w->ax);
    w->halfW = (hi.x - lo.x) / 2, w->halfL = (hi.y - lo.y) / 2, w->tall = hi.z - lo.z, w->foot = -lo.z;
}
void putHeld(const Newly& w) {
    ENTITY::FREEZE_ENTITY_POSITION(w.e, TRUE);
    ENTITY::SET_ENTITY_HEADING(w.e, w.to.heading);
    if (w.kind != PERSON) ENTITY::SET_ENTITY_ROTATION(w.e, w.turn, 2, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(w.e, w.at, FALSE, FALSE, FALSE, 0);
}
Vector3 underOfNew(const Newly& w, const Vector3& at) { return at - w.ax.u * w.foot; }
void letNewGo(Newly& w, ULONGLONG t) {  // it comes down
    w.held = false, w.letGo = t, w.next = t + 100, w.calm = 0, w.inside = 0;
    Track& k = g_things[uint64_t(w.e.a)];
    k.r = mcore::Rest{}, k.keep = mcore::Keep{}, k.fly = true, k.seen = t;
    k.r.has = k.r.safe = true, k.r.safeAt = w.to.on, k.r.last = toMap(underOfNew(w, w.at)), k.r.mid = k.r.last + mcore::v3(0, 0, w.tall / 2);
    g_resting.erase(uint64_t(w.e.a));
    if (w.group) return;  // the dupe lets it go itself
    putHeld(w);
    if (w.kind == PERSON) return void(ENTITY::FREEZE_ENTITY_POSITION(w.e, FALSE));
    if (w.kind == CAR) VEHICLE::SET_VEHICLE_GRAVITY(w.e, TRUE);
    wake(w.e);
    ENTITY::SET_ENTITY_VELOCITY(w.e, vec(0, 0, -.3f));
    g_new.push_back({w.e, w.kind, false, t + 300, t + 6000});  // menu.h settle(): some stay asleep in the air
}
void restNew(Newly& w, ULONGLONG t) {  // no slabs came: it is set down where it would have come down, and lies there frozen as things on a map do
    if (w.kind == PERSON || w.group) return letNewGo(w, t);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(w.e, w.at - vec(0, 0, w.to.drop - .02f), FALSE, FALSE, FALSE, 0);
    Track& k = g_things[uint64_t(w.e.a)];
    Vector3 lo, hi;
    if (places::sizes(keyOf(w.e), &lo, &hi)) k.lo = lo, k.hi = hi;
    k.met = true, k.seen = t, k.fly = false, k.keep = mcore::Keep{};
    turnedBox(w.e, k);
    const mcore::V bottom = toMap(ENTITY::GET_ENTITY_COORDS(w.e, FALSE) + k.off);
    rest(w.e, k, bottom, false);
    k.r = mcore::Rest{}, k.r.has = k.r.resting = k.r.safe = true, k.r.restAt = k.r.last = bottom, k.r.safeAt = w.to.on, k.r.mid = bottom + mcore::v3(0, 0, k.half);
    w.held = false, w.down = true, w.letGo = t, w.next = t + 100;
}
int slabsUnder(const Newly& w, int* of, int* wheels) {  // of the ground under its middle, corners and wheels: how much a slab of ours holds. wheels: how many of those are bare
    int on = 0;
    *of = *wheels = 0;
    const float hx = std::max(0.f, std::min(w.halfW, 8.f) - .08f), hy = std::max(0.f, std::min(w.halfL, 8.f) - .08f);  // slabs are laid up to 8 m off its middle, no farther (thingBodies)
    const MapRay map(w.to.on, w.halfW + w.halfL + 3);
    for (int i = 0; i < (w.kind == CAR ? 9 : w.kind == PROP ? 5 : 1); ++i) {
        const float far_ = i > 4 ? 1 : 0, x = i ? (i & 1 ? hx : -hx) * (far_ ? .8f : 1) : 0, y = i ? (i & 2 ? hy : -hy) * (far_ ? .64f : 1) : 0;
        const Vector3 q = toWorld(w.to.on) + w.ax.r * x + w.ax.f * y;
        const mcore::V m = toMap(q);
        const mcore::Hit g = map(m + mcore::v3(0, 0, std::min(w.to.drop, .3f)), m - mcore::v3(0, 0, .5f + w.to.lift), mcore::FRONT);
        if (!g.any || g.n.z <= .35f) continue;
        ++*of;
        const Vector3 s = toWorld(g.at);
        const Hit h = fall::ray(vec(s.x, s.y, std::max(q.z + w.to.drop - .03f, s.z + .2f)), s - vec(0, 0, .5f), w.e);
        const bool good = h.any && (piece(h.e) ? std::fabs(h.at.z - s.z) < .15f : h.e.valid() && h.at.z > s.z - .15f);  // or another thing that lies there
        on += good;
        if (i > 4 && !good) ++*wheels;
    }
    return on;
}
bool inMap(const Newly& w) {  // its body, not its wheels: a car's box is lower than the car
    if (w.kind != CAR) return false;
    const Axes a = axesOf(w.e);
    if (a.u.z < .5f) return false;  // on its side: not for this
    const mcore::V ax[3] = {mcore::v3(a.r.x, a.r.y, a.r.z), mcore::v3(a.f.x, a.f.y, a.f.z), mcore::v3(a.u.x, a.u.y, a.u.z)}, on = toMap(ENTITY::GET_ENTITY_COORDS(w.e, FALSE) - a.u * w.foot);
    const float low = .55f, high = std::max(.8f, w.tall);
    return mcore::boxTouches(*g_floor, on + ax[2] * ((low + high) / 2), ax, mcore::v3(w.halfW * .85f, w.halfL * .85f, (high - low) / 2)) || mcore::buried(*g_floor, on + ax[2] * low);
}
bool liftOut(Newly& w, ULONGLONG t) {
    mcore::Scene s;
    Vector3 lo, hi;
    sizesNew(w.kind, keyOf(w.e), &lo, &hi);
    mcore::V p = toMap(ENTITY::GET_ENTITY_COORDS(w.e, FALSE));
    p.z = w.to.on.z;
    sceneAt(p, 25, w.e, &s);
    mcore::Above a;
    bool ok = false;
    for (int pass = 0; pass < 3 && !ok; ++pass) ok = mcore::aboveSpot(s, p, ENTITY::GET_ENTITY_HEADING(w.e), newThing(w.kind, lo, hi), 1.5f, 3, pass, &a);
    if (ok) w.to = a, heldAt(&w, lo, hi);
    ++w.tries;
    ENTITY::SET_ENTITY_VELOCITY(w.e, vec(0, 0, 0));
    w.held = true, w.down = false, w.ready = 0, w.asked = 0, w.made = t, w.letGo = 0;
    putHeld(w);
    logf("map new: a vehicle ended up in the map: lifted out again (%d)", w.tries);
    if (w.tries >= 3) restNew(w, t);
    return ok;
}
void watchHealth(Newly& w) {  // what it lost although nothing may harm it: given back, so no fire starts
    if (w.kind != CAR || ENTITY::IS_ENTITY_DEAD(w.e)) return;
    const float engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(w.e), tank = VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(w.e);
    if (FIRE::IS_ENTITY_ON_FIRE(w.e)) FIRE::STOP_ENTITY_FIRE(w.e, TRUE, TRUE);
    if (std::isfinite(engine) && w.engine > 0 && engine < w.engine * .95f) VEHICLE::SET_VEHICLE_ENGINE_HEALTH(w.e, w.engine);
    if (std::isfinite(tank) && w.tank > 0 && tank < w.tank * .95f) VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(w.e, w.tank);
}
void newGuards(ULONGLONG t) {  // every tick, floor or not: who is safe just now, and nobody longer than that
    // The game stood still (paused, another window in front): none of that time counts. It did once: what was held then was forgotten and hung in the air for good
    const ULONGLONG gap = g_newLast && t > g_newLast + 500 ? t - g_newLast : 0;
    g_newLast = t;
    if (gap) for (Newly& w : g_newly) for (ULONGLONG* const q : {&w.made, &w.asked, &w.letGo, &w.calm}) if (*q) *q = std::min(*q + gap, t);  // one made in the middle of it: no later than now
    const Ped p = me();
    bool near_ = false;
    for (size_t i = 0; i < g_newly.size();) {
        Newly& w = g_newly[i];
        const bool there = exists(w.e);
        if (there && w.held && !w.group && t - w.made > 20000) restNew(w, t);  // nobody looked after it all that time (no floor yet): never forgotten in the air
        if (!there || (w.letGo && t - w.letGo >= kSafeFor) || (!w.letGo && t - w.made > 20000)) {
            const Entity e = w.e;
            g_newly.erase(g_newly.begin() + long(i));
            if (there) guardMe(e);
            continue;
        }
        if (w.kind == CAR && exists(p)) near_ |= size(ENTITY::GET_ENTITY_COORDS(w.e, FALSE) - ENTITY::GET_ENTITY_COORDS(p, FALSE)) < w.halfL + kSafeNear;
        ++i;
    }
    const Entity was = g_safeYou;
    if (!near_) g_safeYou = Entity{};
    else if (!(g_safeYou == Entity(p)) && (has(g_guarded, Entity(p)) || ENTITY::GET_ENTITY_CAN_BE_DAMAGED(p))) g_safeYou = p;  // unharmed already, by something that isn't ours: left alone
    if (was.valid() && !(was == g_safeYou)) guardMe(was);
    if (g_safeYou.valid() && !(was == g_safeYou)) guardMe(g_safeYou);
}
void newTick(ULONGLONG t, const Entity& mover) {  // after the slabs' own work
    for (Newly& w : g_newly) {
        if (!exists(w.e)) continue;
        const bool gun = w.e == g_held.e || w.e == g_half.e, driven = w.e == mover || (w.kind == CAR && exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(w.e, -1)));
        if (w.held) {
            watchHealth(w);
            if (!w.group && (gun || driven || has(g_frozen, w.e) || ENTITY::IS_ENTITY_ATTACHED(w.e))) {
                w.held = false, w.hands = true, w.letGo = t;
                if (driven && !has(g_frozen, w.e)) wake(w.e);
                continue;
            }
            if (!w.asked) {  // its turn hasn't come
                if (!w.group && t - w.made > (w.kind == PERSON ? 15000u : 8000u)) restNew(w, t);
                continue;
            }
            int of = 0, bare = 0;
            const int on = slabsUnder(w, &of, &bare);
            w.ready = on >= of && !bare ? w.ready + 1 : 0;
            const ULONGLONG waits = t - w.asked;
            if (w.group) continue;
            if (w.ready >= 2 || (waits > 1500 && on >= std::max(1, of - 1) && bare < 2) || (w.kind != CAR && waits > 700 && on > of / 2)) letNewGo(w, t);
            else if (waits > 2500) logf("map new: %d of %d places under it have a slab after %llu ms: set down instead", on, of, waits), restNew(w, t);
            continue;
        }
        if (w.group && !w.letGo) continue;
        w.hands |= gun || driven || has(g_frozen, w.e);
        const mcore::V under = toMap(underOfNew(w, ENTITY::GET_ENTITY_COORDS(w.e, FALSE)));
        w.down |= under.z < w.to.on.z + .1f || t - w.letGo > 1500;
        if (t < w.next) continue;
        w.next = t + 100;
        watchHealth(w);
        if (w.hands || w.group || w.kind != CAR || ENTITY::IS_ENTITY_ATTACHED(w.e)) continue;
        w.inside = inMap(w) ? w.inside + 1 : 0;
        if (w.inside >= 2) { liftOut(w, t); continue; }
        // Down and calm: to rest there at once. On a slope an empty car would roll away meanwhile
        const Vector3 v = speedOf(w.e);
        const bool calm = w.down && !w.inside && finite(v) && size(v) < .6f && std::fabs(v.z) < .25f && !g_resting.count(uint64_t(w.e.a));
        if (!calm) { w.calm = 0; continue; }
        if (!w.calm) w.calm = t;
        const auto k = g_things.find(uint64_t(w.e.a));
        if (t - w.calm < 200 || k == g_things.end()) continue;
        turnedBox(w.e, k->second);
        const mcore::V bottom = toMap(ENTITY::GET_ENTITY_COORDS(w.e, FALSE) + k->second.off);
        mcore::V g;
        if (!mcore::groundUnder(*g_floor, bottom, .4f, .6f + w.to.lift, &g)) continue;
        rest(w.e, k->second, bottom, false);
        mcore::Rest& r = k->second.r;
        r.has = r.resting = r.safe = true, r.still = 0, r.restAt = r.last = bottom, r.safeAt = g, r.mid = bottom + mcore::v3(0, 0, k->second.half), k->second.fly = false;
    }
}
void newOver(bool natives) {  // off the map, or the slabs are laid anew: nothing stays hanging in the air, nor unharmed
    const ULONGLONG t = GetTickCount64();
    std::vector<Entity> were;
    if (natives) for (Newly& w : g_newly) {
        if (!exists(w.e)) continue;
        if (w.held && !w.group) restNew(w, t);
        were.push_back(w.e);
    }
    g_newly.clear();
    if (g_safeYou.valid()) were.push_back(g_safeYou);
    g_safeYou = Entity{};
    if (natives) for (const Entity& e : were) guardMe(e);
}
void holdNew(const Entity& e, Kind kind, const mcore::Above& to, uint32_t group = 0) {
    Newly w;
    Vector3 lo, hi;
    sizesNew(kind, keyOf(e), &lo, &hi);
    w.e = e, w.kind = kind, w.group = group, w.to = to, w.made = GetTickCount64();
    heldAt(&w, lo, hi);
    if (group) {  // a part of a dupe: where it is, held by the dupe
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        w.ax = axesOf(e), w.at = at;
        const Vector3 half = (hi - lo) * .5f, mid = at + w.ax.out((lo + hi) * .5f);
        const float down = std::fabs(w.ax.r.z) * half.x + std::fabs(w.ax.f.z) * half.y + std::fabs(w.ax.u.z) * half.z;
        w.halfW = std::fabs(w.ax.r.x) * half.x + std::fabs(w.ax.f.x) * half.y + std::fabs(w.ax.u.x) * half.z, w.halfL = std::fabs(w.ax.r.y) * half.x + std::fabs(w.ax.f.y) * half.y + std::fabs(w.ax.u.y) * half.z;
        w.to.on = toMap(mid) - mcore::v3(0, 0, down + to.drop), w.to.n = mcore::v3(0, 0, 1), w.ax = kUpright, w.foot = at.z - (mid.z - down);
    } else putHeld(w);
    if (kind == CAR) w.engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(e), w.tank = VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(e);
    if (!group) ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    if (g_newly.empty() && !g_safeYou.valid()) g_newLast = w.made;
    g_newly.push_back(w);
    if (kind == CAR) guardMe(e);
}
bool groupWaits(uint32_t group, ULONGLONG t) {  // dupes.h: its lowest parts have no slabs under them yet
    return here() && std::any_of(g_newly.begin(), g_newly.end(), [&](const Newly& w) { return w.group == group && w.held && w.asks && w.ready < 2 && t - w.made < 2500 && exists(w.e); });
}
void groupGoes(uint32_t group, ULONGLONG t) {
    for (Newly& w : g_newly) if (w.group == group && w.held && exists(w.e)) letNewGo(w, t);
}
