// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Panic: people who come running and screaming, drivers who lose their heads, and a wanted level for the dead themselves, with a
// police answer that grows with every star. Included by outbreak.h after the groups, inside its namespace.
//
// Your own stars are never touched by any of this. Everything made here is in one of the lists below; clearPanic() takes it away.

enum { CIVIL = 10, PANICCAR, PATROL };  // an order's role, on from those of outbreak.h
const uint64_t kCivil[] = {0x6F4A92E77592F563ull, 0x359C45C3DC9C9E9Cull, 0xD8AB84D6E479A62Aull, 0xBF16595F51750238ull, 0x7A6604249727B63Full, 0xF6D07DE836D2458Bull,
                           0xCB497456903293DEull, 0xDA38B803052ADE88ull, 0x1DAA0FB76A94FC2Cull, 0x2BCA866CE8670F3Eull};  // everyday people, men and women
constexpr int kCivils = int(sizeof(kCivil) / sizeof(kCivil[0]));
constexpr uint64_t kSquadCarKey = 0xBF0A70C52349C98Full, kVanKey = 0x0BB9FDEFC4BDE3DBull;                     // stanierg2, riot
constexpr uint32_t kSquadCarLook[] = {0x8BDE041Cu, 0x2CA274DEu, 0x7F8AE636u, 0xD75192A7u}, kVanLook = 0x0948AC66u;  // police presets: lightbar, siren, livery
constexpr uint64_t kTacticalKeys[] = {0xF3DE794C9BFD8990ull, 0xE30935864A8FDB5Aull};                              // light and heavy
bool g_extra = true;  // a menu setting

// ---- The wanted level of the dead -----------------------------------------------------------------------------------------------
struct Heat { int trouble, officers, cars, vans, gap; const char* said; };  // gap: seconds between cars
constexpr Heat kHeat[] = {
    {0, 0, 0, 0, 0, ""},
    {4, 4, 1, 0, 14, "Outbreak wanted level: 1 star. A patrol car is on its way"},
    {14, 8, 2, 0, 11, "Outbreak wanted level: 2 stars. More units are coming"},
    {32, 12, 3, 0, 8, "Outbreak wanted level: 3 stars. Police helicopter in the air"},
    {65, 16, 4, 1, 6, "Outbreak wanted level: 4 stars. Tactical teams are moving in"},
    {110, 18, 4, 2, 5, "Outbreak wanted level: 5 stars. They are calling in the army"},
};
int g_heat = 0;
ULONGLONG g_heatNext = 0;
void heat(ULONGLONG now) {
    if (g_stage == kLast) {  // nobody is left to answer
        if (g_heat) logf("outbreak: no more police");
        g_heat = 0;
        return;
    }
    if (now < g_heatNext || g_heat >= 5) return;
    const int trouble = g_turned + g_killed / 2 + int(g_seconds) / 15;
    if (trouble < kHeat[g_heat + 1].trouble && g_stage <= g_heat) return;
    ++g_heat;
    g_heatNext = now + 12000;  // a star at a time
    notify(kHeat[g_heat].said);
    logf("outbreak: wanted level %d (trouble %d)", g_heat, trouble);
}
int officersMost() { return g_stage == 5 ? kHeat[g_heat].officers / 2 : kHeat[g_heat].officers; }  // the last stand is the army's

