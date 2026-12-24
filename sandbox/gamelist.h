// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The games we support: all of them, always in the same order down the side of the tab Maps and of Props > Mounted Games, greyed out when they aren't
// on this PC. No natives in here: test\gamelist.cpp checks it alone.
//
// The table is the mounter's (mounter\mount\gamelist.py) once more, for a PC where the mounter has never looked, or its catalogue can't be read; the
// mounter's tests\test_gamelist.py compares the two line by line, so a game is added in both. How each game stands comes from the lines "support" and "of"
// in catalog.txt and mounted\games.txt; look() is the plain answer for the games they say nothing of. From a file only a key, a state and a reason are
// taken, each only when it is one of those below: the names, the words and the Steam numbers are always the ones built in here.
#pragma once
#include "hl2core.h"
#include <map>
#include <unordered_map>

namespace gamelist {
struct Known { const char *key, *name; unsigned app; const char *parent, *engine; bool early; const char *folder, *mod, *props, *chapters, *what; };
constexpr Known kKnown[] = {
    {"hl2", "Half-Life 2", 220, "", "source", false, "Half-Life 2", "hl2", "hl2", "# hl2", "The shooter from 2004."},
    {"lc", "Lost Coast", 340, "hl2", "source", false, "Half-Life 2", "lostcoast", "lostcoast", "lc", "One more level of Half-Life 2, from 2005."},
    {"ep1", "Episode One", 380, "hl2", "source", false, "Half-Life 2", "episodic", "episodic", "ep1", "What comes after Half-Life 2, from 2006."},
    {"ep2", "Episode Two", 420, "hl2", "source", false, "Half-Life 2", "ep2", "ep2", "ep2", "What comes after Episode One, from 2007."},
    {"gmod", "Garry's Mod", 4000, "", "source", false, "GarrysMod", "garrysmod", "garrysmod", "gm", "The sandbox game from 2006."},
    {"bms", "Black Mesa", 362890, "", "source", false, "Black Mesa", "bms", "bms", "bm rte", "Half-Life, made anew by fans."},
    {"hl", "Half-Life", 70, "", "gold", true, "Half-Life", "valve", "", "gsvalvec438", "The shooter from 1998."},
    {"opfor", "Opposing Force", 50, "", "gold", true, "Half-Life", "gearbox", "", "gsgearboxc5bf", "An add-on to Half-Life, from 1999."},
    {"bshift", "Blue Shift", 130, "", "gold", true, "Half-Life", "bshift", "", "gsbshiftdabc", "An add-on to Half-Life, from 2001."},
    {"sven", "Sven Co-op", 225840, "", "gold", true, "Sven Co-op", "svencoop", "", "gssvencoope9db", "Half-Life with friends. Free on Steam."},
    {"workshop", "Workshop Maps", 0, "", "workshop", false, "", "", "", "ws gw bw", "Maps by other players of Half-Life 2, Garry's Mod and Black Mesa."},
};
constexpr int kMany = int(sizeof kKnown / sizeof kKnown[0]);
enum St { READY, FOUND, UNFINISHED, MISSING, UNSAID };
constexpr const char* kStates[] = {"ready", "found", "unfinished", "missing"};
constexpr const char* kWhy[] = {"loading", "nomaps", "empty", "off", "part", "branch"};
int indexOf(const std::string& key) {
    for (int i = 0; i < kMany; ++i) if (key == kKnown[i].key) return i;
    return -1;
}
int parentOf(int i) { return *kKnown[i].parent ? indexOf(kKnown[i].parent) : -1; }
bool workshop(int i) { return !kKnown[i].app; }
bool sameWord(const char* list, const std::string& w) {  // one of the words of "ws gw bw"
    for (const char* p = strstr(list, w.c_str()); p && !w.empty(); p = strstr(p + 1, w.c_str()))
        if ((p == list || p[-1] == ' ') && (!p[w.size()] || p[w.size()] == ' ')) return true;
    return false;
}

struct State { St st = UNSAID; std::string why, props; };  // props: the game's id in the lists of props
struct Look { State s[kMany]; std::unordered_map<std::string, int> of; };  // of: a chapter's key -> its game
std::string otherMaps(const std::string& k) { return k.size() > 3 && !k.compare(0, 2, "gs") && k.back() == 'x' ? k.substr(0, k.size() - 1) : k; }  // "gs...x": the other maps of "gs..."
int gameOf(const Look& l, const std::string& key) {  // whose chapter; -1: another game's
    const auto it = l.of.find(key);
    if (it != l.of.end()) return it->second;
    if (!key.empty() && key[0] >= '0' && key[0] <= '9') return indexOf("hl2");
    const std::string k = otherMaps(key);
    for (int i = 0; i < kMany; ++i) if (sameWord(kKnown[i].chapters, k)) return i;
    return -1;
}
std::vector<std::string> fields(const std::string& s) {
    std::vector<std::string> v(1);
    for (char c : s) if (c == '|') v.emplace_back(); else v.back() += c;
    return v;
}
void line(Look* l, const std::string& s) {  // one line of catalog.txt or games.txt; any other line, and a broken one, does nothing
    if (!s.compare(0, 8, "support ")) {
        const std::vector<std::string> f = fields(s.substr(8));
        const int i = f.size() >= 4 ? indexOf(f[0]) : -1;
        if (i < 0 || l->s[i].st != UNSAID) return;
        for (int k = 0; k < 4; ++k) if (f[1] == kStates[k]) l->s[i].st = St(k);
        if (l->s[i].st == UNSAID) return;
        for (const char* w : kWhy) if (f[2] == w) l->s[i].why = w;
        if (hl2core::gameOk(f[3])) l->s[i].props = f[3];
    } else if (!s.compare(0, 3, "of ")) {
        const std::vector<std::string> f = fields(s.substr(3));
        const int i = f.size() == 2 ? indexOf(f[1]) : -1;
        if (i >= 0 && !f[0].empty() && f[0].size() <= 64 && l->of.size() < 2000) l->of.emplace(f[0], i);
    }
}
Look read(const std::string& text) {
    Look l;
    for (size_t at = 0; at < text.size();) {
        const size_t to = std::min(text.find('\n', at), text.size());
        if (to - at < 400) line(&l, hl2core::trimmed(text.substr(at, to - at)));
        at = to + 1;
    }
    return l;
}

// ---- Without the mounter's word: what Steam's own small files say (steamapps\appmanifest_<id>.acf), and whether the game's folder is there
std::string acfValue(const std::string& t, const char* key) {  // "StateFlags"  "4" -> 4
    const size_t k = t.find(std::string("\"") + key + "\"");
    if (k == std::string::npos) return "";
    const size_t a = t.find('"', k + strlen(key) + 2), b = a == std::string::npos ? a : t.find('"', a + 1);
    return b == std::string::npos ? "" : t.substr(a + 1, b - a - 1);
}
bool folderThere(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
void look(const std::vector<std::wstring>& libraries, State out[kMany]) {  // as gamelist.py's look(), but nobody has looked for maps
    struct { bool on = false, here = false, done = true, branch = false; } g[kMany];
    for (int i = 0; i < kMany; ++i) {
        if (workshop(i)) continue;
        for (const std::wstring& lib : libraries) {
            const std::wstring apps = lib + L"\\steamapps\\";
            std::string t;
            if ((!g[i].on || !g[i].done) && hl2core::readSmall(apps + L"appmanifest_" + std::to_wstring(kKnown[i].app) + L".acf", &t, 1 << 18)) {
                const std::string flags = acfValue(t, "StateFlags"), branch = acfValue(t, "BetaKey");
                const bool done = flags.empty() || atoi(flags.c_str()) & 4;
                if (!g[i].on || done) g[i].on = true, g[i].done = done, g[i].branch = !branch.empty() && branch != "public";  // in two libraries: the one that is whole
            }
            g[i].here = g[i].here || folderThere(apps + L"common\\" + hl2core::widen(kKnown[i].folder) + L"\\" + hl2core::widen(kKnown[i].mod));
        }
    }
    for (int i = 0; i < kMany; ++i) {
        State& s = out[i] = State{};
        const int up = parentOf(i), m = up >= 0 ? up : i;
        if (workshop(i)) {
            const bool any = g[indexOf("hl2")].on || g[indexOf("gmod")].on || g[indexOf("bms")].on;
            s.st = any ? UNFINISHED : MISSING, s.why = any ? "unlooked" : "";
        } else if (!g[m].on) s.st = MISSING;
        else if (!g[m].done) s.st = UNFINISHED, s.why = "loading";
        else if (!g[i].here) s.st = up >= 0 ? MISSING : UNFINISHED, s.why = up < 0 ? "nomaps" : g[m].branch ? "branch" : "part";
        else s.st = UNFINISHED, s.why = "unlooked";
    }
}

// ---- The words ----
// props: in Props > Mounted Games. A GoldSource game has no list of props: there it is only said where its maps are.
bool mapsOnly(int i) { return !*kKnown[i].props; }
const char* mark(int i, const State& s, bool props) {  // the small words in the row; "": none
    if (s.why == "looking") return "One moment";
    if (s.st == MISSING) return "Not installed";
    if (props && mapsOnly(i)) return "Maps only";
    if (s.st == FOUND) return props ? "Not listed yet" : "Get maps";
    if (s.st != UNFINISHED) return "";
    return s.why == "loading" ? "Steam is busy" : s.why == "empty" ? "None yet" : s.why == "off" ? "Switched off" : s.why == "nomaps" ? "Files missing" : "Not checked yet";
}
unsigned storeOf(int i, const State& s) {  // the Steam number whose page helps here; 0: none does
    if (s.st != MISSING || workshop(i) || s.why == "part" || s.why == "branch") return 0;
    const int up = parentOf(i);  // the parts of Half-Life 2 have no page of their own any more
    return kKnown[up >= 0 ? up : i].app;
}
std::string storeLabel(int i) { const int up = parentOf(i); return up >= 0 ? std::string("Show ") + kKnown[up].name + " On Steam" : "Show It On Steam"; }
std::string link(unsigned app, bool steam) {  // only the numbers of the table
    if (!app || std::none_of(kKnown, kKnown + kMany, [&](const Known& k) { return k.app == app; })) return "";
    return steam ? "steam://store/" + std::to_string(app) : "https://store.steampowered.com/app/" + std::to_string(app) + "/";
}
std::wstring programOf(const std::wstring& command) {  // "C:\\x y\\steam.exe" -- "%1" -> C:\x y\steam.exe
    if (!command.empty() && command[0] == L'"') return command.substr(1, command.find(L'"', 1) - 1);
    const size_t e = command.find(L".exe");
    return e == std::wstring::npos ? L"" : command.substr(0, e + 4);
}
// A game with nothing to show: what it is, and what to do. Short lines. cant: why the mounter can't run (null: it can)
std::vector<std::string> page(int i, const State& s, bool props, const char* cant = nullptr) {
    const Known& k = kKnown[i];
    const int up = parentOf(i);
    const std::string its = up >= 0 ? kKnown[up].name : k.name, what = props ? "props" : "maps", get = props ? "" : " Press Get on the ones you want.";
    std::vector<std::string> v = {k.what};
    auto say = [&](const std::string& l) { v.push_back(l); };
    if (s.why == "looking") return say("Looking in your Steam folders..."), v;
    if (props && mapsOnly(i)) {
        say("Only its maps work here, not its props.");
        return say(s.st == MISSING ? "Install it from Steam, and its maps show up in the tab Maps." : "They are in the tab Maps."), v;
    }
    if (s.st == MISSING) {
        if (workshop(i)) say("You need one of those games installed from Steam, and a map of it from its Steam Workshop."), say("Install one, then come back here: the maps show up by themselves.");
        else if (s.why == "branch") say("On Steam it is a part of " + its + ". You have " + its + ", but set to another version, without this part."), say("In Steam, right click " + its + ", then Properties, Betas: pick None. Then come back here.");
        else if (s.why == "part") say("On Steam it is a part of " + its + ". You have " + its + ", but the files of this part aren't there."), say("In Steam, right click " + its + ", then Properties, Installed Files, Verify. Then come back here.");
        else say(up >= 0 ? "You need " + its + " installed from Steam: this is a part of it." : "You need this game installed from Steam."), say("Install it, then come back here: its " + what + " show up by themselves." + get);
        return v;
    }
    if (s.why == "off") return say("It is switched off (gold=0 in Rykers\\mounter.txt)."), v;
    if (s.why == "loading") say("Steam isn't done with " + its + " yet. Its " + what + " show up here by themselves when it is.");
    else if (s.why == "empty") say("You have no Workshop maps yet. In Steam, open the Workshop of one of these games and subscribe to a map."), say("When Steam has it, come back here: it shows up by itself.");
    else if (s.why == "nomaps") say("It is installed, but there are no " + what + " in it."), say("In Steam, right click " + its + ", then Properties, Installed Files, Verify. Then come back here.");
    else {
        const std::string here = workshop(i) ? "The games for it are on this PC" : "It is on this PC";
        if (cant) say(here + "."), say(cant);
        else say(here + ". The map mounter looks through it in the background."), say("Its " + what + " show up here by themselves." + get);
    }
    return v;
}
constexpr char kEarly[] = "Early: not tested much yet. Some things in it may look or work wrong.";
}  // namespace gamelist
