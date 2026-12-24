// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Loose Things Move (on unless turned off: the map's page). Included by mapents.h, inside namespace maplife. A map's own loose things (prop_physics and kin)
// tumble: while one moves, a hidden prop of the game's own with real physics has it (its stand-in), and the drawn part follows that every frame. Lying still
// it is the map's again: its part is solid where it lies and the stand-in is gone. Without a stand-in (none fits, no room, the floor's hands are full, you fly)
// mapcore.h looseTick slides and drops it as before.
//
// The stand-in: the prop of physhosts.inc nearest to the thing's own box, in the best of six turns. Hidden by SET_ENTITY_VISIBLE and only while Vodka (or the
// map plugin: the same bridge) draws the parts, so there is never an invisible thing that nothing draws. It is in g_weMade, so the three weapons may take it,
// but on no list of yours: no undo, no limit, no copy, no save, no friends. Weapons find entities only, so what you aim at with one of them gets its
// stand-in, frozen, before you pull (ready). Held, frozen by you or tied to something: the tool's, till it lets go.
namespace loose {
using hl2core::kHosts;
using hl2core::kHostCount;
constexpr int kMostPieces = 5;  // of the moving ones: for pieces of what broke (mapbreak.h). The map's own things come first
constexpr int kMostMoving = 8, kMostAll = 32, kMostNew = 2, kMostReady = 3;  // stand-ins that move by themselves (the floor holds 11 things in all); with the kept ones; made in a tick; only looked at
constexpr float kFar = 40, kWorstFit = 1.2f, kWorstSmall = 2.2f /* a clipboard: thinner than any prop there is */, kPi_ = 3.1415927f;
constexpr int kPerm[6][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}, {1, 0, 2}, {0, 2, 1}, {2, 1, 0}};  // the first three keep their hand; the others have their z turned round
bool g_want = true;
struct Fit { int host = -1, perm = 0; };
struct Live {
    int ent = 0, host = 0;
    uint32_t born = 0;     // a piece of something broken: its place in the list is used again, this says whose the stand-in is
    Entity e;
    uint64_t key = 0;
    mlife::Xf rest, back;  // where it would be with the thing in its place, and that undone
    bool ready = false, kept = false;
    ULONGLONG since = 0, looked = 0, stillAt = 0, sampleAt = 0, keptAt = 0, seenAt = 0, noFloor = 0;
    int bare = 0;  // frames without a slab
    mcore::V v, at;
    Axes ax;
};
std::vector<Live> g_all;
std::vector<int> g_things_;                  // the map's loose things
std::unordered_map<int, Fit> g_fits;
std::vector<uint64_t> g_keys;                // models asked for
std::vector<char> g_usable;
ULONGLONG g_againAt = 0, g_bumpAt = 0, g_readyAt = 0;
int g_made = 0, g_slept = 0, g_gave = 0, g_most = 0;
bool g_toldRoom = false;
const char* g_whyNone = "";  // why what you aim at has no stand-in
const char* g_dropWhy = "";   // for the log
int g_aimed = -1;             // the loose thing you aim at with a weapon

