// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Any key for what you built, not only the number pad's: the cell "Other" after 0 to 9 in a tool's settings. Included by menu.h after panel.h, inside its namespace.
//
// A key is one number everywhere (a setting 'k', a Device's or a Link's plus and minus): -1 none, 0 to 9 the number pad, kAnyKey + Windows' code of any other key.
// Such a key isn't kept from the game: W still walks, and works a thruster too. A dupe keeps 0 to 9 where they always stood and the others on lines of
// their own (K for a thing, J for a tie), which older versions leave out: there the thing comes without that key. Friends: nothing new goes over the line.
// A friend on your seat sends W, S, A and D (things.h, tellDrive), so those work for them as 8 and 5 always did; a button presses any key on its owner's game.
constexpr int kAnyKey = 100;
struct Refused { int vk; const char* why; };
const Refused kRefused[] = {
    {VK_MULTIPLY, "* is the sandbox key"}, {'Q', "Q opens the spawn menu"}, {'E', "E sits down and presses buttons"}, {'R', "R is the weapons' key"},
    {'X', "X takes a weapon out"}, {'Z', "Z undoes"}, {'V', "V is noclip"}, {'N', "N is for emotes"}, {'O', "O is Photo Mode"}, {VK_OEM_PERIOD, ". is the car radio"},
    {VK_F4, "F4 is the Kerosene menu"}, {VK_NUMLOCK, "Num Lock has to stay on"}, {VK_LWIN, "That key is Windows'"}, {VK_RWIN, "That key is Windows'"},
    {VK_APPS, "That key is Windows'"},
};
int g_ragdollKey = VK_OEM_6;  // ragdollkey.h. 0: none
bool g_ragdollWaits = false;
const char* addonsKey(int vk) {  // looked up once a second at most: a dupe asks for thousands
    static ULONGLONG at = 0;
    static std::string why[256];
    const ULONGLONG t = GetTickCount64();
    if (!at || t - at > 1000) {
        at = t;
        const auto used = fromOutfits<const char* (*)(int)>("RykersKeyUsed");
        const bool older = !used && fromOutfits<int (*)()>("RykersOutfits");  // the friends' file from before it could say: its keys as they were
        for (int k = 0; k < 256; ++k) {
            const char* const s = used ? used(k) : older && (strchr("06789", k) || k == VK_OEM_MINUS || k == VK_OEM_PLUS || k == VK_OEM_5 || k == VK_ADD) && k ? "Another addon uses that key" : nullptr;
            why[k] = s ? s : "";
        }
    }
    return vk > 0 && vk < 256 && !why[vk].empty() ? why[vk].c_str() : nullptr;
}
const char* refused(int vk) {
    for (const Refused& r : kRefused) if (r.vk == vk) return r.why;
    return vk && vk == g_ragdollKey ? "That's the ragdoll key" : addonsKey(vk);
}
bool sandboxEight(int vk) { return !RYKERS_SUITS && vk == '8' && g_key == 0 && GetAsyncKeyState(VK_SHIFT) < 0; }  // Shift+8 is the sandbox key, also for who put 8 on something
bool keyFine(int k) {  // a key a file or a click may give
    if (k >= -1 && k <= 9) return true;
    const int vk = k - kAnyKey;
    return vk > 7 && vk < 255 && !(vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) && vk != VK_ESCAPE && vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !refused(vk);
}
int oldKey(int k) { return k >= -1 && k <= 9 ? k : -1; }  // what versions before this one read
std::string keyName(int vk) {
    static const std::pair<int, const char*> names[] = {
        {VK_SPACE, "Space"}, {VK_LSHIFT, "Left Shift"}, {VK_RSHIFT, "Right Shift"}, {VK_LCONTROL, "Left Ctrl"}, {VK_RCONTROL, "Right Ctrl"}, {VK_LMENU, "Left Alt"},
        {VK_RMENU, "Right Alt"}, {VK_TAB, "Tab"}, {VK_RETURN, "Enter"}, {VK_BACK, "Backspace"}, {VK_CAPITAL, "Caps Lock"}, {VK_UP, "Up"}, {VK_DOWN, "Down"},
        {VK_LEFT, "Left"}, {VK_RIGHT, "Right"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_HOME, "Home"}, {VK_END, "End"}, {VK_PRIOR, "Page Up"},
        {VK_NEXT, "Page Down"}, {VK_DECIMAL, "Pad ."}, {VK_DIVIDE, "Pad /"}, {VK_SUBTRACT, "Pad -"}, {VK_PAUSE, "Pause"}, {VK_SCROLL, "Scroll Lock"}, {VK_CLEAR, "Pad 5"}};
    for (const auto& n : names) if (n.first == vk) return n.second;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, char(playkeys::key(vk)));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    const UINT c = MapVirtualKeyA(UINT(vk), MAPVK_VK_TO_CHAR) & 0x7FFF;
    if (c > 32 && c < 127) return std::string(1, char(c));
    return "Key " + std::to_string(vk);
}
std::string keyCalled(int n) { return n > kAnyKey ? keyName(n - kAnyKey) : "Number pad " + std::to_string(n); }  // tools.h: what a camera's notice says

