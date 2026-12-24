// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The gravity gun. Included by guns.h after the physics gun, whose way of holding it uses, so that friends and shared things work the same.
// Right pulls what you aim at towards you until you hold it in front of you, and right again sets it down. Left shoots away what you hold, or shoves what you aim at.
struct Pull { Entity e; ULONGLONG since = 0; } g_pull;
struct Shot { Entity e; Vector3 v; ULONGLONG from = 0, to = 0; } g_shot;  // held for a moment longer, so that a friend's game hears how fast it left
constexpr float kPullFar = 35.f, kShotSpeed = 34.f;
Entity graspable(const Hit& h, bool say_) {
    if (!h.any || !exists(h.e)) return Entity{};
    const int who = friendAt(h.e);
    if (who >= 0) {
        const std::string no = noCarry(who);
        if (no.empty()) return h.e;
        if (say_) notify(no.c_str());
        return Entity{};
    }
    const Entity e = rootOf(h.e);
    if (!(mayTouch(e) || mayLend(e)) || !(mayTouch(h.e) || mayLend(h.e))) {
        if (say_) notify(theirs(e) ? "Your double only copies you: that's not a thing to hold" : kNotThat), sayRefused("gravity weapon", h);
        return Entity{};
    }
    if (isCar(e) && PED::IS_PED_IN_VEHICLE(me(), e, FALSE, FALSE, FALSE)) return Entity{};
    return e;
}
void grasp(const Entity& e, ULONGLONG t) {  // by its middle
    const bool body_ = isPed(e);
    g_held = Held{};
    g_held.e = e;
    g_held.ped = body_;
    const Sizes s = sizesOf(keyOf(e));
    g_held.spot = body_ ? vec(0, 0, 0) : (s.lo + s.hi) * .5f;
    g_held.far_ = within(1.6f + size(s.hi - s.lo) * .5f, 1.8f, 7.f) * reach();
    g_held.yaw = g_view.yaw;
    g_held.since = t;
    if (friendAt(e) < 0) freeze(e, false);
    if (body_) knock(e), g_held.knocked = t;
    g_held.last = outOf(e, g_held.spot);
    g_held.want = axesOf(e);
}
void shoot(const Entity& e, ULONGLONG t, bool held) {
    if (!held) grasp(e, t);
    const float heavy = weightOf(e);
    g_shot = {e, g_view.dir * (heavy > 900 ? kShotSpeed * .55f : kShotSpeed) + vec(0, 0, 1.5f), t + (!held && (theirs(e) || friendAt(e) >= 0) ? 250u : 0u), 0};
    g_shot.to = g_shot.from + 110;
    shineAt(g_held.last, 3.f, 1.f);
    glowLight(g_held.last, 255, 170, 60, 9.f, 12.f);
}
void gravityGun(bool leftHit, bool rightHit, bool rHit, ULONGLONG t) {
    if (holding() && !exists(g_held.e)) g_held = Held{};
    if (g_shot.e.valid()) {
        if (!holding() || !(g_held.e == g_shot.e) || t >= g_shot.to) {
            g_shot = Shot{};
            g_pull = Pull{};
            letGo();
            return;
        }
        if (t >= g_shot.from) body(g_held.e)->v = g_shot.v;
        g_inputMode = INPUT_HOLD;
        return;
    }
    if (holding()) {
        if (leftHit) return shoot(g_held.e, t, true);
        if (rightHit) {
            body(g_held.e)->v = vec(0, 0, 0);
            return letGo();
        }
        hold(t);
        return;
    }
    // A loose thing of a map gets something to take hold of a moment after you aim at it (maploose.h): so a press counts a little longer than one frame
    static ULONGLONG tillPush = 0, tillPull = 0;
    if (leftHit) tillPush = t + 500, tillPull = 0;
    if (rightHit) tillPull = t + 1200, tillPush = 0;
    if (tillPush || tillPull) {
        const Hit h = aim(kPullFar);
        const Entity e = graspable(h, true);
        const bool push = tillPush != 0;
        if (exists(e)) {
            tillPush = tillPull = 0;
            if (push) return shoot(e, t, false);
            g_pull = {e, t};
        } else if (exists(h.e) || !mapHere()) tillPush = tillPull = 0;  // no: it was said why
        else if (t >= std::max(tillPush, tillPull) || (!push && GetAsyncKeyState(VK_RBUTTON) >= 0 && t + 1000 >= tillPull)) tillPush = tillPull = 0, sayRefused("gravity weapon", h);
        if (push) return;
    }
    if (g_pull.e.valid()) {  // it comes while the button is down
        if (GetAsyncKeyState(VK_RBUTTON) >= 0 || !exists(g_pull.e) || t - g_pull.since > 6000) g_pull = Pull{};
        else {
            grasp(g_pull.e, t);
            g_pull = Pull{};
            return hold(t);
        }
    }
    if (rHit) thaw(t);
}