bool standIn(const Entity& e) { return e.valid() && std::any_of(g_all.begin(), g_all.end(), [&](const Live& l) { return l.e == e; }); }
Entity ofPart(int part) {  // the stand-in of the thing drawn as that part
    const mlife::World* w = world();
    if (part && w) for (const Live& l : g_all) if (w->e[size_t(l.ent)].part == part) return l.e;
    return Entity{};
}
std::string word() {  // for the log: which of the map's own things is on the line, and whether a weapon can have it
    const mlife::World* w = world();
    if (!w) return "the map's own things don't run";
    if (g_aimed < 0 || size_t(g_aimed) >= w->e.size()) return "none of the map's loose things on the line";
    const mlife::Ent& x = w->e[size_t(g_aimed)];
    for (const Live& l : g_all) if (l.ent == g_aimed) return "loose thing " + std::to_string(x.id) + " (" + x.str("model") + ") has its stand-in" + (x.body ? ", moving" : "");
    return "loose thing " + std::to_string(x.id) + " (" + x.str("model") + ") has no stand-in: " + g_whyNone;
}
void list() {  // walk.h: these get slabs
    mfloor::g_loose.clear();
    for (const Live& l : g_all) if (!l.ready) mfloor::g_loose.push_back(l.e);
}
void drop(size_t i) {
    const Live l = g_all[i];
    g_all.erase(g_all.begin() + long(i));
    g_weights.erase(l.e.a), mfloor::forget(l.e);
    g_frozen.erase(std::remove(g_frozen.begin(), g_frozen.end(), l.e), g_frozen.end());
    if (g_held.e == l.e) logf("map life: a loose thing went out of your hand: %s", g_dropWhy);
    if (g_held.e == l.e) g_held = Held{}, g_noGrab = true;  // it broke in your hand: the beam doesn't take the next thing by itself
    if (exists(l.e) && keyOf(l.e) == l.key) removeIt(l.e, PROP);
    list();
}
void removed(const Entity& e) {  // the Remover: the thing goes with it, till the map is loaded again
    mlife::World* w = world();
    for (size_t i = 0; i < g_all.size(); ++i)
        if (g_all[i].e == e) { if (w) w->remove(g_all[i].ent); g_all.erase(g_all.begin() + long(i)); mfloor::forget(e), g_weights.erase(e.a), list(); return; }
}
void off(bool loading) {
    if (g_made) logf("map life: loose things: %d stand-ins (%d at once), %d lay still again, %d went back to the simple way", g_made, g_most, g_slept, g_gave);
    if (!loading) {
        while (!g_all.empty()) drop(g_all.size() - 1);
        for (const uint64_t k : g_keys) vh::invoke<void>(0xD742B065B5269106ull, k);  // SET_MODEL_AS_NO_LONGER_NEEDED
    }
    for (const Live& l : g_all) g_weights.erase(l.e.a), mfloor::forget(l.e);
    g_all.clear(), g_things_.clear(), g_fits.clear(), g_keys.clear(), g_usable.clear(), list();
    g_againAt = g_bumpAt = g_readyAt = 0, g_made = g_slept = g_gave = g_most = 0, g_toldRoom = false;
}

