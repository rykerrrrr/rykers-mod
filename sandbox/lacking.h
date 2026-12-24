// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A tab with nothing in it says why, and what to do about it. Included by menu.h, inside its namespace, after panel.h.
//
// The lists come from three files of Kerosene and one of ours (lists.h). After an update of the runner or half an install one can be gone, and the tab was just empty.
// g_listed: how many each tab got from its file, before the game was asked which of them it has.
std::string emptyWhy() {
    const auto none = [](int tab) { return !g_listed[tab]; };
    if (!g_search.empty()) return looksElsewhere() && g_search.size() > 1 ? "The other tabs don't have it either. Try a shorter word." : "";
    if ((g_tab == PROPS || g_tab == ITEMS) && none(PROPS)) return "The list of props is missing (Rykers\\props.txt in your mods folder). Close the game, open the Rykers Mod app and press Fix.";
    const char* const file = g_tab == VEHICLES ? "vehicles.txt" : g_tab == WEAPONS ? "weapons.txt" : "peds.txt";
    const int of = g_tab == PILLS ? ANIMALS : g_tab;
    if ((of == VEHICLES || of == WEAPONS || of == PEOPLE || of == ANIMALS) && none(of))
        return std::string("Kerosene's list is missing (Kerosene\\") + file + " in your mods folder). Close the game and put Kerosene in again.";
    if (g_tab > PILLS) return "";
    for (const Item& i : g_tabs[g_tab].items)
        if (i.ok && hidden(i)) return "What is here stays hidden until you've met it in your story. That is No Spoilers, in the tab Options.";
    return "The game is still being asked what it has. Give it a moment.";
}
void drawEmpty() {
    const float x = X0 + kSide + .02f;
    text("Nothing found", x, kTop + .02f, .022f, kDim, 0, .5f);
    float y = kTop + .056f;
    for (const std::string& l : wrapped(emptyWhy(), .019f, X1 - x - .03f)) text(l, x, y, .019f, kDim, 0, 1.f), y += .025f;
}
