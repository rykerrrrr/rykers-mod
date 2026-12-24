// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A car or a person of the city that a tool ties something of yours to. Included by tools.h, inside menu.h's namespace.
//
// What the mod makes is a mission entity: the game leaves it alone. The city's own cars and people aren't: the game takes them away when it likes, a car
// with whoever sits in it. So while a tie holds one, it and who sits in it are mission entities too. They are never on g_made: Z and Remove Everything
// don't take them. Once nothing of yours holds it any more, or sandbox ends or is put away, the game gets it back (SET_ENTITY_AS_NO_LONGER_NEEDED); after
// a load it is only forgotten.
// The game's numbers are in poptype.h: the city's say 6, the game's permanent ones 7, a script's 8 (GTA V: 5, 6, 7).
// SET_ENTITY_AS_MISSION_ENTITY makes only the city's ones the calling script's; a script's own it takes away from that script only with its 3rd argument
// TRUE: so FALSE here, and a script's own is never held nor given back (it would be gone for its mission). Test 6 held no street car at all: 6 was taken
// for "the game keeps it by itself".
struct CityKept { Entity e, car; uint64_t model; bool held; const char* what; ULONGLONG since; Vector3 at; float fast; };  // car: the one it sits in, for who was in it
std::vector<CityKept> g_cityKept;  // also those the game wouldn't let be held: to tell in the log if they go
constexpr size_t kMostKept = 60;
int g_keptSaid = 0;  // lines in the log, at most kCitySays
constexpr int kCitySays = 80;  // held, given back, not held
bool citySays() { return g_keptSaid < kCitySays && (++g_keptSaid < kCitySays || (logf("city: (that's enough about cars and people of the city)"), false)); }
bool cityKept(const Entity& e) {
    return e.valid() && std::any_of(g_cityKept.begin(), g_cityKept.end(), [&](const CityKept& k) { return k.e == e && k.held; });
}
bool cityKnown(const Entity& e) {
    return e.valid() && std::any_of(g_cityKept.begin(), g_cityKept.end(), [&](const CityKept& k) { return k.e == e; });
}
bool cityMay(const Entity& e) {  // one of the city's: nobody of the story, no player, nothing of yours or a friend's
    return e.valid() && exists(e) && !mine(e) && !theirs(e) && !cityKnown(e) && popOf(e) != POP_KEPT && !(isPed(e) && PED::IS_PED_A_PLAYER(e)) && (isCar(e) || isPed(e)) &&
           !weMade(e) && friendAt(e) < 0;  // made by the mod and on no list (a friend's body, a racer, a co-op ride): ours already, never to be given to the game, whatever type the game says
}
bool yoursToo(const Entity& e) {  // your own car in the story is never held nor given back: races.h cityCar does the same
    if (!isCar(e)) return false;
    return popOf(e) == POP_KEPT || e == PLAYER::GET_PLAYERS_LAST_VEHICLE() || PED::IS_PED_IN_VEHICLE(me(), e, TRUE, FALSE, FALSE);  // 7: permanent
}
const char* cityWhat(const Entity& e) { return isCar(e) ? "car" : "person"; }
void keepOne(const Entity& e, const Entity& car) {
    if (!cityMay(e) || g_cityKept.size() >= kMostKept) return;
    const unsigned long long key = static_cast<unsigned long long>(keyOf(e));
    const int type = int(ENTITY::GET_ENTITY_POPULATION_TYPE(e));
    if (yoursToo(e)) {
        if (citySays()) logf("city: car %016llX (type %d) is yours: not held", key, type);
        return;
    }
    if (scriptsOwn(e)) {  // never taken from its mission
        if (citySays()) logf("city: %s %016llX (type %d) is a script's of the game: not held", cityWhat(e), key, type);
        return;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, FALSE);
    const bool held = ENTITY::DOES_ENTITY_BELONG_TO_THIS_SCRIPT(e) != FALSE;
    g_cityKept.push_back({e, car, keyOf(e), held, cityWhat(e), GetTickCount64(), ENTITY::GET_ENTITY_COORDS(e, FALSE), 0.f});
    if (citySays()) logf("city: %s %016llX (type %d, now %d)%s%s", cityWhat(e), key, type, int(ENTITY::GET_ENTITY_POPULATION_TYPE(e)), held ? " held" : ": the game didn't let it be held", car.valid() ? ", in the car" : "");
}
void keepCity(const Entity& x) {  // before a tie holds x
    if (!x.valid() || !exists(x)) return;
    Entity car = isCar(x) ? x : Entity{};
    if (isPed(x) && PED::IS_PED_IN_ANY_VEHICLE(x, FALSE, FALSE, FALSE)) car = PED::GET_VEHICLE_PED_IS_USING(x, FALSE);  // its driver: the car too
    keepOne(x, isCar(x) ? Entity{} : car);
    if (!car.valid() || !exists(car)) return;
    keepOne(car, Entity{});
    for (int i = -1, n = std::min(15, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car)); i < n; ++i) keepOne(VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i), car);
}
void giveBack(const CityKept& k, const char* why) {
    if (!k.held || !exists(k.e) || keyOf(k.e) != k.model || mine(k.e)) return;  // gone, somebody else by now, or yours since (the Team tool)
    if (!ENTITY::DOES_ENTITY_BELONG_TO_THIS_SCRIPT(k.e)) return;                 // not ours to give
    Entity ref = k.e;  // it takes the address, and clears it
    ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&ref));
    if (citySays()) logf("city: %s %016llX given back to the game (%s)", k.what, static_cast<unsigned long long>(k.model), why);
}
bool holds(const Entity& e) {
    return e.valid() && std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return (l.a == e || l.b == e) && exists(l.a) && (!l.b.valid() || exists(l.b)); });
}
void cityTick(ULONGLONG t) {
    static ULONGLONG next = 0;
    const bool look = t >= next;
    if (look) next = t + 400;
    for (size_t i = g_cityKept.size(); i-- > 0;) {
        CityKept& k = g_cityKept[i];
        if (!exists(k.e) || keyOf(k.e) != k.model) {  // gone while something of yours hung on it: where it was last seen says how
            static int gone = 0;
            if (gone++ < 30) {
                const Vector3 you = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
                logf("city: the %s %016llX that %s is gone after %.1f s, last seen %.0f m from you at %.1f m/s (%s)", k.what, static_cast<unsigned long long>(k.model), k.held ? "was held" : "the game wouldn't let be held",
                     double(t - k.since) / 1000, size(k.at - you), k.fast, exists(k.e) ? "somebody else has its number now" : "the game took it, or the mod did: see the lines before");
            }
            g_cityKept.erase(g_cityKept.begin() + long(i));
            continue;
        }
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(k.e, FALSE);
        if (finite(at)) k.fast = size(at - k.at) / std::max(g_step, .001f), k.at = at;
        if (!look || (!mine(k.e) && (holds(k.e) || holds(k.car)))) continue;
        const CityKept was = k;
        g_cityKept.erase(g_cityKept.begin() + long(i));
        giveBack(was, mine(was.e) ? "yours now" : "nothing of yours on it any more");
    }
}
void cityOver() {  // sandbox ends, or all is put away: nothing of the city's is deleted, it is the game's again
    for (const CityKept& k : g_cityKept) giveBack(k, "sandbox put away");
    g_cityKept.clear();
}
void cityForget() { g_cityKept.clear(); }  // a load: their numbers may be anybody's now
std::vector<Entity> g_cityGone;  // what the mod itself took away lately (Z, the Remover): a tie that loses it is no news
void removesCity(const Entity& e, Kind k) {  // menu.h removeIt: the mod takes away something it didn't make. Each one that a tie holds; of the others
    static int said = 0, others = 0;          // (traffic thinned for a race, your city near a friend's: they have log lines of their own) the first few
    g_cityGone.push_back(e);
    if (g_cityGone.size() > 64) g_cityGone.erase(g_cityGone.begin());
    if (weMade(e) || mine(e)) return;
    const bool tied = cityKnown(e) || holds(e);
    if (!tied && ++others > 3) return;
    if (said >= 40) return;
    const char* const what[] = {"person", "car", "thing", "tie"};
    logf("city: the mod takes away a %s it didn't make: %016llX (type %d%s)%s", what[k], static_cast<unsigned long long>(keyOf(e)), int(ENTITY::GET_ENTITY_POPULATION_TYPE(e)), cityKept(e) ? ", it was held" : tied ? ", a tie holds it" : "",
         ++said == 40 ? " (no more of these)" : !tied && others == 3 ? " (no more of those nothing of yours holds)" : "");
}
void tieLost(const Link& l) {  // tools.h pruneLinks: one end of a tie is gone. Said for what the mod didn't make (its own are taken away by Z and so on)
    const Entity gone = exists(l.a) ? l.b : l.a;
    if (!gone.valid() || weMade(gone) || has(g_cityGone, gone) || std::any_of(g_made.begin(), g_made.end(), [&](const Thing& t) { return t.e == gone; }) || !citySays()) return;
    logf("city: a tie (kind %d) lost what it hung on, which the mod didn't make%s", int(l.kind), cityKnown(gone) ? "" : " and didn't hold either");
}
