// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What hangs on the vehicle you drive, on its way to another map: a trailer on its hook, things tied to it (ropes, bars, soft welds). The game carries only what
// is stuck to it (welds). They are held where they are when the trip begins, set down behind it as they were, and what has no room there stays behind,
// its ties cut: a rope to the last map would pull the vehicle off the next one. Included by walk.h, in mfloor.
#pragma once

struct Pulled { Entity e; Vector3 off; Axes way; mcore::Hull h; Vector3 mid; float bottom = .5f; bool hook = false, was = false; };  // off, way: as seen from the vehicle; was: it was held already
struct Tow { Entity car; std::vector<Pulled> all; } g_tow;
std::vector<Entity> g_towed;  // set down by us and on no list of yours: the floor holds them too
constexpr size_t kMostPulled = 24;

// The game moves what carries, not what is stuck on: a vehicle welded onto something becomes the one that carries. false: stuck to it by something else
bool carries(const Entity& car) {
    if (!ENTITY::IS_ENTITY_ATTACHED(car)) return true;
    std::vector<Link*> up;
    for (Entity e = car; up.size() < 60 && ENTITY::IS_ENTITY_ATTACHED(e); e = up.back()->b) {
        const auto l = std::find_if(g_links.begin(), g_links.end(), [&](const Link& x) { return x.kind == L_WELD && x.a == e && x.b.valid(); });
        if (l == g_links.end() || !exists(l->b)) return false;
        up.push_back(&*l);
    }
    for (size_t i = up.size(); i-- > 0;) {  // from the far end: each carrier is free before it is stuck on
        Link& l = *up[i];
        const Entity a = l.a, b = l.b;
        const Link n = weld(b, a);
        ENTITY::DETACH_ENTITY(a, TRUE, TRUE);
        l.a = b, l.b = a, l.la = n.la, l.way = n.way, l.more = {}, l.tries = 0, l.look = GetTickCount64() + 150;
        stick(l);
    }
    wake(car);
    logf("map floor: the vehicle was welded onto something: now it carries that (%zu)", up.size());
    return true;
}
// Cuts every tie between these (and what is stuck on them) and anything else
int cutOff(const std::vector<Entity>& in) {
    std::vector<uint32_t> ids;
    for (const Link& l : g_links) {
        if (l.kind == L_WELD || l.kind == L_UPRIGHT || (l.kind == L_NOHIT && l.b.valid())) continue;
        const bool a = has(in, rootOf(l.a)), b = l.b.valid() && has(in, rootOf(l.b));
        if (a != b || (a && l.kind == L_PULLEY)) ids.push_back(l.id);  // no b: a point of the world; a pulley hangs on two of them
    }
    int n = 0;
    for (const uint32_t id : ids) n += unlink(id);
    if (n) logf("map floor: %d ties to what stays behind are cut", n);
    return n;
}
void pack(const Entity& car) {  // held, all of it; nothing is cut yet: the trip may not come
    g_tow = Tow{car, {}};
    const Axes ax = axesOf(car);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    const auto add = [&](const Entity& e, bool hook) {
        if (g_tow.all.size() >= kMostPulled || !exists(e) || e == car || isPed(e) || piece(e) || has(g_frozen, e) || looseStandIn(e)) return;  // a loose thing of this map is this map's
        if (std::any_of(g_tow.all.begin(), g_tow.all.end(), [&](const Pulled& p) { return p.e == e; })) return;
        const Vector3 d = ENTITY::GET_ENTITY_COORDS(e, FALSE) - at;
        if (size(d) > 25) return;
        Pulled p;
        p.e = e, p.off = ax.in(d), p.way = inside(axesOf(e), ax), p.hook = hook, p.was = restsOnMap(e);
        Vector3 lo, hi;
        if (places::sizes(keyOf(e), &lo, &hi)) p.h = {within((hi.x - lo.x) / 2, .1f, 4.f), within((hi.y - lo.y) / 2, .1f, 12.f), within(hi.z - lo.z, .1f, 6.f)}, p.bottom = -lo.z, p.mid = vec((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, 0);
        g_tow.all.push_back(p);
    };
    alignas(16) uint64_t out[4] = {};
    if (VEHICLE::GET_VEHICLE_TRAILER_VEHICLE(car, reinterpret_cast<Any>(out))) {
        Entity tr;
        memcpy(&tr, out, sizeof tr);
        if (tr.valid()) add(tr, true);
    }
    for (const Entity& e : tiedTo(car)) if (exists(e)) if (const Entity r = rootOf(e); !(r == car)) add(r, false);
    for (const Pulled& p : g_tow.all) ENTITY::FREEZE_ENTITY_POSITION(p.e, TRUE);
    if (!g_tow.all.empty()) logf("map floor: %zu things hang on the vehicle and come along", g_tow.all.size());
}
void cutRest() {  // the trip is on
    std::vector<Entity> in{g_tow.car};
    for (const Pulled& p : g_tow.all) in.push_back(p.e);
    if (cutOff(in)) notify("What was tied to something on the last map stays there");
}
void unpack(bool natives, const Vector3& v = Vector3()) {  // no trip after all
    if (natives) for (const Pulled& p : g_tow.all) if (exists(p.e) && !p.was) ENTITY::FREEZE_ENTITY_POSITION(p.e, FALSE), ENTITY::SET_ENTITY_VELOCITY(p.e, v);
    g_tow = Tow{};
}
Vector3 towAt(const Pulled& p, const Vector3& car, const Axes& way) { return car + way.out(p.off); }
int towBodies(const Vector3& car, const Axes& way, const mcore::V& go, mcore::Body* out, int most) {  // for the slabs they need there
    int n = 0;
    for (const Pulled& p : g_tow.all) {
        if (n >= most) break;
        const Axes ax = outside(p.way, way);
        mcore::Body& b = out[n++];
        b = mcore::Body{};
        b.thing = true, b.v = go, b.at = toMap(towAt(p, car, way) + ax.r * p.mid.x + ax.f * p.mid.y - ax.u * p.bottom);
        b.halfW = b.halfL = std::min(8.f, std::max(p.h.halfW, p.h.halfL)), b.tall = p.h.tall;
    }
    return n;
}
void unload(const Vector3& car, const Axes& way, const Vector3& v) {  // the vehicle is let go there: they are too
    const Tow tow = std::move(g_tow);
    g_tow = Tow{};
    int left = 0;
    for (const Pulled& p : tow.all) {
        if (!exists(p.e)) continue;
        const Axes ax = outside(p.way, way);
        const Vector3 at = towAt(p, car, way), low = at + ax.r * p.mid.x + ax.f * p.mid.y - ax.u * p.bottom;
        const mcore::V a[3] = {mcore::v3(ax.r.x, ax.r.y, ax.r.z), mcore::v3(ax.f.x, ax.f.y, ax.f.z), mcore::v3(ax.u.x, ax.u.y, ax.u.z)}, up = a[2] * (p.h.tall * .55f);
        const mcore::V mid = toMap(low) + up;
        if (mcore::boxTouches(*g_floor, mid, a, mcore::v3(p.h.halfW * .85f, p.h.halfL * .85f, p.h.tall * .3f)) || mcore::inWall(*g_floor, mid)) {
            cutOff({p.e}), ++left;  // it stays where it was held
            continue;
        }
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p.e, at, FALSE, FALSE, FALSE, 0);
        ENTITY::SET_ENTITY_ROTATION(p.e, places::anglesOf(ax), 2, TRUE);
        g_resting.erase(uint64_t(p.e.a));
        wake(p.e);
        ENTITY::SET_ENTITY_VELOCITY(p.e, v);
        if (p.hook) VEHICLE::ATTACH_VEHICLE_TO_TRAILER(tow.car, p.e, 5.f);
        if (std::none_of(g_made.begin(), g_made.end(), [&](const Thing& m) { return m.e == p.e; }) && !has(g_towed, p.e)) g_towed.push_back(p.e);
    }
    if (left) notify(left > 1 ? "There was no room here for some of what you were pulling: it stayed behind" : "There was no room here for what you were pulling: it stayed behind");
    g_towed.erase(std::remove_if(g_towed.begin(), g_towed.end(), [](const Entity& e) { return !exists(e); }), g_towed.end());
    if (!tow.all.empty()) logf("map floor: %zu things came along, %d stayed behind", tow.all.size() - size_t(left), left);
}
mcore::Hull wideHull(const Entity& car) {  // with what is welded onto it
    mcore::Hull h = hullOf(car);
    const Axes ax = axesOf(car);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    const float lift = liftOf(car);
    for (const Link& l : g_links) {
        if (l.kind != L_WELD || !exists(l.a) || !(rootOf(l.a) == car)) continue;
        Vector3 lo, hi;
        if (!places::sizes(keyOf(l.a), &lo, &hi)) continue;
        const Axes w = inside(axesOf(l.a), ax);
        const Vector3 half = (hi - lo) * .5f, mid = ax.in(ENTITY::GET_ENTITY_COORDS(l.a, FALSE) - at) + w.out((lo + hi) * .5f);
        const auto reach = [&](float r, float f, float u) { return std::fabs(r) * half.x + std::fabs(f) * half.y + std::fabs(u) * half.z; };
        h.halfW = within(std::fabs(mid.x) + reach(w.r.x, w.f.x, w.u.x), h.halfW, 5.f), h.halfL = within(std::fabs(mid.y) + reach(w.r.y, w.f.y, w.u.y), h.halfL, 12.f);
        h.tall = within(mid.z + lift + reach(w.r.z, w.f.z, w.u.z), h.tall, 8.f);
    }
    return h;
}
