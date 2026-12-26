// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The city coming apart around the outbreak: big fires and smoke columns, traffic that dies out and cars left behind, the
// power going, the spread drawn on the map, haze. Included by outbreak.h after warzone.h, inside its namespace.
//
// Everything here is a setting or a thing this made, and restoreCity() puts every one of them back. The settings and what each
// function does are in the outbreak menu rows; names that the kit's header lacks are called by number.

constexpr int kLast = kStageCount - 1;  // the dead world
struct City { int columns, left, parked; float cars, people; };  // smoke columns over the city, cars left behind (of them: put there by this), how much of the usual traffic and crowd is still about
constexpr City kCity[kStageCount] = {{0, 0, 0, 1.f, 1.2f}, {1, 3, 0, 1.4f, 2.f}, {3, 8, 4, 1.2f, 2.f}, {5, 13, 7, 0.8f, 1.7f}, {8, 18, 10, 0.3f, 1.1f}, {10, 22, 13, 0.06f, 0.5f}, {7, 24, 16, 0.f, 0.05f}};

// ---- Fire and smoke -----------------------------------------------------------------------------------------------------
// The game's own effects, from its fire file. They need a script thread to start, so a job starts them; if they won't start
// here the plain fires of warzone.h are what is left.
enum { WINDOW, WINDOW_SMOKE, BIGFIRE, FLAMES, COLUMN, CARFIRE };
struct FxKind { Hash name; float far_; };
const FxKind kFx[] = {{category("", "anm_fire_generic_win"), 330.f}, {category("", "anm_fire_dsl_condo_win_plume"), 400.f}, {category("", "anm_fire_landfill"), 2500.f},
                      {category("", "anm_fire_generic_lrg"), 330.f}, {category("", "anm_fire_smoke_plume"), 5000.f}, {category("", "anm_fire_generic_med"), 250.f}};
