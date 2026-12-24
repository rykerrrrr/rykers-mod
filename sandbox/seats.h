// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Sitting on chairs, benches and sofas you put down, also on ones that are welded to something that drives or flies. Included by menu.h after
// tools.h, inside its namespace.
//
// E beside one sits down, E again gets up. You are stuck to the seat the way the tools weld things, in one of the game's own sitting poses. Where the
// hips end up in a pose isn't known beforehand: they are looked at a moment later and put on the cushion; the arrow keys do the rest, and that is kept.
// The pose: in the game the chair's own scenario never started on somebody stuck on (log: "doesn't start the pose 3168E410" every time),
// though it is in the game's list (Kerosene's: "Chair"). So the game's own sitting clip is played first (sitclips.h). Should none play, the scenario is
// tried other ways, one after the other (kSitWays), and the first that runs is kept for the
// rest of the game. Free ways sit you there held still, not stuck on, and stick you on once the pose runs; should sticking on end it, you sit free
// from then on (g_poseFree), stuck on again only when what you sit on moves.
// On a seat W and S are the number pad's 8 and 5, and A and D turn what you sit on.
struct SeatSpot { uint64_t key; float x, y, z, room; bool back; };
const SeatSpot kSeats[] = {
#include "seats.inc"
};
const SeatSpot* spotOf(uint64_t key) {
    static std::unordered_map<uint64_t, const SeatSpot*> known;
    if (known.empty())
        for (const SeatSpot& s : kSeats) known[s.key] = &s;
    const auto it = known.find(key);
    return it == known.end() ? nullptr : it->second;
}
const Axes kSitting = {vec(-1, 0, 0), vec(0, -1, 0), vec(0, 0, 1)};  // you, as seen from the seat: every one of them has its front at -y
constexpr uint32_t kOnChair = 0x3168E410, kOnStool = 0x27CE4DE8, kOnBench = 0xD764A948, kOnPlank = 0x1A1B46E1;  // the game's scenarios
constexpr uint32_t kOnGround = 0x889397D6;  // "Sit Ground", the emote Sit Down: the last way, when none of the seat's own runs
constexpr float kHips = .1f;    // over the cushion
#include "sitclips.h"
int seatKind(const SeatSpot* s) { return s->room > .2f ? (s->back ? 2 : 3) : s->back ? 0 : 1; }  // as kSitDicts: chair, stool, bench, plank
struct PoseWay { bool free, there, ground; const char* name; };
const PoseWay kSitWays[] = {{false, false, false, "in place, stuck on"}, {true, false, false, "in place, held still"}, {true, true, false, "at the cushion, held still"}, {true, false, true, "sitting on the ground, held still"}};
constexpr int kSitWayCount = int(sizeof kSitWays / sizeof kSitWays[0]);
int g_poseWay = -1;        // the way that ran; -1: none yet
bool g_poseFree = false;   // sticking on ended the pose: free while it stands still
struct Sitting {
    Entity on;
    Ped who;
    Vector3 cushion, off;  // off: from the cushion to where the game says you are, in your own directions
    uint32_t pose = 0, seatPose = 0;  // asked for now; the seat's own
    int starts = 0, turns = 0, looks = 0, way = 0, tries = 0, tried = 0, kind = 0;  // tried: the ways, one bit each; kind: seatKind
    bool loose = false, fastened = false, done = false, clipDone = false;  // loose: held still there, not stuck on; fastened: stuck on after the pose began; clipDone: no clip plays, the scenarios now
    ULONGLONG since = 0, look = 0, started = 0, posed = 0, fastenedAt = 0;
    Vector3 seatAt, seatF;  // where what you sit on was when you were let loose, and its front
    Vector3 hips[3];       // before sitting down
};
Sitting g_sit;
std::vector<std::pair<Entity, int>> g_freed;  // what somebody got up from or was let go of, and in which frame: removeIt waits a frame after that too, and for what that hangs on
void freedFrom(const Entity& e) {
    const int f = MISC::GET_FRAME_COUNT();
    g_freed.erase(std::remove_if(g_freed.begin(), g_freed.end(), [&](const std::pair<Entity, int>& x) { return f - x.second >= 2 || x.first == e; }), g_freed.end());
    if (e.valid() && g_freed.size() < 64) g_freed.push_back({e, f});
}
Vector3 g_sitFix;          // the player's own: forward (y) and up (z). Kept in Rykers\seat.txt
bool g_sitFixRead = false, g_sitFixNew = false;
int g_sitWay = -1;         // as g_weldWay
bool seated() { return g_sit.on.valid(); }

