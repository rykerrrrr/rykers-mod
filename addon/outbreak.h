// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Outbreak: the sandbox's spawn menu (People, Zombies) puts an arcade zombie where you look (until 1.25: the + key), it hunts you and everybody else. People it bites turn (you and
// your partner never do; you only get hurt), and the longer it runs the worse it gets, until hardly anybody is left. + stops it and takes all of it
// back. Included by outfits.cpp; warzone.h (aircraft, bombs), collapse.h (fires, traffic, power, map) survivors.h (groups,
// the army) and panic.h (runners, drivers, the wanted level) are parts of it.
//
// The zombies are the game's own, from the arcade games on the TVs: ag_beuz_m_00, ag_beuz_m_01 and ag_beuz_f_00 (their
// definitions call them "arcade_zombie", and they have their own way of moving). Nothing here is saved: everybody it makes
// or changes is on a list, and stop() goes through the lists.
//
// Making a ped, reading the nearby lists, the population type that marks a mission's own people, and "no IS_PED_DEAD_OR_DYING
// on everyone every tick" follow spawn.cpp, game.cpp and world.cpp of the MIT-licensed Kerosene (kit\KEROSENE-LICENSE).
namespace outbreak {

#include "making.h"  // make() and what it needs

// ---- Small helpers ----------------------------------------------------------------------------------------------------
constexpr uint64_t kZombieKeys[] = {0xFBC06C02C6060292ull, 0xCF33E8150110E5C8ull};  // m_00, f_00
constexpr int kZombieKinds = 2, kWoman = 1;
constexpr uint64_t kGiantKey = 0x45AB7E764CE674A0ull;  // m_01, the one on the bodybuilder's body: the mini boss
constexpr uint64_t kPlainKey = 0xC4C9A0A2D621AD8Full;  // a_m_x_aa_homelessbeachbum: only if the zombies won't load
constexpr uint64_t kPoliceKeys[] = {0x0BAF7D0D002F6FFEull, 0x104FC936332E200Bull, 0x9A48388B0AD1E29Full, 0x5F3CE8B799B5FDBDull};
constexpr uint32_t kLucia = 0xD058819Fu, kCops = category("", "cop");  // category("", x) is plain joaat
// Population types as this game says them (1.0.2.1, as sandbox\poptype.h reads them): the city's people and cars 6 or less, the game's permanent ones (the
// story's people, your own cars) 7, a script's (a mission's, and all a mod makes) 8. GTA V said 6 and 7: with 7 alone a mission's people were fair game.
constexpr uint32_t kStoryPeople = 7, kMissionPeople = 8;

bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
bool notCity(const Entity& e) {  // the story's or a mission's: never bitten, frightened or taken away, unless this made it or took hold of it
    const uint32_t t = uint32_t(ENTITY::GET_ENTITY_POPULATION_TYPE(e));
    return t == kStoryPeople || t == kMissionPeople;
}
Vector3 at(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
float dist(const Vector3& a, const Vector3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
int rnd(int n) { return n > 0 ? rand() % n : 0; }
Vector3 vec(float x, float y, float z) { Vector3 v; v.x = x; v.y = y; v.z = z; return v; }
Ped lucia() { return PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(kLucia)); }
bool down(const Ped& p) { return ENTITY::IS_ENTITY_DEAD(p) || ENTITY::GET_ENTITY_HEALTH(p) <= 20; }  // the killed are often left at 6-10
// The ground just under a point, not a roof above it.
bool ground(Vector3* p) {
    alignas(16) float z[4] = {}, n[4] = {};
    Vector3 from = *p;
    from.z += 1.5f;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(from, reinterpret_cast<Any>(z), reinterpret_cast<Any>(n))) return false;
    if (!std::isfinite(z[0]) || std::fabs(z[0] - p->z) > 4.f) return false;
    p->z = z[0];
    return true;
}
bool knockFor(const Ped& p, int minMs, int maxMs) {
    alignas(16) static RagdollSettings r;
    r = {};
    r.kind = kRelax;
    r.minMs = minMs;
    r.maxMs = maxMs;
    return PED::_0x54B629567F80CD9A(p, (Any)(uintptr_t)&r) != FALSE;
}
bool player(const Ped& p) { return p == PLAYER::PLAYER_PED_ID() || p == jason() || p == lucia() || PED::IS_PED_A_PLAYER(p); }
bool removeEntity(Entity e, bool car = false) {
    if (!exists(e)) return true;
    if (!car && player(e)) return false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;  // these take the address of a reference, and clear it
    if (car) VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&ref));
    else PED::DELETE_PED(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
    return !ENTITY::DOES_ENTITY_EXIST(e);
}
// The game's nearby lists write only the first cell: a pointer to a new array in the game's script memory (build 1.0.2.1, read
// in its code at 0x4BEAD50 / 0x4BEAA60): +8 how many (32 bits), +0xC room, +0x10 size of one (16), 16-byte references from +0x28.
// Nothing else holds that array: it is copied out before anyone is used.
template <typename Fill, typename Take>
void scan(Fill fill, Take take) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    const uint64_t arr = buf[0];
    if (!readable(arr, 0x28)) return;
    const uint32_t* h = reinterpret_cast<const uint32_t*>(arr);
    const uint32_t room = h[3], one = h[4], n = std::min<uint32_t>(h[2], 512);  // more than 512: the first 512 are plenty
    static bool told = false;
    if (one != 16 || h[2] > room) {
        if (!told) told = true, logf("outbreak: the game's nearby list isn't as expected (%u of %u, %u each): nobody found that way", h[2], room, one);
        return;
    }
    if (!n || !readable(arr + 0x28, size_t(n) * 16)) return;
    std::vector<Entity> all(n);
    memcpy(all.data(), reinterpret_cast<const void*>(arr + 0x28), size_t(n) * 16);
    for (const Entity& e : all) if (e.valid()) take(e);
}

// ---- The plan ---------------------------------------------------------------------------------------------------------
struct Stage { int at; const char* name; const char* said; int zombies, turnMs, runners, cars, police, rioters; float pace, fear; int least; };
constexpr Stage kStages[] = {  // at: seconds in, at normal speed. fear: how close is too close. least: fewer zombies than this, and somebody turns up bitten
    {0, "Patient zero", "", 8, 11000, 20, 0, 0, 0, 1.3f, 22.f, 3},
    {60, "Panic", "Outbreak: people are starting to panic", 14, 9000, 35, 2, 0, 0, 1.6f, 50.f, 7},
    {150, "Police", "Outbreak: police, survivors and helicopters fight back", 20, 8000, 50, 4, 4, 0, 1.9f, 60.f, 12},
    {270, "Riots", "Outbreak: riots, and the first bombs. Nobody is in charge any more", 26, 6000, 65, 6, 6, 6, 2.2f, 70.f, 17},
    {420, "The city has fallen", "Outbreak: the city has fallen. They are bombing it", 32, 4500, 80, 8, 8, 12, 2.5f, 75.f, 22},
    {780, "The last stand", "Outbreak: the army makes its last stand", 32, 4500, 60, 6, 3, 4, 2.2f, 75.f, 22},
    {1500, "The dead world", "Outbreak: it has gone quiet. Only the dead are left, and a few who still fight", 24, 7000, 8, 2, 0, 0, 1.0f, 45.f, 12},
};
constexpr int kStageCount = int(sizeof(kStages) / sizeof(kStages[0]));
constexpr int stageAt(int seconds) {
    int s = 0;
    for (int i = 0; i < kStageCount; ++i) if (seconds >= kStages[i].at) s = i;
    return s;
}
static_assert(stageAt(0) == 0 && stageAt(59) == 0 && stageAt(60) == 1 && stageAt(269) == 2 && stageAt(99999) == 6, "the stages");

// Menu settings.
int g_pace = 1, g_most = 1;
bool g_noStars = true, g_swap = true;
const char* const kPaceNames[] = {"Slow (x0.5)", "Normal", "Fast (x2)", "Very Fast (x5)"};
constexpr float kPaces[] = {0.5f, 1.f, 2.f, 5.f};
const char* const kMostNames[] = {"Fewer (half)", "Normal (up to 32)", "Horde (up to 48)"};
constexpr float kMosts[] = {0.5f, 1.f, 1.5f};

int g_you = 1;  // what they do with you
const char* const kYouNames[] = {"Leave You Alone", "Hunt You", "Hunt You, Bite Harder"};
enum { FOLLOW, FIGHT, WAYS };  // ways to send one after somebody. (Straight to a spot never worked in game: 0 of 65.)
const char* const kWayNames[] = {"follow", "fight"};
struct Zombie { Ped p; bool made; ULONGLONG think, order, eatUntil; Ped prey; float speed; Vector3 at;
                Vector3 from; ULONGLONG fromAt = 0, downAt = 0, moan = 0, hit = 0; int way = 0, stuck = 0, tried = 0, did = -1; bool moved = false; ULONGLONG keep = 0, walkIn = 0; bool giant = false; };
