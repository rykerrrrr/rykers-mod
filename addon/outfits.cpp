// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Outfits: a Kerosene addon that does the clothes for the sandbox: single pieces and whole looks, player models, the ragdoll and the zombies.
//
// Only the live look changes: nothing is added to a wardrobe and no save is written. The new pieces are loaded first; what someone wears only comes off once they are really on.
//
// The way a piece is loaded and put on (routine addresses, first-byte checks, item key layout, component list layout)
// follows metaped.cpp of the MIT-licensed menu this plugs into: github.com/ACDevkit/Kerosene, v0.11.0-alpha (see
// kit\KEROSENE-LICENSE). Game build 1.0.2.1 only: on anything else the addon says so and touches nothing.
#define NOMINMAX
#include "kerosene_addon.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <intrin.h>

#include "main.h"
#include "../sandbox/ask.h"  // the online guard: every command of the game goes through its door
#include "natives.h"

#include "words.h"  // the switch RYKERS_SUITS, and the words that differ
#include "suitseam.h"
#include <psapi.h>  // aside.h: after windows.h

namespace {
const KeroseneApiV1* g_api = nullptr;

void logf(const char* fmt, ...) {
    char b[700];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_api->log(g_api->context, KEROSENE_LOG_INFO, b);
}
char g_last[200] = "nothing yet";  // the last message, for the menu's status row
void notify(const char* s) {
    snprintf(g_last, sizeof g_last, "%s", s);
    logf("says: %s", s);
    g_api->notify(g_api->context, s);
}

// ---- The suit ---------------------------------------------------------------------------------------------------------
struct SuitPiece { uint32_t item, pack; const char* name; };
// Suit 1 is the game's own mascot suit. The others are the same five pieces (suit 4 with the cat's head) under clothing entries nothing else in the
// game uses: a file for textures turns those into suit pieces while the game reads its files (skins\skins.cpp).
constexpr int kPieces = 5;
#include "suits.h"  // made by texture-kit\scan\suitpack.py: kSuits[suit][piece], body first: without it nothing else happens
constexpr int kSuitCount = int(sizeof(kSuits) / sizeof(kSuits[0]));
enum : unsigned { BODY = 1, HEAD = 2, PAWS = 4, FEET = 8, TAIL = 16 };  // bit i is kSuits[..][i]
struct Style { const char* name; const char* desc; const char* said; unsigned mask; bool bare; };  // bare: his clothes off too
constexpr Style kStyles[] = {
    {"Style 1", "", "style 1", BODY | HEAD | PAWS | FEET | TAIL, false},
    {"Style 2", "", "style 2", HEAD | PAWS | FEET | TAIL, true},
    {"Style 3", "", "style 3", HEAD | PAWS | FEET | TAIL, false},
    {"Style 4", "", "style 4", BODY | PAWS | FEET | TAIL, false},
    {"Normal Clothes", "", "back in normal clothes", 0, false},
};
constexpr int kStyleCount = int(sizeof(kStyles) / sizeof(kStyles[0])), kOff = kStyleCount - 1;
// The style after the one he is in, judged by the pieces really on him.
constexpr int nextStyle(unsigned on, bool dressed) {
    if (!on) return 0;
    if (!(on & BODY)) return dressed ? 3 : 2;
    return on & HEAD ? 1 : kOff;
}
// The style he is in now.
constexpr int styleNow(unsigned on, bool dressed) { return !on ? 0 : on & BODY ? (on & HEAD ? 0 : 3) : dressed ? 2 : 1; }
static_assert(nextStyle(0, true) == 0 && nextStyle(kStyles[0].mask, false) == 1 && nextStyle(kStyles[1].mask, false) == 2 &&
              nextStyle(kStyles[2].mask, true) == 3 && nextStyle(kStyles[3].mask, false) == kOff, "the order");
constexpr uint32_t kMascotOutfit = 0x9DC7A0B3u;  // the whole-outfit id tried before this addon
constexpr uint32_t kJason = 0x072B3FF4u, kLuciaId = 0xD058819Fu;
// The two who wear them. Each has suits of their own and remembers the one last picked.
enum { JASON, LUCIA, kLeads };
constexpr int kLuciaFirst = 2;  // suits 1 and 2 are Jason's, 3 and 4 Lucia's
static_assert(kSuitCount > kLuciaFirst, "a suit for each");
constexpr int kStay = -3, kNext = -1;  // what is asked of someone: nothing; the next style; or a style's number
struct Lead {
    const char* name;
    uint32_t id;
    int first, end;              // the suits for them
    int suit;                    // the one 0, - and = put on
    std::vector<uint32_t> own;   // the clothes last worn without the suit
    bool headBare = false;       // a style took off the hair or something on the head
    bool pending = false;        // wasn't around: changes on showing up
    int want = kStay;
    int next = kStay;            // asked during a change: done right after it
};
Lead g_leads[kLeads] = {{"Jason", kJason, 0, kLuciaFirst, 0, {}}, {"Lucia", kLuciaId, kLuciaFirst, kSuitCount, kLuciaFirst, {}}};
constexpr int leadOf(int suit) { return suit < kLuciaFirst ? JASON : LUCIA; }

int suitOf(uint32_t item) {  // which suit a piece is from; -1: none
    for (int s = 0; s < kSuitCount; ++s)
        for (const SuitPiece& p : kSuits[s]) if (p.item == item) return s;
    return -1;
}
bool isSuit(uint32_t item) { return suitOf(item) >= 0; }

// What a file for textures says. Without the joined file (g_pack) there are no suits at all, not even the game's own; with it only the ones its
// suits() and ready() report are there (suit 1 is the game's own mascot suit).
struct Textures {
    unsigned(*suits)() = nullptr;
    const char* (*name)(int) = nullptr;
    int (*ready)() = nullptr;
    int (*build)() = nullptr;  // not there: the dll from before 1.21, still in the game because it wasn't restarted
} g_tex;
const RykersSuitPackV1* g_pack = nullptr;  // the file that joined (suitseam.h); without one there are no suits at all, not even the game's own
bool suitThere(int s) { return s >= 0 && s < kSuitCount && g_pack && ((g_tex.suits() >> s) & 1) && g_tex.ready() > 0; }
// The suit someone gets: the picked one, else another of theirs; -1: there is none for them.
int suitFor(const Lead& L) {
    if (suitThere(L.suit)) return L.suit;
    for (int s = L.first; s < L.end; ++s) if (suitThere(s)) return s;
    return -1;
}
const char* suitTitle(const char* n) { return n; }

// ---- Categories -------------------------------------------------------------------------------------------------------
constexpr uint32_t joaat(const char* s, uint32_t h = 0) {
    for (; *s; ++s) { h += uint8_t(*s); h += h << 10; h ^= h >> 6; }
    return h;
}
constexpr uint32_t finish(uint32_t h) { h += h << 3; h ^= h >> 11; h += h << 15; return h; }
constexpr uint32_t category(const char* prefix, const char* name) { return finish(joaat(name, joaat(prefix))); }
static_assert(category("", "shirts") == 0x1B3E549Cu && category("alt", "shirts") == 0xD0C4E8D3u && category("proxy", "shoes") == 0xF861E7CAu,
              "the category hash");

// Clothes and what is worn on the head and neck, by the suit piece that covers them. Holsters, slings and bags stay: they
// belong to his weapons and gear.
const char* const kOnBody[] = {"undies", "bras", "lingerie", "shirts", "tshirts", "tanktops", "sweatshirts", "hoodies", "jackets", "coats",
                               "vests", "gilets", "dress", "costume", "cycling", "swimsuit", "pants", "shorts", "skirts", "armortorso", "armorarm",
                               "armorleg", "neckwear", "necklaces", "beltbuckles", "suspenders", "aprons", "wings", "wraps"};
const char* const kOnHead[] = {"hats", "helmets", "masks", "shades", "goggles", "headphones", "haircaps", "hairaccessories", "bandanas"};
const char* const kOnHands[] = {"gloves", "bracelets", "watches"};
const char* const kOnFeet[] = {"shoes", "boots", "socks"};
const char* const kHair[] = {"hair", "beard"};
template <size_t N>
bool inList(const char* const (&list)[N], uint32_t cat) {
    for (const char* n : list)
        for (const char* pre : {"", "alt", "proxy"})
            if (category(pre, n) == cat) return true;
    return false;
}

// The suit piece that covers clothes of this category; 0: not clothes.
unsigned coveredBy(uint32_t cat) {
    return inList(kOnBody, cat) ? BODY : inList(kOnHead, cat) ? HEAD : inList(kOnHands, cat) ? PAWS : inList(kOnFeet, cat) ? FEET : 0u;
}

// ---- The game's routines (1.0.2.1) ------------------------------------------------------------------------------------
constexpr uint32_t kBuild = 1794606036u, kImageSize = 0x0B06D000u;
constexpr uint64_t kResolveRva = 0x0526E340, kMetaRva = 0x00FE83B0, kResidentRva = 0x019E4DD0, kRequestRva = 0x007A0E80;
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull, kTakeOffNative = 0xD91AA37E72B91618ull;
constexpr uint64_t kGetOutfit = 0x8213FCAC2369AA2Bull, kSetOutfit = 0x12E2F421D207632Dull;
constexpr uint32_t kEcsOff = 0x9C, kCountOff = 0x160, kBlocksOff = 0x168, kEntrySize = 0x28, kItemOff = 0x50, kRecordOff = 0x08,
                   kRecordScan = 0x20, kMaxComponents = 512;
const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kMetaSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20,
                                0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0xE8};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00,
                               0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00};

// Dressing him the way the game does it, in its own record of his look (metaped.cpp explains each routine).
constexpr uint64_t kNewInvRva = 0x01AD8D40, kAttachRva = 0x01AD8A60, kFillRva = 0x02772770, kBuildRva = 0x027993D0, kBuiltRva = 0x0384FD20,
                   kCopy20Rva = 0x02FA9450, kFailedRva = 0x02799220, kCopy4Rva = 0x013B41F0, kNopRva = 0x00004380, kPedPoolRva = 0x0ABB6918;
