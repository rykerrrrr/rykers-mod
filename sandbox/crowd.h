// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The same city for everybody: traffic, parked cars, people in the street, and the police after one of you. Included by things.h before its "Yours" part is used.
//
// Who is near somebody with a lower place in the game (the host has the lowest) stops making a city of their own: their game's traffic and people are turned
// down to none, and they get copies of the other's. Far apart, everybody has a city of their own. Whatever there is in a game near a friend is shared, so the
// police that one's own stars bring show too, while the stars stay everybody's own.
// People and cars of the story (population type 7) are never shared, and what the friend hasn't met stays hidden there like everything else (offered()).
//
// Copies of a friend's city are made only of the city you see (theirs), and of one who sees somebody else's: what their game still makes then (police). Two
// cities of their own, each with copies of the other's edge, showed both at once (first round between two homes). What is left of your own city
// when you come near theirs fades out where you see it, and goes at once where you don't: before, only those out of sight went, four at a time.
constexpr uint16_t kFollows = 1024;                  // in State::flags: no city of their own just now
constexpr size_t kCrowdCars = 44, kCrowdPeople = 44;  // at most, of one player
constexpr float kCityNear = 170.f, kCityFar = 240.f, kCrowdNear = 150.f;
constexpr ULONGLONG kFade = 1200;                    // ms for what is left of your own city to fade out
int g_follow = -1;                                   // whose city you see; -1: your own
std::vector<Entity> g_crowd;                         // yours that the others should see, now
struct Stands { Entity e; bool car; Vector3 at; };
std::vector<Stands> g_street;                        // everybody and every vehicle near that is no copy: street.h
ULONGLONG g_streetAt = 0;                            // when where they stand was read
bool g_shareCity = true;
#include "citylog.h"
struct Fading { Entity e; Kind kind; uint64_t model; ULONGLONG since; std::vector<Entity> in; };  // in: who sat in it while it faded
std::vector<Fading> g_fading;
std::string g_citySaid;                              // the line for a change of hands, said once what is left has been counted
bool inCrowd(const Entity& e) { return std::find(g_crowd.begin(), g_crowd.end(), e) != g_crowd.end(); }
bool isThere(const net::Peer& p) { return p.in && p.hasState && !(p.state.flags & net::AWAY); }
bool cityShown(int w) {  // whose city copies are made here
    if (w == g_follow) return true;
    const net::Peer& p = g_net.peers[w];
    return isThere(p) && (p.state.flags & kFollows) && GetTickCount64() - p.heard <= net::kSilent;
}
bool cityMayGo(const Copy& c) {  // not the car you sit in or get into, nor who sits in it with you
    const Entity using_ = PED::GET_VEHICLE_PED_IS_USING(me(), FALSE);
    if (c.kind == CAR) return !(using_ == c.e) && !PED::IS_PED_IN_VEHICLE(me(), c.e, TRUE, FALSE, FALSE);
    const Entity car = c.car.who != kNobody ? thingOf(c.car) : Entity{};
    return !car.valid() || !(car == using_);
}
template <typename Each> void riders(const Entity& car, Each each) {
    for (int s = -1, n = std::min(15, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car)); s < n; ++s) {
        const Entity in = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, s);
        if (in.valid() && exists(in)) each(in);
    }
}
void unfade(const Fading& f) {  // seen again as it was, with whoever sat in it
    if (exists(f.e) && keyOf(f.e) == f.model) ENTITY::RESET_ENTITY_ALPHA(f.e);
    for (const Entity& in : f.in) if (exists(in)) ENTITY::RESET_ENTITY_ALPHA(in);
}
void fadeOver() {  // back to your own city: who still fades stays
    for (const Fading& f : g_fading) unfade(f);
    g_fading.clear();
}
bool fading(const Entity& e) { return std::any_of(g_fading.begin(), g_fading.end(), [&](const Fading& f) { return f.e == e; }); }
bool leftStays(const Entity& e, bool car, const Entity& using_, const Entity& last) {  // of your own city, and still it never goes nor fades
    const Ref r = refOf(e);
    // Not the city's (poptype.h): the game keeps it for good (your own car in the story, the story's people) or a script has it. A vehicle not on your menu: trains and the like, that need rails.
    // Nor anybody the tools may not touch (guns.h): the story's people walk the street as the city's too
    bool stays = mine(e) || theirs(e) || weMade(e) || cityKept(e) || g_held.e == e || coop::isRide(e) || (r.who == kOwn && (g_own[r.slot].holder >= 0 || g_own[r.slot].lent)) ||
                 popOf(e) != POP_CITY || e == using_ || e == last || (car && !itemOf(VEHICLES, keyOf(e))) || !mayTouch(e);
    if (car && !stays)
        riders(e, [&](const Entity& in) {
            stays |= PED::IS_PED_A_PLAYER(in) || mine(in) || theirs(in) || weMade(in) || friendAt(in) >= 0 || cityKept(in) || g_held.e == in || popOf(in) != POP_CITY || !mayTouch(in);
        });
    return stays;
}
bool policeLike(const Entity& e, bool car) {  // while you're wanted these stay: what isn't on your menu may be police too
    const uint64_t key = keyOf(e);
    if (!car) return citySortOf(PERSON, key, false) == C_POLICE || (!itemOf(PEOPLE, key) && !itemOf(ANIMALS, key));
    bool is = VEHICLE::IS_VEHICLE_SIREN_ON(e) || citySortOf(CAR, key, false) == C_POLICE;
    riders(e, [&](const Entity& in) { is |= !PED::IS_PED_A_PLAYER(in) && policeLike(in, false); });
    return is;
}
void fadeTick(ULONGLONG t) {  // each frame, but it looks 20 times a second: up to 32, each with who sits in it
    static ULONGLONG next = 0;
    if (g_fading.empty() || t < next) return;
    next = t + 50;
    const Entity using_ = PED::GET_VEHICLE_PED_IS_USING(me(), FALSE), last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    for (size_t i = g_fading.size(); i-- > 0;) {
        Fading& f = g_fading[i];
        const bool there = exists(f.e) && keyOf(f.e) == f.model, car = f.kind == CAR;
        if (!there || leftStays(f.e, car, using_, last)) {  // the same as when it began, for what may have changed since (held, sat in, made the story's)
            unfade(f);
            g_fading.erase(g_fading.begin() + long(i));
            continue;
        }
        if (car) riders(f.e, [&](const Entity& in) { if (!has(f.in, in) && f.in.size() < 16) f.in.push_back(in); });
        if (t - f.since < kFade) {
            const int a = int(255 * (1 - float(t - f.since) / kFade));
            ENTITY::SET_ENTITY_ALPHA(f.e, a, FALSE);
            if (car) riders(f.e, [&](const Entity& in) { ENTITY::SET_ENTITY_ALPHA(in, a, FALSE); });
            continue;
        }
        if (car) riders(f.e, [&](const Entity& in) { removeIt(in, PERSON); });
        const Fading was = f;
        g_fading.erase(g_fading.begin() + long(i));
        if (removeIt(was.e, was.kind)) ++g_cityEv.faded;
        unfade(was);  // who got out on the way, or what couldn't go
    }
}
void whoseCity() {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    int now = -1;
    float apart = 0;
    for (int i = 0; i < g_net.slot() && now < 0 && g_shareCity; ++i) {
        const net::Peer& p = g_net.peers[i];
        if (!isThere(p) || (p.state.flags & kFollows) || GetTickCount64() - p.heard > net::kSilent) continue;  // silent: their city stands still, so yours comes back
        apart = size(vec3(p.state.at) - at);
        if (apart < (i == g_follow ? kCityFar : kCityNear)) now = i;
    }
    if (now == g_follow) return;
    char b[200];
    if (now >= 0) snprintf(b, sizeof b, "city: player %d's now, %.0f m apart", now + 1, apart);
    else {
        const net::Peer& p = g_net.peers[g_follow];
        const char* const why = !g_shareCity ? "sharing is off" : !p.in ? "they left" : !isThere(p) ? "they're loading or have no body" : GetTickCount64() - p.heard > net::kSilent ? "no word from them for 8 s" :
                                (p.state.flags & kFollows) ? (g_follow == 0 ? "they're in their story (co-op)" : "they see somebody else's") : "far apart";  // the host follows nobody: coop.h sets it
        int shown[2] = {};
        for (const Copy& c : g_copies[g_follow]) shown[c.kind == CAR] += c.crowd && c.e.valid();
        snprintf(b, sizeof b, "city: your own again: %s, %.0f m; %d vehicles and %d people of player %d's were here", why, p.hasState ? size(vec3(p.state.at) - at) : -1.f, shown[1], shown[0], g_follow + 1);
        fadeOver();
    }
    g_follow = now;
    g_citySaid = b;
}
void quietCity(ULONGLONG t) {  // each frame: these hold for one
    if (g_follow < 0) return;
    VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    PED::_SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.f);
    fadeTick(t);
}
void lookAtCrowd(ULONGLONG t);
void seeCrowd(ULONGLONG t) {  // what of your game's own there is for the others
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 500;
    whoseCity();
    lookAtCrowd(t);
    if (!g_citySaid.empty()) {
        if (g_follow >= 0) {
            char b[120];
            snprintf(b, sizeof b, "; your own city here: %d vehicles, %d people (%zu fading out, %d kept)", g_leftNow[1], g_leftNow[0], g_fading.size(), g_leftKept + g_leftWanted);
            g_citySaid += b;
        }
        logf("%s", g_citySaid.c_str());
        g_citySaid.clear();
    }
    if (together()) citySummary(t, g_follow, false);
}
void lookAtCrowd(ULONGLONG t) {
    const std::vector<Entity> before = std::move(g_crowd);
    g_crowd.clear();
    g_street.clear();
    g_streetAt = t;
    g_leftNow[0] = g_leftNow[1] = g_leftKept = g_leftWanted = 0;
    if (!g_shareCity || g_double) return;  // your double: things.h, seeMine()
    std::vector<Vector3> friends;
    std::vector<Entity> from = {me()};
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (int i = 0; i < net::kSlots; ++i) {
        if (!isThere(g_net.peers[i]) || size(vec3(g_net.peers[i].state.at) - here) > 320.f) continue;
        friends.push_back(vec3(g_net.peers[i].state.at));
        if (exists(g_puppets[i].e)) from.push_back(g_puppets[i].e);
    }
    if (friends.empty()) return;
    struct Found { Entity e; float far_; bool used; };
    std::vector<Found> cars, people;
    std::vector<Entity> seen;
    struct Left { Entity e; bool car; };
    std::vector<Left> left;  // all of your own city that was found, near a friend or not
    auto add = [&](const Entity& e) {
        if (seen.size() > 260 || has(seen, e)) return;
        seen.push_back(e);
        if (!exists(e) || e == me() || mine(e) || ballHas(e)) return;
        const Ref r = refOf(e);
        if (r.who != kOwn && r.who != kNobody) return;
        if (r.who == kNobody && (weMade(e) || (beingMade(e) && !has(before, e)))) return;  // a copy that just comes or goes, or a friend's body: never a copy of that
        const bool car = isCar(e);
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        if (friendAt(e) < 0 && (car || isPed(e))) g_street.push_back({e, car, p});
        if (friendAt(e) >= 0 || (gamesOwn(e) && !cityKept(e)) || has(zombieList(GetTickCount64()), e)) return;  // zombies are shared, and ended, in their own way
        if (!car && (!isPed(e) || PED::IS_PED_A_PLAYER(e))) return;
        if (g_follow >= 0) left.push_back({e, car});
        float far_ = 1e9f;
        for (const Vector3& f : friends) far_ = std::min(far_, size(p - f));
        if (far_ > kCrowdNear) return;
        if (has(before, e)) far_ -= 25.f;  // who was there stays, rather than one after the other
        (car ? cars : people).push_back({e, far_, car && exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, -1))});
    };
    for (size_t i = 0; i < from.size() && i < 8; ++i) {  // each list holds those nearest to one: go on from the farthest found
        const Entity who = from[i];
        scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(who, buf, -1); }, add);
        scanNear([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(who, buf); }, add);
        if (i + 1 == from.size() && i < 6 && !people.empty()) {
            const Vector3 c = ENTITY::GET_ENTITY_COORDS(who, FALSE);
            const Found* best = nullptr;
            float most = 12.f;
            for (const Found& f : people) {
                const float d = size(ENTITY::GET_ENTITY_COORDS(f.e, FALSE) - c);
                if (d > most && !has(from, f.e)) most = d, best = &f;
            }
            if (best) from.push_back(best->e);
        }
    }
    auto nearest = [](std::vector<Found>& v, size_t most) {
        std::sort(v.begin(), v.end(), [](const Found& a, const Found& b) { return a.far_ - (a.used ? 40 : 0) < b.far_ - (b.used ? 40 : 0); });
        if (v.size() > most) v.resize(most);
    };
    nearest(cars, kCrowdCars);
    for (const Found& f : cars) {  // and who is in them
        g_crowd.push_back(f.e);
        for (int s = -1; f.used && s < 3; ++s) {
            const Entity in = VEHICLE::GET_PED_IN_VEHICLE_SEAT(f.e, s);
            if (!in.valid() || has(g_crowd, in)) continue;
            for (Found& p : people) if (p.e == in) p.far_ = -100.f + f.far_ * .1f;
        }
    }
    nearest(people, kCrowdPeople);
    for (const Found& f : people) g_crowd.push_back(f.e);
    if (g_follow < 0) return;
    // What is left of your own city where you see a friend's. Not what is yours or tied to something of yours, not the car you're in or getting into, and
    // while you're wanted not the police (your stars are your own).
    const bool wanted = vh::invoke<int>(0xF6740262543ACD06ull, PLAYER::GET_PLAYER_INDEX()) > 0;  // GET_PLAYER_WANTED_LEVEL
    const Entity using_ = PED::GET_VEHICLE_PED_IS_USING(me(), FALSE), last = PLAYER::GET_PLAYERS_LAST_VEHICLE();
    std::vector<Entity> done;
    int gone = 0;
    for (const Left& l : left) {
        Entity e = l.e;
        bool car = l.car;
        if (!car && PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE)) {  // with the vehicle, as one
            const Entity v = PED::GET_VEHICLE_PED_IS_USING(e, FALSE);
            if (v.valid() && exists(v)) e = v, car = true;
        }
        if (has(done, e) || !exists(e)) continue;
        done.push_back(e);
        ++g_leftNow[car];
        if (fading(e)) continue;
        if (leftStays(e, car, using_, last)) { ++g_leftKept; continue; }
        if (wanted && policeLike(e, car)) { ++g_leftWanted; continue; }
        if (!ENTITY::IS_ENTITY_ON_SCREEN(e) && size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - here) > 20.f && gone < 12) {  // nobody sees it go
            if (car) riders(e, [&](const Entity& in) { removeIt(in, PERSON); });
            if (removeIt(e, car ? CAR : PERSON)) ++gone, ++g_cityEv.leftGone;
            continue;
        }
        if (g_fading.size() < 32) g_fading.push_back({e, car ? CAR : PERSON, keyOf(e), t});
    }
}
void crowdOver() {
    fadeOver();
    g_follow = -1;
    g_street.clear();
    g_crowd.clear();
    g_citySaid.clear();
    g_leftNow[0] = g_leftNow[1] = g_leftKept = g_leftWanted = 0;
}
