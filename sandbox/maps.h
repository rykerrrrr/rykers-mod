// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tab Maps (Q > Maps): maps of other games that the player converted from their own install, drawn by Vodka at one spot far out at sea.
// Included by menu.h after places.h and walk.h, inside its namespace. Design: S\ag\hl2maps\DESIGN-MAPS.md, parts 1 and 2. The floor: walk.h (Map Floors):
// a map with <map>.rfloor beside its glb gets a hidden floor at its place, for you and the car you drive; one without (or Map Floors off) is noclip as before.
//
// The list is only what the player's mesh folder holds: <mesh folder>\<game>\maps.txt (S\ag\hl2maps\MAPSTXT.md), read and checked here line by line; a
// bad line is left out and logged, the rest still works. No map of another game is named in this code. The tab shows only while such a file is there.
// Its sub-tabs are the file's chapters, in the file's order; a click on a map opens its page: picture, Go There (asks first), Leave Map, Next, Previous.
// One map at a time: the old one is let go, and Vodka has freed it, before the next is asked for (DESIGN-MAPS 2.1). A trip runs each tick on the script
// thread, nothing waits: Vodka loads the file (when it can't: its own reason, or a time
// limit); the map is published as one item at its place, and only once Vodka is seen drawing it are you put at its start, in noclip (fly.h), as there is no
// floor yet. From the land nothing is dark and nobody is held: you play on with a small line at the bottom, and when the map drawing isn't there or doesn't
// draw, that is all that happened. Only from one map to the next you are held: the last map has to go first. Nothing here ever covers the screen. Never on a map Vodka says it doesn't draw. But Vodka's mesh lighting "game" (gtalight's G-buffer draw) doesn't count its frames in the bridge
// (larp-gpu meshlight.rs calls meshdraw::note_drawn, not drawbridge::note_drawn): when Vodka's counted draw is quiet (fewer than kQuietFrames in g_quietMs)
// you arrive all the same and are told it can't be checked from here. That only on our own Vodka and never in the public build: elsewhere it means no map (blindOk).
// Leave Map, or Options > Places > Go Back, puts you where you were before the first map (places.h: landing).
// Sandbox proper only (lock on, autosave off, no co-op in story), as Places: when that ends, on a load, death, Insert or the online guard, the map goes and
// you are put back on land first. Nothing here writes a file. Only you see the map: nothing of it goes over the net.
// Vodka's own test mesh (mesh_file and at in meshdraw.ini) isn't in the bridge: Vodka draws it beside the bridge's list whatever the list says (larp-gpu
// meshdraw.rs, at_dispatch), and nothing here can let it go. It counts against the same budget_mb, so it can make a map too big: the menu then says so.
// New maps come by themselves: mounter.h starts automount.py in the background, which adds them to maps.txt; refresh() then reads it again.
#include "mounter.h"
#include "lookup.h"
namespace maps { struct Map; }  // mapents.h: the map's own doors, triggers, sounds and weather
void mapLifeWant(const maps::Map& m);
void mapLifeOff(bool loading);
void mapMarksOff(bool loading);  // mapmarks.h: bullet marks
void mapMarksUnloading();
void mapMarksTick(ULONGLONG t);
void mapMarksDraw(ULONGLONG t);
bool mapMarksOn();
void mapMarksClick();
void mapSeaOff(bool loading);  // not with mapLifeOff: from map to map the sea stays quiet
void mapLifeIdle(bool loading, ULONGLONG t);
void mapLifeTick(ULONGLONG t);
void mapStepsTick(ULONGLONG t);
void mapLifeDraw(const vdb::Item& it);
void mapLifeOverlay(ULONGLONG t);
void mapLifeClick(int what);
const char* mapLifeLine();
bool mapLifeOn();
bool mapLooseOn();
bool mapBreaksOn();
int mapSoundsAt();
bool mapPeopleOn();
bool mapStandThere();
bool mapStandOn();
#include "runner.h"
namespace maps {
constexpr float kLoX = -1324.9f, kHiX = 1024.f, kLoY = 7147.9f, kHiY = 8364.8f, kLoZ = -300.3f, kHiZ = 500.f;  // the sea spot (tile 781C57A841438E9B), as MAPSTXT.md checks it
constexpr float kAway = 800.f;                                                                               // this far out of it: you left the map by another way
constexpr size_t kMostMaps = 1000, kMostPics = 800;
constexpr uint64_t kKey = 0x4D41505300000000ull;  // "MAPS": a tile's key is this + the map's number
constexpr uint32_t kItemKey = 0x4D415053u;
// Vodka's loader takes a request within 0.1 s while F10's row is on; the biggest map loads in about 9 s (DESIGN-MAPS 2.2). The test makes them shorter.
ULONGLONG g_startMs = 8000, g_loadMs = 45000, g_drawMs = 10000, g_freeMs = 5000, g_quietMs = 3000, g_darkMs = 7000, g_wakeMs = meshdraw::kWakes, g_noUpMs = 10000;  // g_darkMs: on top of the 3 s meshdraw::drawing() takes; g_wakeMs: the drawer's first map of a start (meshdraw::waking)
constexpr uint32_t kQuietFrames = 10;  // fewer frames than this counted in g_quietMs: Vodka doesn't draw the bridge's way (game lighting, or no upscaler)
ULONGLONG g_sweepAt = 0;               // orphanTick()

constexpr char kShut[] = "it can't be read";  // held by another program, for a moment mostly: asked again

struct Link { std::string to; bool spot = false; Vector3 at; float heading = 0; Vector3 v; };  // spot: where HL2 would put you; else the map's own start
struct Map {
    std::string name, draw, lit, pic;
    size_t chap = 0;
    float mb = 0, heading = 0;  // heading: degrees, 0 north, counter-clockwise
    Vector3 at, start;          // where the map is drawn; where you stand (the feet)
    int size[3] = {};
    mutable int picW = -1, picH = 0;  // read when its picture is first shown (pic); -1: not yet, 0: no picture
    Link next, prev;
    std::string mesh() const { return lit != "-" ? lit : draw; }  // the lit file when there is one (DESIGN-MAPS 5)
};
struct List {
    std::wstring dir, path;
    std::string game, gameName, problem;
    std::vector<std::string> keys;      // the chapters' keys, as in the file
    std::vector<std::string> chapters;  // the sub-tabs: "1 Point Insertion", a number and the title; a key that isn't a number (lc), the title alone
    std::vector<Map> maps;
    ULONGLONG stamp = 0, bytes = 0;
    int skipped = 0;
    bool there = false;
} g_list;
enum Step { IDLE, FREEING, ASKING, DRAWING };
struct Trip {
    bool held = false;       // you are held still where the last map was; from the land you play on
    bool from = false;       // off another map: Vodka's count may still be that one's (the map and its open doors)
    uint32_t atGo = 0;       // frames_drawn as it began
    Step step = IDLE; Map to; std::string mesh; Vector3 spot, v /* the speed a vehicle goes on with */; float heading = 0; Ped who; Entity mover /* you, or the car you drive */; ULONGLONG since = 0, stepAt = 0; uint32_t frames = 0, drawn = 0; bool busyBefore = false; ULONGLONG wake = 0, noUp = 0 /* ms of play waited for the drawer's first frame, and without the game's upscaler */, wakeAt = 0; int timer = 0; } g_trip;
struct Here { bool on = false, toldDark = false, toldFailed = false, unsure = false /* Vodka's draw isn't counted */, toldFloor = false; ULONGLONG dark = 0 /* ms of play without it drawn */, tickAt = 0; int timer = 0; Map map; std::string mesh; ULONGLONG awaySince = 0, deadSince = 0; } g_here;
struct Old { int id; uint16_t gen; };
std::vector<Old> g_old;  // let go, and not yet freed by Vodka
places::Back g_back;     // where you were before the first map
bool g_guard = false;    // the online guard tripped: nothing more until the add-on is loaded again
std::string g_pageSearch;  // and what was searched for then: Back To The List goes back to it
int g_page = -1, g_pageCat = 0;  // the map whose page is open, and the sub-tab it was opened from
bool g_asked = false;            // Go There was clicked once: now it asks
ULONGLONG g_checkAt = 0;
std::unordered_map<std::wstring, int> g_pics;  // a picture's file -> ViceHook's texture, -1: none

// ---- maps.txt ----
bool word(const std::string& s, bool under = true) {
    return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), [&](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (under && c == '_'); });
}
bool plain(const std::string& s) { return !s.empty() && s.size() <= 60 && std::all_of(s.begin(), s.end(), [](char c) { return c >= 32 && c < 127 && c != '|'; }); }
bool fileOk(const std::string& n, const char* end) {  // Vodka's name_ok (drawbridge.rs), and the ending
    if (n.size() < 5 || n.size() >= vdb::kNameBytes || n[0] == '/' || n.compare(n.size() - 4, 4, end)) return false;
    for (char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/' || c == ' ')) return false;
    for (const std::string& p : split(n, '/'))
        if (p.empty() || p == "." || p == "..") return false;
    return true;
}
bool numbers(const std::string& s, int n, float* out) {  // exactly n finite numbers, split by spaces
    const char* p = s.c_str();
    for (int i = 0; i < n; ++i) {
        while (*p == ' ') ++p;
        if (!*p || !(isdigit(uint8_t(*p)) || *p == '-' || *p == '+' || *p == '.')) return false;
        char* end = nullptr;
        out[i] = strtof(p, &end);
        if (end == p || !std::isfinite(out[i])) return false;
        p = end;
    }
    while (*p == ' ') ++p;
    return !*p;
}
bool inBox(const float* v) { return v[0] >= kLoX && v[0] <= kHiX && v[1] >= kLoY && v[1] <= kHiY && v[2] >= kLoZ && v[2] <= kHiZ; }
bool spotOk(const std::string& s, Vector3* at, float* heading) {  // x y z heading, inside the sea spot
    float v[4];
    if (!numbers(s, 4, v) || !inBox(v) || v[3] < 0 || v[3] > 360) return false;
    return *at = vec(v[0], v[1], v[2]), *heading = v[3], true;
}
std::wstring pathOf(const std::string& rel) {  // a file of maps.txt, in the mesh folder
    std::wstring w = hl2core::widen(rel);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return g_list.dir + L"\\" + w;
}
bool pngSize(const std::wstring& path, int* w, int* h) {
    std::string b;
    if (!hl2core::readSmall(path, &b, 24) || b.size() < 24 || b.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) || b.compare(12, 4, "IHDR")) return false;
    auto be = [&](size_t at) { return int(uint32_t(uint8_t(b[at])) << 24 | uint32_t(uint8_t(b[at + 1])) << 16 | uint32_t(uint8_t(b[at + 2])) << 8 | uint8_t(b[at + 3])); };
    *w = be(16), *h = be(20);
    return *w > 0 && *h > 0 && *w <= 512 && *h <= 512;  // the mounter's are 256. None is ever let go again, and a larger one takes 4 MB
}
std::wstring floorPath(const Map& m) {  // <map>.rfloor beside the drawn glb (walk.h)
    return pathOf(m.draw.substr(0, m.draw.rfind('/') + 1) + m.name + ".rfloor");
}
bool floorOf(const Map& m) { return mfloor::on() && mfloor::fileThere(floorPath(m)); }
int indexOf(const std::vector<Map>& v, const std::string& name) {
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i].name == name) return int(i);
    return -1;
}
std::string read(List* l, const char* id) {  // why the file can't be used; "" when it can
    std::string text;
    if (!hl2core::readSmall(l->path, &text, 1 << 20)) return kShut;
    if (text.size() >= (1u << 20)) return "it is bigger than 1 MB";
    std::vector<std::string> lines = split(text, '\n');
    for (std::string& s : lines)
        if (!s.empty() && s.back() == '\r') s.pop_back();
    if (lines[0] != "RYKERS MAPS 1") return "its first line isn't RYKERS MAPS 1";
    std::vector<std::string>& keys = l->keys;
    std::set<std::string> kinds;
    bool any = false;
    auto skip = [&](size_t n, const char* why) {
        if (++l->skipped <= 10) logf("maps: maps.txt line %zu is left out: %s", n + 1, why);
    };
    for (size_t n = 1; n < lines.size(); ++n) {
        const std::string& s = lines[n];
        if (s.empty()) continue;
        const size_t sp = s.find(' ');
        const std::string kind = s.substr(0, sp), rest = sp == std::string::npos ? "" : s.substr(sp + 1);
        if (kind == "game") {
            const size_t q = rest.find(' ');
            const std::string g = rest.substr(0, q), name = q == std::string::npos ? "" : rest.substr(q + 1);
            if (g != id || !plain(name)) skip(n, "not this folder's game");
            else l->gameName = name;
        } else if (kind == "chapter") {
            const size_t q = rest.find(' ');
            const std::string key = rest.substr(0, q), title = q == std::string::npos ? "" : rest.substr(q + 1);
            if (!word(key, false) || !plain(title) || std::find(keys.begin(), keys.end(), key) != keys.end()) skip(n, "a chapter needs a new key and a plain title");
            else keys.push_back(key), l->chapters.push_back(isdigit(uint8_t(key[0])) ? key + " " + title : title);
        } else if (kind == "map") {
            any = true;
            const std::vector<std::string> f = split(rest, '|');
            Map m;
            float v[3];
            if (f.size() != 11) { skip(n, "a map line has 11 fields"); continue; }
            if (!word(f[0]) || indexOf(l->maps, f[0]) >= 0) { skip(n, "its name isn't plain, or is there twice"); continue; }
            if (keys.empty() || f[1] != keys.back()) { skip(n, "it isn't under its chapter"); continue; }
            if (!fileOk(f[2], ".glb") || (f[3] != "-" && !fileOk(f[3], ".glb")) || !fileOk(f[4], ".png")) { skip(n, "a file name Vodka wouldn't take"); continue; }
            if (!numbers(f[5], 1, v) || v[0] <= 0 || v[0] > 4096) { skip(n, "its MB"); continue; }
            m.mb = v[0];
            if (!numbers(f[6], 3, v) || !inBox(v)) { skip(n, "its place isn't in the sea spot"); continue; }
            m.at = vec(v[0], v[1], v[2]);
            if (!spotOk(f[7], &m.start, &m.heading)) { skip(n, "its start isn't in the sea spot"); continue; }
            if (!numbers(f[10], 3, v) || v[0] < 0 || v[1] < 0 || v[2] < 0 || v[0] > 1e5f || v[1] > 1e5f || v[2] > 1e5f) { skip(n, "its size"); continue; }
            if (l->maps.size() >= kMostMaps) { skip(n, "more than 1000 maps"); continue; }
            for (int k = 0; k < 3; ++k) m.size[k] = int(v[k] + .5f);
            m.name = f[0], m.draw = f[2], m.lit = f[3], m.pic = f[4], m.chap = keys.size() - 1;
            l->maps.push_back(m);
        } else if (kind == "next" || kind == "prev") {
            const std::vector<std::string> f = split(rest, '|');
            const int from = f.size() == 4 ? indexOf(l->maps, f[0]) : -1;
            Link k;
            k.to = f.size() == 4 ? f[1] : "";
            if (from < 0 || !word(k.to) || (f[3] != "-" && !(k.spot = spotOk(f[3], &k.at, &k.heading)))) { skip(n, "a link line needs a map above it and a spot in the sea spot, or -"); continue; }
            (kind == "next" ? l->maps[size_t(from)].next : l->maps[size_t(from)].prev) = k;
        } else if (kinds.insert(kind).second) logf("maps: maps.txt has lines this Sandbox doesn't know (%s): left out", kind.c_str());
    }
    for (Map& m : l->maps)
        for (Link* k : {&m.next, &m.prev})
            if (!k->to.empty() && indexOf(l->maps, k->to) < 0) *k = Link{};  // to a map that was left out
    return any && l->maps.empty() ? "none of its maps can be used" : "";  // no map yet, on a new PC or after the last was removed: nothing is wrong
}
const char* cantRead() {  // the map maker puts the list before it back when it starts (automount.py, mend_list). Fix has nothing for the list itself, only for a map maker that can't run
    return mounter::g_cfg.on && !mounter::g_broken ? "The list of your maps can't be read. It is being mended: give it a minute." : "The list of your maps can't be read. Open the Rykers Mod app and press Fix.";
}
#include "mapgames.h"
#include "mapcat.h"
size_t g_filled = 0;
void fill() {  // the tab's buttons: one per map, under its chapter
    Tab& t = g_tabs[MAPS];
    const std::string was = side::openKey();
    t = Tab{};
    side::begin();
    if (pick::there()) pick::fill(t);
    else
    for (size_t i = 0; i < g_list.maps.size(); ++i) side::add(g_list.keys[g_list.maps[i].chap], g_list.chapters[g_list.maps[i].chap], g_list.maps[i].name, kKey + i);
    side::openAgain(was);
    t.checked = g_filled = t.items.size();
}
void refresh() {  // the mesh folder as Vodka finds it (hl2core.h); read again only when maps.txt changed
    List l;
    l.dir = hl2core::meshDir();
    const char* id = "";
    for (const hl2core::Game& g : hl2core::kGames) {
        l.path = l.dir + L"\\" + hl2core::widen(g.id) + L"\\maps.txt";
        WIN32_FILE_ATTRIBUTE_DATA a;
        if (l.dir.empty() || !GetFileAttributesExW(l.path.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        l.there = true, l.game = id = g.id, l.gameName = g.name;
        l.stamp = ULONGLONG(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime, l.bytes = ULONGLONG(a.nFileSizeHigh) << 32 | a.nFileSizeLow;
        break;
    }
    const bool other = pick::read();  // mapcat.h: what could be here as well
    if (l.there == g_list.there && l.path == g_list.path && l.stamp == g_list.stamp && l.bytes == g_list.bytes) {
        if (other || g_tabs[MAPS].items.size() != g_filled) fill();  // the lists were read anew (lists.h)
        if (other) pick::arrived();
        return;
    }
    const bool had = g_list.there;
    const std::string before = g_list.problem;
    const std::string pagedName = g_page >= 0 && size_t(g_page) < g_list.maps.size() ? g_list.maps[size_t(g_page)].name : std::string();
    if (l.there) l.problem = read(&l, id);
    static int shut = 0;
    if (l.problem != kShut) shut = 0;
    else if (l.stamp = 0; ++shut < 4) {  // 0: read again the next time. What was there stays for the first seconds
        if (other) fill(), pick::arrived();
        return;
    }
    if (!l.problem.empty()) l.maps.clear();
    g_list = std::move(l);
    g_page = pagedName.empty() ? -1 : indexOf(g_list.maps, pagedName), g_asked = false;  // a map's page that is open stays open (the mounter added maps)
    fill();
    pick::arrived();
    if (!g_list.there && !pick::there()) {
        if (had) logf("maps: maps.txt is gone from the mesh folder");
    } else if (!g_list.problem.empty()) { if (g_list.problem != before) logf("maps: %s can't be used: %s", hl2core::narrow(g_list.path).c_str(), g_list.problem.c_str()); }
    else logf("maps: %s: %zu maps in %zu chapters, %d lines left out", hl2core::narrow(g_list.path).c_str(), g_list.maps.size(), g_list.chapters.size(), g_list.skipped);
}

// ---- Vodka ----
void letGo(const std::string& mesh) {  // a READY or FAILED one goes at once; one Vodka is still loading, once it is done (oldTick)
    if (mesh.empty()) return;
    if (const vdb::MeshEntry* e = meshdraw::entry(mesh)) g_old.push_back({int(e - meshdraw::g.b->meshes), e->generation});
    meshdraw::forget(mesh);
}
void oldTick() {
    if (!meshdraw::g.b) return g_old.clear();
    for (size_t i = 0; i < g_old.size();) {
        vdb::MeshEntry& e = meshdraw::g.b->meshes[g_old[i].id];
        const uint32_t s = vdb::get(e.state);
        if (s == vdb::FREE || e.generation != g_old[i].gen) {  // freed (another may have it already)
            g_old.erase(g_old.begin() + long(i));
            continue;
        }
        if (s == vdb::READY || s == vdb::FAILED) vdb::releaseMesh(meshdraw::g.b, g_old[i].id);
        ++i;
    }
}
// The bridge has one client, us. An entry that is READY or FAILED that nobody here holds was left behind by an Insert while Vodka still loaded a map
// (RELEASE is only from READY or FAILED, drawbridge.rs): let go, or it holds budget_mb until the game closes. Every 2 s, only while the bridge is ours.
void orphanTick(ULONGLONG t) {
    if (!meshdraw::g.b || t < g_sweepAt) return;
    g_sweepAt = t + 2000;
    std::set<int> ours;
    for (const auto& m : meshdraw::g.meshes) ours.insert(m.second.id);
    for (uint32_t i = 1; i < vdb::kMaxMeshes; ++i) {
        const uint32_t s = vdb::get(meshdraw::g.b->meshes[i].state);
        if ((s != vdb::READY && s != vdb::FAILED) || ours.count(int(i))) continue;
        char n[vdb::kNameBytes + 1] = {};
        memcpy(n, meshdraw::g.b->meshes[i].name, vdb::kNameBytes);
        vdb::releaseMesh(meshdraw::g.b, int(i));
        logf("maps: Vodka's entry %u (%s) was held by nobody (left by an Insert while it loaded): let go", i, n);
    }
}
std::string reason(uint32_t e, const std::string& name) {  // for the player; meshdraw::why(e) goes in the log
    if (e == vdb::E_BUDGET) return "The map " + name + " needs more memory than there is for maps. Try a smaller one";
    if (e == vdb::E_TOO_BIG) return "The map " + name + " is too big to be drawn. Its files are fine: getting it again won't help. Try a smaller one";
    if (e == vdb::E_BAD_FILE) return "The files of " + name + " can't be read. In the list: Remove, then Get makes it again. If it says this again, the map doesn't work yet";
    if (e == vdb::E_NOT_FOUND || e == vdb::E_NAME) return "The files of " + name + " are gone. In the list: Remove, then Get makes it again";
    return runner::kCant;
}
bool item(const std::string& mesh, const Vector3& at, vdb::Item* it) {  // the map, where maps.txt puts it, turned as it is (heading 0)
    const vdb::MeshEntry* e = meshdraw::entry(mesh);
    if (!e || vdb::get(e->state) != vdb::READY) return false;
    const float r[3] = {1, 0, 0}, f[3] = {0, 1, 0}, u[3] = {0, 0, 1}, o[3] = {at.x, at.y, at.z};
    *it = vdb::itemFrom(uint16_t(e - meshdraw::g.b->meshes), e->generation, kItemKey, r, f, u, o);
    return true;
}

// ---- Going there and back ----
bool busy() { return g_trip.step != IDLE; }
bool out() { return g_here.on || busy() || g_back.valid; }  // counts.h, coop.h: not saved from here
void fly(const Ped& p) {  // fly.h's noclip, as V starts it: there is no floor yet
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    g_flying = true, g_flier = p, g_flyAt = ENTITY::GET_ENTITY_COORDS(p, FALSE), g_flySpeed = vec(0, 0, 0);
    ENTITY::SET_ENTITY_COLLISION(p, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
}
void moveBack() {  // to where you were (with the car you drive), held there until the ground is loaded (places.h's landing)
    const Ped p = me();
    if (!g_back.valid || !exists(p)) return;
    land();
    const Entity mover = mfloor::moverOf(p);
    if (!(mover == Entity(p))) mfloor::cutOff({mover});  // a rope would pull it off the road there
    places::hold(mover, g_back.at);
    ENTITY::SET_ENTITY_HEADING(mover, g_back.heading);
    places::g_land = {true, mover, g_back.at, GetTickCount64()};
    guardMe(p);
    g_back.valid = false;
}
void leave(const char* why, bool back, bool loading = false) {  // the map goes; back: to where you were. loading: the game makes the world anew, no native
    const bool had = g_here.on || busy();
    const Entity held = mfloor::g_step == mfloor::WAITING || mfloor::g_step == mfloor::SETTLING ? mfloor::g_ask.mover : Entity{};  // held at the start for the floor
    mfloor::off(why, !loading);  // every slab
    mapMarksOff(loading);
    mapLifeOff(loading);
    mfloor::unpack(!loading);
    mapSeaOff(loading);
    letGo(g_here.mesh);
    letGo(g_trip.mesh);
    if (!loading && g_here.on && g_flying) land();  // our noclip ends with the map
    if (loading && !g_stillOwed.valid()) {  // held for a map, and the game starts over: let go once your body is there again (life.h)
        const Entity stuck = held.valid() ? held : busy() ? g_trip.mover : Entity{};
        if (stuck.valid()) g_stillOwed = stuck;
    }
    if (!loading && back && g_back.valid) moveBack();
    else if (!loading) {
        if (busy() && g_trip.held && exists(g_trip.who)) ENTITY::FREEZE_ENTITY_POSITION(g_trip.who, FALSE);
        if (busy() && g_trip.held && exists(g_trip.mover)) ENTITY::FREEZE_ENTITY_POSITION(g_trip.mover, FALSE);
        if (exists(held)) ENTITY::FREEZE_ENTITY_POSITION(held, FALSE);
    }
    g_back.valid = false;
    g_here = Here{}, g_trip = Trip{};
    if (had) logf("maps: off the map (%s)%s", why, back ? ", back where you were" : "");
}
const char* endWhy() { return now().state == SANDBOX_WAITING || now().state == SANDBOX_STORY ? "Back To Story Mode" : counts::g_phase != counts::OFF ? "autosave" : coop::isOn() ? "co-op in story" : "sandbox ends"; }
void fail(const std::string& why, const std::string& tell = runner::tell()) {  // why: for the log. tell: for the player; when it is the map drawing, only the one sentence
    logf("maps: %s didn't come: %s", g_trip.to.name.c_str(), why.c_str());
    leave("it didn't load", true);
    notify(tell.c_str());
}
bool blindOk() {
    return false;
}  // our own Vodka, whose "game" mesh lighting draws without counting
const char* drawer(bool now_) {  // the one sentence when maps can't be drawn; null: they can
    if (const char* why = runner::cant(now_)) return why;
    if (now_) meshdraw::g.triedAt = 0;
    if (meshdraw::open(GetTickCount64())) return nullptr;
    logf("maps: the draw bridge can't be had (another mod holds it, or it was switched off): %s", runner::kCant);
    return runner::kCant;
}
const char* notNow(bool there = false) {  // there: the map is loaded and drawn, only you are to go yet
    if (g_guard) return "Maps are off: the online guard is on";
    if (busy() && !there) return "One moment, a map is loading";
    if (areaa::g_busy) return "One moment, I'm still at it";
    if (const char* why = places::notNow_()) return why;
    return drawer(true);
}
void go(const Map& m, const Link* via) {
    g_asked = false;
    if (const char* why = notNow()) return notify(why);
    const Ped p = me();
    const bool floor = floorOf(m);
    const Entity mover = floor ? mfloor::moverOf(p) : Entity(p);  // on a floor the car you drive comes along
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && !floor) return notify(mfloor::on() ? "Get out of the vehicle first: this map has no floor file, you fly in noclip there" : "Get out of the vehicle first: Map Floors are off, you fly in noclip");
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && mover == Entity(p)) return notify(mfloor::kPassenger);
    if (!(mover == Entity(p)) && !mfloor::carries(mover)) return notify("The vehicle is stuck to something else: take that off first");
    const ULONGLONG t = GetTickCount64();
    const bool from = g_here.on;
    if (from) {
        land();
        if (mover == Entity(p)) standUp();
        else if (!(mfloor::g_tow.car == mover)) mfloor::pack(mover);
    }
    mfloor::off("another map");
    mapMarksOff(false);
    mapLifeOff(false);
    letGo(g_here.mesh);
    g_here = Here{};
    g_trip = Trip{};
    g_trip.from = g_trip.held = from, g_trip.atGo = meshdraw::g.b ? vdb::get(meshdraw::g.b->header.frames_drawn) : 0;
    g_trip.to = m, g_trip.mesh = m.mesh(), g_trip.who = p, g_trip.mover = mover, g_trip.since = g_trip.stepAt = t, g_trip.step = FREEING;
    g_trip.spot = via && via->spot ? via->at : m.start, g_trip.heading = via && via->spot ? via->heading : m.heading;
    if (via && via->spot) g_trip.v = via->v;
    if (from && !(mover == Entity(p))) mfloor::keepRide(mover), mfloor::cutRest();  // the first map: in arrive(), you play on till then
    mfloor::g_soundDir = g_list.dir + L"\\sounds";
    if (floor) mfloor::want(floorPath(m));  // read while Vodka loads the map
    mapLifeWant(m);
    if (from) places::hold(mover, ENTITY::GET_ENTITY_COORDS(mover, FALSE));  // the map under you goes first
    close();
    logf("maps: going to %s (%s, %.1f MB on the card)%s%s", m.name.c_str(), g_trip.mesh.c_str(), m.mb, via ? via->spot ? ", at the way in from the last map" : ", at its start" : "", floor ? ", with its floor" : "");
}
void arrive(ULONGLONG t, bool unsure = false) {
    const Ped p = me();
    if (!exists(p)) return fail("you were gone", "The map can't start now");
    const auto stay = [&](const char* why) { logf("maps: %s is ready, but you stay: %s", g_trip.to.name.c_str(), why), leave("not now", true), notify(why); };
    if (const char* why = notNow(true)) return stay(why);  // you played on meanwhile
    const bool floor = mfloor::on() && !mfloor::g_path.empty(), rides = PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) != FALSE;  // floor: its file is read (or being read): it comes under you, held till then (walk.h)
    const Entity mover = g_trip.held ? exists(g_trip.mover) ? g_trip.mover : Entity(p) : floor ? mfloor::moverOf(p) : Entity(p);
    if (!g_trip.held && rides && mover == Entity(p)) return stay(floor ? mfloor::kPassenger : "Get out of the vehicle first: on this map you fly in noclip");
    if (!g_trip.held && !(mover == Entity(p)) && !mfloor::carries(mover)) return stay("The vehicle is stuck to something else: take that off first");
    land();
    if (!g_trip.held && mover == Entity(p)) standUp();
    if (!g_trip.held && !(mover == Entity(p))) mfloor::pack(mover), mfloor::keepRide(mover), mfloor::cutRest();  // what hangs on it comes along
    if (!g_back.valid) {  // the first map: from Area A or a place at sea their way back is ours, else here
        areaa::handOver();
        if (places::g_back.valid) g_back = places::g_back, places::g_back.valid = false;
        else g_back = {true, ENTITY::GET_ENTITY_COORDS(mover, FALSE), ENTITY::GET_ENTITY_HEADING(mover)};
    }
    places::hold(mover, g_trip.spot + vec(0, 0, mfloor::liftOf(mover)));  // maps.txt has the feet; the body's middle is about 1 m higher
    float h = g_trip.heading * .017453293f;       // radians, as the engine takes them
    if (h > 3.1415927f) h -= 6.2831853f;
    ENTITY::SET_ENTITY_HEADING(mover, h);
    if (floor) mfloor::begin(g_trip.to.at, mover, g_trip.spot, h, 3, 1.5f, &g_trip.to.start), mfloor::ride(g_trip.v, g_trip.to.heading * .017453293f);
    else fly(p);
    places::g_shieldOff = t + 2500;  // placeSafe(): nothing hurts you for a moment
    guardMe(p);
    g_here = Here{};
    g_here.on = true, g_here.map = g_trip.to, g_here.mesh = g_trip.mesh, g_here.unsure = unsure;
    logf("maps: on %s after %.1f s, at %.1f %.1f %.1f%s", g_here.map.name.c_str(), float(t - g_trip.since) / 1000, g_trip.spot.x, g_trip.spot.y, g_trip.spot.z,
         unsure ? " (Vodka has it, but its draw isn't counted in the bridge: mesh lighting game, or no upscaler)" : "");
    g_trip = Trip{};
    const std::string how = floor ? "Its floor comes under you in a moment; V flies (noclip)" : "No floor: you're in noclip (V). W A S D, Space up, Ctrl down";
    if (unsure) {
        if (kPublic) return notify((g_here.map.name + ". " + how + ". See nothing? Turn on DLSS, FSR or XeSS. Q > Maps, Leave Map takes you back").c_str());
        return notify((g_here.map.name + ". Vodka can't tell Sandbox whether it draws it (F10 mesh lighting \"game\" doesn't say). See nothing? F10 > Graphics > Rykers maps > Draw maps, and DLSS, FSR or XeSS on. " + how + ". Q > Maps, Leave Map takes you back").c_str());
    }
    notify((g_here.map.name + ". " + how + ". To go back: Q > Maps, Leave Map").c_str());
}
void tripTick(ULONGLONG t) {
    Trip& r = g_trip;
    if (r.step == FREEING) {
        if (!g_old.empty() && t - r.stepAt < g_freeMs) return;
        if (!g_old.empty()) logf("maps: Vodka hasn't freed the last map after %llu s: asking for the next all the same", static_cast<unsigned long long>((t - r.stepAt) / 1000));
        r.step = ASKING, r.stepAt = t;
    }
    if (r.step == ASKING) {
        uint32_t err = 0;
        const meshdraw::State s = meshdraw::want(r.mesh, t, &err);
        const vdb::MeshEntry* e = meshdraw::entry(r.mesh);
        if (s == meshdraw::NO_BRIDGE) return fail("the draw bridge is gone");
        if (s == meshdraw::FAILED) return fail(meshdraw::why(err), err ? reason(err, r.to.name) : runner::tell());
        if (s == meshdraw::READY && e) {
            r.step = DRAWING, r.stepAt = t;
            r.frames = vdb::get(meshdraw::g.b->header.frames_drawn), r.drawn = vdb::get(meshdraw::g.b->header.drawn_items);
            r.busyBefore = meshdraw::g.framesAt && t - meshdraw::g.framesAt < 1000 && !(r.from && r.frames - r.atGo <= 3);  // Vodka draws something already (its test mesh, props): ours has to be one more
            logf("maps: Vodka has %s after %.1f s (%u triangles)", r.mesh.c_str(), float(t - r.since) / 1000, e->triangles);
            return;
        }
        if (e && vdb::get(e->state) == vdb::REQUESTED && t - r.stepAt > g_startMs) return fail("the map drawing didn't start loading it (our own Vodka: F10 > Graphics > Rykers maps > Draw maps)");
        if (t - r.stepAt > g_loadMs) return fail("the map drawing took longer than " + std::to_string(g_loadMs / 1000) + " s", "The map " + r.to.name + " took too long to load. Try it again");
        return;
    }
    const vdb::MeshEntry* e = meshdraw::entry(r.mesh);
    if (!e || vdb::get(e->state) != vdb::READY) {
        const bool failed = e && vdb::get(e->state) == vdb::FAILED;
        return fail(failed ? meshdraw::why(vdb::get(e->error)) : "Vodka let it go", failed ? reason(vdb::get(e->error), r.to.name) : runner::tell());
    }  // the card was full
    const vdb::Header& h = meshdraw::g.b->header;
    if (meshdraw::waking()) {  // the first map of this start with the drawer in the mods folder: it isn't ready yet, and says itself when it can't. Only play counts: a pause menu draws nothing
        const int timer = MISC::GET_GAME_TIMER();
        const ULONGLONG gone = r.wakeAt && timer != r.timer && gameInFront() ? std::min(t - r.wakeAt, 200ull) : 0;
        r.timer = timer, r.wakeAt = t, r.stepAt = t, r.wake += gone;
        const unsigned n = runner::needs();
        r.noUp = n == 1 ? r.noUp + gone : 0;
        if (n == 2 || r.noUp > g_noUpMs) return fail(n == 2 ? "the map drawer needs a new start of the game" : "the game doesn't call its upscaler", n == 2 ? runner::kAgain : runner::kUpscaler);
        if (runner::marker() < runner::kNeed) return fail("the map drawer switched itself off");
        if (r.wake > g_wakeMs) return fail("the map drawer has drawn nothing in " + std::to_string(g_wakeMs / 1000) + " s of play");
        return;
    }
    if (vdb::get(h.frames_drawn) != r.frames && vdb::get(h.drawn_items) > (r.busyBefore ? r.drawn : 0u)) return arrive(t);
    if (t - r.stepAt >= g_quietMs && vdb::get(h.frames_drawn) - r.frames < kQuietFrames) {  // it draws another way, or not at all: it can't say which
        if (blindOk()) return arrive(t, true);
        return fail("nothing is drawn: no frame with it in " + std::to_string(g_quietMs) + " ms (no DLSS, FSR or XeSS on?)");
    }
    if (t - r.stepAt > g_drawMs) fail("it is loaded but not drawn (no DLSS, FSR or XeSS on?)");
}
void panel(ULONGLONG t) {  // a small line at the bottom while a map loads. Never over the whole screen: when no map comes, nobody sits in the dark
    char b[200];
    snprintf(b, sizeof b, "Loading %s...  %llu s", g_trip.to.name.c_str(), static_cast<unsigned long long>((t - g_trip.since) / 1000));
    if (g_trip.step == DRAWING && meshdraw::waking()) snprintf(b, sizeof b, "Getting maps ready, a few more seconds");
    drawRect(.35f, .885f, .3f, .064f, thin(kBack, 0xC8));
    drawText(b, .5f, .891f, .024f, kText, 1);
    drawText(g_trip.held ? "Hold on, the next map comes" : "You can play on. You go there when it is ready", .5f, .92f, .0175f, kDim, 1);
}
void tick(bool on, bool loading, ULONGLONG t) {
    oldTick();
    orphanTick(t);
    mapLifeIdle(loading, t);
    if (on && !loading && t >= g_checkAt) g_checkAt = t + 3000, refresh();
    const bool any = g_here.on || busy() || g_back.valid;
    if (loading) {  // a load or a death: the world is made anew, nothing of the map is left
        if (any) leave("a load", false, true);
        return;
    }
    const bool allowed = on && now().state == SANDBOX_ON && counts::g_phase == counts::OFF && !coop::isOn() && !g_guard;
    static bool away = false;
    DWORD front = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &front);
    const bool tab = g_open && g_tab == MAPS, here = front == GetCurrentProcessId(), back = away && here;
    away = !here;
    if (back) games::g_selfAt = 0;
    mounter::tick(allowed, tab, back, allowed && tab && games::news(false, !mounter::running()), t);  // mounter.h: new maps, in the background
    if (allowed) pick::tick(t);
    if (!allowed) {
        if (any) leave(g_guard ? "the online guard" : endWhy(), true);
        return;
    }
    const Ped p = me();
    if (!any || !exists(p)) return;
    if (ENTITY::IS_ENTITY_DEAD(p) && !isDown()) {  // the game's own death
        if (!g_here.deadSince) g_here.deadSince = t;
        else if (t - g_here.deadSince > 300) return leave("death", false);
    } else g_here.deadSince = 0;
    if (busy()) tripTick(t);
    if (busy()) panel(t);
    if (g_here.on) mapLifeTick(t);  // may start a trip to the next map
    mapMarksTick(t);
    vdb::Item it;
    if ((g_here.on || g_trip.step == DRAWING) && item(g_here.on ? g_here.mesh : g_trip.mesh, g_here.on ? g_here.map.at : g_trip.to.at, &it)) mapLifeDraw(it);
    mapMarksDraw(t);
    mapLifeOverlay(t);
    if (!g_here.on) return;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    if (at.x < kLoX - kAway || at.x > kHiX + kAway || at.y < kLoY - kAway || at.y > kHiY + kAway) {  // gone by another way (a friend, a place, Area A)
        if (!g_here.awaySince) g_here.awaySince = t;
        else if (t - g_here.awaySince > 1500) return leave("out of the map's spot", false);
    } else g_here.awaySince = 0;
    mfloor::tick(t);
    mapStepsTick(t);
    if (mfloor::g_step == mfloor::FAILED && !g_here.toldFloor) {  // no floor after all: noclip as before; a car can't fly, so back where you were
        g_here.toldFloor = true;
        const std::string why = mfloor::g_why;
        mfloor::off("no floor");
        if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return leave("no floor", true), notify(("No floor came on " + g_here.map.name + " (" + why + "): back where you were").c_str());
        fly(p);
        notify(("No floor on " + g_here.map.name + " (" + why + "): you're in noclip (V)").c_str());
    }
    if (g_here.toldFloor && mfloor::g_on && !g_flying && mfloor::g_step == mfloor::OFF && !isDown() && !PED::IS_PED_DEAD_OR_DYING(p, TRUE) && floorOf(g_here.map)) {  // V there: you'd only fall to your death (in the game). The floor is tried again
        g_here.toldFloor = false;
        logf("maps: noclip off with no floor: the floor is tried again");
        setMapFloors(true);
    }
    const vdb::MeshEntry* e = meshdraw::entry(g_here.mesh);
    if (e && vdb::get(e->state) == vdb::FAILED && !g_here.toldFailed) {
        g_here.toldFailed = true;
        logf("maps: %s can't be drawn any more: %s", g_here.map.name.c_str(), meshdraw::why(vdb::get(e->error))), notify((reason(vdb::get(e->error), g_here.map.name) + ". Q > Maps, Leave Map takes you back").c_str());
    }
    const bool drawing = e && meshdraw::drawing(t);
    if (!g_here.unsure) {  // an empty sea: 10 s of play without the map, and you are back on land. In the pause menu nothing is drawn, and no time goes by
        const int timer = MISC::GET_GAME_TIMER();
        const ULONGLONG gone = g_here.tickAt ? std::min(t - g_here.tickAt, 200ull) : 0;
        if (drawing) g_here.dark = 0;
        else if (timer != g_here.timer && gameInFront()) g_here.dark += gone;
        g_here.timer = timer, g_here.tickAt = t;
        if (g_here.dark > g_darkMs) return leave("it isn't drawn", true), notify(runner::tell());
    }
    // Said after 2.5 s of play more: a pause menu draws nothing and is no fault, and only by then the drawer knows whether the upscaler was switched off
    if (g_here.dark > std::min(g_darkMs / 2, 2500ull) && !g_here.toldDark && !g_here.toldFailed) g_here.toldDark = true, logf("maps: %s isn't drawn any more", g_here.map.name.c_str()), notify(runner::tell());
    if (drawing && g_here.toldDark && meshdraw::g.framesAt && t - meshdraw::g.framesAt < 100) g_here.toldDark = false;  // drawing again: may be said again
}
void leaveMap() {
    if (busy()) {
        const bool held = g_trip.held;
        return leave("stopped", true), notify(held ? "Stopped: you're back where you were" : "Stopped");
    }
    if (!g_here.on) return notify("You're not on a map");
    if (isDown()) return notify("Not while you're down");
    if (rolling()) return notify("Be yourself first: Creature Puppet, Back To Yourself");
    leave("Leave Map", true);
    notify("Back where you were");
}
void handOver() {  // on to a place at sea or Area A from here: it takes the way back; the map goes once you're out of its spot
    if (!g_here.on || busy() || places::notNow_()) return;
    if (g_back.valid && !places::g_back.valid) places::g_back = g_back;
    g_back.valid = false;
    logf("maps: on to another place");
}
void guard() {  // the online guard's call (GOAL.md 0; none is in this source yet): the map goes, and nothing more until the add-on is loaded again
    g_guard = true;
    leave("the online guard", true);
    meshdraw::unloading();
}
void unloading() {  // Insert, or the game closes: back where you were, the map let go, and the bridge (hl2props.h does the same: either may be first)
    if (g_here.on || busy() || g_back.valid) leave("the add-on goes", true);
    mapSeaOff(false);  // its timer must not outlive the add-on
    mapMarksUnloading();
    mfloor::unloading();
    mounter::unloading();
    oldTick();
    meshdraw::unloading();
}

