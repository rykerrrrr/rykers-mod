// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Teams, weapons for people, and the switch that stops everybody's thinking. Included by tools.h, inside menu.h's namespace.
//
// Team 1 is friendly, 2 hostile, 3 friendly too and follows whoever picked them. Hostile ones go for teams 1 and 3 (and for the players, if that is on), and
// those two go for the hostile ones. Nobody else is ever a target. Each game leads only the people it made or took over; a click on a friend's goes to that
// friend's game (S_PRESS), and everybody's team comes along with the rest of them (describe() in things.h).
enum Team { NO_TEAM, FRIENDLY, HOSTILE, FOLLOWER };
const char* const kTeams[] = {"No team", "Friendly", "Hostile", "Follower"};
constexpr uint32_t kTeamColors[] = {0x9A94A8FFu, 0x5FD38AFFu, 0xFF6A5EFFu, 0x62B8FFFFu};
enum Doing { IDLE, FIGHTS, WALKS, BOARDS };
struct Fighter {
    Entity e, foe, boss;  // boss: whom a follower follows
    int team = NO_TEAM;
    Doing doing = IDLE;
    uint32_t side = 0;  // the game's own side they were on before
    int seat = 0;       // the one they are getting into
    ULONGLONG told = 0;
};
std::vector<Fighter> g_fighters;
bool g_hostilesHateYou = true;  // as it was set when the last hostile one was made
bool g_noThink = false;
uint32_t g_toGive = 0;  // the weapon the tool gives
bool g_choosing = false;  // the Weapons tab is open to choose it

