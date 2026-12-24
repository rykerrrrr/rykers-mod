// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// For the other add-ons of the mod (RykersOutfits.asi): they don't look at the game themselves, they ask the lock in SandboxInput.dll (guard.h, input.cpp).
// Include it right behind main.h and before natives.h; it brings door.h with it. Then, first thing in the add-on's tick:
//     if (!ask::open([] { what the add-on does when it is taken out }, [](const char* s) { how it tells the player })) return;
// No SandboxInput.dll, or an old one: closed, with one message. OFF: what was made is put away once, and the door stays shut until the game is started again.
#pragma once
#include <windows.h>
#include <string.h>
#include "door.h"

namespace ask {
enum { CHECKING = 0, OPEN = 1, OFF = 2 };  // guard.h's State
inline int state() {  // -1: there is nobody to ask
    static int (*fn)(int) = nullptr;
    if (!fn) if (const HMODULE m = GetModuleHandleW(L"SandboxInput.dll")) fn = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "RykersGuard"));
    return fn ? fn(0) : -1;
}
template <typename Away, typename Tell> bool open(Away away, Tell tell) {
    static bool was = false, over = false, told = false;
    const int is = over ? int(OFF) : state();
    if (is == OPEN) return was = door::g_open = true;
    if (is == OFF && !over) {
        over = true;
        if (was) {
            const door::Through through;
            away();
        }
    }
    door::g_open = false;
    if (is == -1 && !told) told = true, tell("Rykers Mod's outfits are off: SandboxInput.dll is missing or too old. Put the mod in again, then start the game fresh");
    return false;
}
}  // namespace ask