// ---- What is out there -------------------------------------------------------------------------------------------------------------
struct Runner { Ped p; Vector3 to; ULONGLONG next, born; int legs; };
struct Fleer { Vehicle v; Ped d; ULONGLONG born, next, stuck; int step; };          // a car this made, with a driver out of their mind
struct Frantic { Vehicle v; Ped d; ULONGLONG next; int turns; };                     // the game's own drivers, the same way
struct Patrol { Vehicle v; std::vector<Ped> men; Vector3 to; ULONGLONG born, next, stuck; int step; bool van; };  // step 0 driving, 1 everybody out
std::vector<Runner> g_runners;
std::vector<Fleer> g_fleers;
std::vector<Frantic> g_frantic;
std::vector<Patrol> g_patrols;
std::vector<int> g_shocks;  // the game's own word for "something terrible is going on here"
ULONGLONG g_shockUntil = 0;
int g_runWay = 0, g_ran = 0, g_stood = 0, g_screams = 0;
bool panicHas(const Entity& e) {  // not to be taken for a mission's, and left alone by the rest
    for (const Fleer& f : g_fleers) if (f.v == e || f.d == e) return true;
    for (const Patrol& p : g_patrols) if (p.v == e) return true;
    return false;
}
bool isRunner(const Entity& e) {
    for (const Runner& r : g_runners) if (r.p == e) return true;
    return false;
}
bool onPatrol(const Entity& e) {  // still in the car
    for (const Patrol& p : g_patrols) if (p.step == 0 && contains(p.men, e)) return true;
    return false;
}
const Zombie* deadNear(const Vector3& v, float r) {
    const Zombie* best = nullptr;
    for (const Zombie& z : g_zombies) {
        const float d = dist(z.at, v);
        if (d < r) { r = d; best = &z; }
    }
    return best;
}
bool roadAt(const Vector3& probe, Vector3* out) {
    alignas(16) float pos[4] = {}, hdg[4] = {};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE)) return false;
    if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) return false;
    *out = vec(pos[0], pos[1], pos[2]);
    return true;
}

// ---- Screams -----------------------------------------------------------------------------------------------------------------------
// The game takes 0 to 13 here and ignores the rest; the cries of panic are among 3 to 8, so it goes through those.
void scream(const Ped& p) {
    static const int kCries[] = {7, 6, 5, 7, 6, 3, 4, 8};
    static int turn_ = 0;
    AUDIO::PLAY_PAIN(p, kCries[++turn_ % 8], 0.f, FALSE, FALSE);
    if (++g_screams == 1) logf("outbreak: the first scream");
}
void screams(const Vector3& c, ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now < next || g_stage == kLast) return;
    next = now + 1300 / (g_stage + 1) + rnd(500);
    const Person* pick = nullptr;
    int seen = 0;
    for (const Person& q : g_people) {
        if (q.ally || q.cop || dist(q.at, c) > 55.f || !exists(q.p) || contains(g_bitten, q.p) || contains(g_zombies, q.p)) continue;
        const Changed* x = changed(q.p);
        if ((!x || x->what != RUNNING) && !isRunner(q.p)) continue;
        if (rnd(++seen) == 0) pick = &q;
    }
    if (pick && !down(pick->p)) scream(pick->p);
}
// The game's own panic: whoever hears of it reacts the way the game has them react, voice and all.
void shock(const Vector3& c, ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now >= g_shockUntil) {
        for (int id : g_shocks) EVENT::REMOVE_SHOCKING_EVENT(id);
        g_shocks.clear();
    }
    if (now < next || g_zombies.empty() || g_stage == kLast) return;
    next = now + 6000;
    const Zombie& z = g_zombies[size_t(rnd(int(g_zombies.size())))];
    if (dist(z.at, c) > 90.f || nearStory(z.at, 30.f)) { next = now + 1500; return; }
    alignas(16) uint8_t block[0xA0] = {};
    auto f32 = [&](int o, float v) { memcpy(block + o, &v, 4); };
    auto i32 = [&](int o, int v) { memcpy(block + o, &v, 4); };
    i32(0, rnd(3) ? 215 : 159);  // a stampede, or an explosion: their numbers in this build
    f32(0x30, z.at.x); f32(0x34, z.at.y); f32(0x38, z.at.z);
    for (int o = 0x50; o <= 0x70; o += 4) f32(o, -1.f);
    f32(0x74, 180.f);
    i32(0x78, -1); i32(0x7C, -1);
    f32(0x90, -1.f);
    const int id = EVENT::_CREATE_SHOCKING_EVENT(reinterpret_cast<Any>(block));
    static bool told = false;
    if (!told) { told = true; logf("outbreak: the game's own panic signal: %d", id); }
    if (id <= 0) { next = now + 60000; return; }
    g_shocks.push_back(id);
    g_shockUntil = now + 4500;
}

