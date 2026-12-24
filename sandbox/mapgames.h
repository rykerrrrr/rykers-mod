// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The rows down the side of the tab Maps: all maps, every supported game (gamelist.h), then the other games whose maps are here; under the one that is
// open its chapters, when it has more than one. Included by maps.h, inside its namespace, before mapcat.h. Drawn and clicked in gamerows.h.
// g_cat[MAPS]: 0 all, below games::kGame a chapter (as in every tab), from there on a game.
namespace side {
struct Chap { std::string key; int game; };
std::vector<Chap> g_chaps;        // beside g_tabs[MAPS].cats
std::vector<std::string> g_others;  // the games that aren't in our table, by the key of their first chapter: numbered on from kMany
struct Count { int made = 0, all = 0; };
std::vector<Count> g_count;
int chaptersOf(int game) { return int(std::count_if(g_chaps.begin(), g_chaps.end(), [&](const Chap& c) { return c.game == game; })); }
void begin() { g_chaps.clear(), g_others.clear(), g_count.assign(size_t(games::kMany), Count{}); }
void add(const std::string& key, std::string chapter, const std::string& name, uint64_t item) {  // put(), and whose it is
    const std::vector<std::string>& cats = g_tabs[MAPS].cats;
    size_t c = 0;
    while (c < g_chaps.size() && g_chaps[c].key != key) ++c;
    if (c < g_chaps.size()) chapter = cats[c];
    else if (g_chaps.size() + 2 >= size_t(games::kGame)) return;  // from there on the numbers are games
    else {
        while (std::find(cats.begin(), cats.end(), chapter) != cats.end()) chapter += " 2";  // two games with the same title for one
        int g = games::gameOf(games::g_maps, key);
        if (g < 0) {
            const std::string k = games::otherMaps(key);
            auto it = std::find(g_others.begin(), g_others.end(), k);
            if (it == g_others.end()) g_others.push_back(k), g_count.push_back({}), it = g_others.end() - 1;
            g = games::kMany + int(it - g_others.begin());
        }
        g_chaps.push_back({key, g});
    }
    put(MAPS, chapter, name, item);
    Count& n = g_count[size_t(g_chaps[c].game)];
    ++n.all, n.made += item < kKey + 0x10000;  // mapcat.h's kRow: one that isn't made yet
}
int openGame() {
    const int c = g_cat[MAPS];
    return c <= 0 ? games::kNoGame : c >= games::kGame ? c - games::kGame : size_t(c) <= g_chaps.size() ? g_chaps[size_t(c - 1)].game : games::kNoGame;
}
bool whole() { return g_cat[MAPS] >= games::kGame && chaptersOf(openGame()) > 1; }  // a game with all of its chapters
bool open(const Item& i) {
    const int c = g_cat[MAPS];
    return !c || (c < games::kGame ? i.cat == c - 1 : size_t(i.cat) < g_chaps.size() && g_chaps[size_t(i.cat)].game == c - games::kGame);
}
games::State stateOf(int i) { return games::stateOf(i, false, i < int(g_count.size()) ? g_count[size_t(i)].made : 0, i < int(g_count.size()) ? g_count[size_t(i)].all : 0); }
int nothingYet() {  // the supported game that is open and has no maps to show: its page shows
    const int i = g_search.empty() ? openGame() : games::kNoGame;
    if (i < 0 || i >= games::kMany || (!g_count.empty() && g_count[size_t(i)].all)) return games::kNoGame;
    return g_list.problem.empty() || stateOf(i).st == games::MISSING ? i : games::kNoGame;  // a maps.txt that can't be read: that is said instead
}
std::string openKey() {  // what is open, by name: the numbers change when the lists do
    const int c = g_cat[MAPS], i = openGame();
    return c <= 0 || i < 0 ? "" : c < games::kGame ? g_chaps[size_t(c - 1)].key : i < games::kMany ? std::string("@") + games::kKnown[i].key : "@" + (size_t(i - games::kMany) < g_others.size() ? g_others[size_t(i - games::kMany)] : "");
}
void openAgain(const std::string& was) {
    if (g_count.empty()) begin();
    int now_ = 0;
    if (!was.empty() && was[0] == '@') {
        const int i = games::indexOf(was.substr(1));
        const auto it = std::find(g_others.begin(), g_others.end(), was.substr(1));
        now_ = i >= 0 ? games::kGame + i : it != g_others.end() ? games::kGame + games::kMany + int(it - g_others.begin()) : 0;
    } else if (!was.empty())
        for (size_t c = 0; c < g_chaps.size(); ++c) if (g_chaps[c].key == was) now_ = int(c) + 1;
    if (g_pageCat == g_cat[MAPS]) g_pageCat = now_;  // a map's page that is open stays open
    g_cat[MAPS] = now_;
}
std::vector<SideRow> rows() {
    std::vector<SideRow> v;
    if (g_count.empty()) begin();
    const int at = openGame(), c = g_search.empty() ? g_cat[MAPS] : -1;
    auto add = [&](int code, const std::string& name, bool on) -> SideRow& { SideRow r; r.c = code, r.name = name, r.on = on; v.push_back(r); return v.back(); };
    auto chapters = [&](int game) {
        if (at != game || chaptersOf(game) < 2) return;
        for (size_t k = 0; k < g_chaps.size(); ++k) if (g_chaps[k].game == game) add(int(k) + 1, g_tabs[MAPS].cats[k], c == int(k) + 1).sub = true;
    };
    add(0, "All", !c).pin = true;
    for (int i = 0; i < games::kMany; ++i) {
        const games::State s = stateOf(i);
        SideRow& r = add(games::kGame + i, games::kKnown[i].name, c == games::kGame + i);
        r.mark = games::mark(i, s, false), r.grey = s.st == games::MISSING, r.early = games::kKnown[i].early;
        chapters(i);
    }
    for (size_t k = 0; k < g_others.size(); ++k) {
        const int i = games::kMany + int(k);
        std::string name;
        for (size_t n = 0; name.empty() && n < g_chaps.size(); ++n) if (g_chaps[n].game == i) name = g_tabs[MAPS].cats[n];
        add(games::kGame + i, name, c == games::kGame + i), chapters(i);
    }
    return v;
}
void click(int c) { g_page = -1, g_asked = false, g_cat[MAPS] = c, g_scroll = 0, g_search.clear(); }
}  // namespace side
