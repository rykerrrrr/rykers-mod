// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The one door to the game for Sandbox.asi. Every command of the game (natives.h) and everything ViceHook makes for us goes through these few functions,
// and while the online guard isn't open (online.h) they do nothing and answer 0. So no part of the mod has to think of the guard itself.
// Included by sandbox.cpp right behind main.h, before natives.h: from here on the names mean the ones with the door in them.
#pragma once
namespace door {
bool g_open = false;  // online.h alone sets it. The add-on's fibers all run on one thread
struct Through {      // online.h: for the guard's own questions, and for putting everything away when it closes
    const bool was = g_open;
    Through() { g_open = true; }
    ~Through() { g_open = was; }
};
inline void init(uint64_t id) { if (g_open) nativeInit(id); }
inline void push(uint64_t cell) { if (g_open) nativePush64(cell); }
inline uint64_t* call() {
    static uint64_t none[16];
    if (g_open) return nativeCall();
    memset(none, 0, sizeof none);
    return none;
}
inline BOOL thing(uint64_t key, Vector3 at, Object* out) { return g_open ? spawnObject(key, at, out) : FALSE; }
}  // namespace door
#define nativeInit door::init
#define nativePush64 door::push
#define nativeCall door::call
#define spawnObject door::thing
#define spawnVehicle not_through_the_door  // nothing in here uses these two: if something does one day, it doesn't build until it goes through the door
#define spawnPed not_through_the_door
