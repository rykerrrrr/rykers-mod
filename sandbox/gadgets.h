// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Buttons, emitters, trails and cameras. Included by tools.h, after the things with a job.
const uint64_t kButtons[] = {0x994BDFF73F7B101Full, 0x21620702FA2FF558ull, 0x845DB80F23DED2DCull};
constexpr uint64_t kEmitter = 0xF75F3355C3059751ull, kCamera = 0x070995E13AB33A1Eull;

// ---- Emitter: what flies out of it is only drawn, so it costs the game nothing and each computer makes its own ----
struct Bit { Vector3 p, v; ULONGLONG born; int life; uint8_t kind; uint32_t color; };
std::vector<Bit> g_bits;
float dice() {  // 0 to 1
    static uint32_t s = 0x9E3779B9u;
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return float(s % 10000) / 10000.f;
}
void emit(Device& d) {
    const Vector3 u = axesOf(d.e).u, at = outOf(d.e, vec(0, 0, 0)) + u * .25f;
    if (size(at - g_view.eye) > 70) return;
    d.height += within(d.s[1], 1, 60) * g_step;  // how many are due
    const int kind = int(within(d.s[0], 0, 4));
    for (; d.height >= 1; d.height -= 1) {
        if (g_bits.size() >= 260) continue;
        Bit b;
        b.p = at;
        b.v = (u + vec(dice() - .5f, dice() - .5f, dice() - .5f) * (kind == 2 ? 1.1f : .6f)) * (within(d.s[2], .5f, 20) * (.7f + .6f * dice()));
        b.born = GetTickCount64();
        b.life = kind == 0 ? 700 : kind == 2 ? 3500 : 1600;
        b.kind = uint8_t(kind);
        static const uint32_t party[] = {0xFF5252FFu, 0xFFD23CFFu, 0x53D769FFu, 0x3C9CFFFFu, 0xC56CFFFFu, 0xFF7AC0FFu};
        b.color = kind == 0 ? 0xFFC060FFu : kind == 1 ? 0xFF7A20FFu : kind == 2 ? party[int(dice() * 5.99f)] : kind == 3 ? 0x7FC8FFFFu : 0xFFFFFFFFu;
        g_bits.push_back(b);
    }
    const float flick = 1 + .2f * std::sin(float(GetTickCount64() % 100000) / 70.f);
    if (kind == 0) glowLight(at, 255, 190, 100, 5, 3 * flick);
    else if (kind == 1) glowLight(at, 255, 130, 40, 8, 6 * flick);
    else if (kind == 4) glowLight(at, 255, 255, 255, 6, 4);
}
void bitsTick(ULONGLONG t) {
    g_bits.erase(std::remove_if(g_bits.begin(), g_bits.end(), [&](const Bit& b) { return t - b.born > ULONGLONG(b.life); }), g_bits.end());
    for (Bit& b : g_bits) {
        const float old = float(t - b.born) / float(b.life), far_ = std::max(1.f, size(b.p - g_view.eye));
        b.v.z += (b.kind == 1 ? 2.f : b.kind == 4 ? .8f : b.kind == 2 ? -3.f : -9.8f) * g_step;
        if (b.kind != 3) b.v = b.v * (1 - within((b.kind == 2 ? 2.2f : .8f) * g_step, 0, .5f));
        b.p = b.p + b.v * g_step;
        if (b.kind == 4) { shineAt(b.p, .3f, .8f * (1 - old)); continue; }
        const Vector3 line[2] = {b.p - b.v * (b.kind == 2 ? .004f : .022f), b.p};
        stroke(line, 2, within((b.kind == 1 ? .07f * (1 - old * .6f) : .03f) / far_, .0015f, .03f), (b.color & 0xFFFFFF00u) | uint32_t(255 * (1 - old)));
    }
}

