// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What hits a map's own things, on the game's side (mapbreak.h decides what breaks, and makes the pieces). Included by mapents.h after maploose.h, inside namespace
// maplife. Sandbox proper only, as the maps are: nothing here is sent to friends, and every game breaks its own map.
// - Your car is looked at BEFORE it touches: the floor's slabs need up to 3 frames to go, so a thing that will break is gone that much earlier. Its speed is
//   given back, less what the things weighed. A real wall behind them still stops it.
// - Other cars and things that fly are looked at ten times a second, explosions five times, a fist when you strike.
namespace smash {
constexpr float kCarKg = 110;  // a cubic metre of car, GUESS: the game doesn't say what a car weighs (a small one 900 kg, a van 3 t)
struct Was { ULONGLONG t; mcore::V v; };
std::vector<Was> g_was;        // your car's speed in the last ticks
Entity g_car;
mcore::V g_keep;               // the speed it should have kept, and till when that is looked after
ULONGLONG g_keepTill = 0, g_bangAt = 0;
std::unordered_map<int, ULONGLONG> g_banged;
struct Ours { Vector3 at; ULONGLONG t; };
std::vector<Ours> g_ours;      // our own blasts and fires, in the world: the map has already counted what they did. Kept when it goes: a fire burns on, and the next map lies in the same sea
float g_tick = .033f;          // seconds a tick takes, smoothed
int g_kept = 0, g_smashed = 0;
bool g_struck = false;

void off() { g_was.clear(), g_car = Entity{}, g_keepTill = g_bangAt = 0, g_banged.clear(), g_kept = g_smashed = 0, g_struck = false; }
mlife::World::Ram ramOf(const Entity& e, const mcore::V& v, float kg, float under) {  // under: metres of its box above the ground that touch nothing
    const Sizes s = sizesOf(keyOf(e));
    const Axes a = axesOf(e);
    mlife::World::Ram r;
    r.ax[0] = mcore::v3(a.r.x, a.r.y, a.r.z), r.ax[1] = mcore::v3(a.f.x, a.f.y, a.f.z), r.ax[2] = mcore::v3(a.u.x, a.u.y, a.u.z);
    Vector3 lo = s.lo;
    lo.z += std::min(under, (s.hi.z - s.lo.z) * .4f);
    const Vector3 h = (s.hi - lo) * .5f;
    r.mid = toMap(outOf(e, (lo + s.hi) * .5f)), r.half = mcore::v3(h.x, h.y, h.z), r.v = v, r.kg = kg;
    return r;
}
float carKg(const Sizes& s) { return within((s.hi.x - s.lo.x) * (s.hi.y - s.lo.y) * (s.hi.z - s.lo.z) * kCarKg, 150, 40000); }
void yourCar(mlife::World& w, const mlife::You& y, ULONGLONG t) {
    const Entity car = mfloor::moverOf(me());
    if (!y.there || !y.car || flying()) { g_was.clear(), g_car = Entity{}, g_keepTill = 0; return; }
    if (!(car == g_car)) g_car = car, g_was.clear(), g_keepTill = 0;
    mcore::V v = y.v;
    const float is = mcore::len(v), last = g_was.empty() ? is : mcore::len(g_was.back().v);
    const bool stopped = is < last * .75f && last > 2;  // no brake does that in one tick: it hit something
    for (const Was& o : g_was) if (t - o.t <= 130 && mcore::len(o.v) > mcore::len(v) * 1.33f) v = o.v;
    g_was.push_back({t, y.v});
    if (g_was.size() > 12) g_was.erase(g_was.begin());
    if (mcore::len(v) < 1) return;
    const Sizes s = sizesOf(keyOf(car));
    const float kg = carKg(s), ahead = within((float(std::max(1, mfloor::g_frames)) + 1.5f) * g_tick, .05f, .15f);
    const mlife::World::Ram r = ramOf(car, v, kg, .25f);
    const mlife::World::Rammed did = w.ram(r, ahead, mlife::kYou);
    g_smashed += did.broke;
    const mcore::V flat = mcore::v3(v.x, v.y, 0);
    const bool free = !did.stands && g_host.clear(r.mid, r.mid + mcore::unit(flat) * (std::max(r.half.x, r.half.y) + .4f + mcore::len(flat) * g_tick));
    if (did.kg > 0) g_keep = v * (kg / (kg + did.kg)), g_keepTill = t + 300;
    if (did.kg <= 0 && !(stopped && t < g_keepTill)) return;
    if (!free) { if (did.stands) g_keepTill = 0; return; }
    const mcore::V to = did.kg > 0 ? g_keep : mcore::len(v) < mcore::len(g_keep) ? v : g_keep;
    if (!mcore::fin(to) || mcore::len(to) > 90) return;
    ENTITY::SET_ENTITY_VELOCITY(car, vec(to.x, to.y, to.z)), g_was.back().v = to, ++g_kept;
}
void bangs(mlife::World& w, ULONGLONG t) {  // the game's own explosions: how near, by three rings, is how much
    if (t < g_bangAt) return;
    g_bangAt = t + 200;
    for (Ours& o : g_ours) if (FIRE::IS_EXPLOSION_IN_SPHERE(-1, o.at, .5f)) o.t = t;  // still going: a fire of ours lasts longer than two seconds, and is no new blast
    g_ours.erase(std::remove_if(g_ours.begin(), g_ours.end(), [&](const Ours& o) { return t - o.t > 2000; }), g_ours.end());
    if (!FIRE::IS_EXPLOSION_IN_SPHERE(-1, toWorld(w.you.mid), 60.f)) return;
    for (const int i : w.walls()) {
        const mlife::Ent& x = w.e[size_t(i)];
        mcore::V lo, hi;
        if (x.hidden || x.dead || mcore::len(w.about(i) - w.you.mid) > 60 + x.reach || !w.boxNow(i, &lo, &hi)) continue;
        const auto was = g_banged.find(i);
        if (was != g_banged.end() && t - was->second < 1500) continue;
        const mcore::V c = (lo + hi) * .5f;
        const float r = mcore::len(hi - lo) * .5f;
        if (std::any_of(g_ours.begin(), g_ours.end(), [&](const Ours& o) { return size(o.at - toWorld(c)) < r + 12; }) || !FIRE::IS_EXPLOSION_IN_SPHERE(-1, toWorld(c), r + 3.f)) continue;
        g_banged[i] = t;
        const float by = FIRE::IS_EXPLOSION_IN_SPHERE(-1, toWorld(c), r * .7f + .5f) ? 130.f : FIRE::IS_EXPLOSION_IN_SPHERE(-1, toWorld(c), r + 1.5f) ? 70.f : 35.f;
        w.bang(i, by, mcore::unit(c - w.you.mid) * 2 + mcore::v3(0, 0, 3));  // GUESS: where it went off isn't told
    }
}
void strike(mlife::World& w, const mlife::You& y) {  // your fist or what is in it. GUESS that the game's "melee task" is on while you swing at nothing too
    const Ped p = me();
    const bool now_ = y.there && !y.car && (PED::IS_PED_RUNNING_MELEE_TASK(p) || PED::IS_PED_IN_MELEE_COMBAT(p)), down = now_ && gameInFront() && !g_open && !g_typing && g_gun == NO_GUN && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    const bool hits = down && !g_struck;
    g_struck = down;
    if (!hits) return;
    const Vector3 f = axesOf(p).f;
    const uint32_t in = weaponNow();
    w.punch(y.mid + mcore::v3(0, 0, .3f), mcore::unit(mcore::v3(f.x, f.y, f.z)), 1.6f, in && in != kFists && WEAPON::IS_WEAPON_MELEE_WEAPON(in) ? 25.f : 12.f);
}
void tick(mlife::World& w, const mlife::You& y, ULONGLONG t) {
    if (y.dt > 0 && y.dt < .5f) g_tick += (y.dt - g_tick) * .1f;
    yourCar(w, y, t), bangs(w, t), strike(w, y);
}
// The pieces for Vodka: how many it added
int draw(const vdb::Item& it) {
    mlife::World& w = *world();
    int n = 0;
    if (w.firstPiece() < 0) return 0;
    for (size_t i = size_t(w.firstPiece()); i < w.e.size(); ++i) {
        const mlife::Ent& x = w.e[i];
        if (x.dead || x.hidden || x.size < .02f) continue;
        const mlife::Chunk& c = w.chunks[size_t(x.piece)];
        const mlife::Xf m = w.at(int(i));
        const mcore::V mid = m.to((c.lo + c.hi) * .5f), at = mid + (m.t - mid) * x.size;  // it shrinks round its middle
        vdb::Item o = it;
        o.flags = vdb::partFlags(c.part, c.skin) | (x.moving || x.size < 1 ? vdb::MOVING : 0u);
        o.key = 0x60000000u | (x.born & 0xFFFFu) << 8 | uint32_t(i - size_t(w.firstPiece()));
        for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) o.m[a][b] = m.r[b][a] * x.size;
        o.m[3][0] = it.m[3][0] + at.x, o.m[3][1] = it.m[3][1] + at.y, o.m[3][2] = it.m[3][2] + at.z;
        meshdraw::add(o), ++n;
    }
    return n;
}
}  // namespace smash
