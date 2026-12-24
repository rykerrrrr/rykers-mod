// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Friends: the others in your game. Included by menu.h, inside its namespace; net.h is the connection.
//
// Each friend has a puppet here: somebody of Jason's or Lucia's model, dressed by RykersOutfits.asi (addon\looks.h) in what the friend wears, who is told
// to walk where the friend goes and kept on the spot by its speed. It can't be hurt, has no mind of its own and isn't in the list of made
// things, so no tool, undo or clean-up touches it. In a shared vehicle or on a shared seat it sits there, and as an animal it is one. Where that
// isn't here (yet) it waits unseen, and is not made and dressed anew; then, and while loading, there is only the name. What is spawned is in things.h. The host's time and weather are everybody's.
//
// Only in sandbox: leaving it ends the connection.
enum FriendDo { HOST = 300, JOIN, COPY, LEAVE, DOUBLE, THEIR_CLOTHES, MAY_CARRY, MAY_HURT, REFRESH, ON_LIST, PASSWORD, ON_MAP, AT_HOST, TEST_HOST, SIXM_AUTO, TO_FRIEND = 320 };  // TO_FRIEND and up to seven more
constexpr uint32_t kFist = 0x5595784Fu;  // the game's word for empty hands
constexpr float kNear = 130.f, kFar = 160.f;  // a puppet comes and goes
struct Walk {                 // somebody who follows a friend's word
    int gait = -1;
    bool limp = false;
    float way = 0;            // where they were told to go
    ULONGLONG task = 0, knock_ = 0, moving = 0, upAt = 0;  // upAt: up there, still limp here since
};
struct Puppet : Walk {
    Entity e;
    uint32_t cards = 0;       // what it wears: Peer::cards at the time
    int body = 0;
    uint64_t pill = 0;        // the animal it is
    ULONGLONG busy = 0, again = 0;
    Entity on;                // the seat it sits on
    Vector3 sitAt;
    int poses = 0;
    uint8_t life = 0;         // Peer::life: whose puppet this is
    bool rides = false, ghost = false;
    bool unseen = false;      // waits for the vehicle or the seat its friend is in
    ULONGLONG seatless = 0;   // since when that isn't here
    ULONGLONG looked = 0, redressed = 0;  // whether the suit is still whole
    int redresses = 0;
    uint32_t weapon = 0;
    ULONGLONG armed = 0;
    int emote = 0, tries = 0;  // emotes.h: the one it does
    ULONGLONG posedAt = 0;
};
Puppet g_puppets[net::kSlots];
net::Net g_net;
std::unique_ptr<net::Net> g_double;      // you once more, a step behind: to see how it looks without a friend
std::vector<net::State> g_steps;         // where you were, for the double
bool g_theirClothes = true, g_hostClock = false, g_hostNoThink = false;
extern bool g_onMap, g_mapDrawn, g_storyPins;         // mappins.h
bool g_atHost = true;                    // joining puts you next to the host
bool g_mayHurt = false;                  // friends' shots, fists and cars hurt you
bool g_mayCarry = true;                  // friends may pick you up with the physics gun
int g_walkWay = 0;                       // how the game is told to walk somebody: 0, or 1 when that didn't move anybody
uint32_t g_hostWeather = 0;
std::string g_name, g_public, g_relay, g_relayKey;  // g_relay: a name, or a name:port
net::Lookup g_lookup;
ULONGLONG g_hostBy = 0;      // Host was clicked and the relay's name is being looked up, until then
uint16_t g_port = net::kPort;
// The list of games (serverlist.h)
enum Ask { NOTHING_ASKED, ASK_MINE, ASK_THEIRS };  // what is being typed in this tab: your name, your game's password, or somebody else's
int g_ask = NOTHING_ASKED;
bool g_onList = true;        // your game shows there
bool g_guide = true;         // the tab shows how playing together works; false: the list
std::string g_password, g_try, g_listName, g_listHex, g_hostKey;  // the last three: from server.txt, for friends. g_hostKey opens rooms on the relay, and nothing else
net::Games g_games;
#include "sixm_off.h"
net::Game g_wanted;
net::Lookup g_listLookup;
ULONGLONG g_listBy = 0, g_listAgain = 0;
uint16_t g_listPort = 0;
net::ListKey g_listKey{};
namespace coop {  // coop.h, which menu.h includes after hands.h: co-op in story
bool holds();
bool isRide(const Entity& e);
Entity rideOf(int i);
void toStory();
void over();
void hostTick(bool loading, bool clean, ULONGLONG t, float step);
void each(bool loading, ULONGLONG t, bool clean);
}
bool together() { return g_net.role() == net::HOSTING || g_net.role() == net::IN_GAME; }
int playing() { return together() ? g_net.players() : 1; }

// ---- Rykers\multiplayer.txt: your name; a relay to host over, with its key; and for those who opened a door in their router its address ----
void readFriends() {
    g_name.clear();
    g_public.clear();
    g_relay.clear();
    g_relayKey.clear();
    g_password.clear();
    g_listName.clear();
    g_listHex.clear();
    g_hostKey.clear();
    g_onList = g_mayCarry = g_guide = g_sixm.on = true;
    g_mayHurt = g_mapDrawn = false;
    g_onMap = true;
    g_port = net::kPort;
    char b[200];
    if (FILE* s = kPublic ? nullptr : file(L"Rykers\\server.txt", L"rb")) {  // comes with the pack: where the list is, and the key to read it. Never in the public build
        while (fgets(b, sizeof b, s)) {
            std::string l(b);
            while (!l.empty() && uint8_t(l.back()) <= 32) l.pop_back();
            if (!l.compare(0, 6, "relay=")) g_listName = l.substr(6);
            if (!l.compare(0, 8, "listkey=")) g_listHex = l.substr(8);
            if (!l.compare(0, 8, "hostkey=")) g_hostKey = l.substr(8);
        }
        fclose(s);
    }
    FILE* f = file(L"Rykers\\multiplayer.txt", L"rb");
    if (!f) return;
    while (fgets(b, sizeof b, f)) {
        std::string s(b);
        while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
        if (!s.compare(0, 5, "name=")) g_name = net::cleanName(s.substr(5));
        if (!s.compare(0, 8, "address=")) g_public = s.substr(8);
        if (!s.compare(0, 6, "relay=")) g_relay = s.substr(6);
        if (!s.compare(0, 9, "relaykey=")) g_relayKey = s.substr(9);
        if (!s.compare(0, 9, "password=")) g_password = net::cleanPassword(s.substr(9));
        if (!s.compare(0, 7, "pickup=")) g_mayCarry = s.substr(7) != "0";
        if (!s.compare(0, 7, "athost=")) g_atHost = s.substr(7) != "0";
        if (!s.compare(0, 5, "hurt=")) g_mayHurt = s.substr(5) == "1";
        if (!s.compare(0, 4, "map=")) g_onMap = s.substr(4) != "0", g_mapDrawn = s.substr(4) == "2", g_storyPins = s.substr(4) == "3";
        if (!s.compare(0, 6, "guide=")) g_guide = s.substr(6) != "0";
        if (!s.compare(0, 7, "onlist=")) g_onList = s.substr(7) != "0";
        if (!s.compare(0, 5, "sixm=")) g_sixm.on = s.substr(5) != "0";
        if (!s.compare(0, 5, "port=")) if (const int p = atoi(s.c_str() + 5); p >= 1024 && p < 65500) g_port = uint16_t(p);
    }
    fclose(f);
}
void keepFriends() {
    if (FILE* f = file(L"Rykers\\multiplayer.txt", L"wb")) {
        fprintf(f, "# Playing together (Friends tab of the spawn menu).\r\n# address: only if you opened a port in your router: the address others see you under, like 203.0.113.5\r\n"
                   "# relay and relaykey: only for who hosts over a server of their own (relay\\README.txt). Never give the key away: friends don't need it.\r\n"
                   "# onlist: 1 shows your game on the list of games. password: asked of who joins from there. pickup: 1 lets friends pick you up with the Physics Weapon. hurt: 1 lets them hurt you. athost: 1 puts you next to the host when you join. map: 1 shows friends on your map, 2 on a small one the mod draws, 0 not at all. guide: 1 opens the tab with how it works, 0 with the list of games.\r\n"
                   "name=%s\r\naddress=%s\r\nport=%d\r\nrelay=%s\r\nrelaykey=%s\r\nonlist=%d\r\npassword=%s\r\npickup=%d\r\nhurt=%d\r\nathost=%d\r\nmap=%d\r\nguide=%d\r\nsixm=%d\r\n",
                g_name.c_str(), g_public.c_str(), g_port, g_relay.c_str(), g_relayKey.c_str(), int(g_onList), g_password.c_str(), int(g_mayCarry), int(g_mayHurt), int(g_atHost), g_onMap ? g_mapDrawn ? 2 : g_storyPins ? 3 : 1 : 0, int(g_guide), int(g_sixm.on));
        fclose(f);
    }
}