// ---- Which prop, and where it is ----
Fit fitOf(const mlife::World& w, int i) {
    const int as = w.e[size_t(i)].c == mlife::C_PIECE ? -1 - w.e[size_t(i)].piece : i;
    const auto it = g_fits.find(as);
    if (it != g_fits.end()) return it->second;
    if (g_usable.empty()) for (int k = 0; k < kHostCount; ++k) g_usable.push_back(offered(PROP, kHosts[k].key));
    const mlife::Ent& x = w.e[size_t(i)];
    const float size_[3] = {x.hi.x - x.lo.x, x.hi.y - x.lo.y, x.hi.z - x.lo.z};
    Fit best;
    double most = std::max(size_[0], std::max(size_[1], size_[2])) < .5f ? kWorstSmall : kWorstFit;
    if (size_[0] > 0) for (int k = 0; k < kHostCount; ++k) {
        if (!g_usable[size_t(k)]) continue;
        for (int q = 0; q < 6; ++q) {
            double s = kPerm[q][2] == 2 ? 0 : .02;
            for (int a = 0; a < 3; ++a) s += std::fabs(std::log(std::max(double(kHosts[k].hi[a] - kHosts[k].lo[a]), .05) / std::max(double(size_[kPerm[q][a]]), .05)));
            if (s < most) most = s, best = {k, q};
        }
    }
    return g_fits[as] = best;
}
mlife::Xf hostAtRest(const mlife::Ent& x, const Fit& f) {  // its axes along the thing's, the middle of its box on the middle of the thing's
    mlife::Xf in, own = x.rot;
    own.t = x.pos;
    memset(in.r, 0, sizeof in.r);
    for (int a = 0; a < 3; ++a) in.r[kPerm[f.perm][a]][a] = a == 2 && f.perm > 2 ? -1.f : 1.f;
    const hl2core::Host& h = kHosts[f.host];
    in.t = (x.lo + x.hi) * .5f - in.turn(mcore::v3(h.lo[0] + h.hi[0], h.lo[1] + h.hi[1], h.lo[2] + h.hi[2]) * .5f);
    return own * in;
}
// The stand-in is a bit bigger or smaller than the thing. What shows is that it floats or sinks, so their undersides are kept level, however both are turned
float under(const mlife::Xf& m, const mcore::V& lo, const mcore::V& hi) {  // the height of a box's lowest corner
    const mcore::V c = m.to((lo + hi) * .5f), h = (hi - lo) * .5f;
    return c.z - std::fabs(m.r[2][0]) * h.x - std::fabs(m.r[2][1]) * h.y - std::fabs(m.r[2][2]) * h.z;
}
float level(const mlife::Ent& x, int host, const mlife::Xf& h, const mlife::Xf& m) {  // stand-in at h, thing at m: how much higher the stand-in's underside is
    mlife::Xf own = x.rot;
    own.t = x.pos;
    const hl2core::Host& k = kHosts[host];
    return under(h, mcore::v3(k.lo[0], k.lo[1], k.lo[2]), mcore::v3(k.hi[0], k.hi[1], k.hi[2])) - under(m * own, x.lo, x.hi);
}
mlife::Xf hostFor(mlife::World& w, const Live& l) {  // where the stand-in belongs for the thing as it is now
    const mlife::Xf m = w.at(l.ent);
    mlife::Xf h = m * l.rest;
    h.t.z -= level(w.e[size_t(l.ent)], l.host, h, m);
    return h;
}
void put(const Entity& e, const mlife::Xf& h) {
    const Axes a{vec(h.r[0][0], h.r[1][0], h.r[2][0]), vec(h.r[0][1], h.r[1][1], h.r[2][1]), vec(h.r[0][2], h.r[1][2], h.r[2][2])};
    ENTITY::SET_ENTITY_ROTATION(e, places::anglesOf(a), 2, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, toWorld(h.t), FALSE, FALSE, FALSE, 0);
}
bool read(const mlife::World& w, const Live& l, mlife::Xf* m, Axes* ax) {  // where the thing is now, by its stand-in
    const Axes a = axesOf(l.e);
    const Vector3 o = outOf(l.e, vec(0, 0, 0)), c[3] = {a.r, a.f, a.u};
    if (!finite(o) || !finite(a.r) || !finite(a.f) || !finite(a.u)) return false;
    mlife::Xf h;
    for (int k = 0; k < 3; ++k) h.r[0][k] = c[k].x, h.r[1][k] = c[k].y, h.r[2][k] = c[k].z;
    h.t = toMap(o);
    *m = h * l.back, m->t.z += level(w.e[size_t(l.ent)], l.host, h, *m), *ax = a;
    return true;
}
mcore::V speedNow(const Entity& e) {
    Vector3 v = speedOf(e);
    if (const Vector3* s = fall::speed(e)) v = *s;  // one the game won't wake falls by our own hand
    return finite(v) ? mcore::v3(v.x, v.y, v.z) : mcore::V();
}
bool loaded(uint64_t key) {  // asked for, and there
    if (std::find(g_keys.begin(), g_keys.end(), key) == g_keys.end()) g_keys.push_back(key);
    vh::invoke<void>(0x9DB903CF05D701C5ull, key, FALSE);                      // REQUEST_MODEL
    return (vh::invoke<uint64_t>(0x622A2E49ED7C4747ull, key) & 0xFF) != 0;    // HAS_MODEL_LOADED
}
Live* make(mlife::World& w, int i, ULONGLONG t) {  // frozen, where the thing is
    if (t < g_againAt || g_all.size() >= size_t(kMostAll)) return g_whyNone = "there are too many just now", nullptr;
    const Fit f = fitOf(w, i);
    if (f.host < 0) return g_whyNone = "no prop of the game's has its size", w.e[size_t(i)].tried = true, nullptr;
    const uint64_t key = kHosts[f.host].key;
    if (!loaded(key)) return g_whyNone = "its prop is still loading", nullptr;  // meanwhile the simple way
    Live l;
    l.ent = i, l.born = w.e[size_t(i)].born, l.host = f.host, l.key = key, l.rest = hostAtRest(w.e[size_t(i)], f), l.back = mlife::inverse(l.rest), l.since = l.looked = l.seenAt = t;
    const mlife::Xf h = hostFor(w, l);
    if (!makeThing(key, toWorld(h.t), &l.e, places::roomKept() + mfloor::kLampRoom) || !exists(l.e)) {
        if (!g_toldRoom) g_toldRoom = true, logf("map life: the game makes no more stand-ins now (%d places left): loose things slide and fall the simple way", roomLeft());
        g_againAt = t + 2000;
        return g_whyNone = "the game made none", nullptr;
    }
    g_weMade[l.e.a] = {l.e, key, 0};
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(l.e, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(l.e, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(l.e, FALSE);
    put(l.e, h);
    const float kg = within(w.e[size_t(i)].mass > 0 ? w.e[size_t(i)].mass : 20.f, 1.f, 2000.f);
    OBJECT::SET_OBJECT_PHYSICS_PARAMS(l.e, kg, -1, vec(-1, -1, -1), vec(-1, -1, -1), -1, -1, -1);
    g_weights[l.e.a] = kg;
    l.ax = axesOf(l.e);
    g_all.push_back(l);
    ++g_made, g_most = std::max(g_most, int(g_all.size()));
    return &g_all.back();
}

// ---- Every tick, before the map's own: where the stand-ins took their things ----
bool keeps(const Live& l) { return l.e == g_held.e || (g_gun == GRAVITY_GUN && (l.e == g_pull.e || l.e == g_shot.e)) || has(g_frozen, l.e) || ENTITY::IS_ENTITY_ATTACHED(l.e) || tiedTo(l.e).size() > 1; }
void sleep(mlife::World& w, size_t i) { ++g_slept, w.rest(g_all[i].ent), drop(i); }
void before(mlife::World& w, ULONGLONG t) {
    for (size_t i = g_all.size(); i-- > 0;) {
        Live& l = g_all[i];
        mlife::Ent& x = w.e[size_t(l.ent)];
        if (!exists(l.e) || keyOf(l.e) != l.key) { if (x.body) w.rest(l.ent); g_dropWhy = "b1", drop(i); continue; }  // the game took it: the thing lies where it was last
        if (x.hidden || x.dead || x.born != l.born || (!l.ready && !x.body)) { g_dropWhy = "b2", drop(i); continue; }                      // broken, taken away, or put to sleep by the map
        const bool kept = keeps(l);
        if (l.ready) {
            if (!kept) { if (x.awake) put(l.e, hostFor(w, l)); else if (t - l.looked > 1500) g_dropWhy = "b3", drop(i); continue; }  // awake: the simple way has it till after()
            l.ready = false, l.since = t, w.take(l.ent), list();
        }
        mlife::Xf m;
        Axes ax;
        if (!read(w, l, &m, &ax)) { w.home(l.ent), g_dropWhy = "b4", drop(i); continue; }
        const mcore::V v = speedNow(l.e);
        w.setPose(l.ent, m, v);
        if (kept) l.keptAt = t;
        const float jolt = mcore::len(v - l.v);
        l.v = v;
        if (l.kept != kept) l.kept = kept, l.stillAt = l.noFloor = 0;
        if (t >= l.seenAt) { l.seenAt = t + 1000; if (ENTITY::IS_ENTITY_VISIBLE(l.e)) ENTITY::SET_ENTITY_VISIBLE(l.e, FALSE); }
        if (kept && !(l.e == g_held.e) && !has(g_frozen, l.e) && mfloor::g_floor && m.to(x.pos).z < mfloor::g_floor->lo.z - 5) { w.home(l.ent), g_dropWhy = "b5", drop(i); continue; }  // tied to something, and fallen through
        if (kept) continue;
        if (jolt > 1.5f && t - l.keptAt > 400 && t - l.since > 100) { w.knock(l.ent, jolt, l.keptAt && t - l.keptAt < 5000); if (x.hidden) { g_dropWhy = "b6", drop(i); continue; } }
        const mcore::V at = m.to(x.pos);
        if ((mfloor::g_floor && at.z < mfloor::g_floor->lo.z - 5) || ENTITY::IS_ENTITY_IN_WATER(l.e)) { w.home(l.ent), g_dropWhy = "b7", drop(i); continue; }  // off the map
        if (mcore::len(at - w.you.mid) > kFar) { ++g_slept, w.lay(l.ent), g_dropWhy = "b8", drop(i); continue; }
        if (restsOnMap(l.e)) { (g_dropWhy = "still", sleep(w, i)); continue; }  // the floor found it still (walk.h)
        if (mfloor::holds(l.e)) l.noFloor = 0, l.bare = 0;
        else if (++l.bare; !l.noFloor) l.noFloor = t;
        if (flying() || mfloor::g_step != mfloor::ON || (l.noFloor && t - l.noFloor > 100 && l.bare > 5)) { ++g_gave, w.give(l.ent, v), g_dropWhy = "b9", drop(i); continue; }  // no slabs under it: by a ray, as before
        if (t < l.sampleAt) continue;
        l.sampleAt = t + 100;
        const float turned_ = size(ax.r - l.ax.r) + size(ax.f - l.ax.f);
        const float went = mcore::len(at - l.at);  // a frozen one can say it is fast and go nowhere
        l.ax = ax, l.at = at;
        if ((mcore::len(v) > .12f && went > .002f) || turned_ > .01f) l.stillAt = 0;
        else if (!l.stillAt) l.stillAt = t;
        else if (t - l.stillAt >= 600) (g_dropWhy = "still", sleep(w, i));
    }
}

// ---- And after it: what woke gets one ----
void hits(mlife::World& w, const Entity& e, int ent, const mcore::V& v);  // mapents.h
void shoves(mlife::World& w, ULONGLONG t) {  // what flies or drives into a sleeping one wakes it, or breaks it
    struct Mover { mcore::V at, v; float r; int ent; };
    std::vector<Mover> all;
    const auto see = [&](const Entity& e, int ent, float least) {
        const mcore::V v = speedNow(e);
        if (mcore::len(v) < least || all.size() >= 32) return;
        const Sizes s = sizesOf(keyOf(e));
        all.push_back({toMap(outOf(e, (s.lo + s.hi) * .5f)), v, size(s.hi - s.lo) * .5f, ent});
        if (mcore::len(v) > mlife::World::kLand) hits(w, e, ent, v);
    };
    if (t >= g_bumpAt) {
        g_bumpAt = t + 100;
        for (const Live& l : g_all) if (!l.ready && w.e[size_t(l.ent)].c != mlife::C_PIECE) see(l.e, l.ent, .5f);
        for (const Thing& m : menu::g_made) if ((m.kind == PROP || m.kind == CAR) && exists(m.e) && size(ENTITY::GET_ENTITY_COORDS(m.e, FALSE) - toWorld(w.you.mid)) < kFar) see(m.e, -1, 1);
    }
    if (all.empty()) return;
    for (const int i : g_things_) {
        mcore::V lo, hi;
        const mlife::Ent& x = w.e[size_t(i)];
        if (x.hidden || x.dead || mcore::len(w.posOf(i) - w.you.mid) > 60 || !w.boxNow(i, &lo, &hi)) continue;
        const mcore::V c = (lo + hi) * .5f;
        if (x.awake || x.flags & 8) continue;
        for (const Mover& m : all) {
            const mcore::V to = m.at + m.v * .12f, p = mcore::v3(std::max(lo.x, std::min(hi.x, to.x)), std::max(lo.y, std::min(hi.y, to.y)), std::max(lo.z, std::min(hi.z, to.z)));
            if (m.ent == i || mcore::len(p - to) > m.r * .8f + .1f || mcore::dot(m.v, c - m.at) <= 0) continue;
            w.bump(i, m.v * .3f);
            break;
        }
    }
}
void after(mlife::World& w, const mlife::You& y, ULONGLONG t) {
    if (g_things_.empty()) for (size_t i = 0; i < w.e.size(); ++i) if (w.e[i].c == mlife::C_PHYS && w.e[i].part) g_things_.push_back(int(i));
    w.looseOn = g_want;
    for (size_t i = g_all.size(); i-- > 0;) if (const mlife::Ent& x = w.e[size_t(g_all[i].ent)]; x.hidden || x.dead || x.born != g_all[i].born) drop(i);  // broken in this tick: its stand-in is no wall either
    if (g_things_.empty() && w.firstPiece() < 0) return;
    const bool drawn = g_host.partsOk() && meshdraw::drawing(t);
    g_aimed = -1;
    if (!g_want || !drawn) g_whyNone = !g_want ? "Loose Things Move is off" : "the map's parts aren't drawn by us";
    if (!g_want || !drawn) {  // never an invisible thing that nothing draws
        while (!g_all.empty()) { const Live l = g_all.back(); if (w.e[size_t(l.ent)].body) { if (g_want) w.give(l.ent, l.v); else w.lay(l.ent); } drop(g_all.size() - 1); }
        if (!g_want) for (const int i : g_things_) if (w.e[size_t(i)].awake) w.lay(i);
        return;
    }
    shoves(w, t);
    if (mfloor::g_step != mfloor::ON) return;
    int made = 0, moving = 0, ofPieces = 0;
    // What you aim at with a weapon that takes hold of things: there before you pull
    if (g_gun != NO_GUN && y.there && !g_held.e.valid()) {
        const float far_ = g_gun == GRAVITY_GUN ? kPullFar : 150.f;
        Vector3 at, n;
        int part = 0;
        if (mapAim(toWorld(y.eye), toWorld(y.eye + y.look * far_), &at, &n, &part) && part)  // its shape, not its box: in a heap the boxes lie in each other
            for (const int k : g_things_) if (w.e[size_t(k)].part == part && w.mayTake(k)) { g_aimed = k; break; }
        if (g_aimed < 0) g_aimed = w.aimedLoose(y.eye, y.look, far_);  // a thin one that you just miss
        const int i = g_aimed;
        if (i >= 0 && !w.e[size_t(i)].body) {
            Live* l = nullptr;
            for (Live& k : g_all) if (k.ent == i) l = &k;
            if (!l) g_whyNone = w.mayTake(i) ? "it is just coming" : "it is part of something else";
            if (!l && t >= g_readyAt && w.mayTake(i)) {
                int ready = 0, old = -1;  // your aim goes over a heap: they aren't to take the places of those that move
                for (size_t k = 0; k < g_all.size(); ++k) if (g_all[k].ready && (++ready, old < 0 || g_all[k].looked < g_all[size_t(old)].looked)) old = int(k);
                if (ready >= kMostReady) drop(size_t(old));
                if ((l = make(w, i, t))) l->ready = true, ++made, g_readyAt = t + 50;
            }
            if (l) l->looked = t;
        }
    }
    for (const Live& l : g_all) if (!l.ready && !l.kept) ++moving, ofPieces += w.e[size_t(l.ent)].c == mlife::C_PIECE;
    if (flying()) return;
    std::vector<std::pair<float, int>> want;
    for (const int i : g_things_) if (const mlife::Ent& x = w.e[size_t(i)]; x.awake && !x.body && !x.tried) want.push_back({mcore::len(w.posOf(i) - y.mid), i});
    if (w.debris && w.firstPiece() >= 0) for (size_t i = size_t(w.firstPiece()); i < w.e.size(); ++i)  // the bigger pieces, new ones, near you: the rest tumble the simple way
        if (const mlife::Ent& x = w.e[i]; !x.dead && x.awake && !x.body && !x.tried && x.until - w.now > 3 && mcore::len(x.hi - x.lo) > .5f && mcore::len(x.gone - y.mid) < 25) want.push_back({1000 - mcore::len(x.hi - x.lo), int(i)});
    std::sort(want.begin(), want.end());
    const int most = std::min(kMostMoving, mfloor::bodiesFree());
    for (const auto& k : want) {
        const bool piece = k.first > 500;
        if (moving >= most && !piece && ofPieces) {  // a whole thing goes before a piece
            for (size_t i = 0; i < g_all.size(); ++i) if (!g_all[i].ready && !g_all[i].kept && w.e[size_t(g_all[i].ent)].c == mlife::C_PIECE) { w.give(g_all[i].ent, g_all[i].v), drop(i), --moving, --ofPieces; break; }
        }
        if (moving >= most || made >= kMostNew || (piece && ofPieces >= kMostPieces)) break;
        Live* l = nullptr;
        for (Live& o : g_all) if (o.ent == k.second) l = &o;
        if (l) put(l->e, hostFor(w, *l));  // it was ready
        else if ((l = make(w, k.second, t))) ++made;
        if (!l) continue;
        const mlife::Ent& x = w.e[size_t(k.second)];
        const mcore::V spin = piece ? x.spin * mlife::kDeg : mcore::v3(0, 0, x.turning * mlife::kDeg);
        l->ready = false, l->since = t, l->v = x.speed;
        w.take(k.second), ++moving, ofPieces += piece;
        wake(l->e);
        ENTITY::SET_ENTITY_VELOCITY(l->e, vec(x.speed.x, x.speed.y, x.speed.z));
        if (mcore::len(spin) > .05f) ENTITY::SET_ENTITY_ANGULAR_VELOCITY(l->e, vec(within(spin.x, -3, 3), within(spin.y, -3, 3), within(spin.z, -3, 3)));
        list();
    }
}
}  // namespace loose
