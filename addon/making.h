// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Making a person or a vehicle through the game's own async call. Included inside a namespace by outbreak.h and sandbox\menu.h; whoever
// includes it has usable(), readable(), same(), g_base and kImageSize.
//
// Follows spawn.cpp of the MIT-licensed Kerosene (kit\KEROSENE-LICENSE).

// ---- Making a ped -----------------------------------------------------------------------------------------------------
// An async call of the game's: it needs the type token of the script program it runs in, and answers through a task that is
// held (pinned) until it is done. Worker fiber only.
constexpr uint64_t kPinRva = 0x0381A110, kUnpinRva = 0x0205D410;
const uint8_t kPinSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0xD7};
const uint8_t kUnpinSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x39, 0x00};
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull, kCreatePed = 0x84FAC91ED5FE7B56ull;
constexpr uint64_t kVehicleTask = 0xB160382E3F59FF92ull, kCreateVehicle = 0xE964952958DEF7B3ull;
constexpr uint64_t kObjectTask = 0x5A67CA801EB43EC7ull, kCreateObject = 0xB5D931480F975EE7ull;
int g_slot = -1;  // the game's TLS slot

uint64_t rd64(uint64_t p) { return readable(p, 8) ? *reinterpret_cast<uint64_t*>(p) : 0; }
uint32_t rd32(uint64_t p) { return readable(p, 4) ? *reinterpret_cast<uint32_t*>(p) : 0; }
uint64_t blockAt(int slot) { return rd64(__readgsqword(0x58) + uint64_t(slot) * 8); }  // asked anew each time: a fiber can change thread
bool inImage(uint64_t p) { return p >= g_base && p < g_base + kImageSize; }

uint64_t programVia(int slot) {
    if (!guardOpen()) return 0;
    const uint64_t blk = blockAt(slot), ctx = blk ? rd64(blk + 0x1478) : 0;
    const uint64_t vt = ctx ? rd64(ctx) : 0, f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
    if (!f4 || !inImage(f4)) return 0;
    const uint64_t prog = reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx);
    const uint32_t count = prog ? rd32(prog + 0x144) : 0;
    return count > 0 && count <= 64 && readable(rd64(prog + 0x148), 24) ? prog : 0;
}
uint64_t program() {
    if (g_slot >= 0)
        if (const uint64_t p = programVia(g_slot)) return p;
    for (int k = 0; k < 128; ++k)
        if (const uint64_t p = programVia(k)) {
            g_slot = k;
            return p;
        }
    return 0;
}
bool holds(uint64_t prog, uint32_t token, uint64_t type) {  // the record the game finds for `token` in `prog` is of `type`: a program freed and another put where it was isn't
    const uint64_t tab = rd64(prog + 0x148);
    const uint32_t count = rd32(prog + 0x144);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        const uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) return false;
        const uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (token < base || token >= end) continue;
        const uint64_t rec = rd64(rd64(e) + 0x30) + uint64_t(token - base) * 136 + 0x10;
        return readable(rec, 8) && *reinterpret_cast<const uint64_t*>(rec) == type;
    }
    return false;
}
ULONGLONG g_scanBy = 0;  // builtin.h: a look through other scripts' types ends then (0: no limit, as ever)
bool scanOver() { return g_scanBy && GetTickCount64() >= g_scanBy; }
uint32_t tokenFor(uint64_t prog, uint64_t type) {
    static uint64_t progs[3] = {};
    static uint32_t toks[3] = {};
    const int which = type == kVehicleTask ? 1 : type == kObjectTask ? 2 : 0;
    uint64_t& cProg = progs[which];
    uint32_t& cTok = toks[which];
    if (cTok && prog == cProg && holds(prog, cTok, type)) return cTok;
    static uint64_t missed[3][3] = {};  // a program known to have none: asked again only when it isn't the same any more
    const uint64_t tab = rd64(prog + 0x148);
    const uint32_t count = rd32(prog + 0x144);
    if (missed[which][0] == prog && missed[which][1] == tab && missed[which][2] == count) return 0;
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        const uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        const uint64_t recs = rd64(rd64(e) + 0x30);
        const uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            if (scanOver()) return 0;  // not looked through: not marked as having none
            const uint32_t n = std::min<uint32_t>(1024, end - first);
            const uint64_t blk = recs + uint64_t(first - base) * 136;
            if (!readable(blk, size_t(n) * 136)) break;
            for (uint32_t t = 0; t < n; ++t)
                if (*reinterpret_cast<uint64_t*>(blk + uint64_t(t) * 136 + 0x10) == type) {
                    cProg = prog;
                    return cTok = first + t;
                }
        }
    }
    missed[which][0] = prog, missed[which][1] = tab, missed[which][2] = count;
    return 0;
}
int g_sixmTold = -1;  // the tests say it: 1 SixM is there, 0 it isn't
bool sixmIn() { return g_sixmTold >= 0 ? g_sixmTold != 0 : GetModuleHandleW(L"sixm_host.dll") || GetModuleHandleW(L"sixm.dll"); }
#ifdef MAKING_DIAG  // read-only logging next to SixM (diag.h): read only, says where the create types are
void diagStart(uint64_t type);
void diagAfter(uint64_t type, uint64_t prog, uint32_t token, uint64_t lent);
#define MAKING_DIAG_DO(x) x
#else
#define MAKING_DIAG_DO(x)
#endif
#include "lend.h"
#ifdef MAKING_DIAG
#include "diag.h"
#endif
uint64_t resolveStrong(uint32_t handle) {
    const uint64_t blk = blockAt(g_slot), heap = blk ? rd64(blk + 0x1470) : 0;
    if (!heap) return 0;
    const uint64_t slots = rd64(heap + 0x1610);
    const uint32_t stride = rd32(heap + 0x161C);
    if (!slots || !stride) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}