// ---- The clipboard ----
bool toClipboard(const std::string& s) {
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    EmptyClipboard();
    if (const HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, s.size() + 1)) {
        if (void* p = GlobalLock(h)) {
            memcpy(p, s.c_str(), s.size() + 1);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_TEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}
std::string fromClipboard() {
    std::string s;
    if (!OpenClipboard(nullptr)) return s;
    if (const HANDLE h = GetClipboardData(CF_TEXT))
        if (const char* p = static_cast<const char*>(GlobalLock(h))) {
            s.assign(p, strnlen(p, std::min<size_t>(GlobalSize(h), 20000)));
            GlobalUnlock(h);
        }
    CloseClipboard();
    return s;
}

// ---- What you are and wear ----
bool seated();  // seats.h: for friends like in a vehicle, the name only
Vector3 speedOf(const Entity& e) { return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE); }  // GET_ENTITY_VELOCITY
Vector3 vec3(const float* v) { return vec(v[0], v[1], v[2]); }
uint32_t weaponNow();      // hands.h
bool seated();             // seats.h
void sitState(net::State* s);
bool flying(Vector3* v);   // fly.h
void sitPuppet(const Entity& p, const Entity& on, int side, const Vector3& off, Puppet& q, ULONGLONG t);
void stopClip(const Entity& p);  // seats.h (sitclips.h): the sitting clip ends
void movePed(const Entity& e, Walk& q, const net::State& s, ULONGLONG heard, ULONGLONG t, float step);
uint8_t emoteNow();        // emotes.h
uint8_t mySize();          // resize.h
bool emotePuppet(const Entity& e, Puppet& q, const net::State& s, ULONGLONG t);
bool photoBare();          // photo.h: nothing written on the screen
#include "things.h"
Entity drivenCar() {       // what you drive, once you're at the wheel
    const Ped p = me();
    if (!PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return {};
    const Entity car = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    return exists(car) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == p ? car : Entity{};
}
bool mayLend(const Entity& e) { return theirs(e) && !g_double; }
bool leaveFrozen(const Entity& e) {
    if (friendAt(e) >= 0) return ENTITY::SET_ENTITY_VELOCITY(e, vec0()), true;  // a friend isn't frozen: only set down gently
    const Ref r = refOf(e);
    if (r.who >= net::kSlots) return false;
    g_copies[r.who][r.slot].freeze = true;
    return true;
}
bool seated();
bool flying(Vector3* v);
#include "carry.h"
#include "hurt.h"
constexpr uint16_t kVest = 4096;  // of State::flags: has armor, so a vest shows
bool vestWanted();                // vest.h
void vestOff(int w);
void seeMyself(ULONGLONG t, bool loading) {
    net::State& s = g_net.mine;
    s.flags = 0;
    s.who = kNobody;
    s.slot = 0;
    s.seat = 0;
    s.emote = emoteNow();
    s.size = 0;
    const Ped p = me();
    if (loading || !exists(p)) { s.flags = net::AWAY; return; }
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), v = speedOf(p);
    const float h = ENTITY::GET_ENTITY_HEADING(p);
    if (!finite(at) || !finite(v) || !std::isfinite(h)) { s.flags = net::AWAY; return; }
    s.at[0] = at.x, s.at[1] = at.y, s.at[2] = at.z;
    s.speed[0] = v.x, s.speed[1] = v.y, s.speed[2] = v.z;
    s.heading = h;
    s.flags = uint16_t((PED::IS_PED_RAGDOLL(p) ? net::LIMP : 0) | (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) ? net::DRIVING : 0) | (PED::IS_PED_SWIMMING(p) ? net::SWIMMING : 0) |
                       (ENTITY::IS_ENTITY_IN_AIR(p) ? net::IN_AIR : 0) | (PED::IS_PED_DEAD_OR_DYING(p, TRUE) || isDown() ? net::DEAD : 0) | (notYourself() ? net::ANIMAL : 0) | (seated() ? net::SITTING : 0));
    Vector3 f;
    if (flying(&f)) s.speed[0] = f.x, s.speed[1] = f.y, s.speed[2] = f.z, s.flags = uint16_t((s.flags & net::ANIMAL) | net::IN_AIR | net::FLYING);
    if (const Vector3* const b = ballSpeed(p)) s.speed[0] = b->x, s.speed[1] = b->y, s.speed[2] = b->z, s.flags = uint16_t(net::ANIMAL | (ballAir() ? net::IN_AIR : 0));
    if (!g_mayCarry || rolling()) s.flags |= kNoCarry;
    if (g_mayHurt) s.flags |= kMayHurt;
    if (g_follow >= 0) s.flags |= kFollows;
    if (vestWanted()) s.flags |= kVest;
    s.size = mySize();
    if (s.flags & net::DRIVING) {
        const Entity car = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
        const Ref r = refOf(car);
        s.who = r.who;
        s.slot = r.slot;
        s.seat = -2;
        if (exists(car))
            for (int i = VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car); --i >= -1;) if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i) == p) s.seat = int8_t(i);
    } else if (seated()) sitState(&s);
    static ULONGLONG next = 0;
    g_net.card.name = g_name;
    if (t < next) return;
    next = t + 300;
    s.weapon = notYourself() || (s.flags & net::DRIVING) ? 0 : weaponNow();
    if (s.weapon == kFist) s.weapon = 0;
    g_net.card.pill = rolling() ? kBall : isPill() ? keyOf(p) : 0;
    if (notYourself()) return;
    const auto look = fromOutfits<int (*)(uint64_t, uint64_t, uint8_t*, int, int*)>("RykersLook");
    uint8_t keys[net::kMostLook * net::kKey];
    int body = 0;
    const int n = look ? look(p.a, p.b, keys, int(net::kMostLook), &body) : -1;
    if (n < 0) return;  // being changed: the last one holds
    g_net.card.body = uint8_t(body != 0);
    g_net.card.look.assign(keys, keys + size_t(n) * net::kKey);
}

