// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Props of the games the player has installed (Props > Mounted Games > <game>): the part in the game. Included by menu.h, inside its namespace,
// after guns.h and before tools.h. What needs no game is in hl2core.h; Vodka's side in meshdraw.h; making one is mapprops.py's (mounter\MAPMAN.md).
//
// The lists are only names: thousands of them, read when a game is first opened. One that was never made shows its name on a dark tile; the first click
// asks mapprops.py for it (a small request file, the program runs hidden and waits two minutes for more) and it appears where you clicked once it is there.
//
// A click makes a GTA prop of about the same size (the host, hl2core::choose), the normal way (carryOut), and adopt() takes it on:
// while Vodka draws the mesh on it, the host is invisible (SET_ENTITY_VISIBLE, not alpha: dupes, co-op and the see-through tool
// all change alpha) and keeps its collision, so the physics gun, the tool gun, freeze, Z, dupes and falling all work on it as on any
// prop. Whenever Vodka can't draw it (no bridge, the file failed, F10 row off, no frames for 3 s), the host is shown instead: never an
// invisible thing that nothing draws. Friends see the host (co-op syncs props by model): nothing of this goes over the network.
bool offered(Kind kind, uint64_t key);  // things.h
extern int g_tab, g_cat[], g_scroll;
extern std::string g_search;
namespace runner { unsigned needs(); const char* early(); bool rdna(); }  // runner.h
namespace mounter { const char* cant(); void known(); std::wstring propScript(); HANDLE launch(const std::wstring& script, const std::wstring& args, DWORD priority); bool ready(ULONGLONG t); }  // mounter.h
#include "gamelist.h"
#include "gamestate.h"
void bringRow(int c);  // gamerows.h
bool gamePageClick(int i, const games::State& s, bool props, float x, float y);
namespace hl2 {
using namespace hl2core;
struct Of { std::vector<Item> items; std::vector<std::string> cats; std::unordered_map<std::string, size_t> at; uint64_t stamp = 0; };  // at: by the prop's full name
std::vector<Mounted> g_games;
std::unordered_map<std::string, Of> g_lists;  // by game, once it was opened (or a dupe names it)
std::vector<Item> g_tiles;                    // one for each game: the list of games itself
uint64_t g_stamp = 0;
unsigned g_version = 0;                       // goes up when a list was read: shown() keeps its last answer till then
std::string g_at;                             // the game that is open; empty: the list of games
int g_none = -1;                              // or the page of a supported game without props here (gamelist.h's number)
bool g_in = false;                            // Props shows the mounted games' side
ULONGLONG g_lookAt = 0;
std::wstring g_dir;  // Vodka's mesh folder, found once (Vodka reads its own config once too)
bool g_dirKnown = false;
constexpr uint64_t kGameTile = 0x4D47414D00000000ull;  // "MGAM": the tile of a game is this + its number
constexpr size_t kMostCats = 20;                       // folders of a game in the side bar; the small ones are under More
enum Row_ { ROW_MOUNTED = -1, ROW_GTA = -2 };          // rows that aren't a game or a group
const std::wstring& dir() {
    if (!g_dirKnown) g_dirKnown = true, g_dir = meshDir(), logf("hl2: the mesh folder is %s", narrow(g_dir).c_str());
    return g_dir;
}
uint64_t keyOf(const std::string& look) { return modelKey(look); }
std::string niceFolder(std::string f) {  // "props_c17" -> "C17"
    if (!f.compare(0, 6, "props_") && f.size() > 6) f = f.substr(6);
    return f.empty() ? "Props" : title(f);
}
Of& list(const std::string& game) {  // read when first asked for, and again when mapprops.py wrote a new one
    Of& o = g_lists[game];
    const std::wstring p = dir() + L"\\mounted\\" + widen(game) + L".txt";
    const uint64_t stamp = gameOk(game) ? stampOf(p) : 0;
    if (stamp == o.stamp) return o;
    o = Of{};
    o.stamp = stamp, ++g_version;
    std::string text;
    if (!stamp || !readSmall(p, &text, 1 << 23)) return o;
    const std::vector<std::string> names = readNames(text);
    std::map<std::string, size_t> folders;
    for (const std::string& n : names) ++folders[folderPart(n)];
    std::vector<std::pair<size_t, std::string>> big;
    for (const auto& f : folders) big.push_back({f.second, f.first});
    std::sort(big.begin(), big.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    const bool more = big.size() > kMostCats;
    if (more) big.resize(kMostCats);
    std::sort(big.begin(), big.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    std::map<std::string, int> cat;
    for (const auto& b : big) cat[b.second] = int(o.cats.size()), o.cats.push_back(niceFolder(b.second));
    if (more) o.cats.push_back("More");
    o.items.reserve(names.size());
    for (const std::string& n : names) {
        if (o.at.count(n)) continue;
        Item i;
        i.name = ownPart(n), i.look = lookOf(game, n), i.key = keyOf(i.look), i.low = n;
        for (char& c : i.low) c = c == '_' || c == '-' || c == '.' ? ' ' : char(tolower(uint8_t(c)));
        const auto c = cat.find(folderPart(n));
        i.cat = c != cat.end() ? c->second : int(o.cats.size()) - 1;
        o.at[n] = o.items.size();
        o.items.push_back(std::move(i));
    }
    logf("hl2: %s: %zu props in %zu groups", game.c_str(), o.items.size(), o.cats.size());
    return o;
}
std::wstring glbOf(const std::string& game, const std::string& name) { return propsDir(dir(), game) + L"\\" + widen(name) + L".glb"; }
std::wstring failOf(const std::string& game, const std::string& name) { return propsDir(dir(), game) + L"\\" + widen(name) + L".fail"; }
const Item* find(const std::string& look) {  // one of the lists' own
    std::string g, n;
    if (!splitLook(look, &g, &n)) return nullptr;
    const Of& o = list(g);
    const auto it = o.at.find(n);
    return it == o.at.end() ? nullptr : &o.items[it->second];
}
bool mounted(const std::string& look) {  // a dupe's G line names one of ours: never a path or a name from the file alone. Made before, or it can be made now
    std::string g, n;
    return splitLook(look, &g, &n) && (find(look) || isFile(glbOf(g, n)));
}

// ---- mapprops.py ----
struct Want { ULONGLONG t = 0; bool sent = false; };
std::unordered_map<std::string, Want> g_wants;  // looks that were asked for and aren't there yet
HANDLE g_proc = nullptr;
ULONGLONG g_startAt = 0, g_checkAt = 0;
unsigned g_files = 0;
bool g_soon = false;  // serve() waits until the mounter's Python was looked through
bool g_listing = false;  // it was started to list the games
bool running() {
    if (!g_proc) return false;
    if (WaitForSingleObject(g_proc, 0) == WAIT_TIMEOUT) return true;
    CloseHandle(g_proc), g_proc = nullptr;
    return false;
}
bool serve(ULONGLONG t) {  // it runs (or will in a moment)
    if (running()) return true;
    if (g_startAt && t - g_startAt < 4000) return false;
    if (mounter::cant() || dir().empty()) return false;
    const std::wstring script = mounter::propScript();
    if (script.empty()) return false;
    g_soon = !mounter::ready(t) && !mounter::cant();  // its Python is being looked through first: tick() comes back
    if (g_soon) return true;
    if (mounter::cant()) return false;
    g_startAt = t ? t : 1;
    CreateDirectoryW(dir().c_str(), nullptr);
    g_proc = mounter::launch(script, L"--serve --out \"" + dir() + L"\"", BELOW_NORMAL_PRIORITY_CLASS);
    if (g_proc) logf("hl2: mapprops.py started in the background");
    return g_proc != nullptr;
}
void send(ULONGLONG t) {  // what was asked for since the last tick, in one file
    std::string s;
    for (auto& w : g_wants)
        if (!w.second.sent) w.second.sent = true, s += "get " + w.first + "\n";
    if (s.empty()) return;
    const std::wstring d = dir() + L"\\propqueue";
    CreateDirectoryW(dir().c_str(), nullptr), CreateDirectoryW(d.c_str(), nullptr);
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    wchar_t b[80];
    swprintf_s(b, L"\\%015llu_%lu_%u", (ULONGLONG(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) / 10000, GetCurrentProcessId(), ++g_files);
    FILE* f = nullptr;
    if (_wfopen_s(&f, (d + b + L".tmp").c_str(), L"wb") || !f) return logf("hl2: the request couldn't be written");
    fputs(("RYKERS PROPQUEUE 1\n" + s).c_str(), f);
    fclose(f);
    MoveFileExW((d + b + L".tmp").c_str(), (d + b + L".req").c_str(), 0);
    serve(t);
}
void want(const std::string& look, ULONGLONG t) {
    std::string g, n;
    if (g_wants.count(look) || g_wants.size() >= 1000 || !splitLook(look, &g, &n)) return;
    DeleteFileW(failOf(g, n).c_str());  // ours, from a try before
    g_wants[look] = {t, false};
}
enum Got { COMING, MADE, NOT };
Got got(const std::string& look, ULONGLONG t, std::string* why) {  // asked now and then, not each frame
    std::string g, n, s;
    if (!splitLook(look, &g, &n)) return *why = "its name is odd", NOT;
    if (isFile(glbOf(g, n))) return MADE;
    const auto w = g_wants.find(look);
    if (w == g_wants.end()) return *why = "nobody asked for it", NOT;
    if (readSmall(failOf(g, n), &s, 200)) {
        for (char c : trimmed(s)) if (c >= 32 && c < 127) *why += c;
        return NOT;
    }
    if (const char* c = mounter::cant()) return *why = c, NOT;
    if (t - w->second.t > 180000) return *why = "it took longer than 3 minutes", NOT;
    return COMING;
}

// ---- The lists in the tab ----
std::string idOf(int i) { return !games::g_props.s[i].props.empty() ? games::g_props.s[i].props : games::kKnown[i].props; }  // a supported game's id here
int knownOf(const std::string& id) {
    for (int i = 0; i < games::kMany; ++i) if (!id.empty() && idOf(i) == id) return i;
    return games::kNoGame;
}
bool have(const std::string& id) { return !id.empty() && std::any_of(g_games.begin(), g_games.end(), [&](const Mounted& m) { return m.id == id; }); }
void refresh() {  // the menu opens, and every second while the games show: mapprops.py may have written them anew
    const uint64_t stamp = dir().empty() ? 0 : stampOf(dir() + L"\\mounted\\games.txt");
    if (stamp != g_stamp) {
        g_stamp = stamp, ++g_version, g_games.clear(), g_tiles.clear(), g_listing = false;
        std::string text;
        if (stamp && readSmall(dir() + L"\\mounted\\games.txt", &text)) g_games = readGames(text);
        games::g_props = text.compare(0, 18, "RYKERS PROPGAMES 1") ? games::Look{} : games::read(text);
        for (Mounted& m : g_games) if (const int k = knownOf(m.id); k >= 0) m.title = games::kKnown[k].name;  // "Episode One", not "HALF-LIFE 2 (episodic)"
        for (size_t i = 0; i < g_games.size(); ++i) {
            Item t;
            t.name = g_games[i].title + " " + std::to_string(g_games[i].count) + " props", t.low = lower(t.name), t.key = kGameTile + i;
            g_tiles.push_back(t);
        }
        logf("hl2: %zu games with props", g_games.size());
    }
    if (g_in && g_open && games::news(true, !running())) serve(GetTickCount64());
    if (!g_at.empty() && !have(g_at)) g_none = knownOf(g_at), g_at.clear(), g_cat[PROPS] = 0;  // the game that was open is gone: its page says so
    if (g_none >= 0 && have(idOf(g_none))) g_at = idOf(g_none), g_none = -1, g_cat[PROPS] = 0;  // and it came while its page was open
}
bool on() { return g_in && g_tab == PROPS; }
std::string flatSearch() {
    std::string s = g_search;
    for (char& c : s) c = c == '_' || c == '-' || c == '.' ? ' ' : char(tolower(uint8_t(c)));
    return s;
}
games::State stateOf(int i) { return games::stateOf(i, true, have(idOf(i)), 0); }
std::vector<SideRow> rows() {  // the way back, all games at once, every supported game, then the others that are here; the folders under the one that is open
    std::vector<SideRow> v;
    const bool quiet = !g_search.empty();
    auto add = [&](int c, const std::string& name, bool on) -> SideRow& { SideRow r; r.c = c, r.name = name, r.on = on && !quiet; v.push_back(r); return v.back(); };
    auto open = [&](const std::string& id) {
        if (id != g_at || g_at.empty()) return;
        const std::vector<std::string>& cats = list(id).cats;
        for (size_t i = 0; cats.size() > 1 && i < cats.size(); ++i) add(int(i) + 1, cats[i], g_cat[PROPS] == int(i) + 1).sub = true;
    };
    { SideRow& r = add(ROW_GTA, "< GTA VI", false); r.away = r.pin = true; }
    add(ROW_MOUNTED, "All Games", g_at.empty() && g_none < 0).pin = true;
    for (int i = 0; i < games::kMany; ++i) {
        if (games::workshop(i)) continue;  // only maps
        const games::State s = stateOf(i);
        SideRow& r = add(games::kGame + i, games::kKnown[i].name, g_none == i || (!g_at.empty() && idOf(i) == g_at && !g_cat[PROPS]));
        r.mark = games::mark(i, s, true), r.grey = s.st == games::MISSING, r.early = games::kKnown[i].early;
        open(idOf(i));
    }
    for (size_t k = 0; k < g_games.size(); ++k)
        if (knownOf(g_games[k].id) < 0) add(games::kGame + games::kMany + int(k), g_games[k].title, g_games[k].id == g_at && !g_cat[PROPS]), open(g_games[k].id);
    return v;
}
int gameRow() {  // the row of the game that is open
    const int i = g_at.empty() ? g_none : knownOf(g_at);
    for (size_t k = 0; i < 0 && k < g_games.size(); ++k) if (g_games[k].id == g_at) return games::kGame + games::kMany + int(k);
    return i < 0 ? ROW_MOUNTED : games::kGame + i;
}
void openGame(const std::string& id) { g_at = id, g_none = -1, g_cat[PROPS] = 0, g_scroll = 0, g_search.clear(); }
void rowClick(int c) {
    if (c > 0 && c < games::kGame) return void((g_cat[PROPS] = c, g_scroll = 0, g_search.clear()));  // a folder
    if (c >= games::kGame) {
        const int i = c - games::kGame;
        if (i >= games::kMany) return size_t(i - games::kMany) < g_games.size() ? openGame(g_games[size_t(i - games::kMany)].id) : void();
        openGame(have(idOf(i)) ? idOf(i) : "");
        if (g_at.empty()) g_none = i, serve(GetTickCount64());  // the mounter looks again: it may be here by now
        return;
    }
    g_in = c == ROW_MOUNTED, openGame("");
    if (!g_in) return;
    const ULONGLONG t = GetTickCount64();
    refresh();
    if (serve(t) && g_games.empty()) g_listing = true;
    if (g_games.size() == 1) g_at = g_games[0].id;  // nothing to choose
}
bool click(float x, float y) { return on() && g_none >= 0 && g_search.empty() && gamePageClick(g_none, stateOf(g_none), true, x, y); }
std::vector<const Item*> shown() {  // thousands: the last answer is kept until something changes
    static std::vector<const Item*> v;
    static std::string is;
    const std::string s = flatSearch();
    if (!g_at.empty()) list(g_at);
    else if (!s.empty()) for (const Mounted& m : g_games) list(m.id);
    const std::string now_ = g_at + "|" + std::to_string(g_none) + "|" + std::to_string(g_cat[PROPS]) + "|" + std::to_string(g_version) + "|" + s;
    if (now_ == is) return v;
    is = now_, v.clear();
    if (g_at.empty() && g_none < 0 && s.empty()) for (const Item& i : g_tiles) v.push_back(&i);
    for (const Mounted& m : g_games) {
        if (g_at.empty() ? s.empty() : m.id != g_at) continue;
        for (const Item& i : g_lists[m.id].items)
            if (s.empty() ? !g_cat[PROPS] || i.cat == g_cat[PROPS] - 1 : i.low.find(s) != std::string::npos) v.push_back(&i);
    }
    return v;
}
// Whether one was made already. Looked at once a second for those in view; one that is there stays there.
bool made(const Item& i) {
    static std::unordered_map<uint64_t, ULONGLONG> seen;  // 0: it is there, else when to look again
    const ULONGLONG t = GetTickCount64();
    const auto it = seen.find(i.key);
    if (it != seen.end() && (!it->second || t < it->second)) return !it->second;
    std::string g, n;
    const bool is = splitLook(i.look, &g, &n) && isFile(glbOf(g, n));
    seen[i.key] = is ? 0 : t + 1000;
    return is;
}
bool coming(const Item& i) { return g_wants.count(i.look) != 0; }
std::string icon(const Item& i) {
    std::string g, n;
    return splitLook(i.look, &g, &n) ? narrow(iconPath(dir(), g, n)) : "";
}
std::string note() {  // where the tiles would be: what it is waiting for
    const char* const why = mounter::cant();
    return why && g_games.empty() ? why : g_listing || running() ? "Looking through your games. The first time this takes about 15 seconds..." : "No props yet. Pick a game on the left: its page says what you need.";
}
bool bridge() { return meshdraw::open(GetTickCount64()); }

// ---- Making one ----
struct Later { Order o; ULONGLONG t; };
std::vector<Later> g_later;  // clicked, and being made: where you looked is kept
// What a click on one becomes: an order for its host, with the look kept in it. False: nothing is made, and it was said why.
bool prepare(Order* o) {
    const ULONGLONG t = GetTickCount64();
    std::string g, n;
    char m[240];
    if (!splitLook(o->look, &g, &n)) return false;
    const std::string mesh = meshName(g, n), own = ownPart(n);
    uint32_t err = 0;
    if (meshdraw::want(mesh, t, &err) == meshdraw::FAILED) {
        meshdraw::forget(mesh);  // the next click asks again
        snprintf(m, sizeof m, "%s can't be drawn: %s", own.c_str(), meshdraw::why(err));
        return notify(m), false;
    }
    Prop p;
    std::string json;
    if (readSmall(propsDir(dir(), g) + L"\\" + widen(n) + L".json", &json)) readSidecar(json, &p);
    float size[3] = {p.w, p.d, p.h};
    if (const vdb::MeshEntry* e = meshdraw::entry(mesh))
        if (vdb::get(e->state) == vdb::READY)
            for (int k = 0; k < 3; ++k)
                if (std::isfinite(e->bbox_max[k] - e->bbox_min[k]) && e->bbox_max[k] - e->bbox_min[k] > .001f) size[k] = e->bbox_max[k] - e->bbox_min[k];  // Vodka's own: exact
    static float hosts[kHostCount][3];
    for (int k = 0; k < kHostCount; ++k) {
        hosts[k][0] = hosts[k][1] = hosts[k][2] = 0;
        if (!offered(PROP, kHosts[k].key)) continue;  // not in this game's menu: the game can't make it, or doesn't say how big it is
        const Sizes s = sizesOf(kHosts[k].key);
        hosts[k][0] = s.hi.x - s.lo.x, hosts[k][1] = s.hi.y - s.lo.y, hosts[k][2] = s.hi.z - s.lo.z;
    }
    const Pick pick = hl2core::choose(size, hosts);
    if (!offered(PROP, kHosts[pick.host].key)) {
        snprintf(m, sizeof m, "No GTA prop to carry %s is in your menu: nothing was made", own.c_str());
        return notify(m), false;
    }
    o->item.key = kHosts[pick.host].key, o->lookScale = pick.scale, o->lookTurn = pick.turn;
    logf("hl2: %s (%.2f x %.2f x %.2f) on %s, turned %d, drawn %.2f times as big (fit %.2f)", o->look.c_str(), size[0], size[1], size[2], kHosts[pick.host].name, pick.turn, pick.scale, pick.score);
    return true;
}
std::string cantShow(const char* what) {  // by what the map drawer needs now: Fix finds nothing wrong when only DLSS is off
    const unsigned n = runner::needs();
    return std::string(what) + (n == 1 ? " need DLSS, FSR or XeSS. Turn one on in the game's graphics settings" : n == 2 ? " are off this time. Start the game again to get them back" : n == 3 ? runner::rdna() ? " don't work with Vodka-RDNA yet. Only a newer Rykers Mod can change that" : " don't work with this Vodka yet. Only a newer Rykers Mod can change that" : n == 4 && *runner::early() ? " are off for now, because the game stopped early. A map's page in the tab Maps brings them back" : n == 4 ? " are off: the game stopped with them on this Vodka. A map's page in the tab Maps can try again" : " can't be shown right now. Open the Rykers Mod app and press Fix");
}
size_t waits() { return g_later.size(); }
void order(Order o) {  // spawn() (menu.h) has worked out where
    const ULONGLONG t = GetTickCount64();
    o.look = o.item.look;
    if (!meshdraw::open(t)) return notify(cantShow("Props of other games").c_str());
    if (made(o.item)) { if (prepare(&o)) g_orders.push_back(o); return; }
    if (const char* why = mounter::cant()) return notify(why);
    if (g_later.size() >= 8) return notify("One moment, I'm still making the last ones");
    want(o.look, t);
    g_later.push_back({o, t});
    notify(("Making " + o.item.name + " the first time: it comes where you clicked, in a few seconds").c_str());
}

// ---- The ones there are ----
struct Live {
    Entity e;
    uint64_t model = 0;      // the host's, as it was made: when the game gives its number to something else, this one is over
    std::string look, mesh;  // "hl2:name", and Vodka's name for it
    float scale = 1;
    int turn = 0;
    uint32_t key = 0;        // for Vodka: the same thing from frame to frame (motion vectors)
    bool hidden = false, there = false, dead = false;  // there: its file is made; dead: it can't be
    ULONGLONG checkAt = 0;
};
std::vector<Live> g_live;
uint32_t g_keys = 0;
std::unordered_set<std::string> g_told;  // meshes whose trouble was said already
std::unordered_map<std::string, ULONGLONG> g_used;  // Vodka's names of ours -> when one was last there: let go a minute after the last
ULONGLONG g_sweepAt = 0;
ULONGLONG g_darkFor = 0, g_darkAt = 0;    // ms of play in which nothing was drawn: a pause menu draws nothing and is no fault
int g_darkTimer = 0;
bool g_toldDark = false;                 // "Vodka isn't drawing" was said
constexpr size_t kMostLive = 1000;
void show(Live& l, bool hide) {
    if (exists(l.e)) ENTITY::SET_ENTITY_VISIBLE(l.e, !hide);
    l.hidden = hide;
}
// A host that was just made (menu.h carryOut, dupes.h putDown): from now on its mesh is drawn on it.
void adopt(const Entity& e, const std::string& look, float scale, int turn) {
    std::string g, name;
    if (!exists(e) || !splitLook(look, &g, &name)) return;
    g_live.erase(std::remove_if(g_live.begin(), g_live.end(), [&](const Live& l) { return l.e == e; }), g_live.end());
    if (g_live.size() >= kMostLive) return logf("hl2: %zu of them already: %s stays the GTA prop it is", g_live.size(), name.c_str());
    Live l;
    l.e = e, l.model = menu::keyOf(e), l.look = look, l.mesh = meshName(g, name), l.scale = within(scale, .5f, 2.f), l.turn = turn, l.key = ++g_keys;
    l.there = isFile(glbOf(g, name));
    const ULONGLONG t = GetTickCount64();
    if (!l.there && find(look)) hl2::want(look, t);  // out of a dupe, never made on this PC: made now, its host shows till then
    g_live.push_back(l);
    meshdraw::open(t);  // a dupe put down before the menu was ever opened: the bridge may not be known yet
}
bool carried(const Entity& e, std::string* look, float* scale, int* turn) {  // dupes.h: what a host carries
    for (const Live& l : g_live)
        if (l.e == e) return *look = l.look, *scale = l.scale, *turn = l.turn, true;
    return false;
}
bool drawItem(const Live& l, vdb::Item* it) {
    const vdb::MeshEntry* me = meshdraw::entry(l.mesh);
    if (!me) return false;
    float lo[3], hi[3];
    for (int k = 0; k < 3; ++k) {
        lo[k] = me->bbox_min[k], hi[k] = me->bbox_max[k];
        if (!std::isfinite(lo[k]) || !std::isfinite(hi[k]) || hi[k] < lo[k] || hi[k] - lo[k] > 200.f) return false;
    }
    const Axes a = axesOf(l.e);
    const Vector3 o = outOf(l.e, vec(0, 0, 0));
    const Sizes s = sizesOf(l.model);
    const float r[3] = {a.r.x, a.r.y, a.r.z}, f[3] = {a.f.x, a.f.y, a.f.z}, u[3] = {a.u.x, a.u.y, a.u.z}, at[3] = {o.x, o.y, o.z}, hlo[3] = {s.lo.x, s.lo.y, s.lo.z}, hhi[3] = {s.hi.x, s.hi.y, s.hi.z};
    float m[4][3];
    hl2core::place(r, f, u, at, hlo, hhi, lo, hi, l.turn, l.scale, m);
    for (int i = 0; i < 4; ++i)
        if (!std::isfinite(m[i][0] + m[i][1] + m[i][2])) return false;
    *it = vdb::Item{};
    it->mesh = uint16_t(me - meshdraw::g.b->meshes);
    it->generation = me->generation;
    it->key = l.key;
    it->tint = 0xFFFFFFFFu;
    it->flags = l.e == g_held.e || ENTITY::GET_ENTITY_SPEED(l.e) > .05f ? vdb::MOVING : 0u;
    memcpy(it->m, m, sizeof m);
    return true;
}
void requests(ULONGLONG t) {  // what mapprops.py finished: the clicks go on, the asks end
    send(t);
    if (t < g_checkAt) return;
    g_checkAt = t + 250;
    if (g_in && g_open && g_tab == PROPS && t >= g_lookAt) g_lookAt = t + 1000, refresh();
    bool open_ = false;
    for (size_t i = 0; i < g_later.size();) {
        std::string why;
        const Got is = got(g_later[i].o.look, t, &why);
        if (is == COMING) { ++i; continue; }
        Order o = g_later[i].o;
        g_later.erase(g_later.begin() + long(i));
        if (is == NOT) { notify((o.item.name + " can't be made: " + why).c_str()); continue; }
        if (prepare(&o)) g_orders.push_back(o);
    }
    for (auto it = g_wants.begin(); it != g_wants.end();) {
        std::string why;
        const Got is = got(it->first, t, &why);
        const bool used = std::any_of(g_live.begin(), g_live.end(), [&](const Live& l) { return !l.there && !l.dead && l.look == it->first; });  // tick() ends that one
        if (is == COMING) open_ = true;
        it = is != COMING && !used ? g_wants.erase(it) : std::next(it);
    }
    if (open_) serve(t);  // it ended just before the click, or was never there
}
// Each tick, in sandbox and in the story, before meshdraw::tick(): the items for Vodka, and whether each host is to be seen.
void tick(bool on, bool loading, ULONGLONG t) {
    if (g_soon) serve(t);
    if (!on) g_live.clear(), g_later.clear();  // gone with the story's load (leaving() showed them first)
    if (on && !loading) {
        requests(t);
        bool dark = false;
        for (size_t i = 0; i < g_live.size();) {
            Live& l = g_live[i];
            if (!exists(l.e) || menu::keyOf(l.e) != l.model) { g_live.erase(g_live.begin() + long(i)); continue; }  // Z, delete, Remove All, a load: its host is gone
            ++i;
            char m[240];
            if (!l.there) {
                if (l.dead || t < l.checkAt) continue;
                l.checkAt = t + 500;
                std::string why;
                const Got is = got(l.look, t, &why);
                l.there = is == MADE, l.dead = is == NOT;
                if (l.dead && g_told.insert(l.mesh).second) notify((ownPart(l.look) + " can't be made (" + why + "): the GTA prop under it shows instead").c_str());
                if (!l.there) continue;
                l.checkAt = 0;
            }
            g_used[l.mesh] = t;
            uint32_t err = 0;
            ULONGLONG since = 0;
            const meshdraw::State s = meshdraw::want(l.mesh, t, &err, &since);
            vdb::Item it;
            const bool drawn = s == meshdraw::READY && drawItem(l, &it);
            if (drawn) meshdraw::add(it);
            if (s == meshdraw::FAILED && g_told.insert(l.mesh).second) {
                snprintf(m, sizeof m, "%s can't be drawn (%s): the GTA prop under it shows instead", ownPart(l.look).c_str(), meshdraw::why(err));
                notify(m);
            }
            if (s == meshdraw::WAITING && t - since > 15000 && g_told.insert(l.mesh).second) {
                logf("hl2: %s isn't loaded after 15 s", l.mesh.c_str());
                snprintf(m, sizeof m, kPublic ? runner::needs() == 1 ? "%s needs DLSS, FSR or XeSS on in the game's graphics settings: you see the GTA prop under it" : runner::needs() == 2 ? "%s can't be shown this time: you see the GTA prop under it. Start the game again" : *runner::early() ? "%s can't be shown for now: you see the GTA prop under it. A map's page in the tab Maps brings it back" : runner::needs() >= 3 ? "%s doesn't work with this Vodka yet: you see the GTA prop under it. Only a newer Rykers Mod can change that" : "%s can't be shown right now: you see the GTA prop under it. Open the Rykers Mod app and press Fix" : "Vodka hasn't loaded %s yet: is F10 > Picture > Extra meshes (test) on? Until then the GTA prop under it shows", ownPart(l.look).c_str());
                notify(m);
            }
            const bool hide = drawn && meshdraw::drawing(t);
            dark |= drawn && !hide;
            if (hide != l.hidden) show(l, hide);
            else if (hide && t >= l.checkAt) {  // the game, or another part of the mod, showed it again
                l.checkAt = t + 1000;
                if (ENTITY::IS_ENTITY_VISIBLE(l.e)) show(l, true);
            }
        }
        const int timer = MISC::GET_GAME_TIMER();
        g_darkFor = !dark ? 0 : g_darkFor + (timer != g_darkTimer && gameInFront() ? std::min(t - g_darkAt, 200ull) : 0);
        g_darkTimer = timer, g_darkAt = t;
        if (g_darkFor > 2500 && !g_toldDark && !(meshdraw::waking() && meshdraw::g.itemsSince && t - meshdraw::g.itemsSince < meshdraw::kWakes)) g_toldDark = true, logf("hl2: nothing is being drawn"), notify(kPublic ? cantShow("Props from your games").c_str() : "Vodka isn't drawing: F10 > Picture > Extra meshes (test), and DLSS, FSR or XeSS on? Until then the GTA props under them show");
        if (!dark && g_toldDark && !g_live.empty() && meshdraw::drawing(t) && meshdraw::g.framesAt && t - meshdraw::g.framesAt < 100) g_toldDark = false;  // drawing again: may be said again
        if (t >= g_sweepAt) {  // a mesh nobody has any more goes off the card after a minute
            g_sweepAt = t + 5000;
            for (auto it = g_used.begin(); it != g_used.end();) {
                const vdb::MeshEntry* e = meshdraw::entry(it->first);
                const uint32_t s = e ? vdb::get(e->state) : uint32_t(vdb::FREE);
                const bool go = t - it->second > 60000 && (!e || s == vdb::READY || s == vdb::FAILED);
                if (go) meshdraw::forget(it->first);
                it = go ? g_used.erase(it) : std::next(it);
            }
        }
    }
}
void leaving() {  // sandbox ends: no invisible thing is left behind, not even for the seconds before the load. (The bridge itself is maps.h's to let go.)
    for (Live& l : g_live)
        if (l.hidden) show(l, false);
    g_live.clear(), g_later.clear(), g_wants.clear(), g_told.clear();
    for (const auto& u : g_used) {
        const vdb::MeshEntry* e = meshdraw::entry(u.first);
        if (e && (vdb::get(e->state) == vdb::READY || vdb::get(e->state) == vdb::FAILED)) meshdraw::forget(u.first);  // one still loading: maps.h's orphanTick
    }
    g_used.clear();
    g_toldDark = false;
}
void unloading() { leaving(); if (g_proc) CloseHandle(g_proc), g_proc = nullptr; }  // Insert, or the game closes; mapprops.py ends by itself
}  // namespace hl2
