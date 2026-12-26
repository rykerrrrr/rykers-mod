// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Quick Respawn (Options, on by default): in sandbox you never die for the game. Included by menu.h after coop.h, inside its namespace.
//
// When the player dies, the game loads the whole world anew: 20 to 25 seconds (seen in ViceHook.log). With friends who may hurt each other that
// would be every other minute. So while this is on, the game never sees less than half of your health, and what you really have is counted here: what the game
// takes off is taken off ours, at the same size. When ours is gone you go limp, get up again after 3 seconds a little way off (beside where you fell, when you
// play alone), and nothing can hurt you for 3 more. Friends see you as down meanwhile.
// Your full health is never set: the game keeps it within limits of its own (5000 became 200, log) and spreads it over parts, so going up and back
// need not end where it began, and that is in a story's save. So one blow may take the half below what is shown. Against bigger ones:
//  - what a friend deals is counted here, the game only deals a scratch of it (lifeBlow);
//  - a mark asks the game to leave a person 5 health instead of killing them. Read in the program: only dealing damage looks at it, and the game wipes it by
//    itself at every update of that person, so it is set every frame and nothing of it stays. Not known: whether that covers every blow within a frame.
// What kills all the same (some finishing blows look past the mark) is the game's way, and the log says which it was.
// Only in sandbox proper: with autosave on, in the story, and as an animal (pills.h has its own way) everything is the game's.
constexpr int kLeft = 6;       // at most this much, and alive: the mark held
constexpr int kScratch = 5;    // what the game itself deals of a friend's blow
constexpr ULONGLONG kDownFor = 3000, kSafeFor = 3000;
struct Life {
    Ped on;
    int most = 0, was = 0, first = 0;  // full health, the game's own; what it was left at a frame ago; what it was before the first change
    float left = 0, had = 0;           // of yours; and a frame ago
    bool placing = false, shield = false, checked = false, dead = false;
    int looks = 0;  // frames it wasn't kept
    ULONGLONG since = 0, downAt = 0, safeTill = 0, knockAt = 0, upAsked = 0;  // upAsked: when getUp() found you limp and let you get up first
} g_life;
// What a body still has of ours while it couldn't be given back: a loading screen hides it, but the game may keep the same body, and a story must never go on with
// somebody nothing can hurt. It is paid back as soon as a body is there again, whatever is on by then; outlives a reload of the add-on (an environment variable, as with pills).
struct Owed { bool shield = false; } g_owed;
struct { int who = -1; ULONGLONG at = 0; } g_blow;  // which friend hit you last
int g_downs = 0;
bool lifeKept() { return g_life.on.valid(); }
bool isDown() { return g_life.downAt != 0; }
void blowFrom(int who) { g_blow.who = who, g_blow.at = GetTickCount64(); }
bool lifeHeal(int parts) {  // items.h. True: it was done here
    if (!lifeKept()) return false;
    if (!isDown()) g_life.left = std::min(float(g_life.most), g_life.left + g_life.most * parts / 100.f);
    return true;
}
bool lifeFull() {  // laid.h
    if (lifeKept()) return g_life.left >= g_life.most - .5f;
    const Ped p = me();
    return ENTITY::GET_ENTITY_HEALTH(p) >= ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
}
int lifeBlow(int much) {  // hurt.h: a friend's blow. What the game is to deal of it; the rest is counted here, so no blow of theirs can kill
    if (!lifeKept() || !g_life.checked || isDown()) return much;
    static ULONGLONG at = 0;  // a frame that hung lets many in at once: one scratch a moment, and none when nothing is left
    const ULONGLONG t = GetTickCount64();
    const int rest = g_life.left < 1 || t - at < 15 ? much : std::max(0, much - kScratch);
    if (rest < much) at = t;
    if (rest) g_life.left -= rest - armorTakes(float(rest), float(g_life.most));
    return much - rest;
}
int lifeShown() { return g_life.most - int(g_life.most / 2 * (1 - within(g_life.left / std::max(1, g_life.most), 0, 1))); }  // to the game: from half to full
void showHealth(int now) {
    Life& s = g_life;
    int want = lifeShown();
    if (!s.checked) want -= std::abs(want - 3 - s.first) > 1 ? 3 : 6;  // something else than it was: that it is kept shows that setting it works
    if (want != s.was || std::abs(want - now) > 1) ENTITY::SET_ENTITY_HEALTH(s.on, want, Entity{}, FALSE, FALSE);
    s.was = want;
}
void shield(bool on) {
    if (g_life.shield == on) return;
    g_life.shield = on;
    g_owed.shield = on;  // taken off again: nothing is owed, and a new body is left alone
    guardMe(g_life.on);
}
void giveLifeBack(bool touch) {  // the player is as the game had them
    Life& s = g_life;
    if (touch && s.on.valid() && exists(s.on)) {
        shield(false);
        if (!PED::IS_PED_DEAD_OR_DYING(s.on, TRUE)) ENTITY::SET_ENTITY_HEALTH(s.on, std::max(s.most / 4, int(s.left)), Entity{}, FALSE, FALSE);
        g_owed = Owed{};
    }
    s = Life{};
}
bool placeUp(const Ped& p, const Vector3& fell, Vector3* to);  // places.h
void payBack(const Ped& p) {  // what giveLifeBack(false) left
    g_owed = Owed{};
    if (isPill()) return;
    guardMe(p);
    logf("life: after a loading screen: you can be hurt again");
}
void lifeUnloading() {  // the add-on goes: nothing of it stays on the player
    const Ped p = me();
    if (exists(p)) giveLifeBack(true);
    for (const Ped& q : {g_still, g_stillOwed}) if (q.valid() && exists(q)) ENTITY::FREEZE_ENTITY_POSITION(q, FALSE);  // being put somewhere, and the fiber that would let go dies with us
    g_still = g_stillOwed = Ped{};
    SetEnvironmentVariableA("RYKERS_SANDBOX_LIFE", g_owed.shield ? "1" : nullptr);
}
void lifeReloaded() {
    char b[24] = "";
    const DWORD n = GetEnvironmentVariableA("RYKERS_SANDBOX_LIFE", b, sizeof b);
    SetEnvironmentVariableA("RYKERS_SANDBOX_LIFE", nullptr);
    if (n) g_owed.shield = true;
}
void getUp() {  // worker fiber
    const Ped p = me();
    if (!isDown() || !(p == g_life.on) || !exists(p)) { g_life.placing = false; return; }
    if (PED::IS_PED_RAGDOLL(p) && (!g_life.upAsked || GetTickCount64() - g_life.upAsked < 6000)) {  // never cleared at once nor put somewhere while limp (bodies.h): the gentle clear,
        if (!g_life.upAsked) g_life.upAsked = GetTickCount64(), TASK::CLEAR_PED_TASKS(p, FALSE, FALSE);  // up when the knock is over, and asked again the next frame. After 6 s: as before
        g_life.placing = false;
        return;
    }
    const Vector3 fell = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    Vector3 to = fell;
    if (!(racing() && !g_mine.done) && !placeUp(p, fell, &to)) {  // a race puts you back at its last checkpoint by itself; at a map at sea it is places.h
        const float way = float(GetTickCount64() % 628) / 100, off = friends() ? 45.f : 12.f;  // with friends not right in front of them again
        Vector3 n;
        float h = 0;
        for (int k = 0; k < 6; ++k) {
            const Vector3 from = fell + ahead(way + k * 1.05f) * off;
            alignas(16) float out[4] = {};
            if (PATHFIND::GET_SAFE_COORD_FOR_PED(from, TRUE, reinterpret_cast<Any>(out), 16) && std::isfinite(out[0] + out[1] + out[2]) && size(vec(out[0], out[1], out[2]) - from) < 30 && std::fabs(out[2] - fell.z) < 8) {
                to = vec(out[0], out[1], out[2] + 1.f);
                break;
            }
            if (roadPoint(from, &n, &h) && flat(n - fell) < 90 && std::fabs(n.z - fell.z) < 40) {  // also out of the water, and from under the ground
                to = n + vec(0, 0, 1.f);
                break;
            }
        }
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, TRUE);  // out of the seat as well
        holdStill(p, true);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, to, FALSE, FALSE, TRUE, 0);
        for (int k = 0; k < 80 && exists(p); ++k) {
            STREAMING::REQUEST_COLLISION_AT_COORD(to);
            WAIT(100);
            if (k > 3 && ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p)) break;
        }
        holdStill(p, false);
    }
    if (!(p == g_life.on)) return;
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX());
    PED::CLEAR_PED_BLOOD_DAMAGE(p);
    FIRE::STOP_ENTITY_FIRE(p, TRUE, TRUE);
    g_life.left = g_life.had = float(g_life.most);
    g_life.downAt = g_life.upAsked = 0;
    g_life.placing = false;
    g_life.safeTill = GetTickCount64() + kSafeFor;
    logf("life: up again, %.0f m from there", size(to - fell));
}
void goDown(ULONGLONG t, int blow) {
    Life& s = g_life;
    s.downAt = t;
    s.knockAt = s.upAsked = 0;
    s.left = s.had = float(s.most);
    shield(true);
    endPhoto("down");
    stopEmote();
    standUp();
    land();
    const bool friend_ = g_blow.who >= 0 && t - g_blow.at < 4000 && g_net.peers[g_blow.who].in;
    if (++g_downs <= 40) logf("life: down (the last blow took %d of %d), %s", blow, s.most, friend_ ? "by a friend" : "not by a friend");
    notify(friend_ ? (nameOf(g_blow.who) + " got you").c_str() : "You're down. Up again in a moment");
    g_blow.who = -1;
}
void lifeTick(bool on, bool loading, bool clean, ULONGLONG t) {
    Life& s = g_life;
    const Ped p = me();
    if (loading) g_quickFails = false;  // tried again after it
    if (loading || !exists(p)) return giveLifeBack(false);  // the world is made anew, and you with it
    guardTick();
    if (!s.on.valid() && g_owed.shield) payBack(p);
    if (g_stillOwed.valid() && exists(g_stillOwed)) {
        if (!(g_still == g_stillOwed)) ENTITY::FREEZE_ENTITY_POSITION(g_stillOwed, FALSE);
        g_stillOwed = Ped{};
    }
    if (s.on.valid() && !(s.on == p)) giveLifeBack(true);   // an animal now, or the other of the two
    if (!on || !g_quick || g_quickFails || counts::g_phase != counts::OFF || notYourself()) return giveLifeBack(true);
    const int now = ENTITY::GET_ENTITY_HEALTH(p), most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    if (s.shield) guardMe(p), _UNNAMED::_0x3AC3AA15CAAC2F42(p);  // said again: anything else may have taken it off
    if (!s.on.valid()) {
        if (PED::IS_PED_DEAD_OR_DYING(p, TRUE) || !ENTITY::GET_ENTITY_CAN_BE_DAMAGED(p)) return;  // dead already, or something else watches over you
        if (now <= 0 || most < 40) return;
        s = Life{};
        s.on = p, s.most = most, s.first = now, s.left = s.had = float(std::min(now, most)), s.since = t;
        _UNNAMED::_0x3AC3AA15CAAC2F42(p);
        showHealth(now);
        return;
    }
    static int said = 0, held = 0;
    if (PED::IS_PED_DEAD_OR_DYING(p, TRUE)) {  // it was too much at once
        if (!s.dead) logf("life: died all the same (%d to %d of %d), the mark didn't hold: the game starts over by itself", s.was, now, most);
        s.dead = true;
        return;
    }
    if (most != s.most && (isDown() || s.safeTill) && most >= 40) s.most = most, s.left = s.had = float(most);  // down, or safe for a moment: that goes on
    if (most != s.most) return giveLifeBack(true);  // another body, or the game changed how much you can have: from the start, and never left invincible
    const int off = s.was - now;
    if (!s.checked) {
        if (std::abs(off) <= 1) {
            s.checked = true;
            if (said++ < 3) logf("life: watched over, full health %d, shown from %d", s.most, s.most - s.most / 2);
        } else if (++s.looks >= 25 && t - s.since > 1000) {  // not after one long frame
            g_quickFails = true;
            static bool told = false;
            if (!told) told = true, notify("Quick Respawn doesn't work just now: when you die, the game starts over its own way");
            logf("life: the game doesn't keep the health it is given (%d, not %d of %d): no quick respawn", now, s.was, s.most);
            return giveLifeBack(true);
        }
    }
    if (isDown()) {
        showHealth(now);
        if (t >= s.knockAt && !s.placing && !s.upAsked && !PED::IS_PED_RAGDOLL(p) && !PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE)) s.knockAt = t + 900, knock(p);
        if (!s.placing && t - s.downAt >= kDownFor) s.placing = true, g_builds.push_back(getUp);
        if (!clean) {
            char m[40];
            const ULONGLONG gone = t - s.downAt;
            snprintf(m, sizeof m, gone < kDownFor ? "Down. Up again in %d" : "Getting up...", int((kDownFor - std::min(gone, kDownFor) + 999) / 1000));
            drawText(m, .5f, .42f, .034f, kText, 1);
        }
        return;
    }
    if (s.safeTill) {
        if (t < s.safeTill) return showHealth(now);
        s.safeTill = 0;
    }
    shield(false);
    _UNNAMED::_0x3AC3AA15CAAC2F42(p);  // the mark, for this frame
    const bool fatal = now <= kLeft && off > 1;  // more than there was: the game would have killed you
    if (fatal && held++ < 5) logf("life: one blow took %d of %d, and the game left you %d: the mark held", off, s.was, now);
    if (fatal) s.left = 0;
    else if (off > 1 && s.checked) s.left -= off - armorTakes(float(off), float(s.most));
    else if (off < -1 && s.checked) s.left = now >= s.most - 1 ? float(s.most) : std::min(float(s.most), s.left - off);  // the game heals you slowly
    const int blow = int(s.had - s.left);
    s.had = s.left;
    if (s.left < 1) return goDown(t, blow);
    if (std::abs(off) > 1 || s.was != lifeShown()) showHealth(now);  // 1 alone adds up by itself, and may only be how the game rounds
}