// ---- People who come running ------------------------------------------------------------------------------------------------------
void runTo(const Ped& p, const Vector3& to) {
    if (g_runWay == 0) TASK::TASK_GO_TO_COORD_ANY_MEANS(p, to, 3.f, Entity{}, FALSE, 786603, -1.f);
    else {  // the way the zombies are known to walk: to a place seen from somebody; here, from you
        const Ped me = PLAYER::PLAYER_PED_ID();
        const Vector3 c = at(me);
        const float h = ENTITY::GET_ENTITY_HEADING(me), dx = to.x - c.x, dy = to.y - c.y;
        TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(p, me, vec(dx * std::cos(h) + dy * std::sin(h), -dx * std::sin(h) + dy * std::cos(h), 0), 3.f, -1, 2.f, TRUE, FALSE, FALSE, FALSE, FALSE);
    }
}
// Somewhere else, away from the nearest of them.
Vector3 elsewhere(const Vector3& p) {
    const Zombie* z = deadNear(p, 70.f);
    float t = float(rnd(628)) / 100.f;
    if (z) t = std::atan2(p.y - z->at.y, p.x - z->at.x) + float(rnd(160) - 80) / 100.f;
    Vector3 to = vec(p.x + 50.f * std::cos(t), p.y + 50.f * std::sin(t), p.z);
    roadAt(to, &to);
    to.x += float(rnd(12) - 6);
    to.y += float(rnd(12) - 6);
    return to;
}
void bringRunners(const Vector3& c, bool arriving, ULONGLONG now) {
    static const int kRunners[kStageCount] = {3, 10, 14, 16, 13, 7, 0};
    static ULONGLONG next = 0;
    int coming_ = 0;
    for (const Order& o : g_orders) coming_ += o.role == CIVIL;
    const int most_ = int(float(kRunners[g_stage]) * kMosts[g_most]);
    if (!g_extra || now < next || g_seconds < 8 || int(g_runners.size()) + coming_ + 2 > most_ || g_orders.size() >= 5) return;
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, 35.f, 80.f, arriving, &v, &head)) return;
    next = now + (arriving ? 1200 : 5000);
    const float d = std::max(1.f, flat(v, c)), x = (c.x - v.x) / d, y = (c.y - v.y) / d, side = rnd(2) ? 1.f : -1.f;
    const int n = std::min(most_ - int(g_runners.size()) - coming_, 3 + rnd(2));
    for (int i = 0; i < n; ++i) {  // past you, not through you, so you see them come
        Order o = {};
        o.role = CIVIL;
        o.key = kCivil[rnd(kCivils)];
        o.at = vec(v.x + float(rnd(50) - 25) / 10.f, v.y + float(rnd(50) - 25) / 10.f, v.z);
        o.heading = std::atan2(-x, y);
        const float off = side * (7.f + float(rnd(9)));
        o.aim = vec(c.x + x * 35.f - y * off, c.y + y * 35.f + x * off, c.z);
        g_orders.push_back(o);
    }
}
void tendRunners(const Vector3& c, ULONGLONG now) {
    int budget = 3;
    for (size_t i = 0; i < g_runners.size() && budget > 0; ++i) {
        Runner& r = g_runners[i];
        if (now < r.next) continue;
        --budget;
        auto drop = [&] { g_runners.erase(g_runners.begin() + i); };
        if (!exists(r.p)) return drop();
        if (contains(g_zombies, r.p) || contains(g_bodies, r.p)) return drop();  // one of those now
        if (contains(g_bitten, r.p)) { r.next = now + 3000; continue; }
        if (down(r.p)) { g_bodies.push_back(r.p); return drop(); }
        const Vector3 p = at(r.p);
        const float d = dist(p, c);
        if (d > 135.f || (d > 55.f && now - r.born > 25000 && !ENTITY::IS_ENTITY_ON_SCREEN(r.p))) {  // room for others
            if (!removeEntity(r.p)) g_bodies.push_back(r.p);
            return drop();
        }
        r.next = now + 2200 + rnd(1400);
        if (PED::IS_PED_IN_ANY_VEHICLE(r.p, TRUE, TRUE, TRUE)) {  // rides along with one who flees, until that comes to an end
            const Vehicle in = PED::GET_VEHICLE_PED_IS_USING(r.p, FALSE);
            if (!exists(in) || ENTITY::GET_ENTITY_SPEED(in) < 1.f) TASK::TASK_LEAVE_ANY_VEHICLE(r.p, 0, 256);
            continue;
        }
        if (PED::IS_PED_RAGDOLL(r.p) || TASK::IS_PED_GETTING_UP(r.p)) continue;
        const bool slow = ENTITY::GET_ENTITY_SPEED(r.p) < 0.8f;
        if (r.legs && slow && flat(p, r.to) > 8.f) {
            if (++g_stood == 6 && !g_ran && g_runWay == 0) {
                g_runWay = 1;
                logf("outbreak: they don't run the first way, trying the zombies' way");
            }
        } else if (r.legs && !slow && ++g_ran == 1) logf("outbreak: people run (way %d)", g_runWay);
        const Zombie* z = deadNear(p, 16.f);
        if (z && rnd(9) == 0) { knockFor(r.p, 700, 1500); scream(r.p); continue; }  // stumbles
        if (!slow && !z && flat(p, r.to) > 8.f) continue;
        if (r.legs) r.to = elsewhere(p);
        ++r.legs;
        runTo(r.p, r.to);
    }
}