void readSitFix() {
    if (g_sitFixRead) return;
    g_sitFixRead = true;
    g_sitFix = vec(0, 0, 0);
    if (FILE* f = file(L"Rykers\\seat.txt", L"rb")) {
        float y = 0, z = 0;
        if (fscanf_s(f, "%f %f", &y, &z) == 2 && std::isfinite(y + z)) g_sitFix = vec(0, within(y, -1, 1), within(z, -1, 1));
        fclose(f);
    }
}
void keepSitFix() {
    if (!g_sitFixNew) return;
    g_sitFixNew = false;
    if (FILE* f = file(L"Rykers\\seat.txt", L"wb")) {
        fprintf(f, "%.3f %.3f\r\n", g_sitFix.y, g_sitFix.z);
        fclose(f);
    }
}
Vector3 hipsBy(const Ped& p, int way) {  // in your own directions. The pelvis as the game's own code asks for it (joaat of SKEL_Pelvis), then two guesses
    const Vector3 at = way == 0 ? PED::GET_PED_BONE_COORDS(p, int(0x8133DE19), vec(0, 0, 0)) : way == 1 ? ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(p, 0) : PED::GET_PED_BONE_COORDS(p, 0, vec(0, 0, 0));
    if (!finite(at)) return vec(9, 9, 9);
    return axesOf(p).in(at - ENTITY::GET_ENTITY_COORDS(p, FALSE));
}
Vector3 sitSpot() { return g_sit.cushion + kSitting.out(g_sit.off + g_sitFix); }  // where you are, in the seat's directions
float sitHeading(const Entity& on) { const Vector3 f = axesOf(on).out(kSitting.f); return std::atan2(-f.x, f.y); }
void stickMe() {
    if (going(g_sit.on)) return;
    if (g_sit.loose) {  // held still there
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_sit.who, outOf(g_sit.on, sitSpot()), TRUE, TRUE, FALSE, -1.f);
        return ENTITY::SET_ENTITY_HEADING(g_sit.who, sitHeading(g_sit.on));
    }
    if (g_sitWay < 0) g_sitWay = g_weldWay;
    const Vector3 r = angles(kSitting) * (g_sitWay == 1 ? kDegrees : 1.f);
    ENTITY::ATTACH_ENTITY_TO_ENTITY(g_sit.who, g_sit.on, g_sitWay == 2 ? -1 : 0, sitSpot(), r, FALSE, FALSE, FALSE, TRUE, 2);
}
void loosen(bool free) {  // free: not stuck on, held still where you sit. Or stuck on again
    Sitting& s = g_sit;
    if (s.loose == free) return;
    s.loose = free;
    if (free) ENTITY::DETACH_ENTITY(s.who, TRUE, TRUE), s.seatAt = outOf(s.on, vec(0, 0, 0)), s.seatF = axesOf(s.on).f;
    ENTITY::SET_ENTITY_COLLISION(s.who, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(s.who, free);
    stickMe();
}
void startPose(ULONGLONG t) {
    Sitting& s = g_sit;
    const PoseWay& w = kSitWays[s.way];
    s.pose = w.ground ? kOnGround : s.seatPose;
    loosen(w.free && !s.done);
    ++s.starts, ++s.tries;
    s.tried |= 1 << s.way;
    s.started = t;
    s.posed = 0;
    if (w.there && s.loose) TASK::TASK_START_SCENARIO_AT_POSITION(s.who, s.pose, outOf(s.on, sitSpot()), sitHeading(s.on), -1, TRUE, TRUE, 0, -1.f, FALSE);  // TRUE: a sitting one
    else TASK::TASK_START_SCENARIO_IN_PLACE_HASH(s.who, s.pose, -1, TRUE, 0, -1.f, FALSE);  // TRUE: with the way in, as the emotes, which run
}
void posePerson(const Ped& p, uint32_t seatPose, const Vector3& at, float heading) {  // a friend's body on a seat: the way that ran for you, stuck on all the same
    const uint32_t pose = g_poseWay >= 0 && kSitWays[g_poseWay].ground ? kOnGround : seatPose;
    if (g_poseWay >= 0 && kSitWays[g_poseWay].there) TASK::TASK_START_SCENARIO_AT_POSITION(p, pose, at, heading, -1, TRUE, TRUE, 0, -1.f, FALSE);
    else TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, pose, -1, TRUE, 0, -1.f, FALSE);
}
bool posedNow(const Ped& p, uint32_t seatPose) {  // the game names some scenarios otherwise than the list does (emotes.h): any one counts
    return PED::IS_PED_USING_SCENARIO_HASH(p, g_poseWay >= 0 && kSitWays[g_poseWay].ground ? kOnGround : seatPose) || PED::IS_PED_USING_ANY_SCENARIO(p, TRUE);
}
void standUp() {
    if (!seated()) return;
    const Sitting s = g_sit;
    g_sit = Sitting{};
    freedFrom(s.on);
    keepSitFix();
    if (!exists(s.who)) return;
    stopClip(s.who);  // sitclips.h: before letting go
    if (s.loose) ENTITY::FREEZE_ENTITY_POSITION(s.who, FALSE);
    const bool there = exists(s.on) && !going(s.on), limp = PED::IS_PED_RAGDOLL(s.who) || PED::IS_PED_DEAD_OR_DYING(s.who, TRUE);
    const Axes ax = there ? axesOf(s.on) : axesOf(s.who);
    const Vector3 at = there ? outOf(s.on, s.cushion) : ENTITY::GET_ENTITY_COORDS(s.who, FALSE), v = there ? speedOf(rootOf(s.on)) : vec(0, 0, 0);
    ENTITY::DETACH_ENTITY(s.who, TRUE, TRUE);
    ENTITY::SET_ENTITY_COLLISION(s.who, TRUE, TRUE, FALSE);
    if (limp) return;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(s.who, TRUE, FALSE);
    Vector3 front = there ? ax.f * -1.f : ax.f;
    front.z = 0;
    front = size(front) > .1f ? unit(front) : vec(0, 1, 0);
    if (finite(at)) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(s.who, at + front * (there ? .6f : 0) + vec(0, 0, .65f), TRUE, TRUE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(s.who, std::atan2(-front.x, front.y));
    if (finite(v) && size(v) > 1) ENTITY::SET_ENTITY_VELOCITY(s.who, atMost(v, 30.f));
}
bool seatRef(Entity* on) { *on = g_sit.on; return seated(); }
void wheelsAgree(const Entity& seat) {  // forward is where you look: wheels on the left and on the right have their axles the other way round
    const Vector3 right = axesOf(seat).r * -1.f;
    const std::vector<Entity> all = tiedTo(seat);
    for (Link& l : g_links) {
        if (!l.wheel || !l.b.valid() || !has(all, l.b) || !exists(l.b)) continue;
        const float d = dot(axesOf(l.b).out(l.lineB), right);
        if (std::fabs(d) > .3f) l.flip = d > 0 ? -1.f : 1.f;
    }
}
void sitOn(const Entity& e, ULONGLONG t) {
    const Ped p = me();
    const SeatSpot* s = spotOf(keyOf(e));
    if (!s || going(e)) return;
    if (PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE)) return notify("Get out of the vehicle first");
    if (rolling()) return notify(BALL_TEXT("A ball can't sit. Creature Puppet, Back To Yourself first"));
    if (isPill()) return notify("Animals can't sit down here. Turn back into yourself first");
    if (PED::IS_PED_RAGDOLL(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || PED::IS_PED_SWIMMING(p)) return notify("Not right now");
    readSitFix();
    takeGun(NO_GUN);
    land();  // out of noclip first: it would take you off the seat again, standing in the air
    Sitting n;
    n.on = e;
    n.who = p;
    n.since = n.look = t;
    n.cushion = vec(s->x + within(into(e, ENTITY::GET_ENTITY_COORDS(p, FALSE)).x - s->x, -s->room, s->room), s->y, s->z);
    n.off = vec(0, 0, .55f);
    n.pose = n.seatPose = s->room > .2f ? (s->back ? kOnBench : kOnPlank) : s->back ? kOnChair : kOnStool;
    n.way = std::max(0, g_poseWay);
    n.kind = seatKind(s);
    for (int i = 0; i < 3; ++i) n.hips[i] = hipsBy(p, i);
    g_sit = n;
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
    stickMe();
    wheelsAgree(e);
    logf("seats: sitting down on %016llX, hips %.2f %.2f %.2f, %.2f %.2f %.2f, %.2f %.2f %.2f", static_cast<unsigned long long>(s->key), n.hips[0].x, n.hips[0].y, n.hips[0].z,
         n.hips[1].x, n.hips[1].y, n.hips[1].z, n.hips[2].x, n.hips[2].y, n.hips[2].z);
}
void hipsDown() {  // onto the cushion, by the guess that moved most since you stood: the others don't follow the body
    int best = -1;
    float most = .12f;
    Vector3 now[3];
    for (int i = 0; i < 3; ++i) {
        now[i] = hipsBy(g_sit.who, i);
        const float moved = size(now[i] - g_sit.hips[i]);
        if (size(now[i]) < 1.5f && size(g_sit.hips[i]) < 1.5f && moved > most) most = moved, best = i;
    }
    logf("seats: hips now %.2f %.2f %.2f, %.2f %.2f %.2f, %.2f %.2f %.2f: by %d", now[0].x, now[0].y, now[0].z, now[1].x, now[1].y, now[1].z, now[2].x, now[2].y, now[2].z, best);
    if (best < 0) return;
    const Vector3 off = vec(0, -.05f, kHips) - now[best];
    if (size(off - g_sit.off) < .03f) return;
    g_sit.off = off;
    stickMe();
}
void nextWay(ULONGLONG t) {  // the pose didn't start this way
    Sitting& s = g_sit;
    logf("seats: the pose %08X didn't start, way %d (%s)", s.pose, s.way, kSitWays[s.way].name);
    if (g_poseWay >= 0 && s.way == g_poseWay && s.tries < 3) return startPose(t);  // it ran before: once more
    s.tries = 0;
    for (int i = 0; i < kSitWayCount; ++i) if (!(s.tried >> i & 1)) return s.way = i, startPose(t);
    s.done = true;  // none: stuck on without it
    loosen(false);
    logf("seats: no sitting pose starts here; you are stuck on without one");
}
void sittingTick(ULONGLONG t) {
    Sitting& s = g_sit;
    const Ped p = s.who;
    if (!exists(s.on) || going(s.on) || !exists(p) || !(me() == p) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return standUp();
    if (t < s.look) return;
    s.look = t + 200;
    if (!s.loose && !ENTITY::IS_ENTITY_ATTACHED(p)) stickMe();
    if (s.loose && (size(outOf(s.on, vec(0, 0, 0)) - s.seatAt) > .15f || dot(axesOf(s.on).f, s.seatF) < .99f)) {  // what you sit on moves or turns: stuck on, pose or not
        logf("seats: what you sit on moves: stuck on");
        s.done = true;
        loosen(false);
    }
    const int clip = s.clipDone ? -1 : sitClip(p, s.kind, t);  // sitclips.h: the game's own sitting clip first, the scenarios after
    if (clip < 0 && !s.clipDone) s.clipDone = true, s.posed = 0, s.looks = 0;
    const bool posed = clip >= 0 ? clip > 0 : s.starts && (PED::IS_PED_USING_SCENARIO_HASH(p, s.pose) || PED::IS_PED_USING_ANY_SCENARIO(p, TRUE));  // the game names some otherwise than the list (emotes.h)
    if (posed && !s.posed) {
        s.posed = t;
        if (clip < 0 && g_poseWay != s.way) logf("seats: the pose %08X runs, way %d (%s)", s.pose, s.way, kSitWays[s.way].name);
        if (clip < 0) g_poseWay = s.way;
    }
    if (clip < 0 && !posed && s.posed && s.fastened && t - s.fastenedAt < 1500 && !g_poseFree) {  // sticking you on ended it
        logf("seats: stuck on, the pose ends: you sit held still from now on");
        g_poseFree = true;
        s.fastened = false;
        return startPose(t);
    }
    if (clip < 0 && posed && s.loose && !s.fastened && !g_poseFree && !s.done && t - s.posed > 600) {
        s.fastened = true;
        s.fastenedAt = t;
        loosen(false);
    }
    if (clip < 0 && !s.starts && t - s.since > 100) return startPose(t);
    if (clip < 0 && !posed && !s.done && s.starts && t - s.started > 2200) return nextWay(t);
    if (!s.loose && t - s.since > 400 && s.turns < 3) {  // facing as the seat does?
        const float off = size(turnTo(inside(axesOf(p), axesOf(s.on)), kSitting));
        if (off > .35f) {
            logf("seats: turned wrong by %.2f, way %d", off, g_sitWay);
            g_sitWay = (g_sitWay + 1) % 3;
            ++s.turns;
            stickMe();
            return;
        }
    }
    if (posed && s.looks < 2 && t - s.posed > (s.looks ? 2500u : 900u)) {
        ++s.looks;
        hipsDown();
    }
}
bool sitsThere(const Entity& e) {
    for (int i = 0; i < net::kSlots; ++i) {
        const net::Peer& p = g_net.peers[i];
        if (p.in && p.hasState && (p.state.flags & net::SITTING) && thingOf(seenFrom({p.state.who, p.state.slot}, i)) == e) return true;
    }
    return false;
}
void sitPuppet(const Entity& p, const Entity& on, int side, const Vector3& off, Puppet& q, ULONGLONG t) {  // a friend on a seat: as they have it themselves
    const SeatSpot* s = spotOf(keyOf(on));
    if (!s || going(on)) return;
    const Vector3 at = vec(s->x + within(side / 50.f, -s->room, s->room), s->y, s->z) + kSitting.out(off);
    const bool fresh = !(q.on == on);
    if (fresh) {
        stopClip(p);  // from another seat
        TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
        ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
        q.poses = 0;
    }
    if (fresh || size(at - q.sitAt) > .02f || (t >= q.task && !ENTITY::IS_ENTITY_ATTACHED(p))) {
        const int way = g_sitWay < 0 ? g_weldWay : g_sitWay;
        ENTITY::ATTACH_ENTITY_TO_ENTITY(p, on, way == 2 ? -1 : 0, at, angles(kSitting) * (way == 1 ? kDegrees : 1.f), FALSE, FALSE, FALSE, TRUE, 2);
        q.on = on;
        q.sitAt = at;
    }
    if (sitClip(p, seatKind(s), t) >= 0) return;  // sitclips.h: the game's own clip; the scenario only when none plays
    if (t < q.task) return;
    q.task = t + 2000;
    const uint32_t pose = s->room > .2f ? (s->back ? kOnBench : kOnPlank) : s->back ? kOnChair : kOnStool;
    if (q.poses < 4 && !posedNow(p, pose)) ++q.poses, posePerson(p, pose, outOf(on, at), sitHeading(on));
}
bool hangsOn(Entity x, const Entity& e) {  // x is stuck on e, or on something stuck on e, however far down
    for (int i = 0; i < 400 && x.valid() && exists(x) && ENTITY::IS_ENTITY_ATTACHED(x); ++i) {
        const Entity to = ENTITY::GET_ENTITY_ATTACHED_TO(x);
        if (to == e) return true;
        if (!to.valid() || to == x) return false;
        x = to;
    }
    return false;
}
void letGoOf(const Ped& p) {
    if (ENTITY::IS_ENTITY_ATTACHED(p)) freedFrom(ENTITY::GET_ENTITY_ATTACHED_TO(p));
    stopClip(p);
    ENTITY::DETACH_ENTITY(p, TRUE, TRUE);
    ENTITY::SET_ENTITY_COLLISION(p, TRUE, TRUE, FALSE);
    if (!limpNow(p)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);  // the gentle way for somebody limp (bodies.h)
}
bool freeFirst(const Entity& e) {  // letgo.h: e goes. Who sits or hangs on it lets go first; true: somebody did, so e goes a frame later
    if (!e.valid()) return false;
    bool any = false;
    for (const auto& x : g_freed)  // somebody just got up from it, or from what hangs on it
        if (MISC::GET_FRAME_COUNT() - x.second < 2 && (x.first == e || hangsOn(x.first, e))) any = true;
    if (seated() && (g_sit.on == e || hangsOn(g_sit.on, e))) {
        logf("seats: what you sit on goes: you get up first");
        standUp();
        any = true;
    }
    const Ped p = me();
    if (exists(p) && !(p == e) && hangsOn(p, e)) letGoOf(p), any = true;  // carried, or a ball
    for (Puppet& q : g_puppets) {
        if (!q.e.valid() || q.e == e || !exists(q.e)) continue;
        const bool sits = q.on.valid() && (q.on == e || hangsOn(q.on, e)), rides = isCar(e) && PED::IS_PED_IN_VEHICLE(q.e, e, FALSE, FALSE, FALSE);
        if (!sits && !rides && !hangsOn(q.e, e)) continue;
        letGoOf(q.e);  // takes them out of a vehicle too
        q.on = Entity{};
        q.rides = false;
        q.gait = -1;
        any = true;
    }
    for (const Thing& t : g_made) if (t.kind == PERSON && !(t.e == e) && exists(t.e) && hangsOn(t.e, e)) letGoOf(t.e), any = true;
    static std::vector<Entity> about;  // the city's people near you, looked up once a frame: Remove Everything asks for each thing
    static int aboutAt = -1;
    if (MISC::GET_FRAME_COUNT() != aboutAt) {
        aboutAt = MISC::GET_FRAME_COUNT();
        about.clear();
        if (exists(p)) scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(p, buf, -1); }, [&](const Entity& x) { about.push_back(x); });
    }
    for (const Entity& x : about)
        if (!(x == e) && !(x == p) && exists(x) && hangsOn(x, e)) {
            if (mayTouch(x)) letGoOf(x);  // somebody of the story is never touched; the thing waits a frame all the same
            any = true;
        }
    if (any) logf("tools: let go of what goes, a frame before it goes");
    return any;
}
void sitState(net::State* s) {  // for the friends: on what, how far from its middle, and how you're put there
    const SeatSpot* k = spotOf(keyOf(g_sit.on));
    const Ref r = refOf(g_sit.on);
    const Vector3 off = g_sit.off + g_sitFix;
    s->who = r.who;
    s->slot = r.slot;
    s->seat = int8_t(within((g_sit.cushion.x - (k ? k->x : 0)) * 50, -120, 120));
    s->speed[0] = off.x, s->speed[1] = off.y, s->speed[2] = off.z;
}
int passengerSeats(const Entity& car) { return std::min(15, std::max(0, VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car))); }
int freeSeats(const Entity& car) {  // beside and behind the driver
    int n = 0;
    for (int i = 0; i < passengerSeats(car); ++i) n += VEHICLE::IS_VEHICLE_SEAT_FREE(car, i) != FALSE;
    return n;
}
Entity rideBeside() {  // a shared vehicle within reach with room for a passenger, parked or driven: the nearest
    if (!together() || g_double || PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE)) return {};
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    Entity best;
    float near_ = 1.8f;
    auto see = [&](const Entity& e) {
        if (!e.valid() || !exists(e) || size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - at) > 14) return;
        const Sizes z = sizesOf(keyOf(e));
        const Vector3 o = into(e, at);
        const float d = size(o - vec(within(o.x, z.lo.x, z.hi.x), within(o.y, z.lo.y, z.hi.y), within(o.z, z.lo.z - 1, z.hi.z + 1)));  // to its side, however long it is
        if (d < near_ && freeSeats(e)) near_ = d, best = e;
    };
    for (const Own& o : g_own) if (o.in && o.kind == CAR) see(o.e);
    for (int w = 0; w < net::kSlots; ++w)
        for (const Copy& c : g_copies[w]) if (c.in && c.kind == CAR) see(c.e);
    return best;
}
int seatAt(const Entity& car) {  // the free seat by the door you stand at: 0 beside the driver, 1 behind the driver, 2 behind 0, and so on
    const Vector3 o = into(car, ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    const Sizes z = sizesOf(keyOf(car));
    const bool back = o.y < (z.lo.y + z.hi.y) / 2 - .1f;
    const int way[4] = {back ? (o.x < 0 ? 1 : 2) : 0, back ? (o.x < 0 ? 2 : 1) : (o.x < 0 ? 1 : 2), back ? 0 : 1, 2};
    const int n = passengerSeats(car);
    for (const int i : way) if (i < n && VEHICLE::IS_VEHICLE_SEAT_FREE(car, i)) return i;
    for (int i = 0; i < n; ++i) if (VEHICLE::IS_VEHICLE_SEAT_FREE(car, i)) return i;
    return -2;
}
void rideAlong(const Entity& car) {
    const int i = seatAt(car);
    if (i < 0) return notify("It's full");
    takeGun(NO_GUN);
    PED::SET_PED_INTO_VEHICLE(me(), car, i);
}
int mySeat(const Entity& car) {
    for (int i = -1; i < passengerSeats(car); ++i) if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i) == me()) return i;
    return -2;
}
bool nextSeat(const Entity& car, int from) {
    const int n = passengerSeats(car);
    for (int k = 1; k < n; ++k) {
        const int i = (from + k) % n;
        if (!VEHICLE::IS_VEHICLE_SEAT_FREE(car, i)) continue;
        PED::SET_PED_INTO_VEHICLE(me(), car, i);
        return true;
    }
    return false;
}
// As a passenger: E for another seat. And two who got into the same seat at the same moment: the one who joined later moves over.
bool passengerTick(bool may, bool eHit, ULONGLONG t) {
    static ULONGLONG next = 0, since = 0;
    static Entity was;
    static int seat = -2;
    if (!together() || g_double || !PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE)) { was = Entity{}; return false; }
    const Entity car = PED::GET_VEHICLE_PED_IS_USING(me(), FALSE);
    if (!exists(car) || refOf(car).who == kNobody) return false;
    if (t >= next || !(car == was)) {
        next = t + 250;
        if (!(car == was)) since = t;
        was = car;
        seat = mySeat(car);
        if (seat >= -1 && t - since > 1200)
            for (int i = 0; i < g_net.slot(); ++i) {
                const net::Peer& p = g_net.peers[i];
                if (!p.in || !p.hasState || !(p.state.flags & net::DRIVING) || p.state.seat != seat || !(thingOf(seenFrom({p.state.who, p.state.slot}, i)) == car)) continue;
                since = t;
                if (nextSeat(car, std::max(seat, 0))) notify("Somebody else has that seat: you moved over");
                else {
                    TASK::TASK_LEAVE_ANY_VEHICLE(me(), 0, 0);
                    notify("It's full");
                }
                return true;
            }
    }
    if (seat < 0 || !may || g_open) return true;
    if (freeSeats(car)) {
        besideE();
        if (t - since < 6000) drawText("E: another seat", .5f, .86f, .022f, kText, 1);
        if (eHit && t - since > 300 && nextSeat(car, seat)) next = 0;
    }
    return true;
}
Entity seatBeside() {  // one of yours within reach: the nearest
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    Entity best;
    float near_ = 1.9f;
    auto see = [&](const Entity& e, uint64_t key) {
        const SeatSpot* s = spotOf(key);
        if (!s || !exists(e) || going(e) || size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - at) > 5) return;
        if (s->room < .2f && sitsThere(e)) return;  // a friend has it
        const Vector3 own = into(e, at);
        const float d = size(own - vec(s->x + within(own.x - s->x, -s->room, s->room), s->y, s->z + .5f));
        if (d < near_) near_ = d, best = e;
    };
    for (const Thing& x : g_made) if (x.kind == PROP && exists(x.e)) see(x.e, keyOf(x.e));
    if (together() && !g_double)
        for (const auto& all : g_copies)
            for (const Copy& c : all) if (c.e.valid() && c.kind == PROP) see(c.e, c.key);
    return best;
}
void seatsTick(bool may, bool eHit, ULONGLONG t) {
    static Entity beside;
    static ULONGLONG look = 0;
    clipsTick(t);
    if (seated()) {
        beside = Entity{};
        sittingTick(t);
        if (!seated() || !may) return;
        if (g_open) return;
        g_inputMode = INPUT_SIT;
        if (eHit && t - g_sit.since > 400) return standUp();
        const float y = float((GetAsyncKeyState(VK_RIGHT) < 0) - (GetAsyncKeyState(VK_LEFT) < 0)), z = float((GetAsyncKeyState(VK_UP) < 0) - (GetAsyncKeyState(VK_DOWN) < 0));
        if (y || z) {
            g_sitFix = vec(0, within(g_sitFix.y + y * .25f * g_step, -1, 1), within(g_sitFix.z + z * .25f * g_step, -1, 1));
            g_sitFixNew = true;
            stickMe();
        }
        if (t - g_sit.since < 9000) help("Seat", {"E: get up", "W and S: wheels and thrusters on the number pad's 8 and 5", "A and D: turn what you sit on", "Arrow keys: move yourself on the seat"});
        return;
    }
    if (passengerTick(may, eHit, t) || !may || g_open || notYourself() || g_paused || holding()) {
        beside = Entity{};
        return;
    }
    if (t >= look) {
        look = t + 150;
        beside = seatBeside();
    }
    static Entity car;
    static ULONGLONG lookCar = 0;
    static int room = 0;
    if (t >= lookCar) {
        lookCar = t + 150;
        car = beside.valid() ? Entity{} : rideBeside();
        room = car.valid() ? freeSeats(car) : 0;
    }
    if (!beside.valid() && car.valid() && exists(car)) {
        besideE();
        drawText(("E: ride along, " + std::to_string(room) + (room == 1 ? " seat free" : " seats free")).c_str(), .5f, .86f, .022f, kText, 1);
        if (eHit) rideAlong(car);
        return;
    }
    if (!beside.valid() || !exists(beside)) return;
    besideE();
    drawText("E: sit down", .5f, .86f, .022f, kText, 1);
    if (eHit) sitOn(beside, t);
}
bool seatKey(int n) { return seated() && !g_typing && !photoOn() && ((n == 8 && GetAsyncKeyState('W') < 0) || (n == 5 && GetAsyncKeyState('S') < 0)); }
void turnSeat(const Entity& seat, int want) {
    const float strength = g_tools[T_SEAT].set[1].v;
    if (!want || strength <= 0) return;
    const Entity root = rootOf(seat);
    if (has(g_frozen, root)) return;
    Body& b = *body(root);
    if (!b.light) return;
    const Axes ax = axesOf(seat);
    const Vector3 front = ax.f * -1.f;
    const float along = dot(b.v, front), goal = want * (along < -.7f ? -1 : 1) * strength, most = 10 * g_step;
    b.w = b.w + ax.u * within(goal - dot(b.w, ax.u), -most, most);
    b.v = b.v - ax.r * (dot(b.v, ax.r) * std::min(1.f, 4 * g_step));  // less sideways: it goes where it points
}
void seatDrive() {  // A and D: yours, and those of friends on a seat of yours
    if (seated() && !g_open && !photoOn() && gameInFront() && exists(g_sit.on)) turnSeat(g_sit.on, (GetAsyncKeyState('A') < 0) - (GetAsyncKeyState('D') < 0));
    const ULONGLONG t = GetTickCount64();
    for (const Driver& d : g_drivers)
        if (t - d.at < 500 && exists(g_own[d.slot].e)) turnSeat(g_own[d.slot].e, ((d.keys & 4) != 0) - ((d.keys & 8) != 0));
}