const uint8_t kNewInvSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE};
const uint8_t kAttachSig[] = {0x41, 0xB0, 0x02, 0xE9, 0xA8, 0x03, 0x00, 0x00};
const uint8_t kFillSig[] = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA8};
const uint8_t kBuildSig[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x89, 0xCE};
const uint8_t kBuiltSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x44, 0x8B, 0x01, 0x49, 0x81, 0xF8, 0xFF, 0xFF, 0x01, 0x00,
                             0x0F, 0x84, 0xDA, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x15, 0xDB, 0x6B, 0x36, 0x07};
const uint8_t kCopy20Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x0E, 0x8B, 0x02, 0x89, 0x01};
const uint8_t kFailedSig[] = {0x8B, 0x09, 0xE9, 0x99, 0x92, 0xFD, 0xFF};
const uint8_t kCopy4Sig[] = {0x48, 0x85, 0xC9, 0x74, 0x04, 0x8B, 0x02, 0x89, 0x01, 0xC3};
const uint8_t kNopSig[] = {0xC3};
// A whole look of another model on someone (Kerosene's looks.cpp explains each routine).
constexpr uint64_t kModelRva = 0x000BF810, kLookRva = 0x05B56080, kOutfitRva = 0x02778940, kEquipRva = 0x019E4E60;
constexpr uint32_t kStampOff = 0x3D8, kNoModel = 0x3FFFFF, kLooksCountOff = 0x8C, kLooksOff = 0x90, kTypeOff = 0x84;
constexpr uint8_t kWholeLook = 2;
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kOutfitSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xCA};
const uint8_t kEquipSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB4, 0x24, 0xD8, 0x00, 0x00, 0x00};
#pragma pack(push, 4)
struct BuiltCtx { uint32_t pedHandle, inv; uint8_t flag, pad[3]; uint32_t ref[2]; };
#pragma pack(pop)
static_assert(sizeof(BuiltCtx) == 0x14, "the game copies 0x14 bytes");
using NewInvFn = uint64_t(__fastcall*)(uint32_t*, uint8_t*, uint8_t);
using AttachFn = uint8_t(__fastcall*)(uint64_t, uint32_t);
using FillFn = uint64_t(__fastcall*)(uint32_t, uint64_t, const uint32_t*, uint64_t, uint64_t, uint32_t);

struct Delegate { const void* ctx; uint64_t invoke, copy, destroy; };
static_assert(sizeof(Delegate) == 32, "the game copies a delegate as 32 bytes");
using ResolveFn = uint64_t(__fastcall*)(const void*);
using MetaFn = uint64_t(__fastcall*)(uint32_t);
using ResidentFn = uint8_t(__fastcall*)(const uint8_t*);
using BuildFn = uint8_t(__fastcall*)(uint32_t, uint8_t, const Delegate*, const Delegate*);
using ModelFn = uint64_t(__fastcall*)(uint64_t, uint32_t*, uint8_t);
using LookFn = uint8_t*(__fastcall*)(uint8_t*, uint32_t, uint32_t);
using OutfitFn = uint64_t(__fastcall*)(const uint8_t*);
using EquipFn = uint8_t(__fastcall*)(uint64_t, const uint8_t*, uint8_t, uint64_t, const Delegate*, const Delegate*);
using RequestFn = void*(__fastcall*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);

// The game's 12-byte item key: item, pack, (gender << 4) | 1, 0, the detail levels, 0xFF.
struct Key { uint64_t lo = 0; uint32_t hi = 0; };
struct Worn { uint32_t item, cat; Key key; };  // key.lo 0: the game's record holds none

uint64_t g_base = 0;
int g_ready = 0;         // 0 unchecked, 1 ready, -1 not usable
bool g_faulted = false;  // a fault switches the addon off until the game restarts
bool g_cleanup = false;  // allOver: putting things away while the guard is closed is the one allowed pass

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    uint8_t one;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        // Reading a byte first: VirtualQuery looks through the whole block it is in, and the game's are huge.
        if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(q), &one, 1, nullptr)) continue;
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    }
    return true;
}
bool same(uint64_t rva, const uint8_t* sig, size_t n) {
    return readable(g_base + rva, n) && memcmp(reinterpret_cast<const void*>(g_base + rva), sig, n) == 0;
}
bool usable() {
    if (g_faulted) return false;
    if (g_ready) return g_ready > 0;
    g_ready = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !readable(g_base, 0x400)) return false;
    memcpy(&pe, reinterpret_cast<const void*>(g_base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60)) return false;
    memcpy(&stamp, reinterpret_cast<const void*>(g_base + pe + 8), 4);
    memcpy(&size, reinterpret_cast<const void*>(g_base + pe + 0x18 + 0x38), 4);
    if (stamp != kBuild || size != kImageSize) return false;
    if (!same(kResolveRva, kResolveSig, sizeof kResolveSig) || !same(kMetaRva, kMetaSig, sizeof kMetaSig) ||
        !same(kResidentRva, kResidentSig, sizeof kResidentSig) || !same(kRequestRva, kRequestSig, sizeof kRequestSig))
        return false;
    if (!nativeExists(kWearNative) || !nativeExists(kTakeOffNative)) return false;
    g_ready = 1;
    return true;
}

bool canDress() {
    static int ok = 0;
    if (!usable()) return false;
    if (!ok)
        ok = same(kNewInvRva, kNewInvSig, sizeof kNewInvSig) && same(kAttachRva, kAttachSig, sizeof kAttachSig) &&
                     same(kFillRva, kFillSig, sizeof kFillSig) && same(kBuildRva, kBuildSig, sizeof kBuildSig) &&
                     same(kBuiltRva, kBuiltSig, sizeof kBuiltSig) && same(kCopy20Rva, kCopy20Sig, sizeof kCopy20Sig) &&
                     same(kFailedRva, kFailedSig, sizeof kFailedSig) && same(kCopy4Rva, kCopy4Sig, sizeof kCopy4Sig) &&
                     same(kNopRva, kNopSig, sizeof kNopSig) && readable(g_base + kPedPoolRva, 8) ? 1 : -1;
    return ok > 0;
}
bool g_runs = false;  // init took its callbacks (also the off/aside notices), and shutdown has not run
#define RYKERS_GUARD_ALIVE() g_runs
#include "guard.h"  // the online guard: off unless single player on 1.0.2.1 under Vodka (docs\GOAL.md section 0)
void allOver();  // what it does when it is taken out or the guard closes
extern bool g_aside;  // aside.h: another outfit file runs instead
// While false, nothing of the addon calls the game or touches its memory, except putting everything away in allOver().
bool guardOpen() {
    if (g_cleanup && door::g_open) return true;
    if (g_faulted || !g_runs || g_aside || vguard::off() || ask::state() != ask::OPEN) {
        door::g_open = false;
        return false;
    }
    return true;
}

bool canSwap() {  // a man's body for Lucia, and her own back
    static int ok = 0;
    if (!canDress()) return false;
    if (!ok)
        ok = same(kModelRva, kModelSig, sizeof kModelSig) && same(kLookRva, kLookSig, sizeof kLookSig) &&
                     same(kOutfitRva, kOutfitSig, sizeof kOutfitSig) && same(kEquipRva, kEquipSig, sizeof kEquipSig) ? 1 : -1;
    return ok > 0;
}

