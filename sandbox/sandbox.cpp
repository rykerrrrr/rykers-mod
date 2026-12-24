// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Sandbox: a Kerosene addon. The * key switches between the story and a sandbox in which nothing counts.
//
// Steps 1 and 2 of docs\SANDBOX.md: the switch, and the spawn menu on Q (menu.h). SandboxSaves.dll (saves.cpp) does the part that matters, keeping the story's saves
// out of the game's reach, and goes on doing it whatever happens here. This file is the * key, the questions and the sign.
//
// In:   * asks, * again: the DLL copies and locks the saves, and only if that is proven to work sandbox is on.
// Back: * asks, * again: the player loads a story save. When that load was seen beyond doubt (watchLoad), and the save the game read is
//       one of the story's byte for byte, the lock opens by itself; when in doubt it asks. Closing the game always leads back as well.
// The box "Autosave: Story Goes On" in the spawn menu (counts.h): sandbox with the real saves in use. Off whenever sandbox starts.
#define NOMINMAX
#include "net.h"  // before windows.h
RYKERS_PUBLIC_MARK  // public.h
extern "C" __declspec(dllexport) const char kRykersCoopSoon[] = "RYKERS_COOP_SOON";
#include "guard.h"
#include <windows.h>
#include <mmsystem.h>
#include <psapi.h>
#include <shlobj.h>
#include <mfapi.h>  // mystation.h
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propsys.h>
#include <wctype.h>
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#include "kerosene_addon.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <list>
#include <map>
#include <set>
#include <tuple>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "main.h"
#include "door.h"  // before natives.h: every command of the game goes through it, and it is shut unless the online guard is open
#include "natives.h"
#include "input.h"
#include "saves.h"
#include "copyplace.h"
namespace { std::wstring storyFolder(); }  // below
#include "coopsave.h"
#include "vodka_draw_bridge.h"  // meshdraw.h: Vodka draws props of mounted games
#include "hl2core.h"  // hl2props.h, and how a dupe names a mounted game's prop

namespace {
const KeroseneApiV1* g_api = nullptr;
constexpr ULONGLONG kAskMs = 12000;  // how long a question waits for the second press

void logf(const char* fmt, ...) {
    char b[500];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_api->log(g_api->context, KEROSENE_LOG_INFO, b);
}
#include "worker.h"
#include "playkeys.h"
#include "sounds.h"
#include "stations.h"
char g_last[240] = "nothing yet", g_long[240] = "";
ULONGLONG g_longUntil = 0;
void notify(const char* s) {
    snprintf(g_last, sizeof g_last, "%s", playkeys::said(s));
    logf("says: %s", s);
    const size_t n = strlen(s);
    if (n > 76) snprintf(g_long, sizeof g_long, "%s", s), g_longUntil = GetTickCount64() + 3000 + n * 55;  // Kerosene's own runs out of its box there, and ends after 119 letters
    else
        g_api->notify(g_api->context, playkeys::said(s));
    sounds::forWords(s);
}
void notifyOnce(const char* s) {  // a key that has nothing to do: said for the first press, not for each one. Again after another word, or 20 s without it
    static ULONGLONG at = 0;
    const ULONGLONG t = GetTickCount64();
    const bool said = at && t - at < 20000 && !strcmp(g_last, playkeys::said(s));
    at = t;
    if (!said) notify(s);
}

// ---- The save lock --------------------------------------------------------------------------------------------------------
struct Saves {
    int (*go)(int) = nullptr;
    int (*loaded)() = nullptr;
    void (*now)(SandboxInfo*) = nullptr;
    int (*story)(wchar_t*, int) = nullptr;  // not in an older lock
} g_saves;
bool findSaves() {
    if (g_saves.now) return true;
    const HMODULE m = GetModuleHandleW(L"SandboxSaves.dll");
    if (!m) return false;
    Saves s;
    s.go = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "SandboxGo"));
    s.loaded = reinterpret_cast<int (*)()>(GetProcAddress(m, "SandboxLoaded"));
    s.now = reinterpret_cast<void (*)(SandboxInfo*)>(GetProcAddress(m, "SandboxNow"));
    if (!s.go || !s.loaded || !s.now) return false;
    s.story = reinterpret_cast<int (*)(wchar_t*, int)>(GetProcAddress(m, "SandboxStory"));
    g_saves = s;
    return true;
}
SandboxInfo now() {
    SandboxInfo i{};
    if (findSaves()) g_saves.now(&i);
    return i;
}