// ---- The puppets ----
Entity friendsSeat(int i) {  // the vehicle or the seat friend i is in, if it is here
    const net::State& s = g_net.peers[i].state;
    if (const Entity r = coop::rideOf(i); r.valid()) return r;
    return s.flags & (net::DRIVING | net::SITTING) && s.seat != -2 ? thingOf(seenFrom({s.who, s.slot}, i)) : Entity{};
}
bool onBodiesList(uint64_t key);  // outfit.h: the people of the tab Player Model, spoilers left out as in People
bool hasBody(int i) {  // whether friend i is near and has a body
    const net::Peer& p = g_net.peers[i];
    if (!together() || !p.in || !p.hasState || (p.state.flags & net::AWAY)) return false;
    if (p.state.flags & net::ANIMAL) {  // only one your own menu has
        if (p.card.pill == kBall) return false;  // a ball is one of their things
        const Item* const a = p.card.pill ? itemOf(PILLS, p.card.pill) : nullptr;
        if ((!a || !a->ok || hidden(*a)) && !onBodiesList(p.card.pill)) return false;  // or a person's body from Player Model
    }
    const float d = size(vec3(p.state.at) - ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    return d < (g_puppets[i].e.valid() ? kFar : kNear);
}
bool seatless(int i) { return (g_net.peers[i].state.flags & (net::DRIVING | net::SITTING)) && !friendsSeat(i).valid(); }  // in something that isn't here
bool shows(int i) { return hasBody(i) && !seatless(i); }  // whether friend i is somebody to see now
uint64_t pillOf(int i) { return g_net.peers[i].state.flags & net::ANIMAL ? g_net.peers[i].card.pill : 0; }
void forget(int i) {
    Puppet& q = g_puppets[i];
    vestOff(i + 1);
    if (q.e.valid()) removeIt(q.e, PERSON);
    const ULONGLONG busy = q.busy;
    q = Puppet{};
    q.busy = busy;
}
void wearTheirs(int i, const Entity& e) {  // worker fiber
    const net::Card c = g_net.peers[i].card;
    const uint32_t cards = g_net.peers[i].cards;
    std::vector<uint8_t> look;
    if (g_theirClothes) look = c.look;
    const auto wear = fromOutfits<const char* (*)(uint64_t, uint64_t, const uint8_t*, int, int)>("RykersWear");
    const char* const why = !wear ? RYKERS_OUTFITS " isn't there or is an older one" : look.empty() ? nullptr : wear(e.a, e.b, look.data(), int(look.size() / net::kKey), c.body);
    if (why) logf("friends: player %d's clothes: %s", i + 1, why);
    g_puppets[i].cards = cards;
}
void unseen(int i) {  // out of the way, but kept
    Puppet& q = g_puppets[i];
    if (q.on.valid()) stopClip(q.e), ENTITY::DETACH_ENTITY(q.e, TRUE, TRUE), q.on = Entity{};
    if (q.rides || PED::IS_PED_IN_ANY_VEHICLE(q.e, TRUE, TRUE, TRUE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(q.e, FALSE, FALSE), q.rides = false;
    ENTITY::SET_ENTITY_VISIBLE(q.e, FALSE);
    ENTITY::SET_ENTITY_COLLISION(q.e, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(q.e, TRUE);
    q.unseen = true;
    q.gait = -1;
    q.task = 0;
}
void seenAgain(int i) {
    Puppet& q = g_puppets[i];
    const net::State& s = g_net.peers[i].state;
    ENTITY::FREEZE_ENTITY_POSITION(q.e, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(q.e, vec3(s.at), FALSE, FALSE, TRUE, 0);
    ENTITY::SET_ENTITY_HEADING(q.e, s.heading);
    ENTITY::SET_ENTITY_COLLISION(q.e, !q.ghost, !q.ghost, FALSE);
    ENTITY::SET_ENTITY_VISIBLE(q.e, TRUE);
    q.unseen = false;
    q.task = 0;
}
void awaitSeat(int i, ULONGLONG t) {  // each frame while what they are in isn't here
    Puppet& q = g_puppets[i];
    if (!q.seatless) q.seatless = t;
    if (!q.unseen) {
        if (t - q.seatless >= 300) unseen(i);  // a packet's worth of patience: mostly it is here by then
        return;
    }
    if (t < q.task) return;
    q.task = t + 500;  // along with them, so that what asks where they are is right
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(q.e, vec3(g_net.peers[i].state.at), FALSE, FALSE, TRUE, 0);
}
// The game takes a piece of your own suit off now and then (addon\patch.h). Should it do that to the body here: it is dressed once more.
void stillWhole(int i, ULONGLONG t) {
    Puppet& q = g_puppets[i];
    if (t < q.looked || q.pill || q.unseen || !g_theirClothes || q.cards != g_net.peers[i].cards) return;
    q.looked = t + 300;
    const auto lacks = fromOutfits<int (*)(uint64_t, uint64_t, const uint8_t*, int, int)>("RykersLacks");
    const net::Card& c = g_net.peers[i].card;
    if (!lacks || c.look.empty()) return;
    if (lacks(q.e.a, q.e.b, c.look.data(), int(c.look.size() / net::kKey), c.body) <= 0) {
        if (q.redresses && t > q.redressed + 30000) q.redresses = 0;  // it stays on again
        return;
    }
    if (t < q.redressed) return;
    q.redressed = t + (2000ull << std::min(q.redresses++, 8));  // one that won't stay on isn't worth more
    logf("friends: player %d's " RYKERS_A_SUIT " has lost a piece here, putting it back", i + 1);
    q.cards = g_net.peers[i].cards - 1;
}
void makePuppet(int i) {  // worker fiber
    Puppet& q = g_puppets[i];
    if (!shows(i) || q.e.valid()) { q.busy = 0; return; }
    const int body = g_net.peers[i].card.body;
    const uint8_t life = g_net.peers[i].life;
    const uint64_t pill = pillOf(i);
    const auto model = fromOutfits<uint64_t (*)(int)>("RykersLeadModel");
    const uint64_t key = pill ? pill : model ? model(body) : 0;
    const char* why = key ? "the model didn't load" : RYKERS_OUTFITS " isn't there or is an older one";
    Entity e;
    const bool ok = key && loadModel(key) && make(false, key, vec3(g_net.peers[i].state.at), g_net.peers[i].state.heading, &e, &why) && exists(e);
    if (key) vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) {
        logf("friends: player %d couldn't be made: %s", i + 1, why);
        q.again = GetTickCount64() + 10000;
        q.busy = 0;
        return;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(e, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(e, FALSE);
    PED::SET_PED_KEEP_TASK(e, TRUE);
    if (!pill) wearTheirs(i, e);
    else q.cards = g_net.peers[i].cards;
    WAIT(300);
    if (!hasBody(i) || !exists(e) || g_net.peers[i].life != life) {  // gone in the meantime, or somebody else has that place
        removeIt(e, PERSON);
        q.busy = 0;
        return;
    }
    const uint32_t cards = q.cards;
    q = Puppet{};
    q.e = e;
    q.cards = cards;
    q.life = life;
    q.body = body;
    q.pill = pill;
    if (seatless(i)) unseen(i);  // got into something meanwhile
    else ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    logf("friends: player %d is here", i + 1);
}
void walk(const Entity& e, const Vector3& to, int gait) {
    if (g_walkWay == 0) return TASK::TASK_GO_TO_COORD_ANY_MEANS(e, to, float(gait), Entity{}, FALSE, 786603, -1.f);
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me(), FALSE);  // seen from you, as the zombies of addon\panic.h
    const float h = ENTITY::GET_ENTITY_HEADING(me()), x = to.x - c.x, y = to.y - c.y;
    TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(e, me(), vec(x * std::cos(h) + y * std::sin(h), -x * std::sin(h) + y * std::cos(h), 0), float(gait), -1, .5f, TRUE, FALSE, FALSE, FALSE, FALSE);
}
float around(float a) { return std::remainder(a, 6.2831853f); }
void movePed(const Entity& e, Walk& q, const net::State& s, ULONGLONG heard, ULONGLONG t, float step) {
    const Vector3 v = vec3(s.speed), cur = ENTITY::GET_ENTITY_COORDS(e, FALSE), own = speedOf(e);
    const Vector3 to = vec3(s.at) + v * within(float(t - std::min(t, heard)) / 1000.f, 0, .3f);  // where they are by now
    const Vector3 off = to - cur;
    const float flat = std::sqrt(off.x * off.x + off.y * off.y), speed = std::sqrt(v.x * v.x + v.y * v.y);
    const bool limp = (s.flags & (net::LIMP | net::DEAD)) != 0, air = (s.flags & (net::IN_AIR | net::SWIMMING)) != 0;
    const bool down = PED::IS_PED_RAGDOLL(e) != FALSE;  // limp here: never put somewhere nor cleared at once (bodies.h), it is pulled along until it is up
    if (!down) q.upAt = 0;
    if (!finite(cur) || (!down && (flat > 5.f || std::fabs(off.z) > (limp || air ? 5.f : 2.5f)))) {  // too far behind to walk it
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, to, FALSE, FALSE, TRUE, 0);
        ENTITY::SET_ENTITY_HEADING(e, s.heading);
        q.gait = -1;
        return;
    }
    if (limp) {
        if (!down && t >= q.knock_) knock(e), q.knock_ = t + 700;
        else if (down && t >= q.knock_ + 2500) knock(e), q.knock_ = t;  // it would get up by itself
        q.limp = true;
        q.gait = -1;
        if (down && (flat > .4f || speed > 1.f)) {
            const Vector3 w = v + off * 2.5f;
            ENTITY::SET_ENTITY_VELOCITY(e, size(w) > 25.f ? w * (25.f / size(w)) : w);
        }
        return;
    }
    if (down) {  // up there: the gentle clear, and it gets up when its knock is over. Still limp 6 s later: at once, as RykersOutfits.asi does it
        if (!q.upAt) q.upAt = t, TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
        else if (t - q.upAt > 6000) q.upAt = t, TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
        q.limp = false;
        q.gait = -1;
        if (flat > .4f) ENTITY::SET_ENTITY_VELOCITY(e, size(off) > 10.f ? off * (25.f / size(off)) : off * 2.5f);
        return;
    }
    if (q.limp) return void(q.limp = false);
    if (TASK::IS_PED_GETTING_UP(e)) return;
    const int gait = speed > 5.2f ? 3 : speed > 2.4f ? 2 : speed > .3f || flat > .7f ? 1 : 0;
    if (gait) {
        const float way = speed > .3f ? std::atan2(v.y, v.x) : std::atan2(off.y, off.x);
        if (gait != q.gait || t >= q.task || std::fabs(around(way - q.way)) > .35f) {
            const float ahead = speed > .3f ? std::max(3.f, speed * 1.5f) : 0;
            walk(e, to + vec(std::cos(way) * ahead, std::sin(way) * ahead, 0), gait);
            q.task = t + 600;
            if (q.gait <= 0) q.moving = t;
            q.way = way;
        }
        if (g_walkWay == 0 && t - q.moving > 2500 && TASK::IS_PED_STILL(e)) {  // it slides
            g_walkWay = 1;
            q.task = 0;
            logf("friends: they don't walk this way, trying the other one");
        }
        Vector3 w = v + off * 4.f;
        const float most = speed + 4.f, is = std::sqrt(w.x * w.x + w.y * w.y);
        if (is > most) w.x *= most / is, w.y *= most / is;
        if (!air) w.z = own.z;  // the ground does it
        ENTITY::SET_ENTITY_VELOCITY(e, w);
    } else if (q.gait) {
        TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
        TASK::TASK_STAND_STILL(e, -1);
        ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, own.z));
    } else if (flat > .25f || (air && std::fabs(off.z) > .2f)) ENTITY::SET_ENTITY_VELOCITY(e, vec(off.x * 3, off.y * 3, air ? off.z * 4 : own.z));
    q.gait = gait;
    const float turn = around(s.heading - ENTITY::GET_ENTITY_HEADING(e));
    if (std::fabs(turn) > .03f) ENTITY::SET_ENTITY_HEADING(e, around(s.heading - turn + turn * std::min(1.f, step * 9.f)));
}
void giveTo(int i, uint32_t w) {  // worker fiber: what the friend has in their hands. It is for looks: a puppet never fights
    const Entity e = g_puppets[i].e;
    const char* why = "";
    if (e.valid() && exists(e) && !giveWeapon(e, w, &why)) logf("friends: a weapon for player %d: %s", i + 1, why);
}
void movePuppet(int i, ULONGLONG t, float step) {
    if (carryBusy(i)) return;  // in your gun
    Puppet& q = g_puppets[i];
    if (seatless(i)) return awaitSeat(i, t);
    q.seatless = 0;
    if (q.unseen) seenAgain(i);
    const net::Peer& p = g_net.peers[i];
    const net::State& s = p.state;
    const Entity in = friendsSeat(i);
    const bool drives = (s.flags & net::DRIVING) != 0, sits = (s.flags & net::SITTING) != 0;
    if (q.on.valid() && (!sits || !(in == q.on))) {  // up again
        stopClip(q.e);
        ENTITY::DETACH_ENTITY(q.e, TRUE, TRUE);
        ENTITY::SET_ENTITY_COLLISION(q.e, TRUE, TRUE, FALSE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(q.e, FALSE, FALSE);
        q.on = Entity{};
        q.gait = -1;
    }
    if (q.rides && !drives) {  // and out
        q.rides = false;
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(q.e, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(q.e, vec3(s.at), FALSE, FALSE, TRUE, 0);
        q.gait = -1;
    }
    if (q.ghost != ((s.flags & net::FLYING) != 0) && !sits && !drives) {
        q.ghost = !q.ghost;
        ENTITY::SET_ENTITY_COLLISION(q.e, !q.ghost, !q.ghost, FALSE);
        PED::SET_PED_GRAVITY(q.e, !q.ghost);
    }
    if (drives) {
        if (!in.valid() || s.seat < -1 || s.seat >= VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(in)) return;  // a seat it hasn't got
        if (t < q.task || VEHICLE::GET_PED_IN_VEHICLE_SEAT(in, s.seat) == q.e) return;
        q.task = t + 700;
        q.rides = true;
        if (!VEHICLE::IS_VEHICLE_SEAT_FREE(in, s.seat)) return;
        PED::SET_PED_INTO_VEHICLE(q.e, in, s.seat);
        if (s.seat == -1) VEHICLE::SET_VEHICLE_ENGINE_ON(in, TRUE, TRUE, FALSE);
        return;
    }
    if (sits) {
        if (in.valid()) sitPuppet(q.e, in, s.seat, vec3(s.speed), q, t);
        return;
    }
    if (s.weapon != q.weapon && t >= q.armed && !q.pill) {
        q.armed = t + 1500;
        q.weapon = s.weapon;
        const Item* const w = itemOf(WEAPONS, s.weapon);
        if (w && w->ok && !hidden(*w)) g_builds.push_back([i] { giveTo(i, g_puppets[i].weapon); });
        else WEAPON::SET_CURRENT_PED_WEAPON(q.e, kFist, TRUE, 0, FALSE, FALSE, 0);
    }
    if (emotePuppet(q.e, q, s, t)) return;
    movePed(q.e, q, s, p.heard, t, step);
}
#include "mappins.h"
void nameTag(int i) {
    const net::Peer& p = g_net.peers[i];
    if (!p.in || !p.hasState || (p.state.flags & net::AWAY)) return;
    const Entity& e = g_puppets[i].e;
    const Vector3 at = e.valid() && exists(e) && !g_puppets[i].unseen ? ENTITY::GET_ENTITY_COORDS(e, FALSE) : vec3(p.state.at);
    const float d = size(at - ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    float x, y;
    if (d > 400.f || !onScreen(at + vec(0, 0, p.state.flags & (net::LIMP | net::DEAD) ? .6f : 1.15f), &x, &y)) return;
    std::string s = p.card.name.empty() ? "Player " + std::to_string(i + 1) : p.card.name;
    if (p.state.flags & net::DRIVING) s += p.state.seat >= 0 ? "  (riding along)" : "  (driving)";
    if (p.state.flags & net::ANIMAL) s += p.card.pill == kBall ? BALL_TEXT("  (a ball)") : itemOf(PILLS, p.card.pill) ? "  (an animal)" : "  (somebody else)";
    if (p.state.flags & net::DEAD) s += "  (down)";
    if (d > 40.f) s += "  " + std::to_string(int(d)) + " m";
    const float h = within(.03f - d * .0003f, .016f, .028f), w = s.size() * h * .5f / g_wide + .01f;
    drawRect(x - w / 2, y - h * 1.3f, w, h * 1.25f, thin(kBack, 0x90));
    drawRect(x - w / 2, y - h * .05f, w, .002f, friendColor(i));
    drawText(s.c_str(), x, y - h * 1.2f, h, kText, 1);
}

// ---- The host's time and weather ----
bool ordinary(uint32_t weather) {  // on the menu's own list: what belongs to missions is left alone
    for (const Item& i : g_tabs[WORLD].items) if (i.key == (kIsWeather | weather)) return true;
    return false;
}
void hostsSky(ULONGLONG t) {
    static ULONGLONG next = 0;
    if (t < next || !g_net.worldAt) return;
    next = t + 1000;
    const net::World& w = g_net.world;
    int d = (w.hour * 60 + w.minute) - (CLOCK::GET_CLOCK_HOURS() * 60 + CLOCK::GET_CLOCK_MINUTES());
    d = (d % 1440 + 1440 + 720) % 1440 - 720;
    if (std::abs(d) >= 3 || ((w.stopped & 1) && d)) CLOCK::SET_CLOCK_TIME(w.hour, w.minute, 0, FALSE);
    stopClock((w.stopped & 1) != 0);
    g_hostClock = (w.stopped & 1) != 0;
    setNoThink((w.stopped & 2) != 0);
    g_hostNoThink = (w.stopped & 2) != 0;
    if (!w.weather || w.weather == g_hostWeather || !ordinary(w.weather)) return;
    if (!g_weatherSet) g_ownWeather = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    g_weatherSet = true;
    g_hostWeather = w.weather;
    vh::invoke<void>(kSetWeather, w.weather, 1, 1, 0, 0.0f, 2, 0);
    vh::invoke<void>(kFreezeWeather, 1);
}
// A friend's change of the time or the weather goes to the host, who makes it and tells everybody, as ever. Said three times: a packet may get lost.
struct SkyAsk { uint32_t id; uint64_t key; int left; ULONGLONG next; };
std::vector<SkyAsk> g_skyAsks;
uint32_t g_skyHeard[net::kSlots][8] = {}, g_skyAt[net::kSlots] = {};
bool skyDo(uint64_t key);  // menu.h: false, it isn't one of those
void askSky(uint64_t key) {
    static uint32_t id = uint32_t(GetTickCount64());
    if (g_skyAsks.size() < 8) g_skyAsks.push_back({++id, key, 3, 0});
}
void tellSky(ULONGLONG t) {
    for (SkyAsk& a : g_skyAsks) {
        if (t < a.next) continue;
        a.next = t + 150;
        --a.left;
        net::Out o;
        o.put(a.id).put(a.key);
        say(S_SKY, o);
    }
    g_skyAsks.erase(std::remove_if(g_skyAsks.begin(), g_skyAsks.end(), [](const SkyAsk& a) { return a.left <= 0; }), g_skyAsks.end());
}
bool hearSky(int from, net::In in) {
    const uint32_t id = in.get<uint32_t>();
    const uint64_t key = in.get<uint64_t>();
    if (!in.ok) return false;
    if (g_net.role() != net::HOSTING || std::find(std::begin(g_skyHeard[from]), std::end(g_skyHeard[from]), id) != std::end(g_skyHeard[from])) return true;
    g_skyHeard[from][g_skyAt[from]++ % 8] = id;
    if (!skyDo(key)) return false;
    logf("friends: player %d changed the time or the weather", from + 1);
    return true;
}
void backToOwnSky() {
    g_skyAsks.clear();
    if (g_hostWeather) ownWeather();
    if (g_hostClock) stopClock(false);
    if (g_hostNoThink) setNoThink(false);
    g_hostWeather = 0;
    g_hostClock = g_hostNoThink = false;
}

#include "coopstate.h"
// ---- Host, Join, Leave ----
void leaveFriends(bool say) {
    const bool was = g_net.role() != net::OFF || g_hostBy;
    if (say) g_went = NOTHING_WRONG;
    g_probe.reset();
    g_test = NO_TEST;
    g_relayLost = g_wasOpen = false;
    g_askSince = 0;
    g_lookup.stop();
    g_hostBy = 0;
    g_double.reset();
    g_net.leave();
    thingsOver();
    carryOver();
    hurtOver();
    backToOwnSky();
    pins::over();
    coop::over();  // before the next line: in the story, somebody who isn't a ghost of ours for sure is never taken away
    for (int i = 0; i < net::kSlots; ++i) forget(i);
    if (say) notify(was ? "You're playing alone again" : "You're not playing with anybody");
}
const std::string& relayName() { return ownRelay() ? g_relay : g_listName; }
bool mayStart(int went) {  // went: what it is called if not
    if (counts::g_phase > counts::CHOOSING) return wrong(went, "Turn Autosave off first (Options): while you play together, your own story can't go on"), false;
    if (g_net.role() == net::OFF && !g_hostBy) {
        g_went = NOTHING_WRONG;
        if (went == JOIN_FAILED && myAddresses().empty()) return wrong(went, "This PC isn't on a network. Connect it to Wi-Fi or a cable, then try again"), false;
        return true;
    }
    notify("Leave first: you're already playing together");
    return false;
}
void knowMe() {  // so that a host knows you again after your game was started anew: no name does, and nobody else has it
    static bool done = false;
    if (done) return;
    char b[200];
    bool good = false;
    if (FILE* f = file(L"Rykers\\player.txt", L"rb")) {
        net::ListKey k;
        while (fgets(b, sizeof b, f)) if (!strncmp(b, "secret=", 7) && net::readListKey(std::string(b + 7).substr(0, 32), &k)) memcpy(g_net.me, k.data(), 16), good = true;
        fclose(f);
    } else if (net::randomBytes(g_net.me, 16)) {
        good = true;
        if (FILE* w = file(L"Rykers\\player.txt", L"wbx")) {
            fprintf(w, "# Lets a friend's game see that it is you who comes back after a crash. Made by chance, it says nothing about you or this PC. Give it to nobody.\r\nsecret=");
            for (const uint8_t c : g_net.me) fprintf(w, "%02x", c);
            fprintf(w, "\r\n");
            fclose(w);
        }
    }
    done = good;
}
void hostNow(bool alone, uint32_t relay) {
    std::vector<uint32_t> to = alone ? std::vector<uint32_t>{htonl(INADDR_LOOPBACK)} : myAddresses();
    in_addr out{};
    if (!alone && !g_public.empty()) {
        if (InetPtonA(AF_INET, g_public.c_str(), &out) == 1) to.push_back(out.s_addr);
        else logf("friends: the address in multiplayer.txt isn't one");
    }
    g_net.gameBuild = gameVersion(), g_net.modVersion = kModVersion, g_net.vodka = vodkaVersion();
    g_net.relayIp = relay;
    g_net.relayKey = ownRelay() ? g_relayKey : g_hostKey;
    g_net.listHex = ownRelay() ? "" : g_listHex;
    const std::string& at = relayName();
    const size_t colon = at.rfind(':');
    const int port = colon == std::string::npos ? 0 : atoi(at.c_str() + colon + 1);
    g_net.relayPort = port > 0 && port < 65536 ? uint16_t(port) : net::kRelayPort;
    if (relay) to.erase(std::remove_if(to.begin(), to.end(), [](uint32_t a) { return !net::atHome(a); }), to.end());  // the relay is the way in: nobody has to know this one
    if (const char* const why = g_net.host(g_port, to, alone)) {
        const int went = g_test ? TEST_FAILED : HOST_FAILED;
        leaveFriends(false);
        return wrong(went, why);
    }
    logf("friends: hosting%s, %zu addresses in the code", alone ? " for yourself" : "", to.size());  // never the code or the addresses themselves
    if (g_test) return;
    if (!alone) return notify(toClipboard(inviteText()) ? "You're hosting. The invite is on your clipboard: paste it to your friends. Only give it to people you trust" : "You're hosting, but the clipboard is busy: click Copy Invite");
    g_steps.clear();
    g_double.reset(new net::Net);
    g_double->gameBuild = g_net.gameBuild;
    if (const char* const why = g_double->join(g_net.invite(), GetTickCount64())) { leaveFriends(false); return wrong(HOST_FAILED, why); }
    notify("Your double is coming: it does what you do, a moment later");
}
void hostGame(bool alone) {
    const bool test = g_test != NO_TEST;
    g_test = NO_TEST;  // until it may start
    if (!mayStart(test ? TEST_FAILED : HOST_FAILED)) return;
    if (!alone && myAddresses().empty()) return wrong(test ? TEST_FAILED : HOST_FAILED, "This PC isn't on a network. Connect it to Wi-Fi or a cable, then try again");
    g_test = test ? TEST_OPENS : NO_TEST;
    if (alone || !hasRelay()) return hostNow(alone, 0);
    g_lookup.ask(relayName().substr(0, relayName().rfind(':')));
    g_hostBy = GetTickCount64() + 6000;
    if (!g_test) notify("Looking for the relay...");
}
void hostSoon(ULONGLONG t) {  // once the relay's address is known, or it took too long
    uint32_t ip = 0;
    if (!g_hostBy || (!g_lookup.ready(&ip) && t < g_hostBy)) return;
    g_lookup.stop();
    g_hostBy = 0;
    if (!ip) logf("friends: the relay's name leads nowhere");
    g_relayLost = !ip;
    hostNow(false, ip);
    if (!ip && !g_test && g_net.role() == net::HOSTING) notify((troubleText(NOT_FOUND) + " Until then only people on your network or VPN can join").c_str());
}
void relayNews(ULONGLONG t) {  // what becomes of the room there
    static int was = 0;
    static ULONGLONG since = 0;
    const int is = g_net.role() == net::HOSTING ? int(g_net.room()) : 0;
    if (is != was) {
        was = is;
        since = t;
        g_askSince = is == net::Net::ASKING ? t : 0;
        g_wasOpen |= is == net::Net::OPEN_;
        if (is) logf("friends: the relay: %s", is == net::Net::OPEN_ ? "ready" : is == net::Net::REFUSED ? "doesn't take the key" : "asking");
        if (is == net::Net::OPEN_ && !g_test && !g_sixm.ours()) notify(g_net.listed ? "Your game is on the list: friends can click it to join" : "The relay is ready: friends can join from anywhere");
        if (is == net::Net::REFUSED && !g_test) notify((troubleText(WRONG_KEY) + " Until then only people on your network or VPN can join").c_str());
    } else if (is == net::Net::ASKING && since && t - since > kRelayWait) {
        since = 0;
        if (!g_test) notify((troubleText(NO_ANSWER) + " Until then only people on your network or VPN can join").c_str());
    }
}
// ---- The list ----
bool listPlace(std::string* name, uint16_t* port, net::ListKey* key) {  // your own relay's, or the one that came with the pack
    const bool own = !g_relay.empty() && !g_relayKey.empty();
    const std::string& at = own ? g_relay : g_listName;
    net::ListKey k;
    if (at.empty() || !(own ? net::listKeyOf(g_relayKey, &k) : net::readListKey(g_listHex, &k))) return false;
    const size_t colon = at.rfind(':');
    const int p = colon == std::string::npos ? 0 : atoi(at.c_str() + colon + 1);
    if (name) *name = at.substr(0, colon);
    if (port) *port = p > 0 && p < 65536 ? uint16_t(p) : net::kRelayPort;
    if (key) *key = k;
    return true;
}
void refreshGames(bool say) {
    const ULONGLONG t = GetTickCount64();
    g_listAgain = t + 15000;
    std::string name;
    if (g_net.role() != net::OFF || g_listBy || g_games.is() == net::Games::ASKING) return;
    if (!listPlace(&name, &g_listPort, &g_listKey)) {
        if (say) notify(kPublic ? RYKERS_NO_SERVER : "This copy of the mod doesn't know a server. Ask your friend for an invite");
        return;
    }
    g_listLookup.ask(name);
    g_listBy = t + 5000;
}
void listTick(ULONGLONG t) {
    uint32_t ip = 0;
    if (g_listBy && (g_listLookup.ready(&ip) || t >= g_listBy)) {
        g_listLookup.stop();
        g_listBy = 0;
        g_games.ask(ip ? ip : htonl(INADDR_LOOPBACK), ip ? g_listPort : uint16_t(9), g_listKey, t);  // nowhere: it stays silent
    }
    g_games.tick(t);
    if (!g_typing && g_ask) {  // done typing, or clicked elsewhere
        if (g_ask == ASK_MINE) keepFriends();
        g_ask = NOTHING_ASKED;
        g_try.clear();
    }
    g_net.listed = g_onList && !g_double && !g_test && !g_sixm.ours();  // a SixM server's room is for who is on that server
    if (g_ask != ASK_MINE) g_net.password = g_password;
}
void joinOpened(const std::string& password) {
    if (!mayStart(JOIN_FAILED)) return;  // asked again: typing the password took a while
    net::Invite v;
    if (!g_wanted.open(g_listKey, password, &v)) {
        logf("friends: joining from the list failed: %s", g_wanted.locked ? "not the password" : "the game's line couldn't be opened");
        return wrong(JOIN_FAILED, g_wanted.locked ? "That's not the password. Ask your friend for it, then click their game again" : "That game can't be opened. Refresh the list and try again");
    }
    g_net.gameBuild = gameVersion(), g_net.modVersion = kModVersion, g_net.vodka = vodkaVersion();
    knowMe();
    if (const char* const why = g_net.join(v, GetTickCount64())) return wrong(JOIN_FAILED, why);
    g_joinSince = GetTickCount64();
    logf("friends: joining from the list");
    notify("Joining...");
}
void joinListed(size_t i) {
    if (i >= g_games.list.size() || !mayStart(JOIN_FAILED)) return;
    g_wanted = g_games.list[i];
    if (g_wanted.version != net::kVersion) {
        logf("friends: not joined: their mod messages are %d, here %d", int(g_wanted.version), int(net::kVersion));
        return wrong(JOIN_FAILED, g_wanted.version < net::kVersion ? "Their mod is older than yours. They need the newest one first" : "Their mod is newer than yours. You need the newest one: " RYKERS_GET_NEWEST);
    }
    if (g_wanted.build != gameVersion()) return wrong(JOIN_FAILED, "They have another version of the game. You both need the same one");
    if (g_wanted.players >= g_wanted.most) return wrong(JOIN_FAILED, "That game is full. Try again when somebody has left");
    if (!g_wanted.locked) return joinOpened("");
    g_try.clear();
    g_ask = ASK_THEIRS;
    g_typing = true;
}
void typedHere(int vk) {  // a password, in small letters and numbers
    std::string& s = g_ask == ASK_MINE ? g_password : g_try;
    if (vk == VK_RETURN) {
        const bool mine = g_ask == ASK_MINE;
        g_typing = false;
        if (!mine) return joinOpened(net::cleanPassword(s));
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return notify(s.empty() ? "No password: who sees your game on the list can join" : "Password set: who joins from the list has to type it. An invite works without");
    }
    if (vk == VK_BACK) { if (!s.empty()) s.pop_back(); }
    else if (s.size() < net::kPassword && ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk == VK_SPACE && !s.empty()))) s += char(tolower(vk));
}
void joinGame() {
    if (!mayStart(JOIN_FAILED)) return;
    g_net.gameBuild = gameVersion(), g_net.modVersion = kModVersion, g_net.vodka = vodkaVersion();
    knowMe();
    if (const char* const why = g_net.join(fromClipboard(), GetTickCount64())) return wrong(JOIN_FAILED, why);
    g_joinSince = GetTickCount64();
    logf("friends: joining");
    notify("Looking for your friend's game...");
}
void testHosting() {
    g_test = TEST_OPENS;
    hostGame(false);
}
void testTick(ULONGLONG t) {  // host as ever, let a friend of our own knock, say how it went, and stop hosting
    if (!g_test || g_hostBy) return;
    if (g_net.role() != net::HOSTING) { g_test = NO_TEST; return g_probe.reset(); }
    if (g_test == TEST_OPENS) {
        const Trouble w = relayTrouble(t);
        if (g_net.room() != net::Net::NO_RELAY && g_net.room() != net::Net::OPEN_ && !w) return;  // the relay is still being called
        net::Invite v;
        net::readInvite(g_net.invite(), &v);
        g_testRelay = g_net.room() == net::Net::OPEN_;
        if (g_testRelay) v.to.clear();  // the way a friend elsewhere comes, and no other
        else v.relay = 0, v.relayPort = 0;
        if (!g_testRelay && v.to.empty()) v.to = {htonl(INADDR_LOOPBACK)};
        g_probe.reset(new net::Net);
        g_probe->gameBuild = g_net.gameBuild;
        g_probe->card.name = "Test";
        g_probe->mine.flags = net::AWAY;  // nobody is shown for it
        g_probe->join(v, t);
        g_test = TEST_KNOCKS;
        g_testAt = t;
        return;
    }
    g_probe->tick(t);
    const bool in = g_probe->role() == net::IN_GAME;
    if (!in && g_probe->role() != net::OFF && t - g_testAt < kTestFor) return;
    const Trouble w = relayTrouble(t);
    const std::string others = whoCanJoin();
    std::string why = !in ? g_testRelay ? "A pretend friend couldn't get in over the relay. Check your internet, then test again" : "A pretend friend on this PC couldn't get in. Let the game through your Windows firewall and antivirus, then test again"
                    : g_testRelay ? "A pretend friend got in over the relay. Friends can join from anywhere: click Host A Game"
                    : w ? "Hosting works on this PC, but not over the relay. " + troubleText(w) + " Until then only people on your network or VPN can join"
                        : "A pretend friend got in. " + others + " Not tested: your router and your Windows firewall";
    g_probe->leave();
    leaveFriends(false);
    wrong(in && !w ? TEST_PASSED : TEST_FAILED, why);
}
enum { PLACE_LAND, PLACE_THERE, PLACE_LATER, PLACE_NOT };  // on land, so not its business; you are there; not just now; it didn't work, and it has said so
int placeGoTo(const Vector3& to, bool quiet);  // places.h
bool placeWaits(const Vector3& to);  // out there, and the host hasn't said yet where exactly
bool photoOn();  // photo.h
void land();     // fly.h
void standUp();  // seats.h
bool racing();   // races.h
bool inScene() {  // a cutscene, a black screen, photo mode: nobody is moved about then
    return DLC::GET_IS_LOADING_SCREEN_ACTIVE() || !gameCam() || CAM::IS_SCREEN_FADED_OUT() || CAM::IS_SCREEN_FADING_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || photoOn();
}
bool deadOrDown(const Ped& p) { return isDown() || PED::IS_PED_DEAD_OR_DYING(p, TRUE); }
bool standAt(const Entity& you, const Vector3& at, float* z) {  // what is under you there: a floor, the ground, a thing, or the sea over it
    const bool any = fall::floorUnder(you, at + vec(0, 0, 1.2f), z);
    alignas(16) float w[4] = {};
    const bool sea = WATER::GET_WATER_HEIGHT_NO_WAVES(at + vec(0, 0, 1.2f), reinterpret_cast<Any>(w)) && std::isfinite(w[0]) && w[0] < at.z + 1.2f && (any ? w[0] > *z : w[0] > at.z - 150.f);
    if (sea) *z = w[0];
    return any || sea;
}
bool freeWay(const Vector3& a, const Vector3& b, const Entity& you, const Entity& them) {  // no wall between them and where you would stand
    const Hit h = fall::ray(a + vec(0, 0, .5f), b + vec(0, 0, .5f), you);
    return !h.any || (h.e.valid() && (h.e == you || (them.valid() && h.e == them)));
}
enum { WENT, NOT_YET, NOWHERE, WENT_OUT };  // WENT_OUT: to a map at sea, which says what there is to say itself
int toFriend(int i, const std::function<bool()>& still = nullptr) {  // on a worker fiber: next to them, and on the ground there before you can fall. still: by itself, after joining, as long as that says so
    const bool joined = still != nullptr;
    const Ped p = me();
    const net::Peer& f = g_net.peers[i];
    if (joined) {  // nobody clicked: so not a word, it is tried again
        if (!still() || !f.in || !f.hasState || (f.state.flags & (net::AWAY | net::IN_AIR)) || !exists(p) || notYourself() || deadOrDown(p) || racing() || inScene()) return NOT_YET;
        standUp();
        land();
        if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        for (int k = 0; k < 10 && PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE); ++k) WAIT(0);
        if (!still() || !(p == me()) || PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return NOT_YET;
    }
    const auto no = [&](const char* s) { if (!joined) notify(s); return NOT_YET; };
    if (!f.in || !f.hasState || (f.state.flags & net::AWAY)) return no("They're loading just now. Try again in a moment");
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return no("Get out of the vehicle first");
    if (notYourself()) return no("Be yourself first: Creature Puppet, Back To Yourself");
    if (deadOrDown(p)) return no("Not while you're down");
    if (f.state.flags & net::IN_AIR) return no("They're in the air just now. Try again in a moment");
    const bool drives = (f.state.flags & net::DRIVING) != 0;
    const float h = f.state.heading;
    const Vector3 they = vec3(f.state.at), front = vec(-std::sin(h), std::cos(h), 0), right = vec(std::cos(h), std::sin(h), 0);
    switch (placeGoTo(they - front * 1.6f - vec(0, 0, 1.f), joined)) {  // places.h: they are at a map at sea, which is built here first
        case PLACE_THERE: return WENT_OUT;
        case PLACE_LATER: return NOT_YET;
        case PLACE_NOT: return NOWHERE;
        default: break;
    }
    const auto fine = [&] { return counts::playing() && exists(p) && p == me() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && (!joined || still()); };  // the story was loaded meanwhile: hands off
    const auto wait = [&](const Vector3& at, int most) {  // held there until the ground around is loaded
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, at, FALSE, FALSE, TRUE, 0);
        bool there = false;
        for (int k = 0; k < most && !there && fine(); ++k) {
            STREAMING::REQUEST_COLLISION_AT_COORD(at);
            WAIT(100);
            there = k > 4 && fine() && ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p);
        }
        return there;
    };
    const Vector3 home = ENTITY::GET_ENTITY_COORDS(p, FALSE), behind = they - front * (drives ? 5.f : 1.6f) + vec(0, 0, .3f);
    holdStill(p, true);
    const bool there = wait(behind, 120);
    Vector3 to = behind;
    float z = 0;
    bool got = false, low = false;
    const Entity them = !exists(g_puppets[i].e) ? Entity{} : PED::IS_PED_IN_ANY_VEHICLE(g_puppets[i].e, FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(g_puppets[i].e, FALSE)) : Entity(g_puppets[i].e);
    const float side = drives ? 3.5f : 1.6f;
    for (int k = 0; k < 50 && !got && fine(); ++k) {  // a floor there may come a moment later
        for (const Vector3& at : {behind, they + right * side + vec(0, 0, .3f), they - right * side + vec(0, 0, .3f), they + front * (drives ? 6.f : 1.6f) + vec(0, 0, .3f)}) {
            if (!freeWay(they, at, p, them) || !standAt(p, at, &z)) continue;
            got = true, to = vec(at.x, at.y, z + 1.f), low = at.z - z > 4.f;
            break;
        }
        if (!got) WAIT(100);
        if (!got && they.z < 150.f && k == 20) break;
    }
    for (const float high : {150.f, 70.f}) {  // they fly high up: the ground shows only from nearer
        if (got || !fine() || they.z < high) continue;
        const Vector3 at = vec(behind.x, behind.y, high);
        wait(at, 60);
        if (fine() && standAt(p, at, &z)) got = low = true, to = vec(at.x, at.y, z + 1.f);
    }
    if (fine() && got && low) {  // you don't start up there with them: down on the ground, and that has to be there too
        wait(to, 60);
        float now = 0;
        if (fine() && standAt(p, to, &now)) to.z = now + 1.f;
    }
    if (!fine()) {
        if (exists(p)) holdStill(p, false);
        return NOT_YET;
    }
    if (got) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, to, FALSE, FALSE, TRUE, 0);
    else wait(home, 120);  // nothing to stand on: back, rather than let go in the sky
    if (exists(p)) holdStill(p, false);
    logf("friends: %s player %d%s%s, the ground %s", got ? "gone to" : "no floor beside", i + 1, joined ? " after joining" : "", low ? ", down on the ground below them" : "", there ? "was there" : "wasn't reported");
    if (!got) return no("There's nothing to stand on beside them. Try again in a moment"), NOWHERE;
    return WENT;
}