// ---- Drivers who lose their heads -------------------------------------------------------------------------------------------------
constexpr uint64_t kHorn = 0x73018455AC002583ull;  // _PLAY_VEHICLE_HORN_FOR_DURATION
void race(const Ped& d, const Vehicle& v, float speed) {
    PED::SET_DRIVER_ABILITY(d, 0.2f);
    PED::SET_DRIVER_AGGRESSIVENESS(d, 1.f);
    TASK::TASK_VEHICLE_DRIVE_WANDER(d, v, speed, 786468, FALSE);  // through the lights, round whatever is in the way
}
// The cars of the game itself.
void panicDrive(const Vector3& c, ULONGLONG now) {
    static const int kFrantic[kStageCount] = {0, 6, 9, 10, 8, 4, 0};
    static ULONGLONG next = 0;
    for (size_t i = 0; i < g_frantic.size(); ++i) {
        Frantic& f = g_frantic[i];
        if (now < f.next) continue;
        if (!exists(f.v) || !exists(f.d) || down(f.d) || contains(g_yours, f.v) || contains(g_left, f.v) || contains(g_bitten, f.d) ||
            !(Entity(PED::GET_VEHICLE_PED_IS_USING(f.d, FALSE)) == f.v) || dist(at(f.v), c) > 160.f || std::any_of(g_quits.begin(), g_quits.end(), [&](const Quit& q) { return q.v == f.v; })) {
            g_frantic.erase(g_frantic.begin() + i);
            return;
        }
        if (++f.turns % 2 && rnd(100) < 45 && ENTITY::GET_ENTITY_SPEED(f.v) > 7.f) {  // jerks at the wheel
            TASK::TASK_VEHICLE_TEMP_ACTION(f.d, f.v, rnd(2) ? 7 : 8, 350 + rnd(350));
            f.next = now + 750;
        } else {
            race(f.d, f.v, 22.f + float(rnd(14)));
            f.next = now + 3500 + rnd(3000);
        }
        if (rnd(2)) vh::invoke<void>(kHorn, f.v, 700 + rnd(2200));
        return;
    }
    if (now < next || int(g_frantic.size()) >= kFrantic[g_stage] || g_changed.size() >= 80) return;
    next = now + 500;
    for (const Car& k : g_cars) {
        const float d = dist(k.at, c);
        if (!k.used || d < 9.f || !exists(k.v) || contains(g_yours, k.v) || contains(g_left, k.v) || nearStory(k.at, 15.f)) continue;
        if (g_stage < 2 && !deadNear(k.at, 70.f)) continue;
        const Ped who = VEHICLE::GET_PED_IN_VEHICLE_SEAT(k.v, -1);
        if (std::any_of(g_frantic.begin(), g_frantic.end(), [&](const Frantic& f) { return f.d == who; }) || std::any_of(g_quits.begin(), g_quits.end(), [&](const Quit& q) { return q.v == k.v; })) continue;
        if (std::none_of(g_people.begin(), g_people.end(), [&](const Person& p) { return p.p == who && !p.ally && !p.cop; })) continue;
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(who, TRUE);
        if (Changed* x = changed(who)) x->next = now + 14000;
        else g_changed.push_back({who, RUNNING, now + 14000, false});
        g_frantic.push_back({k.v, who, now + 3000, 0});
        race(who, k.v, 24.f + float(rnd(12)));
        vh::invoke<void>(kHorn, k.v, 900 + rnd(2000));
        static int said = 0;
        if (++said <= 5) logf("outbreak: a driver panics, %.0f m away", d);
        return;
    }
}
// And more of them, from round the corner.
void bringFleers(const Vector3& c, bool arriving, ULONGLONG now) {
    static const int kFleers[kStageCount] = {0, 2, 4, 5, 4, 1, 0};
    static ULONGLONG next = 0;
    int coming_ = 0;
    for (const Order& o : g_orders) coming_ += o.role == PANICCAR;
    if (!g_extra || now < next || int(g_fleers.size()) + coming_ >= kFleers[g_stage] || g_orders.size() >= 5 || nearStory(c, 25.f)) return;
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, 70.f, 125.f, arriving, &v, &head)) return;
    for (const Car& o : g_cars) if (flat(o.at, v) < 8.f) return;
    for (const Vehicle& o : g_left) if (exists(o) && flat(at(o), v) < 8.f) return;
    next = now + 3500 + rnd(3000);
    const float d = std::max(1.f, flat(v, c));
    Order o = {};
    o.role = PANICCAR;
    o.key = kCarKeys[rnd(6)];
    o.at = v;
    o.heading = head;
    o.aim = vec(c.x + (c.x - v.x) / d * 150.f, c.y + (c.y - v.y) / d * 150.f, c.z);
    g_orders.push_back(o);
}
void dropFleer(Fleer& f) {
    if (exists(f.d) && !removeEntity(f.d)) g_bodies.push_back(f.d);
    if (exists(f.v) && !contains(g_yours, f.v)) removeEntity(f.v, true);
}
void tendFleers(const Vector3& c, ULONGLONG now) {
    for (size_t i = 0; i < g_fleers.size(); ++i) {
        Fleer& f = g_fleers[i];
        if (now < f.next) continue;
        f.next = now + 1500 + rnd(1500);
        const bool car = exists(f.v);
        const float d = car ? dist(at(f.v), c) : 999.f;
        if (!car || contains(g_yours, f.v) || d > 185.f || (d > 80.f && now - f.born > 45000 && !ENTITY::IS_ENTITY_ON_SCREEN(f.v))) {
            dropFleer(f);
            g_fleers.erase(g_fleers.begin() + i);
            return;
        }
        const bool slow = ENTITY::GET_ENTITY_SPEED(f.v) < 1.f;
        if (!slow) f.stuck = 0;
        else if (!f.stuck) f.stuck = now;
        if (!exists(f.d) || down(f.d) || (f.stuck && now - f.stuck > 4000)) {  // crashed, or it won't go on: out, and on foot
            if (exists(f.d) && !down(f.d)) {
                TASK::TASK_LEAVE_ANY_VEHICLE(f.d, 0, 256);
                scream(f.d);
                g_runners.push_back({f.d, at(f.v), now + 2200, now, 0});
            } else if (exists(f.d)) g_bodies.push_back(f.d);
            g_left.push_back(f.v);
            logf("outbreak: a car that fled is left behind, %.0f m away", d);
            g_fleers.erase(g_fleers.begin() + i);
            return;
        }
        ++f.step;
        if (f.step % 3 == 1 && rnd(3) == 0 && !slow) TASK::TASK_VEHICLE_TEMP_ACTION(f.d, f.v, rnd(2) ? 7 : 8, 400);
        else if (f.step % 3 == 2) race(f.d, f.v, 26.f + float(rnd(12)));
        if (rnd(2)) vh::invoke<void>(kHorn, f.v, 600 + rnd(2000));
        return;
    }
}