struct Bitten { Ped p; ULONGLONG turnAt, since; bool waiting, man, armed; };
struct Changed { Ped p; int what; ULONGLONG next; bool armed; };        // people sent running, rioting or shooting: calmed at the end
enum { RUNNING, RIOTING, POLICE, SURVIVOR };
struct Person { Ped p; Vector3 at; bool cop, riding, ally; };  // ally: of a group in survivors.h, only there for the dead to find
struct Car { Vehicle v; Vector3 at; bool used; };           // used: somebody sits in it
struct Order { uint64_t key; Vector3 at; float heading; bool police; Ped instead; int air; Vector3 dir, aim; int role, squad; };  // air: 1 a helicopter, 2 a jet, 3 an airliner
enum { LEFTCAR = 1, MAN, RIDE, TANK };                      // an order's role, if it is for collapse.h or survivors.h
struct Spot { Vector3 at; ULONGLONG since; };

bool g_on = false;
bool g_small = false;            // only the zombies: nobody turns and the city goes on as usual
uint32_t g_run = 0;              // counts outbreaks, so a ped still being made for an old one is taken away again
double g_seconds = 0;            // how far it is, at the chosen speed; stands still during cutscenes
int g_stage = 0, g_turned = 0, g_killed = 0;
std::vector<Zombie> g_zombies;
std::vector<Bitten> g_bitten;
std::vector<Changed> g_changed;
std::vector<Ped> g_police;       // officers this brought in
std::vector<Spot> g_fires;
std::vector<Vehicle> g_burnt, g_alarms, g_yours;
std::vector<Ped> g_bodies;       // dead zombies and officers
std::vector<Order> g_orders;
std::vector<Person> g_people;    // the last look around
std::vector<Car> g_cars;
std::vector<Vector3> g_safe;     // where others are who mustn't be hurt: people with you, animals
std::vector<Vector3> g_story;    // where a mission's own people and cars are: no fire or blast near them
ULONGLONG g_jobUntil = 0, g_sweepUntil = 0;
int g_starCap = -1;              // what the star limit was; -1: not touched
int g_zombiesOk = -1;            // -1 not tried, 0 won't load (or can't walk), 1 fine
int g_way = FOLLOW, g_lame = 0;  // the way that was last seen to work; arcade zombies none worked for
bool g_walked = false;           // an arcade zombie has been seen walking
bool g_held = false;             // waiting: a cutscene, a black screen, or you are down
ULONGLONG g_graceUntil = 0, g_loudUntil = 0, g_hurtAt = 0;
int g_bitYou = 0;

const Stage& plan() { return kStages[g_stage]; }
size_t most() { return size_t(std::max(1.f, float(plan().zombies) * kMosts[g_most])); }
template <typename T>
bool contains(const std::vector<T>& v, const Ped& p) {
    return std::any_of(v.begin(), v.end(), [&](const T& t) { return t.p == p; });
}
template <>
bool contains(const std::vector<Entity>& v, const Entity& p) { return std::find(v.begin(), v.end(), p) != v.end(); }
bool flightHas(const Entity& e);  // warzone.h
bool squadHas(const Entity& e);   // survivors.h
bool panicHas(const Entity& e);   // panic.h
bool isRunner(const Entity& e);
void makePanic(const Order& o, uint32_t run);
void addToLook(const Vector3& c);
void holdSquads();
void makeOther(const Order& o, uint32_t run);
bool leftBehind(const Vehicle& v);  // collapse.h
bool inView(const Vector3& v, const Vector3& c);
Vector3 g_home, g_going;          // where you were when the place was last filled; which way you are going
extern int g_heat;  // panic.h
size_t least() {  // the more police, the more of them keep coming
    return std::min(most(), size_t(std::max(1.f, float(plan().least + g_heat * 3 / 2) * std::min(1.f, kMosts[g_most]))));
}
size_t coming() {  // zombies there are, and will be
    size_t n = g_zombies.size() + g_bitten.size();
    for (const Order& o : g_orders) n += !o.police && !o.air && !o.role && !o.instead.valid();
    return n;
}

// May this one be bitten, frightened or sent into a riot? Never a player character, a mission's own people, somebody riding
// along or on your side (your bodyguards and partner share your group), an animal, or one of ours.
bool fairGame(const Ped& p, Hash yourSide, const Vehicle& yourCar) {
    if (!exists(p) || !ENTITY::IS_ENTITY_A_PED(p) || player(p) || !PED::IS_PED_HUMAN(p)) return false;
    if (contains(g_zombies, p) || contains(g_bitten, p) || contains(g_bodies, p) || squadHas(p)) return false;
    if (panicHas(p)) return false;
    if (!contains(g_police, p) && !contains(g_changed, p) && !isRunner(p) && notCity(p)) return false;
    if (PED::GET_PED_RELATIONSHIP_GROUP_HASH(p) == yourSide) return false;
    if (yourCar.valid() && Entity(PED::GET_VEHICLE_PED_IS_USING(p, FALSE)) == yourCar) return false;
    return !down(p);
}
// What this made or took hold of: a mission's own people and cars look the same to the game.
bool ours(const Ped& p) { return contains(g_zombies, p) || contains(g_bitten, p) || contains(g_bodies, p) || contains(g_police, p) || contains(g_changed, p) || flightHas(p) || squadHas(p) || panicHas(p) || isRunner(p); }
bool oursToo(const Vehicle& v) { return contains(g_burnt, v) || flightHas(v) || squadHas(v) || panicHas(v); }
bool nearStory(const Vector3& v, float r) {
    return std::any_of(g_story.begin(), g_story.end(), [&](const Vector3& s) { return dist(s, v) < r; });
}

// ---- The look around --------------------------------------------------------------------------------------------------
// Your own nearby list holds about 16, so it goes on from the people found, and from the zombies.
void look(const Ped& me, const Vector3& c) {
    constexpr float kFar = 85.f;
    constexpr size_t kPeople = 44, kCars = 24;
    g_people.clear();
    g_cars.clear();
    g_story.clear();
    g_safe.clear();
    const Hash side = PED::GET_PED_RELATIONSHIP_GROUP_HASH(me);
    const Vehicle mine = PED::GET_VEHICLE_PED_IS_USING(me, FALSE), last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    for (const Vehicle& v : {mine, last})
        if (v.valid() && !contains(g_yours, v)) g_yours.push_back(v);
    std::vector<Ped> seen;
    auto addPed = [&](const Entity& e) {
        if (seen.size() >= 90 || e == me || contains(seen, e)) return;
        seen.push_back(e);
        if (!exists(e)) return;
        const Vector3 p = at(e);
        if (dist(p, c) > kFar) return;
        if (!fairGame(e, side, mine)) {
            if (ours(e)) return;
            g_safe.push_back(p);
            if (notCity(e)) g_story.push_back(p);
            return;
        }
        if (g_people.size() < kPeople)
            g_people.push_back({e, p, contains(g_police, e) || PED::GET_PED_RELATIONSHIP_GROUP_HASH(e) == kCops,
                                PED::IS_PED_IN_ANY_VEHICLE(e, TRUE, TRUE, TRUE) != FALSE, false});
    };
    auto around = [&](const Ped& who) { scan([&](Any buf) { PED::GET_PED_NEARBY_PEDS(who, buf, -1); }, addPed); };
    auto addCar = [&](const Entity& v) {
        if (g_cars.size() >= kCars || contains(g_yours, v) || !exists(v) || !ENTITY::IS_ENTITY_A_VEHICLE(v)) return;
        for (const Car& o : g_cars) if (o.v == v) return;
        const Vector3 p = at(v);
        if (dist(p, c) > kFar) return;
        if (oursToo(v)) return;
        if (!leftBehind(v) && notCity(v)) return g_story.push_back(p);
        bool used = false;
        for (int seat = -1; seat < 3 && !used; ++seat) {
            const Ped in = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat);
            if (!in.valid()) continue;
            used = true;
            addPed(in);
        }
        g_cars.push_back({v, p, used});
    };
    around(me);
    for (size_t i = 0, hops = 0; i < g_people.size() && hops < 7; i += 2, ++hops) around(Ped(g_people[i].p));
    for (int i = 0; i < 2 && !g_zombies.empty(); ++i) {
        const Ped z = g_zombies[size_t(rnd(int(g_zombies.size())))].p;
        if (exists(z)) around(z);
    }
    scan([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(me, buf); }, addCar);
    if (!g_people.empty()) {
        const Ped p = g_people[size_t(rnd(int(g_people.size())))].p;
        scan([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(p, buf); }, addCar);
    }
    addToLook(c);
}

std::vector<uint64_t> g_modelsAsked;  // model keys this outbreak asked streaming for, each released once
void askedModel(uint64_t key) {
    if (std::find(g_modelsAsked.begin(), g_modelsAsked.end(), key) == g_modelsAsked.end()) g_modelsAsked.push_back(key);
}
void releaseModel(uint64_t key) {
    const auto it = std::find(g_modelsAsked.begin(), g_modelsAsked.end(), key);
    if (it == g_modelsAsked.end()) return;  // never asked: not ours to release
    g_modelsAsked.erase(it);
    STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(key);
}

#include "warzone.h"
#include "collapse.h"
bool leftBehind(const Vehicle& v) { return contains(g_left, v); }