constexpr Hash kFxFile = category("", "anm_fire");
constexpr uint64_t kFxAt = 0x98DF1D7AC33CD18Cull, kFxOn = 0x5841BD5608DDAE5Full;
struct Fx { int kind, tag; Vector3 at; float head, size; Entity on; int handle, tries; };
std::vector<Fx> g_fx;
struct Column { Vector3 at; int tag; };
std::vector<Column> g_columns;  // far off: smoke over the skyline, and the fire under it
int g_fxOk = -1;                // -1 not tried, 0 they don't start here, 1 fine
int g_tag = 0;                  // numbers the fires, so their effects can be found
bool g_smoke = true;
ULONGLONG g_fxUntil = 0;
void addFx(int kind, int tag, const Vector3& v, float head, float size, const Entity& on = Entity{}) {
    if (g_smoke && g_fxOk != 0 && g_fx.size() < 60) g_fx.push_back({kind, tag, v, head, size, on, 0, 0});
}
void endFx(Fx& f) {
    if (f.handle > 0 && GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(f.handle)) {
        GRAPHICS::STOP_PARTICLE_FX_LOOPED(f.handle, FALSE);
        GRAPHICS::REMOVE_PARTICLE_FX(f.handle, FALSE);
    }
    f.handle = 0;
}
void dropFx(int tag) {
    for (size_t i = 0; i < g_fx.size();)
        if (g_fx[i].tag == tag) { endFx(g_fx[i]); g_fx.erase(g_fx.begin() + i); }
        else ++i;
}
void KEROSENE_CALL fxJob(void*) {
    if (!guardOpen()) return;
    const uint32_t run = g_run;
    for (int ms = 0; ms < 8000 && guardOpen() && !STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(kFxFile); ms += 50) {
        STREAMING::REQUEST_NAMED_PTFX_ASSET(kFxFile);
        WAIT(50);
        if (!guardOpen()) return;
        if (!g_on || run != g_run) { g_fxUntil = 0; return; }
    }
    if (!guardOpen()) return;
    bool can = STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(kFxFile) != FALSE;
    can = can && usable() && program();
    if (!can) {
        logf("outbreak: the fire effects can't be used here, so plain fires only");
        g_fxOk = 0;
        g_fx.clear();
    }
    static int failed = 0;
    for (int n = 0; can && n < 24 && guardOpen(); ++n) {
        size_t i = 0;  // the list can change during a wait: looked through anew each time
        while (i < g_fx.size() && (g_fx[i].handle || g_fx[i].tries >= 3)) ++i;
        if (i >= g_fx.size()) break;
        Fx& f = g_fx[i];
        ++f.tries;
        if (f.on.valid() && !exists(f.on)) continue;
        GRAPHICS::USE_PARTICLE_FX_ASSET(int(kFxFile));  // holds for the next start only
        const int name = int(kFx[f.kind].name);
        f.handle = f.on.valid() ? vh::invoke<int>(kFxOn, name, f.on, vec(0, 0, 0), vec(0, 0, 0), f.size, FALSE, FALSE, FALSE, FALSE, 0)
                                : vh::invoke<int>(kFxAt, name, f.at, vec(0, 0, f.head), f.size, FALSE, FALSE, FALSE, FALSE, 0);
        if (f.handle > 0) {
            GRAPHICS::SET_PARTICLE_FX_LOOPED_FAR_CLIP_DIST(f.handle, kFx[f.kind].far_);
            if (g_fxOk != 1) logf("outbreak: the fire effects work (first one: %d)", f.handle);
            g_fxOk = 1;
        } else {
            f.handle = 0;
            if (g_fxOk != 1 && ++failed >= 6) {
                logf("outbreak: the fire effects don't start here, so plain fires only");
                g_fxOk = 0;
                g_fx.clear();
                break;
            }
        }
        if (n % 3 == 2) WAIT(0);
        if (!guardOpen() || !g_on || run != g_run) break;  // stop() has cleared them
    }
    if (guardOpen()) g_fxUntil = 0;
}
void tendFx(ULONGLONG now) {
    static size_t k = 0;
    if (g_fx.empty()) return;
    k = (k + 1) % g_fx.size();
    Fx& f = g_fx[k];  // one a time: has the game dropped it?
    if (f.on.valid() && !exists(f.on)) {  // the car it sat on is gone
        endFx(f);
        g_fx.erase(g_fx.begin() + k);
        return;
    }
    if (f.handle > 0 && !GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(f.handle)) f.handle = f.tries = 0;
    if (g_fxOk == 0 || now < g_fxUntil) return;
    if (std::none_of(g_fx.begin(), g_fx.end(), [](const Fx& x) { return !x.handle && x.tries < 3; })) return;
    g_fxUntil = now + 15000;
    if (g_api->post_job(g_api->context, "Outbreak Fires", fxJob, nullptr) != KEROSENE_OK) g_fxUntil = now + 500;
}
// A building of warzone.h's that is on fire: flames out of the windows on your side, more on the roof, and over the big ones a column of smoke.
void dressBlaze(const Vector3& c, float dx, float dy, float wall, float foot, float roof, int tag) {
    const float high = roof - foot, head = std::atan2(dx, -dy);  // facing back to you
    const int want = high > 25.f ? 6 : high > 10.f ? 4 : 2;
    int lit = 0;
    for (int tries = 0; tries < 9 && lit < want; ++tries) {
        const float side = float(rnd(17) - 8), up = foot + 2.8f + float(rnd(std::max(1, int((high - 3.5f) * 10.f)))) / 10.f;
        // Where the wall is on this line: the houses don't all stand square to you.
        float d = wall - 4.f, z = 0;
        for (; d < wall + 4.f; d += 0.8f)
            if (!topOf(c.x + dx * d - dy * side, c.y + dy * d + dx * side, &z) || z - foot > high * 0.7f) break;
        if (z - foot <= high * 0.7f || d <= wall - 4.f) continue;  // no wall here, or it stands further out than was looked
        const float out = d - 0.9f;
        addFx(lit % 3 == 2 ? WINDOW_SMOKE : WINDOW, tag, vec(c.x + dx * out - dy * side, c.y + dy * out + dx * side, std::min(up, roof - 0.8f)), head, 1.f + float(rnd(8)) / 10.f);
        ++lit;
    }
    const Vector3 top = vec(c.x + dx * (wall + 4.f), c.y + dy * (wall + 4.f), roof);
    addFx(BIGFIRE, tag, top, head, high > 10.f ? 1.8f : 1.1f);
    int smoking = 0;
    for (const Fx& f : g_fx) smoking += f.kind == COLUMN && f.tag > 0;
    if (smoking < 4 && (high > 10.f || rnd(2))) addFx(COLUMN, tag, top, 0, high > 25.f ? 1.4f : 0.9f);
}
// An airliner came down here.
void crashed(const Vector3& v) {
    FIRE::ADD_EXPLOSION(v, 39, 2.f, TRUE, FALSE, 1.2f);  // a fuel tanker's
    explode(v);
    const ULONGLONG now = GetTickCount64();
    for (int i = 1; i <= 4; ++i) g_falling.push_back({vec(v.x + float(rnd(24) - 12), v.y + float(rnd(24) - 12), v.z), now + 350 * i, 40.f});
    Blaze b = {};
    b.at[b.n++] = v;
    b.next = now + 3000;
    b.tag = ++g_tag;
    g_blazes.push_back(b);
    addFx(BIGFIRE, b.tag, v, 0, 3.2f);
    addFx(COLUMN, b.tag, v, 0, 1.8f);
    logf("outbreak: the airliner is down");
}
// Far over the city. The smoke shows for kilometres; at its foot a fire big enough to glow between the towers at night.
void skyline(const Vector3& c, ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now < next || g_fxOk == 0 || !g_smoke) return;
    next = now + 2500;
    for (size_t i = 0; i < g_columns.size(); ++i)
        if (flat(g_columns[i].at, c) > 2600.f || flat(g_columns[i].at, c) < 60.f) {  // left behind, or you are nearly in it
            dropFx(g_columns[i].tag);
            g_columns.erase(g_columns.begin() + i);
            return;
        }
    if (int(g_columns.size()) >= kCity[g_stage].columns) return;
    for (int tries = 0; tries < 6; ++tries) {
        const float t = float(rnd(628)) / 100.f, r = 260.f + float(rnd(g_stage >= 4 ? 1300 : 800));
        Vector3 v = vec(c.x + r * std::cos(t), c.y + r * std::sin(t), 0);
        v.z = PATHFIND::GET_APPROX_HEIGHT_FOR_POINT(v.x, v.y);  // known for the whole map, loaded or not
        if (!std::isfinite(v.z) || v.z < 3.f || v.z > 600.f || nearStory(v, 60.f)) continue;  // the sea
        if (std::any_of(g_columns.begin(), g_columns.end(), [&](const Column& o) { return flat(o.at, v) < 170.f; })) continue;
        const int tag = -++g_tag;  // below zero: not a building
        g_columns.push_back({v, tag});
        addFx(COLUMN, tag, v, 0, 1.2f + float(rnd(12)) / 10.f);
        addFx(BIGFIRE, tag, v, 0, 4.f + float(rnd(50)) / 10.f);
        logf("outbreak: smoke column %zu over the city, %.0f m away", g_columns.size(), r);
        return;
    }
}
bool g_dark = false;  // it is night
void glow(const Vector3& c, ULONGLONG now) {  // every tick: the fires light what is around them
    if (!g_dark || g_fxOk != 1) return;
    int lit = 0;
    for (const Fx& f : g_fx) {
        if (f.kind != BIGFIRE || f.handle <= 0 || f.on.valid()) continue;
        const float d = flat(f.at, c);
        if (d > 900.f) continue;
        const float beat = 0.8f + 0.2f * std::sin(float(now % 100000) / 90.f + f.at.x);
        Vector3 v = f.at;
        v.z += 3.f;
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(v, 255, 118, 34, 22.f + 9.f * f.size, 7.f * beat);
        if (++lit >= 8) return;
    }
}

