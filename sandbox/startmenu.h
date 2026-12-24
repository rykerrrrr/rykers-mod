// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Straight into sandbox: after a load, once it is plain play and the player walks or looks around, a 3 second notice, then sandbox. No key, no question. Included by sandbox.cpp after menu.h.
//
// * (or View on a pad) during the notice: the story, for this session. It goes in through pickedSandbox (sandbox.cpp): the yes * would ask for, then press() as ever, so
// the same checks, copy, lock and messages; no other way past the lock. The keys, the mouse and the pad stay the game's all the time.
// Nothing may be lost: by itself only when the player had the controls for less than 30 s since the load, or the game saved less than 30 s ago. Else one line
// says that * switches, and * asks as ever. Once a session, also after Insert. A cutscene, a mission sign, stars, F4 and so on only make it wait.
// There is no proven "in a mission" command: a mission's people near you (poptype.h scriptsOwn) are taken as one, a guess.
namespace startmenu {
enum Step { WAIT, COUNT, DONE };  // DONE: not again this session
const wchar_t* const kMark = L"RYKERS_START_SEEN";  // in this process only. 1: done. 0: the add-on ran before (Insert), so how long the player has played isn't known
constexpr ULONGLONG kPlain = 1000, kCount = 3000, kHint = 5000, kPausedMs = 400;
constexpr float kWalk = 1, kTurn = .07f, kSteps = 30;  // walked this far (m), or the view turned this much (radians: 4 degrees) with so many steps of the mouse
constexpr int kTilt = 11000;                        // a pad's stick: a worn one leans a little by itself
constexpr WORD kView = 0x20;                        // XInput's Back, View on the pad. GUESS: in the game it only changes the camera
constexpr ULONGLONG kFree = 30000;  // with the controls for so long since the load, or so long after a save: something would be lost
Step g_step = WAIT;
int g_timer = 0;  // the game's: GUESS that the pause menu stops it. Only trusted once it was seen to move
ULONGLONG g_timerAt = 0;
bool g_timerMoves = false;
bool paused(ULONGLONG t) { return g_timerMoves && t - g_timerAt > kPausedMs; }
struct Seen {
    bool told = false, goes = false, fresh = false;  // told: how to get to sandbox. goes: the body gets along. fresh: the story was saved just now, read twice a second
    bool loading = false, unknown = false, acted = false, mission = false, pad = false;  // unknown: played for who knows how long. acted: walked or looked around since the load. pad: with a pad
    ULONGLONG at = 0, played = 0, plainSince = 0, countAt = 0, missionAt = 0, sixmAt = 0, freshAt = 0, steerAt = 0, lookAt = 0;
    int saves = 0;  // SandboxInfo::seen when the player last had the controls: a loading screen without the save folder being touched is a respawn, no load
    Vector3 body{}, view{};
    float way = 0, steps = 0;
    WORD buttons = 0;
    const char* sixm = nullptr;  // why SixM keeps sandbox off, read once a second
} g;

// ---- When sandbox can't start ----------------------------------------------------------------------------------------------------------
// SixM in free roam hides the story's saves from the pause menu's Load Game, and that is our way back (sixmsandbox SAFETY.md). Read only: its
// mode.txt ("free|story <process> [up]", this game's own) or else start-mode.txt, as SixM itself decides at start (story.rs at_start, build 192).
const char* sixmWhy() {
    std::wstring dir;
    if (!GetModuleHandleW(L"sixm.dll")) return nullptr;
    wchar_t l[600];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", l, 600);
    if (!n || n >= 600) return "SixM's mode isn't known";
    dir = std::wstring(l) + L"\\larp\\mods-data\\sixm";
    auto read = [&](const wchar_t* name) {
        char b[80] = "";
        FILE* f = nullptr;
        if (!_wfopen_s(&f, (dir + L"\\" + name).c_str(), L"rb") && f) b[fread(b, 1, sizeof b - 1, f)] = 0, fclose(f);
        return std::string(b);
    };
    const std::string own = read(L"mode.txt"), chosen = read(L"start-mode.txt");
    char word[16] = "", pick[16] = "";
    unsigned pid = 0;
    const int got = sscanf(own.c_str(), "%15s %u", word, &pid);
    std::string mode = got == 2 && pid == GetCurrentProcessId() ? word : sscanf(chosen.c_str(), "%15s", pick) == 1 ? pick : got >= 1 ? word : "";
    if (mode == "story") return nullptr;
    return mode == "free" ? "SixM is in free roam" : "SixM's mode isn't known";
}
const char* blockedWhy(ULONGLONG t) {
    if (!findSaves()) return "needs a full restart of the game";
    if (!g.sixmAt || t - g.sixmAt > 1000) g.sixm = sixmWhy(), g.sixmAt = t;
    return g.sixm;
}

// ---- Plain play, and who moves ----------------------------------------------------------------------------------------------------------
HMODULE vhMod() { const HMODULE m = GetModuleHandleW(L"ViceHook.dll"); return m ? m : GetModuleHandleW(nullptr); }
BOOL padNow(VhPad* p) { static const auto f = reinterpret_cast<BOOL (*)(VhPad*)>(GetProcAddress(vhMod(), "getPadState")); return f && f(p); }
bool deciding() { return g_step == COUNT; }  // sixmjoin waits while this is true before it hosts or joins
void finish(const char* why) {
    logf("start: %s", why);
    g_step = DONE;
    SetEnvironmentVariableW(kMark, L"1");
}
void say(const char* head) {  // and how to get to sandbox later
    char m[200];
    g.told = true;
    if (g_key == 2) snprintf(m, sizeof m, "%sF4 > Addons > Sandbox switches to sandbox", head);
    else snprintf(m, sizeof m, "%s%s switches to sandbox", head, g_key == 1 ? "* on the number pad" : starkey::text());
    notify(m);
}
// Plain play, as far as can be told. game: what the game itself does; player: what the player does (F4, clean mode, another program in front, the pause
// menu). Both null: plain play.
struct Why { const char *game = nullptr, *player = nullptr; };
const char* const kLock = "the save lock isn't at story";  // the player went another way (* or F4 > Switch To Sandbox), or friends: that says what it does itself
const char* const kFriends = "playing with friends";
const char *const kWanted = "wanted", *const kMission = "a mission sign";  // the player has the controls all the same
bool friends() { return menu::countsTogether() || menu::countsGuest() || menu::coop::holds(); }  // they got there by choice
Why plain(const SandboxInfo& i, uint32_t st, ULONGLONG t, bool loading) {
    Why w;
    const Ped me = PLAYER::PLAYER_PED_ID();
    const bool still = paused(t);  // then the camera and fades are the pause menu's, not the story's
    if (i.state != SANDBOX_STORY || i.busy || counts::g_phase != counts::OFF) w.game = kLock;
    else if (friends()) w.game = kFriends;
    else if (loading) w.game = "a loading screen";
    else if (!ENTITY::DOES_ENTITY_EXIST(me) || ENTITY::IS_ENTITY_DEAD(me) || PED::IS_PED_DEAD_OR_DYING(me, TRUE) || menu::isDown()) w.game = "down";
    else if (vh::invoke<int>(0xF6740262543ACD06ull, PLAYER::GET_PLAYER_INDEX()) > 0) w.game = kWanted;  // GET_PLAYER_WANTED_LEVEL takes the player's number, not the ped (as crowd.h:225; natives.h says Entity)
    else if (g.mission) w.game = kMission;
    else if (still) {}
    else if (CAM::IS_SCREEN_FADED_OUT() || CAM::IS_SCREEN_FADING_OUT() || CAM::IS_SCREEN_FADING_IN() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) w.game = "a fade";
    else if (!CAM::IS_GAMEPLAY_CAM_RENDERING()) w.game = "another camera";
    if (st & KEROSENE_STATE_MENU_OPEN) w.player = "the F4 menu";
    else if (st & KEROSENE_STATE_CLEAN_MODE) w.player = "clean mode";
    else if (!gameInFront()) w.player = "another program in front";
    else if (still) w.player = "paused";
    else if (g_ask != NOTHING && t < g_askUntil) w.player = "* asked";
    return w;
}
void watchMission(const SandboxInfo& i, ULONGLONG t) {  // GUESS: a mission's people near you. Logged, so the first try shows how often
    if (t - g.missionAt < 500 || i.state != SANDBOX_STORY) return;
    g.missionAt = t;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!ENTITY::DOES_ENTITY_EXIST(me)) return;
    const Vector3 a = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    bool seen = false;
    menu::scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(me, buf, -1); }, [&](const Entity& e) {
        if (seen || e == me || !ENTITY::DOES_ENTITY_EXIST(e) || !menu::scriptsOwn(e)) return;
        const Vector3 b = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        seen = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) < 60.f * 60.f;
    });
    if (seen && !g.mission) logf("start: mission sign (a mission's person within 60 m)");
    g.mission = seen;
}
// The player walks or looks around by their own hands: a key or a stick, and the body or the view goes with it. So a camera that drifts, a body the game puts
// somewhere or controls that are still locked don't count.
bool hands(ULONGLONG t, ULONGLONG dt) {
    float mx = 0, my = 0;
    if (menu::findInput() && menu::g_input.moved) menu::g_input.moved(&mx, &my);
    VhPad p{};
    const bool on = padNow(&p) != FALSE;
    const auto leans = [&](SHORT x, SHORT y) { return on && (std::abs(int(x)) > kTilt || std::abs(int(y)) > kTilt); };
    const bool left = leans(p.thumbLX, p.thumbLY), right = leans(p.thumbRX, p.thumbRY);
    const Vector3 a = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE), r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float dx = a.x - g.body.x, dy = a.y - g.body.y, step = std::sqrt(dx * dx + dy * dy);
    g.body = a;
    g.goes = step > .0003f * float(dt) && step < 5;  // whatever moves it: a pad or a key we can't see is play too
    if (left || menu::steering()) {
        if (t - g.steerAt > 700) g.way = 0;
        else if (step < .5f) g.way += step;  // farther in one frame: put there
        g.steerAt = t;
    }
    if (right || mx != 0 || my != 0) {
        if (t - g.lookAt > 700) g.steps = 0, g.view = r;  // the first steps may be from the loading screen
        else g.steps += std::fabs(mx) + std::fabs(my) + (right ? 10.f : 0.f);
        g.lookAt = t;
    }
    const bool walks = g.steerAt == t && g.way >= kWalk;
    const bool looks = g.lookAt == t && g.steps >= kSteps && std::fabs(std::remainder(r.z - g.view.z, 6.2831853f)) + std::fabs(r.x - g.view.x) >= kTurn;
    if (walks || looks) g.pad = left || right;
    return walks || looks;
}