// ---- Zombies ----------------------------------------------------------------------------------------------------------
// Goes straight at you and never thinks better of it. The numbers are this build's, from Kerosene's table; a fight loads the
// character's own settings again, so they are put back after each order.
void temper(const Ped& p) {
    PED::SET_PED_COMBAT_ABILITY(p, 2);
    PED::SET_PED_COMBAT_MOVEMENT(p, 2);  // advances
    PED::SET_PED_COMBAT_RANGE(p, 0);     // near
    PED::SET_PED_TARGET_LOSS_RESPONSE(p, 1);  // never loses its target
    // always fights, charges, chases on foot, goes for the armed with bare hands, no reaction to bullets or to a fight starting, no fleeing
    for (int on : {7, 16, 17, 23, 38, 42, 43}) PED::SET_PED_COMBAT_ATTRIBUTES(p, on, TRUE);
    // flees, can be overwhelmed, keeps its distance, gives up when the other runs, takes cover
    for (int off : {8, 15, 76, 90, 102}) PED::SET_PED_COMBAT_ATTRIBUTES(p, off, FALSE);
}
void becomeZombie(const Ped& p, bool made, bool giant = false) {
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);  // so the game doesn't tidy it away
    ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE);
    const int health = giant ? 3200 : 320;
    ENTITY::SET_ENTITY_MAX_HEALTH(p, health);
    ENTITY::SET_ENTITY_HEALTH(p, health, Ped{}, FALSE, FALSE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
    PED::SET_PED_KEEP_TASK(p, TRUE);
    temper(p);
    PED::SET_RAGDOLL_BLOCKING_FLAGS(p, 1 | 16);  // bullets and bumps don't stop it
    if (!made) PED::_FAKE_SET_PED_LOCO_INJURED(p, TRUE, 1.0f);
    const bool runner = !giant && rnd(100) < plan().runners;
    const ULONGLONG now = GetTickCount64();
    g_zombies.push_back({p, made, now + 1500, 0, 0, Ped{}, runner ? 3.f : plan().pace, at(p)});
    g_zombies.back().way = g_way;
    g_zombies.back().giant = giant;
    if (giant) g_zombies.back().speed = 1.7f;
}
// Down, unhurt, and turning. `by` may be null: somebody who was bitten elsewhere.
void bite(const Person& who, Zombie* by, ULONGLONG now) {
    const Ped v = who.p;
    if (!guardOpen()) return;
    if (contains(g_bitten, v) || contains(g_zombies, v)) return;  // already bitten or one of the dead
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);  // or the fight kills them before they turn
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(v, TRUE);
    const int ms = plan().turnMs;
    const bool fell = knockFor(v, ms + 1500, ms + 4000);
    GRAPHICS::_ADD_BLOOD_POOLS_FOR_PED(v);
    g_bitten.push_back({v, now + ms, now, false, PED::IS_PED_MALE(v) != FALSE, who.cop});
    for (size_t i = 0; i < g_changed.size(); ++i)
        if (g_changed[i].p == v) { g_bitten.back().armed |= g_changed[i].armed; g_changed.erase(g_changed.begin() + i); break; }
    if (by) by->eatUntil = now + 2500 + rnd(2000);
    logf("outbreak: bitten%s%s, turns in %d s", fell ? "" : " (stayed standing)", by ? "" : " elsewhere", ms / 1000);
}
void order(uint64_t key, const Vector3& where, float heading, bool police, const Ped& instead = Ped{}) {
    Order o = {};
    o.key = key;
    o.at = where;
    o.heading = heading;
    o.police = police;
    o.instead = instead;
    g_orders.push_back(o);
}
bool loadModel(uint64_t key, bool car = false) {
    if (!guardOpen()) return false;
    if (!car && !(STREAMING::IS_MODEL_A_PED(key) & 0xFF)) return false;  // the whole 64-bit key
    askedModel(key);
    for (int ms = 0; ms < 8000; ms += 50) {
        if (!guardOpen()) return false;
        STREAMING::REQUEST_MODEL(key, FALSE);
        if (STREAMING::HAS_MODEL_LOADED(key) & 0xFF) return true;
        WAIT(50);
        if (!guardOpen() || !g_on) return false;
    }
    return false;
}
void enlist(const Ped& p);  // panic.h
const char* airName(int kind) { return kind == 3 ? "airliner" : kind == 2 ? "jet" : "helicopter"; }
void KEROSENE_CALL makeJob(void*) {
    if (!guardOpen()) return;
    while (guardOpen() && g_on && !g_orders.empty()) {
        Order o = g_orders.front();
        g_orders.erase(g_orders.begin());
        const uint32_t run = g_run;
        g_jobUntil = GetTickCount64() + 30000;
        if (o.role) {
            if (o.role >= 10) makePanic(o, run);
            else makeOther(o, run);
            WAIT(40);
            if (!guardOpen()) break;
            continue;
        }
        if (o.air) {
            Vehicle v;
            Ped pilot;
            const char* why = "the model didn't load";
            bool up = loadModel(o.key, true) && (o.air == 3 || loadModel(kPilotKey)) && g_on && run == g_run && make(true, o.key, o.at, o.heading, &v, &why);
            if (up) {
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
                ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
                ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
                up = g_on && run == g_run && (o.air == 3 || make(false, kPilotKey, o.at, o.heading, &pilot, &why));
            }
            if (up && o.air != 3) {  // an airliner comes down by itself: nobody at the controls
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(pilot, TRUE, TRUE);
                ENTITY::SET_ENTITY_VISIBLE(pilot, TRUE);
                LAW::_SET_PED_LAW_BEHAVIOUR(pilot, 0);
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(pilot, TRUE);
                PED::SET_PED_INTO_VEHICLE(pilot, v, -1);
                VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
                if (o.air == 1) vh::invoke<void>(0x656F4E4D7BF52DB0ull, v, TRUE, TRUE, FALSE);  // its searchlight, if it has one
            }
            if (!guardOpen()) return;
            if (!up || !g_on || run != g_run || g_held || !g_air) {
                removeEntity(pilot);
                removeEntity(v, true);
                if (!g_on || run != g_run) break;
                if (!up) logf("outbreak: no %s: %s", airName(o.air), why);
                continue;
            }
            if (!guardOpen()) return;
            takeOff(o, v, pilot, GetTickCount64());
            logf("outbreak: a %s is up (%016llX)", airName(o.air), (unsigned long long)o.key);
            continue;
        }
        bool ok = loadModel(o.key);
        if (!ok && g_on && !o.police && o.key != kPlainKey && o.key != kGiantKey) {  // the other one, or at worst an ordinary man
            for (uint64_t k : kZombieKeys)
                if (!ok && k != o.key && loadModel(k)) { o.key = k; ok = true; }
            if (g_zombiesOk != 1 && g_on) {
                g_zombiesOk = ok ? 1 : 0;
                logf("outbreak: the arcade zombies %s", ok ? "load" : "don't load here: using ordinary people");
            }
            if (!ok && !o.instead.valid() && loadModel(kPlainKey)) { o.key = kPlainKey; ok = true; }
        } else if (ok && !o.police && o.key != kPlainKey && o.key != kGiantKey && g_zombiesOk < 0) g_zombiesOk = 1;
        if (!g_on || run != g_run || !guardOpen()) break;
        if (!ok) { logf("outbreak: model %016llX didn't load", (unsigned long long)o.key); continue; }
        if (o.instead.valid()) {  // where the bitten one lies by now
            if (!exists(o.instead)) continue;
            o.at = at(o.instead);
            o.heading = ENTITY::GET_ENTITY_HEADING(o.instead);
        }
        if (ground(&o.at)) o.at.z += 1.f;
        Ped p;
        const char* why = "";
        if (!make(false, o.key, o.at, o.heading, &p, &why)) {
            logf("outbreak: couldn't make %s: %s", o.police ? "an officer" : "a zombie", why);
            if (!o.police && !o.instead.valid() && o.key != kGiantKey) notify("Outbreak: the game wouldn't make a zombie here. Try somewhere else");
            continue;
        }
        if (!guardOpen()) return;
        if (!g_on || run != g_run) { removeEntity(p); break; }  // stopped meanwhile
        if (o.instead.valid()) {
            for (size_t i = 0; i < g_bitten.size(); ++i)
                if (g_bitten[i].p == o.instead) { g_bitten.erase(g_bitten.begin() + i); break; }
            removeEntity(o.instead);
            ++g_turned;
        }
        ENTITY::SET_ENTITY_VISIBLE(p, TRUE);  // the game makes them invisible
        if (o.police) {
            enlist(p);
        } else {
            becomeZombie(p, o.key != kPlainKey, o.key == kGiantKey);
            if (o.key == kGiantKey) notify("Outbreak: something big is coming");
            if (o.instead.valid()) knockFor(p, 600, 1500);  // gets up from where the bitten one lay
        }
        logf("outbreak: %s made (%016llX); %zu zombies, %zu bitten", o.police ? "officer" : o.instead.valid() ? "one turned: zombie" : "zombie",
             (unsigned long long)o.key, g_zombies.size(), g_bitten.size());
        WAIT(g_orders.size() > 2 ? 20 : 120);
        if (!guardOpen()) break;
    }
    if (guardOpen()) g_jobUntil = 0;
}
void runOrders(ULONGLONG now) {
    if (g_orders.empty() || now < g_jobUntil) return;
    g_jobUntil = now + 30000;
    if (g_api->post_job(g_api->context, "Outbreak", makeJob, nullptr) != KEROSENE_OK) g_jobUntil = now + 500;
}
void turn(Bitten& b, ULONGLONG now) {
    // Somebody with a gun always gets another body: a zombie doesn't shoot.
    // Of the others one in three keeps their own clothes, or the street fills up with the same two.
    if (((g_swap && g_zombiesOk && rnd(3)) || b.armed) && !b.waiting) {
        order(!g_zombiesOk ? kPlainKey : b.man ? kZombieKeys[0] : kZombieKeys[kWoman], at(b.p), 0, false, b.p);
        b.waiting = true;
        b.turnAt = now + 15000;  // if that comes to nothing, as they are
        knockFor(b.p, 4000, 9000);
        return;
    }
    const Ped p = b.p;
    for (size_t i = 0; i < g_orders.size(); ++i)
        if (g_orders[i].instead == p) { g_orders.erase(g_orders.begin() + i); break; }
    b.p = Ped{};
    if (b.armed) {
        if (!removeEntity(p)) g_bodies.push_back(p);
        return;
    }
    becomeZombie(p, false);
    ++g_turned;
    logf("outbreak: one turned, in their own clothes");
}
Changed* changed(const Ped& p) {
    for (Changed& x : g_changed) if (x.p == p) return &x;
    return nullptr;
}
// Send it after somebody: shambling while far, a rush at the end.
void chase(Zombie& z, const Ped& prey, float d, ULONGLONG now) {
    const bool rush = d < (z.did == FIGHT ? 11.f : 7.f);  // once it has started, it doesn't go back to following for a step
    const int way = now < z.walkIn ? FOLLOW : rush && z.way == FOLLOW ? FIGHT : z.way;
    const bool same = z.prey == prey && z.did == way;
    if (same && now < z.order) return;
    z.prey = prey;
    z.did = way;
    z.order = now + (way == FOLLOW ? 9000 : 4000);
    if (!same) z.fromAt = 0;  // give it time to set off
    if (way == FIGHT) {
        if (!same || !PED::IS_PED_IN_COMBAT(z.p, prey)) TASK::TASK_COMBAT_PED(z.p, prey, 0, 0, 0, 0);
        temper(z.p);
    } else TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(z.p, prey, vec(0, 0, 0), z.speed, -1, 0.75f, TRUE, FALSE, FALSE, FALSE, FALSE);
}
// Is it getting anywhere? If not, the next way. False: none works for this one.
bool walks(Zombie& z, const Vector3& p, float d, ULONGLONG now) {
    if (!z.fromAt) { z.from = p; z.fromAt = now; return true; }
    if (now - z.fromAt < 2000) return true;
    const float moved = dist(p, z.from);
    z.from = p;
    z.fromAt = now;
    if (moved > 0.5f) {
        if (!z.moved) logf("outbreak: one walks (%s), %.1f m in 2 s", kWayNames[z.did >= 0 ? z.did : 0], moved);
        z.moved = true;
        z.stuck = z.tried = 0;
        if (z.made) g_walked = true;
        if (z.did == z.way) g_way = z.way;
        return true;
    }
    if (d < 3.f || z.did < 0 || ++z.stuck < 2) return true;
    z.stuck = 0;
    static int said = 0;
    if (++said % 10 == 1) logf("outbreak: %d times one stood still, now (%s), %.0f m to go", said, kWayNames[z.did], d);
    if (z.did == FIGHT) z.walkIn = now + 7000;  // the rush didn't come: on foot, right up to them
    z.way = (z.way + 1) % WAYS;
    z.order = 0;
    z.did = -1;
    if (++z.tried % WAYS == 0) TASK::CLEAR_PED_TASKS_IMMEDIATELY(z.p, FALSE, FALSE);  // from scratch
    return z.tried < (z.moved ? 8 : 4);
}
void biteYou(Zombie& z, const Ped& me, ULONGLONG now) {
    if (now < z.hit || now < g_hurtAt || now < g_graceUntil) return;
    z.hit = now + 1500 + rnd(600);
    g_hurtAt = now + 500;  // a crowd hurts more, but not all at once
    const int hurt = (7 + std::min(g_stage, 4) + rnd(5)) * (g_you == 2 ? 2 : 1) * (z.giant ? 5 : 2) / 2;
    PED::APPLY_DAMAGE_TO_PED(me, hurt, 0, z.p, FALSE, category("", "weapon_unarmed"));
    if (z.giant && !PED::IS_PED_RAGDOLL(me)) {  // off your feet
        knockFor(me, 900, 2200);
        g_hurtAt = now + 2500;  // and time to get up
    }
    AUDIO::PLAY_PAIN(me, 1, 0.f, FALSE, FALSE);
    if (++g_bitYou <= 5) logf("outbreak: bit you for %d, health now %d", hurt, ENTITY::GET_ENTITY_HEALTH(me));
}
bool think(Zombie& z, const Ped& me, const Vector3& c, ULONGLONG now) {
    z.think = now + 350 + rnd(200);
    const Vector3 p = at(z.p);
    z.at = p;
    if (PED::IS_PED_RAGDOLL(z.p) || TASK::IS_PED_GETTING_UP(z.p)) {
        if (!z.downAt) z.downAt = now;
        if (now - z.downAt > 7000) {  // lies there for no reason
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(z.p, FALSE, FALSE);
            z.downAt = now;
            logf("outbreak: helped one up");
        }
        z.order = z.fromAt = 0;
        return true;
    }
    z.downAt = 0;
    const float toYou = dist(p, c);
    if (now >= z.moan) {
        if (z.moan && toYou < 35.f) AUDIO::PLAY_PAIN(z.p, 1 + rnd(2), 0.f, FALSE, FALSE);
        z.moan = now + 4000 + rnd(7000);
    }
    if (now < z.eatUntil) return true;
    if (!g_you && PED::IS_PED_IN_COMBAT(z.p, me)) {
        TASK::CLEAR_PED_TASKS(z.p, FALSE, FALSE);
        z.prey = Ped{};
        z.order = 0;
    }
    // Who? Whoever is nearest, but you are worth a walk, and shooting brings them from further off. Not all of them at once
    // (about half, unless you shoot): the others see to the city.
    const bool loud = now < g_loudUntil;
    const Person* best = nullptr;
    float bestD = 50.f;
    bool you = false;
    if (g_you && now >= g_graceUntil) {
        int after = 0;
        for (const Zombie& o : g_zombies) after += o.prey == me && !(o.p == z.p);
        if (toYou < (loud || z.giant ? 110.f : 65.f) && (toYou < 6.f || after < (loud ? 6 * (g_stage + 1) : std::min(3 * (std::min(g_stage, 4) + 1), int(g_zombies.size()) / 2 + 1)))) {
            you = true;
            bestD = toYou * (z.prey == me ? 0.5f : 0.7f);
        }
    }
    for (const Person& q : g_people) {
        if (q.riding || !exists(q.p) || contains(g_bitten, q.p) || contains(g_zombies, q.p)) continue;
        float d = dist(q.at, p);
        if (q.p == z.prey) d *= 0.6f;  // keeps after the same one
        const Changed* x = changed(q.p);
        if (x && x->what == RUNNING && d > 4.f) d *= 2.f;  // no use chasing who already runs, if somebody else doesn't
        if (d < bestD) { bestD = d; best = &q; }
    }
    // It stays with whoever it was after for a few seconds, unless somebody walks right into it: one that changes its mind
    // all the time never gets going.
    static Person kept;
    if (now < z.keep && z.prey.valid() && exists(z.prey) && bestD > 3.5f && !(you && toYou < 12.f) && !(best ? best->p == z.prey : you && z.prey == me)) {
        if (z.prey == me) {
            if (g_you && now >= g_graceUntil && toYou < 65.f) { you = true; best = nullptr; }
        } else
            for (const Person& q : g_people)
                if (q.p == z.prey && !q.riding && !contains(g_bitten, q.p) && !contains(g_zombies, q.p) && dist(q.at, p) < 60.f) { kept = q; best = &kept; }
    }
    if (!best && !you) {
        if (now < z.order) return true;
        z.prey = Ped{};
        z.did = -1;
        z.order = now + 12000;
        z.fromAt = 0;
        TASK::TASK_WANDER_STANDARD(z.p, float(rnd(360)), 0);
        return true;
    }
    const Ped prey = best ? best->p : me;
    if (!(prey == z.prey)) z.keep = now + 4000;
    const Vector3 preyAt = best ? at(prey) : c;
    const float d = dist(preyAt, p);
    if (best) {
        if (best->ally) {  // one of a group: they can take a few
            if (d < 2.1f && now >= z.hit) {
                z.hit = now + 1600 + rnd(600);
                PED::APPLY_DAMAGE_TO_PED(prey, z.giant ? 70 : 22, 0, z.p, FALSE, category("", "weapon_unarmed"));
            }
        } else if (g_small) {
            if (d < 2.1f && now >= z.hit) {
                z.hit = now + 1600 + rnd(600);
                PED::APPLY_DAMAGE_TO_PED(prey, z.giant ? 70 : 22, 0, z.p, FALSE, category("", "weapon_unarmed"));
            }
        } else if (d < 2.1f && (z.giant || coming() < most())) return bite(*best, &z, now), true;
    } else if (d < (z.giant ? 2.5f : 1.9f) && !PED::IS_PED_IN_ANY_VEHICLE(me, TRUE, TRUE, TRUE)) biteYou(z, me, now);
    if (!walks(z, p, d, now)) return false;
    chase(z, prey, d, now);
    return true;
}