// ---- Traffic --------------------------------------------------------------------------------------------------------------
struct Quit { Vehicle v; Ped d; ULONGLONG next; int step, side; };  // a driver giving up
std::vector<Quit> g_quits;
std::vector<Vehicle> g_left;  // cars left where they stood
bool g_farCars = true;        // the far-off ones the game only draws
void traffic() {  // every tick: these hold for one frame
    const City& t = kCity[g_stage];
    if (t.cars != 1.f) {  // more than usual while everybody tries to get out, then less and less
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(t.cars);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(t.cars);
    }
    if (t.people != 1.f) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(t.people);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(t.people);
        PED::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(t.people);
    }
    if (g_stage >= 3 && g_farCars) {
        g_farCars = false;
        vh::invoke<void>(0x71172154609F503Full, FALSE);  // SET_FAR_DRAW_VEHICLES
        vh::invoke<void>(0x2E0E737BE23808C2ull, TRUE);   // DISABLE_VEHICLE_DISTANTLIGHTS
        logf("outbreak: the far traffic stands still");
    }
}
// They swerve to the side, brake, and run, with the doors open.
void abandon(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG next = 0;
    for (size_t i = 0; i < g_quits.size(); ++i) {
        Quit& q = g_quits[i];
        if (now < q.next) continue;
        if (!exists(q.v) || !exists(q.d) || down(q.d) || contains(g_yours, q.v)) { g_quits.erase(g_quits.begin() + i); return; }
        if (q.step == 0) {
            TASK::TASK_VEHICLE_TEMP_ACTION(q.d, q.v, q.side ? 5 : 4, 1800);  // turning, with the brake
            q.next = now + 1700;
        } else if (q.step == 1) {
            TASK::TASK_VEHICLE_TEMP_ACTION(q.d, q.v, 27, 2500);  // stop
            q.next = now + 900;
        } else {
            if (ENTITY::GET_ENTITY_SPEED(q.v) > 2.f && q.step < 6) { ++q.step; q.next = now + 500; return; }
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(q.v, TRUE, TRUE);  // it stays where it is
            for (int seat = 2; seat >= -1; --seat) {
                const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(q.v, seat);
                if (!p.valid() || !exists(p) || player(p)) continue;
                TASK::TASK_LEAVE_ANY_VEHICLE(p, 0, 256);  // and doesn't shut the door
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, FALSE);
                if (!contains(g_changed, p)) g_changed.push_back({p, RUNNING, now + 2500, false});
            }
            for (int door : {0, 2}) if (door == 0 || rnd(2)) VEHICLE::SET_VEHICLE_DOOR_OPEN(q.v, door, FALSE, FALSE);
            g_left.push_back(q.v);
            logf("outbreak: a driver leaves the car, %.0f m away (%zu cars left behind)", dist(at(q.v), c), g_left.size());
            g_quits.erase(g_quits.begin() + i);
            return;
        }
        ++q.step;
        return;
    }
    if (now < next || int(g_left.size() + g_quits.size()) >= kCity[g_stage].left || g_quits.size() >= 3) return;
    next = now + (arriving ? 600 : 3200 - 400 * std::min(g_stage, 4));
    for (const Car& k : g_cars) {
        const float d = dist(k.at, c);
        if (!k.used || d < 13.f || d > 85.f || !exists(k.v) || contains(g_yours, k.v) || contains(g_left, k.v) || nearStory(k.at, 12.f)) continue;
        if (std::any_of(g_quits.begin(), g_quits.end(), [&](const Quit& q) { return q.v == k.v; })) continue;
        const Ped d1 = VEHICLE::GET_PED_IN_VEHICLE_SEAT(k.v, -1);
        if (std::none_of(g_people.begin(), g_people.end(), [&](const Person& p) { return p.p == d1 && !p.ally; })) continue;  // fair game, and alive
        if (ENTITY::IS_ENTITY_IN_WATER(k.v) || ENTITY::IS_ENTITY_IN_AIR(k.v)) continue;
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d1, TRUE);
        if (!contains(g_changed, d1)) g_changed.push_back({d1, RUNNING, now + 9000, false});  // calmed at the end, whatever comes
        const int side = rnd(4) == 0 ? 1 : 0;  // mostly to the left or straight across, some to the kerb
        if (ENTITY::GET_ENTITY_SPEED(k.v) > 4.f) TASK::TASK_VEHICLE_TEMP_ACTION(d1, k.v, side ? 8 : 7, 600);
        g_quits.push_back({k.v, d1, now + 600, 0, side});
        return;
    }
}
// A spot on a road between two distances, where you can't see it.
bool roadSpot(const Vector3& c, float near_, float far_, bool ahead, Vector3* out, float* head) {
    const bool going = ahead && (g_going.x != 0 || g_going.y != 0);
    const float t = float(rnd(628)) / 100.f, r = near_ + float(rnd(std::max(1, int(far_ - near_))));
    const Vector3 probe = going ? vec(c.x + g_going.x * r, c.y + g_going.y * r, c.z) : vec(c.x + r * std::cos(t), c.y + r * std::sin(t), c.z);
    alignas(16) float pos[4] = {}, hdg[4] = {};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE)) return false;
    if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
    *out = vec(pos[0], pos[1], pos[2]);
    *head = std::isfinite(hdg[0]) ? hdg[0] : 0.f;
    const float d = flat(*out, c);
    return d >= near_ * 0.6f && d <= far_ + 25.f && !nearStory(*out, 15.f) && (d > 95.f || !inView(*out, c));
}
constexpr uint64_t kCarKeys[] = {0x72373068D9E0599Eull, 0x17E47FD641C94862ull, 0x81BDC927EE9C8D03ull, 0xBFB1B6CF400D352Aull,  // stanier, sultan, bison, mesa
                                 0x6D2E53BDC0867BE1ull, 0xF1F7FF01F23FE089ull, 0x3B0670BEA7102573ull};                          // burrito, rumpo, ambulance
