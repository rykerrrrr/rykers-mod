// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Ladders of a mounted map, the game side: laddercore.h says where you are on one, here you are held there. Included by mapents.h, inside namespace maplife.
//
// Walk into one or press E: W up, S down, Shift faster, Space jumps off backwards, E steps off beside it. As noclip (fly.h) you are held still and moved bit
// by bit, the keys kept from the game (INPUT_FLY); the hidden floor (walk.h) lets go of you meanwhile and is under you again before you are let go.
// Speeds, reach and clips: Rykers\ladders.txt, read again when it changes. GTA's own climbing needs GTA's own ladders, and the names of its clips aren't known
// (about 195,000 tried): once one is, it goes in that file. Until then the hands are led to the rungs (SET_IK_TARGET, unproven in the game).
namespace ladder {
struct Clip { uint32_t dict = 0, clip = 0; bool operator==(const Clip& o) const { return dict == o.dict && clip == o.clip; } };
struct Set {
    mladder::Cfg c;
    bool on = true, hands = true, feet = false;
    int hurt = 1;
    float rung = .25f, handUp = 1.5f, handOut = .3f, handSide = .2f, clipSpeed = 1;
    Clip up, down, hold;
} g_set;
const char kFile[] =
    "# Ladders on Source maps. Save this file and it counts at once, no restart. A line taken out: as it was made.\n"
    "on=1          # 0: no ladders\n"
    "# metres a second, and how much faster with Shift\nup=2.2\ndown=2.6\nfast=2\n"
    "# metres: how near for walking into it, for E, and from above\nreach=0.6\nuse_reach=1.2\ntop_reach=1.3\n"
    "look_down=20   # degrees down you look to get on from above\ngap=0.4        # metres you hang off a ladder brush\n"
    "step=0.6       # 0: smooth, 0.9: hand over hand\nhurt=1         # health lost at once that makes you let go, 0: never\n"
    "# the hands on the rungs (metres: rung to rung, over your feet, ahead, to the side)\nhands=1\nfeet=0\nrung=0.25\nhand_up=1.5\nhand_out=0.3\nhand_side=0.2\n"
    "# the game's own clips, if you know some: dictionary, a space, clip (names or 0x numbers)\nclip_up=\nclip_down=\nclip_hold=\nclip_speed=1\n";
void readSet(const std::string& s) {
    g_set = Set{};
    const auto name = [](const std::string& w) { return w.empty() ? 0u : w.compare(0, 2, "0x") ? uint32_t(joaat(w)) : uint32_t(strtoul(w.c_str(), nullptr, 16)); };
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find('\n', at), s.size());
        std::string l = s.substr(at, end - at);
        at = end + 1, l = l.substr(0, l.find('#'));
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = l.substr(0, eq), v = l.substr(eq + 1);
        while (!k.empty() && k.back() <= ' ') k.pop_back();
        const float f = float(atof(v.c_str()));
        const auto num = [&](const char* n, float* to, float lo, float hi) { if (k == n && std::isfinite(f)) *to = within(f, lo, hi); };
        const auto yes = [&](const char* n, bool* to) { if (k == n) *to = f != 0; };
        const auto clip = [&](const char* n, Clip* to) { char a[80], b[80]; if (k == n && sscanf_s(v.c_str(), "%79s %79s", a, unsigned(sizeof a), b, unsigned(sizeof b)) == 2) *to = {name(a), name(b)}; };
        num("up", &g_set.c.up, .2f, 12), num("down", &g_set.c.down, .2f, 12), num("fast", &g_set.c.fast, 1, 6), num("reach", &g_set.c.reach, .2f, 2), num("use_reach", &g_set.c.useReach, .2f, 3);
        num("top_reach", &g_set.c.topReach, .3f, 3), num("look_down", &g_set.c.lookDown, 0, 80), num("gap", &g_set.c.gap, .2f, 1), num("step", &g_set.c.step, 0, .9f);
        num("rung", &g_set.rung, .1f, 1), num("hand_up", &g_set.handUp, .5f, 2.2f), num("hand_out", &g_set.handOut, 0, 1), num("hand_side", &g_set.handSide, 0, .6f), num("clip_speed", &g_set.clipSpeed, .1f, 4);
        yes("on", &g_set.on), yes("hands", &g_set.hands), yes("feet", &g_set.feet);
        if (k == "hurt") g_set.hurt = int(f);
        clip("clip_up", &g_set.up), clip("clip_down", &g_set.down), clip("clip_hold", &g_set.hold);
    }
}
ULONGLONG g_lookAt = 0;
uint64_t g_stamp = 0;
bool lookSet(ULONGLONG t) {  // once a second. true: read anew
    if (t < g_lookAt) return false;
    g_lookAt = t + 1000;
    const std::wstring path = modsDir() + L"Rykers\\ladders.txt";
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
        if (FILE* f = file(L"Rykers\\ladders.txt", L"wb")) fputs(kFile, f), fclose(f);
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return false;
    }
    const uint64_t stamp = uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime;
    if (stamp == g_stamp) return false;
    FILE* f = file(L"Rykers\\ladders.txt", L"rb");
    if (!f) return false;
    std::string s(8192, 0);
    s.resize(fread(&s[0], 1, s.size(), f)), fclose(f);
    g_stamp = stamp, readSet(s);
    return true;
}