#include "survivors.h"
#include "panic.h"

// ---- Chaos ------------------------------------------------------------------------------------------------------------
const Zombie* nearestZombie(const Vector3& v, float r) {
    const Zombie* best = nullptr;
    for (const Zombie& z : g_zombies) {
        const float d = dist(z.at, v);
        if (d < r) { r = d; best = &z; }
    }
    return best;
}
void crowd(ULONGLONG now) {
    for (Zombie& z : g_zombies) if (exists(z.p)) z.at = at(z.p);
    int orders = 14, rioting = 0, shooting = 0;
    for (const Changed& x : g_changed) { rioting += x.what == RIOTING; shooting += x.what == SURVIVOR; }
    for (const Person& q : g_people) {
        if (orders <= 0) break;
        if (q.ally || !exists(q.p) || contains(g_bitten, q.p) || contains(g_zombies, q.p) || isRunner(q.p) || onPatrol(q.p)) continue;
        Changed* x = changed(q.p);
        if (x && now < x->next) continue;
        const Zombie* z = nearestZombie(q.at, q.cop && g_heat ? 60.f : plan().fear);
        Ped target;
        int what = RUNNING;
        if (q.cop && g_heat) {
            what = POLICE;
            if (z && exists(z->p) && !(g_stage >= 4 && rnd(3) == 0)) target = z->p;
            else if (g_stage >= 3)  // order has gone: rioters at first, then anybody
                for (int i = 0; i < 6 && !target.valid(); ++i) {
                    const Person& o = g_people[size_t(rnd(int(g_people.size())))];
                    const Changed* y = changed(o.p);
                    if (!o.ally && !o.riding && o.p != q.p && exists(o.p) && !contains(g_bitten, o.p) && (g_stage >= 4 || (y && y->what == RIOTING))) target = o.p;
                }
            if (!target.valid()) continue;
        } else if (q.riding) {
            // Stuck in slow traffic with the dead around: out and away.
            if (g_stage < 2 || !z || rnd(2)) continue;
            const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(q.p, FALSE);
            if (!exists(v) || ENTITY::GET_ENTITY_SPEED(v) > 6.f) continue;
            TASK::TASK_LEAVE_ANY_VEHICLE(q.p, 0, 0);
        } else if ((x && x->what == RIOTING) || (rioting < plan().rioters && rnd(3) == 0)) {
            what = RIOTING;
            for (int i = 0; i < 4 && !target.valid(); ++i) {
                const Person& o = g_people[size_t(rnd(int(g_people.size())))];
                if (!o.ally && !o.riding && o.p != q.p && exists(o.p) && !contains(g_bitten, o.p) && dist(o.at, q.at) < 30.f) target = o.p;
            }
            if (!target.valid()) continue;
            if (!x) ++rioting;
        } else if (z && ((x && x->what == SURVIVOR) || (!x && shooting < kWar[g_stage].survivors && rnd(3) == 0))) {
            what = SURVIVOR;  // had a gun at home
            target = z->p;
            if (!exists(target)) continue;
            if (!x) ++shooting;
        } else if (!z || (x && x->what == SURVIVOR) || rnd(g_stage ? 25 : 8) == 0) continue;  // a few don't believe it yet
        if (!x) {
            if (g_changed.size() >= 80) continue;
            g_changed.push_back({q.p, what, 0, false});
            x = &g_changed.back();
        }
        const bool fled = x->next && x->what == RUNNING;
        x->what = what;
        x->next = now + (what == RUNNING ? 4000 : 5000) + rnd(2500);
        --orders;
        if (what == RUNNING) {
            if (q.riding || !z || !exists(z->p) || PED::IS_PED_RAGDOLL(q.p)) continue;
            const float d = dist(z->at, q.at);
            if (g_stage && d < 18.f && rnd(16) == 0) {  // trips, with them close behind
                knockFor(q.p, 600, 1300);
                scream(q.p);
            } else if (fled && ENTITY::GET_ENTITY_SPEED(q.p) < 0.8f && d < 45.f) {  // told to flee, and stands there
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(q.p, TRUE);
                runTo(q.p, elsewhere(q.at));
            } else TASK::TASK_FLEE_PED(q.p, z->p, 0, 0);
        } else {
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(q.p, TRUE);
            if (what == SURVIVOR && !x->armed) {
                x->armed = true;
                ENTITY::SET_ENTITY_AS_MISSION_ENTITY(q.p, TRUE, TRUE);  // not left in the street with a gun: taken away at the end
                WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(q.p, category("", "loadout_cheat_basic_weapons"), category("", "loadout"));
                for (int on : {7, 23, 43}) PED::SET_PED_COMBAT_ATTRIBUTES(q.p, on, TRUE);
                for (int off : {8, 15}) PED::SET_PED_COMBAT_ATTRIBUTES(q.p, off, FALSE);
            }
            if (!PED::IS_PED_IN_COMBAT(q.p, target)) TASK::TASK_COMBAT_PED(q.p, target, 0, 0, 0, 0);
        }
    }
}
// Burning cars and car alarms, away from you and from anything a mission put there. (The fires are in buildings: warzone.h.)
void wreck(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG nextCar = 0, nextAlarm = 0;
    if (arriving) nextCar = std::min(nextCar, now);
    if (g_stage >= 1 && g_stage < kLast && now >= nextAlarm) {
        nextAlarm = now + 9000;
        for (const Car& v : g_cars)
            if (!v.used && exists(v.v) && !contains(g_alarms, v.v) && g_alarms.size() < size_t(3 * g_stage) && nearestZombie(v.at, 25.f)) {
                VEHICLE::SET_VEHICLE_ALARM(v.v, TRUE);
                g_alarms.push_back(v.v);
                break;
            }
    }
    if (int(g_burnt.size()) < plan().cars && now >= nextCar)
        for (const Car& v : g_cars) {
            const float d = dist(v.at, c);
            if (v.used || d < 22.f || !exists(v.v) || contains(g_burnt, v.v) || contains(g_yours, v.v) || nearStory(v.at, 25.f)) continue;
            if (std::any_of(g_squads.begin(), g_squads.end(), [&](const Squad& o) { return !o.men.empty() && exists(o.men[0].p) && dist(at(o.men[0].p), v.at) < 14.f; })) continue;
            if (std::any_of(g_yours.begin(), g_yours.end(), [&](const Vehicle& y) { return exists(y) && dist(at(y), v.at) < 12.f; })) continue;
            const bool blast = g_stage >= 2 && d > 32.f && rnd(g_stage >= 4 ? 2 : 3) == 0;
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v.v, TRUE, TRUE);
            g_burnt.push_back(v.v);
            g_left.erase(std::remove(g_left.begin(), g_left.end(), v.v), g_left.end());
            addFx(CARFIRE, 0, v.at, 0, 1.2f, v.v);
            if (blast) FIRE::ADD_EXPLOSION(v.at, 0, 1.0f, TRUE, FALSE, 0.4f);
            else VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v.v, -200.f);  // below zero the engine burns, and in the end it goes up
            nextCar = now + 14000 - 2600 * std::min(g_stage, 4);
            logf("outbreak: a car %s, %.0f m away", blast ? "blows up" : "burns", d);
            break;
        }
}
void bringPolice(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG next = 0;
    if (arriving) next = std::min(next, now + 1500);
    size_t cops = g_police.size();
    for (const Order& o : g_orders) cops += o.police;
    if (!g_heat || now < next || int(cops) >= (g_extra ? officersMost() / 2 : officersMost()) ||  // the other half comes by car
         g_zombies.empty()) return;
    for (int i = 0; i < 8 && !g_people.empty(); ++i) {  // where somebody walks, out of your sight
        const Person& q = g_people[size_t(rnd(int(g_people.size())))];
        const float d = dist(q.at, c);
        if (q.riding || d < 28.f || d > 75.f || !exists(q.p) || ENTITY::IS_ENTITY_ON_SCREEN(q.p) || INTERIOR::GET_INTERIOR_FROM_ENTITY(q.p)) continue;
        Vector3 v = q.at;
        v.x += 1.3f;
        order(g_heat >= 4 && rnd(2) ? kTacticalKeys[rnd(2)] : kPoliceKeys[rnd(4)], v, float(rnd(360)), true);
        next = now + 8000 - 1200 * g_heat;
        return;
    }
    next = now + 1500;
}