// ---- The police --------------------------------------------------------------------------------------------------------------------
void enlist(const Ped& p) {
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
    LAW::_SET_PED_LAW_BEHAVIOUR(p, 0);             // ours to direct: they don't come for you
    PED::SET_PED_COMBAT_ATTRIBUTES(p, 13, FALSE);  // no arrests
    PED::SET_PED_COMBAT_ATTRIBUTES(p, 43, TRUE);
    PED::SET_PED_ACCURACY(p, 22);                  // there are many of them now: the dead must stand a chance
    WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(p, category("", "loadout_cheat_basic_weapons"), category("", "loadout"));
    g_police.push_back(p);
}
void sirens(const Vehicle& v) {
    VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, FALSE);
    vh::invoke<void>(0x4691430DE010F97Cull, v, TRUE);        // SET_SIREN_WITH_NO_DRIVER: goes on when they are out
    vh::invoke<void>(0x313396396BBC68B5ull, v, TRUE);        // _SET_VEHICLE_AI_CAN_USE_SIREN
    vh::invoke<void>(0xBF8DB1700AE93DC1ull, v, TRUE);        // SET_VEHICLE_SIREN
    vh::invoke<void>(0x23E82748BCEE97B8ull, v, 5, 0, 0);     // _SET_EMERGENCY_VEHICLE_SIREN_STATE, as the game's scripts do
}
void bringPatrol(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG next = 0;
    const Heat& h = kHeat[g_heat];
    int cars = 0, vans = 0;
    for (const Patrol& p : g_patrols)  // one that nobody is left of doesn't count
        if (p.step == 0 || std::any_of(p.men.begin(), p.men.end(), [](const Ped& m) { return exists(m) && !down(m); })) (p.van ? vans : cars) += 1;
    for (const Order& o : g_orders) if (o.role == PATROL) (o.squad ? vans : cars) += 1;
    const bool van = vans < h.vans, car = cars < h.cars;
    if (!g_extra || now < next || !(van || car) || g_patrols.size() >= 9 || g_zombies.empty() || int(g_police.size()) + 2 > officersMost() || g_orders.size() >= 5) return;
    Vector3 v, to;
    float head = 0;
    if (!roadSpot(c, 85.f, 120.f, arriving, &v, &head)) return;
    for (const Car& o : g_cars) if (flat(o.at, v) < 8.f) return;
    for (const Vehicle& o : g_left) if (exists(o) && flat(at(o), v) < 8.f) return;
    const Zombie* z = deadNear(c, 70.f);
    if (!roadAt(z && flat(z->at, c) > 16.f ? z->at : vec(c.x + (v.x > c.x ? 24.f : -24.f), c.y + (v.y > c.y ? 18.f : -18.f), c.z), &to) || flat(to, c) < 11.f) return;
    next = now + ULONGLONG(h.gap) * 1000 + rnd(3000);
    Order o = {};
    o.role = PATROL;
    o.squad = van && (!car || rnd(2));  // 1: the van
    o.key = o.squad ? kVanKey : kSquadCarKey;
    o.at = v;
    o.heading = head;
    o.aim = to;
    g_orders.push_back(o);
}
void tendPatrols(const Vector3& c, ULONGLONG now) {
    for (size_t i = 0; i < g_patrols.size(); ++i) {
        Patrol& p = g_patrols[i];
        if (now < p.next) continue;
        p.next = now + 800;
        const bool car = exists(p.v);
        const float d = car ? dist(at(p.v), c) : 999.f;
        int up = 0;
        for (const Ped& m : p.men) up += exists(m) && !down(m);
        if (!car || contains(g_yours, p.v) || d > 190.f || (p.step && !up && d > 45.f && !ENTITY::IS_ENTITY_ON_SCREEN(p.v))) {
            if (p.step == 0) for (const Ped& m : p.men) if (exists(m) && !contains(g_zombies, m)) removeEntity(m);  // the rest are officers like any other
            if (car && !contains(g_yours, p.v)) removeEntity(p.v, true);
            g_patrols.erase(g_patrols.begin() + i);
            return;
        }
        if (p.step) continue;
        const float left = flat(at(p.v), p.to);
        if (ENTITY::GET_ENTITY_SPEED(p.v) > 1.f) p.stuck = 0;
        else if (!p.stuck) p.stuck = now;
        static int said = 0;
        if (now - p.born > 2500 && said < 4) {
            ++said;
            logf("outbreak: police on the way: %.0f m to go, %.1f m/s, siren %s", left, ENTITY::GET_ENTITY_SPEED(p.v), VEHICLE::IS_VEHICLE_SIREN_ON(p.v) ? "on" : "off");
        }
        if (up && left > 18.f && !deadNear(at(p.v), 13.f) && now - p.born < 35000 && !(p.stuck && now - p.stuck > 5000)) continue;
        p.step = 1;
        for (const Ped& m : p.men) if (exists(m) && !down(m)) TASK::TASK_LEAVE_ANY_VEHICLE(m, 0, 256);
        logf("outbreak: police here, %.0f m away (%d officers)", d, up);
        return;
    }
}

