// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The Favorites tab: what was clicked with the right mouse button in a tab with pictures. Included by menu.h, inside its namespace.
//
// Its items are copies out of the other tabs, with the tab they came from as their group, so No Spoilers and what the game doesn't have count here too.
// The file is only written over once it was read: one that can't be opened just now, or that another game changed meanwhile, is read again before a click changes it, and
// lines this version doesn't know (a later version's) stay in it as they are.
// Kept in Rykers\favorites.txt: a tab's number and a key, no names; for a prop of a mounted game its name in that game behind them (hl2props.h).
std::vector<std::pair<int, uint64_t>> g_favorites;
std::unordered_map<uint64_t, std::string> g_favoriteLooks;  // key -> "<game>:<name>"
int tabOf(const Item& i) { return i.from >= 0 ? i.from : g_tab == FAVORITES ? i.cat : g_tab; }  // where this one belongs
bool favorite(int tab, uint64_t key) { return std::find(g_favorites.begin(), g_favorites.end(), std::make_pair(tab, key)) != g_favorites.end(); }
std::vector<std::string> g_favoritesElse;  // lines that say nothing to this version
uint64_t g_favoritesAt = 0;                // the file as it was last read or written; 0: there was none. 1: it is there and couldn't be opened
uint64_t favoritesStamp() {
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExW((modsDir() + L"Rykers\\favorites.txt").c_str(), GetFileExInfoStandard, &a) ? ((uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ uint64_t(a.nFileSizeLow) << 40) | 2 : 0;
}
void readFavorites() {
    const uint64_t stamp = favoritesStamp();
    FILE* const f = file(L"Rykers\\favorites.txt", L"rb");
    g_favoritesAt = f ? stamp : stamp ? 1 : 0;
    if (!f && stamp) return logf("favorites: the file can't be opened just now: it stays as it is");
    g_favorites.clear();
    g_favoritesElse.clear();
    if (f) {
        char b[1000];
        while (fgets(b, sizeof b, f)) {
            char* at = nullptr;
            const long tab = strtol(b, &at, 10);
            const uint64_t key = at && *at == '|' ? strtoull(at + 1, nullptr, 16) : 0;
            if (key && tab >= 0 && tab <= PILLS && favorite(int(tab), key)) continue;
            const char* const more = strchr(at + 1, '|');
            std::string game, name;
            const std::string look = more ? hl2core::trimmed(more + 1) : "";
            const bool looks = tab == PROPS && hl2core::splitLook(look, &game, &name) && hl2::keyOf(look) == key;
            if (tab < 0 || tab > PILLS || !key || g_favorites.size() >= 500 || (more && !looks)) {
                if (const std::string l = hl2core::trimmed(b); !l.empty() && g_favoritesElse.size() < 2000) g_favoritesElse.push_back(l);
                continue;
            }
            g_favorites.push_back({int(tab), key});
            if (tab == PROPS && looks) g_favoriteLooks[key] = look;
        }
        fclose(f);
    }
}
void showFavorites() {  // whenever the tab is turned to or one is added: the other tabs may have changed
    Tab& t = g_tabs[FAVORITES];
    t.items.clear();
    t.cats.assign(kTabNames, kTabNames + PILLS + 1);
    for (const auto& u : g_favorites) {
        if (const auto look = g_favoriteLooks.find(u.second); look != g_favoriteLooks.end()) {
            if (const Item* const i = hl2::find(look->second)) t.items.push_back(*i), t.items.back().cat = PROPS;
            continue;
        }
        for (const Item& i : g_tabs[u.first].items)
            if (i.key == u.second && i.ok) {
                t.items.push_back(i);
                t.items.back().cat = u.first;
                break;
            }
    }
    showRecent(&t);
    t.checked = t.items.size();
}
void favor(const Item& i) {
    const std::pair<int, uint64_t> u{tabOf(i), i.key};
    if (const uint64_t now = favoritesStamp(); now && now != g_favoritesAt) readFavorites();
    if (g_favoritesAt == 1) return notify("Your favorites can't be read just now, so nothing is changed. Try again in a moment");
    const auto it = std::find(g_favorites.begin(), g_favorites.end(), u);
    const std::string name = i.name;  // i may be one of those that go now
    if (it == g_favorites.end() && g_favorites.size() >= 500) return notify("That's as many favorites as there can be");
    const bool in = it == g_favorites.end();
    if (in && !i.look.empty()) g_favoriteLooks[i.key] = i.look;
    if (in) g_favorites.push_back(u);
    else g_favorites.erase(it);
    std::string all;
    for (const auto& k : g_favorites) {
        char b[40];
        snprintf(b, sizeof b, "%d|%016llX", k.first, static_cast<unsigned long long>(k.second));
        const auto look = g_favoriteLooks.find(k.second);  // a mounted game's prop: its name too
        all += b + (look != g_favoriteLooks.end() ? "|" + look->second : std::string()) + "\n";
    }
    for (const std::string& l : g_favoritesElse) all += l + "\n";
    if (keepText(L"Rykers\\favorites.txt", all)) g_favoritesAt = favoritesStamp();
    showFavorites();
    notify((name + (in ? " is a favorite now" : " is no favorite any more")).c_str());
}
bool favorClick(float x, float y) {  // the right mouse button
    if ((g_tab > PILLS && g_tab != FAVORITES && g_tab != ADDONS) || (hl2::on() && hl2::g_at.empty() && g_search.empty())) return false;  // (the list of games)
    const std::vector<const Item*> v = shown();
    const Grid g = grid();
    for (int i = 0; i < g.cols * g.rows; ++i) {
        const size_t k = size_t(g_scroll * g.cols + i);
        if (k < v.size() && tileBox(g, i).has(x, y)) return favor(Item(*v[k])), true;
    }
    return false;
}