// Plain functions: __try can't share one with C++ objects that need unwinding.
uint64_t guardedResolve(const uint64_t* ref) {
    if (!guardOpen()) return 0;
    __try { return reinterpret_cast<ResolveFn>(g_base + kResolveRva)(ref); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return 0; }
}
uint64_t guardedMeta(uint32_t ecs) {
    if (!guardOpen()) return 0;
    __try { return reinterpret_cast<MetaFn>(g_base + kMetaRva)(ecs); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return 0; }
}
bool guardedResident(const uint8_t* key) {
    if (!guardOpen()) return false;
    __try { return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key) != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return false; }
}
void guardedRequest(const uint8_t* key) {
    if (!guardOpen()) return;
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};
    alignas(16) Delegate none[2] = {};
    __try { reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key, 0, pos, &none[0], &none[1]); }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; }
}
// Has the game dress him: in the {item, style} pairs given, or with none in its own record of his look.
// 1 started, 0 the game said no (at *step), -1 a fault.
int guardedDress(uint64_t ped, const uint32_t* refs, uint32_t count, int* step) {
    if (!guardOpen()) return 0;
    __try {
        *step = 0;  // his slot in the ped pool
        const uint64_t pool = *reinterpret_cast<const uint64_t*>(g_base + kPedPoolRva);
        if (!pool) return 0;
        const uint64_t base = *reinterpret_cast<const uint64_t*>(pool);
        const uint32_t size = *reinterpret_cast<const uint32_t*>(pool + 8);
        const uint64_t flags = *reinterpret_cast<const uint64_t*>(pool + 0x28);
        if (!base || !size || !flags || ped < base) return 0;
        const uint32_t idx = uint32_t((ped - base) / size) & 0x1FFFF;
        const uint32_t handle = (*reinterpret_cast<const uint32_t*>(flags + uint64_t(idx) * 4) & 0xFFFE0000u) | idx;
        *step = 1;  // a look inventory
        uint32_t inv = 0xFFFFFFFFu;
        uint8_t created = 0;
        reinterpret_cast<NewInvFn>(g_base + kNewInvRva)(&inv, &created, 2);
        if ((inv & 0xFFFF) == 0xFFFF) return 0;
        *step = 2;  // tied to him
        if (!reinterpret_cast<AttachFn>(g_base + kAttachRva)(ped, inv)) return 0;
        *step = 3;  // filled
        if (!count) reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, nullptr, 0, 0, 0);
        for (uint32_t i = 0; i < count; ++i) reinterpret_cast<FillFn>(g_base + kFillRva)(inv, ped, refs + 2 * i, 0, 0, 0);
        *step = 4;  // built, then put on by the game's own completion
        BuiltCtx built{handle, inv, 0, {0, 0}, {0u, 0u}};
        const uint32_t failedCtx = inv;
        const Delegate onBuilt{&built, g_base + kBuiltRva, g_base + kCopy20Rva, g_base + kNopRva};
        const Delegate onFailed{&failedCtx, g_base + kFailedRva, g_base + kCopy4Rva, g_base + kNopRva};
        if (!reinterpret_cast<BuildFn>(g_base + kBuildRva)(inv, 1, &onBuilt, &onFailed)) return 0;
        *step = 5;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return -1; }
}
// The number of a model by its 64-bit key; kNoModel: the game doesn't know it.
uint32_t guardedModel(uint64_t key) {
    if (!guardOpen()) return kNoModel;
    __try {
        uint32_t n = kNoModel;
        return reinterpret_cast<ModelFn>(g_base + kModelRva)(key, &n, 1) ? n & kNoModel : kNoModel;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return kNoModel; }
}
// A model's look as a key. A fault here is only a "not now".
bool guardedLook(uint32_t model, uint32_t index, uint8_t* key16) {
    if (!guardOpen()) return false;
    __try {
        memset(key16, 0, 16);
        reinterpret_cast<LookFn>(g_base + kLookRva)(key16, model, index);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The whole look on: 1 taken, 0 not yet, -1 a fault.
int guardedEquip(uint64_t ped, const uint8_t* key16) {
    if (!guardOpen()) return 0;
    alignas(16) Delegate none[2] = {};
    __try {
        const uint64_t record = reinterpret_cast<OutfitFn>(g_base + kOutfitRva)(key16);
        if (!readable(record + kStampOff, 8)) return 0;
        const uint64_t stamp = *reinterpret_cast<const uint64_t*>(record + kStampOff);
        return reinterpret_cast<EquipFn>(g_base + kEquipRva)(ped, key16, kWholeLook, stamp, &none[0], &none[1]) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_faulted = true; return -1; }
}
// The body the game goes by for a look (0x0537E320): a byte of its first part; 2 when it has none; -1 unreadable.
int guardedType(uint64_t meta) {
    if (!guardOpen()) return -1;
    __try {
        if (!readable(meta + kLooksCountOff, 12)) return -1;
        if (!*reinterpret_cast<const uint32_t*>(meta + kLooksCountOff)) return 2;
        const uint64_t list = *reinterpret_cast<const uint64_t*>(meta + kLooksOff);
        if (!readable(list, 8)) return -1;
        const uint64_t first = *reinterpret_cast<const uint64_t*>(list);
        return readable(first + kTypeOff, 1) ? *reinterpret_cast<const uint8_t*>(first + kTypeOff) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int guardedWorn(uint64_t meta, Worn* out) {
    if (!guardOpen()) return -1;
    __try {
        if (!readable(meta + kCountOff, 8)) return -1;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
        if (count > kMaxComponents) return -1;
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
            if (!readable(blockAt, 8)) return -1;
            const uint64_t entry = *reinterpret_cast<const uint64_t*>(blockAt) + uint64_t(i % 3) * kEntrySize;
            if (!readable(entry, 16)) return -1;
            const uint64_t def = *reinterpret_cast<const uint64_t*>(entry);
            if (!readable(def + kItemOff, 8)) return -1;
            Worn& w = out[i];
            w.item = *reinterpret_cast<const uint32_t*>(def + kItemOff);
            w.cat = *reinterpret_cast<const uint32_t*>(def + kItemOff + 4);
            w.key.lo = 0;
            w.key.hi = 0;
            const uint64_t rec = *reinterpret_cast<const uint64_t*>(entry + kRecordOff);
            if (!w.item || !readable(rec, kRecordScan + 12)) continue;
            for (uint32_t o = 0; o <= kRecordScan; o += 4) {  // the key, checked: its item, and the 0xFF that ends every key
                const uint8_t* k = reinterpret_cast<const uint8_t*>(rec + o);
                uint32_t item = 0;
                memcpy(&item, k, 4);
                if (item != w.item || k[11] != 0xFF) continue;
                memcpy(&w.key.lo, k, 8);
                memcpy(&w.key.hi, k + 8, 4);
                break;
            }
        }
        return int(count);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// ---- Jason and Lucia --------------------------------------------------------------------------------------------------
// Their own ped, whoever you are playing as; an invalid one when they aren't in the world.
Ped pedOf(int lead) { return guardOpen() ? PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(g_leads[lead].id)) : Ped{}; }
bool here(const Ped& p) { return p.valid() && ENTITY::DOES_ENTITY_EXIST(p) && !PED::IS_PED_DEAD_OR_DYING(p, TRUE); }

uint64_t pedObject(const Ped& p) {
    if (!guardOpen() || !usable() || !here(p)) return 0;
    alignas(16) const uint64_t ref[2] = {p.a, p.b};
    return guardedResolve(ref);
}
uint64_t lookOf(const Ped& p) {
    const uint64_t ped = pedObject(p);
    uint32_t ecs = 0;
    if (ped && readable(ped + kEcsOff, 4)) memcpy(&ecs, reinterpret_cast<const void*>(ped + kEcsOff), 4);
    return ecs ? guardedMeta(ecs) : 0;
}
int bodyType(const Ped& p) { const uint64_t meta = lookOf(p); return meta ? guardedType(meta) : -1; }
bool wornBy(const Ped& p, std::vector<Worn>* out) {
    out->clear();
    if (!guardOpen()) return false;
    const uint64_t meta = lookOf(p);
    if (!meta) return false;
    std::vector<Worn> buf(kMaxComponents);
    const int n = guardedWorn(meta, buf.data());
    if (n < 0) return false;
    out->assign(buf.begin(), buf.begin() + n);
    return true;
}
bool has(const std::vector<Worn>& v, uint32_t item) {
    return std::any_of(v.begin(), v.end(), [item](const Worn& w) { return w.item == item; });
}
bool putOn(const Ped& p, const Key& k) { return guardOpen() && vh::invoke<BOOL>(kWearNative, p, k.lo, k.hi, TRUE) != FALSE; }
void takeOff(const Ped& p, uint32_t item) { if (guardOpen()) vh::invoke<void>(kTakeOffNative, p, item); }

// Asks the game for every piece and waits until they are in, or `seconds` pass. Worker fiber only.
std::vector<char> load(const Ped& p, const std::vector<Key>& keys, double seconds) {
    std::vector<char> in(keys.size(), 0);
    const ULONGLONG t0 = GetTickCount64();
    ULONGLONG nextAsk = 0;
    while (!g_faulted && guardOpen() && here(p)) {
        const ULONGLONG now = GetTickCount64();
        const bool ask = now >= nextAsk;
        if (ask) nextAsk = now + 1000;
        bool all = true;
        for (size_t i = 0; i < keys.size(); ++i) {
            if (!guardOpen()) return in;
            if (in[i]) continue;
            alignas(16) uint8_t k[16] = {};
            memcpy(k, &keys[i].lo, 8);
            memcpy(k + 8, &keys[i].hi, 4);
            if (guardedResident(k)) { in[i] = 1; continue; }
            all = false;
            if (ask) guardedRequest(k);
        }
        if (all || double(now - t0) / 1000.0 >= seconds) break;
        WAIT(100);
    }
    return in;
}
// The outfit the game holds for a lead on top of their wardrobe; 0: none.
uint32_t heldOutfit(uint32_t id) { return guardOpen() && nativeExists(kGetOutfit) ? uint32_t(vh::invoke<int>(kGetOutfit, id)) : 0u; }
void letHold(uint32_t id, uint32_t outfit) {
    if (!guardOpen()) return;
    if (nativeExists(kSetOutfit)) vh::invoke<void>(kSetOutfit, id, outfit);
    logf("held outfit set to %08X", outfit);
}
// Jason's own model as it comes (its first look) on someone. Worker fiber only.
bool wearMan(const Ped& p) {
    if (!guardOpen()) return false;
    static uint64_t man = 0;
    const Ped j = pedOf(JASON);
    if (const uint64_t k = j.valid() && ENTITY::DOES_ENTITY_EXIST(j) ? ENTITY::GET_ENTITY_MODEL(j) : 0) man = k;
    if (!man) man = PERSCHAR::_GET_PERSCHAR_MODEL_NAME(kJason);
    if (!man || !canSwap()) { logf("the man's look: %s", man ? "the game's routines aren't where 1.0.2.1 has them" : "Jason's model isn't known"); return false; }
    const uint32_t model = guardedModel(man);
    alignas(16) uint8_t key[16] = {};
    bool read = false;
    for (int i = 0; i < 3 && !read && model != kNoModel; ++i) { if (i) WAIT(200); if (!guardOpen()) return false; read = guardedLook(model, 0, key); }
    uint32_t id = 0;
    memcpy(&id, key, 4);
    if (!read || !id) { logf("the man's look: model %016llX is number %X, look %08X", (unsigned long long)man, model, id); return false; }
    Key k;
    memcpy(&k.lo, key, 8);
    memcpy(&k.hi, key + 8, 4);
    const bool in = load(p, {k}, 10.0)[0] != 0;
    if (!guardOpen()) return false;
    int r = 0;
    for (int i = 0; i < 20 && !r && !g_faulted && guardOpen() && here(p); ++i) {
        if (i) WAIT(250);
        if (!guardOpen()) return false;
        const uint64_t ped = pedObject(p);
        r = ped ? guardedEquip(ped, key) : 0;
    }
    logf("the man's look %08X of model %016llX: %s, %s", id, (unsigned long long)man, in ? "loaded" : "NOT LOADED", r > 0 ? "taken" : r ? "FAULT" : "refused");
    return r > 0;
}
// Look `index` of a model, as its id; false: it couldn't be read. A fault here is only a "no" (guardedLook). For the sandbox's tab Outfit (slots.h).
bool lookId(uint64_t key, int index, uint32_t* id) {
    *id = 0;
    if (!guardOpen() || !canSwap()) return false;
    const uint32_t model = guardedModel(key);
    alignas(16) uint8_t k[16] = {};
    if (model == kNoModel || !guardedLook(model, uint32_t(index), k)) return false;
    memcpy(id, k, 4);
    return true;
}
// That whole look on somebody, as wearMan() does it: 1 taken, 0 refused, -1 a fault (the addon is off until a restart), -2 the look couldn't be read.
// Worker fiber only.
int lookOn(const Ped& p, uint64_t key, int index) {
    if (!guardOpen() || !canSwap()) return 0;
    const uint32_t model = guardedModel(key);
    alignas(16) uint8_t k[16] = {};
    if (model == kNoModel || !guardedLook(model, uint32_t(index), k)) return -2;
    uint32_t id = 0;
    memcpy(&id, k, 4);
    if (!id) return -2;
    Key kk;
    memcpy(&kk.lo, k, 8);
    memcpy(&kk.hi, k + 8, 4);
    const bool in = load(p, {kk}, 10.0)[0] != 0;
    if (!guardOpen()) return 0;
    int r = 0;
    for (int i = 0; i < 20 && !r && !g_faulted && guardOpen() && here(p); ++i) {
        if (i) WAIT(250);
        if (!guardOpen()) return 0;
        const uint64_t ped = pedObject(p);
        r = ped ? guardedEquip(ped, k) : 0;
    }
    logf("looks: model %016llX look %d (%08X): %s, %s", (unsigned long long)key, index, id, in ? "loaded" : "NOT LOADED", r > 0 ? "taken" : r ? "FAULT" : "refused");
    return r;
}
// Has the game dress someone once, in these {item, style} pairs or from its own record. It lands some frames later.
bool dressOnce(const Ped& p, const std::vector<uint32_t>& refs) {
    if (!guardOpen()) return false;
    if (!canDress()) { logf("normal clothes: the game's dressing isn't where 1.0.2.1 has it"); return false; }
    const uint64_t ped = pedObject(p);
    int step = 0;
    const int r = ped ? guardedDress(ped, refs.data(), uint32_t(refs.size() / 2), &step) : 0;
    if (r <= 0) logf("dressing: %s (step %d)", r ? "FAULT" : "refused", step);
    return r > 0;
}

Ped jason() { return pedOf(JASON); }
Ped played() {  // Jason or Lucia, whoever you are now; an invalid one if you are somebody else
    if (!guardOpen()) return Ped{};
    const Ped me = PLAYER::PLAYER_PED_ID();
    for (int i = 0; i < kLeads; ++i)
        if (const Ped p = pedOf(i); here(p) && p == me) return p;
    return Ped{};
}

// ---- On and off -------------------------------------------------------------------------------------------------------
constexpr int kSameStyle = 100;  // the style he is in, in the suit now chosen
constexpr int kBody = 101;       // nothing about a suit: only Lucia's body, as picked
bool g_hideHair = true;
bool g_together = true;      // 0, - and = change both; off: only the one you play
ULONGLONG g_busyUntil = 0;   // a job is running (a time, so a job that faults can't block the key for good)

// The whole-outfit id tried before this addon: if the game still holds it for him, let go of it. A real mission outfit
// is never touched.
void dropOldOverride(const Lead& L) {
    if (!guardOpen()) return;
    if (nativeExists(kGetOutfit) && nativeExists(kSetOutfit) && uint32_t(vh::invoke<int>(kGetOutfit, L.id)) == kMascotOutfit) {
        vh::invoke<void>(kSetOutfit, L.id, 0u);
        logf("let go of an outfit from before");
    }
}

unsigned suitOnHim(const std::vector<Worn>& v, int suit) {
    unsigned m = 0;
    for (int i = 0; i < kPieces; ++i) if (has(v, kSuits[suit][i].item)) m |= 1u << i;
    return m;
}
unsigned suitOnHim(const std::vector<Worn>& v) {  // of any suit
    unsigned m = 0;
    for (int s = 0; s < kSuitCount; ++s) m |= suitOnHim(v, s);
    return m;
}
int ownClothes(const std::vector<Worn>& v) {  // on his body: what decides whether he is dressed
    int n = 0;
    for (const Worn& w : v) n += w.item && !isSuit(w.item) && coveredBy(w.cat) == BODY;
    return n;
}
// His own clothes back on: from the game's record of his look, then by name. The game does it over some frames. The suit
// can stay on under them: what a style doesn't want comes off later. Worker fiber only.
bool redress(const Lead& L, const Ped& p, std::vector<Worn>* now) {
    for (int way = 0; way < 2 && guardOpen() && !g_faulted && here(p); ++way) {
        std::vector<uint32_t> refs;
        if (way) for (uint32_t it : L.own) { refs.push_back(it); refs.push_back(0); }
        if (way && refs.empty()) break;
        const bool r = dressOnce(p, refs);
        size_t last = 0;
        int still = 0;
        for (int i = 0; r && i < 20 && guardOpen() && (still < 2 || i < 7) && here(p); ++i) {  // at least a second: shoes can come after the shirt
            WAIT(150);
            if (!guardOpen()) return false;
            if (!wornBy(p, now)) return false;
            still = ownClothes(*now) && now->size() == last ? still + 1 : 0;
            last = now->size();
        }
        if (!guardOpen()) return false;
        logf("normal clothes, %s: %s, %d on the body now, " W_SUIT " pieces still on: %X", way ? "by name" : "from the look",
             r ? "started" : "refused", ownClothes(*now), suitOnHim(*now));
        if (ownClothes(*now)) return true;
    }
    return false;
}

void start();
bool manStays();        // keep.h: the male body was picked for Lucia
bool keeps(int lead);   // and a suit that goes back on by itself
bool patching(int lead, const std::vector<Worn>& v);  // patch.h: a piece of it is just going back on
#include "malebody.h"
// Clothes that show: briefs left on Lucia under a suit (1.20 did that) don't count.
bool dressed(int lead, const std::vector<Worn>& v) { return ownClothes(v) > (lead == LUCIA && suitOnHim(v) && hasUndies(v) ? 1 : 0); }

Key keyFor(uint32_t item, uint32_t pack, int gender) {
    return {uint64_t(item) | (uint64_t(pack) << 32), uint32_t((gender << 4) | 1) | (0x0Fu << 16) | (0xFFu << 24)};
}
void noteBefore(int lead, const std::vector<Worn>& now, unsigned had, int man);  // keep.h: the clothes from before the suit
bool dressedSince(int lead, const std::vector<Worn>& now);
bool asBefore(int lead, const std::vector<Worn>& now);
bool ownBack(const Lead& L, const Ped& p, std::vector<Worn>* now, bool exact);
bool manClothes(const Lead& L, const Ped& p, std::vector<Worn>* now);
// Puts one of them in a style. What comes back is what to tell the player.
std::string wear(Lead& L, const Ped& p, int style, std::vector<Worn> now) {
    if (!guardOpen()) return W_NAME ": switched off";
    const std::string name = L.name;
    const bool lucia = &L == &g_leads[LUCIA], bare = kStyles[style].bare;
    // Lucia's head stays on: under it is the man's, not hers.
    const bool headStays = lucia && kStyles[style].mask && !(kStyles[style].mask & HEAD);
    const unsigned want = kStyles[style].mask | (headStays ? unsigned(HEAD) : 0u), had = suitOnHim(now);
    const int suit = std::max(suitFor(L), 0), who = lucia ? LUCIA : JASON;
    const SuitPiece* const kSuit = kSuits[suit];
    const int man = lucia ? inMan(p, now) : 1;  // whose body she is in
    logf("%s: from %X to %s (%X) of " W_SUIT " %d; %d of their own on the body%s", L.name, had, kStyles[style].name, want, suit + 1, ownClothes(now),
         !lucia ? "" : man > 0 ? ", in the man's body" : man ? ", body not clear" : ", in her own body");
    if (!had && ownClothes(now) && !(lucia && man)) {
        L.own.clear();
        for (const Worn& w : now)
            if (w.item && coveredBy(w.cat)) { L.own.push_back(w.item); logf("  their own: %08X, category %08X%s", w.item, w.cat, w.key.lo ? ", keyed" : ""); }
        L.headBare = false;
    }
    noteBefore(who, now, had, man);
    const bool exact = !lucia && !dressedSince(JASON, now), stays = lucia && manStays();
    if (stays && !want && !had && man == 1 && dressed(who, now)) return "Lucia is already in normal clothes, in the male body";
    if (!want && !had && dressed(who, now) && !(lucia && man) && !stays) {
        if (lucia && g_swap.on) swapOver();
        return name + " is already in normal clothes";
    }
    const char* const kObjects = W_NAME ": the game objected, so it's switched off until you restart";
    const std::string unread = W_NAME ": couldn't check " + name + "'s look";
    const char* const kNoBody = W_NAME ": the game wouldn't give Lucia a male body";
    // Half a suit, or only underwear: as herself first. Clothes first, so she is never without. The man's look replaces what is left of the suit,
    // so a piece that stays is no matter.
    auto herFirst = [&]() -> const char* {
        if (!redress(L, p, &now)) return W_NAME ": Lucia couldn't be dressed first";
        for (const Worn& w : now) if (isSuit(w.item)) takeOff(p, w.item);
        WAIT(400);
        return guardOpen() && wornBy(p, &now) ? nullptr : unread.c_str();
    };
    if (stays && !want) {  // the male body, with or without a suit, until it is changed back
        if (man < 0) return W_NAME ": Lucia's look is still loading. Try again in a moment";
        if (man != 1 && (had || ownClothes(now) <= int(hasUndies(now))))
            if (const char* const why = herFirst()) return g_faulted ? kObjects : why;
        const std::vector<Worn> was = now;
        if (manClothes(L, p, &now)) return "Lucia: normal clothes, in the male body";
        if (g_faulted) return kObjects;
        if (man == 1) return W_NAME ": the game didn't take Lucia's " W_SUIT " off. Try again in a moment";
        if (wornBy(p, &now) && present(was, now, false) == int(was.size())) { swapOver(); return std::string(kNoBody) + ". Nothing was changed"; }
        const int r = herself(L, p, &now);
        return g_faulted ? std::string(kObjects) : std::string(kNoBody) + ". " + backSaid(r);
    }
    if (lucia && !want && g_swap.on) {  // her own body, then everything checked against what she wore
        const int r = herself(L, p, &now);
        return g_faulted ? kObjects : backSaid(r);
    }
    if (lucia && !g_tex.build) return "Lucia's " W_SUIT " is fixed, but the game has to be closed and started again first. Nothing was changed on Lucia";
    if (lucia && man < 0) return W_NAME ": Lucia's look is still loading. Try again in a moment";

    // 1: the pieces loaded, before anything changes. They are made for a man's body.
    std::vector<Key> keys;
    std::vector<int> piece;
    unsigned in = 0;
    for (int i = 0; i < kPieces; ++i)
        if (want & (1u << i)) { keys.push_back(keyFor(kSuit[i].item, kSuit[i].pack, 0)); piece.push_back(i); }
    if (want) {
        const std::vector<char> got = load(p, keys, 12.0);
        for (size_t k = 0; k < keys.size(); ++k) {
            if (got[k]) in |= 1u << piece[k];
            else logf("%s NOT LOADED", kSuit[piece[k]].name);
        }
        if (g_faulted) return kObjects;
        if (!guardOpen()) return W_NAME ": switched off";
        if (!here(p)) return W_NAME ": " + name + " left before it was ready";
        if (!in || ((want & BODY) && !(in & BODY))) return W_NAME ": the game didn't load " + name + "'s " W_SUIT ". Nothing was changed";
    }
    // What went wrong undone: the suit off and normal clothes on, before anyone is left without any.
    auto undo = [&](const std::string& what) {
        if (stays && man == 1 && manClothes(L, p, &now)) return what + ". Lucia is in normal clothes, in the male body";
        if (lucia && g_swap.on) {
            const int r = herself(L, p, &now);
            return g_faulted ? std::string(kObjects) : what + ". " + backSaid(r);
        }
        ownBack(L, p, &now, exact);
        if (g_faulted) return std::string(kObjects);
        for (const Worn& w : now) if (isSuit(w.item)) takeOff(p, w.item);
        WAIT(400);
        if (!guardOpen()) return std::string(W_NAME ": switched off");
        if (!wornBy(p, &now)) return unread;
        return what + ". " + name + (dressed(who, now) ? " is in normal clothes" : "'s clothes are off: Player > Wardrobe > Put Clothes Back gives them back");
    };
    dropOldOverride(L);

    // 2: their own clothes, when the style shows them and they are off. For Lucia: the man's body, which comes with clothes.
    if (lucia && want) {
        if (man != 1 && (had || ownClothes(now) <= int(hasUndies(now))))
            if (const char* const why = herFirst()) return g_faulted ? std::string(kObjects) : why == unread.c_str() ? unread : undo(why);
        if (man != 1 || (!bare && !(want & BODY) && !dressed(who, now))) {
            const std::vector<Worn> was = now;
            if (!manOn(L, p, &now)) {
                if (g_faulted) return kObjects;
                if (man != 1 && wornBy(p, &now) && present(was, now, false) == int(was.size())) { swapOver(); return std::string(kNoBody) + ". Nothing was changed"; }
                return undo(kNoBody);
            }
        }
    } else if (!want || (!bare && !(want & BODY) && !ownClothes(now)) || ((want & BODY) && !(want & HEAD) && L.headBare)) {
        if (ownBack(L, p, &now, exact)) L.headBare = false;
        else if (g_faulted) return kObjects;
        else if (!(want & BODY))
            return W_NAME ": couldn't get " + name + "'s clothes back, so the " W_SUIT " stays. Try Player > Wardrobe > Put Clothes Back";
    }

    // 3: the suit's pieces on.
    for (int round = 0; round < 2 && guardOpen() && here(p); ++round) {
        if ((suitOnHim(now, suit) & in) == in) break;
        if (round)  // another suit's piece in the way: off first
            for (const Worn& w : now)
                if (w.item && isSuit(w.item) && suitOf(w.item) != suit) takeOff(p, w.item);
        for (size_t k = 0; k < keys.size(); ++k)
            if ((in & (1u << piece[k])) && !has(now, kSuit[piece[k]].item) && !putOn(p, keys[k])) logf("%s refused", kSuit[piece[k]].name);
        WAIT(600);
        if (!guardOpen()) return W_NAME ": switched off";
        if (!wornBy(p, &now)) return unread;
    }
    if (!guardOpen()) return W_NAME ": switched off";
    const unsigned least = want & BODY ? unsigned(BODY) : want;  // without any of these it didn't work
    if (want && !(suitOnHim(now, suit) & least)) {
        logf("%s: only %X of the " W_SUIT " stayed on, body type %d", L.name, suitOnHim(now, suit), bodyType(p));
        return undo(W_NAME ": the game wouldn't put " + name + "'s " W_SUIT " on");
    }
    // Only a man's body goes without clothes. On Lucia that has to be certain: if not, everything stays on.
    const bool his = !lucia || inMan(p, now) == 1, strip = bare && his;
    if (bare && !strip) logf("not surely the man's body: the clothes stay on");

    // 4: off with the pieces the style leaves out, and with what the others cover, so nothing pokes through.
    const unsigned on = suitOnHim(now, suit);
    int off = 0;
    for (const Worn& w : now) {
        if (!w.item) continue;
        bool away = false;
        if (isSuit(w.item)) {
            // another suit's piece stays only where this suit's isn't on
            for (int s = 0; s < kSuitCount; ++s)
                for (int i = 0; i < kPieces; ++i) away |= kSuits[s][i].item == w.item && (!(want & (1u << i)) || (s != suit && (on & (1u << i))));
        } else if (!his && undies(w.cat)) {
            away = false;
        } else {
            const unsigned c = coveredBy(w.cat);
            const bool hair = g_hideHair && w.key.lo && inList(kHair, w.cat);
            away = (c & on & want) || (strip && c == BODY) || (hair && (on & want & HEAD));
            if (away && (c == HEAD || hair)) L.headBare = true;
            off += away;
        }
        if (away) takeOff(p, w.item);
    }
    WAIT(400);
    if (!guardOpen()) return W_NAME ": switched off";
    if (!wornBy(p, &now)) return unread;
    const unsigned is = suitOnHim(now, suit), others = suitOnHim(now) & ~is;
    if (others) logf("another " W_SUIT "'s pieces still on: %X", others);
    logf("%s: now %X; %d of their own taken off, %d left on the body, %zu components", L.name, is, off, ownClothes(now), now.size());
    std::string msg = name + ": " + (headStays ? W_FULL ", the head stays on" : bare && !strip ? "partial " W_SUIT ", clothes stay on" : kStyles[style].said);
    if (want && g_tex.suits && *g_tex.name(suit)) msg += std::string(" (") + suitTitle(g_tex.name(suit)) + ")";
    for (int i = 0, n = 0; i < kPieces; ++i)
        if ((want & ~is) & (1u << i)) msg += std::string(n++ ? ", " : ", but missing: ") + kSuit[i].name;
    if (is & ~want) msg += " (a " W_SUIT " piece wouldn't come off)";
    if (!want && exact && !asBefore(JASON, now)) msg += ", but some of them may differ. Player > Wardrobe > Put Clothes Back gives them back";
    return msg;
}

// ---- For the sandbox: somebody of Jason's model in one of the suits --------------------------------------------------------
uint64_t leadModel(int lead) {
    if (!guardOpen() || !usable()) return 0;
    const Ped j = pedOf(lead);
    const uint64_t k = j.valid() && ENTITY::DOES_ENTITY_EXIST(j) ? ENTITY::GET_ENTITY_MODEL(j) : 0;
    return k ? k : PERSCHAR::_GET_PERSCHAR_MODEL_NAME(g_leads[lead].id);
}
uint64_t manModel() { return leadModel(JASON); }
// The suit on somebody who was just made; null: done. Worker fiber only.
const char* dressOther(const Ped& p, int suit) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!usable()) return "this game version isn't supported";
    if (!suitThere(suit) || (suit && !g_tex.build)) return "that " W_SUIT " isn't there";
    std::vector<Worn> now;
    for (int i = 0; i < 40 && guardOpen() && here(p) && (!wornBy(p, &now) || now.empty()); ++i) WAIT(100);
    if (!guardOpen()) return "Rykers Mod is off";
    if (now.empty()) return "his look didn't load";
    std::vector<Key> keys;
    for (const SuitPiece& s : kSuits[suit]) keys.push_back(keyFor(s.item, s.pack, 0));
    const std::vector<char> got = load(p, keys, 12.0);
    if (!guardOpen()) return "Rykers Mod is off";
    if (g_faulted || !here(p)) return "the game objected";
    unsigned on = 0;
    for (int round = 0; round < 3 && guardOpen() && (on & 31u) != 31u && here(p); ++round) {
        for (int i = 0; i < kPieces; ++i)
            if (got[size_t(i)] && !(on & (1u << i)) && !putOn(p, keys[size_t(i)])) logf("somebody in " W_SUIT " %d: %s refused", suit + 1, kSuits[suit][i].name);
        WAIT(500);
        if (!guardOpen()) return "Rykers Mod is off";
        if (!wornBy(p, &now)) return "his look couldn't be read";
        on = suitOnHim(now, suit);
    }
    if (!guardOpen()) return "Rykers Mod is off";
    if (!(on & BODY) || !(on & HEAD)) return "the " W_SUIT " wouldn't go on";
    int off = 0;
    for (const Worn& w : now)
        if (w.item && !isSuit(w.item) && ((coveredBy(w.cat) & on) || inList(kHair, w.cat))) takeOff(p, w.item), ++off;
    logf("somebody in " W_SUIT " %d: %X on, %d pieces of clothing off", suit + 1, on, off);
    return nullptr;
}
#include "looks.h"
void chosen(int lead, int style);  // keep.h
void keptNow(int lead, const Ped& p, int style);

void KEROSENE_CALL job(void*) {
    if (!guardOpen()) return;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!usable()) {
        notify(W_NAME ": this game version isn't supported");
        for (Lead& L : g_leads) { L.want = kStay; L.pending = false; }
        if (guardOpen()) g_busyUntil = 0;
        return;
    }
    Ped ped[kLeads];
    bool there[kLeads];
    std::vector<Worn> now[kLeads];
    std::string said, away;
    auto add = [](std::string& to, const std::string& s, const char* between) { to += (to.empty() ? "" : between) + s; };
    int asked = 0, first = -1;  // first: whose style the other one follows when the next one is asked for: the one you play
    for (int i = 0; i < kLeads && guardOpen(); ++i) {
        ped[i] = pedOf(i);
        there[i] = here(ped[i]);
        if (g_leads[i].want == kStay) continue;
        ++asked;
        logf("%s: %s%s", g_leads[i].name, !ped[i].valid() ? "no ped" : there[i] ? "in the world" : "gone or down", ped[i] == me ? ", being played" : "");
        if (there[i] && !wornBy(ped[i], &now[i])) {
            add(said, std::string(W_NAME ": couldn't read what ") + g_leads[i].name + " is wearing", ". ");
            g_leads[i].want = kStay;
            g_leads[i].pending = false;
        } else if (there[i] && (first < 0 || ped[i] == me)) first = i;
    }
    if (!guardOpen()) return;
    if (first >= 0) {
        int next = nextStyle(suitOnHim(now[first]), dressed(first, now[first]));  // by what is really worn: a mission may have changed it
        if (first == LUCIA && next == 3) next = kOff;  // there is no "head off" for her
        for (Lead& L : g_leads) if (L.want == kNext) L.want = next;
    }
    bool fetching = false;
    for (int i = 0; i < kLeads && !g_faulted && guardOpen(); ++i) {
        Lead& L = g_leads[i];
        if (L.want == kStay) continue;
        if (!there[i]) {
            const bool fresh = !L.pending;
            L.pending = L.want != kOff || asked == 1;  // whoever comes back later comes in normal clothes anyway
            if (L.want == kOff) chosen(i, kOff);
            if (!L.pending) L.want = kStay;
            else if (fresh || asked == 1) add(away, L.name, " and ");
            continue;
        }
        L.pending = false;
        g_busyUntil = GetTickCount64() + 90000;
        const unsigned had = suitOnHim(now[i]);
        const bool clothed = dressed(i, now[i]);
        const bool body = L.want == kBody;
        const int style = body ? kOff : L.want == kSameStyle ? styleNow(had, clothed) : L.want;
        L.want = kStay;
        if (body && had) continue;
        if (!RYKERS_SUITS && style != kOff && suitFor(L) < 0) continue;  // none here: the file that brought them has left
        if (!body) chosen(i, style);
        if (style == kOff && !had && clothed && i != first && !(i == LUCIA && g_swap.on && !manStays())) continue;  // nothing to do, and not who it was about
        if (style != kOff && !had && !fetching) { fetching = true; notify("Fetching the " W_FETCH "..."); }
        add(said, wear(L, ped[i], style, now[i]), ". ");
        if (!guardOpen()) return;
        keptNow(i, ped[i], style);
    }
    if (!guardOpen()) return;
    if (!away.empty()) add(said, away + (away.find(" and ") == std::string::npos ? " isn't around, and changes on showing up" : " aren't around, and change on showing up"), ". ");
    if (!said.empty()) notify(said.c_str());
    if (guardOpen()) g_busyUntil = 0;
}
void start() {
    if (!guardOpen()) return;
    g_busyUntil = GetTickCount64() + 60000;
    if (g_api->post_job(g_api->context, W_NAME, job, nullptr) != KEROSENE_OK) {
        g_busyUntil = 0;
        notify(W_NAME ": busy, try again in a moment");
    }
}
// Who 0, - and = are for: both, as far as there is a suit for them; or the one you play (Jason when that's neither).
bool concerns(int lead) {
    if (!RYKERS_SUITS && suitFor(g_leads[lead]) < 0) return false;
    if (!g_together) return lead == (pedOf(LUCIA).valid() && pedOf(LUCIA) == PLAYER::PLAYER_PED_ID() ? LUCIA : JASON) && (lead == JASON || suitFor(g_leads[lead]) >= 0);
    return lead == JASON || suitFor(g_leads[lead]) >= 0;
}
// The next style, or one from the menu.
void askStyle(int style) {
    if (!guardOpen()) return;
    if (GetTickCount64() < g_busyUntil) return logf("still changing: that press doesn't count");
    bool waiting = false, around = false;
    for (int i = 0; i < kLeads; ++i) {
        waiting |= g_leads[i].pending;
        around |= concerns(i) && here(pedOf(i));
    }
    if (waiting && !around) {
        for (Lead& L : g_leads) { L.pending = false; L.want = kStay; }
        return notify(W_NAME ": not waiting any more");
    }
    for (int i = 0; i < kLeads; ++i) if (concerns(i)) g_leads[i].want = style;
    start();
}
// One style, whatever they have on. A press during a change isn't lost (the last one counts), and one while waiting for
// someone keeps waiting.
void askFor(int style, int only = -1) {
    if (!guardOpen()) return;
    const bool busy = GetTickCount64() < g_busyUntil;
    if (busy) logf("still changing: %s comes next", style == kSameStyle ? "the other " W_SUIT "" : kStyles[style].name);
    for (int i = 0; i < kLeads; ++i) {
        Lead& L = g_leads[i];
        if (only >= 0 ? i != only : !concerns(i)) continue;
        if (busy) { if (style != kSameStyle || L.next == kStay) L.next = style; }  // another suit, and a style asked for already: both
        else { L.next = kStay; if (style != kSameStyle || !L.pending || L.want == kStay) L.want = style; }
    }
    if (!busy) start();
}
#include "keep.h"
#include "patch.h"
#include "slots.h"
void KEROSENE_CALL bodyRow(void* man) { if (!guardOpen()) return; if (const char* const why = pickBody(man != nullptr)) notify((std::string(W_NAME ": ") + why).c_str()); }
void KEROSENE_CALL setInStory(void*, int32_t on) { if (!guardOpen()) return; g_inStory = on != 0; g_adopt = g_inStory; }
void KEROSENE_CALL setInMissions(void*, int32_t on) { if (!guardOpen()) return; g_inMissions = on != 0; }
constexpr ULONGLONG g_peeUntil = 0;  // no pee break in the public build
void peeStop(const char*) {}

// ---- Ragdoll ----------------------------------------------------------------------------------------------------------
// The game's own script function for this has no name in the list: 0x54B629567F80CD9A(ped, settings). It sends the event behind
// every knockdown, and answers whether it could. He gets up the normal way. Settings, as read from its body (0x4BE4600): kind
// (joaat: "relax", "script", "explosion"...), least and most milliseconds, then things only the other kinds use, up to +0x80.
// (1.6 used TASK_KNOCKED_OUT: hurt and stuck. 1.7 only filled in the reaction's settings without the event: a one-second stumble.)
// Same rule as the pee break: only while he is the one being played and the game leaves him alone.
struct RagdollSettings {
    uint32_t kind;
    int32_t minMs, maxMs;
    uint32_t rest[61];
};
constexpr uint32_t kRelax = 0x4349E22B;       // joaat("relax")
constexpr int kLimpMinMs = 4000, kLimpMostMs = 8000;

bool knock(const Ped& p) {
    alignas(16) static RagdollSettings r;     // static: still there if the game reads it later
    r = {};
    r.kind = kRelax;
    r.minMs = kLimpMinMs;
    r.maxMs = kLimpMostMs;
    return PED::_0x54B629567F80CD9A(p, (Any)(uintptr_t)&r) != FALSE;
}

constexpr ULONGLONG kLimpMaxMs = 10000, kLimpGiveUpMs = 40000;  // still down on the ground after the first: helped up
ULONGLONG g_limpSince = 0;
Ped g_limpPed;               // who is down
int g_limpHealth = 0;        // what he had; 0: leave it
bool g_limpSeen = false;     // the game has called him limp since
bool g_limpSafe = false;     // made safe from harm by this, so to be undone

const char* limpBlocked(const Ped& p) {
    if (PED::IS_PED_GETTING_INTO_A_VEHICLE(p)) return "not while getting into a vehicle";
    if (!CAM::IS_GAMEPLAY_CAM_RENDERING()) return "not during a cutscene";
    if (PED::IS_PED_SWIMMING(p) || PED::IS_PED_SWIMMING_UNDER_WATER(p) || ENTITY::IS_ENTITY_IN_WATER(p)) return "not in the water";
    if (TASK::IS_PED_GETTING_UP(p)) return "still getting up";
    if (TASK::IS_PED_CUFFED(p) || (!g_peeUntil && PED::IS_PED_USING_ANY_SCENARIO(p, TRUE))) return "not while busy with something else";
    return nullptr;
}
bool riding(const Ped& p) { return PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) != FALSE; }
// Off a motorbike, scooter or the like first; the limp part follows once he is off. KNOCK_PED_OFF_VEHICLE checks for itself
// whether one can fall off this vehicle, and does nothing in a car. A bike it refuses: taken off at the speed he had.
bool offBike(const Ped& p) {
    const bool bike = PED::IS_PED_ON_ANY_BIKE(p) != FALSE;
    PED::KNOCK_PED_OFF_VEHICLE(p);
    if (g_limpSafe) ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);  // after the game's check, before anything moves
    int i = 0;
    for (; i < 16 && guardOpen() && here(p) && riding(p); ++i) WAIT(50);
    if (!guardOpen()) return false;
    bool off = here(p) && !riding(p);
    logf("ragdoll: %s, %s after %d ms", bike ? "on a bike" : "in a vehicle", off ? "knocked off" : "still on it", i * 50);
    if (off || !bike || !here(p)) return off;
    Vector3 v = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const float speed = ENTITY::GET_ENTITY_SPEED(p);
    v.x *= speed; v.y *= speed; v.z *= speed;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    WAIT(0);
    if (!guardOpen()) return false;
    off = here(p) && !riding(p);
    if (off) ENTITY::SET_ENTITY_VELOCITY(p, v);
    logf("ragdoll: taken off the bike: %s", off ? "yes" : "no");
    return off;
}
// It's over: he can be hurt again, and has the health he went down with.
void limpOver(const char* why) {
    if (!g_limpSince) return;
    const Ped p = g_limpPed;
    int health = -1;
    if (g_limpSafe && p.valid() && ENTITY::DOES_ENTITY_EXIST(p)) ENTITY::SET_ENTITY_INVINCIBLE(p, FALSE);
    if (here(p)) {
        health = ENTITY::GET_ENTITY_HEALTH(p);
        if (health > 0 && health < g_limpHealth) ENTITY::SET_ENTITY_HEALTH(p, g_limpHealth, Ped{}, FALSE, FALSE);
    }
    logf("ragdoll: %s after %.1f s, health %d then %d", why, double(GetTickCount64() - g_limpSince) / 1000.0, g_limpHealth, health);
    g_limpSince = 0;
    g_limpSafe = false;
}
void KEROSENE_CALL limpJob(void*) {
    if (!guardOpen()) return;
    const Ped p = played();
    const char* why = nullptr;
    if (!guardOpen()) return;
    if (!usable()) notify(W_NAME ": this game version isn't supported");
    else if (!here(p)) notify("Ragdoll: only while you're playing as Jason or Lucia");
    else if ((why = limpBlocked(p)) != nullptr) {
        char msg[100];
        snprintf(msg, sizeof msg, "Ragdoll: %s", why);
        notify(msg);
    } else {
        if (g_peeUntil) peeStop("ragdoll");
        g_limpPed = p;
        g_limpHealth = ENTITY::GET_ENTITY_HEALTH(p);
        g_limpSafe = ENTITY::GET_ENTITY_CAN_BE_DAMAGED(p) != FALSE;  // already safe (God Mode, a mission): not ours to undo
        g_limpSince = GetTickCount64();
        g_limpSeen = false;
        const bool onIt = riding(p), off = !onIt || offBike(p);
        if (g_limpSafe && here(p)) ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
        const bool sent = off && guardOpen() && here(p) && knock(p);
        for (int i = 0; sent && i < 12 && !g_limpSeen && guardOpen() && here(p); ++i) {
            WAIT(50);
            if (!guardOpen()) break;
            g_limpSeen = PED::IS_PED_RAGDOLL(p) != FALSE;
        }
        if (!guardOpen()) return;
        logf("ragdoll: %s", g_limpSeen ? "down" : sent ? "sent, not seen limp yet" : "the game said no");
        if (!sent) {
            limpOver("didn't go down");
            notify(off ? "Ragdoll: the game said no. Is No Ragdoll on in the F4 menu?" : "Ragdoll: no falling off this vehicle");
        }
    }
    if (guardOpen()) g_busyUntil = 0;
}
void limpUp(const Ped& p, const char* why) {
    logf("ragdoll: stood up (%s)", why);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    g_limpSeen = true;  // so the watch ends it as soon as he is up
}
void askLimp() {
    if (!guardOpen()) return;
    if (GetTickCount64() < g_busyUntil) return logf("still changing: that press doesn't count");
    // Already down, by this or by the game: on his feet.
    const Ped p = played();
    if (usable() && here(p) && CAM::IS_GAMEPLAY_CAM_RENDERING() &&
        (PED::IS_PED_RAGDOLL(p) || (g_limpSince && !g_limpSeen))) return limpUp(p, "key");
    if (g_limpSince) return logf("getting up: that press doesn't count");
    g_busyUntil = GetTickCount64() + 10000;
    if (g_api->post_job(g_api->context, "Ragdoll", limpJob, nullptr) != KEROSENE_OK) {
        g_busyUntil = 0;
        notify(W_NAME ": busy, try again in a moment");
    }
}
// Until he is on his feet again; he never stays down for good.
void limpWatch(ULONGLONG now) {
    static ULONGLONG next = 0;
    if (!g_limpSince || now < g_busyUntil || now < next) return;
    next = now + 250;
    const Ped p = g_limpPed;
    const ULONGLONG t = now - g_limpSince;
    if (!here(p)) return limpOver("gone");
    const bool down = PED::IS_PED_RAGDOLL(p) != FALSE;
    if (down && !g_limpSeen) { g_limpSeen = true; logf("ragdoll: down after %.1f s", double(t) / 1000.0); }
    if (!down && (g_limpSeen || t > kLimpMostMs) && !TASK::IS_PED_GETTING_UP(p)) return limpOver("over");
    if (t >= kLimpGiveUpMs) return limpOver("given up");
    if (down && t >= kLimpMaxMs && !ENTITY::IS_ENTITY_IN_AIR(p) && CAM::IS_GAMEPLAY_CAM_RENDERING()) limpUp(p, "too long");
}
// Vodka turns the mouse sensitivity up 15% on every ] (and down on every [) and saves it. One [ for each of our ] puts it
// back. LarpCity's window has no use for it. Posted keys don't reach GetAsyncKeyState.
void undoSensitivity() {
    const HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w) return;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) return;  // never post keys to another program's window
    PostMessageW(w, WM_KEYDOWN, VK_OEM_4, 0x001A0001);
    PostMessageW(w, WM_KEYUP, VK_OEM_4, LPARAM(0xC01A0001u));
}
void KEROSENE_CALL pickLimp(void*) { if (!guardOpen()) return; askLimp(); }
#include "outbreak.h"

