// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Co-op in story (experimental): whoever hosts plays their REAL story, with their real saves, and the others come along. Included by menu.h
// after hands.h, inside its namespace. docs: DESIGN.md of this change.
//
// Host: turns it on in Options while hosting in sandbox (asked twice), then goes back to the story the usual way. The connection is kept (the one
//   case where it outlives sandbox). Once the save lock is open and a fresh copy of the saves is made and checked (coopsave.h), guests who said yes
//   show as ghosts: somebody of the lead's model with no collision, no weight, no weapon and no mind, in no seat, made by us and by nobody else, and
//   gone in cutscenes, loads, deaths and whenever it isn't plain that the game is just being played. Nothing else is made, moved, marked or set in
//   the host's game: no time, no weather, no tool, no thing of a guest's. All that guests send in is thrown away but their yes.
// Guest: stays in their own sandbox, save lock on as ever; this file never asks the lock for anything. Says yes in their own Options (asked twice,
//   with the warning). Only then the host's game sends them where the host is, what the host wears and drives; who didn't say yes gets none of it
//   and sees the host as "loading". A guest who said yes is put near the host when the host was moved or got far ahead, never during a cutscene,
//   and sits in a copy of the host's vehicle that their own game makes, if their own menu has that model and doesn't hide it.
// Both ways round: any player can be the host. What a guest wears shows at the host's only with the host's No Spoilers off.
namespace coop {
constexpr uint8_t kTopic = 40;  // in net::Heard, beside things.h's
enum Kind : uint8_t { BEACON = 1, OFFER, ANSWER, LOOK };
enum Phase : uint8_t { IDLE, WAIT, PLAY, CUTSCENE, LOADING, DOWN };
constexpr ULONGLONG kCalm = 2500, kAskFor = 10000;
constexpr int kMark = 253;  // a ghost's alpha: how one is known again (below)
constexpr float kLeash = 120.f, kLeashDriving = 70.f, kGhostNear = 110.f, kGhostFar = 140.f;

// ---- Both ----
ULONGLONG g_askUntil = 0;
int g_beacons = 0, g_brought = 0, g_ghostsMade = 0;  // counted, for the log and the test
// ---- The host ----
bool g_armed = false, g_story = false, g_saved = false, g_dirty = false;  // g_story: in the story, or on the way there: ghosts may be about
uint32_t g_session = 0;
bool g_yes[net::kSlots] = {};
ULONGLONG g_yesAt[net::kSlots] = {}, g_calmSince = 0, g_unsure = 0, g_lastTick = 0;
uint8_t g_phase = IDLE, g_jump = 0;
net::State g_real;             // where the host really is: only for who said yes
net::Card g_look, g_frozen;    // what the host wears now; and what everybody got before the story began
Vector3 g_was;
Ped g_wasMe;
std::vector<std::function<void()>> g_jobs;  // for the worker fiber, in the story
uint64_t g_ghostKey[net::kSlots] = {};      // a ghost's model
bool g_noMark = false;                      // the game doesn't keep the mark: no ghosts, guests come along unseen
int g_lost = 0;
// ---- A guest ----
bool g_offer = false, g_along = false, g_bringing = false, g_told = false;
uint32_t g_offerNo = 0, g_lookNo = 0;
ULONGLONG g_offerAt = 0, g_beaconAt = 0, g_steady = 0, g_bringNext = 0, g_farSince = 0, g_playAt = 0;
uint8_t g_hostPhase = IDLE, g_hostJump = 0, g_jumpSeen = 0;
int g_seat = -2;
net::State g_host;
net::Card g_hostLook;
bool g_hasLook = false;
struct HostCar { bool has = false; uint64_t key = 0; int seats = 0; Place p; } g_car;
struct Ride { Entity e; uint64_t key = 0; bool busy = false, left = false, sat = false; ULONGLONG again = 0, wild = 0, enter = 0; } g_ride;

bool holds() { return g_armed && g_net.role() == net::HOSTING && !g_double; }
bool isOn() { return g_net.role() == net::HOSTING ? g_armed : g_net.role() == net::IN_GAME && g_along; }
bool jobs() { return !g_jobs.empty(); }
bool calm(ULONGLONG t) { return g_phase == PLAY && g_calmSince && t - g_calmSince >= kCalm; }
bool fresh(ULONGLONG t) { return g_along && g_offer && g_beaconAt && t - g_beaconAt < 3000; }
bool isRide(const Entity& e) { return g_ride.e.valid() && e == g_ride.e; }
bool isGhost(const Entity& e) {  // for seen.h
    if (g_story) for (const Puppet& q : g_puppets) if (q.e.valid() && q.e == e) return true;
    return false;
}
Entity rideOf(int i) {  // for peers.h: whoever sits in the host's vehicle sits in your copy of it
    const net::State& s = g_net.peers[i].state;
    if (!g_ride.e.valid() || !(s.flags & net::DRIVING) || s.who != kNobody || s.seat < -1 || !exists(g_ride.e)) return {};
    if (i && size(vec3(s.at) - ENTITY::GET_ENTITY_COORDS(g_ride.e, FALSE)) > 30.f) return {};
    return g_ride.e;
}
void dropRide() {
    if (g_ride.e.valid() && exists(g_ride.e)) {
        if (PED::IS_PED_IN_VEHICLE(me(), g_ride.e, TRUE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me(), FALSE, FALSE);
        removeIt(g_ride.e, CAR);
    }
    const bool busy = g_ride.busy;
    g_ride = Ride{};
    g_ride.busy = busy;
}
// The game gives a number that was somebody's to somebody else after a load. In sandbox that doesn't matter; here the number of a ghost might
// then be a person of the story. So a ghost carries a mark (an alpha no person of the game has), and whatever doesn't carry it, with the right model
// and not being a player, is never touched again: not moved, not removed, only forgotten.
bool ours(const Entity& e, uint64_t key) { return exists(e) && !PED::IS_PED_A_PLAYER(e) && !(e == me()) && keyOf(e) == key && ENTITY::GET_ENTITY_ALPHA(e) == kMark; }
bool sure(int i) { return g_puppets[i].e.valid() && ours(g_puppets[i].e, g_ghostKey[i]); }
void drop(int i) {  // a ghost goes; the place stays busy if it is being made
    Puppet& q = g_puppets[i];
    if (q.e.valid()) {
        if (sure(i)) removeIt(q.e, PERSON);
        else if (exists(q.e)) ++g_lost, logf("coop: a ghost's number is somebody else's now: left alone");
    }
    const ULONGLONG busy = q.busy;
    q = Puppet{};
    q.busy = busy;
}
void tellOffer(bool on) {
    net::Out o;
    o.put(uint8_t(OFFER)).put(g_session).put(uint8_t(on));
    g_net.say(kTopic, o.b);
}
void over() {  // the connection ended, or this did: nothing of it is left
    if (g_story) for (int i = 0; i < net::kSlots; ++i) drop(i);
    dropRide();
    g_armed = g_story = g_saved = g_dirty = g_offer = g_along = g_hasLook = g_told = false;
    g_offerNo = 0;
    g_beaconAt = g_steady = g_farSince = g_calmSince = g_playAt = 0;
    g_phase = g_hostPhase = IDLE;
    g_car = HostCar{};
    g_seat = -2;
    g_jobs.clear();
    for (bool& y : g_yes) y = false;
    coopsave::forget();
}
void end(const char* why) {  // the host's word, or something went wrong: the ghosts go first
    if (g_story) for (int i = 0; i < net::kSlots; ++i) drop(i);
    for (int i = 0; i < 3 && g_armed; ++i) tellOffer(false);
    const bool inStory = now().state != SANDBOX_ON;
    logf("coop: ended (%d ghosts were made, all gone)", g_ghostsMade);
    if (inStory) leaveFriends(false);  // without sandbox there is no playing together
    else over();
    notify(why);
}
void endByHand() {
    if (!g_armed) return notify("Co-op in story isn't on");
    end(now().state == SANDBOX_ON ? "Co-op in story is off" : "Co-op in story has ended. Your friends are gone from your game, and your story goes on as it was");
}
// ---- The Options entry: one for both sides ----
void click() {
    const ULONGLONG t = GetTickCount64();
    const net::Role r = g_net.role();
    if (counts::g_phase != counts::OFF) return notify("Turn Autosave off first: the two don't go together");
    if ((kMaps_ || kPlaces_) && !isOn() && countsAtSea()) return notify(kPlaces_ ? "Go back to land first: Options > Places > Go Back" : "Leave the map first: Maps > Leave Map");
    if (g_double || (r != net::HOSTING && r != net::IN_GAME))
        return notify("Co-op in story: first host a game in the Friends tab and let your friends join. Then turn this on");
    if (r == net::HOSTING) {
        if (g_armed) return endByHand();
        if (t > g_askUntil) {
            g_askUntil = t + kAskFor;
            return notify("Experimental: your friends come along in your REAL story, and the game saves for real. They may see parts of the story they haven't reached. Click once more for yes");
        }
        g_askUntil = 0;
        if (!net::randomBytes(&g_session, sizeof g_session)) g_session = uint32_t(t);
        g_session |= 1;
        g_armed = true;
        for (bool& y : g_yes) y = false;
        tellOffer(true);
        logf("coop: turned on by the host");
        return notify("Co-op in story is on. Each friend has to say yes in their own Options. Then go back to your story (Back To Story Mode): they stay with you");
    }
    if (!g_offer) return notify("The host hasn't turned on co-op in story");
    if (g_along) {
        g_along = false;
        dropRide();
        return notify("You stay in your own sandbox. Nothing of the host's story is sent to you");
    }
    if (t > g_askUntil) {
        g_askUntil = t + kAskFor;
        return notify("Come along in the host's story? You may see parts of the story you haven't reached yet. Your own story and saves stay as they are. Click once more for yes");
    }
    g_askUntil = 0;
    g_along = true;
    g_jumpSeen = g_hostJump;
    logf("coop: said yes to coming along");
    notify("Yes: you come along while the host is in their story. You stay in your sandbox, and nothing you do counts for anybody");
}

// ---- Hearing: this mode's words are taken out before things.h sees them ----
void hear(ULONGLONG t) {
    std::vector<net::Heard>& all = g_net.heard;
    for (size_t k = 0; k < all.size();) {
        if (all[k].topic != kTopic) { ++k; continue; }
        const net::Heard h = std::move(all[k]);
        all.erase(all.begin() + long(k));
        if (h.from < 0 || h.from >= net::kSlots || !g_net.peers[h.from].in) continue;
        net::In in{h.b.data(), h.b.size()};
        const uint8_t kind = in.get<uint8_t>();
        const uint32_t session = in.get<uint32_t>();
        if (!in.ok) continue;
        if (g_net.role() == net::HOSTING) {  // a guest's yes or no, and nothing else
            if (kind != ANSWER || !h.from || !g_armed || session != g_session) continue;
            const bool yes = in.get<uint8_t>() == 1 && in.ok;
            if (yes != g_yes[h.from]) logf("coop: player %d %s", h.from + 1, yes ? "comes along" : "doesn't come along");
            g_yes[h.from] = yes;
            g_yesAt[h.from] = t;
            continue;
        }
        if (h.from != 0 || g_net.role() != net::IN_GAME) continue;  // only the host has a say
        if (kind == OFFER) {
            const bool on = in.get<uint8_t>() == 1 && in.ok;
            if (!on || session != g_offerNo) g_along = g_hasLook = g_told = false, g_beaconAt = 0;  // each time it is turned on, yes has to be said anew
            g_offer = on;
            g_offerNo = on ? session : 0;
            g_offerAt = t;
            if (on && !g_told) g_told = true, notify("The host turned on co-op in story. To come along, say yes in Options > Co-op In Story (Experimental)");
        } else if (kind == LOOK && g_along && session == g_offerNo) {
            net::Card c;
            if (!net::getCard(in, &c)) continue;
            if (!g_hasLook || !(c == g_hostLook)) ++g_lookNo;
            g_hostLook = c;
            g_hasLook = true;
        } else if (kind == BEACON && g_along && session == g_offerNo) {
            const uint8_t phase = in.get<uint8_t>(), jump = in.get<uint8_t>();
            const int8_t seat = in.get<int8_t>();
            net::State s;
            HostCar c;
            if (!net::getState(in, &s) || phase > DOWN) continue;
            c.has = in.get<uint8_t>() == 1;
            if (c.has) {
                c.key = in.get<uint64_t>();
                c.seats = in.get<uint8_t>();
                if (!getPlace(in, &c.p) || c.seats > 15) continue;
            }
            if (!in.ok) continue;
            if (g_beaconAt && int32_t(s.ms - g_host.ms) <= 0) continue;  // an older one that came late
            g_hostPhase = phase;
            g_hostJump = jump;
            g_seat = seat >= 0 && seat < c.seats ? seat : -2;
            g_host = s;
            if (phase == PLAY) g_car = c, g_playAt = t;
            else g_car.p.v = g_car.p.w = vec0();  // a short cutscene: the vehicle waits where it was
            g_beaconAt = t;
            ++g_beacons;
        }
    }
}

// ---- The host: what is going on in the game. Anything but plain play hides everybody ----
uint8_t scene(bool loading) {
    const Ped p = me();
    if (loading || !exists(p) || CAM::IS_SCREEN_FADED_OUT() || CAM::IS_SCREEN_FADING_OUT() || CAM::IS_SCREEN_FADING_IN() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return LOADING;
    if (ENTITY::IS_ENTITY_DEAD(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return DOWN;
    if (!gameCam()) return CUTSCENE;  // also a scripted or cinematic camera: rather hidden once too often
    return PLAY;
}
Entity hostCar() {  // what the host sits in, in any seat. Only ever looked at
    const Ped p = me();
    if (!exists(p) || !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return {};
    const Entity car = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    return exists(car) ? car : Entity{};
}
Vector3 seatSpot(const Entity& car, int seat) {  // about where that seat is, from the model's size: 0 beside the driver, 1 behind the driver, 2 behind 0...
    const Sizes z = sizesOf(keyOf(car));
    const float w = z.hi.x - z.lo.x, l = z.hi.y - z.lo.y;
    const bool narrow = w < 1.1f;  // a bike: one behind the other
    const int row = narrow ? seat + 1 : (seat + 1) / 2;
    const float x = narrow ? 0 : (seat % 2 == 0 ? .23f : -.23f) * w, y = std::max(z.lo.y + .3f, (z.lo.y + z.hi.y) / 2 + l * (.04f - .2f * row));
    return vec(x, y, z.lo.z + (z.hi.z - z.lo.z) * .38f);
}
void ghostly(const Entity& e) {  // touches nothing, weighs nothing, can't be hurt, minds nothing
    ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
    PED::SET_PED_GRAVITY(e, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(e, FALSE);
}
bool wanted(int i, ULONGLONG t) {  // a guest who said yes and is somebody to show, near enough
    const net::Peer& p = g_net.peers[i];
    if (i < 1 || g_noMark || !g_yes[i] || !p.in || !p.hasState || (p.state.flags & (net::AWAY | net::ANIMAL)) || t - p.heard > 5000) return false;
    const float d = size(vec3(p.state.at) - ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    return d < (g_puppets[i].e.valid() ? kGhostFar : kGhostNear);
}
bool theirLook() { return g_theirClothes && !g_noSpoilers; }  // a guest further on may wear what the host hasn't met: only with No Spoilers off
void makeGhost(int i) {  // worker fiber
    Puppet& q = g_puppets[i];
    if (q.e.valid() || !calm(GetTickCount64()) || !wanted(i, GetTickCount64())) { q.busy = 0; return; }
    const int body = g_net.peers[i].card.body;
    const uint32_t cards = g_net.peers[i].cards;
    const uint8_t life = g_net.peers[i].life;
    const auto model = fromOutfits<uint64_t (*)(int)>("RykersLeadModel");
    const uint64_t key = model ? model(body) : 0;
    const char* why = key ? "the model didn't load" : RYKERS_OUTFITS " isn't there or is an older one";
    Entity e;
    const bool ok = key && loadModel(key) && make(false, key, vec3(g_net.peers[i].state.at), g_net.peers[i].state.heading, &e, &why) && exists(e);
    if (key) vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) {
        logf("coop: player %d couldn't be shown: %s", i + 1, why);
        q.again = GetTickCount64() + 10000;
        q.busy = 0;
        return;
    }
    ++g_ghostsMade;
    ENTITY::SET_ENTITY_VISIBLE(e, FALSE);
    ghostly(e);
    ENTITY::SET_ENTITY_ALPHA(e, kMark, FALSE);
    if (!ours(e, key)) {  // made this moment, so it is ours: away with it, and no more ghosts
        removeIt(e, PERSON);
        g_noMark = true;
        q.busy = 0;
        return logf("coop: the game doesn't keep a ghost's mark, so nobody is shown. Guests still come along");
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);  // our own: so the game doesn't take it away or send it wandering
    PED::SET_PED_KEEP_TASK(e, TRUE);
    if (theirLook()) wearTheirs(i, e);
    WAIT(300);
    if (!ours(e, key) || !holds() || !calm(GetTickCount64()) || !wanted(i, GetTickCount64()) || g_net.peers[i].life != life) {  // a cutscene began meanwhile, or they left, or somebody else has that place
        if (ours(e, key)) removeIt(e, PERSON);
        q.busy = 0;
        return;
    }
    q = Puppet{};
    g_ghostKey[i] = key;
    q.e = e;
    q.cards = cards;  // as it was when the clothes were put on
    q.life = life;
    q.body = body;
    q.ghost = true;
    ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    logf("coop: player %d is with you", i + 1);
}
void moveGhost(int i, const Entity& car, ULONGLONG t, float step) {
    Puppet& q = g_puppets[i];
    const net::Peer& p = g_net.peers[i];
    net::State s = p.state;
    if (t >= q.armed) q.armed = t + 1000, ghostly(q.e);  // should the game have changed its mind
    const bool rides = car.valid() && !going(car) && (s.flags & net::DRIVING) && s.who == kNobody && s.seat >= 0 && size(vec3(s.at) - ENTITY::GET_ENTITY_COORDS(car, FALSE)) < 40.f;
    if (q.on.valid() && (!rides || !(q.on == car))) {  // out again
        stopClip(q.e);  // seats.h
        ENTITY::DETACH_ENTITY(q.e, TRUE, TRUE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(q.e, FALSE, FALSE);
        ghostly(q.e);
        q.on = Entity{};
        q.gait = -1;
    }
    if (rides) {  // shown at the seat's place, stuck to the vehicle. Never IN the seat: that stays free for whoever the game puts there
        const Vector3 at = seatSpot(car, s.seat);
        const bool fresh = !(q.on == car);
        if (fresh) TASK::CLEAR_PED_TASKS(q.e, TRUE, FALSE), q.poses = 0, q.task = 0;
        if (fresh || size(at - q.sitAt) > .02f || (t >= q.task && !ENTITY::IS_ENTITY_ATTACHED(q.e))) {
            const int way = g_sitWay < 0 ? g_weldWay : g_sitWay;
            ENTITY::ATTACH_ENTITY_TO_ENTITY(q.e, car, way == 2 ? -1 : 0, at, vec(0, 0, 0), FALSE, FALSE, FALSE, TRUE, 2);
            q.on = car;
            q.sitAt = at;
        }
        if (sitClip(q.e, 0, t) >= 0) return;  // sitclips.h: the chair's clip; the scenario only when none plays
        if (t < q.task) return;
        q.task = t + 2000;
        if (q.poses < 4 && !posedNow(q.e, kOnChair)) ++q.poses, posePerson(q.e, kOnChair, outOf(car, at), ENTITY::GET_ENTITY_HEADING(car));  // seats.h
        return;
    }
    s.flags = uint16_t((s.flags & ~(net::LIMP | net::DEAD | net::SWIMMING | net::DRIVING | net::SITTING)) | net::IN_AIR);  // no ground under a ghost: it is held up; and it never falls about
    movePed(q.e, q, s, p.heard, t, step);
}
void ghosts(bool may, bool clean, ULONGLONG t, float step) {
    const Entity car = may ? hostCar() : Entity{};
    for (int i = 0; i < net::kSlots; ++i) {
        Puppet& q = g_puppets[i];
        const bool want = may && wanted(i, t);
        if (q.e.valid() && (!want || !sure(i) || q.life != g_net.peers[i].life || q.body != g_net.peers[i].card.body)) { drop(i); continue; }  // at once, whatever is being done to it
        if (!want) continue;
        if (!clean) nameTag(i);
        if (q.busy && t <= q.busy) { if (q.e.valid()) moveGhost(i, car, t, step); continue; }
        q.busy = 0;
        if (!q.e.valid()) {
            if (!g_net.peers[i].cards || t < q.again || g_jobs.size() >= 8) continue;
            q.busy = t + 40000;
            g_jobs.push_back([i] { makeGhost(i); });
            continue;
        }
        moveGhost(i, car, t, step);
        if (q.cards != g_net.peers[i].cards && !theirLook()) q.cards = g_net.peers[i].cards;
        if (q.cards != g_net.peers[i].cards) {
            q.busy = t + 40000;
            g_jobs.push_back([i] {
                if (sure(i)) wearTheirs(i, g_puppets[i].e);
                g_puppets[i].busy = 0;
            });
        }
    }
}
void work() {  // on the worker fiber, from menu.h's: only in the story and only while this is on
    while (!g_jobs.empty()) {
        const std::function<void()> f = g_jobs.front();
        g_jobs.erase(g_jobs.begin());
        g_jobUntil = GetTickCount64() + 30000;
        if (now().state == SANDBOX_STORY && holds()) f();
        WAIT(0);
    }
}
void toStory() {  // from leaving(): sandbox ends for the host, the connection stays
    for (Own& o : g_own) o.in = false;
    for (int i = 0; i < 2; ++i) tellRoll();  // the host's sandbox things are gone for everybody
    g_lookup.stop();
    g_hostBy = 0;
    thingsOver();
    carryOver();
    hurtOver();
    backToOwnSky();
    for (int i = 0; i < net::kSlots; ++i) forget(i);
    g_story = true;
    g_saved = g_dirty = false;
    g_phase = WAIT;
    g_calmSince = 0;
    g_look = g_frozen = g_net.card;
    g_wasMe = Ped{};
    g_jobs.clear();
    coopsave::forget();
    logf("coop: the host goes to the story, %d playing", g_net.players());
}
void tellGuests(ULONGLONG t) {
    static ULONGLONG nextBeacon = 0, nextOffer = 0, nextLook = 0, nextRoll = 0;
    static uint32_t roll = 0;
    if (t >= nextOffer) nextOffer = t + 1000, tellOffer(true);
    if (t >= nextRoll) {  // "I have no things": in case the last word from sandbox got lost
        nextRoll = t + 2000;
        net::Out o;
        const uint8_t none[32] = {};
        o.put(uint32_t(0)).put(++roll).bytes(none, 32);
        g_net.say(S_ROLL, o.b);
    }
    if (g_phase == IDLE || t < nextBeacon) return;
    nextBeacon = t + 50;
    const bool look = t >= nextLook;
    if (look) nextLook = t + 2000;
    const Entity car = g_phase == PLAY ? hostCar() : Entity{};
    std::vector<int> seats;  // those the host isn't in
    const int all = car.valid() ? std::min(15, std::max(0, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car))) : 0;
    for (int k = 0; k < all; ++k) if (!(VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, k) == me())) seats.push_back(k);
    int nth = 0;
    for (int i = 1; i < net::kSlots; ++i) {
        if (!g_yes[i] || !g_net.peers[i].in) continue;  // who didn't say yes gets none of this
        net::Out o;
        o.put(uint8_t(BEACON)).put(g_session).put(g_phase).put(g_jump).put(int8_t(seats.empty() ? -2 : seats[size_t(nth++) % seats.size()]));
        net::State s = g_real;
        if (g_phase != PLAY) s = net::State{}, s.flags = net::AWAY, s.ms = g_real.ms;  // where a cutscene plays is nobody's business
        net::putState(o, s);
        o.put(uint8_t(car.valid()));
        if (car.valid()) {
            o.put(keyOf(car)).put(uint8_t(all));
            putPlace(o, placeOf(car, CAR));
        }
        g_net.sayTo(i, kTopic, o.b);
        if (!look) continue;
        net::Out l;
        l.put(uint8_t(LOOK)).put(g_session);
        net::putCard(l, g_look);
        g_net.sayTo(i, kTopic, l.b);
    }
}
void hostTick(bool loading, bool clean, ULONGLONG t, float step) {  // each frame, in place of friendsTick's sandbox part
    const SandboxInfo i = now();
    g_net.card = g_look;
    seeMyself(t, loading);
    g_look = g_net.card;
    g_net.card = g_frozen;  // everybody: the look from before the story, and "loading". The rest goes to who said yes
    g_real = g_net.mine;
    g_real.ms = uint32_t(t);
    g_real.flags = uint16_t((g_real.flags & (net::LIMP | net::DRIVING | net::SWIMMING | net::IN_AIR | net::DEAD | net::AWAY)) | kFollows);  // kFollows: guests keep a city of their own
    g_net.mine = net::State{};
    g_net.mine.flags = net::AWAY;
    if (!loading) {
        net::World& w = g_net.world;
        w.hour = uint8_t(within(float(CLOCK::GET_CLOCK_HOURS()), 0, 23));
        w.minute = uint8_t(within(float(CLOCK::GET_CLOCK_MINUTES()), 0, 59));
        w.stopped = 0;
        w.weather = uint32_t(MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME());
    }
    g_net.tick(t);
    for (const std::string& s : g_net.said) notify(s.c_str());
    g_net.said.clear();
    if (g_net.role() != net::HOSTING) return end("Co-op in story has ended: the connection is gone");
    hear(t);
    g_net.heard.clear();  // whatever else guests send has no say in the story
    for (int k = 1; k < net::kSlots; ++k) if (g_yes[k] && (!g_net.peers[k].in || t - g_yesAt[k] > 5000)) g_yes[k] = false;
    // What is going on
    const Ped p = me();
    if (g_lastTick && t - g_lastTick > 2000) g_unsure = t;  // the game stood still: a load
    g_lastTick = t;
    if (exists(p)) {
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        const bool other = g_wasMe.valid() && !(g_wasMe == p);  // another lead
        if (other || (g_wasMe.valid() && finite(at) && size(at - g_was) > 40.f + size(vec3(g_real.speed)) * .5f)) ++g_jump, g_unsure = t;  // moved by the game: a mission's start, a retry, the hospital
        g_was = at;
        g_wasMe = p;
    }
    uint8_t ph = WAIT;
    if (i.state != SANDBOX_STORY || i.busy) {  // on the way: the save lock isn't open yet
        g_saved = false;
        if (coopsave::g_is == coopsave::WORKING) g_dirty = true;
        else coopsave::forget();
    } else if (!g_saved) {  // first of all, a copy of the real saves
        const int c = coopsave::g_is;
        if (c == coopsave::IDLE) {
            if (!loading && (i.sinceSave < 0 || i.sinceSave >= 3)) g_dirty = false, coopsave::start();
        } else if (c == coopsave::DONE && g_dirty) coopsave::forget();  // the lock was on for a part of it: once more
        else if (c == coopsave::DONE) {
            g_saved = true;
            logf("coop: %d save files copied and checked", int(coopsave::g_files));
            notify("Co-op in story: a checked copy of your saves is in Documents > GTA6 save backups. Your friends come along now. To end it: F4 > Addons > Sandbox");
        } else if (c == coopsave::FAILED) return end("Co-op in story stays off: your saves couldn't be copied first");
    } else ph = scene(loading);
    if (ph == PLAY && t - g_unsure < kCalm) ph = LOADING;
    if (ph != PLAY) g_calmSince = 0;
    else if (!g_calmSince) g_calmSince = t;
    if (ph != g_phase) logf("coop: now %s", ph == PLAY ? "playing" : ph == WAIT ? "getting ready" : ph == CUTSCENE ? "a cutscene" : ph == DOWN ? "down" : "loading");
    g_phase = ph;
    ghosts(calm(t), clean, t, step);
    pins::tick(calm(t), clean, t, g_yes);
    tellGuests(t);
    if (clean || !g_sign || i.state != SANDBOX_STORY || ph == CUTSCENE || ph == LOADING) return;  // on the way there, sandbox.cpp's own sign stands in that place
    int n = 0;
    for (int k = 1; k < net::kSlots; ++k) n += g_yes[k];
    const std::string sign = !g_saved ? "CO-OP IN STORY  getting ready..." : "CO-OP IN STORY  " + std::to_string(n) + (n == 1 ? " friend along" : " friends along");
    drawText(sign.c_str(), .5f, .012f, .02f, kSign, 1);
}

// ---- A guest ----
void makeRide() {  // worker fiber, in the guest's sandbox: their own copy of what the host drives
    Ride& r = g_ride;
    const uint64_t key = g_car.key;
    const char* why = "the model didn't load";
    Entity e;
    const bool ok = g_car.has && !r.e.valid() && offered(CAR, key) && loadModel(key) && make(true, key, g_car.p.at, std::atan2(-g_car.p.ax.f.x, g_car.p.ax.f.y), &e, &why) && exists(e);
    vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) {
        if (e.valid()) removeIt(e, CAR);
        r.again = GetTickCount64() + 8000;
        return logf("coop: the host's vehicle couldn't be made here: %s", why);
    }
    if (!g_car.has || g_car.key != key || !fresh(GetTickCount64())) { removeIt(e, CAR); return; }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    put(e, g_car.p.at, g_car.p.ax);
    wake(e);
    r.e = e;
    r.key = key;
    r.wild = 0;
    r.left = r.sat = false;
}
void ride(ULONGLONG t) {
    const bool has = g_car.has && (g_hostPhase == PLAY || t - g_playAt < 8000) && offered(CAR, g_car.key);
    if (g_ride.e.valid() && (!has || g_ride.key != g_car.key || !exists(g_ride.e))) dropRide();
    if (!has) { g_ride.left = false; return; }
    if (!g_ride.e.valid()) {
        if (!g_ride.busy && t >= g_ride.again && g_builds.size() < 8) {
            g_ride.busy = true;
            const std::shared_ptr<void> done(nullptr, [](void*) { g_ride.busy = false; });  // when it is made, and when it is dropped undone (sandbox ended)
            g_builds.push_back([done] { makeRide(); });
        }
        return;
    }
    Vector3 v, w;
    if (follow(g_ride.e, g_car.p, g_beaconAt, t, &g_ride.wild, &v, &w)) {
        ENTITY::SET_ENTITY_VELOCITY(g_ride.e, v);
        const Axes is = axesOf(g_ride.e);
        if (g_spinWay < 2) spin(g_ride.e, is, w);
        else if (size(turnTo(is, g_car.p.ax)) > .02f) ENTITY::SET_ENTITY_ROTATION(g_ride.e, angles(turned(is, turnTo(is, g_car.p.ax) * .3f)), 2, TRUE);
    }
    const Ped p = me();
    if (PED::IS_PED_IN_VEHICLE(p, g_ride.e, FALSE, FALSE, FALSE)) {
        g_ride.sat = true;
        if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(g_ride.e, -1) == p) {  // the wheel is the host's
            if (g_seat >= 0 && VEHICLE::IS_VEHICLE_SEAT_FREE(g_ride.e, g_seat)) PED::SET_PED_INTO_VEHICLE(p, g_ride.e, g_seat);
            else TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        }
        return;
    }
    if (g_ride.sat) g_ride.sat = false, g_ride.left = true;  // got out by themself: not put back in until the host's next ride
    if (g_ride.left || g_seat < 0 || !g_steady || t - g_steady < kCalm || t < g_ride.enter || notYourself() || g_bringing || PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return;
    if (size(ENTITY::GET_ENTITY_COORDS(p, FALSE) - g_car.p.at) > 150.f || !VEHICLE::IS_VEHICLE_SEAT_FREE(g_ride.e, g_seat)) return;
    g_ride.enter = t + 1500;
    standUp();
    PED::SET_PED_INTO_VEHICLE(p, g_ride.e, g_seat);
}
void bringNow() {  // worker fiber: next to the host, and held there until the ground is loaded
    struct Done { ~Done() { g_bringNext = GetTickCount64() + 4000; } } done;
    const Ped p = me();
    if (!fresh(GetTickCount64()) || g_hostPhase != PLAY || !exists(p) || notYourself()) return;
    standUp();
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    const float h = g_host.heading, back = g_car.has ? 3.5f : 1.6f;
    const Vector3 to = vec3(g_host.at) + vec(std::sin(h) * back, -std::cos(h) * back, .3f);  // behind them, on their level
    holdStill(p, true);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, to, FALSE, FALSE, TRUE, 0);
    bool there = false;
    for (int k = 0; k < 120 && !there && exists(p); ++k) {
        STREAMING::REQUEST_COLLISION_AT_COORD(to);
        WAIT(100);
        there = k > 4 && ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p);
    }
    holdStill(p, false);
    ++g_brought;
    logf("coop: brought to the host, the ground %s", there ? "was there" : "wasn't reported");
}
const char* bring(ULONGLONG t) {  // what there is to tell meanwhile, or null
    const Ped p = me();
    if (g_bringing || !g_steady || t - g_steady < kCalm || isDown()) return nullptr;
    if (g_ride.e.valid() && PED::IS_PED_IN_VEHICLE(p, g_ride.e, FALSE, FALSE, FALSE)) { g_jumpSeen = g_hostJump; g_farSince = 0; return nullptr; }
    const float d = size(vec3(g_host.at) - ENTITY::GET_ENTITY_COORDS(p, FALSE));
    bool go = false;
    if (g_hostJump != g_jumpSeen) {  // the host was put somewhere else
        go = d > 25.f;
        if (!go) g_jumpSeen = g_hostJump;
    }
    if (d > (g_car.has ? kLeashDriving : kLeash)) {  // or got far ahead
        if (!g_farSince) g_farSince = t;
        go = go || t - g_farSince > 1500;
    } else g_farSince = 0;
    if (!go || t < g_bringNext) return nullptr;
    if (notYourself()) return "Be yourself to come along: Creature Puppet, Back To Yourself";
    if ((g_host.flags & net::IN_AIR) && !g_car.has) return "The host is in the air: you follow when they land";
    if (g_builds.size() >= 8) return nullptr;
    g_bringing = true;
    g_jumpSeen = g_hostJump;
    g_farSince = 0;
    const std::shared_ptr<void> done(nullptr, [](void*) { g_bringing = false; });  // also when it is dropped undone
    g_builds.push_back([done] { bringNow(); });
    return nullptr;
}
void guest(bool clean, ULONGLONG t) {  // each frame, in the guest's sandbox
    static ULONGLONG nextAnswer = 0;
    if (g_offer && t - g_offerAt > 6000) g_offer = false;  // the host's word stopped coming
    if (g_offer && t >= nextAnswer) {
        nextAnswer = t + 1000;
        net::Out o;
        o.put(uint8_t(ANSWER)).put(g_offerNo).put(uint8_t(g_along));
        g_net.say(kTopic, o.b);
    }
    const char* line = nullptr;
    if (!fresh(t)) {
        dropRide();
        g_steady = 0;
        if (g_along && g_offer && g_beaconAt && (g_net.peers[0].state.flags & net::AWAY)) line = "Waiting for the host...";  // not while the host is plainly there, in sandbox
    } else {
        net::Peer& h = g_net.peers[0];
        if (g_hostPhase == PLAY && !(g_host.flags & net::AWAY)) {  // the host as they really are, in place of the "loading" everybody gets
            h.state = g_host;
            h.hasState = true;
            h.heard = g_beaconAt;
            if (!g_steady) g_steady = t;
        } else g_steady = 0;
        if (g_hasLook) h.card = g_hostLook, h.cards = 0x40000000u + g_lookNo;
        ride(t);
        line = g_hostPhase == WAIT ? "The host is getting their story ready" : g_hostPhase == CUTSCENE ? "The host is in a cutscene" : g_hostPhase == LOADING ? "The host's game is loading" :
               g_hostPhase == DOWN ? "The host is down" : g_hostPhase == PLAY ? bring(t) : nullptr;
        if (!line && g_bringing) line = "Going to the host...";
        if (!line && g_car.has && g_hostPhase == PLAY && !offered(CAR, g_car.key)) line = "The host is in a vehicle your game doesn't show";
    }
    if (line && !clean) drawText(line, .5f, .045f, .021f, kText, 1);
}
void each(bool loading, ULONGLONG t, bool clean) {  // each frame in sandbox, while playing together
    if (g_story) {  // the host is back in sandbox: the ghosts go, everybody is made anew as usual
        g_story = g_saved = false;
        g_phase = IDLE;
        for (int i = 0; i < net::kSlots; ++i) drop(i);
        g_jobs.clear();
        coopsave::forget();
    }
    hear(t);
    if (g_net.role() == net::HOSTING) {
        static ULONGLONG next = 0;
        if (g_double) g_armed = false;
        for (int k = 1; k < net::kSlots; ++k) if (g_yes[k] && (!g_armed || !g_net.peers[k].in || t - g_yesAt[k] > 5000)) g_yes[k] = false;
        if (g_armed && t >= next) next = t + 1000, tellOffer(true);
    } else if (g_net.role() == net::IN_GAME && !loading && exists(me())) guest(clean, t);
}
}  // namespace coop
