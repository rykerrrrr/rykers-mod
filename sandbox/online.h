// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The online guard's side in Sandbox.asi (guard.h decides, door.h is what it closes). Included by sandbox.cpp behind menu.h.
//
// Every frame, before anything else of the mod: is the guard open? Only then does the rest run. When it closes:
//   for a moment (something can't be seen): nothing of the mod runs and no command reaches the game; the keys and the mouse are the game's.
//   OFF: once, everything the mod made or switched on is put away, as when the add-ons are reloaded with Insert (menu::unloading and what goes with it:
//   things, people, cars, ropes, friends' figures, clock, weather, wanted level, camera, noclip, sound, the connection to friends, Vodka's draw bridge).
//   Then the door shuts for good, and one message says why. The save lock isn't opened: if sandbox was on, the game goes on saving in the throwaway copy.
// SandboxInput.dll holds the same lock and outlives Insert: whoever closes first closes both, and neither can open the other.
#pragma once
namespace online {
guard::Latch g_latch(60000);  // a minute for the first look; the game is loaded when the add-ons are
guard::Eyes g_eyes;
guard::Facts g_facts;
bool g_began = false, g_putAway = false;
ULONGLONG g_showUntil = 0;

// What only the game's own scripts can be asked. In the versions we know the answers never change, so any other one is somebody else's session, or a game we don't know
guard::Fact aloneNow() {
    constexpr uint64_t kOnlineScript = 0x9616ACA1D6EF9966ull, kHost = 0x19F9E54A7C32665Eull, kActive = 0x968C1ECA47202CF2ull;  // NETWORK_GET_THIS_SCRIPT_IS_NETWORK_SCRIPT, NETWORK_IS_HOST_OF_THIS_SCRIPT, NETWORK_IS_PLAYER_ACTIVE
    for (const uint64_t id : {kOnlineScript, kHost, kActive}) if (!nativeExists(id)) return guard::NOT_YET;
    const door::Through through;
    if (vh::invoke<int>(kOnlineScript) & 0xFF) return guard::BAD;
    for (int i = 1; i < 32; ++i) if (vh::invoke<int>(kActive, i) & 0xFF) return guard::BAD;
    return (vh::invoke<int>(kHost) & 0xFF) && (vh::invoke<int>(kActive, 0) & 0xFF) ? guard::GOOD : guard::NOT_YET;  // these two are always yes here: a no means the question didn't get through
}
int look(ULONGLONG t) {
    static ULONGLONG next = 0;
    static guard::AskFn ask = nullptr;
    static guard::CloseFn close = nullptr;
    if (g_latch.state() == guard::OFF) return guard::OFF;
    if (!ask || !close) {
        const HMODULE m = GetModuleHandleW(L"SandboxInput.dll");
        ask = m ? reinterpret_cast<guard::AskFn>(GetProcAddress(m, "RykersGuard")) : nullptr;
        close = m ? reinterpret_cast<guard::CloseFn>(GetProcAddress(m, "RykersGuardClose")) : nullptr;
    }
    const int theirs = ask ? ask(0) : -1;
    if (!ask || !close) g_latch.close(guard::NO_FILE);
    if (theirs == guard::OFF) g_latch.close(ask(1));
    if (t >= next || theirs == guard::CHECKING) {
        next = t + 250;
        g_eyes.look(reinterpret_cast<uint64_t>(getGameBase()), &g_facts);
        g_facts.alone = g_facts.build == guard::GOOD && g_facts.program == guard::GOOD ? aloneNow() : guard::NOT_YET;  // a program we don't know isn't asked anything
        if (theirs == guard::CHECKING && g_facts.wall == guard::GOOD) g_facts.wall = guard::NOT_YET;  // SandboxInput.dll isn't sure yet, or not any more
        g_latch.step(g_facts, t);
    }
    if (g_latch.state() == guard::OFF && close) close(g_latch.why());
    return g_latch.state();
}
bool open() { return door::g_open; }
void sweep() {  // whatever is still there of all the mod made, whichever tool it was: nothing stays behind. Not the body you are in
    menu::g_unloadingNow = true;
    int n = 0;
    const auto away = [&](const Entity& e) { if (menu::exists(e) && !(e == menu::me()) && menu::removeIt(e, ENTITY::IS_ENTITY_A_PED(e) ? menu::PERSON : ENTITY::IS_ENTITY_A_VEHICLE(e) ? menu::CAR : menu::PROP)) ++n; };
    for (const Entity& e : std::vector<Entity>(menu::g_things)) away(e);
    for (const auto& k : std::unordered_map<uint64_t, menu::Known>(menu::g_weMade)) away(k.second.e);
    logf("guard: %d more things of ours taken away", n);
}
void putAway() {  // as kerosene_addon_shutdown, which then has nothing left to do
    if (g_putAway) return;
    g_putAway = true;
    if (g_began) menu::sixm::bye(), counts::stop(), menu::gamesongs::over(), menu::gameSetsOver(), menu::unloading();
    if (g_began && g_latch.state() == guard::OFF) sweep();
    sounds::stop(), stations::stop(), coopsave::wait();
}
// OFF while standing on a map (or just back from one): you are where you were again, held still because the ground there isn't loaded yet. Letting you go is
// owed, and after OFF no later start of the add-on would do it (that never opens). So only this goes on, 12 s at most: is the ground there? Then let go
void letDown(ULONGLONG t, bool atOnce) {
    if (!g_began || !menu::places::g_land.on) return;
    SetEnvironmentVariableA("RYKERS_SANDBOX_LAND", nullptr);
    const door::Through through;
    if (atOnce) menu::places::g_land.since = t - 60000;
    menu::places::landing(t);
    if (!menu::places::g_land.on) logf("guard: you stand on the ground again");
}
void begin() {  // the first time it is open: what used to be at the end of kerosene_addon_init
    g_began = true;
    menu::readLists();
    menu::addons::load();  // after the lists: an addon only names what they offer
    menu::readSeen();
    menu::readFriends();
    menu::readRagdollKey();
    menu::reloaded();
    g_wasState = now().state;  // the lock outlives a reload of the add-ons
    startmenu::begin();  // straight into sandbox; its option is in the Q menu, Options
    counts::start();
    logf("ready: %s, state %d", g_saves.now ? "the save lock is there" : "SandboxSaves.dll isn't loaded (it needs a full restart of the game)", g_wasState);
}
const char* say() { return g_latch.state() == guard::OFF ? guard::words(g_latch.why()) : "Rykers Mod is still looking at the game, one moment"; }
// Once a frame. False: nothing of the mod may run in this one
bool tick(ULONGLONG t) {
    const int is = look(t);
    if (is == guard::OPEN) {
        if (!door::g_open) logf("guard: open%s", g_began ? " again" : "");
        door::g_open = true, g_putAway = false;
        if (!g_began) begin();
        return true;
    }
    if (is == guard::OFF && !g_putAway) {
        logf("guard: OFF until the game is started again: %s (version %d, code %d, wall %d, alone %d)", guard::name(g_latch.why()), g_facts.build, g_facts.program, g_facts.wall, g_facts.alone);
        {
            const door::Through through;  // one last time, and only if it was open before: nothing was made otherwise, and nothing is asked of the game then
            if (!g_began) door::g_open = false;
            putAway();
        }
        door::g_open = false;
        g_showUntil = t + 25000;
        snprintf(g_last, sizeof g_last, "%s", say());
        g_api->notify(g_api->context, "Rykers Mod is off. The reason is on the screen, and in F4 > Addons > Sandbox");
        logf("says: %s", say());
        if (now().state != SANDBOX_STORY) logf("guard: the save lock stays shut: the story's saves are out of reach until the game is started again");
    } else if (door::g_open) {
        logf("guard: closed for now: something can't be seen (version %d, code %d, wall %d, alone %d)", g_facts.build, g_facts.program, g_facts.wall, g_facts.alone);
        door::g_open = false;
        if (menu::g_input.mode) menu::g_input.mode(INPUT_OFF);
    }
    if (is == guard::OFF) letDown(t, false);
    if (is == guard::OFF && t < g_showUntil) {  // drawn by ViceHook over the picture: no command of the game
        constexpr float w = .5f, size = .024f, step = .031f;
        const std::vector<std::string> l = menu::wrapped(say(), size, w - .03f);
        const float h = step * float(l.size()) + .018f, x = .5f - w / 2, y = .1f;
        drawRect(x, y, w, h, menu::thin(menu::kBack, 0xF0));
        drawRect(x, y, .004f, h, menu::kSand);
        for (size_t k = 0; k < l.size(); ++k) drawText(l[k].c_str(), x + .016f, y + .009f + step * float(k), size, menu::kText, 0);
    }
    return false;
}
void shutdown() {  // Insert, or the game closes
    door::g_open = g_latch.wasOpen() && !g_putAway;  // also in a moment in which it was closed: what we made mustn't stay
    putAway();
    door::g_open = false;
    if (g_latch.state() == guard::OFF) letDown(GetTickCount64(), true);
}
}  // namespace online
void menu::straggler(const Entity& e) {  // the worker was in the middle of making it when the guard closed
    if (online::g_latch.state() != guard::OFF) return;  // only for a moment: it is on the lists, and sweep() finds it if it comes to that
    const door::Through through;
    g_unloadingNow = true;
    removeIt(e, ENTITY::IS_ENTITY_A_PED(e) ? PERSON : ENTITY::IS_ENTITY_A_VEHICLE(e) ? CAR : PROP);
}