int g_parked = 0;
void orderOther(int role, uint64_t key, const Vector3& where, float head, int squad) {
    Order o = {};
    o.key = key;
    o.at = where;
    o.heading = head;
    o.role = role;
    o.squad = squad;
    g_orders.push_back(o);
}
void strew(const Vector3& c, bool arriving, ULONGLONG now) {  // cars left before you came by
    static ULONGLONG next = 0;
    if (now < next || int(g_left.size()) >= kCity[g_stage].left || g_parked >= kCity[g_stage].parked || g_orders.size() >= 4) return;
    next = now + (arriving ? 500 : 2500);
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, 60.f, arriving ? 150.f : 110.f, arriving, &v, &head)) return;
    const float side = (rnd(2) ? 1.f : -1.f) * (1.8f + float(rnd(22)) / 10.f);  // not on the middle of the road: you may be coming fast
    v.x += std::cos(head) * side;
    v.y += std::sin(head) * side;
    for (const Vehicle& o : g_left) if (exists(o) && flat(at(o), v) < 6.5f) return;
    for (const Car& o : g_cars) if (exists(o.v) && flat(o.at, v) < 6.5f) return;
    head += float(rnd(180) - 90) / 100.f + (rnd(3) ? 0.f : 3.1416f);
    ++g_parked;
    orderOther(LEFTCAR, kCarKeys[rnd(7)], v, head, 0);
}
void leftCar(const Vehicle& v) {  // one of those has been made
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
    for (int door = 0; door < 4; ++door) if (rnd(3) == 0) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, door, FALSE, TRUE);
    if (rnd(6) == 0) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, 4 + rnd(2), FALSE, TRUE);
    if (rnd(4) == 0) VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 250.f);  // smokes under the bonnet
    g_left.push_back(v);
}