// The story's save folder, as the lock has it: Vodka can keep it in more than one place (saves.cpp, dataDir). An older lock knows only the usual one. "": not known
std::wstring storyFolder() {
    wchar_t e[1024];
    if (findSaves() && g_saves.story) {
        const int n = g_saves.story(e, 1024);
        return n > 0 && n < 1024 ? std::wstring(e, n) : std::wstring();
    }
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", e, 1024);
    return n && n < 400 ? std::wstring(e, n) + L"\\larp\\data\\7952987A\\saves" : std::wstring();
}
// The lock's own words, in the player's. An older lock watches only the usual folder: where another launcher keeps the saves, sandbox can never start
const char* lockSays(const SandboxInfo& i) {
    return strncmp(i.said, "the game's saves weren't seen", 29) ? i.said
           : g_saves.story ? "the game hasn't used your saves yet, so they can't be locked. Load your story, then try again"
                           : "it can't start: your saves aren't in Vodka's usual folder, and this version can only lock that one. You stay in your story, which saves as ever";
}

// Seconds since the newest save of the story itself (its folders SARC...): what sinceSave says is any write below saves, and the game also keeps its own notes there
// ("Player..."; seen: written at a load, two hours after the last autosave). Names and times only. -1: there is no save at all.
int storySaved() {
    const std::wstring root = storyFolder();
    if (root.empty()) return -1;
    ULONGLONG best = 0, is = 0;
    const auto look = [&](const auto& self, const std::wstring& at, int deep) -> void {  // <player>\<id>\SARC0015~...\v12
        WIN32_FIND_DATAW f;
        const HANDLE h = FindFirstFileW((at + (deep == 2 ? L"\\SARC*" : deep == 3 ? L"\\v*" : L"\\*")).c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.' || wcschr(f.cFileName, L'.')) continue;  // v13.new: being written
            if (deep < 3) self(self, at + L"\\" + f.cFileName, deep + 1);
            else best = std::max(best, ULONGLONG(f.ftLastWriteTime.dwHighDateTime) << 32 | f.ftLastWriteTime.dwLowDateTime);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    };
    look(look, root, 0);
    if (!best) return -1;
    FILETIME c;
    GetSystemTimeAsFileTime(&c);
    is = ULONGLONG(c.dwHighDateTime) << 32 | c.dwLowDateTime;
    return is > best ? int(std::min<ULONGLONG>((is - best) / 10000000, 1u << 30)) : 0;
}
int lastSave(const SandboxInfo& i) {  // seconds since the game saved the story, -1: not since it was started
    if (i.sinceSave < 0) return -1;
    const int s = storySaved();
    FILETIME from, x, y, z, c;
    GetSystemTimeAsFileTime(&c);
    if (s < 0 || !GetProcessTimes(GetCurrentProcess(), &from, &x, &y, &z)) return -1;
    const auto n = [](const FILETIME& f) { return ULONGLONG(f.dwHighDateTime) << 32 | f.dwLowDateTime; };
    return ULONGLONG(s) > (n(c) - n(from)) / 10000000 ? -1 : std::max(i.sinceSave, s);
}

#include "starkey.h"

// ---- The switch -----------------------------------------------------------------------------------------------------------
enum Ask { NOTHING, ASK_IN, ASK_BACK, ASK_LOADED };
Ask g_ask = NOTHING;
ULONGLONG g_askUntil = 0;
bool g_loadSeen = false;      // since the way back was asked for
ULONGLONG g_remindAt = 0;
int g_wasState = SANDBOX_STORY;
bool g_sign = true;
bool g_going = false;         // the lock was asked for, and no other state than the story was seen since
bool g_backing = false;       // the way back was asked for with the key, and what came of it wasn't seen yet
ULONGLONG g_onAt = 0;         // since when sandbox is on: the sign says a little more at first

void ask(Ask what, const char* s) {
    g_ask = what;
    g_askUntil = GetTickCount64() + kAskMs;
    notify(s);
}
bool answered(Ask what) {
    const bool yes = g_ask == what && GetTickCount64() < g_askUntil;
    if (yes) g_ask = NOTHING;
    return yes;
}
const char* notNow() {  // why sandbox can't begin now; null: it can
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!ENTITY::DOES_ENTITY_EXIST(me) || DLC::GET_IS_LOADING_SCREEN_ACTIVE()) return "Sandbox: not while the game is loading";
    if (!CAM::IS_GAMEPLAY_CAM_RENDERING()) return "Sandbox: not during a cutscene";
    if (ENTITY::IS_ENTITY_DEAD(me)) return "Sandbox: not while you're down";
    return nullptr;
}
#include "counts.h"
void goIn() {
    const SandboxInfo i = now();
    if (i.state != SANDBOX_STORY || i.busy) return notify("Sandbox: already switching, one moment");
    if (const char* why = notNow()) { g_ask = NOTHING; return notify(why); }
    if (!answered(ASK_IN)) {
        char ago[60] = "Your last save is kept.", msg[230];
        const int since = lastSave(i);
        if (since >= 120) snprintf(ago, sizeof ago, "The game last saved %d minutes ago.", since / 60);
        else if (since >= 0) snprintf(ago, sizeof ago, "The game just saved.");
        snprintf(msg, sizeof msg, "Switch to sandbox? %s Anything after that save is lost, so not in a mission. Press %s again for yes", ago, starkey::text());
        return ask(ASK_IN, msg);
    }
    g_going = g_saves.go(SANDBOX_GO_IN) != 0;
    notify(g_going ? "Sandbox: putting your story saves out of reach..." : "Sandbox: not now, try again in a moment");
}
void goBack() {
    if (!answered(ASK_BACK)) return ask(ASK_BACK, "Back to your story? What you did in sandbox is thrown away. Press * again for yes");
    g_loadSeen = false;
    g_backing = g_saves.go(SANDBOX_GO_BACK) != 0;
    notify(g_backing ? "Sandbox: getting your story saves ready..." : "Sandbox: not now, try again in a moment");
}
bool g_sure = false;  // a load was seen beyond doubt, but the DLL was still busy: tried again as soon as it has time
void confirmLoad(bool sure = false) {  // sure: the load itself was seen
    if (!g_loadSeen) return notify("Load your story first: pause menu, Load Game, your newest save, at the top of the list. Or close the game: that leads back too. To stay here: F4 > Addons > Sandbox");
    if (!sure && !answered(ASK_LOADED)) return ask(ASK_LOADED, "Are you back in your story, at the save you loaded? Press * again for yes: from then on the game saves for real");
    switch (g_saves.loaded()) {
        case 1: return notify("Sandbox: opening your story saves...");
        case 0:
            if (sure) { g_sure = true; return; }
            return notify("Sandbox: one moment, then press * again");
        case -2: g_loadSeen = false; return notify("That save was made in sandbox. Your story is still safe: open Load Game once more and load your newest save, at the top of the list");
        default: g_loadSeen = false; return notify("Sandbox: I couldn't see which save was loaded, so your story stays locked away. Load it once more, or close the game and start again");
    }
}
void press() {
    if (!findSaves()) return notify("Sandbox needs one full restart: close the game and start it again");
    if (counts::press()) return;
    const SandboxInfo i = now();
    if (i.state == SANDBOX_WAITING) confirmLoad();
    else if (i.state == SANDBOX_ON) goBack();
    else goIn();
}
void pickedSandbox() {  // startmenu.h's count is over: a yes to the question * would ask, then press() as ever
    g_ask = ASK_IN, g_askUntil = GetTickCount64() + kAskMs;
    press();
    if (g_ask == ASK_IN) g_ask = NOTHING;  // refused before the yes was used (busy, no lock): no yes may wait for a later single *
}
// A save being loaded: the loading screen, the game's timer going back, or no script running for some seconds.
void watchLoad(const SandboxInfo& i, ULONGLONG t) {
    static int last = 0;
    static ULONGLONG lastTick = 0;
    static bool loading = false;
    const int timer = MISC::GET_GAME_TIMER();
    const bool screen = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != 0, back = timer < last - 1000, gap = lastTick && t - lastTick > 4000;
    const bool hit = (screen && !loading) || back || gap;
    if (hit && i.state != SANDBOX_STORY)
        logf("a load? loading screen %d, timer back %d (%d to %d), gap %llu ms, saves read %d, state %d", screen, back, last, timer, lastTick ? t - lastTick : 0ull, i.reads, i.state);
    last = timer;
    lastTick = t;
    loading = screen;
    static bool pending = false, sawScreen = false;
    static ULONGLONG since = 0;
    if (i.state != SANDBOX_WAITING) { pending = sawScreen = g_sure = false; return; }
    if (hit) { pending = true; since = t; g_sure = false; }  // another load: what was sure of the last one isn't of this
    // Beyond doubt: a save was just read, the game stood still for seconds (it starts all its scripts anew) and the loading screen is up.
    // A respawn, a fast trip or only looking at the list of saves is never all three, and then the question stays.
    static int reads = 0;
    static ULONGLONG readAt = 0;
    if (i.reads != reads) { reads = i.reads; readAt = t; }
    if (screen && gap && i.reads && t - readAt < 120000) sawScreen = true;
    if (g_sure && g_loadSeen && !pending && !screen && !i.busy) { g_sure = false; return confirmLoad(true); }
    if (!pending || screen || t - since < 3000 || !ENTITY::DOES_ENTITY_EXIST(PLAYER::PLAYER_PED_ID())) return;
    pending = false;
    if (!i.reads) return;  // no save was read: something else (a respawn, a switch)
    g_loadSeen = true;
    g_remindAt = t + 45000;
    if (sawScreen) {  // whether it is one of the story's, byte for byte, the DLL checks itself
        sawScreen = false;
        return confirmLoad(true);
    }
    ask(ASK_LOADED, "A save was loaded. Are you back in your story? Press * for yes: from then on the game saves for real");
}
void follow(const SandboxInfo& i, ULONGLONG t) {
    if (i.state != SANDBOX_STORY) g_going = false;
    if (g_going && !i.busy && *i.said) {  // refused so soon that no tick saw it locking
        g_going = false;
        char m[330];
        snprintf(m, sizeof m, "Sandbox: %s", lockSays(i));
        notify(m);
    }
    if (g_backing && !i.busy) {  // still in sandbox: it failed. Who isn't told loads the story and plays on in the copy
        g_backing = false;
        char m[400];
        snprintf(m, sizeof m, "You're still in sandbox and nothing is saved in your story: %s", i.said);
        if (i.state == SANDBOX_ON) notify(m);
    }
    if (i.state != g_wasState) {
        logf("state %d -> %d: %s", g_wasState, i.state, i.said);
        if (i.state == SANDBOX_ON) g_onAt = t;
        if (i.state == SANDBOX_WAITING) g_loadSeen = false;  // whoever asked for the way back: no save has been loaded since
        if (counts::quiet(i.state, g_wasState)) {}  // counts.h says it
        else if (i.state == SANDBOX_ON && g_wasState == SANDBOX_WAITING) notify("Still in sandbox. Nothing here counts");
        else if (i.state == SANDBOX_ON) notify("Sandbox is on: nothing you do here counts, and your story saves are locked away. Q is the spawn menu. Back to your story: press * twice");
        else if (i.state == SANDBOX_WAITING) { g_remindAt = t + 60000; notify("Now load your story: pause menu, Load Game, your newest save, at the top of the list. The rest goes by itself"); }
        else if (i.state == SANDBOX_STORY && g_wasState == SANDBOX_WAITING) notify("Welcome back to your story. Saving is on again");
        else if (i.state == SANDBOX_STORY && g_wasState == SANDBOX_LOCKING) {
            char m[300];
            snprintf(m, sizeof m, "Sandbox: %s", lockSays(i));
            notify(m);
        }
        g_wasState = i.state;
    }
    static bool warned = false;
    if (i.changed && !warned && !counts::ownWrite(t)) notify("Sandbox: another program changed your save folder. A copy from before is in Documents > GTA6 save backups");
    warned = i.changed != 0;
    if (i.state == SANDBOX_WAITING && g_loadSeen && t >= g_remindAt) {
        g_remindAt = t + 60000;
        ask(ASK_LOADED, "Your story isn't being saved yet. If you're back in it, press *");
    }
}

