// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// vodka_draw_bridge.h - the mod's side of the Vodka draw bridge, protocol 1.1 (vodkadraw\BRIDGE.md, PROTO.md; 1.1: LIVING-MAPS.md 3).
// The mod says WHAT to draw and WHERE in the world; Vodka draws it into the game's frame with the game's own camera,
// read on Vodka's side. Nothing in here sends anything anywhere: one block of memory in this process, exported by
// vodka.exe ("VodkaDrawBridgeV1"). The same layout as larp-gpu src\drawbridge.rs (its tests check the offsets).
//
// C++17 (Sandbox builds with /std:c++17): no std::atomic_ref, so plain loads and stores go through volatile (x64:
// MSVC's /volatile:ms gives them acquire and release order) and read-modify-writes through the Interlocked functions.
#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vdb {

constexpr uint32_t kMagic = 0x42444B56;  // "VKDB"
constexpr uint16_t kMajor = 1, kMinor = 1;
constexpr uint32_t kSlots = 4, kMaxItems = 4096, kMaxMeshes = 1024, kNameBytes = 192;
constexpr uint32_t kNoSlot = 0xFFFFFFFFu;

enum MeshState : uint32_t { FREE = 0, REQUESTED = 1, LOADING = 2, READY = 3, FAILED = 4, RELEASE = 5 };
enum ItemFlags : uint32_t { MOVING = 1u << 0, NO_DEPTH_TEST = 1u << 1, HIDDEN = 1u << 2,
                            SPLIT = 1u << 3 /* a map: not the parts that have an item of their own */, PART = 1u << 4 /* one part; bits 8-15 its skin, 16-31 its number */,
                            LIGHT = 1u << 5 /* no mesh: a map's own lamps, lit by Vodka; bits 16-31 a line of its lights file (from 1), 0 all; key: strength as a float's bits */ };
inline uint32_t partFlags(int part, int skin) { return PART | uint32_t(skin & 255) << 8 | uint32_t(part) << 16; }
enum VodkaFlags : uint32_t { CAMERA_OK = 1u << 0, DRAWING = 1u << 1, UPSCALER_SEEN = 1u << 2, TICKS_OK = 1u << 3, LOADER_OK = 1u << 4, PARTS_OK = 1u << 5, LIGHTS_OK = 1u << 6 };
inline bool partsOk(const uint32_t& flags, uint16_t minor) { return minor >= 1 && (*reinterpret_cast<const volatile uint32_t*>(&flags) & PARTS_OK); }  // an older Vodka would draw the whole map once a part
inline bool lightsOk(const uint32_t& flags, uint16_t minor) { return minor >= 1 && (*reinterpret_cast<const volatile uint32_t*>(&flags) & LIGHTS_OK); }  // it can light a map by itself this frame
enum MeshError : uint32_t { E_NAME = 1, E_NOT_FOUND = 2, E_BAD_FILE = 3, E_BUDGET = 4, E_TOO_BIG = 5, E_NO_FOLDER = 6 };
constexpr uint16_t kBuiltinCube = 0;  // mesh 0: Vodka's own 1 m cube with coloured faces, always READY, generation 0

