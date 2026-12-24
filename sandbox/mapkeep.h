// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// mapkeep.h: keepcore.h in the game. Included by walk.h, inside its namespace mfloor, after Track. The guns ask goalOn() how far a thing may be taken; after the
// slabs' own work keepOn() looks at every loose thing once a frame. The log tells the truth about it: a line for a rescue and one 2 s after you let go of something
struct MapRay {  // the map and the solid parts near it
    const mcore::Part* near_[96];  // a heap of the map's own things is a part each
    int n = 0;
    MapRay(const mcore::V& p, float r) {
        if (g_parts) for (const auto& q : g_parts->all)
            if (q->solid && n < 96 && p.x > q->lo.x - r && p.x < q->hi.x + r && p.y > q->lo.y - r && p.y < q->hi.y + r && p.z > q->lo.z - r && p.z < q->hi.z + r) near_[n++] = q.get();
    }
    mcore::Hit operator()(const mcore::V& a, const mcore::V& b, int mode) const {
        mcore::Hit h = mcore::ray(*g_floor, a, b, mode);
        for (int i = 0; i < n; ++i) {
            const mcore::Hit q = mcore::ray(*near_[i], a, b, mode);
            if (q.any && (!h.any || q.t < h.t)) h = q;
        }
        return h;
    }
};
mcore::Shape shapeOf(const Entity& e, const Vector3& lo, const Vector3& hi, bool person, bool rag) {
    mcore::Shape s;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    if (person) return s.person = true, s.limp = rag, s.mid = toMap(at), s.half = mcore::v3(.3f, .3f, rag ? .1f : hipOf(e)), s.ax[0] = mcore::v3(1, 0, 0), s.ax[1] = mcore::v3(0, 1, 0), s.ax[2] = mcore::v3(0, 0, 1), s;
    const Axes a = axesOf(e);
    s.mid = toMap(at + a.out((lo + hi) * .5f)), s.half = mcore::v3((hi.x - lo.x) / 2, (hi.y - lo.y) / 2, (hi.z - lo.z) / 2), s.car = isCar(e), s.driven = s.car && exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, -1));
    s.ax[0] = mcore::v3(a.r.x, a.r.y, a.r.z), s.ax[1] = mcore::v3(a.f.x, a.f.y, a.f.z), s.ax[2] = mcore::v3(a.u.x, a.u.y, a.u.z);
    return s;
}
Vector3 goalOn(const Entity& e, const Vector3& off) {  // a gun wants to take it that way: so far it goes, along the floor and the walls it meets
    if (!here() || !finite(off)) return off;
    Vector3 lo = vec(-.3f, -.3f, 0), hi = vec(.3f, .3f, .6f);
    const bool person = isPed(e);
    if (!person) places::sizes(keyOf(e), &lo, &hi);
    mcore::Shape s = shapeOf(e, lo, hi, person, person && PED::IS_PED_RAGDOLL(e));
    mcore::Keep k;
    k.has = true, k.mid = s.mid;
    for (int i = 0; i < 8; ++i) k.c[i] = mcore::cornerOf(s, i);
    const MapRay ray(s.mid, size(off) + size(hi - lo) + 1);
    s.mid = s.mid + mcore::v3(off.x, off.y, off.z);
    const mcore::Kept o = mcore::keepOver(ray, k, s, mcore::V(), 0, true, true);
    return off + vec(o.by.x, o.by.y, o.by.z);
}
bool lentOut(const Entity& e) {  // a friend's gun or hands have it now, and their game says where it goes
    return together() && std::any_of(std::begin(g_own), std::end(g_own), [&](const Own& o) { return o.in && o.holder >= 0 && o.e == e; });
}
struct Dropped { Entity e; ULONGLONG at = 0; } g_dropped;  // the last thing let go of
int g_keptUnsaid = 0;
unsigned g_keepFrame = 1;
bool mayKeepSay(ULONGLONG t) {  // at most four lines a minute of each kind
    static ULONGLONG said[4] = {};
    for (ULONGLONG& s : said) if (!s || t - s >= 60000) return s = t, true;
    return false;
}
const char* kindSaid(const Entity& e) { return isPed(e) ? "somebody" : isCar(e) ? "a vehicle" : "a thing"; }
// true: it has lain still on the map by our hand for half a second. bottom, v: brought up to date
bool keepOn(const Entity& e, Track& k, mcore::V* bottom, mcore::V* v, float dt, bool person, bool rag, bool grabbed, bool carried, int body) {
    const ULONGLONG t = GetTickCount64();
    if (k.held && !grabbed) k.letGo = t, k.saves = 0, g_dropped = {e, t};
    const bool yours = e == g_held.e || e == g_half.e;
    k.held = grabbed && yours;
    mcore::Shape s = shapeOf(e, k.lo, k.hi, person, rag);
    if (s.driven && !yours) grabbed = false;  // a friend drives it: on its springs, not in a hand
    mcore::Keep& q = k.keep;
    if (q.at && g_keepFrame - q.at > 8) {  // you drove it, or it was out of sight: where it was then says nothing about now
        q = mcore::Keep{}, k.r.has = false;
        if (mcore::len(*v) > 100) *v = mcore::V();
    }
    mcore::V ride;
    if (q.has && q.part && g_parts) if (const mcore::Part* p = g_parts->find(q.part); p && p->solid) ride = mcore::keepRide(q, p->now, carried || grabbed), s.mid = s.mid + ride;
    const float far_ = q.has ? std::min(mcore::len(s.mid - q.mid), 40.f) : 0;
    const MapRay ray(s.mid, far_ + mcore::len(s.half) + 3);
    const bool was = q.on;
    if (person && !rag) {  // put lower by a pose isn't falling: only what the game itself says
        const Vector3 own = speedOf(e);
        v->z = finite(own) ? own.z : 0;
    }
    const mcore::Kept o = mcore::keepOver(ray, q, s, *v, dt, grabbed);
    q.at = g_keepFrame;
    if (q.part) if (const mcore::Part* p = g_parts ? g_parts->find(q.part) : nullptr) q.local = mcore::unplace(p->now, q.mid);
    const mcore::V by = o.by + ride;
    if (mcore::len(by) > .0005f) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, ENTITY::GET_ENTITY_COORDS(e, FALSE) + vec(by.x, by.y, by.z), FALSE, FALSE, FALSE, 0);
        *bottom = *bottom + by;
    }
    if (o.put && !grabbed) {
        const Vector3 to = vec(o.v.x, o.v.y, o.v.z);
        Vector3 w = vec(0, 0, 0);
        if (o.floor && !person) {  // no slab turns it: it lies down flat by our hand
            const mcore::V turn = mcore::layTurn(s, o.n);
            const float a = mcore::len(turn);
            if (a > .01f) w = vec(turn.x, turn.y, turn.z) * (std::min(5.f, 7 * a) / a);
        }
        if (!fall::push(e, to, w)) {
            ENTITY::SET_ENTITY_VELOCITY(e, to);
            if (o.floor && !person) spin(e, axesOf(e), w);
        }
        *v = o.v;
    }
    if (q.on && mcore::len(mcore::layTurn(s, o.floor ? o.n : mcore::v3(0, 0, 1))) > .06f && o.floor) q.calm = 0;
    if (o.put && !grabbed && !was && (o.deep > .1f || o.wall)) {
        ++k.saves;
        if (t - k.savedAt > 1500) {
            if (!mayKeepSay(t)) ++g_keptUnsaid;
            else {
                char when[48] = "";
                if (k.letGo) snprintf(when, sizeof when, ", %.1f s after you let go", double(t - k.letGo) / 1000);
                logf("map keep: %s (%016llX) went %.2f m into the map's %s%s%s: put back (%d not told before)", kindSaid(e), static_cast<unsigned long long>(keyOf(e)), o.deep > 0 ? o.deep : mcore::len(o.by), o.floor ? "floor" : "wall", when, body > 0 ? "" : ", no slabs for it", g_keptUnsaid);
                g_keptUnsaid = 0;
            }
        }
        k.savedAt = t;
    }
    return q.on && q.calm >= .5f && !q.part && !person && !grabbed;
}
void keepSays(ULONGLONG t) {  // after them all. 2 s after you let go of something: where is it?
    ++g_keepFrame;
    if (!g_dropped.at || t - g_dropped.at < 2000) return;
    const Dropped d = g_dropped;
    g_dropped = Dropped{};
    static ULONGLONG said[3] = {};
    const auto it = g_things.find(uint64_t(d.e.a));
    if (it == g_things.end() || !exists(d.e) || it->second.held) return;
    for (ULONGLONG& s : said) if (!s || t - s >= 60000) {
        s = t;
        const Track& k = it->second;
        const mcore::V mid = toMap(ENTITY::GET_ENTITY_COORDS(d.e, FALSE) + k.off) + mcore::v3(0, 0, k.half);
        const mcore::Hit h = MapRay(mid, 45)(mid, mid - mcore::v3(0, 0, 40), mcore::FRONT);
        char over[40] = "no floor under it";
        if (h.any) snprintf(over, sizeof over, "%.2f m over the map", mid.z - k.half - h.at.z);
        logf("map keep: 2 s after you let go of %s: %s, %s, put back %d times", kindSaid(d.e), over, k.r.resting ? "at rest" : "moving", k.saves);
        return;
    }
}