// ---- The key --------------------------------------------------------------------------------------------------------------
const char* const kKeyNames[] = {"* (Shift+8 Or Number Pad)", "Number Pad * Only", "Off"};
int g_key = 0;
struct Watch {
    bool was = true, first = true;
    bool pressed(int vk) {
        const int st = GetAsyncKeyState(vk);
        const bool down = (st & 0x8000) != 0, hit = (down || (st & 1)) && !was && !first;
        first = false;
        was = down;
        return hit;
    }
};
bool gameInFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// ---- The game's version, for making.h ------------------------------------------------------------------------------------
constexpr uint32_t kBuild = 1794606036u, kImageSize = 0x0B06D000u;  // 1.0.2.1
uint64_t g_base = 0;
bool readable(uint64_t p, size_t n) {  // as in addon\outfits.cpp
    if (p < 0x10000 || p + n < p) return false;
    uint8_t one;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(q), &one, 1, nullptr)) return false;
    return true;
}
bool sameCode(const uint8_t* is, const uint8_t* sig, size_t n) {
    // Vodka turns each "mov r64, gs:[58h]" (65 48/4C 8B, 9 bytes) of the game into a call and a filler when it loads it (its tls.rs): that is no other program
    for (size_t i = 0; i < n;) {
        if (is[i] == 0xE8 && sig[i] == 0x65 && (i + 1 >= n || sig[i + 1] == 0x48 || sig[i + 1] == 0x4C) && (i + 2 >= n || sig[i + 2] == 0x8B)) { i += 9; continue; }
        if (is[i] != sig[i]) return false;
        ++i;
    }
    return true;
}
bool same(uint64_t rva, const uint8_t* sig, size_t n) { return readable(g_base + rva, n) && sameCode(reinterpret_cast<const uint8_t*>(g_base + rva), sig, n); }
bool usable() {
    if (!door::g_open) return false;  // the online guard: nothing of the game's memory either
    static int ready = 0;
    if (ready) return ready > 0;
    ready = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !readable(g_base, 0x400)) return false;
    memcpy(&pe, reinterpret_cast<const void*>(g_base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60)) return false;
    memcpy(&stamp, reinterpret_cast<const void*>(g_base + pe + 8), 4);
    memcpy(&size, reinterpret_cast<const void*>(g_base + pe + 0x18 + 0x38), 4);
    if (stamp == kBuild && size == kImageSize) ready = 1;
    return ready > 0;
}
uint32_t gameVersion() { return usable() ? kBuild : 1; }  // for friends: both need the same
#include "markart.h"      // symbols.h, and the pictures of bullet marks: made by code
#include "mounted_core.h"  // walk.h: the hidden floor without the game, so the tests can take it alone
#include "keepcore.h"  // walk.h: nothing made goes through it
#include "arrive.h"       // walk.h: where a vehicle fits when it comes to a map
#include "above.h"        // mapnew.h: where a new thing is held over a mounted map
#include "mapwater.h"     // boats.h: the water of a mounted map without the game
#include "mapcore.h"      // mapents.h: a mounted map's own entities and sounds without the game
#include "standcore.h"    // mapstand.h: its own people, standing there, without the game
#include "laddercore.h"   // ladders.h: its ladders without the game
#include "mapmix.h"
#include "markcore.h"     // mapmarks.h: bullet marks on a mounted map without the game
#include "stepcore.h"     // walk.h, mapsteps.h: footsteps that sound like the map
#include "lamphide.h"     // maplights.h: where nobody sees the body of a map's lamp
#include "navgta.h"       // mappeople.h: people on a map's walk mesh
#include "../addon/guard.h"  // the version guard: off unless on 1.0.2.1 under Vodka 0.6.3 or newer. Beside it the online guard: guard.h, online.h
namespace online { bool open(); const char* say(); }  // online.h: for bugmark.h, which comes before it
namespace startmenu { bool deciding(); }  // startmenu.h: peers.h waits while its screen is up
#include "menu.h"
#include "startmenu.h"
#include "online.h"
// The version guard switched off while the game runs: co-op ends, every socket of ours closes, the menu shuts, the door with it; no natives. At shutdown only our threads end
void offSandbox() { menu::sixm::bye(), menu::g_net.leave(), menu::g_double.reset(), menu::g_lookup.stop(), menu::g_games.stop(), menu::g_cloud.shut(), menu::close(), door::g_open = false; }
void offThreads() { menu::sixm::bye(), counts::stop(), menu::gamesongs::over(), sounds::stop(), stations::stop(), coopsave::wait(); }

