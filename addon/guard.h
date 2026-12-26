// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// guard.h: the online guard (docs\GOAL.md section 0: never a tool for Rockstar's online; design: launchprep\guard\GUARD-V1.md).
// Sandbox.asi and RykersOutfits.asi call start() first in init and tick() first in every frame: while it says off, nothing else of theirs runs, no
// native is called and no socket of ours stays open. Unknown means off. The saves are never touched: the save lock lives in game memory, so
// closing the game leaves the story save as it was. Needs logf() and readable() from the includer, and ViceHook's main.h and natives.h.
#pragma once
#include "guardcore.h"  // vguard: the version guard. The online guard with the door is sandbox\guard.h; both must say open
namespace vguard {
constexpr uint64_t kOnline = 0xBD224F14ACBC17C1ull;  // IS_PLAYER_ONLINE: named from code layout, not checked in the game
constexpr bool kEnforce = true;                      // fail-closed: an unclear or open network, an online answer or no answer switches off (GUARD-V1.md 2.2)
constexpr ULONGLONG kPollMs = 5000, kNetMs = 60000, kNoticeMs = 20000;
enum Why { NONE, OTHER_BUILD, NOT_VODKA, LARPCITY, VODKA_UNKNOWN, VODKA_OLD, NET_OPEN, ONLINE, CANT_ASK, EARLIER, WHYS };
const char* const kWhy[WHYS] = {"on", "this game isn't version 1.0.2.1", "the game isn't run by Vodka", "the Old LarpCity runner isn't supported in this build",
                                "Vodka's version is unknown (no CHANGELOG.md beside vodka.exe)", "this Vodka is too old: 0.6.3 or newer",
                                "the game's network isn't cut off", "the game says it is online", "the game can't be asked whether it is online",
                                "it switched itself off earlier in this game"};
const char* const kShort[WHYS] = {"on", "other game version", "not run by Vodka", "Old LarpCity", "Vodka version unknown", "Vodka too old",
                                  "network not cut off", "game looks online", "can't ask the game", "switched off earlier"};
constexpr char kNotice[] = "Rykers Mod is off. F4 > Addons says why.";  // fits Kerosene's box (76)

// What this game is: the facts judge() goes by. net: 1 every network call the game imports goes to the runner, -1 one goes straight to
// Windows (the cut isn't there), 0 none could be read, 2 one goes somewhere else.
struct Facts { uint64_t base = 0; uint32_t stamp = 0, size = 0, hook = 0; std::wstring exe; bool own = false; int v[3] = {-1, -1, -1}; std::string from; int net = 0; };
Why g_why = NONE;
bool g_started = false;
const KeroseneApiV1* g_kero = nullptr;
KeroMenu g_page = 0;
void (*g_onOff)() = nullptr;
uint64_t g_game = 0;
ULONGLONG g_poll = 0, g_netAt = 0, g_noticeAt = 0;
int g_asked = 0, g_yes = 0, g_row = 0, g_was = -1, g_netWas = 99;
constexpr bool enforce() { return kEnforce; }
constexpr ULONGLONG pollMs() { return kPollMs; }
constexpr ULONGLONG netMs() { return kNetMs; }
constexpr ULONGLONG noticeMs() { return kNoticeMs; }

// The network cut, checked in the game's own import table: Vodka's loader writes the address of its replacement (net.rs, "a console without
// a network cable") into each slot, so those slots point into vodka.exe. One that points into the real ws2_32.dll or winhttp.dll is a proof
// that the cut is missing. Reads only.
int netCut(uint64_t base) {
    static const char* const kNames[] = {"connect", "WSAConnect", "sendto", "WSASendTo", "bind", "getaddrinfo", "GetAddrInfoW", "gethostbyname", "WinHttpConnect", "WinHttpOpen", "WinHttpSetOption"};
    static const uint16_t kOrdinals[] = {2, 4, 20, 51, 52, 102, 103};  // the Winsock 1.1 numbers net.rs takes over too (the game imports 2, 4, 20, 52 so)
    const HMODULE runner = GetModuleHandleW(nullptr), ws = GetModuleHandleW(L"ws2_32.dll"), http = GetModuleHandleW(L"winhttp.dll");
    uint32_t pe = 0, rva = 0;
    if (!readable(base, 0x400)) return 0;
    memcpy(&pe, reinterpret_cast<const void*>(base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(base + pe + 0x18 + 0x78, 8)) return 0;
    memcpy(&rva, reinterpret_cast<const void*>(base + pe + 0x18 + 0x78), 4);  // data directory 1: imports (PE32+)
    int cut = 0, other = 0;
    const IMAGE_IMPORT_DESCRIPTOR* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + rva);
    for (int k = 0; rva && k < 512 && readable(uint64_t(d), sizeof *d) && d->Name; ++k, ++d) {
        const char* dll = reinterpret_cast<const char*>(base + d->Name);
        if (!readable(uint64_t(dll), 12) || (_stricmp(dll, "ws2_32.dll") && _stricmp(dll, "winhttp.dll")) || !d->OriginalFirstThunk) continue;  // without names nothing can be told apart
        const uint64_t* names = reinterpret_cast<const uint64_t*>(base + d->OriginalFirstThunk);
        const uint64_t* slots = reinterpret_cast<const uint64_t*>(base + d->FirstThunk);
        for (int i = 0; i < 512 && readable(uint64_t(names + i), 8) && names[i]; ++i) {
            bool vetted = false;
            if (IMAGE_SNAP_BY_ORDINAL64(names[i])) {
                for (const uint16_t o : kOrdinals) vetted |= IMAGE_ORDINAL64(names[i]) == o;
            } else if (const char* s = reinterpret_cast<const char*>(base + (names[i] & 0x7FFFFFFF) + 2); readable(uint64_t(s), 20)) {
                for (const char* n : kNames) vetted |= !strcmp(s, n);
            }
            if (!vetted || !readable(uint64_t(slots + i), 8)) continue;
            HMODULE m = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(slots[i]), &m);
            if (m && (m == ws || m == http)) return logf("guard: the game's %s calls go straight to Windows", dll), -1;
            m && m == runner ? ++cut : ++other;
        }
    }
    const int r = other ? 2 : cut ? 1 : 0;
    if (r != g_netWas) logf("guard: network imports: %d go to the runner, %d elsewhere", cut, other);
    g_netWas = r;
    return r;
}
uint32_t hookSays() {  // ViceHook's getGameVersion(), the game exe's PE time stamp; looked up by name, so a ViceHook without it means unknown
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&getGameBase), &m) || !m) return 0;
    const auto f = reinterpret_cast<uint32_t (*)()>(GetProcAddress(m, "getGameVersion"));
    return f ? f() : 0;
}
Facts facts() {  // what this game really is; in the pretend game a test puts its own facts in
    Facts f;
    f.base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0;
    if (f.base && readable(f.base, 0x400) && (memcpy(&pe, reinterpret_cast<const void*>(f.base + 0x3C), 4), pe >= 0x40 && pe <= 0x1000) && readable(f.base + pe, 0x60)) {
        memcpy(&f.stamp, reinterpret_cast<const void*>(f.base + pe + 8), 4);
        memcpy(&f.size, reinterpret_cast<const void*>(f.base + pe + 0x18 + 0x38), 4);
    }
    f.hook = hookSays();
    const std::wstring path = exePath();
    f.exe = fileOf(path);
    f.own = f.base && f.base != reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));  // Vodka maps the game itself: the game isn't the program
    vodkaNumberAt(path, f.v, &f.from);
    f.net = f.base && f.stamp == kStamp ? netCut(f.base) : 0;
    return f;
}
int netNow() {
    return netCut(g_game);
}
Why judge(const Facts& f, bool publicBuild) {  // the rules in order, each with its own reason
    if (earlierOff()) return EARLIER;
    if (f.stamp != kStamp || f.size != kSize || f.hook != kStamp) return OTHER_BUILD;
    if (!_wcsicmp(f.exe.c_str(), L"larp.exe")) {
        if (publicBuild || f.net != 1) return LARPCITY;  // friends' pack: only with the cut proven, its only real check there
    } else if (_wcsicmp(f.exe.c_str(), L"vodka.exe") || !f.own) return NOT_VODKA;
    else if (f.v[0] < 0) return VODKA_UNKNOWN;
    else if (!atLeast(f.v, kMinVodka)) return VODKA_OLD;
    if (f.net < 0 || (enforce() && f.net != 1)) return NET_OPEN;  // -1 is a proof, so even in v1
    return NONE;
}
bool isPublic() {
    return kPublic;
}
bool saidAlready() {  // only the first .asi to switch off shows the notice
    wchar_t b[4];
    if (GetEnvironmentVariableW(L"RYKERS_GUARD_SAID", b, 4) == 1) return true;
    SetEnvironmentVariableW(L"RYKERS_GUARD_SAID", L"1");
    return false;
}
const char* described(Why why) {
    static char b[WHYS][300];
    snprintf(b[why], sizeof b[why], "Rykers Mod is off: %s. It needs game version 1.0.2.1 and Vodka 0.6.3 or newer. Your saves are safe.", kWhy[why]);
    return b[why];
}
void KEROSENE_CALL offRow(void*, char* out, uint32_t n) { snprintf(out, n, "%s", kShort[g_why]); }
#ifndef RYKERS_GUARD_ALIVE
#define RYKERS_GUARD_ALIVE() true  // the addon defines this as its g_runs; Sandbox has no shutdown state
#endif
void KEROSENE_CALL noticeTick(void*, double) {  // off from the start: the game may still be loading, so the notice waits; no natives
    if (!RYKERS_GUARD_ALIVE() || !g_noticeAt || GetTickCount64() < g_noticeAt) return;
    g_noticeAt = 0;
    if (!saidAlready()) g_kero->notify(g_kero->context, kNotice);
}
std::string narrow(const std::wstring& w) { std::string s; for (const wchar_t c : w) s += c > 31 && c < 127 ? char(c) : '?'; return s; }

