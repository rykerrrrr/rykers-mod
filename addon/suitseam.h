// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// suitseam.h: how a later suit addon (an .asi of its own) brings its suits back to the public build. Standalone: that addon includes only this.
//
// The public RykersOutfits.asi can still dress somebody in the pieces of suits.h, but has no suit, no name for one and no key. An addon that has them
// fills a RykersSuitPackV1 and calls RykersSuitsJoin, found by GetProcAddress in the loaded file that exports it. Not there yet, or 0 back: ask again a
// second later (files load in any order). From then on the suits are in the tabs Outfit and People. It must call RykersSuitsLeave in its shutdown,
// before its pointers die. Picking one: RykersOutfitPick(lead 0 or 1, suit, style); suit -1: the one last picked, style -1: the style they are in.
//
// Keys: RykersOutfits.asi reads none, also after joining. The addon reads its own, and every one of them is OFF until the player has set it: SuitKey
// starts as none and asks Windows for nothing until then. Its rows in the F4 menu start with "Off", and are never filled in from an older addon's
// settings. keyUsed tells the sandbox which keys the player has given it, so that nothing else is put on them.
#pragma once
#include <windows.h>
#include <stdint.h>
struct RykersSuitPackV1 {
    uint32_t size;                    // sizeof(RykersSuitPackV1)
    unsigned (*suits)();              // bit n: suit n is there. 0 and 1 are for Jason, 2 and 3 for Lucia (suits.h)
    const char* (*name)(int suit);    // the name shown
    int (*ready)();                   // above 0: the game has the pieces
    int (*build)();                   // the addon's version
    const char* title;                // the sub-tab in Outfit
    const char* const* styles;        // five names: everything; without the body and clothes; without the body, over clothes; without the head; own clothes
    const char* (*keyUsed)(int vk);   // why this key is taken ("That's ..."), or null: it is free
};
typedef int (*RykersSuitsJoinFn)(const RykersSuitPackV1*);
typedef void (*RykersSuitsLeaveFn)(const RykersSuitPackV1*);
struct SuitKey {
    int vk = 0;  // 0: off, until the player sets one
    bool was = true;
    void set(int k) { vk = k, was = true; }  // a key held while it is set doesn't count
    bool pressed() {
        if (!vk) return false;
        const int st = GetAsyncKeyState(vk);
        const bool down = (st & 0x8000) != 0, hit = (down || (st & 1)) && !was;
        was = down;
        return hit;
    }
};