void KEROSENE_CALL tick(void*, double dt) {  // before anything else: both guards. The version guard asks the game only through the online guard's open door
    if (vguard::g_why || !online::tick(GetTickCount64()) || vguard::tick()) return;
    static Watch eight, star, own;
    static int ownVk = 0;
    const ULONGLONG t = GetTickCount64();
    starkey::look(t), playkeys::look(t);
    if (ownVk != starkey::g.vk) own = Watch{}, ownVk = starkey::g.vk;  // another keyboard: what is held on it already is no press
    const bool e8 = eight.pressed('8') && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(starkey::g_eightTypes && menu::g_open);
    const bool e = (!starkey::isEight() && own.pressed(starkey::g.vk) && starkey::modsHeld() == starkey::g.mods) || e8, s = star.pressed(VK_MULTIPLY);  // starkey.h: the * of this keyboard, Shift+8, and the number pad's
    const uint32_t st = g_api->get_state(g_api->context);
    const SandboxInfo i = now();
    watchLoad(i, t);
    follow(i, t);
    counts::tick(i, t);
    const bool stays = (e || s) && gameInFront() && startmenu::stay();  // before its tick: * counts up to the last moment, whatever the key's setting
    startmenu::tick(i, st, t);
    if (((e && g_key == 0) || (s && g_key < 2)) && gameInFront() && !stays) {
        if (st & KEROSENE_STATE_MENU_OPEN) notify("Sandbox: close the F4 menu first, then press *");
        else press();
    }
    if (i.state == SANDBOX_STORY && !i.busy && !counts::holds()) menu::watchStory(PLAYER::PLAYER_PED_ID(), t), menu::watchClothes(PLAYER::PLAYER_PED_ID(), t);
    menu::bugTick(st);
    menu::tick(i.state == SANDBOX_ON || counts::holds(), (st & KEROSENE_STATE_MENU_OPEN) != 0, (st & KEROSENE_STATE_CLEAN_MODE) != 0, t, float(dt));
    menu::ragdollTick(st);
    if (g_longUntil > t && !startmenu::deciding() && !(st & KEROSENE_STATE_CLEAN_MODE) && !menu::photoBare() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE()) {
        constexpr float w = .44f, size = .022f, step = .029f;
        const std::vector<std::string> l = menu::wrapped(g_long, size, w - .03f);
        const float h = step * float(l.size()) + .016f, x = .5f - w / 2, y = .84f - h;
        drawRect(x, y, w, h, menu::thin(menu::kBack, 0xE8));
        drawRect(x, y, .004f, h, menu::kSand);
        for (size_t k = 0; k < l.size(); ++k) drawText(l[k].c_str(), x + .016f, y + .008f + step * float(k), size, menu::kText, 0);
    }
    if (counts::sign(i, (st & KEROSENE_STATE_CLEAN_MODE) != 0)) {}
    else if (g_sign && !menu::photoBare() && i.state != SANDBOX_STORY && !(st & KEROSENE_STATE_CLEAN_MODE)) {
        const char* text = i.state == SANDBOX_LOCKING ? "SANDBOX..." : i.state == SANDBOX_WAITING ? "SANDBOX  load your story save" : "SANDBOX";
        drawText(text, .5f, .012f, .022f, menu::kSign, 1);
        if (i.state == SANDBOX_ON && (t - g_onAt < 15000 || startmenu::paused(t))) drawText("Nothing here is saved in your story", .5f, .0335f, .015f, menu::kText, 1);
        if (i.state == SANDBOX_WAITING && !DLC::GET_IS_LOADING_SCREEN_ACTIVE()) {  // what there is to do, until it is done
            drawRect(.31f, .05f, .38f, .128f, menu::thin(menu::kBack, 0xE8));
            drawRect(.31f, .05f, .38f, .003f, menu::kSand);
            drawText("Back to your story: load it now", .5f, .062f, .027f, menu::kText, 1);
            // The game's list is by date, the newest on top (seen in the game). Whether that is the autosave or our copy of it doesn't matter: they are the same
            const auto line = [](const char* s, float y, float size, uint32_t c) { drawText(s, .5f, y, menu::fitting(s, size, .36f, .013f), c, 1); };
            line("Open the pause menu, choose Load Game, then your newest save.", .096f, .021f, menu::kText);
            line("It is at the top of the list. The bottom one is your oldest.", .124f, .0185f, menu::kText);
            line("Saving then comes back on by itself.", .148f, .0185f, menu::kDim);
        }
    }
}
void KEROSENE_CALL pickIn(void*) {
    if (!online::open()) return notify(online::say());
    if (now().state == SANDBOX_STORY && !counts::holds()) press();
    else notify("Sandbox is already on");
}
void KEROSENE_CALL pickBack(void*) {
    if (!online::open()) return notify(online::say());
    if (findSaves() && now().state == SANDBOX_STORY && !counts::holds()) notify("You're in story mode: saving is on as ever");
    else press();
}
void KEROSENE_CALL pickStay(void*) {
    if (!online::open()) return notify(online::say());
    if (now().state != SANDBOX_WAITING) return notify("Sandbox: nothing to stay in, or already staying");
    if (g_saves.go(SANDBOX_GO_STAY)) { g_loadSeen = false; g_ask = NOTHING; }
}
void KEROSENE_CALL pickNoCoop(void*) { if (online::open()) menu::coop::endByHand(); }
void KEROSENE_CALL setKey(void*, int32_t i) { if (i >= 0 && i < 3) g_key = i; }
void KEROSENE_CALL setMenuKey(void*, int32_t on) { menu::g_menuKey = on != 0; }
void KEROSENE_CALL setSign(void*, int32_t on) { g_sign = on != 0; }
void KEROSENE_CALL setAim(void*, int32_t on) { menu::g_aimOn = on != 0; }
void KEROSENE_CALL setGunTints(void*, int32_t on) { menu::g_gunTints = on != 0; }
void KEROSENE_CALL mode(void*, char* out, uint32_t n) {
    static const char* const names[] = {"Story", "Switching...", "Sandbox", "Waiting for your story save"};
    const SandboxInfo i = now();
    snprintf(out, n, "%s", online::g_latch.state() == guard::OFF ? "Off until the game is started again" : !g_saves.now ? "Needs a full restart of the game" : counts::holds() ? "Sandbox, saving for real" : names[i.state & 3]);
}
void KEROSENE_CALL said(void*, char* out, uint32_t n) { snprintf(out, n, "%s", g_last); }
}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    snprintf(out->id, sizeof out->id, "local.ryker.sandbox");
    snprintf(out->name, sizeof out->name, "Sandbox");
    snprintf(out->version, sizeof out->version, "%s", menu::kModShown);
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(api, item_set_saved)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    menu::readColour();  // before anything is drawn, also what says that the mod is off
    if (vguard::start(api, "Sandbox", offSandbox)) return KEROSENE_OK;  // off: one F4 row says why, and nothing else of the mod runs
    void* c = api->context;
    const KeroMenu page = api->menu_create(c, "Sandbox");
    vguard::keep(page);
    api->add_info(c, page, "Mode", "Story: the game saves as ever. Sandbox: it saves in a copy that is thrown away.", mode, nullptr);
    api->add_action(c, page, "Switch To Sandbox", "Nothing you do there counts. It asks first; pick it again for yes. The * key does the same.", pickIn, nullptr);
    api->add_action(c, page, "Back To Story Mode", "Sandbox is thrown away. Pick it again for yes, load the top save in the pause menu, then pick it once more: saving is on again.", pickBack, nullptr);
    if constexpr (kCoop)
        api->add_action(c, page, "End Co-op In Story", "Experimental co-op: your friends leave your story and the connection ends. Your story and saves stay as they are.", pickNoCoop, nullptr);
    api->add_action(c, page, "Stay In Sandbox", "If you asked to go back but want to stay after all.", pickStay, nullptr);
    api->item_set_saved(c, api->add_list(c, page, "Key", "With the menu closed, switches between story and sandbox.", kKeyNames, 3, 0, setKey, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Sandbox Sign", "A small sign at the top of the screen while nothing counts.", 1, setSign, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Spawn Menu On Q", playkeys::said("In sandbox only: Q opens the spawn menu, Z takes the last thing back. Off: both keys are the game's again."), 1, setMenuKey, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Aim With Right Mouse", "In sandbox, with the Physics, Gravity or Tool Weapon out: right mouse also aims the flare gun the game's way. Off: right mouse is only the weapon's own. Needs one full restart once.", 1, setAim, nullptr), 1);
    if (!kPublic) api->item_set_saved(c, api->add_toggle(c, page, "Gun Colours (Test)", "A test: each of the three guns asks the game for another colour of the flare gun. Only you see it. Off: all orange.", 0, setGunTints, nullptr), 1);
    menu::bugPage(api, page);
    api->add_info(c, page, "Version", "Which Rykers Mod this is.", [](void*, char* out, uint32_t n) { snprintf(out, n, RYKERS_NAMED); }, nullptr);
    api->add_info(c, page, "Last Message", "What it said last.", said, nullptr);
    online::g_began = false;
    api->register_tick(c, tick, nullptr);  // the rest of the start is online::begin(), once the guard is open
    return KEROSENE_OK;
}
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) { if (!vguard::shutdown(offThreads)) online::shutdown(); }
}
