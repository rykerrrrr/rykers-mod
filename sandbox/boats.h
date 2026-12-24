// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Boats on a mounted map's own water (mapwater.h has the sums). The game has no command that puts water anywhere, so its boats, airboats and jet skis are
// held up by hand here, each frame: speed and turning are read, the water's part is added, and they are set again. The game still does the falling and the
// bumping. Where GTA's own sea is the map's water, nothing here is done. Cars sink to the bed. Included by walk.h.
// Rykers\boats.txt is read again when it changes: what only the real game can show.
#pragma once

namespace mfloor { extern std::vector<Entity> g_towed; }  // tow.h
namespace boats {
std::unique_ptr<mcore::Water> g_water;  // the map's, with its floor
mcore::BoatSet g_set;
struct One { Entity e; bool boat = false, floats = false, car = false, has = false, wet = false, told = false; float bottom = .5f, most = 18; mcore::Hull h; Axes ax; ULONGLONG seen = 0; Vector3 mid; };
std::unordered_map<uint64_t, One> g_all;
std::vector<Entity> g_left;  // boats you drove that aren't on the list of made things
std::vector<Entity> g_moored;  // held still on the water, also after the map is gone: let go when you come near on it again
ULONGLONG g_checkAt = 0;
FILETIME g_time{};
constexpr float kMoorAt = 36, kLooseAt = 32;  // farther from you no slab and no sum reaches it: it is held still

struct Line { const char* name; float mcore::BoatSet::*at; float lo, hi; const char* what; };
const Line kLines[] = {
    {"on", &mcore::BoatSet::on, 0, 1, "0: boats don't float on a map's water"},
    {"draught", &mcore::BoatSet::draught, .05f, 3, "how deep they lie in it, metres"},
    {"height", &mcore::BoatSet::height, -3, 3, "more: they ride higher (when the hull isn't where the game says)"},
    {"bounce", &mcore::BoatSet::bounce, .1f, 3, "more: calmer up and down"},
    {"rock", &mcore::BoatSet::rock, 0, .5f, "how much they rock, metres"},
    {"power", &mcore::BoatSet::power, 0, 40, "how hard the engine pushes"},
    {"top", &mcore::BoatSet::top, 0, 60, "top speed, metres a second; 0: the boat's own"},
    {"turn", &mcore::BoatSet::turn, 0, 5, "how fast they turn"},
    {"grip", &mcore::BoatSet::grip, 0, 10, "less: they slide more in a turn"},
    {"drag", &mcore::BoatSet::drag, 0, 3, "how soon they stop without gas"},
    {"lean", &mcore::BoatSet::lean, 0, 1, "how much they lean in a turn"},
    {"sink", &mcore::BoatSet::sink, 0, .95f, "cars: more is slower to the bed"},
    {"keys", &mcore::BoatSet::keys, 0, 1, "0: the game's own engine only, no push from here"},
    {"spin", &mcore::BoatSet::spin, 0, 2, "how a turn is given to the game: 0 the world's axes, 1 the boat's, 2 not at all"},
};
void readSettings(ULONGLONG t) {
    if (t < g_checkAt) return;
    g_checkAt = t + 1000;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    const std::wstring path = modsDir() + L"Rykers\\boats.txt";
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
        if (FILE* f = file(L"Rykers\\boats.txt", L"wb")) {
            fputs("# Boats on the water of mounted maps. Saved changes work at once, also while you drive.\r\n", f);
            const mcore::BoatSet s;
            for (const Line& l : kLines) fprintf(f, "%s=%g  # %s\r\n", l.name, s.*l.at, l.what);
            fclose(f);
        }
        return;
    }
    if (!CompareFileTime(&a.ftLastWriteTime, &g_time)) return;
    g_time = a.ftLastWriteTime;
    FILE* f = file(L"Rykers\\boats.txt", L"rb");
    if (!f) return;
    mcore::BoatSet s;
    char b[256], name[32];
    float v;
    while (fgets(b, sizeof b, f))
        if (sscanf_s(b, " %31[a-z] = %f", name, unsigned(sizeof name), &v) == 2 && std::isfinite(v))
            for (const Line& l : kLines) if (!strcmp(l.name, name)) s.*l.at = within(v, l.lo, l.hi);
    fclose(f);
    g_set = s;
    logf("boats: settings read: on %g, draught %g, height %g, power %g, spin %g", s.on, s.draught, s.height, s.power, s.spin);
}
std::string read(const std::wstring& path, mcore::Water* out) {  // on the floor's reader. "": good, or none there
    FILE* h = nullptr;
    if (_wfopen_s(&h, path.c_str(), L"rb") || !h) return "";
    std::string s;
    char b[65536];
    for (size_t n; s.size() <= 4u << 20 && (n = fread(b, 1, sizeof b, h)) > 0;) s.append(b, n);
    fclose(h);
    return s.size() > 4u << 20 ? "it is bigger than 4 MB" : out->load(s);
}
bool here() { return g_water && !g_water->all.empty() && g_set.on > 0; }
bool boatModel(uint64_t model) {
    const Item* const i = itemOf(VEHICLES, model);  // whether the game counts airboats and jet skis isn't known: your list does
    return (i && g_tabs[VEHICLES].cats[size_t(i->cat)] == "Boats") || vh::invoke<BOOL>(0xA48BC4EA86630383ull, model);  // IS_THIS_MODEL_A_BOAT
}
One& of(const Entity& e) {
    One& o = g_all[uint64_t(e.a)];
    if (o.e == e) return o;
    o = One{};
    o.e = e;
    const uint64_t model = keyOf(e);  // all 64 bits: the kit's own commands cut it to 32
    o.car = ENTITY::IS_ENTITY_A_VEHICLE(e);
    o.boat = o.car && boatModel(model);
    Vector3 lo, hi;
    if (places::sizes(model, &lo, &hi)) {
        o.bottom = within(-lo.z, .05f, 3.f), o.mid = vec((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, 0);
        o.h = {within((hi.x - lo.x) / 2, .2f, 4.f), within((hi.y - lo.y) / 2, .5f, 15.f), within(hi.z - lo.z, .6f, 8.f)};
    }
    if (o.boat) o.most = within(VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED(e), 5.f, 50.f);
    return o;
}
bool isBoat(const Entity& e) { return e.valid() && exists(e) && of(e).boat; }
bool holds(const Entity& e) {  // on the water, or held still on it: the Map Floors let it be
    const auto i = g_all.find(uint64_t(e.a));
    return i != g_all.end() && i->second.e == e && i->second.floats && (i->second.wet || has(g_moored, e));
}
void letLoose(const Entity& e, bool natives = true) {  // no longer held still
    const auto i = std::find(g_moored.begin(), g_moored.end(), e);
    if (i == g_moored.end()) return;
    g_moored.erase(i);
    if (natives) wake(e);
}
bool gtaSea(const Vector3& p, float top) {  // the game has water of its own there, as high as the map's or higher
    alignas(16) float w[4] = {};
    return WATER::GET_WATER_HEIGHT_NO_WAVES(vec(p.x, p.y, top + 2), reinterpret_cast<Any>(w)) && std::isfinite(w[0]) && w[0] > top - 1.f && w[0] < top + 4;
}
mcore::Drive keysOf() {
    mcore::Drive d;
    d.has = true;
    if (g_set.keys < .5f || !gameInFront() || g_open || g_typing) return d;
    const auto key = [](int vk) { return GetAsyncKeyState(vk) < 0 ? 1.f : 0.f; };
    const auto pad = [](const char* n) { const float v = PAD::GET_CONTROL_NORMAL(0, Hash(joaat(n))); return std::isfinite(v) ? within(v, -1.f, 1.f) : 0.f; };
    d.gas = within(std::max(key('W'), std::max(0.f, pad("INPUT_VEH_ACCELERATE"))) - std::max(key('S'), std::max(0.f, pad("INPUT_VEH_BRAKE"))), -1.f, 1.f);
    const float lr = pad("INPUT_VEH_MOVE_LR"), walk = pad("INPUT_MOVE_LR");
    d.steer = within(key('A') - key('D') - (std::fabs(lr) > std::fabs(walk) ? lr : walk), -1.f, 1.f);
    return d;
}
mcore::V local(const Vector3& p, const Vector3& at) { return mcore::v3(p.x - at.x, p.y - at.y, p.z - at.z); }
mcore::V bare(const Vector3& v) { return mcore::v3(v.x, v.y, v.z); }
Vector3 out(const mcore::V& v) { return vec(v.x, v.y, v.z); }
// One boat (or the car you drive), one frame. at: the map's place
void step(One& o, const Vector3& at, bool yours, ULONGLONG t) {
    const float dt = g_step;
    o.floats = o.boat && !ENTITY::IS_ENTITY_DEAD(o.e);  // a wreck goes to the bed
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(o.e, FALSE);
    const Axes now = axesOf(o.e);
    const bool fresh = !o.has || t - o.seen > 300;
    mcore::Hulk b;
    b.at = local(p + now.r * o.mid.x + now.f * o.mid.y, at), b.ax[0] = bare(now.r), b.ax[1] = bare(now.f), b.ax[2] = bare(now.u);
    b.bottom = o.bottom, b.h = o.h;
    const Vector3 v = speedOf(o.e), w = fresh ? vec(0, 0, 0) : atMost(turnTo(o.ax, now) * (1 / dt), 6.f);
    b.v = finite(v) ? bare(v) : mcore::V{}, b.w = finite(w) ? bare(w) : mcore::V{};
    o.ax = now, o.has = true, o.seen = t;
    const mcore::Floats f = o.floats ? mcore::floatOn(*g_water, g_set, yours ? keysOf() : mcore::Drive{}, o.most, dt, float(t % 1000000) / 1000, &b) : mcore::sinkIn(*g_water, g_set, dt, &b);
    if (!f.wet || gtaSea(p, f.surface + at.z)) { o.wet = false; return; }
    o.wet = true;
    if (!o.told) o.told = true, logf("boats: %s on the map's water, surface %.2f, its middle %.2f over it, %.0f m/s at most", o.boat ? "a boat" : "a car", f.surface + at.z, p.z - f.surface - at.z, o.most);
    if (!mcore::fin(b.v.x) || !mcore::fin(b.v.y) || !mcore::fin(b.v.z) || !mcore::fin(b.w.x) || !mcore::fin(b.w.y) || !mcore::fin(b.w.z)) return;
    if (size(v) < .02f) PHYSICS::ACTIVATE_PHYSICS(o.e);
    ENTITY::SET_ENTITY_VELOCITY(o.e, atMost(out(b.v), 60.f));
    if (g_set.spin < 1.5f) ENTITY::SET_ENTITY_ANGULAR_VELOCITY(o.e, g_set.spin < .5f ? out(b.w) : now.in(out(b.w)));
}
// Every frame on a floor. mover: you or what you drive; made: the made things
void frame(const Vector3& at, const Entity& mover, const Vector3& from, bool driving, const std::vector<Thing>& made, ULONGLONG t) {
    readSettings(t);
    if (!here()) {
        if (g_water && !g_moored.empty()) for (const Entity& e : std::vector<Entity>(g_moored)) letLoose(e, exists(e));  // turned off in the settings
        return void(g_all.clear());
    }
    if (driving && !ENTITY::IS_ENTITY_ATTACHED(mover) && !(mover == mfloor::g_rideSafe && !mfloor::g_rideSafeTill)) {  // on its way out of the map it is held
        One& o = of(mover);
        letLoose(mover);
        if (o.boat && std::find(g_left.begin(), g_left.end(), mover) == g_left.end()) {
            if (g_left.size() > 7) g_left.erase(g_left.begin());
            g_left.push_back(mover);
        }
        step(o, at, true, t);
    }
    const auto other = [&](const Entity& e) {
        if (e == mover || !exists(e) || !isBoat(e)) return;
        One& o = of(e);
        if (has(g_frozen, e) || e == g_held.e || e == g_half.e || ENTITY::IS_ENTITY_ATTACHED(e)) {  // somebody else holds it: where it is let go it starts afresh
            letLoose(e, false);
            o.wet = o.has = false;
            return;
        }
        const float d = size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - from);
        if (has(g_moored, e)) {
            if (d > kLooseAt) return void(o.floats = true);
            letLoose(e), o.has = false;
        } else if (d > kMoorAt && o.wet && o.floats && (d > kMoorAt + 40 || size(speedOf(e)) < 1)) {  // calm, or too far to look after: not while it still falls onto the water
            g_moored.erase(std::remove_if(g_moored.begin(), g_moored.end(), [](const Entity& x) { return !exists(x); }), g_moored.end());
            g_moored.push_back(e);
            ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0)), ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
            return;
        }
        if (d < kMoorAt + 40) step(o, at, false, t);
    };
    for (const Entity& e : g_left) other(e);
    for (const Entity& e : mfloor::g_towed) if (!has(g_left, e)) other(e);
    for (const Thing& m : made) if (m.kind == CAR && m.there() && std::find(g_left.begin(), g_left.end(), m.e) == g_left.end()) other(m.e);
    if (g_all.size() > 256) for (auto i = g_all.begin(); i != g_all.end();) i = exists(i->second.e) ? std::next(i) : g_all.erase(i);
}
// A boat put on the map's water near p (world): true, and it is let go there. at: the map's place. there: only if p is over water
bool launch(const Entity& e, const Vector3& p, const Vector3& at, const mcore::Floor* f, float down, bool there = false) {
    if (!here() || !isBoat(e)) return false;
    One& o = of(e);
    mcore::V on;
    const mcore::Pool* pool = nullptr;
    const float h = ENTITY::GET_ENTITY_HEADING(e);
    if (!mcore::afloat(f, *g_water, local(p, at), h, o.h, down, &on, &pool, there)) return false;
    const Vector3 to = vec(on.x + at.x, on.y + at.y, mcore::restsAt(*pool, g_set, o.bottom) + at.z);
    if (gtaSea(to, pool->z + pool->up + at.z)) return false;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, to, FALSE, FALSE, FALSE, 0);
    ENTITY::SET_ENTITY_HEADING(e, h);
    letLoose(e, false);
    wake(e);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    o.wet = o.floats = true, o.has = false;
    return true;
}
void off(bool natives) {
    g_water.reset(), g_all.clear(), g_left.clear();
    if (!natives) g_moored.clear();  // the world is made anew
}
}  // namespace boats
