// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The list of games in the Friends tab: who hosts, how many play, the ping, a lock. Included by menu.h after its boxes; net's games.h asks for it.
#include "coopguide.h"
constexpr float kLineH = .034f;
float listTop() { return partTop() + kStrip + .002f; }
int lines() { return std::max(1, int((kBottom - .026f - listTop() - .032f) / kLineH) - 1); }  // fewer while something went wrong and is said above it
Box lineBox(int i) { return {X0 + kSide + .006f, listTop() + .032f + (i + 1) * kLineH, X1 - X0 - kSide - .024f, kLineH - .002f}; }
bool listShows() { return g_tab == FRIENDS && choosing() && !g_guide; }
bool fits(const net::Game& g) { return g.version == net::kVersion && g.build == gameVersion(); }
bool listClick(float x, float y) {
    if (guideClick(x, y)) return true;
    if (!listShows()) return false;
    for (int i = 0; i < lines() && i < int(g_games.list.size()); ++i)
        if (lineBox(i).has(x, y)) return joinListed(size_t(i)), true;
    return false;
}
// Yours stands above the others, number under number: green is the same as yours, yellow another one, red one that can't join
uint32_t numberColor(const std::string& theirs, const std::string& own, bool must) { return theirs.empty() || own.empty() ? kDim : theirs == own ? kYes : must ? kNo : kCare; }
void drawList(float mx, float my, ULONGLONG t) {
    if (t >= g_listAgain) refreshGames(false);  // by itself while you look at it
    const float kListTop = listTop();
    const int kLines = lines();
    const Box all = lineBox(0);
    const float name = all.x + .022f, mod = all.x + all.w * .47f, vodka = all.x + all.w * .58f, players = all.x + all.w * .69f, ping = all.x + all.w * .8f, bars = all.x + all.w * .885f;
    rule(all.x, kListTop + .029f, all.w);
    text("Server", name, kListTop + .005f, .018f, kText, 0, .3f);
    text("Mod", mod, kListTop + .005f, .018f, kText, 0, .05f);
    text("Vodka", vodka, kListTop + .005f, .018f, kText, 0, .05f);
    text("Players", players, kListTop + .005f, .018f, kText, 0, .1f);
    text("Ping", ping, kListTop + .005f, .018f, kText, 0, .1f);
    const Box own = lineBox(-1);
    rect(own, kBack);
    const std::string& myVodka = vodkaVersion();
    text("You have", name, own.y + .007f, .019f, kDim, 0, .2f);
    text(kModVersion, mod, own.y + .007f, .019f, kText, 0, .055f);
    text(myVodka.empty() ? "?" : myVodka, vodka, own.y + .007f, .019f, kText, 0, .055f);
    const std::vector<net::Game>& l = g_games.list;
    bool others = false;
    for (int i = 0; i < kLines && i < int(l.size()); ++i) {
        const net::Game& g = l[size_t(i)];
        const Box b = lineBox(i);
        const bool good = fits(g), full = g.players >= g.most;
        const bool hot = b.has(mx, my);
        const uint32_t c = good && !full ? kText : onHot(kDim, hot);
        rect(b, hot ? kHot : kTile);
        if (g.locked) {  // a padlock
            const float w = .011f / g_wide * 1.2f, x = b.x + .007f, y = b.y + .014f;
            drawRect(x, y, w, .011f, onHot(kPink, hot));
            drawRect(x + w * .15f, y - .007f, w * .18f, .008f, onHot(kPink, hot));
            drawRect(x + w * .67f, y - .007f, w * .18f, .008f, onHot(kPink, hot));
            drawRect(x + w * .15f, y - .0085f, w * .7f, .0025f, onHot(kPink, hot));
        }
        text(g.name.empty() ? "A friend's game" : g.name + "'s game", name, b.y + .007f, .019f, c, 0, mod - name - .01f);
        text(g.mod.empty() ? "?" : g.mod, mod, b.y + .007f, .019f, onHot(numberColor(g.mod, kModVersion, g.version != net::kVersion), hot), 0, .055f);
        text(g.vodka.empty() ? "?" : g.vodka, vodka, b.y + .007f, .019f, onHot(numberColor(g.vodka, myVodka, false), hot), 0, .055f);
        others |= good && !myVodka.empty() && !g.vodka.empty() && g.vodka != myVodka;
        text(std::to_string(g.players) + " / " + std::to_string(g.most), players, b.y + .007f, .019f, c, 0, .1f);
        if (!good) {
            text(g.version < net::kVersion ? "older mod" : g.version > net::kVersion ? "newer mod" : "other game", ping, b.y + .007f, .018f, onHot(kDim, hot), 0, .12f);
            continue;
        }
        text(std::to_string(g.ping), ping, b.y + .007f, .019f, c, 0, .06f);
        const int n = g.ping < 90 ? 4 : g.ping < 170 ? 3 : g.ping < 280 ? 2 : 1;
        for (int k = 0; k < 4; ++k) drawRect(bars + k * .0085f, b.y + .009f, .007f, .014f, k < n ? (n > 2 ? kYes : n == 2 ? kCare : kNo) : kBack);
    }
    const float y = lineBox(0).y + .008f;
    const char* const what = !listPlace(nullptr, nullptr, nullptr) ? RYKERS_NO_SERVER
                           : !l.empty() ? nullptr
                           : g_games.is() == net::Games::SILENT ? "The server doesn't answer just now. Click Refresh The List, or join with an invite."
                           : g_games.is() == net::Games::HERE ? "Nobody is hosting right now. Click Host A Game, and your friends see yours here." : "Looking for games...";
    if (what) text(what, name, y, .019f, kDim, 0, .5f);
    if (int(l.size()) > kLines) text("and " + std::to_string(l.size() - kLines) + " more", name, lineBox(kLines).y + .004f, .018f, kDim, 0, .3f);
    else if (others) text("Yellow: not the Vodka you have. Joining can work, but the same one is safest", name, lineBox(int(l.size())).y + .004f, .018f, kDim, 0, .48f);
    if (g_ask == ASK_THEIRS) {  // over it all: the password of the game that was clicked
        const Box p{all.x + all.w * .16f, kListTop + .09f, all.w * .68f, .105f};
        drawRect(p.x - .001f, p.y - .0018f, p.w + .002f, p.h + .0036f, kFrame);
        drawRect(p.x, p.y, p.w, p.h, kBack);
        text("Password for " + (g_wanted.name.empty() ? "this game" : g_wanted.name + "'s game") + ":", p.x + .01f, p.y + .012f, .02f, kText, 0, p.w - .02f);
        drawRect(p.x + .01f, p.y + .04f, p.w - .02f, .03f, kPanel);
        text(g_try + (t / 500 % 2 ? "|" : ""), p.x + .015f, p.y + .046f, .02f, kText, 0, p.w - .03f);
        text("Enter: join    Esc: cancel", p.x + .01f, p.y + .079f, .017f, kDim, 0, p.w - .02f);
    }
}