// ---- A place you come to ----------------------------------------------------------------------------------------------
// It has been going on here as long as anywhere else: the numbers of the stage are made up at once, out of your sight where
// possible. People turn on the spot, in their own bodies (nothing to load), and more are put on the road ahead of a car.
ULONGLONG g_arriveUntil = 0;
void arrive(const Vector3& c, ULONGLONG now) {
    static Vector3 last;
    static ULONGLONG lastAt = 0;
    if (lastAt && now - lastAt < 4000) {
        const float d = flat(c, last);
        g_going = d > 6.f && d < 200.f ? vec((c.x - last.x) / d, (c.y - last.y) / d, 0) : Vector3{};
    }
    last = c;
    lastAt = now;
    if (flat(c, g_home) < 90.f) return;
    if (now >= g_arriveUntil) logf("outbreak: a new place, filling it in");
    g_home = c;
    g_arriveUntil = now + 9000;
}
// In your view, as near as can be told? Then nobody is put there.
bool inView(const Vector3& v, const Vector3& c) {
    const float z = CAM::GET_GAMEPLAY_CAM_ROT(2).z, d = std::max(1.f, flat(v, c));  // radians
    return (-std::sin(z) * (v.x - c.x) + std::cos(z) * (v.y - c.y)) / d > 0.45f;
}
// Not arriving: only when the street has emptied, so there is nobody left to bite. More of them come wandering in.
void fill(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG next = 0;
    if (now < next || g_seconds < 20 || coming() >= (arriving ? std::min(most(), least() + least() / 3) : least())) return;
    if (!arriving && (g_stage < 1 || (g_people.size() > 8 && coming() * 5 > least() * 4))) return;
    next = now + 250;
    const Person* pick = nullptr;
    bool hidden = false;
    if (arriving) for (const Person& q : g_people) {
        const float d = dist(q.at, c);
        const Changed* x = changed(q.p);
        if (q.ally || q.riding || q.cop || (x && x->armed) || d < 18.f || !exists(q.p) || contains(g_bitten, q.p) || contains(g_zombies, q.p)) continue;
        const bool unseen = !ENTITY::IS_ENTITY_ON_SCREEN(q.p);
        if ((!unseen && d < 40.f) || (pick && hidden && !unseen)) continue;
        if (pick && hidden == unseen && rnd(2)) continue;
        pick = &q;
        hidden = unseen;
    }
    if (pick) {
        const Ped p = pick->p;
        for (size_t i = 0; i < g_changed.size(); ++i)
            if (g_changed[i].p == p) { g_changed.erase(g_changed.begin() + i); break; }
        becomeZombie(p, false);
        ++g_turned;
        return;
    }
    if (g_orders.size() >= 4) return;
    next = now + (arriving ? 500 : 1000);
    // Nobody to turn: a spot on a road, ahead of you if you are going somewhere.
    Vector3 v;
    float head = 0;
    if (!roadSpot(c, arriving ? 75.f : 60.f, arriving ? 140.f : 110.f, arriving, &v, &head)) return;
    v.x += float(rnd(8) - 4);
    v.y += float(rnd(8) - 4);
    if (flat(v, c) < 35.f) return;
    order(g_zombiesOk == 0 ? kPlainKey : kZombieKeys[rnd(kZombieKinds)], v, float(rnd(6)), false);
}