// ---- The power -------------------------------------------------------------------------------------------------------------
// Far lights are one switch for the whole city; the lamps near you are dimmed one by one. Brownouts roll through the first
// night; after a day, or late in the dead world's first night, it is gone.
bool g_blackouts = true, g_farOff = false, g_nearOff = false, g_powerGone = false, g_farShown = false;
double g_hours = 0, g_night = 0;  // hours of the game's clock since it began, and how many of them were dark
int g_minute = -1;
ULONGLONG g_powerNext = 0, g_flicker = 0, g_lampsUntil = 0;
struct Dark { Entity p; std::vector<float> was; };  // was: how strong each of its lights was, in candela. None: it has no light, or that can't be told, and then it is left alone
std::vector<Dark> g_lamps;
// Where the strength of each light of a thing stands, as readLamp in sandbox\lights.h finds it: read from build 1.0.2.1, and on no other (usable(), in fixedBy).
// own: null for a light whose record is still the one all lamps of its kind share. The command for the strength gives it one of its own first.
std::vector<float*> lightsOf(const Entity& e, bool own) {
    std::vector<float*> out;
    if (!guardOpen()) return out;
    const uint64_t thing = fixedBy(e).thing;
    if (!thing) return out;
    const uint32_t h = rd32(thing + 0x9C);
    const uint64_t table = g_base + 0xABBF3B0 + (h >> 17 & 31) * 0x238ull;
    if (!readable(table, 0x64)) return out;
    const uint32_t wide = rd32(table + 0x14), b = *reinterpret_cast<uint8_t*>(table + 0x60);
    const uint64_t slots = rd64(table + 0x20), pools = rd64(table + 0x30);
    if (!wide || wide > 256 || b >= wide || !slots || !pools) return out;
    const uint64_t at = slots + (uint64_t(h & 0x1FFFF) * wide + b) * 2;
    if (!readable(at, 2) || *reinterpret_cast<uint16_t*>(at) == 0xFFFF) return out;
    const uint64_t pool = rd64(pools + b * 16ull), big = rd64(pools + b * 16ull + 8) & 0xFFFFFFFFu, part = pool ? pool + big * *reinterpret_cast<uint16_t*>(at) : 0;
    const uint64_t list = part ? rd64(part + 0x30) : 0;
    const uint32_t n = part ? rd32(part + 0x2C) : 0;
    if (!list || n > 64) return out;
    for (uint32_t i = 0; i < n; ++i) {
        const uint64_t one = rd64(list + i * 8ull), rec = one ? rd64(one + 0xE0) : 0;
        if (!rec || !readable(one + 0xF8, 4) || !readable(rec, 0x130)) return {};
        const uint8_t type = *reinterpret_cast<uint8_t*>(rec + 0x11D);
        float* const strong = reinterpret_cast<float*>(rec + 0x2C);
        if ((type != 1 && type != 2 && type != 4 && type != 32) || !std::isfinite(*strong)) return {};
        out.push_back(!own || (rd32(one + 0xF8) & 0x40) ? strong : nullptr);
    }
    return out;
}
bool darken(Dark* l) {  // true: it is dark now
    if (!guardOpen()) return false;
    for (const float* s : lightsOf(l->p, false)) l->was.push_back(*s);
    if (std::none_of(l->was.begin(), l->was.end(), [](float s) { return s > 0; })) return l->was.clear(), false;
    GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(l->p, 0.f);
    const std::vector<float*> now = lightsOf(l->p, true);
    return !now.empty() && now[0] && *now[0] == 0;
}
void lightUp(const Dark& l) {  // each light as it was. Not with the command: that gives all lights of a lamp the same strength, and a street lamp has 640 and more, not 1
    if (!guardOpen() || l.was.empty() || !exists(l.p)) return;
    const std::vector<float*> now = lightsOf(l.p, true);
    if (now.size() != l.was.size()) return;
    for (size_t i = 0; i < now.size(); ++i) if (now[i] && *now[i] == 0) *now[i] = l.was[i];  // made anew by the game, or given another strength since (the Light tool): it shines already
}
void farLights(bool off) {
    if (off == g_farShown) return;
    g_farShown = off;
    GRAPHICS::_DISABLE_FAR_ARTIFICIAL_LIGHTS(off ? TRUE : FALSE);
}
void KEROSENE_CALL lampsJob(void*) {  // needs a script thread: lists of things belong to one
    if (!guardOpen()) return;
    const uint32_t run = g_run;
    if (!usable() || !program()) { g_lampsUntil = GetTickCount64() + 60000; return; }
    if (!g_nearOff) {  // on again
        while (!g_lamps.empty() && guardOpen() && !g_nearOff && g_on && run == g_run) {
            for (int i = 0; i < 40 && !g_lamps.empty(); ++i) {
                lightUp(g_lamps.back());
                g_lamps.pop_back();
            }
            WAIT(0);
        }
    } else {
        const int box = VOLUME::_CREATE_VOLUME_BY_HASH(category("", "volbox"), at(PLAYER::PLAYER_PED_ID()), vec(0, 0, 0), vec(150, 150, 70));
        const int set = ITEMSET::CREATE_ITEMSET(TRUE);
        int found = 0, dimmed = 0;
        if (box && set) found = vh::invoke<int>(0xD0BFF476779E8E5Eull, box, set, 3);  // every object in it
        std::vector<Entity> all;
        for (int i = 0; i < found && i < 400; ++i) {
            const Entity e = MISC::_GET_OBJECT_FROM_INDEXED_ITEM(ITEMSET::GET_INDEXED_ITEM_IN_ITEMSET(i, set));
            if (e.valid()) all.push_back(e);
        }
        if (set) ITEMSET::DESTROY_ITEMSET(set);
        if (box) VOLUME::DELETE_VOLUME(box);
        for (size_t i = 0; i < all.size() && guardOpen() && g_nearOff && g_on && run == g_run; ++i) {
            if (i % 50 == 49) WAIT(0);
            if (!guardOpen() || !g_nearOff || !g_on || run != g_run) break;
            if (contains(g_lamps, all[i]) || !exists(all[i]) || g_lamps.size() >= 1500) continue;
            Dark l{all[i], {}};
            dimmed += darken(&l);
            g_lamps.push_back(std::move(l));
        }
        static int said = 0;
        if (++said <= 6) logf("outbreak: power cut: %d things near you, %d darkened", found, dimmed);
    }
    if (run == g_run && guardOpen()) g_lampsUntil = GetTickCount64() + (g_nearOff ? 2000 : 300);
}
void restorePower() {
    for (const Dark& l : g_lamps) lightUp(l);
    g_lamps.clear();
    g_farOff = g_nearOff = false;
    farLights(false);
    g_lampsUntil = 0;
}
void power(ULONGLONG now) {
    const int hour = CLOCK::GET_CLOCK_HOURS(), minute = hour * 60 + CLOCK::GET_CLOCK_MINUTES();
    g_dark = hour >= 19 || hour < 7;
    if (g_minute >= 0) {
        const int gone = (minute - g_minute + 1440) % 1440;
        if (gone < 780) {  // sleeping counts; a mission setting the clock back doesn't
            g_hours += double(gone) / 60. * kPaces[g_pace];
            if (g_dark) g_night += double(gone) / 60. * kPaces[g_pace];
        }
    }
    g_minute = minute;
    if (!g_blackouts) return;
    if (!g_powerGone && g_stage >= 2 && (g_hours >= 24. || (g_stage == kLast && g_night >= 4.))) {
        g_powerGone = true;
        g_farOff = g_nearOff = true;
        g_flicker = now + 1600;
        notify("Outbreak: the power is gone, for good this time");
        logf("outbreak: no more power, %.1f hours in", g_hours);
    }
    if (!g_powerGone && now >= g_powerNext) {
        static bool told = false;
        if (g_hours < 0.1) told = false;
        const bool may = g_stage >= 1 && g_dark;
        const bool farWas = g_farOff, nearWas = g_nearOff;
        const int bad = std::min(85, 25 + 12 * g_stage);  // of a hundred: it gets worse
        g_farOff = may && rnd(100) < bad;
        g_nearOff = may && rnd(100) < bad;
        if (farWas != g_farOff || nearWas != g_nearOff) {
            g_flicker = now + 1300;
            logf("outbreak: lights: city %s, near you %s", g_farOff ? "off" : "on", g_nearOff ? "off" : "on");
            if (!told && (g_farOff || g_nearOff)) { told = true; notify("Outbreak: the power is failing"); }
        }
        g_powerNext = now + (may ? 18000 + rnd(22000) : 4000);
    }
}
void lights(ULONGLONG now) {
    if (!g_blackouts && !g_farShown && g_lamps.empty()) return;
    bool off = g_farOff && g_blackouts;
    if (now < g_flicker) off = (now / 130) % 3 != 0;  // they flicker before they go
    farLights(off);
    if (now < g_lampsUntil || (!g_nearOff && g_lamps.empty())) return;
    g_lampsUntil = now + 15000;
    if (g_api->post_job(g_api->context, "Outbreak Lights", lampsJob, nullptr) != KEROSENE_OK) g_lampsUntil = now + 500;
}