// ---- What you look like on it ----
struct Moves {
    Clip now;
    uint64_t asked = 0;  // the dictionary last asked for
    ULONGLONG at = 0;
    bool told = false, led = false;
    mcore::V hand[4];
    bool has = false;
    alignas(16) uint8_t block[2][0x200];
    int k = 0;
} g_m;
void stopClip(const Ped& p) { if (g_m.now.clip && exists(p)) TASK::STOP_ANIM_TASK(p, int(g_m.now.dict), int(g_m.now.clip), 4.f); g_m.now = Clip{}; }
bool playClip(const Ped& p, float moving, ULONGLONG t) {  // true: one plays. The block stays while it does (sitclips.h)
    const Clip c = moving > .05f ? g_set.up : moving < -.05f ? g_set.down.clip ? g_set.down : g_set.up : g_set.hold.clip ? g_set.hold : g_set.up;
    if (!c.clip) { if (g_m.now.clip) stopClip(p); return false; }
    if (c == g_m.now && (t - g_m.at < 500 || ENTITY::IS_ENTITY_PLAYING_ANIM(p, int(c.dict), int(c.clip), 1))) return true;
    if (!STREAMING::HAS_ANIM_DICT_LOADED(int(c.dict))) { if (g_m.asked != c.dict) g_m.asked = c.dict, STREAMING::REQUEST_ANIM_DICT(int(c.dict)); return g_m.now.clip != 0; }
    if (c == g_m.now && !g_m.told) g_m.told = true, logf("ladders: the clip %08X %08X stops by itself: started again and again", c.dict, c.clip);
    uint8_t* b = g_m.block[g_m.k ^= 1];
    const uint32_t forever = 0xFFFFFFFF, plays = 0x4000;
    const float one = 1.f;
    memset(b, 0, sizeof g_m.block[0]);
    memcpy(b + 8, &c.dict, 4), memcpy(b + 12, &c.clip, 4), memcpy(b + 0x18, &one, 4), memcpy(b + 0x1C, &g_set.clipSpeed, 4), memcpy(b + 0x28, &forever, 4), memcpy(b + 0x38, &plays, 4);
    TASK::PLAY_ENTITY_SCRIPTED_ANIM(p, Any(reinterpret_cast<uintptr_t>(b)));
    g_m.now = c, g_m.at = t;
    return true;
}
void leadHands(const Ped& p, mcore::V feet, mcore::V face, float s, float dt) {  // each to its own rungs, left and right by turns: a hand waits on its rung till you are past it
    if (!g_m.led) g_m.led = true, logf("ladders: leading the hands to the rungs (hands=0 in ladders.txt turns it off)");
    const mcore::V side = mcore::cross(face, mcore::v3(0, 0, 1));
    for (int i = 0; i < (g_set.feet ? 4 : 2); ++i) {
        const float up = i < 2 ? g_set.handUp : .1f, rung = (2 * std::round((s + up) / g_set.rung / 2 - .5f * float((i ^ i >> 1) & 1)) + float((i ^ i >> 1) & 1)) * g_set.rung;
        const mcore::V to = mcore::v3(0, 0, rung - s) + face * g_set.handOut + side * (i & 1 ? g_set.handSide : -g_set.handSide), by = to - g_m.hand[i];
        const float far_ = mcore::len(by), most = 2.5f * dt;  // off your feet, so a ladder that moves takes them along
        g_m.hand[i] = !g_m.has || far_ <= most ? to : g_m.hand[i] + by * (most / far_);
        PED::SET_IK_TARGET(p, 3 + i, Entity{}, 0, mfloor::toWorld(feet + g_m.hand[i]), 0, 60, 200);  // GUESS: 3 and 4 the arms, 5 and 6 the legs, a point of the world, as in GTA V
    }
    g_m.has = true;
}

