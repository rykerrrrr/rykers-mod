// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The first steps: the first time the sandbox is on, one line near the top of the screen, under the menu while that is open, says what to try, five things in all. Included by menu.h after maps.h.
//
// It only watches: a step is done when the player did it, in any order, also without looking at the line. It takes no key from the game and holds nothing up.
// F1, or a click on Skip while the menu is open, ends it. What is done is kept in Rykers\firststeps.txt, so it comes once; Options, Help has it again.
// Whoever leaves it alone for ten minutes sees no more of it until the next start.
//
// The words for a controller say what is so: the menu, the guns and undo have no buttons on a controller. Once they do, only kSay changes.
namespace firststeps {
enum Step { OPEN, SPAWN, PICK_UP, UNDO_IT, MAPS_TAB, kSteps };
constexpr int kAll = (1 << kSteps) - 1;
struct Say { const char *keys, *pad; };
const Say kSay[kSteps] = {{"Press Q to open the menu", "Press Q on the keyboard: the menu needs keyboard and mouse"},
                          {"Click a prop or a car: it lands where you look", "With the mouse, click a prop or a car: it lands where you look"},
                          {"Hold the left mouse button on it to pick it up", "Hold the left mouse button on it to pick it up. The controller can't yet"},
                          {"Press Z to take back the last thing you made", "Press Z on the keyboard to take back the last thing you made"},
                          {"Open the tab Maps in the menu", "Open the tab Maps in the menu, with the mouse"}};
int g_done = -1;  // a bit for each step; -1: not read yet
bool g_pad = false;
unsigned g_undoneAt = 0;
size_t g_madeAt = 0;
ULONGLONG g_shown = 0, g_last = 0, g_mapsFrom = 0, g_byeUntil = 0;
void keep() {
    if (FILE* f = file(L"Rykers\\firststeps.txt", L"wb")) {
        fprintf(f, "done=%d\n", g_done);
        fclose(f);
    }
}
void read() {
    g_done = 0;
    if (FILE* f = file(L"Rykers\\firststeps.txt", L"rb")) {
        int n = 0;
        if (fscanf_s(f, "done=%d", &n) == 1) g_done = n & kAll;
        fclose(f);
    }
}
void again() { g_done = 0, g_shown = g_mapsFrom = g_byeUntil = 0, keep(); }
void skip() {
    if (g_done < 0 || g_done == kAll) return;
    g_done = kAll, g_byeUntil = 0;
    keep();
    logf("first steps: skipped");
}
int step() {
    for (int i = 0; i < kSteps; ++i) if (!(g_done & 1 << i)) return i;
    return kSteps;
}
void did(int i, ULONGLONG t) {
    if (g_done & 1 << i) return;
    g_done |= 1 << i;
    if (g_done == kAll) g_byeUntil = t + 6000;
    keep();
    logf("first steps: step %d done", i + 1);
}
void watchPad() {  // which was used last
    for (const int vk : {int('W'), int('A'), int('S'), int('D'), int('Q'), int('X'), int('Z'), VK_LBUTTON, VK_RBUTTON}) if (GetAsyncKeyState(vk) < 0) { g_pad = false; return; }
    static const auto state = reinterpret_cast<BOOL (*)(VhPad*)>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
    VhPad p{};
    if (state && state(&p) && (p.buttons || p.leftTrigger > 40 || p.rightTrigger > 40 || std::abs(int(p.thumbLX)) > 12000 || std::abs(int(p.thumbLY)) > 12000)) g_pad = true;
}
std::string words(int i) {
    const char* const s = g_pad ? kSay[i].pad : kSay[i].keys;
    if (i == SPAWN && !g_open) return "Press Q again, and click a prop or a car: it lands where you look";
    if (i == PICK_UP) {
        if (g_open) return "Close the menu with Q, then pick up what you made";
        if (g_gun == NO_GUN) return "Press X to take out the Physics Weapon";
        if (g_gun == TOOL_GUN) return "Press R to change to the Physics Weapon";
        if (g_gun == GRAVITY_GUN) return "Click it with the right mouse button to pull it to you";
    }
    if (i == UNDO_IT && !count(PROP) && !count(CAR) && !count(PERSON) && !count(LINK)) return "Make something, then press Z to take it back";
    if (i == MAPS_TAB && !mapsTab()) return "Maps from games you own get a tab of their own here once they are added";
    return s;
}
Box stripBox(const std::string& s) {
    const float w = textWide(s, kText1) + .052f / g_wide * 1.78f + textWide("F1: skip", kText2) + .03f;
    // The runner's own warnings ("System memory is low") stand at the top, down to a tenth of the screen, and are drawn over ours
    return {.5f - w / 2, g_open ? Y1 + .007f : .112f, w, .028f};
}
Box skipBox(const Box& b) { const float w = textWide("F1: skip", kText2) + .012f; return {b.x + b.w - w, b.y, w, b.h}; }
bool up() { return g_done >= 0 && g_done != kAll && g_shown < 600000; }
bool click(float x, float y) {  // menu.h, before everything else
    if (!up() || mapsLoading() || !skipBox(stripBox(words(step()))).has(x, y)) return false;
    skip();
    return true;
}
void tick(bool may, ULONGLONG t) {  // each frame while the sandbox is on. may: plain play or the menu, so nothing else is on the screen
    if (g_done < 0) read(), g_undoneAt = g_undone, g_madeAt = g_made.size();
    static Watch f1;
    const bool f1Hit = f1.pressed(VK_F1) && gameInFront();
    const ULONGLONG gone = g_last && t - g_last < 1000 ? t - g_last : 0;
    g_last = t;
    if (g_done == kAll && t >= g_byeUntil) return;
    if (g_done != kAll) {
        watchPad();
        if (g_open) did(OPEN, t);
        if (g_made.size() > g_madeAt) did(SPAWN, t);
        g_madeAt = std::min(g_madeAt, g_made.size());
        if (holding()) did(PICK_UP, t);
        if (g_undone != g_undoneAt) g_undoneAt = g_undone, did(UNDO_IT, t);
        if (g_open && g_tab == MAPS) did(MAPS_TAB, t);
        if (step() == MAPS_TAB && !mapsTab()) {  // nothing to do yet: long enough to read it
            if (!g_mapsFrom) g_mapsFrom = t;
            if (t - g_mapsFrom > 10000) did(MAPS_TAB, t);
        }
        if (up() && f1Hit && may && !g_typing) return skip();
    }
    if (!may || g_keysShown || (g_open && mapsLoading()) || (g_done != kAll && !up())) return;
    const bool bye = g_done == kAll;
    if (!bye) g_shown += gone;
    const std::string s = bye ? "That's all of it. Options, Help has every key" : words(step());
    const Box b = stripBox(s);
    rect(b, kBack);
    for (int i = 0; i < kSteps; ++i) drawRect(b.x + .008f + i * .0125f / g_wide, b.y + b.h / 2 - .004f, .008f / g_wide, .008f, g_done & 1 << i ? kSand : kIdle);
    textMid(s, b.x + .008f + .0625f / g_wide + .006f, b, kText1, kText, 0, 1.f);
    if (!bye) textMid(g_open ? "Skip" : "F1: skip", b.x + b.w - .006f, b, kText2, kDim, 2, 1.f);
}
}  // namespace firststeps
