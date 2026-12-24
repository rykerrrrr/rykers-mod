// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// races_off.h: what stands in for races.h in a build without races (RYKERS_RACES 0, edition.h: the public one). The same names, and no race is ever on.
// Included by menu.h in races.h's place, inside its namespace. A name races.h gives to other files needs its line here too.
//
// Left from a build that has them: Rykers\explored.txt (the squares of the map you've been on) stays as it is, and nothing is written to it. A build with addon
// scripts (RYKERS_SCRIPTS) goes on with that file: game modes put nobody in a place they don't know (known.h).
// A friend whose game has races: their messages are heard and nothing comes of it (hearRace), and their race goes on without this game.
// ---- Small helpers that live in races.h and others use: the same here ----
bool friends() { return together() && !g_double; }
int mySlot() { return friends() ? g_net.slot() : 0; }
float flat(const Vector3& a) { return std::sqrt(a.x * a.x + a.y * a.y); }
Vector3 ahead(float h) { return vec(-std::sin(h), std::cos(h), 0); }
bool roadPoint(const Vector3& near_, Vector3* at, float* h) {  // life.h: the nearest road point, and the way its lane runs
    alignas(16) float pos[4] = {}, hdg[4] = {};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(near_, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE)) return false;
    if (!std::isfinite(pos[0] + pos[1] + pos[2]) || (pos[0] == 0 && pos[1] == 0 && pos[2] == 0)) return false;
    static bool degrees = false;
    *at = vec(pos[0], pos[1], pos[2]);
    *h = std::isfinite(hdg[0]) ? hdg[0] : 0;
    if (std::fabs(*h) > 6.5f) degrees = true;  // not radians, then
    if (degrees) *h /= kDegrees;
    return true;
}
// ball.h
int seatsOf(const Entity& car) { return std::min(15, std::max(0, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car))); }
bool friendHas(const Entity& car, ULONGLONG t) {  // a friend drives it, did a moment ago (a hitch, or they stand beside it), or sits in it: nothing to take away
    const Ref r = refOf(car);
    if (r.who == kOwn && (g_own[r.slot].holder >= 0 || (g_own[r.slot].heldAt && t < g_own[r.slot].heldAt + 5000))) return true;
    for (int i = -1; i < seatsOf(car); ++i) if (friendAt(VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i)) >= 0) return true;
    return false;
}
bool cityCar(const Entity& e, ULONGLONG t) {  // just one of the city's: nothing of yours, a friend's or the story's, and nobody of those in it
    if (!exists(e) || !isCar(e) || mine(e) || theirs(e)) return false;
    if (gamesOwn(e) || e == PLAYER::GET_PLAYERS_LAST_VEHICLE() || PED::IS_PED_IN_VEHICLE(me(), e, TRUE, FALSE, FALSE)) return false;  // the story's or a mission's (poptype.h), and yours
    if (friendHas(e, t) || std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return l.a == e || l.b == e; })) return false;
    for (int i = -1; i < seatsOf(e); ++i) {
        const Entity man = VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, i);
        if (exists(man) && (mine(man) || !mayTouch(man))) return false;
    }
    return true;
}
// ---- The races ----
enum { RACE_NEW = 700, RACE_LAST = 717 };                   // game modes: the options that are locked in one. As in races.h (test\norace.py looks)
enum Phase : uint8_t { P_NONE };
struct NoRace { Phase phase = P_NONE; uint8_t order[net::kSlots] = {}; } g_race;  // places.h, game modes
struct NoCar { Entity car; bool done = false; } g_mine;     // ball.h, life.h
struct NoKept { Ped on; } g_kept;                           // menu.h keptSafe
Entity g_cameIn;
std::vector<Entity> g_raceMade, g_going;                    // always empty
constexpr int kNoPlace = 255;
bool racing() { return false; }
bool countsRacing() { return false; }  // about the mod's own races only. What watches the game's missions is elsewhere and in every build
bool raceKeeps() { return false; }
bool raceCarKept(const Entity&) { return false; }
void exploreTick(ULONGLONG, bool) {}
void racesTick(bool, bool, bool, bool, ULONGLONG) {}
void raceLeaving() {}
void racesUnloading() {}
void racesReloaded() {}
void raceText() {}
bool raceAct(const Item&) { return false; }
int areaBox(uint64_t key);  // areaa.h
int raceBox(uint64_t key) { return areaBox(key); }
bool hearRace(int from, net::In in, ULONGLONG) {
    // A host with Only Places We All Know asks every game which squares of the map its player has been on, and no answer counts as a no: that friend could never
    // set up a race while this game is there. Nobody races here, so nothing can be shown too early: every square is fine. The rest is not for this game.
    enum : uint8_t { R_ASK = 4, R_KNOW = 5 };  // as in races.h
    const uint8_t what = in.get<uint8_t>();
    if (!in.ok) return false;
    if (g_double || what != R_ASK || from != 0 || g_net.role() != net::IN_GAME) return true;
    const uint32_t id = in.get<uint32_t>();
    const uint16_t at = in.get<uint16_t>();
    const size_t n = in.get<uint8_t>();
    if (!in.ok || n > 250 || in.n != n * 4) return false;
    uint8_t bits[32];
    memset(bits, 0xFF, sizeof bits);
    net::Out o;
    o.put(uint8_t(R_KNOW)).put(id).put(at).put(uint8_t(n)).bytes(bits, (n + 7) / 8);
    say(S_RACE, o);
    return true;
}