// ---- Joining: next to the host ----
// The host may be loading, in the air or driving fast just then, and you may be an animal or down: it waits for up to two minutes, and never moves you twice.
struct Arriving { bool on = false, busy = false; ULONGLONG since = 0, next = 0, ready = 0; unsigned no = 0; int failed = 0; } g_arriving;
void justJoined(ULONGLONG t) {  // each frame, also out of a game
    static bool was = false;
    const bool in = g_net.role() == net::IN_GAME;
    if (in != was) g_arriving = {in && g_atHost, false, t, t + 700, 0, g_arriving.no + 1};
    was = in;
}
void arrive(ULONGLONG t, bool clean) {  // clean: Kerosene hides everything just now
    Arriving& a = g_arriving;
    if (!a.on || a.busy || clean || t < a.next) return;
    a.next = t + 250;
    const net::Peer& f = g_net.peers[0];
    const std::string who = f.card.name.empty() ? "the host" : f.card.name;
    if (!g_atHost || coop::isOn()) { a.on = false; return; }  // coop.h brings you along itself
    if (t - a.since > 120000) {
        a.on = false;
        return notify(("You weren't put next to " + who + ": click Go To in the Friends tab").c_str());
    }
    const Ped p = me();
    if (!f.in || !f.hasState || !exists(p) || (f.state.flags & (net::AWAY | net::IN_AIR)) || deadOrDown(p) || notYourself() || racing() || inScene() || g_builds.size() >= 8) { a.ready = 0; return; }
    if (size(vec3(f.state.at) - ENTITY::GET_ENTITY_COORDS(p, FALSE)) < 60.f) { a.on = false; return; }  // you are there
    if (t - a.since < 8000 && placeWaits(vec3(f.state.at))) return;
    if (!a.ready) a.ready = t;
    if (size(vec3(f.state.speed)) > 8.f && t - a.ready < 15000) return;  // they drive fast: you would be left behind at once
    a.busy = true;
    const unsigned no = a.no;
    const std::shared_ptr<void> done(nullptr, [no](void*) { if (g_arriving.no == no) g_arriving.busy = false; });  // also when it is dropped undone
    g_builds.push_back([done, no, who] {
        const auto still = [no] { return g_arriving.no == no && g_arriving.on; };
        const int how = toFriend(0, still);
        if (!still()) return;
        if (how == NOT_YET) return;
        if (how == NOWHERE && ++g_arriving.failed < 3) { g_arriving.next = GetTickCount64() + 10000; return; }  // not to and fro all the time
        g_arriving.on = false;
        if (how == WENT) notify(("You're with " + who).c_str());
        else if (how == NOWHERE) notify(("You couldn't be put next to " + who + ": try Go To in the Friends tab").c_str());
    });
}
void staysHere() { g_arriving.on = false; }  // you go somewhere yourself: then you aren't fetched any more