// ---- Made in the job ---------------------------------------------------------------------------------------------------------------
void makePanic(const Order& o, uint32_t run) {
    auto current = [&] { return guardOpen() && g_on && run == g_run && !g_held; };
    if (!guardOpen()) return;
    const char* why = "the model didn't load";
    Entity e;
    std::vector<Ped> men;
    const bool car = o.role != CIVIL;
    bool ok = loadModel(o.key, car) && current();
    if (ok) {
        Vector3 v = o.at;
        if (ground(&v)) v.z += car ? 0.6f : 1.f;
        ok = make(car, o.key, v, o.heading, &e, &why);
    }
    if (ok) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
        ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    }
    if (ok && car) {
        if (o.role == PATROL) {  // a plain car until it gets its police look
            vh::invoke<void>(0x6641A3E95C5A9BCFull, e, uint64_t(o.squad ? kVanLook : kSquadCarLook[rnd(4)]));
            WAIT(60);
            if (!guardOpen()) return;
        }
        const int seats = o.role == PANICCAR ? 1 + rnd(2) : o.squad ? 4 : 2;
        for (int i = 0; i < seats && ok; ++i) {
            if (!guardOpen()) return;
            const uint64_t k = o.role == PANICCAR ? kCivil[rnd(kCivils)] : o.squad || g_heat >= 5 ? kTacticalKeys[rnd(2)] : kPoliceKeys[rnd(4)];
            Ped p;
            if (!current() || !loadModel(k) || !current() || !make(false, k, o.at, o.heading, &p, &why)) { ok = i > 0 && current(); break; }
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
            ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
            PED::SET_PED_INTO_VEHICLE(p, e, i - 1);
            men.push_back(p);
            WAIT(20);
            if (!guardOpen()) return;
        }
    }
    if (!ok || !current()) {
        if (!guardOpen()) return;
        if (!ok && g_on && run == g_run) logf("outbreak: no %s: %s", o.role == CIVIL ? "runner" : o.role == PATROL ? "patrol" : "fleeing car", why);
        for (const Ped& p : men) removeEntity(p);
        removeEntity(e, car);
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (!car) {
        const Ped p = e;
        LAW::_SET_PED_LAW_BEHAVIOUR(p, 0);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
        PED::SET_PED_KEEP_TASK(p, TRUE);
        g_runners.push_back({p, o.aim, now + 2200, now, 1});
        runTo(p, o.aim);
        return;
    }
    const Vehicle v = e;
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(men[0], TRUE);
    PED::SET_PED_KEEP_TASK(men[0], TRUE);
    if (o.role == PANICCAR) {
        if (men.size() > 1) { g_runners.push_back({men[1], o.aim, now + 20000, now, 0}); }  // whoever rides along gets out on foot later
        g_fleers.push_back({v, men[0], now, now + 4000, 0, 0});
        TASK::TASK_VEHICLE_MISSION_COORS_TARGET(men[0], v, o.aim, 4, 27.f, 786468, 15.f, 20.f, TRUE);
        logf("outbreak: a car comes fleeing, %.0f m away", flat(o.at, at(PLAYER::PLAYER_PED_ID())));
        return;
    }
    sirens(v);
    for (const Ped& p : men) enlist(p);
    g_patrols.push_back({v, men, o.aim, now, now + 1500, 0, 0, o.squad != 0});
    PED::SET_DRIVER_ABILITY(men[0], 1.f);
    TASK::TASK_VEHICLE_MISSION_COORS_TARGET(men[0], v, o.aim, 4, 25.f, 786468, 10.f, 20.f, TRUE);
    logf("outbreak: a police %s comes, %zu in it, wanted level %d", o.squad ? "van" : "car", men.size(), g_heat);
}
// ---- And gone again ------------------------------------------------------------------------------------------------------------------
void clearMoving() {  // whatever runs or drives about: at the end, and for a cutscene
    for (Runner& r : g_runners)
        if (exists(r.p) && !contains(g_zombies, r.p) && !contains(g_bitten, r.p) && !removeEntity(r.p)) g_bodies.push_back(r.p);
    g_runners.clear();
    for (Fleer& f : g_fleers) dropFleer(f);
    g_fleers.clear();
    for (const Patrol& p : g_patrols)
        if (p.step == 0) {
            for (const Ped& m : p.men) if (exists(m) && !contains(g_zombies, m)) removeEntity(m);
            if (!contains(g_yours, p.v)) removeEntity(p.v, true);
        }
    g_patrols.erase(std::remove_if(g_patrols.begin(), g_patrols.end(), [](const Patrol& p) { return p.step == 0; }), g_patrols.end());
    for (int id : g_shocks) EVENT::REMOVE_SHOCKING_EVENT(id);
    g_shocks.clear();
}
void clearPanic() {
    for (Runner& r : g_runners) if (exists(r.p) && contains(g_bitten, r.p) && !removeEntity(r.p)) g_bodies.push_back(r.p);
    clearMoving();
    for (const Patrol& p : g_patrols) if (exists(p.v) && !contains(g_yours, p.v)) removeEntity(p.v, true);
    g_patrols.clear();
    for (const Frantic& f : g_frantic)  // the game's own drivers: on at an ordinary speed
        if (exists(f.d) && exists(f.v) && !down(f.d) && Entity(PED::GET_VEHICLE_PED_IS_USING(f.d, FALSE)) == f.v) {
            PED::SET_DRIVER_ABILITY(f.d, 1.f);
            PED::SET_DRIVER_AGGRESSIVENESS(f.d, 0.f);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(f.d, FALSE);
            TASK::TASK_VEHICLE_DRIVE_WANDER(f.d, f.v, 13.f, 786603, FALSE);
            for (size_t i = 0; i < g_changed.size(); ++i)
                if (g_changed[i].p == f.d && !g_changed[i].armed) { g_changed.erase(g_changed.begin() + i); break; }
        }
    g_frantic.clear();
    for (uint64_t k : kCivil) releaseModel(k);
    for (uint64_t k : {kSquadCarKey, kVanKey, kTacticalKeys[0], kTacticalKeys[1]}) releaseModel(k);
    for (uint64_t k : kPoliceKeys) releaseModel(k);  // patrols made in makePanic and bringPolice
    if (g_screams) logf("outbreak: %d screams, people ran %d times and stood %d, wanted level %d", g_screams, g_ran, g_stood, g_heat);
    g_heat = 0;
}
void beginPanic() {
    g_heat = g_screams = g_ran = g_stood = 0;
    g_heatNext = 0;
}