// ---- The spread, on the map --------------------------------------------------------------------------------------------------
// See-through red circles, beginning where patient zero stood. They grow, and new ones start further out. They are marks of
// their own, so the police's area is drawn as ever and shows through.
struct Front { Vector3 at; float grow, most, shown; double since; int blip; };
std::vector<Front> g_fronts;
int g_map = 0;
const char* const kMapNames[] = {"Red", "Red, Outlined", "Crime Scene Style", "Off"};
int addCircle(const Vector3& v, float r) {
    const Hash style = category("", g_map == 1 ? "blip_style_heat_radius" : g_map == 2 ? "blip_style_crime_radius" : "blip_style_radius");
    const int b = MAP::BLIP_ADD_FOR_RADIUS(style, v, r, FALSE);
    if (b && g_map < 2) MAP::BLIP_ADD_MODIFIER(b, category("", "blip_modifier_cop_red"));
    return b;
}
void dropBlip(int& b) {
    if (!b) return;
    alignas(16) uint64_t cell[2] = {uint32_t(b), 0};  // it takes the address, and clears it
    HUD::REMOVE_BLIP(reinterpret_cast<Any>(cell));
    b = 0;
}
void clearMap() {
    for (Front& f : g_fronts) { dropBlip(f.blip); f.shown = 0; }
}
float reach(const Front& f) { return std::min(f.most, 45.f + f.grow * float(g_seconds - f.since)); }
void addFront(const Vector3& v, float grow, float most_, double since) { g_fronts.push_back({v, grow, most_, 0, since, 0}); }
void spread(const Vector3& c, ULONGLONG now) {
    static ULONGLONG next = 0;
    static double nextFront = 0;
    if (now < next) return;
    next = now + 700;
    if (g_seconds < 1) nextFront = 70;
    if (g_stage >= 1 && g_fronts.size() < 22) {
        const bool in = std::any_of(g_fronts.begin(), g_fronts.end(), [&](const Front& f) { return flat(f.at, c) < reach(f) + 60.f; });
        if (!in) addFront(c, 1.1f, 700.f, g_seconds - 90);  // it is here too: it has been for a while
        else if (g_seconds >= nextFront)
            for (int tries = 0; tries < 8; ++tries) {
                const Front& from = g_fronts[size_t(rnd(int(g_fronts.size())))];
                const float t = float(rnd(628)) / 100.f, r = reach(from) + 150.f + float(rnd(300 + int(std::min(g_seconds, 2000.))));
                const Vector3 v = vec(from.at.x + r * std::cos(t), from.at.y + r * std::sin(t), from.at.z);
                const float z = PATHFIND::GET_APPROX_HEIGHT_FOR_POINT(v.x, v.y);
                if (!std::isfinite(z) || z < 1.5f) continue;
                addFront(v, 0.6f + float(rnd(10)) / 10.f, 350.f + float(rnd(900)), g_seconds);
                nextFront = g_seconds + 45 + rnd(40);
                break;
            }
    }
    if (g_map >= 3 || g_fronts.empty()) return;
    static size_t k = 0;
    for (size_t i = 0; i < g_fronts.size(); ++i) {  // one a time
        Front& f = g_fronts[++k % g_fronts.size()];
        const float r = reach(f);
        if (f.blip && r - f.shown < std::max(6.f, f.shown * 0.04f)) continue;
        int old = f.blip;
        f.blip = addCircle(f.at, r);  // the new one first, so it doesn't blink
        f.shown = r;
        dropBlip(old);
        static bool said = false;
        if (!said) { said = true; logf("outbreak: the map mark is %d", f.blip); }
        return;
    }
}

