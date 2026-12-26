// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Others who are still alive: armed groups that join you or go for you, and the army with its tanks. Included by outbreak.h
// after the zombies, inside its namespace.
//
// Friends take your relationship group, as Kerosene's bodyguards do, so nobody of them or of yours turns on another. Police
// models can't be friends (they go for you), so the soldiers here are the navy's and the coast guard's.

enum { FRIENDS, BANDITS, ARMY, RAIDERS };  // the last: an army that has gone its own way
struct Man { Ped p; ULONGLONG order = 0, since = 0, hurt = 0; Entity foe; int did = 0, seat = -9; Vehicle in; int blip = 0; bool crew = false; };
enum { NOTHING, WALKING, FIGHTING, BOARDING, RIDING, DRIVING };
struct Squad { int id, kind, want; bool joined, tank; Vector3 at; Vehicle car; ULONGLONG born, next, shot, carAsked; std::vector<Man> men; };
extern int g_heat;  // panic.h
std::vector<Squad> g_squads;
std::vector<Vehicle> g_rides;  // cars they use, the tanks among them
int g_squadIds = 0, g_squadSize = 1;
bool g_groups = true;
const uint64_t kFolk[] = {0x042B52BF761BDE7Full, 0xDC7B96063B7DE949ull, 0xD224E0DA84676162ull, 0xBD1DF3B1DC9F99DFull, 0xAB10E1B5A2C138C2ull};  // hunters and country people, men and women
const uint64_t kTroops[] = {0x3FDCA8BFD9F800AEull, 0xBE4BEFBBA7BE8A4Dull};  // navy combat, coast guard tactical
constexpr uint64_t kTankKey = 0x833F7939ECB6A4E3ull, kTruckKey = 0x4F973E5E23201EB3ull;  // rhino, patriot3
constexpr int kSquadEvery[kStageCount] = {0, 0, 100, 85, 75, 60, 80};  // seconds between groups; 0 none yet
ULONGLONG g_nextSquad = 0;
bool foeKind(int kind) { return kind == BANDITS || kind == RAIDERS; }
bool squadHas(const Entity& e) {
    if (contains(g_rides, e)) return true;
    for (const Squad& s : g_squads) for (const Man& m : s.men) if (m.p == e) return true;
    return false;
}
Squad* squadOf(int id) {
    for (Squad& s : g_squads) if (s.id == id) return &s;
    return nullptr;
}
int friends() {
    int n = 0;
    for (const Squad& s : g_squads) if (s.kind == FRIENDS) n += std::max(int(s.men.size()), s.want);
    return n;
}
void dropRide(const Vehicle& v) {
    g_rides.erase(std::remove(g_rides.begin(), g_rides.end(), v), g_rides.end());
    if (exists(v) && !contains(g_yours, v)) removeEntity(v, true);
}
void disband(Squad& s) {
    for (Man& m : s.men) {
        dropBlip(m.blip);
        if (!removeEntity(m.p)) g_bodies.push_back(m.p);
    }
    s.men.clear();
    if (s.car.valid()) dropRide(s.car);
    s.car = Vehicle{};
}
void clearSquads() {
    for (Squad& s : g_squads) disband(s);
    g_squads.clear();
    for (const Vehicle& v : std::vector<Vehicle>(g_rides)) dropRide(v);
    g_rides.clear();
    for (uint64_t k : kFolk) releaseModel(k);
    for (uint64_t k : {kTroops[0], kTroops[1], kTankKey, kTruckKey}) releaseModel(k);
}
void addToLook(const Vector3& c) {  // the dead go for them as well
    for (const Squad& s : g_squads)
        for (const Man& m : s.men)
            if (exists(m.p) && !down(m.p)) {
                const Vector3 p = at(m.p);
                if (dist(p, c) < 110.f) g_people.push_back({m.p, p, false, m.crew || PED::IS_PED_IN_ANY_VEHICLE(m.p, TRUE, TRUE, TRUE) != FALSE, true});
            }
}
void arm(const Ped& p, int kind) {
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
    LAW::_SET_PED_LAW_BEHAVIOUR(p, 0);
    const bool troops = kind == ARMY || kind == RAIDERS;
    const int health = kind == FRIENDS ? 420 : troops ? 300 : 220;
    ENTITY::SET_ENTITY_MAX_HEALTH(p, health);
    ENTITY::SET_ENTITY_HEALTH(p, health, Ped{}, FALSE, FALSE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
    PED::SET_PED_KEEP_TASK(p, TRUE);
    for (int on : {7, 23, 43}) PED::SET_PED_COMBAT_ATTRIBUTES(p, on, TRUE);
    for (int off : {8, 13, 15}) PED::SET_PED_COMBAT_ATTRIBUTES(p, off, FALSE);
    PED::SET_PED_ACCURACY(p, kind == BANDITS ? 12 : kind == RAIDERS ? 15 : troops ? 45 : 35);  // against you they aren't marksmen
    WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(p, category("", "loadout_cheat_basic_weapons"), category("", "loadout"));
    if (!foeKind(kind)) PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, PED::GET_PED_RELATIONSHIP_GROUP_HASH(PLAYER::PLAYER_PED_ID()));
}
void order1(int role, uint64_t key, const Vector3& where, float head, int squad) { orderOther(role, key, where, head, squad); }
// A new group, on a road near you but out of sight.
void bringSquad(const Vector3& c, ULONGLONG now) {
    const int every = kSquadEvery[g_stage];
    if (!g_groups || !every) { g_nextSquad = 0; return; }
    if (!g_nextSquad) g_nextSquad = now + 8000;
    if (now < g_nextSquad || g_squads.size() >= 4 || g_orders.size() >= 4) return;
    int hostile = 0, army = 0, tanks = 0;
    for (const Squad& s : g_squads) { hostile += foeKind(s.kind); army += s.kind >= ARMY; tanks += s.tank; }
    static uint32_t told = 0;
    static bool first = true;
    if (told != g_run) { told = g_run; first = true; }
    const int dice = rnd(100), soldiers = g_stage < 4 ? (g_heat >= 5 ? 35 : 0) : g_stage == 4 ? 35 : g_stage == 5 ? 65 : 15;
    int kind = dice < soldiers ? (rnd(100) < 65 ? ARMY : RAIDERS) : rnd(100) < 55 ? FRIENDS : BANDITS;
    if (first) kind = FRIENDS;  // the first ones mean well
    if (kind == FRIENDS && friends() >= 5) kind = BANDITS;
    if (foeKind(kind) && (hostile || !g_you)) kind = g_stage >= 4 && army < 2 ? ARMY : FRIENDS;
    if (kind == FRIENDS && friends() >= 5) { g_nextSquad = now + 20000; return; }
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, kind == FRIENDS ? 38.f : 55.f, kind == FRIENDS ? 75.f : 100.f, false, &v, &head)) return;  // another try next time
    first = false;
    g_nextSquad = now + ULONGLONG(every) * 1000 + rnd(every * 400);
    Squad s = {};
    s.id = ++g_squadIds;
    s.kind = kind;
    s.at = v;
    s.born = now;
    s.tank = kind >= ARMY && tanks < 2 && rnd(100) < (g_stage == 5 ? 80 : 40);
    s.want = 3 + rnd(2);
    g_squads.push_back(s);
    if (s.tank) order1(TANK, kTankKey, v, head, s.id);
    for (int i = 0; i < s.want; ++i) {
        const float a = float(i) * 1.7f, r = s.tank ? 4.8f : 1.6f;
        order1(MAN, kind >= ARMY ? kTroops[rnd(2)] : kFolk[rnd(5)], vec(v.x + r * std::cos(a), v.y + r * std::sin(a), v.z), head, s.id);
    }
    logf("outbreak: a group is coming: %s%s, %d strong, %.0f m away", kind == FRIENDS ? "survivors" : kind == BANDITS ? "bandits" : kind == ARMY ? "army" : "army gone wild", s.tank ? " with a tank" : "", s.want, flat(v, c));
}
// One of the things ordered above, or a car left behind. Worker fiber.
void makeOther(const Order& o, uint32_t run) {
    if (!guardOpen()) return;
    const bool car = o.role != MAN;
    auto current = [&] { return guardOpen() && g_on && run == g_run && (o.role == LEFTCAR || squadOf(o.squad)); };
    Entity e;
    Ped driver;
    const char* why = "the model didn't load";
    bool ok = loadModel(o.key, car) && current();
    if (ok) {
        Order at_ = o;
        if (ground(&at_.at)) at_.at.z += car ? 0.6f : 1.f;
        ok = make(car, o.key, at_.at, o.heading, &e, &why);
    }
    if (ok && car) { ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE); ENTITY::SET_ENTITY_VISIBLE(e, TRUE); }
    if (ok && o.role == TANK && current()) {
        ok = loadModel(kTroops[0]) && current() && make(false, kTroops[0], o.at, o.heading, &driver, &why);
        if (ok) ENTITY::SET_ENTITY_VISIBLE(driver, TRUE);
    }
    if (!ok || !current()) {  // it was called off meanwhile
        if (!guardOpen()) return;
        if (!ok && g_on && run == g_run) logf("outbreak: no %s: %s", o.role == MAN ? "survivor" : o.role == TANK ? "tank" : "car", why);
        removeEntity(driver);
        removeEntity(e, car);
        if (Squad* s = g_on ? squadOf(o.squad) : nullptr) {
            if (o.role == MAN) s->want = std::max(0, s->want - 1);
            if (o.role == TANK) s->tank = false;
        }
        return;
    }
    if (o.role == LEFTCAR) return leftCar(e);
    Squad& s = *squadOf(o.squad);
    const Ped p = car ? driver : Ped(e);
    if (car) {
        VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(e, FALSE, 0, FALSE);
        g_rides.push_back(e);
        s.car = e;
        if (o.role != TANK) return;  // a car to follow you in: they get in by themselves
    }
    Man m;
    m.p = p;
    m.crew = o.role == TANK;
    arm(p, s.kind);
    if (m.crew) {
        PED::SET_PED_INTO_VEHICLE(p, e, -1);
        PED::SET_PED_COMBAT_ATTRIBUTES(p, 3, FALSE);  // stays inside
        VEHICLE::SET_VEHICLE_ENGINE_ON(e, TRUE, TRUE, FALSE);
        TASK::TASK_VEHICLE_DRIVE_WANDER(p, e, 5.f, 786603, FALSE);
        logf("outbreak: a tank rolls");
    } else {
        ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
        if (s.want > 0) --s.want;
        m.blip = MAP::BLIP_ADD_FOR_ENTITY(category("", foeKind(s.kind) ? "blip_style_enemy" : "blip_style_friendly"), p, 0, 0, vec(0, 0, 0), FALSE);
    }
    s.men.push_back(m);
}
const Zombie* nextDead(const Vector3& v, float r, const Vector3& c, float you) {  // the nearest, but not right next to you
    const Zombie* best = nullptr;
    for (const Zombie& z : g_zombies) {
        const float d = dist(z.at, v);
        if (d < r && flat(z.at, c) > you && exists(z.p)) { r = d; best = &z; }
    }
    return best;
}
void tankShot(Squad& s, const Vector3& c, const Ped& me, ULONGLONG now) {
    if (now < s.shot || !exists(s.car) || s.men.empty() || !s.men[0].crew) return;
    s.shot = now + 5000 + rnd(3500);
    const Vector3 p = at(s.car);
    Vector3 aim;
    Entity who;
    float you = 20.f;
    const Zombie* z = nextDead(p, 95.f, c, 24.f);
    if (s.kind == RAIDERS && now >= g_graceUntil && rnd(100) < 55 && flat(p, c) < 110.f) {  // at you, but it never hits
        const float t = float(rnd(628)) / 100.f, r = 19.f + float(rnd(9));
        aim = vec(c.x + r * std::cos(t), c.y + r * std::sin(t), c.z);
        who = me;
        you = 17.f;
    } else if (z) { aim = z->at; who = z->p; }
    else return;
    if (flat(aim, p) < 14.f) return;
    for (const Squad& o : g_squads) if (!foeKind(o.kind)) for (const Man& m : o.men) if (!m.crew && exists(m.p) && flat(at(m.p), aim) < 11.f) return;  // not on friends
    TASK::TASK_VEHICLE_SHOOT_AT_PED(s.men[0].p, who, 40.f);  // turns the turret
    g_falling.push_back({aim, now + 1600, you});
}
// The car they follow you in: theirs, an empty one nearby, or one brought up behind you.
void findRide(Squad& s, const Vector3& c, ULONGLONG now) {
    if (exists(s.car) && !ENTITY::IS_ENTITY_DEAD(s.car)) return;
    if (s.car.valid()) dropRide(s.car);
    s.car = Vehicle{};
    const Vector3 from = s.men.empty() ? c : at(s.men[0].p);
    auto fits = [&](const Vehicle& v) {
        return exists(v) && !ENTITY::IS_ENTITY_DEAD(v) && !contains(g_burnt, v) && !contains(g_yours, v) && !contains(g_rides, v) && dist(at(v), from) < 45.f &&
               VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) >= 1 && VEHICLE::IS_VEHICLE_SEAT_FREE(v, -1);
    };
    for (const Vehicle& v : g_left) if (fits(v)) { s.car = v; break; }
    if (!s.car.valid()) for (const Car& k : g_cars) if (!k.used && fits(k.v)) { s.car = k.v; break; }
    if (s.car.valid()) {
        g_left.erase(std::remove(g_left.begin(), g_left.end(), s.car), g_left.end());
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(s.car, TRUE, TRUE);
        g_rides.push_back(s.car);
        logf("outbreak: the survivors take a car");
        return;
    }
    if (now < s.carAsked) return;
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, 35.f, 70.f, false, &v, &head)) return;
    s.carAsked = now + 20000;
    order1(RIDE, kCarKeys[2 + rnd(2)], v, head, s.id);
}
// Friends: on foot around you, in your car if there is room, else behind you in their own.
constexpr float kAround[][2] = {{-1.8f, -1.6f}, {1.8f, -1.6f}, {-2.8f, -3.2f}, {2.8f, -3.2f}, {0.f, -3.6f}, {-4.2f, -1.f}};
void followYou(Squad& s, Man& m, int slot, const Ped& me, const Vector3& c, const Vehicle& mine, ULONGLONG now) {
    const Vector3 p = at(m.p);
    const float d = dist(p, c);
    const Vehicle in = PED::GET_VEHICLE_PED_IS_USING(m.p, FALSE);
    const bool seated = in.valid() && PED::IS_PED_IN_ANY_VEHICLE(m.p, FALSE, FALSE, FALSE);
    if (mine.valid()) {
        if (m.in == mine && m.seat > -9 && (m.did == BOARDING || m.did == RIDING)) {  // a seat in your car is theirs
            if (seated && in == mine) { m.did = RIDING; return; }
            if (now - m.since > 5000 || (d > 12.f && ENTITY::GET_ENTITY_SPEED(mine) > 5.f)) {
                if (VEHICLE::IS_VEHICLE_SEAT_FREE(mine, m.seat) && d < 90.f) PED::SET_PED_INTO_VEHICLE(m.p, mine, m.seat);
                else m.in = Vehicle{};
                m.since = now;
            }
            return;
        }
        // Room with you? The seat beside you is left to anybody of the story.
        const int seats = VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(mine);
        const bool story = !g_story.empty() || (exists(lucia()) && lucia() != me && dist(at(lucia()), c) < 40.f);
        int with = 0;  // two ride with you, the others make it a convoy
        for (const Squad& o : g_squads) for (const Man& q : o.men) with += q.in == mine && !(q.p == m.p);
        for (int seat = with < 2 ? seats - 1 : -1; seat >= (story ? 1 : 0); --seat) {
            if (seat > 3 || !VEHICLE::IS_VEHICLE_SEAT_FREE(mine, seat)) continue;
            bool taken = false;
            for (const Squad& o : g_squads) for (const Man& q : o.men) taken |= q.in == mine && q.seat == seat && !(q.p == m.p);
            if (taken) continue;
            m.in = mine;
            m.seat = seat;
            m.did = BOARDING;
            m.since = now;
            TASK::TASK_ENTER_VEHICLE(m.p, mine, 8000, seat, 2.f, 1);
            return;
        }
        findRide(s, c, now);
        if (!exists(s.car)) return;
        if (m.in != s.car) {
            int seat = -1, seats2 = VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(s.car);
            for (; seat < seats2; ++seat) {
                bool taken = false;
                for (const Man& q : s.men) taken |= q.in == s.car && q.seat == seat;
                if (!taken) break;
            }
            if (seat >= seats2) return;
            m.in = s.car;
            m.seat = seat;
            m.did = BOARDING;
            m.since = now;
            TASK::TASK_ENTER_VEHICLE(m.p, s.car, 8000, seat, 2.f, 1);
            return;
        }
        if (!seated || in != s.car) {
            if (now - m.since > 6000) { PED::SET_PED_INTO_VEHICLE(m.p, s.car, m.seat); m.since = now; }
            return;
        }
        if (m.seat != -1) { m.did = RIDING; return; }
        const Vector3 v = at(s.car);
        if (flat(v, c) > 95.f && !inView(v, c)) {  // lost you: back on the road behind you
            Vector3 to;
            float head = 0;
            if (roadSpot(c, 35.f, 70.f, false, &to, &head)) {
                to.z += 0.8f;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(s.car, to, TRUE, TRUE, TRUE, -1.f);
                ENTITY::SET_ENTITY_HEADING(s.car, head);
                VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(s.car, FALSE, 0, FALSE);
                m.order = 0;
            }
        }
        if (m.did != DRIVING || now >= m.order) {
            if (m.did != DRIVING) logf("outbreak: the survivors drive behind you");
            m.did = DRIVING;
            m.order = now + 9000;
            VEHICLE::SET_VEHICLE_ENGINE_ON(s.car, TRUE, TRUE, FALSE);
            TASK::TASK_VEHICLE_ESCORT(m.p, s.car, mine, -1, 30.f, 786468, 11.f);  // -1: behind
        }
        return;
    }
    if (seated) {
        if (now < m.order && m.did == NOTHING) return;
        m.did = NOTHING;
        m.order = now + 3000;
        TASK::TASK_LEAVE_ANY_VEHICLE(m.p, 0, 0);
        return;
    }
    m.in = Vehicle{};
    m.seat = -9;
    if (d > 55.f && !inView(p, c)) {  // left behind by stairs, water or a fence
        Vector3 to = vec(c.x, c.y, c.z);
        const float z = CAM::GET_GAMEPLAY_CAM_ROT(2).z;
        to.x += std::sin(z) * 14.f + float(slot) - 2.f;
        to.y -= std::cos(z) * 14.f;
        if (ground(&to)) {
            to.z += 1.f;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(m.p, to, TRUE, TRUE, TRUE, -1.f);
            m.did = NOTHING;
        }
    }
    const Zombie* z = nextDead(p, 32.f, c, 0.f);
    Entity foe;
    if (z) foe = z->p;
    for (const Squad& o : g_squads)
        if (foeKind(o.kind)) for (const Man& q : o.men) if (!q.crew && exists(q.p) && !down(q.p) && dist(at(q.p), p) < 45.f) { foe = q.p; break; }
    if (foe.valid() && d < 45.f) {
        if (m.did == FIGHTING && m.foe == foe && now < m.order) return;
        m.did = FIGHTING;
        m.foe = foe;
        m.order = now + 4000;
        if (!PED::IS_PED_IN_COMBAT(m.p, foe)) TASK::TASK_COMBAT_PED(m.p, foe, 0, 0, 0, 0);
        return;
    }
    if (m.did == WALKING && now < m.order) return;
    m.did = WALKING;
    m.foe = Entity{};
    m.order = now + 6000;
    TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(m.p, me, vec(kAround[slot % 6][0], kAround[slot % 6][1], 0), d > 12.f ? 3.f : 2.f, -1, 0.9f, TRUE, FALSE, FALSE, FALSE, FALSE);
}
// Everybody else: the army holds its place and fires at the dead; bandits and raiders come for you, and for whatever bites them.
void fight(Squad& s, Man& m, const Ped& me, const Vector3& c, ULONGLONG now) {
    if (now < m.order) return;
    m.order = now + 2500 + rnd(1500);
    const Vector3 p = at(m.p);
    const float d = dist(p, c);
    const Zombie* z = nextDead(p, foeKind(s.kind) ? 14.f : 60.f, c, 0.f);
    Entity foe;
    if (z) foe = z->p;
    if (!foe.valid() && foeKind(s.kind)) {
        if (d < 90.f && now >= g_graceUntil && !(rnd(3) == 0 && friends())) foe = me;
        else for (const Squad& o : g_squads) if (!foeKind(o.kind) && !o.men.empty() && !o.men[0].crew && exists(o.men[0].p) && dist(at(o.men[0].p), p) < 80.f) foe = o.men[0].p;
    } else if (!foe.valid())
        for (const Squad& o : g_squads) if (foeKind(o.kind)) for (const Man& q : o.men) if (!q.crew && exists(q.p) && dist(at(q.p), p) < 70.f) foe = q.p;
    if (foe.valid()) {
        m.did = FIGHTING;
        if (m.foe == foe && PED::IS_PED_IN_COMBAT(m.p, foe)) return;
        m.foe = foe;
        TASK::TASK_COMBAT_PED(m.p, foe, 0, 0, 0, 0);
        return;
    }
    if (m.did == WALKING) return;
    m.did = WALKING;
    m.foe = Entity{};
    TASK::TASK_WANDER_STANDARD(m.p, float(rnd(6)), 0);
}
void squads(const Ped& me, const Vector3& c, ULONGLONG now) {
    static size_t turn_ = 0;
    if (g_squads.empty()) return;
    Squad& s = g_squads[++turn_ % g_squads.size()];  // one group a time
    if (now < s.next) return;
    s.next = now + 450;
    for (size_t i = 0; i < s.men.size(); ++i) {
        Man& m = s.men[i];
        const bool gone = !exists(m.p);
        if (!gone && !down(m.p)) continue;
        dropBlip(m.blip);
        if (!gone) {
            if (!m.crew && coming() < most() && g_zombiesOk != 0) {
                g_bitten.push_back({m.p, now + 7000 + rnd(6000), now, false, PED::IS_PED_MALE(m.p) != FALSE, true});  // the dead don't stay down
            } else g_bodies.push_back(m.p);
            if (s.joined) notify("Outbreak: you lost one of your group");
        }
        s.men.erase(s.men.begin() + i);
        return;
    }
    if (s.men.empty()) {
        if (s.want > 0 && now - s.born < 60000) return;  // still being made
        logf("outbreak: a group is no more");
        if (s.car.valid() && exists(s.car) && s.tank) { g_wrecks.push_back(s.car); g_rides.erase(std::remove(g_rides.begin(), g_rides.end(), s.car), g_rides.end()); s.car = Vehicle{}; }
        disband(s);
        g_squads.erase(g_squads.begin() + (turn_ % g_squads.size()));
        return;
    }
    const float off = dist(at(s.men[0].p), c);
    if (!s.joined && off > 190.f) {
        logf("outbreak: a group left behind");
        disband(s);
        g_squads.erase(g_squads.begin() + (turn_ % g_squads.size()));
        return;
    }
    if (s.kind == FRIENDS) {
        if (!s.joined && off < 16.f) {
            s.joined = true;
            char msg[90];
            snprintf(msg, sizeof msg, "Outbreak: %d survivor%s joined you", int(s.men.size()), s.men.size() == 1 ? "" : "s");
            notify(msg);
        }
        Vehicle mine = PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) ? Vehicle(PED::GET_VEHICLE_PED_IS_USING(me, FALSE)) : Vehicle{};
        int slot = 0;
        for (const Squad& o : g_squads) { if (o.id == s.id) break; if (o.kind == FRIENDS) slot += int(o.men.size()); }
        for (Man& m : s.men) followYou(s, m, slot++, me, c, s.joined ? mine : Vehicle{}, now);
        return;
    }
    if (!s.joined && off < (foeKind(s.kind) ? 70.f : 55.f)) {  // here: told once
        s.joined = true;
        notify(s.kind == BANDITS ? "Outbreak: bandits!" : s.kind == ARMY ? "Outbreak: the army is here, and it's on your side" : "Outbreak: soldiers, and they shoot at anybody");
    }
    if (s.joined && off > 200.f) s.joined = false;
    if (s.tank) tankShot(s, c, me, now);
    for (Man& m : s.men) if (!m.crew) fight(s, m, me, c, now);
}
void holdSquads() {  // a cutscene: nobody goes for you
    for (Squad& s : g_squads)
        for (Man& m : s.men)
            if (exists(m.p) && !m.crew && m.did != RIDING && m.did != DRIVING && m.did != BOARDING) {
                TASK::CLEAR_PED_TASKS(m.p, FALSE, FALSE);
                m.did = NOTHING;
                m.order = 0;
            }
}
