// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The armor you can see: a vest over whatever you wear, a costume too, for as long as there is armor. Included by menu.h, inside its namespace.
//
// Not a piece of clothing: RykersOutfits.asi and the game both take what is under such a piece off, or the piece itself. It is the game's own loose armor, the
// one that lies about to be picked up, fixed to the chest bone as food is to the hand. That one is pressed flat, so there are three: one in front, one
// behind, and one in the body, of which only the straps over the shoulders and at the sides look out. Where they go was worked out on the suits' own
// body (worn by all four) and on people's, once for a man's body and once for Lucia's own.
//
// How the bone lies isn't known for sure. So the first piece shows it, before anybody sees one; what doesn't come to lie right isn't shown at all, and
// the armor works without. It is never anybody's but the players': yours, and on the ones who stand for your friends (peers.h).
constexpr uint64_t kVestModel = 0xC17D424F34E2ED20ull;  // prop_am_pu_player_armour_01a
constexpr int kChest = int(0xFA0CC6E4u), kChestNext = int(0xA54D1D66u), kArmL = int(0x3363E579u), kArmR = 0x0295D8F8;  // joaat("SKEL_Spine4"), Spine5, the upper arms
constexpr int kVestPieces = 3, kVestTries = 3;
struct VestFit {                         // x: their left, y: behind them, z: up; from the hips
    float boneY, boneZ, nextY, nextZ;    // the chest bone and the one after it, standing straight
    struct { float y, z, lean; } at[kVestPieces];  // the middle of each piece; lean in degrees, the top away from the front
};
const VestFit kVestFits[] = {{.057f, .266f, .063f, .365f, {{.024f, .332f, 0}, {-.083f, .315f, -11}, {.124f, .315f, 2}}},    // a man's, and every suit's
                             {.031f, .259f, .044f, .352f, {{0, .23f, -4}, {-.11f, .235f, -9}, {.086f, .235f, 0}}}};         // Lucia's own
