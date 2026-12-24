// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// "Recent" in the tab Favorites: what was made, taken or used last, newest first. Included by menu.h, inside its namespace, before cats().
//
// Kept until the game closes, in no file. Copies out of the other tabs with the tab they came from (Item::from), like what a search finds (finding.h).
constexpr int kRecentCat = PILLS + 1;  // the groups of Favorites are the tabs up to PILLS; this one comes after them
constexpr size_t kMostRecent = 25;
std::vector<std::pair<int, uint64_t>> g_recent;
std::unordered_map<uint64_t, std::string> g_recentLooks;  // a prop of a mounted game isn't in the tab Props: "<game>:<name>"
void recentAdd(int tab, const Item& i) {
    if (tab > PILLS || i.key < 0x100) return;  // Back To Yourself and the ball are always at hand
    const std::pair<int, uint64_t> u{tab, i.key};
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), u), g_recent.end());
    g_recent.insert(g_recent.begin(), u);
    if (g_recent.size() > kMostRecent) g_recent.pop_back();
    if (!i.look.empty()) g_recentLooks[i.key] = i.look;
}
void showRecent(Tab* t) {  // favorites.h, whenever that tab is made: so the buttons don't change places under the mouse
    t->cats.push_back("Recent");
    for (const auto& u : g_recent) {
        if (const auto look = g_recentLooks.find(u.second); u.first == PROPS && look != g_recentLooks.end()) {
            if (const Item* const i = hl2::find(look->second)) t->items.push_back(*i), t->items.back().cat = kRecentCat, t->items.back().from = PROPS;
            continue;
        }
        for (const Item& i : g_tabs[u.first].items)
            if (i.key == u.second && i.ok) {
                t->items.push_back(i);
                t->items.back().cat = kRecentCat;
                t->items.back().from = u.first;
                break;
            }
    }
}
bool lately(const Item& i) { return g_tab == FAVORITES && i.cat == kRecentCat; }  // only in its own group: "All" is your favorites
