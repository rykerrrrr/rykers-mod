// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Police: the stars, the heat that stays after them, and spawned cars nobody looks for. Included by menu.h, inside its namespace.
//
// Follows player.cpp, heat.cpp and trackers.cpp of the MIT-licensed Kerosene (addon\kit\KEROSENE-LICENSE), which found all of this out:
// a tracker is a part of the car that the game takes off with a command of its own; the heat is a level in police records in the game's
// memory, and setting it to 0 makes the game say "Heat cleared".
int g_starsBefore = -1;  // the game's own highest level, while Never Wanted is on
bool g_sixStars = false;
bool neverWanted() { return g_starsBefore >= 0; }
void setNeverWanted(bool on) {
    if (on == neverWanted()) return;
    if (on) {
        g_starsBefore = std::max(0, PLAYER::GET_MAX_WANTED_LEVEL());
        PLAYER::SET_MAX_WANTED_LEVEL(0);
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX());
    } else {
        PLAYER::SET_MAX_WANTED_LEVEL(g_starsBefore > 0 ? std::min(g_starsBefore, 5) : 5);
        g_starsBefore = -1;
    }
}
void setStars(int n) {
    if (n) setNeverWanted(false);
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX());
    if (n == 6) {
        PLAYER::SET_MAX_WANTED_LEVEL(6);
        PLAYER::_SET_MAX_WANTED_LEVEL_2(20000);  // the score may go past the sixth star
    } else if (g_sixStars || (n && PLAYER::GET_MAX_WANTED_LEVEL() <= 0)) PLAYER::SET_MAX_WANTED_LEVEL(neverWanted() ? 0 : 5);  // 0: an outbreak holds them off, but you asked for some
    g_sixStars = n == 6;
    if (n) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX(), n);  // it only raises
    char m[60];
    snprintf(m, sizeof m, n ? "Wanted: %d star%s" : "No more stars", n, n == 1 ? "" : "s");
    notify(m);
}
void policeLeaving() {
    setNeverWanted(false);
    if (g_sixStars) PLAYER::SET_MAX_WANTED_LEVEL(5);
    g_sixStars = false;
}

// ---- Heat -----------------------------------------------------------------------------------------------------------------
constexpr uint32_t kHeat[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu}, kHeatTag = 0x6B1418B5u;
bool isHeat(uint32_t v) { return std::find(kHeat, kHeat + 6, v) != kHeat + 6; }
int heatIn(uintptr_t p, size_t len, uint32_t* hits, int most) {  // no C++ objects in here: it is guarded
    int n = 0;
    __try {
        const uint32_t* d = reinterpret_cast<const uint32_t*>(p);
        for (size_t i = 0; i + 1 < len / 4 && n < most; i += 2)
            if (d[i + 1] == kHeatTag && (d[i] == kHeat[0] || d[i] == kHeat[1] || d[i] == kHeat[2] || d[i] == kHeat[3] || d[i] == kHeat[4] || d[i] == kHeat[5])) hits[n++] = uint32_t(i * 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return n;
}
// The two counts at +0xC0 needn't be the same: 7 / 1 and 11 / 1 were seen in the game, and left the heat on until 0.8.2.
bool endHeat(uintptr_t r) {  // a police record, checked once more, and its level only if it is still the one that was read
    __try {
        const uint32_t* d = reinterpret_cast<const uint32_t*>(r);
        const uint32_t level = d[0xD0 / 4];
        if (d[1] != 1 || !d[0] || d[0] > 255 || !d[0xC0 / 4] || d[0xC0 / 4] > 255 || d[0xC4 / 4] > 255 || d[0xD4 / 4] != kHeatTag || !isHeat(level)) return false;
        return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(r + 0xD0), 0, LONG(level))) == level;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool g_heatAsked = false;
int searchHeat() {  // worker fiber: about 4 ms of each frame
    uint32_t hits[64];
    int ended = 0;
    ULONGLONG slice = GetTickCount64();
    for (uintptr_t at = 0x10000; at < 0x200000000ull;) {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi)) break;
        const uintptr_t end = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
        const bool ours = mi.State == MEM_COMMIT && mi.Type == MEM_PRIVATE && (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
        for (uintptr_t p = at; ours && p < end; p += 0x10000) {
            const int n = heatIn(p, size_t(std::min<uintptr_t>(0x10000, end - p)), hits, 64);
            for (int k = 0; k < n; ++k)
                if (p + hits[k] >= 0x100D0) ended += endHeat(p + hits[k] - 0xD0);
            if (GetTickCount64() - slice >= 4) {
                WAIT(0);
                slice = GetTickCount64();
            }
        }
        if (end <= at) break;
        at = end;
    }
    return ended;
}
void clearHeat() {  // worker fiber. The stars too: while they last, the search starts again
    if (!usable()) return notify("Removing heat needs game version 1.0.2.1");
    const int stars = PLAYER::GET_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX());
    if (stars > 0) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(PLAYER::GET_PLAYER_INDEX());
        WAIT(1500);  // what is left of them turns into heat
    }
    int ended = searchHeat();
    WAIT(1000);
    if (const int more = ended || stars > 0 ? searchHeat() : 0) ended += more;
    logf("police: %d star(s), %d heat record(s) ended", stars, ended);
    notify(ended || stars > 0 ? "The heat is gone: they've stopped looking for you" : "There's no heat to remove");
}

// ---- Cars nobody looks for -------------------------------------------------------------------------------------------------
constexpr uint64_t kTakeOffPart = 0xBAF45734DD937C4Eull;
constexpr uint32_t kTrackers[] = {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x6CFDDD3Eu, 0x2147F71Cu, 0x8C570222u};  // the five kinds, and the slot's name
struct Clean { Entity car; ULONGLONG next; int times; };
std::vector<Clean> g_clean;
void cleanCar(const Entity& car) { g_clean.push_back({car, 0, 0}); }
void cleanCars(ULONGLONG t) {
    for (size_t i = 0; i < g_clean.size();) {
        Clean& c = g_clean[i];
        if (!exists(c.car)) {
            g_clean.erase(g_clean.begin() + i);
            continue;
        }
        ++i;
        if (t < c.next) continue;
        // Its parts are put on in its first frames, and sometimes late; after that it only must not count as stolen when you get in.
        c.next = t + (c.times < 6 ? 800 : 2500);
        if (c.times++ < 6)
            for (uint32_t part : kTrackers) vh::invoke<void>(kTakeOffPart, c.car, uint64_t(part));
        VEHICLE::SET_VEHICLE_IS_STOLEN(c.car, FALSE);
        if (c.times == 1) VEHICLE::SET_VEHICLE_INFLUENCES_WANTED_LEVEL(c.car, FALSE);
    }
}