struct Header {                       // 256 bytes. V = written by Vodka only, M = written by the mod only.
    uint32_t magic;                   // V, written last
    uint16_t major, minor;            // V
    uint32_t header_bytes, item_bytes, mesh_bytes, slot_count, max_items, max_meshes;  // V, for checking
    uint64_t game_tick_addr;          // V: address of the game's live tick dword (0 = unknown; then tick matching is off)
    uint32_t vodka_flags;             // V: VodkaFlags
    uint32_t vodka_error;             // V: last refusal (PROTO.md), 0 none
    uint32_t render_tick;             // V: the render tick of the last frame drawn
    uint32_t drawn_items;             // V: items drawn in that frame
    uint32_t picked_tick;             // V: the game tick of the slot used for it
    uint32_t frames_drawn;            // V
    uint32_t client_claim;            // M: 0 free; a client takes it with compare-exchange 0 -> its token
    uint32_t client_version;          // M: (major << 16) | minor the client speaks
    uint32_t client_enable;           // M: 1 draw, 0 draw nothing (online guard, unload, leaving sandbox...)
    uint32_t latest_slot;             // M: newest complete slot, kNoSlot before the first
    uint64_t client_heartbeat_ms;     // M: GetTickCount64() at the client's last publish; older than 10 s = nothing drawn
    uint32_t mesh_requests;           // M: +1 after each REQUESTED/RELEASE
    uint32_t reserved0;
    uint8_t reserved[160];
};
struct MeshEntry {                    // 256 bytes
    uint32_t state;                   // MeshState: FREE -> REQUESTED (M) -> LOADING (V) -> READY / FAILED (V) -> RELEASE (M) -> FREE (V)
    uint16_t generation;              // V: +1 each time the entry goes back to FREE
    uint16_t reserved0;
    uint32_t error;                   // V: MeshError, why FAILED
    float radius;                     // V: bounding sphere in mesh space, metres
    float center[3];                  // V
    uint32_t triangles;               // V
    float bbox_min[3], bbox_max[3];   // V: bounding box in mesh space (GTA axes: Z up), metres. On the ground: z - bbox_min[2]
    uint32_t reserved[2];
    char name[kNameBytes];            // M: ASCII, "name.glb" or "folder/name.glb" in Vodka's mesh folder (letters, digits, _-. space /)
};
struct Item {                         // 64 bytes: one thing to draw
    uint16_t mesh, generation;        // which mesh (and the generation it had when the mod asked for it)
    uint32_t flags;                   // ItemFlags
    uint32_t key;                     // the mod's stable id of the thing, for its previous place (motion vectors)
    uint32_t tint;                    // RGBA8, 0xFFFFFFFF = as the mesh is
    float m[4][3];                    // rows: the mesh's X, Y, Z axes in the world, then its position (GTA world, metres)
};
struct SlotHeader {                   // 64 bytes
    uint32_t seq;                     // even = complete, odd = being written
    uint32_t count;
    uint32_t game_tick;               // the game tick the list is for (from game_tick_addr)
    uint32_t flags;                   // bit 0: game_tick valid
    uint64_t written_ms;
    uint8_t reserved[40];
};
struct Slot { SlotHeader h; Item items[kMaxItems]; };
struct Bridge { Header header; MeshEntry meshes[kMaxMeshes]; Slot slots[kSlots]; };

static_assert(sizeof(Header) == 256 && sizeof(MeshEntry) == 256 && sizeof(Item) == 64 && sizeof(SlotHeader) == 64, "layout");
static_assert(offsetof(Header, game_tick_addr) == 32 && offsetof(Header, client_claim) == 64 && offsetof(Header, client_heartbeat_ms) == 80, "layout");
static_assert(offsetof(MeshEntry, bbox_min) == 32 && offsetof(MeshEntry, bbox_max) == 44 && offsetof(MeshEntry, name) == 64 && offsetof(Item, m) == 16, "layout");
static_assert(sizeof(Slot) == 262208 && offsetof(Bridge, meshes) == 256 && offsetof(Bridge, slots) == 262400, "layout");
static_assert(sizeof(Bridge) == 1311232, "layout");

inline uint32_t get(const uint32_t& v) { return *reinterpret_cast<const volatile uint32_t*>(&v); }
inline uint64_t get(const uint64_t& v) { return *reinterpret_cast<const volatile uint64_t*>(&v); }
inline void set(uint32_t& v, uint32_t to) { *reinterpret_cast<volatile uint32_t*>(&v) = to; }
inline void set(uint64_t& v, uint64_t to) { *reinterpret_cast<volatile uint64_t*>(&v) = to; }
inline bool swap(uint32_t& v, uint32_t from, uint32_t to) {  // compare-exchange; true when it was `from`
    return uint32_t(InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&v), LONG(to), LONG(from))) == from;
}
inline void bump(uint32_t& v) { InterlockedIncrement(reinterpret_cast<volatile LONG*>(&v)); }

// Who draws the maps: our own vodka.exe if it runs, else the map drawer beside the mod (mods\RykersMapDraw.dll), which does
// it on the ordinary Vodka. Both give the same names and the same block.
inline FARPROC drawer(const char* name) {
    if (const FARPROC f = GetProcAddress(GetModuleHandleW(nullptr), name)) return f;
    const HMODULE m = GetModuleHandleW(L"RykersMapDraw.dll");
    return m ? GetProcAddress(m, name) : nullptr;
}