// Now and then the big one, and in the dead world a whole herd. One giant a time, out of your sight, and not before the police stage.
ULONGLONG g_giantAt = 0, g_herdAt = 0;
void special(const Vector3& c, ULONGLONG now) {
    if (g_stage < 2) return;
    if (!g_giantAt) g_giantAt = now + 60000 + rnd(60000);
    if (!g_herdAt) g_herdAt = now + 45000;
    Vector3 v;
    float head = 0;
    if (now >= g_giantAt && g_zombiesOk == 1 && g_orders.size() < 4) {
        if (std::any_of(g_zombies.begin(), g_zombies.end(), [](const Zombie& z) { return z.giant; })) { g_giantAt = now + 60000; return; }
        if (!roadSpot(c, 45.f, 85.f, false, &v, &head)) return;
        g_giantAt = now + 380000 + rnd(240000);
        order(kGiantKey, v, head, false);
        logf("outbreak: the giant, %.0f m away", flat(v, c));
        return;
    }
    if (g_stage == kLast && now >= g_herdAt && g_orders.empty() && coming() + 5 < most()) {
        if (!roadSpot(c, 60.f, 110.f, false, &v, &head)) return;
        g_herdAt = now + 70000 + rnd(50000);
        for (int i = 0; i < 6; ++i) order(g_zombiesOk == 0 ? kPlainKey : kZombieKeys[rnd(kZombieKinds)], vec(v.x + float(rnd(70) - 35) / 10.f, v.y + float(rnd(70) - 35) / 10.f, v.z), head, false);
        logf("outbreak: a herd, %.0f m away", flat(v, c));
    }
}