bool fallen(const Entity& e) { return ENTITY::IS_ENTITY_DEAD(e) || PED::IS_PED_DEAD_OR_DYING(e, TRUE); }
bool hidden(const Item& i);    // menu.h
const Item* itemOf(int tab, uint64_t key);
constexpr uint32_t kEmptyHands = 0x5595784Fu;
void copiesOf(int team, std::vector<Entity>* v);  // things.h: friends' people of that team
void playersHere(std::vector<Entity>* v);         // things.h: the friends' bodies
void ownNow(const Entity& e);                     // things.h: no longer one of the city's
int teamSeen(const Entity& e);                    // things.h: of a friend's
Fighter* fighter(const Entity& e) {
    for (Fighter& f : g_fighters) if (f.e == e) return &f;
    return nullptr;
}
int teamOf(const Entity& e) {
    const Fighter* const f = fighter(e);
    return f ? f->team : NO_TEAM;
}
bool opposed(int a, int b) { return a && b && (a == HOSTILE) != (b == HOSTILE); }
bool adopt(const Entity& e) {  // somebody from the street stays from now on, and counts as made by you: Undo and Remove People work
    if (mine(e)) return true;
    if (count(PERSON) >= most(PERSON)) return notify(tooMany(PERSON).c_str()), false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    g_made.push_back({e, PERSON, "Person", 0});
    ownNow(e);
    return true;
}
void setTeam(const Entity& e, int team, const Entity& boss) {  // yours
    if (team != NO_TEAM && !adopt(e)) return;
    Fighter* f = fighter(e);
    if (!f) {
        if (team == NO_TEAM) return;
        g_fighters.push_back(Fighter{});
        f = &g_fighters.back();
        f->e = e;
        f->side = uint32_t(PED::GET_PED_RELATIONSHIP_GROUP_HASH(e));
    }
    const bool in = PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE) != FALSE;
    if (!in) TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
    // With you they are on your own side, as the outbreak's helpers are: so nobody there turns on another for a stray shot
    PED::SET_PED_RELATIONSHIP_GROUP_HASH(e, team == FRIENDLY || team == FOLLOWER ? PED::GET_PED_RELATIONSHIP_GROUP_HASH(me()) : Hash(f->side));
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, team != NO_TEAM);
    if (team == NO_TEAM) {
        g_fighters.erase(g_fighters.begin() + (f - g_fighters.data()));
        if (!in && !g_noThink) TASK::TASK_WANDER_STANDARD(e, 0, 0);
        return;
    }
    PED::SET_PED_KEEP_TASK(e, TRUE);
    for (int on : {7, 23, 43}) PED::SET_PED_COMBAT_ATTRIBUTES(e, on, TRUE);   // as in addon/survivors.h: they fight to the end
    for (int off : {8, 13, 15}) PED::SET_PED_COMBAT_ATTRIBUTES(e, off, FALSE);
    f->team = team;
    f->boss = boss;
    f->foe = Entity{};
    f->doing = IDLE;
    f->told = 0;
}
Entity foeOf(const Fighter& f, const std::vector<Entity>& friendly, const std::vector<Entity>& hostile) {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(f.e, FALSE);
    Entity best;
    float near_ = 60;
    for (const Entity& e : f.team == HOSTILE ? friendly : hostile) {
        if (!exists(e) || e == f.e || fallen(e)) continue;
        const float d = size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - at) * (e == f.foe ? .6f : 1);  // not from one to another all the time
        if (d < near_) near_ = d, best = e;
    }
    return best;
}
void followBoss(Fighter& f, int place, ULONGLONG t) {
    static const float around[][2] = {{-1.8f, -1.6f}, {1.8f, -1.6f}, {-2.8f, -3.2f}, {2.8f, -3.2f}, {0, -3.6f}, {-4.2f, -1}, {4.2f, -1}, {0, -5.4f}};
    if (!exists(f.boss)) f.boss = me();
    auto carOf = [](const Entity& e) { return PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(e, FALSE)) : Entity{}; };
    const Entity ride = carOf(f.boss), in = carOf(f.e);
    const Vector3 to = ENTITY::GET_ENTITY_COORDS(f.boss, FALSE);
    const float d = size(ENTITY::GET_ENTITY_COORDS(f.e, FALSE) - to);
    if (in.valid() && in == ride) return void(f.doing = BOARDS);
    if (in.valid()) {  // they get out when you do
        if (t - f.told > 4000) f.told = t, TASK::TASK_LEAVE_ANY_VEHICLE(f.e, 0, 0);
        return;
    }
    if (ride.valid() && d < 25) {
        if (f.doing == BOARDS && t - f.told < 8000) return;
        for (int s = 0; s < 3; ++s) {
            bool taken = !VEHICLE::IS_VEHICLE_SEAT_FREE(ride, s);
            for (const Fighter& o : g_fighters) taken |= &o != &f && o.doing == BOARDS && o.boss == f.boss && o.seat == s;
            if (taken) continue;
            f.doing = BOARDS;
            f.seat = s;
            f.told = t;
            TASK::TASK_ENTER_VEHICLE(f.e, ride, 8000, s, 2.f, 1);
            return;
        }
    }
    if (d > 120) {  // left behind: they turn up again at your back
        const Axes a = axesOf(f.boss);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(f.e, to - a.f * (3.f + place * .7f), FALSE, FALSE, TRUE, 0);
        f.doing = IDLE;
    }
    if (f.doing == WALKS && t - f.told < 6000) return;
    f.doing = WALKS;
    f.told = t;
    TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(f.e, f.boss, vec(around[place % 8][0], around[place % 8][1], 0), d > 12 ? 3.f : 2.f, -1, .9f, TRUE, FALSE, FALSE, FALSE, FALSE);
}
void teamsTick(ULONGLONG t) {
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 400;
    g_fighters.erase(std::remove_if(g_fighters.begin(), g_fighters.end(), [](const Fighter& f) { return !exists(f.e) || fallen(f.e); }), g_fighters.end());
    if (g_fighters.empty() || g_noThink) return;
    std::vector<Entity> friendly, hostile;
    for (const Fighter& f : g_fighters) (f.team == HOSTILE ? hostile : friendly).push_back(f.e);
    copiesOf(FRIENDLY, &friendly);
    copiesOf(FOLLOWER, &friendly);
    copiesOf(HOSTILE, &hostile);
    if (g_hostilesHateYou) {
        if (!fallen(me())) friendly.push_back(me());
        playersHere(&friendly);
    }
    int place = 0;
    for (Fighter& f : g_fighters) {
        const int p = f.team == FOLLOWER ? place++ : 0;
        if (PED::IS_PED_RAGDOLL(f.e)) { f.doing = IDLE; continue; }
        const Entity foe = foeOf(f, friendly, hostile);
        if (foe.valid()) {
            const bool same = f.doing == FIGHTS && f.foe == foe;
            if (same && (t - f.told < 3000 || PED::IS_PED_IN_COMBAT(f.e, foe))) continue;
            f.doing = FIGHTS;
            f.foe = foe;
            f.told = t;
            TASK::TASK_COMBAT_PED(f.e, foe, 0, 0, 0, 0);
            continue;
        }
        f.foe = Entity{};
        if (f.team == FOLLOWER) followBoss(f, p, t);
        else if (f.doing != WALKS) {  // they wait where they are, so a fight can be set up in peace
            f.doing = WALKS;
            if (!PED::IS_PED_IN_ANY_VEHICLE(f.e, FALSE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS(f.e, FALSE, FALSE), TASK::TASK_STAND_STILL(f.e, -1);
        }
    }
}
void arm(const Entity& e, uint32_t w) {  // yours; 0: they put away what they have
    if (!adopt(e)) return;
    if (!w) return WEAPON::SET_CURRENT_PED_WEAPON(e, kEmptyHands, TRUE, 0, FALSE, FALSE, 0);
    g_builds.push_back([e, w] {
        const char* why = "";
        if (!exists(e)) return;
        if (!giveWeapon(e, w, &why)) return logf("teams: a weapon wasn't taken: %s", why), notify("They can't hold that one");
        if (Fighter* const f = fighter(e)) f->doing = IDLE;  // they start again, with it
    });
}
const Item* toGive() {
    if (!g_toGive) g_toGive = aPistol(true);  // turret.h: not the flare pistol, the first on the list
    const Item* const w = itemOf(WEAPONS, g_toGive);
    return w && w->ok && !hidden(*w) ? w : nullptr;
}
void toFar(const Entity& e, int team, uint32_t weapon);  // things.h: a click on a friend's
bool someone(const Hit& h) {
    if (!h.any || !h.e.valid() || !isPed(h.e)) return notify("Click on a person first"), false;
    if (friendAt(h.e) >= 0) return notify("That's a friend, not one of the game's people"), false;
    if (!mayTouch(h.e) && !theirs(h.e)) return notify(notThat(h.e).c_str()), false;
    if (fallen(h.e)) return notify("Too late for that one"), false;
    return true;
}
void teamClick(const Hit& h, bool left, int team, bool hateYou) {
    if (!someone(h)) return;
    if (!left) team = NO_TEAM;
    if (team == HOSTILE) g_hostilesHateYou = hateYou;
    if (theirs(h.e)) toFar(h.e, team, 0);
    else {
        setTeam(h.e, team, me());
        if (teamOf(h.e) != team) return;  // too many
    }
    notify(team == FRIENDLY ? "Friendly: on your side" : team == HOSTILE ? hateYou ? "Hostile: against you and the friendly ones" : "Hostile: against the friendly ones" : team == FOLLOWER ? "They follow you now" : "No team any more");
}
void giveClick(const Hit& h, bool left) {
    if (!someone(h)) return;
    if (!PED::IS_PED_HUMAN(h.e)) return notify("Animals can't hold a weapon");
    const Item* const w = toGive();
    if (left && !w) return notify("Choose a weapon first: hold Q, Give Weapon, Choose");
    if (theirs(h.e)) toFar(h.e, -1, left ? uint32_t(w->key) : 0);
    else arm(h.e, left ? uint32_t(w->key) : 0);
    notify(left ? ("Here: " + w->name).c_str() : "They put it away");
}
void teamMarks() {  // whose side they are on, while the tool is out
    if (g_open || photoOn() || g_gun != TOOL_GUN || (g_tool != T_TEAM && g_tool != T_GIVE)) return;
    auto mark = [](const Entity& e, int team) {
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        float x, y;
        if (!team || size(at - ENTITY::GET_ENTITY_COORDS(me(), FALSE)) > 60 || !onScreen(at + vec(0, 0, 1.15f), &x, &y)) return;
        drawText(kTeams[team], x, y - .02f, .017f, kTeamColors[team], 1);
    };
    for (const Fighter& f : g_fighters) if (exists(f.e)) mark(f.e, f.team);
    for (int team = FRIENDLY; team <= FOLLOWER; ++team) {
        std::vector<Entity> v;
        copiesOf(team, &v);
        for (const Entity& e : v) mark(e, team);
    }
}

// ---- Nobody thinks ------------------------------------------------------------------------------------------------------------------
// Everybody near stands still, and drivers stop. People of the story, the friends and what belongs to a friend's game are left alone: that game does its own.
std::unordered_map<uint64_t, std::pair<Entity, ULONGLONG>> g_stopped;
void stopOne(const Entity& e, ULONGLONG t) {
    if (!exists(e) || e == me() || !isPed(e) || PED::IS_PED_A_PLAYER(e) || friendAt(e) >= 0 || theirs(e) || fallen(e) || posedAs(e) || !mayTouch(e)) return;
    const bool in = PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE) != FALSE;
    const auto had = g_stopped.find(e.a);
    if (had != g_stopped.end()) {
        if (in ? t - had->second.second < 2000 : (ENTITY::GET_ENTITY_SPEED(e) < .5f || PED::IS_PED_RAGDOLL(e) || t - had->second.second < 1000)) return;
    }
    g_stopped[e.a] = {e, t};
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
    if (in) {
        const Entity car = PED::GET_VEHICLE_PED_IS_USING(e, FALSE);
        if (exists(car) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == e && !ENTITY::IS_ENTITY_IN_AIR(car)) TASK::TASK_VEHICLE_TEMP_ACTION(e, car, 27, 2500);  // what flies goes on
        return;
    }
    TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
    TASK::TASK_STAND_STILL(e, -1);
}
template <typename F> F fromOutfits(const char* name);  // suits.h
void restZombies(bool on) {
    if (const auto f = fromOutfits<int (*)(int)>("RykersRest")) f(on);
}
void setNoThink(bool on) {
    if (on == g_noThink) return;
    g_noThink = on;
    restZombies(on);
    logf("teams: thinking %s, %zu had stopped", on ? "off" : "on", g_stopped.size());
    if (on) return;
    for (const auto& s : g_stopped) {
        const Entity e = s.second.first;
        if (!exists(e) || fallen(e) || theirs(e)) continue;
        if (Fighter* const f = fighter(e)) { f->doing = IDLE; continue; }
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, FALSE);
        if (!PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE)) { TASK::CLEAR_PED_TASKS(e, FALSE, FALSE); TASK::TASK_WANDER_STANDARD(e, 0, 0); continue; }
        const Entity car = PED::GET_VEHICLE_PED_IS_USING(e, FALSE);
        if (exists(car) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == e) TASK::TASK_VEHICLE_DRIVE_WANDER(e, car, 13.f, 786603, FALSE);
    }
    g_stopped.clear();
}
void thinkTick(ULONGLONG t) {
    static ULONGLONG next = 0;
    if (!g_noThink || t < next) return;
    next = t + 300;
    if (g_stopped.size() > 400) for (auto i = g_stopped.begin(); i != g_stopped.end();) i = exists(i->second.first) ? std::next(i) : g_stopped.erase(i);
    for (const Thing& m : std::vector<Thing>(g_made)) if (m.kind == PERSON) stopOne(m.e, t);
    auto each = [&](const Entity& e) {
        if (!exists(e)) return;
        if (isPed(e)) return stopOne(e, t);
        if (isCar(e)) for (int s = -1; s < 3; ++s) { const Entity in = VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, s); if (in.valid()) stopOne(in, t); }
    };
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(me(), buf, -1); }, each);
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(me(), buf); }, each);
}
void teamsLeaving() {
    setNoThink(false);
    g_fighters.clear();
    g_choosing = false;
}