void KEROSENE_CALL pick(void* user) { if (!guardOpen()) return; askStyle(int(reinterpret_cast<intptr_t>(user))); }

// ---- Key and menu -----------------------------------------------------------------------------------------------------
bool gameInFront() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}
#include "aside.h"  // never two of these at once: the public one steps aside for the friends'
void KEROSENE_CALL tick(void*, double dt) {  // both guards first; the version guard asks the game only through the open door
    if (!g_runs || g_faulted) { door::g_open = false; return; }  // shut down (g_runs = false) or faulted: no game calls, no state changes
    static bool running = false;
    const bool open = ask::open(allOver, [](const char* s) { notify(s); });
    const bool checking = !open && !vguard::g_why && ask::state() == ask::CHECKING;  // transient re-check: stay closed this frame, keep effects
    if (!open || vguard::g_why || vguard::tick()) {
        if (running && !checking) { allOver(); running = false; }
        door::g_open = false;
        return;
    }
    if (aside::tick()) {
        if (running) { allOver(); running = false; }
        door::g_open = false;
        return;
    }
    running = true;
    if (GetTickCount64() >= g_busyUntil) {
        bool more = false;
        for (Lead& L : g_leads) if (L.next != kStay) { L.want = L.next; L.next = kStay; more = true; }
        if (more) start();
    }

    static ULONGLONG nextLook = 0;
    const ULONGLONG now = GetTickCount64();
    limpWatch(now);
    keepWatch(now);
    patchWatch(now);
    swapWatch(now);
    outbreak::tick(now, dt);
    if ((g_leads[JASON].pending || g_leads[LUCIA].pending) && now >= nextLook && now >= g_busyUntil) {
        nextLook = now + 2000;
        for (int i = 0; i < kLeads; ++i)
            if (g_leads[i].pending && guardOpen() && here(pedOf(i))) { start(); break; }  // still away: keeps waiting, without another word
    }
}
void forget() { for (Lead& L : g_leads) { L.pending = false; L.want = L.next = kStay; } }
void KEROSENE_CALL status(void*, char* out, uint32_t n) { snprintf(out, n, "%s", g_last); }
bool resting() { return !g_runs || g_faulted || vguard::off() || ask::state() != ask::OPEN || g_aside; }  // also after shutdown: exports must not change state
void KEROSENE_CALL effectsOff(void*, const KeroEventV1*) { if (resting() || !guardOpen()) return; forget(); for (Kept& g : g_kept) g.gave = true; peeStop("effects off"); limpOver("effects off"); outbreak::stop("effects off", false); }
}  // namespace