// ---- Is it held ----
bool g_buttonBound[256] = {};  // held down by a button, beside g_buttonKeys
void buttonsUp() { g_buttonKeys = 0, memset(g_buttonBound, 0, sizeof g_buttonBound); }
void buttonDown(int n) {
    if (n >= 0 && n <= 9) g_buttonKeys |= uint16_t(1 << n);
    else if (n > kAnyKey && n - kAnyKey < 256) g_buttonBound[size_t(n - kAnyKey)] = true;
}
bool boundKey(int n) {  // tools.h, padKey: one that isn't the number pad's
    const int vk = n - kAnyKey;
    if (vk <= 0 || vk > 255) return false;
    if (g_buttonBound[size_t(vk)]) return true;
    if (gameInFront() && !g_typing && !photoOn() && GetAsyncKeyState(vk) < 0 && !sandboxEight(vk)) return true;  // on a seat of yours W too, once: padKey asks for each key one time
    const int bit = vk == 'W' ? 1 : vk == 'S' ? 2 : vk == 'A' ? 4 : vk == 'D' ? 8 : 0;  // a friend on your seat
    return bit && (driverKeys(g_keyOf, nullptr) & bit);
}

// ---- Choosing it ----
Setting* g_keyWait = nullptr;  // the setting that takes the next key. g_typing is on meanwhile: the game gets no key, and Esc ends it
bool g_keyWas[256] = {};
bool keyWaits() { return g_keyWait != nullptr || g_ragdollWaits; }
void keyClick(Setting& s, const Box& b, float x, float y) {  // panel.h
    for (int k = 0; k < 10; ++k)
        if (keyBox(b, k).has(x, y)) s.v = float(k);
    if (!keyBox(b, 10).has(x, y)) return;
    g_keyWait = &s;
    g_typing = true;
    for (int vk = 0; vk < 256; ++vk) g_keyWas[vk] = GetAsyncKeyState(vk) < 0;  // what is held already isn't the one
}
void keyWaitTick() {  // menu.h, each frame
    if (!g_keyWait) return;
    if (!g_open || !g_typing) { g_keyWait = nullptr; return; }  // Esc, a click elsewhere, or the menu closed
    for (int vk = 8; vk < 255; ++vk) {
        const bool down = GetAsyncKeyState(vk) < 0, was = g_keyWas[vk];
        g_keyWas[vk] = down;
        if (!down || was || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;  // those three: the left or the right one comes as well
        if (const char* const why = vk == VK_ESCAPE ? nullptr : refused(vk)) {
            notify((std::string(why) + ": pick another key").c_str());
            continue;
        }
        if (vk != VK_ESCAPE) {
            g_keyWait->v = vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9 ? float(vk - VK_NUMPAD0) : float(kAnyKey + vk);  // the number pad's: its own cell
            logf("keys: %s is on %s now", keyName(vk).c_str(), g_keyWait->name);
        }
        g_keyWait = nullptr;
        g_typing = false;
        return;
    }
}
void drawKeyRow(const Setting& s, const Box& b, float mx, float my) {  // panel.h
    const bool waits = g_keyWait == &s, other = s.v >= kAnyKey;
    text(waits ? "Press a key... (Esc: cancel)" : s.name, b.x + .002f, b.y + .002f, kSmall, waits ? kPink : kText, 0, waits ? b.w : other ? b.w * .46f : b.w * .75f);
    if (!waits) text(other ? "the game sees it too" : "number pad", b.x + b.w - .002f, b.y + .002f, kSmall, kDim, 2, 1);
    char n[8];
    for (int k = 0; k < 10; ++k) {
        const Box r = keyBox(b, k);
        rect(r, int(s.v) == k ? kBlue : r.has(mx, my) ? kHot : kTile);
        snprintf(n, sizeof n, "%d", k);
        textMid(n, r.x + r.w / 2, r, kSmall, kText, 1, 1);
    }
    const Box r = keyBox(b, 10);
    rect(r, waits ? kOn : other ? kBlue : r.has(mx, my) ? kHot : kTile);
    const std::string name = waits ? "..." : other ? keyName(int(s.v) - kAnyKey) : "Other";
    const float size = std::max(.011f, std::min(kSmall, r.w * g_wide / (float(name.size()) * .52f + .5f)));  // Right Shift fits too, a little smaller
    textMid(name, r.x + r.w / 2, r, size, kText, 1, r.w);
}

// ---- In dupes (builds.h) ----
void keysLine(std::string& s, char what, size_t i, int plus, int minus) {
    if (oldKey(plus) == plus && oldKey(minus) == minus) return;
    s += what + (" " + std::to_string(i) + " " + std::to_string(plus) + " " + std::to_string(minus) + "\n");
}
void keysRead(char what, Words_& w, Dupe& d, const std::vector<int>& links) {  // a line that isn't right is left out: the thing keeps what its own line said
    const int i = w.whole(0, 9999), plus = w.whole(-1, 999), minus = w.whole(-1, 999);
    if (!w.ok) return;
    auto set = [&](int& p, int& m) { p = keyFine(plus) ? plus : -1, m = keyFine(minus) ? minus : -1; };  // one that isn't allowed here: no key, never the game's
    if (what == 'K' && i < int(d.things.size())) set(d.things[size_t(i)].d.plus, d.things[size_t(i)].d.minus);
    if (what == 'J' && i < int(links.size()) && links[size_t(i)] >= 0) set(d.links[size_t(links[size_t(i)])].l.plus, d.links[size_t(links[size_t(i)])].l.minus);
}
