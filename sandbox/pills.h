// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Pills: turning yourself into an animal, like Garry's Mod's Pill Pack. Included by menu.h, inside its namespace.
// The tab Player Model (outfit.h) uses the same way into a person's body, and the same way back.
//
// The player's control moves into an animal made on the spot; the character you were is hidden, kept under you, and comes back the same way.
// Follows game.cpp of the MIT-licensed Kerosene (addon\kit\KEROSENE-LICENSE), which worked this out. While you are an animal, Kerosene's own
// Animal Controls do the rest: R attacks, Space jumps or takes off, E calls.
Ped g_was, g_pill;  // who you were, and the animal
bool g_human = false;  // g_pill is a person's body (Player Model), not an animal
bool isPill() { return g_was.valid(); }
// ball.h: the other pill, with which you are a ball and no animal
bool rolling();
void ballStop();                                               // asks it to end: that happens in tick()
void ballMake();                                               // worker fiber
void ballOver(const char* why, bool touch = true, bool now_ = false);
bool ballHas(const Entity& e);                                 // it, or on it
bool notYourself() { return isPill() || rolling(); }
Ped g_hidden;  // the body that is put away
void hide(const Ped& p, bool h) {
    g_hidden = h ? p : Ped{};
    ENTITY::SET_ENTITY_VISIBLE(p, !h);
    ENTITY::SET_ENTITY_COLLISION(p, !h, !h, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, h);
    guardMe(p);
}
bool control(const Ped& p) {  // worker fiber
    vh::invoke<uint64_t>(0x0AB768C90340657Cull, PLAYER::GET_PLAYER_INDEX(), p, TRUE, FALSE, FALSE);  // CHANGE_PLAYER_PED
    for (int i = 0; i < 30 && !(me() == p); ++i) WAIT(50);
    return me() == p;
}
void move(const Ped& p, const Vector3& at, float heading) {
    ENTITY::SET_ENTITY_COORDS(p, at, FALSE, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(p, heading);
}
// While you are an animal the game's AI has the body you left, and gives it orders of its own (follow, wander). They go on after you are back in it, and it
// walks off with you. So they are taken away on the way in, and for a few seconds after that whenever it moves and nobody steers.
ULONGLONG g_backAt = 0;
uint8_t emoteNow();  // emotes.h
bool seated();       // seats.h
void noOrders(const Ped& p) {
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, TRUE, FALSE);
    g_backAt = GetTickCount64();
}
bool steering() {  // a key, or a pad's stick
    for (const int vk : {int('W'), int('A'), int('S'), int('D'), VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_SPACE, VK_SHIFT, VK_LBUTTON, VK_RBUTTON, int('E'), int('F')}) if (GetAsyncKeyState(vk) < 0) return true;
    return std::fabs(PAD::GET_CONTROL_NORMAL(0, Hash(joaat("INPUT_MOVE_LR")))) > .15f || std::fabs(PAD::GET_CONTROL_NORMAL(0, Hash(joaat("INPUT_MOVE_UD")))) > .15f;
}
void watchBack(ULONGLONG t) {  // every frame
    static ULONGLONG steered = 0, from = 0;
    static int times = 0;
    static ULONGLONG of = 0;
    if (!g_backAt || t - g_backAt > 6000) { g_backAt = 0; return; }
    if (of != g_backAt) of = g_backAt, times = 0, from = 0;
    const Ped p = me();
    if (steering()) steered = t;
    if (!exists(p) || isPill() || emoteNow() || seated() || t - steered < 700 || PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_FALLING(p) || PED::IS_PED_SWIMMING(p)) { from = 0; return; }
    const float go = TASK::GET_PED_DESIRED_MOVE_BLEND_RATIO(p);
    const bool walks = (std::isfinite(go) && go > .2f) || PED::IS_PED_USING_ANY_SCENARIO(p, TRUE);
    if (!walks) { from = 0; return; }
    if (!from) from = t;
    if (t - from < 350 || times >= 5) return;
    ++times;
    from = 0;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, TRUE, FALSE);
    logf("menu: back to yourself, and it walked by itself: stopped (%d)", times);
}
bool yourself(const char** why) {  // worker fiber
    const Ped cur = me();
    if (!isPill()) { *why = "You're yourself already"; return false; }
    if (!exists(g_was)) { g_was = g_pill = Ped{}; g_human = false; *why = "The game has already brought you back"; return false; }
    if (!(cur == g_was)) {
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(cur, FALSE);
        const float h = ENTITY::GET_ENTITY_HEADING(cur);
        hide(g_was, false);
        noOrders(g_was);
        move(g_was, at, h);
        if (!control(g_was)) {
            hide(g_was, true);
            *why = "The game won't let you change back this second: try again";
            return false;
        }
        noOrders(g_was);  // and what it was given meanwhile
        removeIt(cur, PERSON);
    }
    hide(g_was, false);
    g_was = g_pill = Ped{};
    g_human = false;
    return true;
}
// Into an animal (Pills) or into a person's body (Player Model, human). The way back is the same for both.
bool intoBody(uint64_t key, bool human, const char** why) {  // worker fiber. An empty *why: sandbox ended meanwhile, and there is nothing to say
    const Ped cur = me();
    const unsigned since = g_putAways;
    *why = "Get out of the vehicle first";
    if (PED::IS_PED_IN_ANY_VEHICLE(cur, TRUE, TRUE, TRUE)) return false;
    *why = "Not while you're down";
    if (ENTITY::IS_ENTITY_DEAD(cur)) return false;
    *why = human ? "The game wouldn't make that person here" : "The game wouldn't make that animal here";
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(cur, FALSE);
    const float h = ENTITY::GET_ENTITY_HEADING(cur);
    const char* detail = "the model didn't load";
    Entity np;
    MakingFor what("creature");
    const bool ok = loadModel(key) && !tooLate(since) && make(false, key, vec(at.x, at.y, at.z + .5f), h, &np, &detail) && exists(np);
    vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) {
        if (tooLate(since)) *why = "";
        logf("menu: %s %016llX: %s", human ? "body" : "pill", static_cast<unsigned long long>(key), detail);
        return false;
    }
    ENTITY::SET_ENTITY_VISIBLE(np, TRUE);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(np, TRUE, TRUE);
    if (counts::g_phase > counts::CHOOSING) {  // autosave was turned on while the model loaded: the story must not be saved as an animal
        removeIt(np, PERSON);
        *why = human ? "Not while autosave is on: a save made in another body might not load" : "Not while autosave is on: a save made as an animal might not load";
        return false;
    }
    if (tooLate(since)) {  // sandbox ended while it was made: the story never has you in another body, not for a frame
        drop(np, PERSON);
        *why = "";
        return false;
    }
    if (!control(np)) {
        removeIt(np, PERSON);
        *why = "The game won't let you change this second: try again";
        return false;
    }
    if (isPill() && !(cur == g_was)) removeIt(cur, PERSON);  // from one animal to the next
    else {
        g_was = cur;
        hide(cur, true);
    }
    g_pill = np;
    g_human = human;
    move(np, at, h);
    ENTITY::SET_ENTITY_VISIBLE(np, TRUE);
    logf("menu: %s %016llX", human ? "body" : "pill", static_cast<unsigned long long>(key));
    return true;
}
bool intoAnimal(uint64_t key, const char** why) { return intoBody(key, false, why); }  // worker fiber
bool inBody() { return isPill() && g_human; }  // in a person's body (Player Model)
// Every frame. True: you should be brought back (the animal died, or sandbox ended).
bool watchPill(bool on, ULONGLONG t) {
    static ULONGLONG follow = 0, dead = 0;
    if (!isPill()) return false;
    if (!exists(g_was)) {  // a save was loaded
        logf("menu: back to yourself: a save was loaded (%s)", g_human ? "a body" : "an animal");
        g_was = g_pill = Ped{};
        g_human = false;
        return false;
    }
    const Ped p = me();
    if (p == g_was) {  // the game took you back itself
        logf("menu: back to yourself: the game did it (%s)", g_human ? "a body" : "an animal");
        hide(g_was, false);
        noOrders(g_was);
        g_was = g_pill = Ped{};
        g_human = false;
        return false;
    }
    if (!exists(p)) return false;
    if (t >= follow) {  // the one you were stays near, so the game doesn't put them away
        follow = t + 1000;
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_was, vec(c.x, c.y, c.z - 25.f), TRUE, TRUE, FALSE, -1.f);
        if (ENTITY::IS_ENTITY_VISIBLE(g_was)) hide(g_was, true);
    }
    if (!ENTITY::IS_ENTITY_DEAD(p)) dead = 0;
    else if (!dead) dead = t;
    const bool back = !on || (dead && t - dead > 1500);
    static bool told = false;
    if (back && !told) logf("menu: back to yourself: %s (%s)", !on ? "sandbox ends" : "down", g_human ? "a body" : "an animal");
    told = back;
    return back;
}
