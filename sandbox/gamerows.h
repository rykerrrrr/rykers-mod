// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The games down the side of Maps and of Props > Mounted Games, and the page of a game that has nothing to show yet. Included by menu.h, inside its
// namespace, after panel.h. What stands in the rows: maps.h mapsRows(), hl2props.h hl2::rows(); the words: gamelist.h.
//
// Every supported game has its row, there or not. The one that is open has its chapters under it. When all of it doesn't fit, the wheel over the rows
// scrolls them. A click on the button opens a page of the Steam shop, by a number out of our own table: nothing is bought, installed or started by it.
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
const uint32_t& kGrey = kQuiet;  // a game that isn't here: its name
constexpr float kRowOne = .031f, kRowTwo = .042f, kRowSub = .027f;  // a row with only a name, with small words under it, a chapter
namespace mounter { std::wstring regText(HKEY root, const wchar_t* key, const wchar_t* name); }  // mounter.h
std::vector<SideRow> mapsRows();  // maps.h
void mapsRowClick(int c);
bool listsGames() { return g_tab == MAPS || hl2::on(); }
std::vector<SideRow> gameRows() { return g_tab == MAPS ? mapsRows() : hl2::rows(); }
int g_sideTop[2] = {};  // the first row in view under the ones that stay on top: of Maps, of Props
int& sideTop() { return g_sideTop[g_tab == MAPS ? 0 : 1]; }
bool twoLines(const SideRow& r) { return !r.mark.empty() || r.early; }
float rowHigh(const SideRow& r) { return r.sub ? kRowSub : twoLines(r) ? kRowTwo : kRowOne; }
size_t onTop(const std::vector<SideRow>& v) { size_t n = 0; while (n < v.size() && v[n].pin) ++n; return n; }
float pinned(const std::vector<SideRow>& v) { float h = 0; for (size_t i = onTop(v); i-- > 0;) h += rowHigh(v[i]); return h; }
int lastTop(const std::vector<SideRow>& v) {  // the furthest it scrolls: the last row at the bottom
    float left = kBottom - kTop - pinned(v);
    const int first = int(onTop(v));
    int n = int(v.size());
    while (n > first && (left -= rowHigh(v[size_t(n - 1)])) >= -.0005f) --n;
    return n - first;
}
std::vector<Box> rowBoxes(const std::vector<SideRow>& v) {  // h 0: out of view. A little higher when there is room
    float all = 0;
    for (const SideRow& r : v) all += rowHigh(r);
    const int last = lastTop(v);
    int& top = sideTop();
    top = std::max(0, std::min(top, last));
    const float f = last ? 1.f : std::min(1.2f, (kBottom - kTop) / std::max(.01f, all)), wide = kSide - (last ? .0125f : .008f);
    std::vector<Box> b(v.size());
    float y = kTop;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i == onTop(v)) i += size_t(top);
        const float h = rowHigh(v[i]) * f, in = v[i].sub ? .005f : 0;
        if (y + h > kBottom + .001f) break;
        b[i] = {X0 + .006f + in, y, wide - in, h - kGap * (v[i].sub ? .6f : 1)};
        y += h;
    }
    return b;
}
void drawGameRows(float mx, float my) {
    const std::vector<SideRow> v = gameRows();
    const std::vector<Box> at = rowBoxes(v);
    for (size_t i = 0; i < v.size(); ++i) {
        const SideRow& r = v[i];
        const Box& b = at[i];
        if (b.h <= 0) continue;
        const bool hot = b.has(mx, my), two = twoLines(r);
        if (r.on || hot) rect(b, r.on ? kOn : kHot);  // as style.h's sideRow
        if (r.on || r.away) drawRect(b.x, b.y, .0016f, b.h, kSand);  // to another list, not a part of this one
        const float size = r.sub ? .0158f : .018f, left = r.sub ? .004f : .006f, y = b.y + (two ? b.h * .12f : b.h / 2 - size * .583f);
        const uint32_t c = r.on || hot ? kText : r.grey ? kGrey : kDim;
        text(r.name, b.x + left, y, size, c, 0, b.w - left - .001f);
        const bool both = r.early && !r.mark.empty();
        if (two) text(r.mark.empty() ? "Early" : r.mark, b.x + .006f, b.y + b.h * .56f, .0135f, c, 0, b.w - (both ? .032f : .008f));
        if (both) text("Early", b.x + b.w - .004f, b.y + b.h * .56f, .0135f, c, 2, .03f);
    }
    if (const int last = lastTop(v)) {
        const float all = kBottom - kTop - kGap, h = all * float(v.size() - onTop(v) - size_t(last)) / float(v.size() - onTop(v)), x = X0 + kSide - .0045f;
        drawRect(x, kTop, .003f, all, kPanel);
        drawRect(x, kTop + (all - h) * float(sideTop()) / float(last), .003f, h, kFrame);
    }
}
std::string cutRow(float mx, float my) {  // the whole name of the row you point at, when it was cut off (text(), panel.h); it stands under the list then
    if (!listsGames()) return "";
    const std::vector<SideRow> v = gameRows();
    const std::vector<Box> at = rowBoxes(v);
    for (size_t i = 0; i < v.size(); ++i)
        if (at[i].h > 0 && at[i].has(mx, my)) return textWide(v[i].name, v[i].sub ? .0158f : .018f) > (at[i].w - (v[i].sub ? .005f : .007f)) * 1.01f ? v[i].name : "";
    return "";
}
void showRow(int c, float y) {  // after a click: the row stays under the mouse, and what opened under it comes in view
    const std::vector<SideRow> v = gameRows();
    size_t i = 0;
    while (i < v.size() && v[i].c != c) ++i;
    const size_t first = onTop(v);
    if (i == v.size() || v[i].sub || i < first) return;
    const float from = kTop + pinned(v);
    size_t end = i + 1;
    while (end < v.size() && v[end].sub) ++end;
    const auto high = [&](size_t a, size_t b) { float h = 0; for (; a < b; ++a) h += rowHigh(v[a]); return h; };
    size_t top = i;
    while (top > first && from + high(top - 1, i) <= y + .002f) --top;
    while (top < i && high(top, end) > kBottom - from) ++top;
    sideTop() = int(top - first);
}
void bringRow(int c) {  // opened by its tile: its row and what is under it come in view
    const std::vector<SideRow> v = gameRows();
    const std::vector<Box> at = rowBoxes(v);
    for (size_t i = 0; i < v.size(); ++i) if (v[i].c == c) return showRow(c, at[i].h > 0 ? at[i].y : kTop + (kBottom - kTop) / 2);
}
bool gameRowClick(float x, float y) {
    const std::vector<SideRow> v = gameRows();
    const std::vector<Box> at = rowBoxes(v);
    for (size_t i = 0; i < v.size(); ++i) {
        if (at[i].h <= 0 || !at[i].has(x, y)) continue;
        const int c = v[i].c;
        g_tab == MAPS ? mapsRowClick(c) : hl2::rowClick(c);
        if (listsGames()) showRow(c, at[i].y);
        return true;
    }
    return false;
}
bool gameRowWheel(float x, float y, int v) {  // over the rows: them, not the tiles
    if (!listsGames() || x < X0 || x >= X0 + kSide || y < kTop || y >= kBottom) return false;
    sideTop() = std::max(0, std::min(lastTop(gameRows()), sideTop() + (v > 0 ? -2 : 2)));
    return true;
}