// ---- The tab ----
enum Button { B_GO = 1, B_YES, B_NO, B_LEAVE, B_NEXT, B_PREV, B_LIST, B_LIFE, B_NOISE, B_LIFELIST, B_WEATHER, B_PEOPLE, B_LOOSE, B_BREAK, B_MARKS, B_STAND, B_AGAIN };
struct Btn { Box b; int what; std::string label; };
constexpr float kPageX = X0 + kSide + .012f, kPageX1 = X1 - .016f, kPicW = (kPageX1 - kPageX) * .5f, kRight = kPageX + kPicW + .014f, kRightW = kPageX1 - kRight, kBtnH = .04f;
const Map* paged() { return g_page >= 0 && size_t(g_page) < g_list.maps.size() ? &g_list.maps[size_t(g_page)] : nullptr; }
bool hereIs(const Map& m) { return g_here.on && g_here.map.name == m.name; }
std::vector<Btn> buttons() {
    std::vector<Btn> v;
    const Map* m = paged();
    if (!m) return v;
    float y = kTop + .13f;
    auto add = [&](int what, const std::string& l) { v.push_back({{kRight, y, kRightW, kBtnH - kGap}, what, l}), y += kBtnH; };
    if (busy() && g_trip.to.name == m->name) add(B_LEAVE, "Stop Loading");
    else if (hereIs(*m)) add(B_LEAVE, "Leave Map");
    else if (g_asked) {
        v.push_back({{kRight, y, kRightW / 2 - kGap, kBtnH - kGap}, B_YES, "Yes, Go There"});
        v.push_back({{kRight + kRightW / 2, y, kRightW / 2, kBtnH - kGap}, B_NO, "Cancel"});
        y += kBtnH;
    } else if (runner::needs() == 4) add(B_AGAIN, "Try Maps Again");
    else add(B_GO, "Go There");
    if (g_here.on && !hereIs(*m) && !busy()) add(B_LEAVE, "Leave Map (" + g_here.map.name + ")");
    if (!m->next.to.empty()) add(B_NEXT, "Next Map: " + m->next.to);
    if (!m->prev.to.empty()) add(B_PREV, "Previous Map: " + m->prev.to);
    if (hereIs(*m)) {  // mapents.h
        const auto two = [&](int a, const std::string& l, int b, const std::string& k) { v.push_back({{kRight, y, kRightW / 2 - kGap, kBtnH - kGap}, a, l}), v.push_back({{kRight + kRightW / 2, y, kRightW / 2, kBtnH - kGap}, b, k}), y += kBtnH; };
        two(B_LIFE, mapLifeOn() ? "Map Life: On" : "Map Life: Off", B_NOISE, "Map Sounds: " + std::to_string(mapSoundsAt()) + "%");
        two(B_WEATHER, "Keep This Weather", B_LIFELIST, "Map Life List");
        two(B_PEOPLE, mapPeopleOn() ? "People On Maps: On" : "People On Maps: Off", B_MARKS, mapMarksOn() ? "Bullet Marks: On" : "Bullet Marks: Off");
        add(B_LOOSE, mapLooseOn() ? "Loose Things Move: On" : "Loose Things Move: Off");
        if (mapStandThere()) add(B_STAND, mapStandOn() ? "Map's Own People: On" : "Map's Own People: Off");
        add(B_BREAK, mapBreaksOn() ? "Things Break: On" : "Things Break: Off");
    }
    add(B_LIST, "Back To The List");
    return v;
}
int pic(const Map& m) {  // opened when first shown, a few each frame (menu.h picture()); ViceHook takes a full path
    const std::wstring path = pathOf(m.pic);
    const auto it = g_pics.find(path);
    if (it != g_pics.end()) return it->second;
    if (!m.picW || g_fresh <= 0 || g_pics.size() >= kMostPics) return -1;
    if (m.picW < 0 && !pngSize(path, &m.picW, &m.picH)) return m.picW = m.picH = 0, --g_fresh, -1;
    --g_fresh;
    return g_pics[path] = createTexture(hl2core::narrow(path).c_str());
}
void picture(const Map& m, float x, float y, float w, float h) {  // as big as it fits, its own shape, in the middle
    const int p = pic(m);
    if (m.picW < 0 && !pngSize(pathOf(m.pic), &m.picW, &m.picH)) m.picW = m.picH = 0;  // the picture is open from an earlier list
    if (p < 0 || !m.picW) return;
    float pw = h * m.picW / m.picH / g_wide, ph = h;
    if (pw > w) pw = w, ph = w * g_wide * m.picH / m.picW;
    drawImage(p, x + (w - pw) / 2, y + (h - ph) / 2, pw, ph, 1.f);
}
void drawTile(const Item& i, const Box& b, float mx, float my) {
    const pick::Row* const row = pick::rowOf(i);
    const std::vector<pick::Btn> on = pick::buttons(i, b);
    if (row && i.key >= pick::kRow) return pick::drawRow(*row, b, b.has(mx, my)), pick::drawState(*row, b), pick::drawButtons(on, mx, my);
    const size_t k = size_t(i.key - kKey);
    if (k >= g_list.maps.size()) return;
    const Map& m = g_list.maps[k];
    picture(m, b.x + .004f, b.y + .005f, b.w - .008f, b.h - .056f);
    if (hereIs(m)) drawRect(b.x, b.y + b.h - .003f, b.w, .003f, kSand);
    text(m.name, b.x + b.w / 2, b.y + b.h - .048f, .017f, kText, 1, b.w - .006f);
    char s[80];
    if (hereIs(m)) snprintf(s, sizeof s, "You're here");
    else if (row && row->disk > 0) snprintf(s, sizeof s, "%s on disk, %d x %d m", pick::mb(row->disk).c_str(), m.size[0], m.size[1]);
    else snprintf(s, sizeof s, "%.0f MB, %d x %d m", m.mb, m.size[0], m.size[1]);
    text(s, b.x + b.w / 2, b.y + b.h - .026f, .0145f, onHot(hereIs(m) ? kSand : kDim, b.has(mx, my)), 1, b.w - .006f);
    if (row) pick::drawState(*row, b), pick::drawButtons(on, mx, my);
}
std::vector<const Item*> shown() {
    if (g_page >= 0 && (g_cat[MAPS] != g_pageCat || !g_search.empty() || !paged())) g_page = -1, g_asked = false;  // another sub-tab, or a search: the list again
    std::vector<const Item*> v;
    if (g_page >= 0) return v;
    const std::string s = searched();
    for (const Item& i : g_tabs[MAPS].items)
        if (s.empty() ? side::open(i) : finds(i.low, s)) v.push_back(&i);
    return v;
}
void lines(const std::vector<std::string>& say, float x, float y, float room) {
    for (const std::string& l : say)
        for (const std::string& w : wrapped(l, .0165f, room * .94f)) text(w, x, y, .0165f, kDim, 0, 1.f), y += .021f;
}
void draw(float mx, float my, bool empty) {
    const Map* m = paged();
    const int none = m ? -1 : side::nothingYet();
    if (none >= 0) drawGamePage(none, side::stateOf(none), false, mx, my);
    if (!m) {
        if (none >= 0) empty = false;
        else if (!g_list.problem.empty() && !empty) {}  // beside tiles the strip under them says it (mapcat.h)
        else if (!g_list.problem.empty()) lines({cantRead()}, kPageX, kTop + .02f, kPageX1 - kPageX);
        else if (empty && !pick::there() && g_search.empty() && mounter::g_status.adds) {}  // the first ones are being made: the menu's last line says how far
        else if (empty && !pick::there() && g_search.empty()) lines({mounter::g_cfg.on ? mounter::empty() : "No maps yet. They are made from other games on this PC, like Half-Life 2.", "Pick a game on the left: its page says what you need."}, kPageX, kTop + .02f, kPageX1 - kPageX);
        else if (empty) text("Nothing found", kPageX, kTop + .02f, .022f, kDim, 0, .5f);
        if (pick::there()) pick::drawStrip(mx, my, kPageX);
        return;
    }
    rect({kPageX - .004f, kTop, kPicW + .008f, kBottom - kTop - .004f}, kTile);
    picture(*m, kPageX, kTop + .004f, kPicW, kBottom - kTop - .012f);
    text(m->name, kRight, kTop + .004f, .026f, kText, 0, kRightW);
    char s[200];
    snprintf(s, sizeof s, "%s, %s", g_list.gameName.c_str(), g_list.chapters[m->chap].c_str());
    text(s, kRight, kTop + .040f, .0175f, kDim, 0, kRightW);
    snprintf(s, sizeof s, "%.0f MB on the card, %d x %d m, %d m high", m->mb, m->size[0], m->size[1], m->size[2]);
    text(s, kRight, kTop + .064f, .0175f, kDim, 0, kRightW);
    const bool asking = g_asked && !hereIs(*m) && !busy();
    if (asking) snprintf(s, sizeof s, "Go to %s? About 10 s of loading.", m->name.c_str());
    else snprintf(s, sizeof s, "%s", busy() && g_trip.to.name == m->name ? "Loading..." : hereIs(*m) ? "You're here." : "");
    text(s, kRight, kTop + .092f, .019f, hereIs(*m) ? kSand : kText, 0, kRightW);
    const std::vector<Btn> v = buttons();
    for (const Btn& b : v) {
        button(b.b, b.label, mx, my, b.what == B_YES || (b.what == B_GO && !asking) ? MAIN : PLAIN);
    }
    std::vector<std::string> say = {floorOf(*m) ? "It has a floor: you walk on it, and drive the car you drive. V flies (noclip)." : mfloor::on() ? "No floor file for it: you arrive in noclip (V). V again drops you into the sea." : "Map Floors are off (Options > Sandbox): you arrive in noclip (V)."};
    if (const char* cant = runner::cant()) say = {cant};
    else if (const char* yet = runner::untestedLine()) say.push_back(yet);
    if (friends()) say.push_back("Only you see this map.");
    if (hereIs(*m) && *mapLifeLine()) say.insert(say.begin(), mapLifeLine());
    lines(say, kRight, (v.empty() ? kTop + .13f : v.back().b.y + kBtnH) + .012f, kRightW);
}
bool click(float x, float y) {
    const Map* m = paged();
    if (g_tab != MAPS) return false;
    if (!m) {  // the tiles' own buttons (mapcat.h); the rest of a tile opens its page (act)
        if (const int none = side::nothingYet(); none >= 0 && gamePageClick(none, side::stateOf(none), false, x, y)) return true;
        if (!pick::there()) return false;
        if (pick::stripClick(x, y)) return true;
        const std::vector<const Item*> v = shown();
        const Grid g = grid();
        for (int i = 0; i < g.cols * g.rows; ++i) {
            const size_t k = size_t(g_scroll * g.cols + i);
            const Box b = tileBox(g, i);
            if (k < v.size() && b.has(x, y)) return pick::tileClick(*v[k], b, x, y);
        }
        return pick::g_sure.clear(), pick::g_sureAll = false, false;
    }
    for (const Btn& b : buttons()) {
        if (!b.b.has(x, y)) continue;
        const Link& k = b.what == B_NEXT ? m->next : m->prev;
        switch (b.what) {
            case B_GO:
                if (const char* why = drawer(true)) { notify(why); break; }  // nothing starts, and nothing is asked
                g_asked = true;
                break;
            case B_AGAIN: notify(runner::tryAgain() ? "Maps get one more try. Start the game again." : "That didn't work. Start the game again, then try once more."); break;
            case B_NO: g_asked = false; break;
            case B_YES: go(*m, nullptr); break;
            case B_LEAVE: leaveMap(); break;
            case B_LIST: g_page = -1, g_asked = false, g_search = g_pageSearch; break;
            case B_LIFE: mapLifeClick(0); break;
            case B_NOISE: mapLifeClick(1); break;
            case B_LIFELIST: mapLifeClick(2); break;
            case B_WEATHER: mapLifeClick(3); break;
            case B_PEOPLE: mapLifeClick(4); break;
            case B_MARKS: mapMarksClick(); break;
            case B_LOOSE: mapLifeClick(5); break;
            case B_BREAK: mapLifeClick(6); break;
            case B_STAND: mapLifeClick(7); break;
            case B_NEXT:
            case B_PREV: {
                const int to = indexOf(g_list.maps, k.to);
                if (to < 0) break;
                if (hereIs(*m) && !busy()) { go(g_list.maps[size_t(to)], &k); break; }  // on it: on to that one, where HL2 would put you
                g_page = to, g_asked = false;  // else its page
                break;
            }
        }
        return true;
    }
    return false;
}
bool act(const Item& i) {
    if (g_tab == MAPS && i.key >= kKey && i.key < kKey + g_list.maps.size()) return g_page = int(i.key - kKey), g_pageCat = g_cat[MAPS], g_pageSearch = g_search, g_search.clear(), g_asked = false, true;
    if (g_tab != OPTIONS || !(g_here.on || busy())) return false;
    if (i.key == places::BACK) return leaveMap(), true;
    const bool trip = (i.key >= places::GO && i.key < places::GO + places::kMapN) || i.key == places::JOIN || i.key == areaa::kGo;
    if (trip && busy()) return notify("One moment, a map is loading"), true;  // never two trips at once
    if (trip) handOver();
    return false;
}
}  // namespace maps
bool mapsTab() { return true; }  // always: the games we support show there, also on a PC that has none of them (gamelist.h)
std::vector<SideRow> mapsRows() { return maps::side::rows(); }
void mapsRowClick(int c) { maps::side::click(c); }
bool mapsAct(const Item& i) { return maps::act(i); }
bool mapsClick(float x, float y) { return maps::click(x, y); }
std::vector<const Item*> mapsShown() { return maps::shown(); }
void drawMaps(float mx, float my, bool empty) { maps::draw(mx, my, empty); }
std::string mapsFoot(uint32_t* rgba) {  // in the menu's last line instead of what a click does: maps can't be drawn, or what the map maker does ("Adding 2 new maps (...)...")
    if (maps::paged()) return {};
    if (const char* cant = runner::cant()) return *rgba = kCare, cant;
    if (const char* yet = runner::untestedLine(); yet && (maps::pick::there() || mounter::g_line.empty())) return *rgba = kDim, yet;
    return *rgba = kDim, maps::pick::there() ? std::string() : mounter::g_line;
}
void drawMapTile(const Item& i, const Box& b, float mx, float my) { maps::drawTile(i, b, mx, my); }
bool mapsLoading() { return maps::busy(); }  // its small panel stands at the bottom
float mapsStrip() { return maps::pick::there() ? maps::pick::kStrip : 0; }  // mapcat.h: the line and the buttons under the tiles
bool mapsOut() { return maps::out(); }
void mapsLeaving() { if (maps::g_here.on || maps::busy() || maps::g_back.valid) maps::leave(maps::endWhy(), true); }
void mapsUnloading() { maps::unloading(); }
void setMapFloors(bool on) {  // Options > Sandbox > Map Floors. On a map: off, and you fly (in a car: back where you were); on, and it comes under you
    mfloor::g_on = on;
    const Ped p = me();
    if (!maps::g_here.on || maps::busy() || !exists(p)) return notify(on ? "Map Floors are on: on a map with a floor file you walk and drive on it" : "Map Floors are off: on a map you fly in noclip (V)");
    if (!on) {
        const bool had = mfloor::g_step != mfloor::OFF;
        mfloor::off("turned off");
        if (!had) return notify("Map Floors are off: on a map you fly in noclip (V)");
        if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return maps::leave("Map Floors off", true), notify("Map Floors are off: back where you were (a car can't fly)");
        if (!g_flying) maps::fly(p);
        return notify("Map Floors are off: you're in noclip (V)");
    }
    if (mfloor::g_step != mfloor::OFF || !maps::floorOf(maps::g_here.map)) return notify(mfloor::g_step != mfloor::OFF ? "Map Floors are on" : "Map Floors are on, but this map has no floor file");
    land();
    const Entity mover = mfloor::moverOf(p);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(mover, FALSE);
    places::hold(mover, at);
    maps::g_here.toldFloor = false;
    mfloor::g_soundDir = maps::g_list.dir + L"\\sounds";
    mfloor::want(maps::floorPath(maps::g_here.map));
    mfloor::begin(maps::g_here.map.at, mover, at - vec(0, 0, mfloor::liftOf(mover)), ENTITY::GET_ENTITY_HEADING(mover), 60, 4);  // flying: the nearest floor under you, or one just over your feet
    notify("Map Floors are on: the floor comes under you in a moment");
}