// ---- The Friends tab ----
void friendsTab() {  // what there is to click now
    static int was = -1;
    int is = int(g_net.role()) | (g_double ? 8 : 0) | (g_theirClothes ? 16 : 0) | (g_hostBy ? 32 : 0) | (g_onList ? 64 : 0) | (g_ask == ASK_MINE ? 128 : 0) | (g_password.empty() ? 0 : 1 << 20) | (g_mayCarry ? 1 << 21 : 0) | (g_mayHurt ? 1 << 22 : 0) | (g_onMap ? 1 << 23 : 0) | (g_test ? 1 << 24 : 0);
    for (int i = 0; i < net::kSlots; ++i) is |= (g_net.peers[i].in ? 1 : 0) << (8 + i);
    is |= (g_sixmSays.present ? 1 << 24 : 0) | (g_sixm.on ? 1 << 25 : 0);
    static uint32_t names = 0;
    uint32_t n = 0;
    for (const net::Peer& p : g_net.peers) n += p.cards * 31 + uint32_t(p.in);
    static std::string typing;
    if (is == was && n == names && typing == g_password) return;
    typing = g_password;
    was = is;
    names = n;
    Tab& t = g_tabs[FRIENDS];
    t.items.clear();
    t.cats.clear();
    if (g_net.role() == net::OFF && !g_hostBy) {
        put(FRIENDS, "Together", "Host A Game", HOST);
        put(FRIENDS, "Together", "Refresh The List", REFRESH);
        put(FRIENDS, "Together", "Join With An Invite", JOIN);
        put(FRIENDS, "Together", "Test My Hosting", TEST_HOST);
        put(FRIENDS, "Together", "Try It Alone", DOUBLE);
    } else {
        if (g_net.role() == net::HOSTING && !g_double && !g_test) put(FRIENDS, "Together", "Copy Invite", COPY);
        put(FRIENDS, "Together", g_test ? "Stop The Test" : g_net.role() == net::JOINING ? "Stop Looking" : g_net.role() == net::HOSTING ? "Stop Hosting" : "Leave", LEAVE);
        for (int i = 0; i < net::kSlots; ++i)
            if (g_net.peers[i].in && !g_test) put(FRIENDS, "Together", "Go To " + (g_net.peers[i].card.name.empty() ? "Player " + std::to_string(i + 1) : g_net.peers[i].card.name), uint64_t(TO_FRIEND) + i);
    }
    if (!g_double && g_net.role() != net::IN_GAME && g_net.role() != net::JOINING && hasRelay()) {  // for who can host there
        put(FRIENDS, "Together", "My Game On The List", ON_LIST);
        put(FRIENDS, "Together", g_ask == ASK_MINE ? "Password: " + g_password + "|" : g_password.empty() ? "Password: None" : "Password: On (click: change)", PASSWORD);
    }
    put(FRIENDS, "Together", "Their Own Clothes", THEIR_CLOTHES);
    put(FRIENDS, "Together", "Friends May Pick Me Up", MAY_CARRY);
    put(FRIENDS, "Together", "Friends Can Hurt Me", MAY_HURT);
    put(FRIENDS, "Together", "Start Next To The Host", AT_HOST);
    put(FRIENDS, "Together", "Friends On The Map", ON_MAP);
    t.checked = t.items.size();
}
bool friendsAct(int what) {
    switch (what) {
        case HOST: hostGame(false); return true;
        case DOUBLE: hostGame(true); return true;
        case TEST_HOST: testHosting(); return true;
        case JOIN: joinGame(); return true;
        case COPY: notify(toClipboard(inviteText()) ? "The invite is on your clipboard: paste it to your friends" : "The clipboard is busy. Try again"); return true;
        case LEAVE: g_sixm.byHand(); leaveFriends(true); return true;
        case REFRESH:
            if (g_guide) g_guide = false, keepFriends();
            refreshGames(true);
            return true;
        case ON_LIST:
            g_onList = !g_onList;
            keepFriends();
            notify(g_onList ? "Your game shows on the list when you host" : "Your game isn't on the list: only who has your invite gets in");
            return true;
        case PASSWORD:
            g_ask = ASK_MINE;
            g_typing = true;
            notify("Type a password, then Enter. Empty: none");
            return true;
        case MAY_CARRY:
            g_mayCarry = !g_mayCarry;
            keepFriends();
            notify(g_mayCarry ? "Friends can pick you up with the Physics Weapon" : "Nobody can pick you up with the Physics Weapon");
            return true;
        case MAY_HURT:
            g_mayHurt = !g_mayHurt;
            keepFriends();
            notify(g_mayHurt ? "Friends can hurt you now. You can hurt those who have this on too" : "Friends can't hurt you");
            return true;
        case AT_HOST:
            g_atHost = !g_atHost;
            keepFriends();
            notify(g_atHost ? "When you join a game, you start next to the host" : "When you join a game, you stay where you are. Go To brings you to them");
            return true;
        case ON_MAP: pins::flip(); keepFriends(); return true;
        case THEIR_CLOTHES:
            g_theirClothes = !g_theirClothes;
            for (int i = 0; i < net::kSlots; ++i) forget(i);  // made anew
            notify(g_theirClothes ? "Friends show in what they wear" : "Friends show in Jason's or Lucia's usual clothes");
            return true;
    }
    if (what < TO_FRIEND || what >= TO_FRIEND + net::kSlots) return false;
    staysHere();
    if (g_builds.size() < 8) g_builds.push_back([what] { toFriend(what - TO_FRIEND); });
    return true;
}
void friendsText(float x, float y) {  // under what is going on (coopguide.h)
    std::vector<std::string> l;
    const int n = g_net.players();
    if (g_hiddenTheirs && together()) l.push_back(std::to_string(g_hiddenTheirs) + " of your friends' things are hidden: you haven't met them in your story, or your game doesn't have them.");
    if (together() && !g_test) {
        l.push_back(g_double ? "Your double copies you and your props, not cars or people." : std::to_string(n) + " of " + std::to_string(net::kPlayers) + " playing. " + "The time and the weather are the same for everybody.");
        if (g_onMap && !g_double) l.push_back("Your friends show on your map, with their names, however far away they are.");
        for (int i = 0; i < net::kSlots; ++i) {
            const net::Peer& p = g_net.peers[i];
            if (!p.in) continue;
            std::string s = p.card.name.empty() ? "Player " + std::to_string(i + 1) : p.card.name;
            if (p.silent || GetTickCount64() - p.heard > 20000) s += ": not answering (loading, or the connection is gone)";
            else if (!p.hasState || (p.state.flags & net::AWAY) || GetTickCount64() - p.heard > 4000) s += ": loading";
            else s += ": " + std::to_string(int(size(vec3(p.state.at) - ENTITY::GET_ENTITY_COORDS(me(), FALSE)))) + " m away" + (p.state.flags & net::DRIVING ? ", driving" : p.state.flags & net::LIMP ? ", lying about" : "");
            l.push_back(s);
        }
    }
    for (const std::string& s : l) drawText(s.c_str(), x, y, .019f, kDim, 0), y += .027f;
}