// ---- Every tick (sandbox.cpp, before menu::tick) --------------------------------------------------------------------------------------
void notice(ULONGLONG left) {
    float mx, my, wide = 16.f / 9;
    if (menu::g_input.mouse) menu::g_input.mouse(&mx, &my, &wide);
    const float w = (g.pad ? 1.f : .7f) / std::max(wide, 1.f), x = .5f - w / 2;
    char l[80], k[80];
    snprintf(l, sizeof l, "Sandbox starts in %d", int((left + 999) / 1000));
    snprintf(k, sizeof k, "%s stays in your story", g.pad ? "The View button" : starkey::text());
    drawRect(x, .74f, w, g.pad ? .132f : .1f, menu::thin(menu::kBack, 0xE8));
    drawRect(x, .74f, w, .004f, menu::kSand);
    drawText(l, .5f, .755f, .034f, menu::kText, 1);
    drawText(k, .5f, .802f, .022f, menu::kText, 1);
    if (g.pad) drawText("It needs a keyboard and mouse: a controller can't open its menu yet", .5f, .834f, .02f, menu::kSand, 1);
}
bool stay() {  // * or View during the notice. False: there is none, * does what it does
    static ULONGLONG at = 0;
    const ULONGLONG t = GetTickCount64();
    if (g_step != COUNT) return at && t - at < 1500;  // pressed twice or three times to be sure: that's no yes to sandbox
    at = t;
    finish("the player stays in the story");
    say("You stay in your story. ");
    return true;
}
void tick(const SandboxInfo& i, uint32_t st, ULONGLONG t) {
    const int timer = MISC::GET_GAME_TIMER();
    if (timer != g_timer) g_timerMoves = g_timerMoves || g_timerAt, g_timer = timer, g_timerAt = t;
    if (!g_timerAt) g_timerAt = t;
    if (g_step == DONE) return;
    const ULONGLONG dt = g.at ? std::min<ULONGLONG>(t - g.at, 1000) : 0;
    g.at = t;
    const bool loading = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE;
    if (!loading && g.loading && i.seen != g.saves) {
        g.played = 0, g.acted = g.unknown = false;
        logf("start: a load");
    }
    g.loading = loading;
    watchMission(i, t);
    const Why w = plain(i, st, t, loading);
    if (w.game == kLock || w.game == kFriends) return finish(w.game);
    bool moves = false;
    if (!w.player && (!w.game || w.game == kWanted || w.game == kMission)) {  // the player has the controls
        g.saves = i.seen;
        moves = hands(t, dt);
        g.acted |= moves;
        if (g.acted || g.goes) g.played += dt;  // before that they stood still: nothing to lose
    }
    if (w.game || w.player) {
        if (g_step == COUNT) logf("start: the count stops: %s", w.game ? w.game : w.player);
        g_step = WAIT, g.plainSince = 0;
        if (w.game == kMission && !w.player && g.played >= kFree && !g.told && !blockedWhy(t)) say("Rykers Mod is in. ");  // the sign is a guess and may stay for long: not a word would look broken
        return;
    }
    if (!g.plainSince) g.plainSince = t;
    if (g_step == COUNT) {
        VhPad p{};
        const WORD b = padNow(&p) ? p.buttons : 0, hit = WORD(b & ~g.buttons);
        g.buttons = b;
        if (hit & kView) return void(stay());
        if (t - g.countAt < kCount) return notice(kCount - (t - g.countAt));
        finish("into sandbox");
        return pickedSandbox();
    }
    const ULONGLONG most = kFree - kCount;  // it is still true when the count ends
    const bool late = g.unknown || g.played >= most;
    if (late && t - g.freshAt > 500) {
        const auto now_ = [&](int s) { return s >= 0 && ULONGLONG(s) * 1000 < most; };
        g.freshAt = t, g.fresh = now_(i.sinceSave) && now_(lastSave(i));
        g.saves = now().seen;  // our own look at the folder is no load
    }
    if (late && !g.fresh) {
        if (t - g.plainSince < kHint) return;  // a mission that just ended: the game may be about to save
        finish("not by itself: something would be lost");
        if (!g.told && !blockedWhy(t)) say("Rykers Mod is in. ");
        return;
    }
    if (t - g.plainSince < kPlain || !moves) return;
    if (const char* why = blockedWhy(t)) {
        char m[200];
        snprintf(m, sizeof m, "Sandbox can't start, you're in your story: %s", why);
        notify(m);
        return finish(why);
    }
    if (i.seen && storySaved() < 0) {  // the story has only just begun: there would be no save to go back to. seen: our look counts as one, and the lock has to know that the GAME uses the folder
        finish("not by itself: no save yet");
        if (!g.told) say("Rykers Mod is in. ");
        return;
    }
    logf("start: the count begins, %.1f s with the controls since the load, the last save %d s ago", double(g.played) / 1000, i.sinceSave);
    g_step = COUNT, g.countAt = t;
    VhPad p{};
    g.buttons = padNow(&p) ? p.buttons : 0;
    notice(kCount);
}
void begin() {  // the add-on starts (and after Insert)
    menu::readStartIn();
    g = Seen{}, g_step = WAIT;
    wchar_t was[4] = L"";
    GetEnvironmentVariableW(kMark, was, 4);
    const SandboxInfo i = now();
    g.unknown = was[0] == L'0', g.saves = i.seen;
    if (!was[0]) SetEnvironmentVariableW(kMark, L"0");
    if (was[0] == L'1' || !menu::g_startIn || i.state != SANDBOX_STORY) g_step = DONE;  // the lock outlives a reload of the add-ons: sandbox is on, or on its way
}
}  // namespace startmenu