// ---- Start, stop, every tick ------------------------------------------------------------------------------------------
int starsNow() { return PLAYER::GET_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX()); }  // takes the player's number, not his ped
void holdStars() {  // none for shooting the dead: no new stars while it runs. Ones you already have stay yours to lose.
    if (!g_on || !g_noStars || starsNow() != 0) return;
    const int cap = PLAYER::GET_MAX_WANTED_LEVEL();  // in sandbox looked at anew each time: a race or Never Wanted that ends puts it up again
    if (cap <= 0 || (g_starCap >= 0 && !inSand())) return;  // off already (Never Wanted); or in the story, where it may be a mission that wants stars
    if (g_starCap < 0) g_starCap = cap;
    PLAYER::SET_MAX_WANTED_LEVEL(0);
}
void freeStars() {
    if (g_starCap > 0 && PLAYER::GET_MAX_WANTED_LEVEL() == 0) PLAYER::SET_MAX_WANTED_LEVEL(std::min(g_starCap, 5));
    g_starCap = -1;
}
void calm(const Ped& p) {
    if (!exists(p) || player(p)) return;
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, FALSE);
    PED::SET_PED_KEEP_TASK(p, FALSE);
    TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);
}
void stop(const char* why, bool tell) {
    if (!g_on) return;
    g_on = false;
    ++g_run;
    int gone = 0;
    for (const Zombie& z : g_zombies) gone += exists(z.p);
    std::vector<Ped> left;
    auto away = [&](const Ped& p) { if (!removeEntity(p)) left.push_back(p); };
    clearPanic();
    clearSquads();
    for (const Zombie& z : g_zombies) away(z.p);
    for (const Ped& p : g_bodies) away(p);
    for (const Ped& p : g_police) away(p);
    for (const Bitten& b : g_bitten)
        if (b.armed) away(b.p);
        else if (exists(b.p)) {  // never turned: on their feet, as they were
            ENTITY::SET_ENTITY_INVINCIBLE(b.p, FALSE);
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(b.p, FALSE, FALSE);
            calm(b.p);
            Entity ref = b.p;
            ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&ref));
        }
    for (const Changed& x : g_changed) {
        if (x.armed) away(x.p);
        else calm(x.p);
    }
    logf("outbreak: %zu buildings put out, %zu aircraft gone", g_blazes.size(), g_flights.size() + g_wrecks.size());
    clearAir();
    restoreCity();
    for (const Vehicle& v : g_wrecks) if (!contains(g_yours, v)) removeEntity(v, true);
    for (const Blaze& b : g_blazes)
        for (int k = 0; k < b.n; ++k) g_fires.push_back({b.at[k], 0});
    g_blazes.clear();
    g_wrecks.clear();
    keepKarma();
    g_karmaUntil = GetTickCount64() + 12000;  // what the game still counts afterwards
    for (const Vehicle& v : g_alarms) if (exists(v)) VEHICLE::SET_VEHICLE_ALARM(v, FALSE);
    for (const Vehicle& v : g_burnt) {
        if (!exists(v) || contains(g_yours, v)) continue;
        FIRE::STOP_ENTITY_FIRE(v, TRUE, TRUE);
        g_fires.push_back({at(v), 0});
        removeEntity(v, true);
    }
    for (const Spot& f : g_fires) FIRE::STOP_FIRE_IN_RANGE(f.at, 12.f);
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (exists(me)) {
        FIRE::STOP_FIRE_IN_RANGE(at(me), 180.f);
        GRAPHICS::REMOVE_DECALS_IN_RANGE(at(me), 90.f);  // the blood
    }
    for (uint64_t k : kZombieKeys) releaseModel(k);  // the models can go, each requested one once
    for (uint64_t k : kHeliKeys) releaseModel(k);
    for (uint64_t k : {kJetKey, kPilotKey, kPlainKey, kGiantKey, kLinerKeys[0], kLinerKeys[1]}) releaseModel(k);
    while (!g_modelsAsked.empty()) releaseModel(g_modelsAsked.front());
    freeStars();
    logf("outbreak: stopped (%s) after %.0f s: %d zombies taken away, %d turned, %d killed, %zu fires, %zu cars, %zu people calmed", why, g_seconds, gone,
         g_turned, g_killed, g_fires.size(), g_burnt.size(), g_changed.size());
    if (tell && g_small) notify("The zombies are gone");
    else if (tell) {
        char msg[120];
        snprintf(msg, sizeof msg, "Outbreak over: %d zombie%s gone, the fires are out and the lights are on", gone, gone == 1 ? "" : "s");
        notify(msg);
    }
    g_zombies.clear(); g_bitten.clear(); g_changed.clear(); g_police.clear(); g_burnt.clear(); g_alarms.clear();
    g_orders.clear(); g_people.clear(); g_cars.clear(); g_story.clear(); g_safe.clear(); g_yours.clear();
    g_bodies = left;                             // for a few seconds more: what wouldn't go, and fires that flare up again
    g_sweepUntil = GetTickCount64() + 8000;
}
// ---- A save was loaded ------------------------------------------------------------------------------------------------
// The outbreak belongs to the game it was started in. Everything it made went with the old world, and what it remembers could now
// mean something else, a mission's even: so then it is forgotten, not touched.
void forgetWorld() {
    g_zombies.clear(); g_bodies.clear(); g_police.clear(); g_bitten.clear(); g_changed.clear(); g_wrecks.clear(); g_blazes.clear();
    g_fires.clear(); g_alarms.clear(); g_burnt.clear(); g_yours.clear(); g_flights.clear(); g_falling.clear(); g_orders.clear();
    g_fx.clear(); g_columns.clear(); g_left.clear(); g_quits.clear(); g_lamps.clear(); g_fronts.clear();
    g_squads.clear(); g_rides.clear();
    g_runners.clear(); g_fleers.clear(); g_frantic.clear(); g_patrols.clear(); g_shocks.clear();
}
bool g_loadingBefore = false;  // what the loading screen's answer was when this began
void watchLoad(ULONGLONG now, bool gap) {
    static int lastTimer = 0;
    static Ped lastMe;
    const int timer = MISC::GET_GAME_TIMER();
    const Ped me = PLAYER::PLAYER_PED_ID();
    const bool back = timer < lastTimer - 1000, other = !(me == lastMe);
    lastTimer = timer;
    lastMe = me;
    if (!g_on && !g_karmaOn && now >= g_sweepUntil) return;
    const bool loading = !g_loadingBefore && DLC::GET_IS_LOADING_SCREEN_ACTIVE();
    int there = 0;
    for (const Zombie& z : g_zombies) there += exists(z.p) && dist(at(z.p), z.at) < 25.f;
    bool rules = false;
    uint32_t kinds = 0;
    if (gap && g_blocking && blockedNow(&kinds)) {  // a load brings the save's own; the story only ever changes a few
        int n = 0;
        for (uint32_t k = kinds; k; k &= k - 1) ++n;
        rules = n < 16;
    }
    const bool gone = gap && other && !g_zombies.empty() && !there;  // not only gone: a long way off in one go does that too
    if (!loading && !back && !rules && !gone) return;
    logf("outbreak: a save was loaded (loading screen %d, clock back %d, rules %d, all gone %d, somebody else %d; %d of %zu still there)", loading, back, rules,
         gone, other, there, g_zombies.size());
    forgetKarma();
    if (g_zombies.empty() ? !loading || other : there * 2 < int(g_zombies.size())) forgetWorld();
    const bool was = g_on;
    stop("a save was loaded", false);
    if (was) notify("Outbreak: off, because a save was loaded");
}
size_t mostNow() { return g_small ? 10 : most() + 6; }
const char* begin(bool few, int kind, const Vector3* where, float heading) {  // null: one is coming
    if (!guardOpen() || !usable()) return "Outbreak: this game version isn't supported";
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me) || down(me) || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return "Outbreak: not now";
    if (g_on && g_small && !few) {  // from a few zombies to the whole thing
        g_small = false;
        g_seconds = 0;
        holdStars();
        notify("Outbreak: it spreads from here");
    }
    if (!g_on) {
        g_on = true;
        g_small = few;
        ++g_run;
        g_loadingBefore = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != 0;
        g_seconds = 0;
        g_stage = g_turned = g_killed = g_bitYou = g_lame = 0;
        if (!g_karmaOn) noteKarma();  // still held from one just ended: that is the score to keep
        g_home = at(me);
        beginCity(g_home);
        beginPanic();
        g_giantAt = g_herdAt = g_nextSquad = 0;
        g_arriveUntil = 0;
        g_held = false;
        g_graceUntil = GetTickCount64() + 2500;  // a moment to run
        g_loudUntil = 0;
        g_fires.clear();
        g_bodies.clear();
        g_sweepUntil = 0;
        if (!few) holdStars();
        notify(few ? "Zombies: End It in the spawn menu takes them away" : "Outbreak: patient zero. End It in the spawn menu ends it");
    } else if (coming() >= mostNow()) return "That's as many zombies as fit for now";
    const uint64_t key = kind == 2 ? kGiantKey : kind == 3 || g_zombiesOk == 0 ? kPlainKey : kZombieKeys[kind == 1 ? kWoman : 0];
    if (where) return order(key, *where, heading, false), nullptr;
    Vector3 off;
    off.y = PED::IS_PED_IN_ANY_VEHICLE(me, TRUE, TRUE, TRUE) ? 12.f : 6.f;  // in front of you
    const Vector3 v = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, off);
    order(key, v, ENTITY::GET_ENTITY_HEADING(me), false);
    return nullptr;
}
void press() { if (const char* const why = begin(false, rnd(kZombieKinds), nullptr, 0)) notify(why); }
int listDead(uint64_t* out, int most) {  // for the sandbox; -1: nothing is going on
    if (!g_on) return -1;
    if (!guardOpen() || !usable() || most < 0 || most > 4096) return -1;
    int n = 0;
    for (const Zombie& z : g_zombies) {
        if (!exists(z.p)) continue;
        if (out && n < most) out[n * 2] = z.p.a, out[n * 2 + 1] = z.p.b;
        ++n;
    }
    return n;
}
bool g_rest = false;  // the sandbox's "Stop People Thinking": everybody waits
void tick(ULONGLONG now, double dt) {
    static ULONGLONG nextLook = 0, nextCrowd = 0, nextSweep = 0, nextElsewhere = 0, nextTidy = 0, nextWar = 0, nextKarma = 0, lastTick = 0;
    const bool gap = now - lastTick > 1000;  // the game was paused
    lastTick = now;
    watchLoad(now, gap);
    if (g_karmaOn && now >= nextKarma) {
        nextKarma = now + 400;
        if (g_on || now < g_karmaUntil) keepKarma();
        else {
            logf("outbreak: criminal profile left at %.1f, %.1f (put back %d times)", scoreOf(0), scoreOf(1), g_karmaSaves);
            letGoKarma();
        }
    }
    if (!g_on) {
        if (now >= g_sweepUntil || now < nextSweep) return;
        nextSweep = now + 700;
        for (const Spot& f : g_fires) FIRE::STOP_FIRE_IN_RANGE(f.at, 12.f);
        g_bodies.erase(std::remove_if(g_bodies.begin(), g_bodies.end(), [](const Ped& p) { return removeEntity(p); }), g_bodies.end());
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    // A cutscene, a black screen, or you are down: it waits.
    if (g_rest || !exists(me) || !CAM::IS_GAMEPLAY_CAM_RENDERING() || CAM::IS_SCREEN_FADED_OUT() || down(me)) {
        if (g_held) return;
        g_held = true;
        clearAir();
        holdSquads();
        clearMoving();
        for (Zombie& z : g_zombies)  // and nobody goes for you meanwhile
            if (exists(z.p)) {
                TASK::CLEAR_PED_TASKS(z.p, FALSE, FALSE);
                z.prey = Ped{};
                z.did = -1;
                z.order = z.fromAt = 0;
            }
        return;
    }
    if (g_held) {
        g_held = false;
        g_graceUntil = now + 4000;
    }
    if (PED::IS_PED_SHOOTING(me)) g_loudUntil = now + 8000;
    runOrders(now);
    if (!g_on) return;
    if (!g_small) g_seconds += std::min(dt, 0.25) * kPaces[g_pace];
    const int s = stageAt(int(g_seconds));
    if (s > g_stage) {
        g_stage = s;
        notify(plan().said);
        for (Zombie& z : g_zombies)
            if (z.giant) continue;
            else if (g_stage == kLast) z.speed = rnd(100) < plan().runners ? 3.f : plan().pace;  // they have all the time in the world
            else if (z.speed < plan().pace) z.speed = plan().pace;
    }
    const Vector3 c = at(me);
    if (gap) for (Zombie& z : g_zombies) z.fromAt = 0;
    if (!g_small) {
        fly(c, now, float(std::min(dt, 0.1)));
        traffic();
        glow(c, now);
        lights(now);
    }
    if (now >= nextLook) {
        nextLook = now + (now < g_arriveUntil ? 600 : 1300);
        if (!g_small) {
            holdStars();
            arrive(c, now);
        }
        look(me, c);
        return;  // that was enough for one tick
    }
    const bool arriving = now < g_arriveUntil;
    static int turns = 0;
    if (!g_small) {
    switch (++turns % 8) {  // one of these a tick
        case 0: tendFx(now); break;
        case 1: abandon(c, arriving, now); break;
        case 2: strew(c, arriving, now); break;
        case 3: power(now); mood(now); heat(now); break;
        case 4: spread(c, now); bringRunners(c, arriving, now); break;
        case 5: skyline(c, now); special(c, now); break;
        case 6: bringSquad(c, now); bringPatrol(c, arriving, now); break;
        default: squads(me, c, now); bringFleers(c, arriving, now); break;
    }
    switch (turns % 4) {
        case 0: tendRunners(c, now); break;
        case 1: panicDrive(c, now); break;
        case 2: tendFleers(c, now); tendPatrols(c, now); break;
        default: screams(c, now); shock(c, now); break;
    }
    if (turns % 8 == 3) squads(me, c, now);
    if (!g_on) return;
    fill(c, arriving, now);
    if (now >= nextWar) {
        nextWar = now + (arriving ? 350 : 800);
        war(c, arriving, now);
        return;
    }
    if (now >= nextCrowd) {
        nextCrowd = now + (arriving ? 450 : 800);
        crowd(now);
        wreck(c, arriving, now);
        bringPolice(c, arriving, now);
        return;
    }
    } else if (g_zombies.empty() && g_orders.empty() && now >= g_jobUntil && g_bodies.empty()) return stop("none left", false);
    // The bitten turn.
    for (size_t i = 0; i < g_bitten.size();) {
        Bitten& b = g_bitten[i];
        if (!exists(b.p)) { g_bitten.erase(g_bitten.begin() + i); continue; }
        if (now >= b.turnAt) {
            turn(b, now);
            if (!b.p.valid()) g_bitten.erase(g_bitten.begin() + i);
            break;  // one a tick
        }
        ++i;
    }
    // The zombies, a few a tick.
    int budget = 5;
    for (size_t i = 0; i < g_zombies.size() && budget > 0;) {
        Zombie& z = g_zombies[i];
        if (now < z.think) { ++i; continue; }
        --budget;
        if (!exists(z.p)) {
            logf("outbreak: the game took one away (last seen %.0f m off)", dist(z.at, c));
            g_zombies.erase(g_zombies.begin() + i);
            continue;
        }
        if (down(z.p)) {
            ++g_killed;
            logf("outbreak: %s killed, %.0f m away", z.giant ? "the giant" : "one", dist(at(z.p), c));
            if (z.giant) notify("Outbreak: the giant is down");
            g_bodies.push_back(z.p);
            g_zombies.erase(g_zombies.begin() + i);
            continue;
        }
        if (dist(at(z.p), c) > 150.f) {
            logf("outbreak: one left behind");
            removeEntity(z.p);
            g_zombies.erase(g_zombies.begin() + i);
            continue;
        }
        if (!think(z, me, c, now)) {  // it can't walk at all: somebody who can takes its place
            const Vector3 where = at(z.p);
            logf("outbreak: one can't walk whatever it is told%s", z.made ? ": an ordinary body instead" : "");
            if (z.giant) {
                removeEntity(z.p);
                g_zombies.erase(g_zombies.begin() + i);
                continue;
            }
            if (z.made) {
                removeEntity(z.p);
                g_zombies.erase(g_zombies.begin() + i);
                order(kPlainKey, where, float(rnd(6)), false);
                if (++g_lame >= 2 && !g_walked && g_zombiesOk == 1) {
                    g_zombiesOk = 0;
                    notify("Outbreak: the arcade zombies won't walk out here, so people turn in their own bodies");
                }
                continue;
            }
            z.tried = 0;
        }
        ++i;
    }
    if (now < nextTidy) return;
    nextTidy = now + 2000;
    if (!g_small) tidyCity(c);
    static int tidies = 0;
    if (++tidies % 8 == 0 && !g_zombies.empty()) {  // for the log: what they are up to
        int onYou = 0, onOthers = 0, walked = 0;
        float nearest = 999.f;
        for (const Zombie& z : g_zombies) {
            onYou += z.prey == me;
            onOthers += z.prey.valid() && !(z.prey == me);
            walked += z.moved;
            nearest = std::min(nearest, dist(z.at, c));
        }
        logf("outbreak: %zu zombies, %d after you, %d after others, %d have walked, nearest %.0f m; %zu people around, %d turned, %d bites on you",
             g_zombies.size(), onYou, onOthers, walked, nearest, g_people.size(), g_turned, g_bitYou);
    }
    for (size_t i = 0; i < g_police.size();) {
        const Ped p = g_police[i];
        const bool gone = !exists(p), dead = !gone && down(p), behind = !gone && !onPatrol(p) && dist(at(p), c) > 150.f;
        if (dead) g_bodies.push_back(p);
        if (behind && !dead) removeEntity(p);
        if (gone || dead || behind) g_police.erase(g_police.begin() + i);
        else ++i;
    }
    for (size_t i = 0; i < g_bodies.size();) {  // the fallen stay a while, then go when you aren't looking
        const bool go = !exists(g_bodies[i]) || ((g_bodies.size() > 14 || dist(at(g_bodies[i]), c) > 70.f) && !ENTITY::IS_ENTITY_ON_SCREEN(g_bodies[i]));
        if (go && removeEntity(g_bodies[i])) g_bodies.erase(g_bodies.begin() + i);
        else ++i;
    }
    g_changed.erase(std::remove_if(g_changed.begin(), g_changed.end(), [](const Changed& x) { return !exists(x.p); }), g_changed.end());
    g_alarms.erase(std::remove_if(g_alarms.begin(), g_alarms.end(), [](const Vehicle& v) { return !exists(v); }), g_alarms.end());
    g_burnt.erase(std::remove_if(g_burnt.begin(), g_burnt.end(), [&](const Vehicle& v) {
        if (!exists(v)) return true;
        if (dist(at(v), c) < 170.f || contains(g_yours, v)) return false;
        FIRE::STOP_ENTITY_FIRE(v, TRUE, TRUE);  // left behind: room for others
        FIRE::STOP_FIRE_IN_RANGE(at(v), 12.f);
        return removeEntity(v, true);
    }), g_burnt.end());
    for (size_t i = 0; i < g_fires.size();) {
        const bool behind = dist(g_fires[i].at, c) > 130.f;
        if (behind) FIRE::STOP_FIRE_IN_RANGE(g_fires[i].at, 12.f);
        if (behind || (now - g_fires[i].since > 15000 && FIRE::GET_NUMBER_OF_FIRES_IN_RANGE(g_fires[i].at, 8.f) <= 0)) g_fires.erase(g_fires.begin() + i);
        else ++i;
    }
    // It only gets worse, and it travels with you: too few left around, so it turns out somebody here was bitten too.
    if (!g_small && now >= nextElsewhere && g_seconds > 20 && coming() < least()) {
        nextElsewhere = now + 8000 - 1500 * std::min(g_stage, 4);
        const Person* pick = nullptr;
        for (const Person& q : g_people) {
            const float d = dist(q.at, c);
            if (q.ally || q.riding || q.cop || d < 14.f || d > 75.f || !exists(q.p)) continue;
            if (contains(g_bitten, q.p) || contains(g_zombies, q.p) || contains(g_changed, q.p) || onPatrol(q.p) || isRunner(q.p)) continue;
            if (!pick || (ENTITY::IS_ENTITY_ON_SCREEN(pick->p) && !ENTITY::IS_ENTITY_ON_SCREEN(q.p))) pick = &q;
        }
        if (pick) bite(*pick, nullptr, now);
    }
}
void KEROSENE_CALL pickSpawn(void*) { if (!guardOpen()) return; press(); }
void KEROSENE_CALL pickStop(void*) {
    if (!guardOpen()) return;
    if (g_on) stop("menu", true);
    else notify("Outbreak: nothing to stop");
}
void KEROSENE_CALL skipAhead(void*) {  // to the next stage, for those who can't wait
    if (!guardOpen()) return;
    if (!g_on || g_small) return notify("Outbreak: start one first, in the sandbox's spawn menu: People, Zombies");
    if (g_stage < kLast) {
        g_seconds = std::max(g_seconds, double(kStages[g_stage + 1].at));
        return notify("Outbreak: on to the next stage");
    }
    if (g_powerGone || !g_blackouts) return notify("Outbreak: this is the end already");
    g_hours = 24;  // the power goes for good
}
void KEROSENE_CALL setExtra(void*, int32_t on) {
    if (!guardOpen()) return;
    g_extra = on != 0;
    if (!on) clearMoving();
}
void KEROSENE_CALL setGroups(void*, int32_t on) {
    if (!guardOpen()) return;
    g_groups = on != 0;
    if (!on) clearSquads();
}
void KEROSENE_CALL setBlackouts(void*, int32_t on) {
    if (!guardOpen()) return;
    g_blackouts = on != 0;
    if (!on) restorePower();
    g_powerGone = false;
}
void KEROSENE_CALL setSmoke(void*, int32_t on) {
    if (!guardOpen()) return;
    g_smoke = on != 0;
    if (on) return;
    for (Fx& f : g_fx) endFx(f);
    g_fx.clear();
    g_columns.clear();
    clearHaze();
}
void KEROSENE_CALL setMap(void*, int32_t i) {
    if (!guardOpen()) return;
    if (i < 0 || i > 3) return;
    g_map = i;
    clearMap();
}
void KEROSENE_CALL setPace(void*, int32_t i) { if (!guardOpen()) return; if (i >= 0 && i < 4) g_pace = i; }
void KEROSENE_CALL setMost(void*, int32_t i) { if (!guardOpen()) return; if (i >= 0 && i < 3) g_most = i; }
void KEROSENE_CALL setYou(void*, int32_t i) { if (!guardOpen()) return; if (i >= 0 && i < 3) g_you = i; }
void KEROSENE_CALL setAir(void*, int32_t on) {
    if (!guardOpen()) return;
    g_air = on != 0;
    if (!g_air) clearAir();
}
void KEROSENE_CALL setBombs(void*, int32_t on) { if (!guardOpen()) return; g_bombs = on != 0; }
void KEROSENE_CALL setKarma(void*, int32_t on) {
    if (!guardOpen()) return;
    g_keepKarma = on != 0;
    if (!on) letGoKarma();
    else if (g_on && !g_karmaOn) noteKarma();
}
void KEROSENE_CALL setSwap(void*, int32_t on) { if (!guardOpen()) return; g_swap = on != 0; }
void KEROSENE_CALL setStars(void*, int32_t on) {
    if (!guardOpen()) return;
    g_noStars = on != 0;
    if (!g_noStars) freeStars();
}
void KEROSENE_CALL status(void*, char* out, uint32_t n) {
    if (g_on) snprintf(out, n, "%s, %d:%02d, wanted level %d of 5: %zu zombies, %d turned, %d killed. With you: %d. Power: %s", plan().name, int(g_seconds) / 60, int(g_seconds) % 60, g_heat, g_zombies.size(), g_turned, g_killed, friends(),
                       g_powerGone ? "gone" : g_farOff || g_nearOff ? "failing" : "on");
    else snprintf(out, n, "none");
}
}  // namespace outbreak