bool answered(Entity* out, const char** why, uint64_t lent = 0) {  // asks (as lend.h says), and waits for the answer
    if (!guardOpen()) { *why = "switched off"; return false; }
    const uint64_t task = callLent(lent);
    *why = "no task came back";
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_base + kPinRva)(holder, reinterpret_cast<void*>(task));
    *why = "couldn't hold the task";
    if (!uint32_t(holder[0])) return false;
    for (int frame = 0; frame < 300; ++frame) {
        if (!guardOpen()) { *why = "switched off"; return false; }
        const uint64_t t = resolveStrong(uint32_t(holder[0]));
        if (t && readable(t, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(t);
            if (((q[2] >> 16) & 0xFF) == 5) {
                const uint64_t err = q[4], a = q[5], b = q[6];
                if (!guardOpen()) { *why = "switched off"; return false; }
                reinterpret_cast<void (*)(void*, void*)>(g_base + kUnpinRva)(holder, nullptr);  // only once it is done
                *why = err ? "the game refused" : "nothing in the answer";
                if (err) return false;
                out->a = a;
                out->b = b;
                return out->valid();
            }
        }
        WAIT(0);
    }
    *why = "it never finished";  // left pinned: letting go of a running task corrupts the game's memory
    return false;
}
#ifdef MAKING_BUILTIN
#include "builtin.h"  // next to SixM only: the other ways to make a thing, one after the other
#endif

