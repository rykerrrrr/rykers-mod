// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The one owner of Vodka's draw bridge in Sandbox (vodka_draw_bridge.h; vodkadraw\PROTO.md, BRIDGE.md). Vodka draws meshes into the
// game's picture where the mod says, every frame. The bridge has ONE client, and each list the mod publishes replaces the whole one
// before: so every part of Sandbox that wants something drawn adds it here (add()), and tick() publishes the one list, once a tick.
// Included by menu.h, inside its namespace.
//
// Local drawing only: nothing here goes over the network, and what Vodka draws isn't a thing of the game. It needs the test Vodka
// with the bridge (a normal vodka.exe has no VodkaDrawBridgeV1: then open() stays false and nothing is drawn), F10 > Graphics >
// Rykers maps > Draw maps on, and DLSS, FSR or XeSS on.
namespace meshdraw {
constexpr uint32_t kToken = 0x534B5952;  // "RYKS": who holds the bridge
enum State { NO_BRIDGE, WAITING, READY, FAILED };
struct Mesh { int id = -1; ULONGLONG askedAt = 0; };
struct S {
    vdb::Bridge* b = nullptr;
    ULONGLONG triedAt = 0;  // the last open() that failed: not again for 5 s
    bool said = false;
    std::unordered_map<std::string, Mesh> meshes;  // by Vodka's name ("hl2/props/x.glb"): asked for once, kept for the session
    std::vector<vdb::Item> list;                   // this tick's
    bool published = false;                        // the last list that went out had something in it
    uint32_t frames = 0;
    ULONGLONG framesAt = 0, itemsSince = 0;        // when frames_drawn last moved; since when there is something to draw
} g;

bool open(ULONGLONG t) {
    if (g.b) return true;
    if (g.triedAt && t - g.triedAt < 5000) return false;
    g.triedAt = t ? t : 1;
    g.b = vdb::open(kToken);
    if (!g.b && !g.said) g.said = true, logf("meshdraw: no draw bridge (not the mesh test Vodka, LARP_DRAW_BRIDGE=0, or another mod holds it): props of other games can't be drawn");
    if (g.b) logf("meshdraw: the draw bridge is open (protocol %u.%u)", unsigned(g.b->header.major), unsigned(g.b->header.minor)), g.frames = vdb::get(g.b->header.frames_drawn);
    return g.b != nullptr;
}
bool there() { return g.b != nullptr; }
// Who draws: our own vodka.exe (its settings are in F10), or mods\RykersMapDraw.dll on the ordinary Vodka. That one watches the game's own frames first, for up to
// 40 s from the game's first picture (its log: STEP 1, 2, 3), and until then nothing comes, though nothing is wrong. It has no frame counted then: no frame ever.
constexpr ULONGLONG kWakes = 45000;
bool ownVodka() {
    return GetProcAddress(GetModuleHandleW(nullptr), "VodkaDrawBridgeV1") != nullptr;
}
bool waking() { return g.b && !ownVodka() && !vdb::get(g.b->header.frames_drawn); }
const vdb::MeshEntry* entry(const std::string& name) {
    const auto it = g.meshes.find(name);
    return g.b && it != g.meshes.end() && it->second.id > 0 ? &g.b->meshes[it->second.id] : nullptr;
}
// Asks Vodka for it the first time. *error: Vodka's MeshError when FAILED (0 also when its table is full).
State want(const std::string& name, ULONGLONG t, uint32_t* error = nullptr, ULONGLONG* since = nullptr) {
    if (error) *error = 0;
    if (!g.b) return NO_BRIDGE;
    Mesh& m = g.meshes[name];
    if (m.id <= 0) {
        m.id = vdb::requestMesh(g.b, name.c_str());
        m.askedAt = t;
        if (m.id <= 0) return g.meshes.erase(name), FAILED;  // the table is full, or a name Vodka wouldn't take
        logf("meshdraw: asked Vodka for %s (entry %d)", name.c_str(), m.id);
    }
    if (since) *since = m.askedAt;
    const uint32_t s = vdb::get(g.b->meshes[m.id].state);
    if (s == vdb::READY) return READY;
    if (s == vdb::FAILED) {
        if (error) *error = vdb::get(g.b->meshes[m.id].error);
        return FAILED;
    }
    return WAITING;
}
void forget(const std::string& name) {  // so the next want() asks again (a file that failed may be there now)
    const auto it = g.meshes.find(name);
    if (it == g.meshes.end()) return;
    if (g.b && it->second.id > 0) vdb::releaseMesh(g.b, it->second.id);
    g.meshes.erase(it);
}
const char* why(uint32_t e) {
    static const char* const w[] = {"Vodka's mesh table is full", "Vodka wouldn't take its name", "it isn't in Vodka's mesh folder (mesh_dir in meshdraw.ini)", "the file failed Vodka's check",
                                    "over Vodka's memory budget", "the file is too big", "Vodka has no mesh folder set"};
    return e < 7 ? w[e] : "Vodka couldn't load it";
}
void add(const vdb::Item& i) { if (g.list.size() < vdb::kMaxItems) g.list.push_back(i); }
// Whether Vodka really draws what is published: its frames_drawn moved in the last 3 s, or there has been something to draw for less than 3 s.
bool drawing(ULONGLONG t) { return g.b && (!g.itemsSince || t - g.itemsSince < 3000 || (g.framesAt && t - g.framesAt < 3000)); }
// Each tick, after everybody added their items. The list goes out every tick while it has something in it (that is also the heartbeat:
// 10 s without one and Vodka draws nothing); an empty list once, then enable(0) and nothing more.
void tick(ULONGLONG t) {
    if (!g.b) return g.list.clear();
    const uint32_t f = vdb::get(g.b->header.frames_drawn);
    if (f != g.frames) g.frames = f, g.framesAt = t;
    if (!g.list.empty()) {
        if (!g.itemsSince) g.itemsSince = t ? t : 1;
        vdb::publish(g.b, g.list.data(), uint32_t(g.list.size()), t);
        vdb::enable(g.b, true);
        g.published = true;
    } else {
        g.itemsSince = 0;
        if (g.published) vdb::publish(g.b, nullptr, 0, t), vdb::enable(g.b, false), g.published = false;
    }
    g.list.clear();
}
void releaseAll() {  // Vodka frees them on the card
    if (g.b)
        for (const auto& m : g.meshes)
            if (m.second.id > 0) vdb::releaseMesh(g.b, m.second.id);
    g.meshes.clear();
}
void leaving() {  // sandbox ends: nothing of it goes along
    g.list.clear();
    if (g.b && g.published) vdb::publish(g.b, nullptr, 0, GetTickCount64());
    if (g.b) vdb::enable(g.b, false);
    g.published = false, g.itemsSince = 0;
    releaseAll();
}
void unloading() {  // Insert, or the game closes; and what the online guard is to call once it is in
    leaving();
    if (g.b) vdb::stop(g.b, kToken);
    g.b = nullptr, g.triedAt = 0;
}
}  // namespace meshdraw
