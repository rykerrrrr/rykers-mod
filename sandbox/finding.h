// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Searching looks in every tab. Included by menu.h, inside its namespace, before shown().
//
// What has the word in its name in the tab you're on comes first, as ever; then what the other tabs with things in them have. Those are copies with the tab
// they are out of (Item::from), so a click, a right click, the picture and the line at the bottom are that tab's own (tabOf). From two letters on.
constexpr size_t kMostElsewhere = 240;  // a word that is in everything needs a longer word, not a longer list
bool looksElsewhere() { return g_tab <= PILLS && !g_choosing; }  // not while a weapon is picked for the tool: only that tab's will do
void findElsewhere(const std::string& s, std::vector<const Item*>* v) {
    static std::vector<Item> found;  // room for all at once: what an earlier list of this frame points at stays where it is
    if (!looksElsewhere() || s.size() < 2) return;
    found.reserve(kMostElsewhere);
    found.clear();
    for (int tab : {PROPS, VEHICLES, WEAPONS, ITEMS, PEOPLE, ANIMALS}) {
        if (tab == g_tab || (g_tab == PILLS && tab == ANIMALS)) continue;  // the pills are the animals
        for (const Item& i : g_tabs[tab].items) {
            if (!i.ok || hidden(i) || !finds(i.low, s)) continue;
            if (found.size() >= kMostElsewhere) break;
            found.push_back(i);
            found.back().from = tab;
        }
    }
    for (const Item& i : found) v->push_back(&i);
}