// true: off, and init must return KEROSENE_OK at once. Off means one F4 page with one row that says why, and the notice once.
bool start(const KeroseneApiV1* api, const char* page, void (*onOff)()) {
    g_kero = api, g_onOff = onOff, g_page = 0, g_started = false, g_why = NONE, g_noticeAt = 0;
    g_asked = g_yes = g_row = 0, g_was = -1, g_netWas = 99;
    const Facts f = facts();
    g_game = f.base;
    const Why why = judge(f, isPublic());
    logf("guard: game %s (ViceHook says %s), runner %s, Vodka %d.%d.%d (%s), network imports %d: %s", f.stamp == kStamp && f.size == kSize ? "1.0.2.1" : "other",
         f.hook == kStamp ? "1.0.2.1" : "other", narrow(f.exe).c_str(), f.v[0], f.v[1], f.v[2], f.from.empty() ? "unknown" : f.from.c_str(), f.net, why ? kWhy[why] : "on");
    const ULONGLONG t = GetTickCount64();
    g_poll = 0, g_netAt = t + netMs();
    if (why == NONE) return g_started = true, false;
    g_why = why;
    g_page = api->menu_create(api->context, page);
    api->add_info(api->context, g_page, "Off", described(why), offRow, nullptr);
    g_noticeAt = t + noticeMs();
    api->register_tick(api->context, noticeTick, nullptr);
    return true;
}
void keep(KeroMenu page) { g_page = page; }  // the addon's own page: cleared if the guard switches off while the game runs
bool goOff(Why why) {
    g_why = why;
    SetEnvironmentVariableW(L"RYKERS_GUARD_OFF", L"1");  // the other .asi, and this one after Insert, see it too
    logf("guard: switched off: %s", kWhy[why]);
    if (g_onOff) g_onOff();  // Sandbox.asi: co-op ends, our sockets close, the menu shuts; no natives
    void* c = g_kero->context;
    if (g_page && KEROSENE_API_HAS(g_kero, menu_clear) && g_kero->menu_clear) g_kero->menu_clear(c, g_page), g_kero->add_info(c, g_page, "Off", described(why), offRow, nullptr);
    else if (g_page) g_kero->menu_set_visible(c, g_page, 0), logf("guard: the page couldn't be cleared, so it is hidden");
    if (!saidAlready()) {
        char b[120];
        snprintf(b, sizeof b, "Rykers Mod is off: %s. Close the game; saves are safe.", kShort[why]);
        g_kero->notify(c, b);
    }
    return true;
}
// true: off, the caller does nothing more this frame. Every 5 s the game is asked whether it is online, every 60 s the cut is checked again.
bool tick() {
    if (g_why || !g_started) return true;
    if (earlierOff()) return goOff(EARLIER);
    const ULONGLONG t = GetTickCount64();
    if (t >= g_poll) {
        g_poll = t + pollMs();
        if (!nativeExists(kOnline)) {
            if (g_was != -2) logf("guard: the game can't be asked whether it is online");
            g_was = -2;  // said once, until it can be asked again
            if (enforce()) return goOff(CANT_ASK);
        } else {
            const int on = vh::invoke<BOOL>(kOnline) != FALSE;
            ++g_asked, g_yes += on, g_row = on ? g_row + 1 : 0;
            if (on != g_was || g_asked % 120 == 0) logf("guard: IS_PLAYER_ONLINE says %s (%d of %d asks said yes)", on ? "yes" : "no", g_yes, g_asked);
            g_was = on;
            if (enforce() && g_row >= 2) return goOff(ONLINE);  // two in a row, 5 s apart: one odd frame isn't enough
        }
    }
    if (t >= g_netAt) {
        g_netAt = t + netMs();
        const int n = netNow();
        if (n < 0 || (enforce() && n != 1)) return goOff(NET_OPEN);
    }
    return false;
}
bool off() { return g_why != NONE || earlierOff(); }  // for what other DLLs may call
// First thing in shutdown. true: return at once. Never started: nothing to undo. Switched off while running: only our own threads end
// (threads), as everything else would mean calling natives.
bool shutdown(void (*threads)()) {
    if (!g_started) return true;
    if (!g_why) return false;
    if (threads) threads();
    return true;
}
}  // namespace vguard