// ---- You on it ----
mladder::Climber g_c;
struct You {
    const mlife::World* w = nullptr;  // whose ladders g_c.all are
    ULONGLONG findAt = 0;             // the map's moving parts need a moment to be where they are
    Ped p;
    bool held = false;                // frozen by us
    Vector3 at;
    int health = 0;
    uint32_t weapon = 0;              // both put away at the start, back in the hand after
    Gun gun = NO_GUN;
    ULONGLONG backAt = 0, fistAt = 0;
    bool eWas = true, spaceWas = true, hinted = false, tried = false;
    int rung = INT_MIN;               // the one last heard
} g_y;
bool holds() { return g_c.hanging(); }
bool busy() { return g_c.on(); }
void hint() {  // the first time ever
    if (g_y.hinted) return;
    g_y.hinted = true;
    if (FILE* f = file(L"Rykers\\ladders-seen.txt", L"rb")) return void(fclose(f));
    if (FILE* f = file(L"Rykers\\ladders-seen.txt", L"wb")) fputs("The hint for ladders was shown. Delete this file to see it again.\n", f), fclose(f);
    notify("Ladder: walk into it or press E. W up, S down, Shift faster, Space jumps off");
}
void grab(const Ped& p) {
    g_y.p = p, g_y.held = true, g_y.at = ENTITY::GET_ENTITY_COORDS(p, FALSE), g_y.health = ENTITY::GET_ENTITY_HEALTH(p), g_y.fistAt = 0, g_y.tried = false;
    if (!g_y.backAt) g_y.gun = g_gun, g_y.weapon = weaponNow();
    g_y.backAt = 0, g_m.has = false, g_y.rung = INT_MIN;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
}
void release(mcore::V kick, ULONGLONG t) {  // noclip took over, or a trip holds you: that stays as it is
    if (!g_y.held) return;
    g_y.held = false, g_y.backAt = t + 250;
    if (!exists(g_y.p)) return;
    stopClip(g_y.p);
    if (g_flying) return;
    ENTITY::SET_ENTITY_COLLISION(g_y.p, TRUE, TRUE, FALSE);
    if (places::g_land.on || maps::busy()) return;
    ENTITY::FREEZE_ENTITY_POSITION(g_y.p, FALSE);
    if (g_y.p == me() && mcore::len(kick) > .1f) ENTITY::SET_ENTITY_VELOCITY(g_y.p, vec(kick.x, kick.y, kick.z));
}
void handsBack(ULONGLONG t) {  // what was in them. First the game's gun: takeGun wants something to hold
    if (!g_y.backAt || t < g_y.backAt) return;
    const Ped p = me();
    const bool fits = p == g_y.p && exists(p) && !isDown();
    if (fits && g_y.weapon && g_y.weapon != kFist && !g_y.tried && weaponNow() == kFist) {
        g_y.tried = true, g_y.backAt = t + 300;
        return WEAPON::SET_CURRENT_PED_WEAPON(p, Hash(g_y.weapon), TRUE, 0, FALSE, FALSE, 0);
    }
    if (fits && g_y.gun != NO_GUN && g_gun == NO_GUN) takeGun(g_y.gun);
    g_y.backAt = 0, g_y.weapon = 0, g_y.gun = NO_GUN;
}
void off(bool loading) {  // the map goes
    const bool had = g_y.held;
    if (loading) g_y.held = false, g_y.backAt = 0; else release(mcore::V(), GetTickCount64());
    if (had) logf("ladders: off it, the map goes");
    g_c.forget(), g_y.w = nullptr, g_y.findAt = 0;
}
void tick(mlife::World& w, const mlife::You& y, bool held, ULONGLONG t) {
    const Ped p = me();
    if (lookSet(t) && g_y.w && !g_c.on()) g_y.w = nullptr;
    if (!g_set.on && !g_c.on()) return;
    if (!mfloor::here()) { g_y.findAt = 0; if (g_c.on()) g_c.letGo(w, "the floor went"), release(mcore::V(), t); return; }
    const mladder::Solid solid = [](mcore::V a, mcore::V b) {
        mcore::Hit h = mcore::ray(*mfloor::g_floor, a, b, mcore::BOTH);
        if (mfloor::g_parts) for (const auto& k : mfloor::g_parts->all) if (k->solid) { const mcore::Hit q = mcore::ray(*k, a, b, mcore::BOTH); if (q.any && (!h.any || q.t < h.t)) h = q; }
        return h;
    };
    if (!g_y.findAt) g_y.findAt = t + 400;
    if (g_y.w != &w) {
        if (t < g_y.findAt) return;
        LARGE_INTEGER q, a, b;
        QueryPerformanceFrequency(&q), QueryPerformanceCounter(&a);
        int flat = 0, shut = 0;
        g_c.forget(), g_c.all = mladder::find(w, solid, g_set.c, &flat), g_y.w = &w;
        for (const mladder::Ladder& l : g_c.all) shut += !l.top || l.drop >= 3.5f;
        QueryPerformanceCounter(&b);
        if (!g_c.all.empty() || flat) logf("ladders: %d to climb, %d with no floor at an end, %d flat sheets left out, %.1f ms", int(g_c.all.size()), shut, flat, double(b.QuadPart - a.QuadPart) * 1000 / double(q.QuadPart));
    }
    if (g_c.all.empty()) return;
    const bool was = g_c.on(), mine = held && !y.car && !g_flying && !seated() && !rolling() && exists(p) && !PED::IS_PED_RAGDOLL(p) && !PED::IS_PED_DEAD_OR_DYING(p, TRUE) && !places::g_land.on && !maps::busy() /* a trigger just took you elsewhere */ && !PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) && (!was || p == g_y.p);
    const bool keys = mine && gameInFront() && !g_open && !g_typing && !photoOn();
    const auto down = [&](int vk) { return keys && GetAsyncKeyState(vk) < 0; };
    mladder::In in;
    in.there = mine, in.may = keys, in.feet = y.feet, in.look = y.look, in.dt = y.dt;
    in.ahead = float(down('W')) - float(down('S')), in.aside = float(down('D')) - float(down('A')), in.fast = down(VK_SHIFT);
    if (keys && in.ahead == 0 && in.aside == 0) {  // a pad's stick. GUESS: forward is under 0, as in GTA V
        const float v = PAD::GET_CONTROL_NORMAL(0, Hash(joaat("INPUT_MOVE_UD")));
        if (std::isfinite(v) && std::fabs(v) > .25f && std::fabs(v) <= 1) in.ahead = -v;
    }
    const bool e = down('E'), space = down(VK_SPACE);
    in.use = e && !g_y.eWas && !g_held.e.valid() && ((!was && g_gun != NO_GUN) || w.lookedAt() < 0);  // a door or a button you look at comes first
    in.taken = [&p](mcore::V g) {  // a car over the spot: you'd be let go inside it
        const Vector3 at = mfloor::toWorld(g);
        const Hit h = fall::ray(at + vec(0, 0, 1.9f), at + vec(0, 0, .15f), p);
        return h.any && isCar(h.e);
    };
    in.jump = was && space && !g_y.spaceWas;
    g_y.eWas = e || !keys, g_y.spaceWas = space || !keys;
    if (was && mine) {
        const Vector3 is = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        const int health = ENTITY::GET_ENTITY_HEALTH(p);
        const char* why = finite(is) && size(is - g_y.at) > 3 ? "you were taken elsewhere" : g_set.hurt > 0 && health <= g_y.health - g_set.hurt ? "you were hurt" : nullptr;
        g_y.health = health;
        if (why) { g_c.letGo(w, why), release(mcore::V(), t); return void(logf("ladders: off it: %s", why)); }
    }
    if (g_c.state == mladder::LANDED) {  // walk.h lays the floor there by itself: let go once a ray meets it
        const Vector3 f = mfloor::toWorld(g_c.landAt());
        const Hit h = fall::ray(f + vec(0, 0, 1.f), f - vec(0, 0, .6f), p);
        in.ground = h.any && mfloor::piece(h.e) && std::fabs(h.at.z - f.z) < .15f;
    }
    const mladder::Do d = g_c.tick(w, solid, in, g_set.c);
    if (g_c.canGrab || d.started) hint();
    if (d.started) grab(p), logf("ladders: on %s %d", w.e[size_t(g_c.all[size_t(g_c.which)].ent)].cls.c_str(), w.e[size_t(g_c.all[size_t(g_c.which)].ent)].id);
    if (d.hold && g_y.held) {
        g_y.at = mfloor::toWorld(d.feet) + vec(0, 0, mfloor::hipOf(p));
        if (const int r = int(std::floor(g_c.s / g_set.rung / 2)); r != g_y.rung) {  // every second rung is heard; the first of them when you grab it
            if (g_c.state == mladder::ON) footsteps::play("ladder", r & 1, .6f, mfloor::toWorld(d.feet));
            g_y.rung = r;
        }
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, g_y.at, FALSE, FALSE, FALSE, 0);
        ENTITY::SET_ENTITY_HEADING(p, std::atan2(-d.face.x, d.face.y));
        takeGun(NO_GUN);
        if (t >= g_y.fistAt) { g_y.fistAt = t + 500; if (const uint32_t g = weaponNow(); g && g != kFist) WEAPON::SET_CURRENT_PED_WEAPON(p, kFist, TRUE, 0, FALSE, FALSE, 0); }
        for (const char* k : {"INPUT_ATTACK", "INPUT_ATTACK2", "INPUT_AIM", "INPUT_MELEE_ATTACK", "INPUT_ENTER"}) PAD::DISABLE_CONTROL_ACTION(0, Hash(joaat(k)), FALSE);  // for this frame
        if (g_c.state != mladder::LANDED && !playClip(p, g_c.moving, t) && g_set.hands && g_c.state == mladder::ON) leadHands(p, d.feet, d.face, g_c.s, y.dt);
    }
    if (d.ended) release(d.kick, t), logf("ladders: off it: %s", d.why);
}
}  // namespace ladder
