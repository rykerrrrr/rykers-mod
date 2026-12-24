// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Posing people: statues, limp ones that stay limp, and where somebody looks. Included by tools.h, after the things with a job.
//
// The game has no command that holds a pose, or one arm of a limp person. So a statue goes limp and is frozen in the very moment it does. Going limp ends by
// itself after some seconds, so it is asked for again and again; that also keeps somebody in their pose whom the physics gun has frozen.
struct Posed {
    Entity e;
    bool statue = false, limp = false, waits = false;  // limp: stays so when nothing holds them; waits: a statue that still has to go limp
    ULONGLONG since = 0, knocked = 0, check = 0;
    Vector3 at, head;
};
std::vector<Posed> g_posed;
constexpr int kHeadBone = 0x34C53E77;  // joaat("SKEL_Head"), as the game's own code asks for it
Posed* posedAs(const Entity& e) {
    for (Posed& p : g_posed) if (p.e == e) return &p;
    return nullptr;
}
bool inPose(const Entity& e) { const Posed* const p = posedAs(e); return p && !p->waits && has(g_frozen, e); }  // for friends: things.h
Vector3 headOf(const Entity& e) { return PED::GET_PED_BONE_COORDS(e, kHeadBone, vec(0, 0, 0)); }
void holdPose(Posed& p, ULONGLONG t) {
    freeze(p.e, true);
    p.waits = false;
    p.check = t + 1200;
    p.at = ENTITY::GET_ENTITY_COORDS(p.e, FALSE);
    p.head = headOf(p.e);
}
void walkOn(const Entity& e) {  // out of their pose and on their way
    g_posed.erase(std::remove_if(g_posed.begin(), g_posed.end(), [&](const Posed& p) { return p.e == e; }), g_posed.end());
    if (!exists(e)) return;
    freeze(e, false);
    if (PED::IS_PED_DEAD_OR_DYING(e, TRUE)) return;
    if (limpNow(e)) TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);  // they get up when their time is over (bodies.h)
    else TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
    TASK::TASK_WANDER_STANDARD(e, ENTITY::GET_ENTITY_HEADING(e), 0);
}
bool somebody(const Hit& h) {
    if (!h.any || !h.e.valid() || !isPed(h.e)) notify("Click on a person or an animal first");
    else if (!mayTouch(h.e)) notify(notThat(h.e).c_str());
    else if (PED::IS_PED_IN_ANY_VEHICLE(h.e, FALSE, FALSE, FALSE)) notify("They're in a vehicle: not there");
    else return true;
    return false;
}
void statue(const Hit& h, bool left) {
    const ULONGLONG t = GetTickCount64();
    if (!left) {
        std::vector<Entity> all;
        for (const Posed& p : g_posed) if (p.statue) all.push_back(p.e);
        for (const Entity& e : all) walkOn(e);
        return notify(all.empty() ? "There's no statue yet" : "All statues may go");
    }
    if (!somebody(h)) return;
    const Posed* const had = posedAs(h.e);
    if (has(g_frozen, h.e) || (had && had->statue)) return walkOn(h.e), notify("Let go again");
    Posed p;
    p.e = h.e;
    p.statue = p.waits = true;
    p.limp = had && had->limp;
    p.since = p.knocked = t;
    if (had) g_posed.erase(g_posed.begin() + (had - g_posed.data()));
    if (p.limp || PED::IS_PED_RAGDOLL(p.e)) holdPose(p, t);
    else knock(p.e);
    g_posed.push_back(p);
    notify("A statue. Click again to let them go");
}
void poser(const Hit& h, bool left) {
    if (!somebody(h)) return;
    Posed* const had = posedAs(h.e);
    if (!left) return had || has(g_frozen, h.e) ? (walkOn(h.e), notify("They may get up")) : notify("They aren't in a pose");
    if (had && had->limp && !has(g_frozen, h.e)) return notify("They're limp already: pull them with the Physics Weapon, its right click holds the pose");
    if (has(g_frozen, h.e)) freeze(h.e, false);
    Posed p;
    p.e = h.e;
    p.limp = true;
    p.since = p.knocked = GetTickCount64();
    knock(p.e);
    if (had) *had = p;
    else g_posed.push_back(p);
    notify("They stay limp. Pull them with the Physics Weapon: its right click holds the pose, R lets them drop");
}
void posingTick(ULONGLONG t) {
    for (const Entity& e : g_frozen)  // frozen with the physics gun, also by a friend
        if (!posedAs(e) && exists(e) && isPed(e) && PED::IS_PED_RAGDOLL(e)) {
            Posed p;
            p.e = e;
            p.since = t;
            p.at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
            g_posed.push_back(p);
        }
    for (size_t i = 0; i < g_posed.size();) {
        Posed& p = g_posed[i];
        if (!exists(p.e) || (!p.waits && !p.limp && !has(g_frozen, p.e))) {  // gone, or let go some other way
            g_posed.erase(g_posed.begin() + i);
            continue;
        }
        ++i;
        const bool limp = PED::IS_PED_RAGDOLL(p.e) != FALSE;
        if (p.waits && (limp || t - p.since > 1500)) {
            if (!limp) logf("posing: they don't go limp: only frozen"), notify("They won't go limp, so they only stay in their place");
            holdPose(p, t);
        }
        if (p.check && t >= p.check) {  // does it hold? That shows only in the game
            p.check = 0;
            static int said = 0;
            if (said++ < 20) logf("posing: a statue after %llu ms: limp %d, moved %.2f m, its head %.2f m", t - p.since, limp, size(ENTITY::GET_ENTITY_COORDS(p.e, FALSE) - p.at), size(headOf(p.e) - p.head));
        }
        if (g_held.e == p.e || t - p.knocked < (limp ? 1500u : 400u) || PED::IS_PED_DEAD_OR_DYING(p.e, TRUE)) continue;
        knock(p.e);
        p.knocked = t;
    }
}