// Every prop, person and vehicle a script makes takes a place in one table of the game, and the game stops itself when that is full: the crash on
// the way to Construct. So: how many places are free, or -1 if that can't be read. sandbox\room.h makes the table bigger.
constexpr uint64_t kRoomRva = 0x7BC4FD8, kRoomCodeRva = 0xCB594D;  // the table, and the code that takes a place in it
const uint8_t kRoomCode[] = {0x48, 0x8B, 0x0D, 0x84, 0xF6, 0xF0, 0x06, 0x40, 0x8A, 0xAC, 0x24};
constexpr int kRoomKeep = 60, kRoomSpare = 16;  // left for the game's own scripts, and for what is on its way; never less than 16 (SixM's)
constexpr uint32_t kRoomNone = 0x1FFFE;  // the free list's end: the game stops itself (int3 at +0xCB5A5B) when it takes from it. rax held it in all three crashes
int g_roomEmpty = 0;  // how often the free list was empty while the count still showed room
int roomIn(uint64_t t, int* all) {  // the table: +8 size of one, +0xC how many, +0x10 used, +0x20 the first free place (low 32 bits)
    const uint32_t stride = t ? rd32(t + 8) : 0, size = t ? rd32(t + 12) : 0, used = t ? rd32(t + 16) : 0, head = t ? rd32(t + 0x20) : 0;
    if (stride != 0x78 || size < 16 || size > 0x1FFFE || used > size) return -1;
    if (all) *all = int(size);
    if (head != kRoomNone) return int(size - used);
    if (size - used > uint32_t(kRoomSpare) && g_roomEmpty++ < 5) logf("room: the game's free list is empty though %u of %u places count as free: no more", size - used, size);  // "used" doesn't count every place that is gone
    return 0;
}
int roomLeft(int* all = nullptr) {
    static int known = 0;
    if (!usable()) return -1;
    if (!known) known = same(kRoomCodeRva, kRoomCode, sizeof kRoomCode) ? 1 : -1;
    return roomIn(known > 0 ? rd64(g_base + kRoomRva) : 0, all);
}
bool roomFor(int keep = kRoomKeep) {
    const int n = roomLeft();
    return n < 0 || n > std::max(keep, kRoomSpare);
}
constexpr const char* kNoRoom = "the game has no room for more things";

void makeCells(bool car, uint64_t key, Vector3 at, float heading, uint64_t* out) {  // the 14 cells of CREATE_PED and CREATE_VEHICLE; the last, the type token, is the caller's
    uint64_t cells[14] = {key, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, 0};
    memcpy(&cells[1], &at, 16);
    memcpy(&cells[3], &heading, 4);
    if (car) {  // a different block
        const uint64_t c[14] = {key, 0, 0, 0xFFFFFFFF00000000ull, 0, 0, 0, 0x10100, 0, 0, 0xBF80000000000000ull, 0, 0, 0};
        memcpy(cells, c, sizeof cells);
        memcpy(&cells[4], &at, 12);
        memcpy(&cells[6], &heading, 4);
    }
    memcpy(out, cells, sizeof cells);
}
void (*g_onMake)(uint64_t key, const Entity* made) = nullptr;  // told before (null) and after: the game has somebody in the world some frames before it answers
bool make(bool car, uint64_t key, Vector3 at, float heading, Entity* out, const char** why) {
    *out = Entity{};
    if (!guardOpen()) { *why = "switched off"; return false; }
#ifdef MAKING_BUILTIN
    InMake busy(out);
#endif
    struct Tell {
        uint64_t key; const Entity* out;
        Tell(uint64_t k, const Entity* o) : key(k), out(o) { if (g_onMake) g_onMake(k, nullptr); }
        ~Tell() { if (g_onMake) g_onMake(key, out); }
    } tell(key, out);
    *why = kNoRoom;
    if (!roomFor()) return false;
#ifdef MAKING_BUILTIN
    if (waysWanted(car ? kVehicleTask : kPedTask)) {  // SixM is there and the script we run in has no type for it
        uint64_t c[14];
        makeCells(car, key, at, heading, c);
        return waysMake(car ? 1 : 0, key, at, c, 14, out, why);
    }
#endif
    *why = "this game version isn't known";
    if (!guardOpen() || !usable() || !same(kPinRva, kPinSig, sizeof kPinSig) || !same(kUnpinRva, kUnpinSig, sizeof kUnpinSig)) return false;
    uint64_t lent = 0;
    const uint32_t token = tokenHere(car ? kVehicleTask : kPedTask, &lent, why);
    if (!guardOpen() || !token) return false;
    uint64_t cells[14];
    makeCells(car, key, at, heading, cells);
    cells[13] = token;
    nativeInit(car ? kCreateVehicle : kCreatePed);
    for (uint64_t c : cells) nativePush64(c);
    return answered(out, why, lent);
}
// A thing. ViceHook's spawnObject leaves all the switches off (the same 11 cells, read from ViceHook 0.3.3); here they can be set: moves = [5] of the native, more = [6].
bool makeObject(uint64_t key, Vector3 at, bool moves, bool more, Entity* out, const char** why, int keep = kRoomKeep) {
    *out = Entity{};
    if (!guardOpen()) { *why = "switched off"; return false; }
#ifdef MAKING_BUILTIN
    InMake busy(out);
#endif
    *why = kNoRoom;
    if (!roomFor(keep)) return false;
#ifdef MAKING_BUILTIN
    if (waysWanted(kObjectTask)) {
        uint64_t c[11] = {key, 0, 0, 0, 1, 0, moves, more, 0, 0, 0};
        memcpy(&c[1], &at, 16);
        return waysMake(2, key, at, c, 11, out, why);
    }
#endif
    *why = "this game version isn't known";
    if (!guardOpen() || !usable() || !same(kPinRva, kPinSig, sizeof kPinSig) || !same(kUnpinRva, kUnpinSig, sizeof kUnpinSig)) return false;
    uint64_t lent = 0;
    const uint32_t token = tokenHere(kObjectTask, &lent, why);
    if (!guardOpen() || !token) return false;
    uint64_t cells[11] = {key, 0, 0, 0, 1, 0, moves, more, 0, 0, token};
    memcpy(&cells[1], &at, 16);
    nativeInit(kCreateObject);
    for (uint64_t c : cells) nativePush64(c);
    return answered(out, why, lent);
}

