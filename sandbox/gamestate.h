// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// How each supported game (gamelist.h) stands on this PC, for the tabs Maps and Props. Included by hl2props.h, inside menu's namespace; maps.h fills g_maps.
//
// First what the mounter wrote (catalog.txt, mounted\games.txt), read again when it wrote anew: so a game that is installed or removed while you play
// changes here by itself. For a game it says nothing of (it never looked, a broken file) Steam's own small files, now and then.
#include <atomic>
namespace mounter { std::vector<std::wstring> steamLibraries(); }  // mounter.h
namespace games {
using namespace gamelist;
Look g_maps, g_props;  // out of the two files
// ---- A thing done beside the game, which never waits for it. The file stays loaded until it is over ----
struct Aside { void (*f)(void*); void* p; };
DWORD WINAPI asideThread(void* p) {
    const Aside a = *static_cast<Aside*>(p);
    delete static_cast<Aside*>(p);
    a.f(a.p);
    HMODULE self = nullptr;  // held since aside()
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&asideThread), &self);
    FreeLibraryAndExitThread(self, 0);
}
HANDLE aside(void (*f)(void*), void* p) {  // null: no thread to be had, and f never runs
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&asideThread), &self)) return nullptr;
    Aside* const a = new Aside{f, p};
    const HANDLE h = CreateThread(nullptr, 0, asideThread, a, 0, nullptr);
    if (!h) delete a, FreeLibrary(self);
    return h;
}

// ---- Our own look at Steam's files: beside the game, because a library may be on a drive that sleeps, or on another PC that is off ----
constexpr ULONGLONG kSelfAgain = 15000;
struct Self { State s[kMany]; };
Self g_self, g_selfNew;
std::atomic<int> g_selfStep{0};  // 1: it looks, g_selfNew is its own; 2: done
bool g_selfDone = false;
ULONGLONG g_selfAt = 0;
void lookAside(void*) {
    look(mounter::steamLibraries(), g_selfNew.s);
    g_selfStep = 2;
}
void selfLook() {
    const ULONGLONG t = GetTickCount64();
    if (g_selfStep == 0 && (!g_selfAt || t >= g_selfAt)) {
        g_selfAt = t + kSelfAgain, g_selfStep = 1;
        if (const HANDLE h = aside(lookAside, nullptr)) {
            if (!g_selfDone) WaitForSingleObject(h, 200);  // the first time nearly always done by then: no words that change at once
            CloseHandle(h);
        } else g_selfStep = 0;
    }
    if (g_selfStep == 2) g_self = g_selfNew, g_selfDone = true, g_selfStep = 0;
    else if (!g_selfDone) for (State& s : g_self.s) s.st = UNFINISHED, s.why = "looking";
}
bool news(bool props, bool could) {  // something came that the mounter's file calls missing: it should look again. True once for each
    static unsigned told[2] = {};
    unsigned m = 0;
    for (int i = 0; g_selfDone && i < kMany; ++i) if ((props ? g_props : g_maps).s[i].st == MISSING && g_self.s[i].st == UNFINISHED && g_self.s[i].why == "unlooked") m |= 1u << i;
    unsigned& was = told[props];
    was &= m;
    return could && (m & ~was) && (was = m, true);
}
constexpr int kGame = 1000;  // a row down the side: this + a game's number (kKnown's, then the other games found on this PC); below it a chapter or a folder
constexpr int kNoGame = -1;
const State& said(int i, bool props) {
    const Look &a = props ? g_props : g_maps, &b = props ? g_maps : g_props;
    const State& s = a.s[i].st != UNSAID ? a.s[i] : b.s[i];
    if (a.s[i].st != UNSAID && s.st != MISSING) return s;
    selfLook();
    return s.st == MISSING && (!g_selfDone || g_self.s[i].st == MISSING) ? s : g_self.s[i];  // it wasn't here when the mounter looked: is it by now?
}
State stateOf(int i, bool props, int made, int all) {  // what is really in the lists goes first: made of all
    if (made) return {READY, "", ""};
    if (all) return {FOUND, "", ""};
    State s = said(i, props);
    if (s.st == READY || s.st == FOUND) s.st = props ? FOUND : UNFINISHED, s.why = props ? "" : "unlooked";
    return s;
}
}  // namespace games
struct SideRow { int c; std::string name, mark; bool on = false, sub = false, grey = false, early = false, away = false, pin = false; };  // sub: under the game that is open; away: to another list; pin: on top, it never scrolls away