// The block, or nullptr: not Vodka, a Vodka without it, switched off (LARP_DRAW_BRIDGE=0 / LARP_MESHDRAW=0),
// another protocol, or another client has it.
inline Bridge* open(uint32_t token) {
    using Get = Bridge* (*)();
    const auto fn = reinterpret_cast<Get>(drawer("VodkaDrawBridgeV1"));
    Bridge* b = fn ? fn() : nullptr;
    if (!b || get(b->header.magic) != kMagic || b->header.major != kMajor || b->header.minor > kMinor ||
        b->header.header_bytes != sizeof(Header) || b->header.item_bytes != sizeof(Item) ||
        b->header.mesh_bytes != sizeof(MeshEntry) || b->header.slot_count != kSlots ||
        b->header.max_items < kMaxItems || b->header.max_items > (1u << 20) ||
        b->header.max_meshes < kMaxMeshes || b->header.max_meshes > (1u << 20))
        return nullptr;
    if (!swap(b->header.client_claim, 0, token) && get(b->header.client_claim) != token) return nullptr;
    set(b->header.client_version, (uint32_t(kMajor) << 16) | kMinor);
    return b;
}

// Asks Vodka to load a mesh; the id, or -1 if the table is full or the name is not allowed. Poll meshes[id].state.
inline int requestMesh(Bridge* b, const char* name) {
    const size_t n = strlen(name);
    if (n < 5 || n >= kNameBytes || strcmp(name + n - 4, ".glb") || strstr(name, "..") || strchr(name, ':') || strchr(name, '\\') || name[0] == '/') return -1;
    for (uint32_t i = 1; i < kMaxMeshes; ++i) {  // 0 is the built-in cube
        MeshEntry& e = b->meshes[i];
        if (get(e.state) != FREE) continue;
        memset(e.name, 0, kNameBytes);
        memcpy(e.name, name, n);
        if (!swap(e.state, FREE, REQUESTED)) continue;  // Vodka reads the name only after this
        bump(b->header.mesh_requests);
        return int(i);
    }
    return -1;
}
inline void releaseMesh(Bridge* b, int id) {
    if (id <= 0 || id >= int(kMaxMeshes)) return;
    uint32_t& s = b->meshes[id].state;
    if (swap(s, READY, RELEASE) || swap(s, FAILED, RELEASE)) bump(b->header.mesh_requests);
}

// One game tick's list. Call once per script tick, after the things have moved.
inline void publish(Bridge* b, const Item* items, uint32_t count, uint64_t nowMs) {
    const uint32_t last = get(b->header.latest_slot);
    const uint32_t s = last >= kSlots ? 0 : (last + 1) % kSlots;  // never the newest: Vodka may be copying it
    Slot& slot = b->slots[s];
    if (count > kMaxItems) count = kMaxItems;
    // A global in the game's image. Vodka fills it in once the game is mapped: read it each time, only when it is readable.
    uint64_t tickAddr = get(b->header.game_tick_addr);
    uint32_t tick = 0;
    if (tickAddr && !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(tickAddr), &tick, sizeof tick, nullptr)) {
        tick = 0;
        tickAddr = 0;
    }
    const uint32_t seq = get(slot.h.seq) | 1u;
    set(slot.h.seq, seq);
    MemoryBarrier();
    memcpy(slot.items, items, size_t(count) * sizeof(Item));
    slot.h.count = count, slot.h.game_tick = tick, slot.h.flags = tickAddr ? 1u : 0u, slot.h.written_ms = nowMs;
    MemoryBarrier();
    set(slot.h.seq, seq + 1u);
    set(b->header.latest_slot, s);
    set(b->header.client_heartbeat_ms, nowMs);
}

inline void enable(Bridge* b, bool on) { set(b->header.client_enable, on ? 1u : 0u); }

inline void stop(Bridge* b, uint32_t token) {  // unload, the online guard, leaving sandbox for good
    set(b->header.client_enable, 0);
    swap(b->header.client_claim, token, 0);
}

// An item: mesh X = right, mesh Y = forward, mesh Z = up (Vodka's loader already turned glTF's axes into GTA's).
inline Item itemFrom(uint16_t mesh, uint16_t gen, uint32_t key, const float right[3], const float fwd[3], const float up[3],
                     const float pos[3], float scale = 1.f) {
    Item it{};
    it.mesh = mesh, it.generation = gen, it.key = key, it.tint = 0xFFFFFFFFu;
    for (int i = 0; i < 3; ++i) it.m[0][i] = right[i] * scale, it.m[1][i] = fwd[i] * scale, it.m[2][i] = up[i] * scale, it.m[3][i] = pos[i];
    return it;
}

}  // namespace vdb