// ---- Why a thing won't move ---------------------------------------------------------------------------------------------
// The game wakes a thing only if none of its "fixed" marks is set (game+0x3BE1810). There are five; FREEZE_ENTITY_POSITION knows only the first one.
// `unfix` takes the others off through the game's own function for it (slot 0x1D8 of the thing's physics part, the one FREEZE_ENTITY_POSITION calls; the third
// argument is the reason). Read from build 1.0.2.1, and used on no other: usable().
constexpr uint64_t kInnerRva = 0x7BA630, kPartRva = 0x50BB780;
struct Fixed {
    uint64_t thing = 0, part = 0, inst = 0;
    int type = -1, kind = -1;  // type 4: an object. kind: 1 moves, 2 sleeps, 3 never moves
    uint8_t f31 = 0, f36 = 0, fB0 = 0, i18 = 0, i154 = 0;
    bool any() const { return (f31 & 0x41) || (f36 & 6) || (i18 & 0x20); }
};
Fixed fixedBy(const Entity& e) {
    Fixed f;
    if (!guardOpen() || !usable()) return f;
    Entity copy = e;
    const uint64_t p = reinterpret_cast<uint64_t (*)(Entity*)>(g_base + kInnerRva)(&copy);
    if (!readable(p, 0xC0)) return f;
    f.thing = p;
    f.type = *reinterpret_cast<uint8_t*>(p + 0x30);
    f.f31 = *reinterpret_cast<uint8_t*>(p + 0x31);
    f.f36 = *reinterpret_cast<uint8_t*>(p + 0x36);
    f.fB0 = *reinterpret_cast<uint8_t*>(p + 0xB0);
    f.inst = rd64(p + 0x38);
    if (f.inst && readable(f.inst, 0x160)) {
        f.i18 = *reinterpret_cast<uint8_t*>(f.inst + 0x18);
        f.i154 = *reinterpret_cast<uint8_t*>(f.inst + 0x154);
        f.kind = *reinterpret_cast<uint8_t*>(f.inst + 0x156);
    } else
        f.inst = 0;
    f.part = reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kPartRva)(rd32(p + 0x9C));
    return f;
}
bool unfix(const Entity& e, int what = 15) {  // 1, 2, 4: the reasons 1 to 3, 8: "until something hits it". False: not a thing, or the game isn't known
    if (!guardOpen()) return false;
    const Fixed f = fixedBy(e);
    if (f.type != 4 || !f.part || !f.inst) return false;
    const uint64_t vt = rd64(f.part), fn = vt && inImage(vt) ? rd64(vt + 0x1D8) : 0;
    if (!fn || !inImage(fn)) return false;
    for (int reason = 1; reason < 4; ++reason)
        if (what & 1 << (reason - 1)) reinterpret_cast<void (*)(uint64_t, uint8_t, uint32_t, uint64_t)>(fn)(f.part, 0, uint32_t(reason), 0);
    if ((what & 8) && (f.f31 & 0x40)) _InterlockedAnd8(reinterpret_cast<char*>(f.thing + 0x31), char(0xBF));
    return true;
}