// ---- Trail: where a thing has been ----
struct Trail { std::vector<std::pair<Vector3, ULONGLONG>> p; ULONGLONG seen = 0; };
std::unordered_map<uint64_t, Trail> g_trails;
void trail(Device& d, ULONGLONG t) {
    Trail& l = g_trails[d.e.a];
    l.seen = t;
    const Vector3 at = outOf(d.e, vec(0, 0, 0));
    if (!l.p.empty() && size(at - l.p.back().first) > 30) l.p.clear();  // it was put somewhere else
    if (l.p.empty() || size(at - l.p.back().first) > .25f) l.p.push_back({at, t});
    const float lasts = within(d.s[3], .5f, 12) * 1000;
    size_t old = 0;
    while (old < l.p.size() && (float(t - l.p[old].second) > lasts || l.p.size() - old > 90)) ++old;
    l.p.erase(l.p.begin(), l.p.begin() + old);
    if (size(at - g_view.eye) > 150) return;
    const uint32_t color = uint32_t(within(d.s[0], 0, 255)) << 24 | uint32_t(within(d.s[1], 0, 255)) << 16 | uint32_t(within(d.s[2], 0, 255)) << 8;
    for (size_t i = 0; i < l.p.size() && g_dots < 2600; ++i) {
        const Vector3 line[2] = {l.p[i].first, i + 1 < l.p.size() ? l.p[i + 1].first : at};
        const float f = 1 - float(t - l.p[i].second) / lasts;
        stroke(line, 2, within(.02f * within(d.s[4], 1, 10) / std::max(1.f, size(line[0] - g_view.eye)), .0015f, .03f), color | uint32_t(220 * within(f, .05f, 1)));
    }
}

