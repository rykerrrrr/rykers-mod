// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// More room for things made by scripts. Included by input.cpp: it has to be there before the game starts.
//
// Every prop, person and vehicle a script makes takes a place in one table of the game (CScriptEntityExtension). Its size comes from the
// game's own list of sizes, and the game stops itself when the table is full: that was the crash on the way to Construct.
// The list is read when the game starts and the table made a little later. In between the one number is raised, as the game does itself with
// others (0x5EA6B80). Too late, or another build: nothing is changed, and Sandbox.asi, which looks at the table before it makes something,
// makes do with the places there are.
#pragma once
#include <psapi.h>
#include <stdint.h>
#include "../addon/guardcore.h"  // the version guard: not under another runner, an unknown or an old Vodka
#include "guard.h"

namespace room {
constexpr uint32_t kStamp = 1794606036u, kSize = 0x0B06D000u, kName = 0xEF7129CBu, kWant = 4096;  // build 1.0.2.1; joaat("CScriptEntityExtension")
constexpr uint64_t kListRva = 0xABBEEF0, kTableRva = 0x7BC4FD8, kCodeRva = 0x5B49F7D;             // the list, the table, and where the one is made from the other
const uint8_t kCode[] = {0x41, 0xB8, 0xCB, 0x29, 0x71, 0xEF, 0x41, 0xB9, 0x01, 0x00, 0x00, 0x00};

template <typename T> bool get(uint64_t at, T* v) {
    SIZE_T n = 0;
    return at > 0xFFFF && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), v, sizeof *v, &n) && n == sizeof *v;
}
uint64_t gameImage() {
    HMODULE m[512];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &bytes)) return 0;
    for (DWORD i = 0; i < bytes / sizeof m[0] && i < 512; ++i) {
        const uint64_t b = reinterpret_cast<uint64_t>(m[i]);
        uint32_t pe = 0, stamp = 0, size = 0;
        if (get(b + 0x3C, &pe) && pe >= 0x40 && pe <= 0x1000 && get(b + pe + 8, &stamp) && stamp == kStamp && get(b + pe + 0x50, &size) && size == kSize) return b;
    }
    return 0;
}
// 0: the name isn't in the list yet. Otherwise the number that stood there; *now is what stands there after it
int raise(uint64_t listAt, uint32_t want, int* now) {
    uint64_t list = 0, rows = 0, row = 0;
    uint32_t n = 0;
    if (!get(listAt, &list) || !list || !get(list + 8, &rows) || !rows || !get(list + 16, &n) || !n || n > 1000000) return 0;
    if (!get(rows + uint64_t(kName % n) * 8, &row)) return 0;
    for (int k = 0; row && k < 1000; ++k) {
        struct { uint32_t name; int value; uint64_t next; } r;
        if (!get(row, &r)) return 0;
        if (r.name == kName) {
            *now = r.value;
            if (r.value < 16 || r.value >= int(want)) return r.value < 16 ? 0 : r.value;  // -1 or so: not filled in yet
            SIZE_T done = 0;
            const int v = int(want);
            if (WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(row + 4), &v, 4, &done) && done == 4) *now = v;
            return r.value;
        }
        row = r.next;
    }
    return 0;
}
template <typename Say, typename Guard> void watch(Say say, Guard guard) {  // guard: the online guard's state (guard.h). Nothing is changed unless it is open
    if (const char* no = vguard::runnerRefused(vguard::exePath(), vguard::kPublic)) return say("room: changes nothing: %s", no);
    uint64_t base = 0, table = 0;
    const ULONGLONG t0 = GetTickCount64();
    while (!(base = gameImage())) {
        if (guard() == guard::OFF) return say("room: the guard is off, so the game's tables stay as they are");
        if (GetTickCount64() - t0 > 600000) return say("room: this game version isn't known, so its tables stay as they are");
        Sleep(5);
    }
    uint8_t code[sizeof kCode];
    int was = 0, now = 0;
    ULONGLONG first = 0, seen = 0;
    for (;;) {
        const ULONGLONG t = GetTickCount64();
        const int g = guard();
        if (g == guard::OFF) return say("room: the guard is off, so the game's tables stay as they are");
        if (get(base + kTableRva, &table) && table) break;
        uint64_t list = 0;
        if (g == guard::OPEN && get(base + kListRva, &list) && list && get(base + kCodeRva, &code) && memcmp(code, kCode, sizeof code) == 0) {
            if (!seen) seen = t;
            const int v = raise(base + kListRva, kWant, &now);
            if (v && !was) was = v, first = t;
        }
        if (t - t0 > 600000) return say("room: the game never made its table");
        Sleep(seen && t - seen < 20000 && !was ? 0 : 1);
    }
    int size = 0;
    for (int k = 0; k < 200 && !size; ++k) Sleep(5), get(table + 12, &size);
    say("room: the game's list said %d places for things made, now %d; its table has %d%s", was, now, size, !was ? " (too late to change it)" : "");
    if (first) say("room: that was %llu ms before the table was made", GetTickCount64() - first);
}
}  // namespace room
