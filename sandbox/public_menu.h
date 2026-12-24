// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// public_menu.h: what the public build (public.h, RYKERS_PUBLIC) changes in the menu. Included by menu.h after suits.h, inside its namespace.
//
// Suits: the public build ships none (they come later as an addon of their own, addon\suitseam.h). So there the people in suits in People > Others
// only show when the file for the clothes names a suit. Asked each time the menu opens, so an addon that comes later (Insert) counts too.
// The friends' build shows them as ever.
bool g_suitsGone = false;  // the test: as if no suit were installed
bool suitsThere() {
    if (g_suitsGone || !fromOutfits<uint64_t (*)()>("RykersSuitModel")) return false;
    const auto suit = fromOutfits<const char* (*)(int, int, int*)>("RykersSuitOf");
    int s = -1;
    return !suit || suit(0, 0, &s) || suit(1, 0, &s);  // one that can't say: its suits are built in
}
bool suitsShown() { return !kPublic || suitsThere(); }
void publicSuits() {  // when the menu opens
    if (!kPublic) return;
    Tab& t = g_tabs[PEOPLE];
    if (t.items.empty() || t.checked < t.items.size()) return;  // People isn't ready yet: lists.h check() asks addSuits() then
    const bool have = std::any_of(t.items.begin(), t.items.end(), [](const Item& i) { return suitFor(i.key) >= 0; });
    if (suitsShown() == have) return;
    if (have) t.items.erase(std::remove_if(t.items.begin(), t.items.end(), [](const Item& i) { return suitFor(i.key) >= 0; }), t.items.end());
    else addSuits();
    t.checked = t.items.size();
    logf("menu: " RYKERS_A_SUIT "s %s", have ? "hidden: none installed" : "shown");
}