// ---- The air ------------------------------------------------------------------------------------------------------------------
int g_hazeIndex = -1;
bool g_hazeOn = false, g_sirens = false;
void mood(ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now < next) return;
    next = now + 5000;
    const bool sirens = g_stage >= 1 && g_stage <= 4;
    if (sirens != g_sirens) {
        g_sirens = sirens;
        vh::invoke<void>(0x5228E1BFB8B1B049ull, sirens ? TRUE : FALSE);  // DISTANT_COP_CAR_SIRENS
    }
    if (g_stage >= 4 && g_smoke && !g_hazeOn && GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == -1) {  // only if nothing else uses it
        GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(int(category("", "module_weather_veryhazeyday")), 20.f);
        GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(1.f);
        g_hazeIndex = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
        g_hazeOn = true;
        logf("outbreak: haze over the city (%d)", g_hazeIndex);
    }
}
void clearHaze() {
    if (g_hazeOn && g_hazeIndex != -1 && GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == g_hazeIndex) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    g_hazeOn = false;
    g_hazeIndex = -1;
}

void beginCity(const Vector3& c) {
    g_hours = g_night = 0;
    g_minute = -1;
    g_powerNext = g_flicker = 0;
    g_powerGone = false;
    g_parked = 0;
    g_fronts.clear();
    addFront(c, 1.1f, 1100.f, 0);
}
void restoreCity() {
    for (Fx& f : g_fx) endFx(f);
    g_fx.clear();
    g_columns.clear();
    if (g_fxOk == 1) STREAMING::REMOVE_NAMED_PTFX_ASSET(kFxFile);
    for (const Vehicle& v : g_left) if (exists(v) && !contains(g_yours, v)) removeEntity(v, true);
    g_left.clear();
    g_quits.clear();  // their drivers are among the people that get calmed
    if (!g_farCars) {
        g_farCars = true;
        vh::invoke<void>(0x11563E280405C143ull);  // _CLEAR_FAR_DRAW_VEHICLES: as the game likes it
        vh::invoke<void>(0x2E0E737BE23808C2ull, FALSE);
    }
    restorePower();
    clearMap();
    g_fronts.clear();
    clearHaze();
    if (g_sirens) vh::invoke<void>(0x5228E1BFB8B1B049ull, FALSE);
    g_sirens = false;
    for (uint64_t k : kCarKeys) releaseModel(k);
}
void tidyCity(const Vector3& c) {
    for (size_t i = 0; i < g_left.size();) {
        const Vehicle v = g_left[i];
        const bool gone = !exists(v), yours = !gone && contains(g_yours, v);  // you took it: it's yours now
        if (gone || yours || (dist(at(v), c) > 190.f && removeEntity(v, true))) g_left.erase(g_left.begin() + i);
        else ++i;
    }
    g_parked = std::min(g_parked, int(g_left.size()) + 3);
}