// ---- The page of a game with nothing to show ----
struct GamePage { std::vector<std::pair<std::string, float>> lines; float head = 0; Box shop{}; unsigned app = 0; };
constexpr float kGameX = X0 + kSide + .012f, kGameW = .15f, kGameText = kGameX + kGameW + .014f, kGameRoom = X1 - .02f - kGameText;
GamePage gamePage(int i, const games::State& s, bool props) {
    GamePage p;
    float y = kTop + .044f;
    if (gamelist::kKnown[i].early) p.head = y, y += .028f;
    for (const std::string& l : gamelist::page(i, s, props, mounter::cant())) {
        for (const std::string& w : wrapped(l, .0185f, kGameRoom)) p.lines.push_back({w, y}), y += .024f;
        y += .008f;
    }
    if ((p.app = gamelist::storeOf(i, s)) != 0) p.shop = {kGameText, y + .006f, .16f, .04f};
    return p;
}
std::atomic<bool> g_shopBad{false};  // neither Steam nor a browser came
void drawGamePage(int i, const games::State& s, bool props, float mx, float my) {
    const GamePage p = gamePage(i, s, props);
    const bool grey = s.st == games::MISSING;
    // Our own picture, the same for every game: a folded map with a way on it
    const Box b{kGameX, kTop + .004f, kGameW, kGameW * g_wide * .75f};
    rect(b, kTile);
    const float w = b.w * .22f, h = b.h * .56f, x = b.x + b.w * .17f, y = b.y + b.h * .24f;
    for (int k = 0; k < 3; ++k) drawRect(x + w * k, y - (k == 1 ? b.h * .05f : 0), w - .001f, h, k == 1 ? kIdle : kOn);
    for (int k = 0; k < 7; ++k) drawRect(x + w * (.25f + k * .36f), y + h * (.8f - k * .1f), k < 6 ? .006f : .008f, k < 6 ? .004f : .014f, grey ? kGrey : kSand);
    text(gamelist::kKnown[i].name, kGameText, kTop + .004f, .026f, kText, 0, kGameRoom);
    if (p.head > 0) text(gamelist::kEarly, kGameText, p.head, .0165f, kCare, 0, kGameRoom);
    for (size_t k = 0; k < p.lines.size(); ++k) text(p.lines[k].first, kGameText, p.lines[k].second, .0185f, k ? kText : kDim, 0, kGameRoom * 1.07f);
    if (g_shopBad.exchange(false)) notify("Nothing could be opened. Look for it in Steam by its name");
    if (p.app) button(p.shop, gamelist::storeLabel(i), mx, my, MAIN);
}
std::string g_shopLink;  // the last one that was opened (the test reads it)
bool openLink(const std::string& link) {
    const std::wstring w(link.begin(), link.end());
    SHELLEXECUTEINFOW e = {sizeof e};
    e.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC, e.lpVerb = L"open", e.lpFile = w.c_str(), e.nShow = SW_SHOWNORMAL;  // no box of Windows over the game when it can't
    return ShellExecuteExW(&e) != FALSE;
}
void shopAside(void* p) {  // beside the game: Windows may take a moment
    const std::unique_ptr<std::pair<std::string, std::string>> link(static_cast<std::pair<std::string, std::string>*>(p));
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    AllowSetForegroundWindow(ASFW_ANY);  // Steam runs already, behind the game: without this Windows only lets it blink in the task bar
    if (!openLink(link->first) && (link->second.empty() || !openLink(link->second))) g_shopBad = true;
    if (com) CoUninitialize();
}
bool steamThere() {  // Windows knows what steam:// is, and the program is still there (a Steam that was thrown away leaves its word behind)
    const std::wstring p = gamelist::programOf(mounter::regText(HKEY_CLASSES_ROOT, L"steam\\Shell\\Open\\Command", nullptr));
    return !p.empty() && hl2core::isFile(p);
}
void openShop(unsigned app) {
    static ULONGLONG last = 0;
    const ULONGLONG t = GetTickCount64();
    if (last && t - last < 1500) return;  // a double click: once
    last = t;
    const bool steam = steamThere();
    const std::string link = gamelist::link(app, steam);
    if (link.empty()) return;
    g_shopLink = link;
    logf("games: opening %s", link.c_str());
    auto* const both = new std::pair<std::string, std::string>(link, steam ? gamelist::link(app, false) : "");
    if (const HANDLE h = games::aside(shopAside, both)) CloseHandle(h);
    else return delete both, void();
    notify(steam ? "Its page opens in Steam, outside the game. Not in front? Press Alt+Tab" : "Its page opens in your browser, outside the game. Not in front? Press Alt+Tab");
}
bool gamePageClick(int i, const games::State& s, bool props, float x, float y) {
    const GamePage p = gamePage(i, s, props);
    return p.app && p.shop.has(x, y) && (openShop(p.app), true);
}