// ---- A friend's: the copy takes its own pose ----
struct Pose { bool held = false, waits = false; ULONGLONG since = 0, knocked = 0; };
void letPose(const Entity& e, Pose& q) {
    if (q.held) ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    q = Pose{};
}
void copyPose(const Entity& e, Pose& q, const Vector3& at, float heading, ULONGLONG t) {
    const bool limp = PED::IS_PED_RAGDOLL(e) != FALSE;
    const float off = size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - at);
    if (q.held && off > 1.2f) letPose(e, q);  // they moved it
    if (!limp) q.waits = false;
    if (!q.since) q.since = t;
    if (!q.held && off > .5f) {
        if (limp) {  // never moved while limp (bodies.h): no new knock, they get up, and are moved then
            if (!q.waits) q.waits = true, TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
            return;
        }
        q.waits = false;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, TRUE, 0);
        ENTITY::SET_ENTITY_HEADING(e, heading);
    }
    if (!q.held && (limp || t - q.since > 1500)) {
        ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        q.held = true;
    }
    if (t - q.knocked < (limp ? 1500u : 400u)) return;
    knock(e);
    q.knocked = t;
}

// ---- Where they look ----
// The game's own TASK_LOOK_AT_ENTITY. How its block lies was read in the game's code (the command's body at 0x44E1620): a place, then whom, -1 for no bone,
// marks, how long (-1: for good), and how the head turns: these numbers are the ones the game takes for its usual way.
constexpr uint64_t kLookAt = 0x794E332BFAC1C285ull;
void lookTo(const Entity& who, const Vector3& at, const Entity& what) {  // what: somebody or something to follow with the eyes, else the place
    alignas(16) static uint32_t b[32];
    memset(b, 0, sizeof b);
    if (what.valid()) memcpy(b + 4, &what, 16);
    else {
        const float p[3] = {at.x, at.y, at.z};
        memcpy(b, p, sizeof p);
    }
    b[8] = b[11] = ~0u;
    b[13] = b[14] = b[15] = 1;
    b[17] = 3, b[18] = 2, b[19] = 2, b[20] = 3;
    b[23] = 3, b[24] = 2, b[25] = 3, b[26] = 3;
    vh::invoke<void>(kLookAt, who, reinterpret_cast<Any>(b), Any(0), 51, FALSE, 0);  // 51: how much it counts, one of the eight numbers the game knows
}
void eyes(const Hit& h, bool left) {
    if (!left) {
        if (g_pick.any) return void(g_pick = Pick{});
        if (!somebody(h)) return;
        TASK::TASK_CLEAR_LOOK_AT(h.e);
        return notify("They look where they like");
    }
    if (!g_pick.any) {
        if (!somebody(h)) return;
        if (posedAs(h.e) || PED::IS_PED_RAGDOLL(h.e)) return notify("They're limp: nobody looks around like that");
        if (yes(0)) return lookTo(h.e, h.at, me()), notify("They look at you");
        g_pick = Pick{true, h.e, into(h.e, h.at), h.normal};
        return;
    }
    const Entity who = g_pick.e;
    g_pick = Pick{};
    if (!exists(who)) return;
    if (h.e == who) return notify("Not at themselves: click something else");
    const Entity what = h.e.valid() && (isPed(h.e) || isCar(h.e)) ? h.e : Entity{};
    lookTo(who, h.at, what);
    notify(what.valid() ? "Their eyes follow that one" : "They look there");
}