// ---- Camera: its key shows what it sees, only to you ----
Entity g_through;
int g_lens = 0;
void viewOursAway();  // effects.h: its camera makes way for any other
void lookAway() {
    viewOursAway();
    g_through = Entity{};
    if (!g_lens) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(g_lens, TRUE);
    g_lens = 0;
}
void sizeCamOver(const char* why);  // sizecam.h
void lookThrough(const Entity& e) {
    lookAway();
    sizeCamOver("a camera was put on");
    const int c = CAM::CREATE_CAMERA(Hash(joaat("DEFAULT_SCRIPTED_CAMERA")), FALSE);
    if (c <= 0) return notify("The game wouldn't make that camera");
    g_lens = c;
    g_through = e;
    CAM::SET_CAM_ACTIVE(c, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
}
void cameraTick() {
    if (!g_lens) return;
    const Device* const d = device(g_through);
    if (!d || !exists(g_through) || PED::IS_PED_DEAD_OR_DYING(me(), TRUE)) return lookAway();
    const Axes ax = axesOf(g_through);
    CAM::SET_CAM_COORD(g_lens, outOf(g_through, vec(0, 0, 0)) + ax.f * .3f, TRUE);
    CAM::SET_CAM_ROT(g_lens, angles(ax), 2, TRUE);
    CAM::SET_CAM_FOV(g_lens, within(d->s[0], 10, 110));
}

// ---- Button: E presses a key of the number pad, also a friend's E ----
Entity g_pressing;
void pressFar(const Entity& e, bool anew, uint8_t what = 0);  // things.h: on a friend's
Entity buttonAhead() {  // one within reach that you look at
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    Entity best;
    float most = .9f;
    auto see = [&](const Entity& e) {
        if (!exists(e)) return;
        const Vector3 p = outOf(e, vec(0, 0, 0));
        const float d = size(p - at) < 2.4f * reach() ? dot(unit(p - g_view.eye), g_view.dir) : 0;
        if (d > most) most = d, best = e;
    };
    for (const Device& d : g_devices) if (d.job == J_BUTTON) see(d.e);
    friendsButtons(see);
    return best;
}
void besideE() {  // E is ours here, with a gun out too: or the game would also get into the car beside it
    g_inputMode = g_inputMode == INPUT_SANDBOX ? INPUT_BESIDE : g_inputMode == INPUT_GUN ? INPUT_HOLD : g_inputMode;
}
bool buttonsTick(bool may, bool eHit, ULONGLONG t) {  // true: E is the button's
    static Entity ahead;
    static ULONGLONG look = 0;
    if (!may || g_open || notYourself() || g_paused || holding()) { g_pressing = ahead = Entity{}; return false; }
    if (t >= look) look = t + 100, ahead = buttonAhead();
    if (g_pressing.valid() && (GetAsyncKeyState('E') >= 0 || !exists(g_pressing))) g_pressing = Entity{};
    if (!g_pressing.valid() && (!ahead.valid() || !exists(ahead))) return false;
    besideE();
    if (!g_pressing.valid()) drawText("E: press the button", .5f, .86f, .022f, kText, 1);
    if (eHit) g_pressing = ahead;
    if (g_pressing.valid()) {
        if (Device* const d = device(g_pressing)) {
            d->fuse = t + 80;
            if (eHit) d->on = !d->on;
        } else pressFar(g_pressing, eHit);
    }
    return true;
}
void buttonKeys(ULONGLONG t) {  // before the others are asked for their keys
    buttonsUp();
    for (Device& d : g_devices) {
        if (d.job != J_BUTTON) continue;
        d.dir = d.flag ? d.on : t < d.fuse;
        if (d.dir) buttonDown(d.plus);
    }
}
void buttonLook(const Device& d) {
    const Sizes s = sizesOf(keyOf(d.e));
    const Vector3 at = outOf(d.e, vec((s.lo.x + s.hi.x) / 2, (s.lo.y + s.hi.y) / 2, s.hi.z + .02f));
    if (size(at - g_view.eye) > 40) return;
    shineAt(at, d.dir ? .35f : .16f, d.dir ? 1.f : .5f);
    if (d.dir) glowLight(at, 90, 255, 120, 2.5f, 3);
}
void rocketsOver();  // turret.h
void gadgetsOver() {
    lookAway();
    rocketsOver();
    g_bits.clear();
    g_trails.clear();
    g_pressing = Entity{};
    buttonsUp();
}

// ---- Pulley: four clicks ----
Vector3 g_wheels[2];
int g_wheelCount = 0;
void pulley(const Hit& h) {
    if (!h.any) return notify("Click on something first");
    if (!g_pick.any) {
        if (!h.e.valid() || !mayTie(h.e) || theirs(h.e)) return notify(h.e.valid() ? notThat(h.e).c_str() : "Start with the thing that hangs on the rope");
        g_pick = Pick{true, h.e, into(h.e, h.at), axesOf(h.e).in(h.normal)};
        g_wheelCount = 0;
        return;
    }
    if (g_wheelCount < 2) { g_wheels[g_wheelCount++] = h.at + h.normal * .05f; return; }
    if (!exists(g_pick.e)) { g_pick = Pick{}; return notify("The first one is gone"); }
    if (!h.e.valid()) return notify("The other end needs a thing too");
    if (!mayTie(h.e)) return notify(notThat(h.e).c_str());
    if (rootOf(h.e) == rootOf(g_pick.e)) return notify("That's the same thing twice");
    Link l;
    l.kind = L_PULLEY;
    l.a = g_pick.e, l.la = g_pick.spot;
    l.b = h.e, l.lb = into(h.e, h.at);
    l.line = g_wheels[0], l.lineB = g_wheels[1];
    l.len = size(outOf(l.a, l.la) - l.line) + size(h.at - l.lineB);
    l.color = 0x55585EFFu;
    g_pick = Pick{};
    for (const Entity& e : {l.a, l.b}) if (!has(g_frozen, e) && !isPed(e)) PHYSICS::ACTIVATE_PHYSICS(e);
    if (tie(l, "Pulley")) notify("Tied: when one goes down, the other goes up");
}