#include "skins.h"
constexpr int kMaxExportList = 512;  // the most keys or entries an export takes or writes
extern "C" {
// The sandbox (sandbox\suits.h) finds these by name. Worker fiber only.
__declspec(dllexport) uint64_t RykersSuitModel() { if (resting() || !usable()) return 0; return manModel(); }
__declspec(dllexport) const char* RykersDress(uint64_t a, uint64_t b, int suit) { if (resting()) return "Rykers Mod is off";
    if (suit < 0 || suit >= kSuitCount) return "there is no such " W_SUIT "";
    Ped p;
    p.a = a;
    p.b = b;
    return dressOther(p, suit);
}
// Since 1.25, for friends (looks.h). RykersLook may be called on any frame, the others on a worker fiber.
__declspec(dllexport) uint64_t RykersLeadModel(int lead) { if (resting() || !usable()) return 0; return lead == JASON || lead == LUCIA ? leadModel(lead) : 0; }
__declspec(dllexport) int RykersLook(uint64_t a, uint64_t b, uint8_t* out, int most, int* body) {
    if (resting()) return 0;
    if (!out || !body || most < 0 || most > kMaxExportList) return -1;
    Ped p;
    p.a = a;
    p.b = b;
    return lookList(p, out, most, body);
}
__declspec(dllexport) const char* RykersWear(uint64_t a, uint64_t b, const uint8_t* keys, int n, int body) { if (resting()) return "Rykers Mod is off";
    if (!keys || n < 0 || n > kMaxExportList) return "that isn't clothing";
    Ped p;
    p.a = a;
    p.b = b;
    return wearList(p, keys, n, body);
}
__declspec(dllexport) int RykersLacks(uint64_t a, uint64_t b, const uint8_t* keys, int n, int body) { if (resting()) return 0;  // any frame
    if (!keys || n < 0 || n > kMaxExportList) return 0;
    Ped p;
    p.a = a;
    p.b = b;
    return lacksOf(p, keys, n, body);
}
// Since 1.26, for the spawn menu's zombies (sandbox\zombies.h); on any frame.
__declspec(dllexport) const char* RykersZombie(int kind, float x, float y, float z, float heading, int outbreak) { if (resting()) return "Rykers Mod is off";
    Vector3 at{};
    at.x = x;
    at.y = y;
    at.z = z;
    return outbreak::begin(!outbreak, kind, &at, heading);
}
__declspec(dllexport) int RykersZombies(uint64_t* out, int most) { if (resting()) return -1; return outbreak::listDead(out, most); }
__declspec(dllexport) int RykersZombiesSkip() { if (resting()) return 0;
    if (!outbreak::g_on || outbreak::g_small) return 0;
    outbreak::skipAhead(nullptr);
    return 1;
}
__declspec(dllexport) int RykersZombiesEnd() { if (resting() || !usable()) return 0;
    if (!outbreak::g_on) return 0;
    outbreak::stop("the spawn menu", false);
    return 1;
}
__declspec(dllexport) int RykersRest(int on) { if (resting()) return 0; outbreak::g_rest = on != 0; return 1; }  // since 1.27: the zombies stand still with everybody else
// Since 1.27, for the spawn menu's tabs Outfit and Player Model (sandbox\outfit.h); on any frame. Where a text comes back: why not, null: it's on its way.
__declspec(dllexport) int RykersOutfits() { if (resting()) return 0; return 2; }  // which version of these there is: 2 (1.28) has the clothes below as well
__declspec(dllexport) const char* RykersSuitOf(int lead, int nth, int* suit) { if (resting() || !suit) return nullptr; return suitNamed(lead, nth, suit); }
__declspec(dllexport) const char* RykersStyleOf(int lead, int style) { if (resting()) return nullptr; return styleNamed(lead, style); }
__declspec(dllexport) int RykersOutfitNow(int lead, int* out, int n) { if (resting() || !out || n < 6) return 0; return outfitNow(lead, out, n); }
__declspec(dllexport) const char* RykersOutfitPick(int lead, int suit, int style) { if (resting()) return "Rykers Mod is off"; return pickOutfit(lead, suit, style); }
__declspec(dllexport) const char* RykersBodyPick(int man) { if (resting()) return "Rykers Mod is off"; return pickBody(man != 0); }
__declspec(dllexport) void RykersOutfitKeep(int on) { if (resting()) return; keepOn(on); }  // sandbox is on: said every second or so
// Since 1.28, for the clothes in the tab Outfit and the whole looks of other people (sandbox\outfit.h, slots.h here). RykersWornNow and RykersSlotOf on any
// frame, the others on a worker fiber. Where a text comes back: why not; null: done.
__declspec(dllexport) int RykersWornNow(uint64_t a, uint64_t b, uint8_t* out, int most) {
    if (resting()) return -1;
    if (!out || most < 0 || most > kMaxExportList) return -1;
    Ped p;
    p.a = a;
    p.b = b;
    return wornNow(p, out, most);
}
__declspec(dllexport) int RykersSlotOf(uint32_t cat) { if (resting()) return 0; return slotOf(cat); }
__declspec(dllexport) const char* RykersSlotWear(uint64_t a, uint64_t b, const uint8_t* key12) {
    if (resting()) return "Rykers Mod is off";
    Ped p;
    p.a = a;
    p.b = b;
    return key12 ? slotWear(p, key12) : "that isn't clothing";
}
__declspec(dllexport) const char* RykersSlotOff(uint64_t a, uint64_t b, uint32_t item) {
    if (resting()) return "Rykers Mod is off";
    Ped p;
    p.a = a;
    p.b = b;
    return slotOff(p, item);
}
__declspec(dllexport) int RykersLooksOf(uint64_t model, int most) { if (resting() || !usable()) return 0; return looksOf(model, most); }
__declspec(dllexport) const char* RykersLookWear(uint64_t a, uint64_t b, uint64_t model, int index) {
    if (resting()) return "Rykers Mod is off";
    Ped p;
    p.a = a;
    p.b = b;
    return lookWear(p, model, index);
}
// For the sandbox: 1 when this file does nothing now (switched off, or it stepped aside for another one like it), so that another one is asked instead
__declspec(dllexport) int RykersAside() { return !g_runs || resting(); }
// Which keys this file reads as it is set now, for the sandbox's own key choice (sandbox\keybind.h). Null: not this one. Any frame.
__declspec(dllexport) const char* RykersKeyUsed(int vk) {
    if (!vk || !g_runs || resting()) return nullptr;
    return g_pack && g_pack->keyUsed ? g_pack->keyUsed(vk) : nullptr;
}
// The ragdoll for the sandbox's key (sandbox\ragdollkey.h). key: which one was pressed, for the sound of the mouse in undoSensitivity.
__declspec(dllexport) void RykersRagdoll(int key) {
    if (!g_runs || resting() || !guardOpen()) return;
    if (key == VK_OEM_6) undoSensitivity();
    askLimp();
}
// The seam for suits (suitseam.h). 1: joined; 0: not now, or never.
__declspec(dllexport) int RykersSuitsJoin(const RykersSuitPackV1* p) {
    if (!g_runs || resting() || g_pack || !p || p->size < sizeof *p || !p->suits || !p->name || !p->ready || !p->build) return 0;
    g_pack = p;
    g_tex.suits = p->suits, g_tex.name = p->name, g_tex.ready = p->ready, g_tex.build = p->build;
    logf("a file with looks of its own has joined");
    return 1;
}
__declspec(dllexport) void RykersSuitsLeave(const RykersSuitPackV1* p) {
    if (!p || p != g_pack) return;
    forget();
    g_pack = nullptr;
    g_tex = {};
    if (g_runs) logf("it has left");
}
// For the sandbox's tool Skin (sandbox\skin.h, skins.h); worker fiber only. RykersSkins what: 0 how many looks their model has, 1 which they wear now,
// 2 which they wore before the first change; -1 not known, -2 not them (the player, Jason, Lucia, the suits), -3 not this game version. RykersSkin: null, on.
__declspec(dllexport) int RykersSkins(uint64_t a, uint64_t b, int what) {
    if (!g_runs || resting()) return -1;
    if (!usable()) return -3;
    Ped p;
    p.a = a;
    p.b = b;
    return skinsOf(p, what);
}
__declspec(dllexport) const char* RykersSkin(uint64_t a, uint64_t b, int look) {
    if (!g_runs || resting()) return "not now";
    if (!usable()) return "this game version isn't supported";
    Ped p;
    p.a = a;
    p.b = b;
    return skinPut(p, look);
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    snprintf(out->id, sizeof out->id, "%s", W_ID);
    snprintf(out->name, sizeof out->name, "%s", W_PAGE);
    snprintf(out->version, sizeof out->version, RYKERS_PUBLIC ? "0.10.1" : "1.28");  // the public one goes by the mod's number
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(api, item_set_saved)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    if (vguard::start(api, W_PAGE, allOver)) { g_runs = true; return KEROSENE_OK; }  // off: one F4 row says why, and nothing else of the addon runs
    if (aside::start()) { g_runs = true; return KEROSENE_OK; }
    void* c = api->context;
    const KeroMenu page = api->menu_create(c, W_PAGE);
    vguard::keep(page);
    aside::g_page = page;
    readSwap();
    readKeep();
    api->add_action(c, page, "Lucia: Male Body", "She keeps the male body until you pick Herself.", bodyRow, reinterpret_cast<void*>(intptr_t(1)));
    api->add_action(c, page, "Lucia: Herself", "Her own body and clothes.", bodyRow, nullptr);
    api->add_action(c, page, "Ragdoll", "You go limp, unhurt, and get up by yourself. Again: up at once. Its key is ] until you change it: Options, Ragdoll Key, in the spawn menu.", pickLimp, nullptr);
    api->item_set_saved(c, api->add_toggle(c, page, "In Story", "Keep the suit and the male body on in the story too, and put them back when the game changes them. Off: nothing is kept outside the sandbox.", 0, setInStory, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "In Missions", "Keep them on during missions too, over a mission's own clothes. Off: a mission's outfit waits instead.", 0, setInMissions, nullptr), 1);
    api->add_action(c, page, "Zombie Outbreak: Stop It All", "Zombies, police, groups, fires and wrecks gone, the power and the traffic back, and people calm again.", outbreak::pickStop, nullptr);
    api->add_action(c, page, "Zombie Outbreak: Skip Ahead", "On to the next stage at once. At the last one: the power goes for good.", outbreak::skipAhead, nullptr);
    api->add_info(c, page, "Zombie Outbreak: Now", "How far it is.", outbreak::status, nullptr);
    api->item_set_saved(c, api->add_list(c, page, "Zombies And You", "Whether they come for you as well. You get hurt, but never turn.", outbreak::kYouNames, 3, 1, outbreak::setYou, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Outbreak Speed", "How fast it gets worse. Normal: riots after about 5 minutes, the city has fallen after 7, the army's last stand after 13, the dead world after 25.", outbreak::kPaceNames, 4, 1, outbreak::setPace, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Outbreak Size", "The most zombies at once. Fewer helps a slow PC.", outbreak::kMostNames, 3, 1, outbreak::setMost, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Bitten Become Arcade Zombies", "Off: they turn in their own body and clothes.", 1, outbreak::setSwap, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Helicopters And Jets", "Helicopters from about 2:30, jets from about 4:30, and airliners that don't make it. Fewer and fewer later on.", 1, outbreak::setAir, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Bombs And Distant Blasts", "Never close to you, your car or a mission's people.", 1, outbreak::setBombs, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Survivor Groups And The Army", "Armed groups that join you or go for you, and soldiers with tanks later on. Those who join follow you, in your car or in their own.", 1, outbreak::setGroups, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Extra People And Cars", "People who come running, cars that flee, patrol cars and police vans. Off helps a slow PC.", 1, outbreak::setExtra, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Power Cuts", "The lights fail through the first night. After a day of the game's clock the power is gone, until the outbreak ends.", 1, outbreak::setBlackouts, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Big Fires And Smoke", "Flames from windows and roofs, smoke over the city, haze. Off helps a slow PC.", 1, outbreak::setSmoke, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Spread On The Map", "Where it has got to, see-through over the map. Try another if it doesn't look right.", outbreak::kMapNames, 4, 0, outbreak::setMap, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Keep My Criminal Profile", "Killing during an outbreak doesn't cost you your good name: crimes don't count while it runs.", 1, outbreak::setKarma, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "No Stars During An Outbreak", "You don't get a wanted level while it runs. Put back when it stops.", 1, outbreak::setStars, nullptr), 1);
    api->add_info(c, page, "Last Result", W_LAST, status, nullptr);
    api->register_tick(c, tick, nullptr);
    api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, effectsOff, nullptr);
    g_runs = true;
    logf("ready: %s, %s", usable() ? "game build supported" : "this game build isn't supported", canSwap() ? "can dress both" : canDress() ? "can dress Jason only" : "can't put clothes back");
    return KEROSENE_OK;
}
}
namespace {
void allOver() {  // idempotent: also called when the guard closes and on shutdown
    const bool was = g_cleanup;
    g_cleanup = true;
    const door::Through through;  // putting things away may call the game even though the guard isn't open
    forget();
    limpOver("switched off"); outbreak::stop("switched off", false); outbreak::letGoKarma();
    g_cleanup = was;
}
}  // namespace
extern "C" {
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    const bool ran = g_runs;
    g_runs = false;
    g_pack = nullptr, g_tex = {};
    if (g_aside) { door::g_open = false; return; }
    const bool cut = vguard::shutdown(nullptr);
    if (ran && !g_faulted && (!cut || vguard::g_why != vguard::NONE)) allOver();
    door::g_open = false;
}
}
RYKERS_PUBLIC_MARK  // sandbox\public.h, through guard.h
