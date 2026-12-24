// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Picking each other up with the physics gun. Included by peers.h after things.h.
//
// Who holds a friend moves the friend's body in their own game and says twenty times a second where it should be. The friend's game does the rest: it lets
// them go limp and takes them there, so where a player is stays their own game's word. They can't be hurt by it until they're back on their feet. A seat,
// a vehicle, noclip or the box in the Friends tab keep you where you are, and who is carried can't hold anybody, or two could lift each other away.
constexpr uint16_t kNoCarry = 512;  // in State::flags: they don't want it
struct Carrying {
    int who = -1;
    Entity e;
    uint8_t lease = 0;
    ULONGLONG since = 0, told = 0, back = 0, close = 0;
    Vector3 v;
} g_carry;  // the friend in your gun
struct Carried {
    int by = -1;
    uint8_t lease = 0, over = 0, overFor = kNobody;
    uint32_t ms = 0;
    ULONGLONG at = 0, knocked = 0, safe = 0;
    Place goal;
    Ped soft;  // can't be hurt just now
} g_carried;
struct { int by = -1; ULONGLONG at = 0; } g_lifts[net::kSlots];  // who else carries whom

int friendAt(const Entity& e) {
    for (int i = 0; i < net::kSlots; ++i) if (e.valid() && g_puppets[i].e == e) return i;
    return -1;
}
bool carryBusy(int i) { return g_carry.who == i && (g_held.e == g_carry.e || g_carry.back); }  // their body here is in your hands
std::string noCarry(int i) {  // why not; empty: you may
    const net::Peer& p = g_net.peers[i];
    if (g_double) return "Your double only copies you: that's not somebody to hold";
    if (g_carried.by >= 0) return nameOf(g_carried.by) + " is carrying you: you can't hold anybody now";
    if (!p.in || !p.hasState || (p.state.flags & (net::AWAY | net::DEAD))) return "Not just now";
    if (p.state.flags & kNoCarry) return nameOf(i) + " doesn't want to be picked up";
    if (p.state.flags & (net::DRIVING | net::SITTING)) return nameOf(i) + " has to get up first";
    if (p.state.flags & net::FLYING) return nameOf(i) + " is in noclip";
    return "";
}
void tellCarry(bool last, ULONGLONG t) {
    net::Out o;
    Place p;
    p.at = ENTITY::GET_ENTITY_COORDS(g_carry.e, FALSE);
    p.v = last ? g_carry.v : speedOf(g_carry.e);
    p.w = vec0();
    p.flags = last ? P_LETGO : 0;
    o.put(uint8_t(g_carry.who)).put(g_carry.lease).put(uint32_t(t));
    putPlace(o, p);
    say(S_CARRY, o);
}
void carryTick(ULONGLONG t) {  // the friend in your gun
    Carrying& c = g_carry;
    const int now = holding() ? friendAt(g_held.e) : -1;
    if (c.who >= 0 && (!exists(c.e) || !(g_puppets[c.who].e == c.e))) c.who = -1, c.back = 0;
    if (now >= 0 && (now != c.who || c.back)) {
        c.who = now;
        c.e = g_held.e;
        ++c.lease;
        c.since = c.close = t;
        c.told = c.back = 0;
        logf("friends: you picked up player %d", now + 1);
    }
    if (c.who < 0) return;
    if (now < 0) {  // let go
        if (!c.back) c.back = t, c.told = 0;
        if (t - c.back < 260) {
            if (t >= c.told) c.told = t + 60, tellCarry(true, t);
        } else if (t - c.back > 900) c.who = -1, c.back = 0;  // from now on their own word about it again
        return;
    }
    c.v = speedOf(c.e);
    const std::string no = noCarry(c.who);
    const net::Peer& p = g_net.peers[c.who];
    if (size(vec3(p.state.at) - ENTITY::GET_ENTITY_COORDS(c.e, FALSE)) < 8.f + size(c.v)) c.close = t;
    if (!no.empty() || t - c.close > 2500) {  // they got into something, or their game doesn't bring them along
        g_held = Held{};
        g_noGrab = true;
        return notify(no.empty() ? (nameOf(c.who) + " can't be moved just now").c_str() : no.c_str());
    }
    if (t >= c.told) c.told = t + 50, tellCarry(false, t);
}
void unSoft() {
    const Ped was = g_carried.soft;
    g_carried.soft = Ped{};
    if (was.valid()) guardMe(was);
}
void spareMe(const Vector3& at, ULONGLONG t) {  // something of a friend's blows up or burns there: without Friends Can Hurt Me it doesn't hurt you. Ends as being carried does
    Carried& c = g_carried;
    const Ped p = me();
    if (g_mayHurt || c.by >= 0 || !exists(p) || size(at - ENTITY::GET_ENTITY_COORDS(p, FALSE)) > 60.f) return;
    if (!c.soft.valid() && ENTITY::GET_ENTITY_CAN_BE_DAMAGED(p)) c.soft = p, guardMe(p);
    c.safe = t;
}
bool hearCarry(int from, net::In in, ULONGLONG t) {
    const uint8_t who = in.get<uint8_t>(), lease = in.get<uint8_t>();
    const uint32_t ms = in.get<uint32_t>();
    Place p;
    if (!getPlace(in, &p) || who >= net::kSlots) return false;
    const bool last = (p.flags & P_LETGO) != 0;
    if (who != g_net.slot()) {
        g_lifts[who].by = last ? -1 : from;
        g_lifts[who].at = t;
        return true;
    }
    Carried& c = g_carried;
    const Ped me_ = me();
    Vector3 fly;
    if (g_double || !g_mayCarry || (c.overFor == from && c.over == lease) || PED::IS_PED_IN_ANY_VEHICLE(me_, TRUE, TRUE, TRUE) || seated() || rolling() || flying(&fly) || PED::IS_PED_DEAD_OR_DYING(me_, TRUE)) return true;
    if (c.by >= 0 && c.by != from && t - c.at < 600) return true;  // somebody else has you
    if (c.by == from && c.lease == lease && int32_t(ms - c.ms) <= 0) return true;
    if (last && c.by != from) return true;
    if (c.by < 0) {
        letGo();
        notify((nameOf(from) + " has picked you up").c_str());
        if (!c.soft.valid() && ENTITY::GET_ENTITY_CAN_BE_DAMAGED(me_)) c.soft = me_, guardMe(me_);
        c.knocked = 0;
    }
    c.by = from;
    c.lease = lease;
    c.ms = ms;
    c.at = t;
    c.goal = p;
    if (last) {
        c.by = -1;
        c.over = lease;
        c.overFor = uint8_t(from);
        c.safe = t;
        ENTITY::SET_ENTITY_VELOCITY(me_, atMost(p.v, 30.f));
    }
    return true;
}
void carriedTick(ULONGLONG t) {  // you, in a friend's gun
    Carried& c = g_carried;
    const Ped p = me();
    if (c.by < 0) {  // back on your feet: as you were
        if (c.soft.valid() && (!(c.soft == p) || t - c.safe > 12000 || (t - c.safe > 600 && !ENTITY::IS_ENTITY_IN_AIR(p) && !PED::IS_PED_RAGDOLL(p) && !FIRE::IS_ENTITY_ON_FIRE(p)))) unSoft();
        return;
    }
    const float age = within(float(t - std::min(t, c.at)) / 1000, 0, .25f);
    const Vector3 off = c.goal.at + c.goal.v * age - ENTITY::GET_ENTITY_COORDS(p, FALSE);
    if (t - c.at > 1200 || !g_net.peers[c.by].in || !finite(off) || size(off) > 90.f) {
        c.by = -1;
        c.safe = t;
        return;
    }
    if (t - c.knocked > (PED::IS_PED_RAGDOLL(p) ? 1500u : 500u)) knock(p), c.knocked = t;
    ENTITY::SET_ENTITY_VELOCITY(p, atMost(c.goal.v + atMost(off * 7.f, 20.f), 35.f));
    beamOf(c.by, ENTITY::GET_ENTITY_COORDS(p, FALSE));
}
void carryAll(ULONGLONG t) {  // each frame
    carryTick(t);
    carriedTick(t);
    for (int i = 0; i < net::kSlots; ++i)
        if (g_lifts[i].by >= 0 && t - g_lifts[i].at < 400 && exists(g_puppets[i].e)) beamOf(g_lifts[i].by, ENTITY::GET_ENTITY_COORDS(g_puppets[i].e, FALSE));
}
void carryOver() {  // you're alone again
    unSoft();
    guardMe(me());  // also when the add-on was loaded anew while you were carried: nothing else here switches it off
    g_carry = Carrying{};
    g_carried = Carried{};
    for (auto& l : g_lifts) l.by = -1;
}