const Vector3 kVestMid = vec(.002f, 0, .238f);  // the model's middle, its front to its own -y
struct Vest {
    Entity e[kVestPieces];
    Ped on;
    int body = 0, tries = 0;
    uint32_t no = 0;  // another one each time: what was begun for an earlier one stops
    bool worn = false, seen = false, shown = false;
    ULONGLONG busy = 0, again = 0, look = 0;
} g_vests[net::kSlots + 1];  // you, then the friends
int g_vestWay = 0;  // how the game takes a turn: 0 radians, 1 degrees
bool vestWanted() { return g_armor > 0 && !notYourself() && !counts::holds(); }  // with autosave on the game saves for real: nothing of it then
void vestOff(int w) {
    Vest& v = g_vests[w];
    for (Entity& e : v.e) {
        if (e.valid() && exists(e) && keyOf(e) == kVestModel) removeIt(e, PROP);  // its number may be somebody else's by now
        e = Entity{};
    }
    ++v.no;
    v.on = Ped{};
    v.worn = v.seen = v.shown = false;
    v.busy = 0;
}
void vestsOff() {
    for (int w = 0; w <= net::kSlots; ++w) vestOff(w);
}
Ped vestWearer(int w) {  // none: no vest there now
    if (!w) return vestWanted() ? me() : Ped{};
    const net::Peer& p = g_net.peers[w - 1];
    const Puppet& q = g_puppets[w - 1];
    const bool is = together() && !coop::g_story && p.in && p.hasState && (p.state.flags & kVest) && !(p.state.flags & (net::ANIMAL | net::AWAY)) && q.e.valid() && !q.pill;
    Ped e{};
    if (is) e.a = q.e.a, e.b = q.e.b;
    return e;
}
int vestBody(int w, ULONGLONG t) {  // 0: a man's, 1: Lucia's own
    if (w) return g_puppets[w - 1].body != 0;
    static Ped who;
    static int is = 0;
    static ULONGLONG next = 0;
    const Ped p = me();
    if (p == who && t < next) return is;
    if (!(p == who)) is = PED::IS_PED_MALE(p) ? 0 : 1;
    who = p;
    next = t + 1500;
    uint8_t keys[net::kMostLook * net::kKey];
    int body = 0;
    const auto look = fromOutfits<int (*)(uint64_t, uint64_t, uint8_t*, int, int*)>("RykersLook");
    if (look && look(p.a, p.b, keys, int(net::kMostLook), &body) >= 0) is = body != 0;  // else it's being changed: the last one holds
    return is;
}
// How the bone lies: which of its own directions is up the back, and which is forward. As a thing's Axes: r up, f forward, u to their left.
bool boneWay(const Axes& bone, const Vector3& up, const Vector3& front, Axes* way) {
    const Vector3 a = bone.in(unit(up)), b = bone.in(unit(front));
    const float u[] = {a.x, a.y, a.z}, f[] = {b.x, b.y, b.z};
    int i = 0, k = -1;
    for (int n = 1; n < 3; ++n) if (std::fabs(u[n]) > std::fabs(u[i])) i = n;
    for (int n = 0; n < 3; ++n) if (n != i && (k < 0 || std::fabs(f[n]) > std::fabs(f[k]))) k = n;
    if (std::fabs(u[i]) < .8f || std::fabs(f[k]) < .72f) return false;
    float x[3] = {}, y[3] = {};
    x[i] = u[i] > 0 ? 1.f : -1.f, y[k] = f[k] > 0 ? 1.f : -1.f;
    way->r = vec(x[0], x[1], x[2]), way->f = vec(y[0], y[1], y[2]), way->u = cross(way->r, way->f);
    return true;
}
void vestPlace(const VestFit& fit, int n, const Axes& way, Vector3* at, Axes* ax) {  // as the bone sees it
    const Vector3 up = unit(vec(0, fit.nextY - fit.boneY, fit.nextZ - fit.boneZ));
    const Axes chest = {up, vec(0, -up.z, up.y), vec(1, 0, 0)}, own = turned(kUpright, vec(fit.at[n].lean / kDegrees, 0, 0));
    *at = way.out(chest.in(vec(0, fit.at[n].y - fit.boneY, fit.at[n].z - fit.boneZ) - own.out(kVestMid)));
    *ax = outside(inside(own, chest), way);
}
void fixVest(const Entity& e, const Ped& p, int bone, const Vector3& at, const Axes& ax, int way) {
    ENTITY::ATTACH_ENTITY_TO_ENTITY(e, p, bone, at, angles(ax) * (way ? kDegrees : 1.f), FALSE, FALSE, FALSE, TRUE, 2);
}
void putVest(int w, uint32_t no) {  // worker fiber
    Vest& v = g_vests[w];
    const Ped p = v.on;
    const auto still = [&] { return v.no == no && p.valid() && exists(p) && counts::playing() && vestWearer(w) == p; };
    if (!still()) return;
    const VestFit& fit = kVestFits[v.body];
    const int bone = PED::GET_PED_BONE_INDEX(p, kChest);
    const char* why = bone <= 0 ? "no chest bone" : !loadModel(kVestModel) ? "the model didn't load" : nullptr;
    if (!still()) return;
    for (int i = 0; i < kVestPieces && !why; ++i) {
        Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        at.z += 1.5f;
        Entity e;
        if (!makeThing(kVestModel, at, &e) || !exists(e)) { why = "the game wouldn't make it"; break; }
        ENTITY::SET_ENTITY_VISIBLE(e, FALSE);
        if (!still()) { removeIt(e, PROP); return; }
        v.e[i] = e;
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
        ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
        fixVest(e, p, bone, vec(0, 0, 0), kUpright, 0);
    }
    vh::invoke<void>(0xD742B065B5269106ull, kVestModel);  // SET_MODEL_AS_NO_LONGER_NEEDED
    // The bone, as the first piece shows it, next to where the joints are. Somebody who lies or twists may look wrong: so a few times
    Axes way{}, is{};
    float far_ = -1, off = -1, turn = -1;
    bool known = false, joints = false;
    for (int i = 0; i < 12 && !why && !known; ++i) {
        WAIT(i < 2 ? 100 : 250);
        if (!still()) return;
        is = axesOf(v.e[0]);
        const Vector3 o = outOf(v.e[0], vec(0, 0, 0)), c = PED::GET_PED_BONE_COORDS(p, kChest, vec(0, 0, 0)), up = PED::GET_PED_BONE_COORDS(p, kChestNext, vec(0, 0, 0)) - c,
                      left = PED::GET_PED_BONE_COORDS(p, kArmL, vec(0, 0, 0)) - PED::GET_PED_BONE_COORDS(p, kArmR, vec(0, 0, 0));
        joints = finite(c) && size(up) > .03f && size(up) < .25f && size(left) > .1f && size(left) < .8f;
        const Axes whole = axesOf(p);
        far_ = size(o - (joints ? c : ENTITY::GET_ENTITY_COORDS(p, FALSE)));
        known = far_ < (joints ? .3f : 1.f) && boneWay(is, joints ? up : whole.u, joints ? cross(left, up) : whole.f, &way);
    }
    if (!why && !known) why = far_ > (joints ? .3f : 1.f) ? "it isn't at the chest" : "the bone lies in a strange way";
    // Then where the others belong, seen from there: in radians, or else in degrees
    bool right = false;
    for (int i = 0; i < 2 && !why && !right; ++i) {
        Vector3 at[kVestPieces];
        Axes ax[kVestPieces];
        for (int n = 1; n < kVestPieces; ++n) vestPlace(fit, n, way, &at[n], &ax[n]), fixVest(v.e[n], p, bone, at[n], ax[n], g_vestWay);
        for (int k = 0; k < 3 && !right; ++k) {
            WAIT(100);
            if (!still()) return;
            is = axesOf(v.e[0]);
            const Vector3 o = outOf(v.e[0], vec(0, 0, 0));
            off = turn = 0;
            for (int n = 1; n < kVestPieces; ++n) {
                off = std::max(off, size(is.in(outOf(v.e[n], vec(0, 0, 0)) - o) - at[n]));
                turn = std::max(turn, size(turnTo(inside(axesOf(v.e[n]), is), ax[n])));
            }
            right = off < .03f && turn < .09f;
        }
        if (!right) g_vestWay = 1 - g_vestWay;
    }
    if (!why && !right) why = "it doesn't come to lie right";
    const Sizes s = sizesOf(kVestModel);
    const Vector3 d = (s.hi - s.lo) * 100;
    char seen[160] = "", lies[90] = "";
    if (far_ >= 0) snprintf(seen, sizeof seen, ", %.0f cm from the joint (%s), up %+.0f %+.0f %+.0f, front %+.0f %+.0f %+.0f", far_ * 100, joints ? "read" : "not read", way.r.x, way.r.y, way.r.z, way.f.x, way.f.y, way.f.z);
    if (off >= 0) snprintf(lies, sizeof lies, ", off by %.1f cm and %.1f degrees, in %s", off * 100, turn * kDegrees, g_vestWay ? "degrees" : "radians");
    logf("vest: %s: %s; bone %d%s%s, model %.0f x %.0f x %.0f cm, %s body", w ? ("player " + std::to_string(w)).c_str() : "you", why ? why : "on", bone, seen, lies, d.x, d.y, d.z, v.body ? "her own" : "a man's");
    if (why) {
        vestOff(w);
        v.again = GetTickCount64() + 4000;
        return;
    }
    Vector3 at;
    Axes ax;
    vestPlace(fit, 0, way, &at, &ax);
    fixVest(v.e[0], p, bone, at, ax, g_vestWay);
    WAIT(50);
    if (!still()) return;
    v.worn = true;
    v.busy = 0;
}
void vestTick(bool on, bool loading, ULONGLONG t) {  // every frame, in the story too
    static bool any = false;
    if (!on) {
        if (any) vestsOff();
        any = false;
        return;
    }
    if (loading) return;
    any = true;
    for (int w = 0; w <= net::kSlots; ++w) {
        Vest& v = g_vests[w];
        const Ped p = vestWearer(w);
        const bool want = p.valid() && exists(p);
        const int body = want ? vestBody(w, t) : 0;
        if (v.on.valid() && (!want || !(v.on == p) || v.body != body || (v.busy && t > v.busy))) vestOff(w);
        if (!want) { v.tries = 0, v.again = 0; continue; }
        if (v.busy) continue;
        if (!v.worn) {
            if (t < v.again || v.tries >= kVestTries || (w && g_puppets[w - 1].busy)) continue;
            ++v.tries;
            v.on = p;
            v.body = body;
            v.busy = t + 30000;
            const uint32_t no = v.no;
            g_builds.push_back([w, no] { putVest(w, no); });
            continue;
        }
        if (t < v.look) continue;
        v.look = t + 200;
        bool there = true;
        for (const Entity& e : v.e) there = there && exists(e) && ENTITY::IS_ENTITY_ATTACHED(e);
        if (!there) { vestOff(w), v.tries = 0, v.again = t + 5000; continue; }  // the game has taken it away: another one
        const bool sees = ENTITY::IS_ENTITY_VISIBLE(p) != FALSE;  // who can't be seen wears nothing either
        v.seen = v.seen || sees;
        const bool show = sees || !v.seen;
        if (show == v.shown) continue;
        v.shown = show;
        for (const Entity& e : v.e) ENTITY::SET_ENTITY_VISIBLE(e, show);
    }
}