// ---- Each frame ----
void friendsTick(bool on, bool loading, bool clean, ULONGLONG t, float step) {
    friendsTab();
    pins::tidy(loading, t);
    listTick(t);
    justJoined(t);
    for (const std::string& s : g_net.notes) logf("friends: %s", s.c_str());  // what became of the connection, for later: also once it is over
    g_net.notes.clear();
    sixmTick(on, t);
    if (!on && coop::holds()) return coop::hostTick(loading, clean, t, step);  // the one case where the connection outlives sandbox
    if (!on && (g_net.role() != net::OFF || g_hostBy)) return leaveFriends(false);
    if (on) hostSoon(t);
    relayNews(t);
    testTick(t);
    clearStrays(t, on, loading);
    if (g_net.role() == net::OFF) return;
    seeMyself(t, loading);
    if (g_net.role() == net::HOSTING && !loading) {
        net::World& w = g_net.world;
        w.hour = uint8_t(within(float(CLOCK::GET_CLOCK_HOURS()), 0, 23));
        w.minute = uint8_t(within(float(CLOCK::GET_CLOCK_MINUTES()), 0, 59));
        w.stopped = uint8_t((g_clockStopped ? 1 : 0) | (g_noThink ? 2 : 0));
        w.weather = uint32_t(MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME());
    }
    const bool was = together();
    const int before = g_net.role();
    g_net.tick(t);
    if (g_net.role() == net::OFF && !g_net.said.empty()) {  // it ended by itself: the tab goes on saying why
        g_went = before == net::JOINING ? JOIN_FAILED : GAME_ENDED;
        g_why = g_net.said.back();
    }
    if (g_double) {
        g_steps.push_back(g_net.mine);
        g_steps.back().ms = uint32_t(t);
        while (g_steps.size() > 1 && uint32_t(t) - g_steps[1].ms >= 1500) g_steps.erase(g_steps.begin());
        g_double->mine = g_steps[0];
        g_double->mine.at[0] += kBeside;
        g_double->card = g_net.card;
        g_double->card.name = "Your Double";
        g_double->tick(t);
        g_double->said.clear();
    }
    for (const std::string& s : g_net.said) if (!(g_sixm.ours() && g_net.refused == 1)) g_test ? void() : notify(s.c_str()), logf("friends: told: %s", s.c_str());  // the log says later what happened, without addresses or codes. A SixM room that is full: sixmjoin.h says so, once
    g_net.said.clear();
    static net::Traffic had;
    static ULONGLONG sumAt = 0;
    if (!together()) sumAt = 0;
    else if (!sumAt || g_net.traffic.out < had.out) sumAt = t, had = g_net.traffic;
    else if (t - sumAt >= 60000) {  // once a minute: how much the line carries
        const net::Traffic& n = g_net.traffic;
        logf("friends: %d playing; the last minute %.1f kB a second out, %.1f in, the biggest packet %zu bytes", g_net.players(), double(n.out - had.out) / double(t - sumAt), double(n.in - had.in) / double(t - sumAt), n.biggest);
        sumAt = t, had = n;
    }
    if (g_net.role() == net::OFF) {
        if (was) leaveFriends(false);
        return;
    }
    if (!together()) return;
    coop::each(loading, t, clean);
    pins::tick(!loading && exists(me()), clean, t);
    if (loading || !exists(me())) { g_net.heard.clear(); return; }
    thingsTick(t);
    arrive(t, clean);
    if (g_net.role() == net::IN_GAME) hostsSky(t), tellSky(t);
    for (int i = 0; i < net::kSlots; ++i) {
        Puppet& q = g_puppets[i];
        if (q.e.valid() && (!exists(q.e) || !hasBody(i) || (carryBusy(i) && seatless(i)) || q.life != g_net.peers[i].life || q.pill != pillOf(i) || (!q.pill && q.body != g_net.peers[i].card.body))) {
            if (!q.busy || t > q.busy) forget(i);
            continue;
        }
        if (!clean && !photoBare()) nameTag(i);
        if (q.busy && t <= q.busy) { if (q.e.valid()) movePuppet(i, t, step); continue; }
        q.busy = 0;
        if (!q.e.valid()) {
            if (!shows(i) || !g_net.peers[i].cards || t < q.again) continue;
            q.busy = t + 40000;
            g_builds.push_back([i] { makePuppet(i); });
            continue;
        }
        movePuppet(i, t, step);
        stillWhole(i, t);
        if (q.cards != g_net.peers[i].cards && q.pill) q.cards = g_net.peers[i].cards;
        if (q.cards != g_net.peers[i].cards) {
            q.busy = t + 40000;
            g_builds.push_back([i] {
                if (g_puppets[i].e.valid() && exists(g_puppets[i].e)) wearTheirs(i, g_puppets[i].e);
                g_puppets[i].busy = 0;
            });
        }
    }
}
void friendsHere(std::vector<Entity>* out) {  // falling.h: who runs into things. What they drive is moved by their game, and here too
    for (int i = 0; i < net::kSlots; ++i) {
        const Puppet& q = g_puppets[i];
        if (!g_net.peers[i].in || q.ghost || q.unseen || !exists(q.e)) continue;
        const Entity car = PED::IS_PED_IN_ANY_VEHICLE(q.e, FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(q.e, FALSE)) : Entity{};
        out->push_back(car.valid() ? car : Entity(q.e));
    }
}
