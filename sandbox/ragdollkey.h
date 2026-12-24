// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// ragdollkey.h: the one key of the public build that RykersOutfits.asi used to read: the ragdoll, on ] until the player changes it. Included by help.h,
// inside menu.h's namespace. The key is read here and the addon is told (addon\outfits.cpp, RykersRagdoll); the friends' build has none of this, there
// RykersOutfits.asi reads ] itself. Changed by a click on its line in Help: All Keys, or on Ragdoll Key beside it in Options: then the next key pressed is it,
// Backspace is none and Esc leaves it. Kept in Rykers\keys.txt as "ragdoll <Windows' code>"; whatever makes no sense there is the ] key.
const char kRagdollRow[] = "]";  // known by its place, not by its text
Box g_ragdollRow = {};
Watch g_ragdollWatch;
std::string ragdollName() { return g_ragdollKey ? keyName(g_ragdollKey) : "Off"; }
const char* ragdollNo(int vk) {  // why not this one
    if (vk == g_ragdollKey) return nullptr;
    if (vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D' || vk == 'F' || vk == VK_SPACE || vk == VK_RETURN || vk == VK_TAB || (vk >= VK_LSHIFT && vk <= VK_RMENU)) return "The game needs that key";
    if ((vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) || (vk >= VK_LEFT && vk <= VK_DOWN)) return "That key is for what you built";
    return refused(vk);
}
void ragdollTile() {
    for (Item& i : g_tabs[OPTIONS].items) if (i.key == 870) i.name = g_ragdollWaits ? "Press A Key (Esc: Cancel)" : "Ragdoll Key: " + ragdollName();
}
void readRagdollKey() {
    g_ragdollKey = VK_OEM_6;
    char b[64];
    if (FILE* const f = file(L"Rykers\\keys.txt", L"rb")) {
        while (fgets(b, sizeof b, f)) {
            int vk = -1;
            if (sscanf(b, "ragdoll %d", &vk) == 1 && vk >= 0 && vk < 255 && (!vk || (vk > 7 && vk != VK_ESCAPE && vk != VK_BACK && vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !ragdollNo(vk)))) g_ragdollKey = vk;
        }
        fclose(f);
    }
    ragdollTile();
}
void ragdollAsk() {
    g_ragdollWaits = g_typing = true;  // the game gets no key meanwhile
    for (int vk = 0; vk < 256; ++vk) g_keyWas[vk] = GetAsyncKeyState(vk) < 0;
    ragdollTile();
}
bool ragdollClick(float x, float y) {  // on the page with the keys. true: the line itself
    const bool on = g_ragdollRow.has(x, y);
    if (g_ragdollWaits) g_ragdollWaits = g_typing = false, ragdollTile();
    else if (on) ragdollAsk();
    return on;
}
float drawRagdollRow(const char* what, float x, float y, float colW, float in, float size, float step, bool draw) {  // help.h; the y after it
    const std::vector<std::string> l = wrapped(g_ragdollWaits ? "Press a key. Esc: cancel. Backspace: no key" : what, size, colW - in - .018f);
    const Box b = {x - .004f, y - .001f, colW - .012f, step * float(l.size())};
    if (draw) {
        g_ragdollRow = b;
        rect(b, g_ragdollWaits ? kOn : kTile);
        text(g_ragdollWaits ? "..." : ragdollName(), x + .002f, y, size, kPink, 0, in);
        for (size_t i = 0; i < l.size(); ++i) text(l[i], x + .002f + in, y + step * float(i), size, kText, 0, 1.f);
    }
    return y + step * float(l.size());
}
void ragdollWait() {
    if (!g_open || !g_typing) { g_ragdollWaits = false; return ragdollTile(); }  // Esc, a click elsewhere, or the menu closed
    for (int vk = 8; vk < 255; ++vk) {
        const bool down = GetAsyncKeyState(vk) < 0, was = g_keyWas[vk];
        g_keyWas[vk] = down;
        if (!down || was || vk == VK_ESCAPE || vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;  // Esc: menu.h, and then the line above
        if (const char* const why = vk == VK_BACK ? nullptr : ragdollNo(vk)) {
            notify((std::string(why) + ": pick another key").c_str());
            continue;
        }
        g_ragdollKey = vk == VK_BACK ? 0 : vk;
        g_ragdollWaits = g_typing = false;
        g_ragdollWatch = Watch{};  // it is still held down
        ragdollTile();
        logf("keys: the ragdoll is on %s now", ragdollName().c_str());
        bool ok = false;
        if (FILE* const f = file(L"Rykers\\keys.txt", L"wb")) ok = fprintf(f, "ragdoll %d\n", g_ragdollKey) > 0, ok = fclose(f) == 0 && ok;
        return notify(!ok ? "That key works until the game closes: Rykers\\keys.txt couldn't be written" : g_ragdollKey ? ("Ragdoll is on " + ragdollName() + " now").c_str() : "Ragdoll has no key now");
    }
}
void ragdollTick(uint32_t state) {  // sandbox.cpp, every frame after the menu's, in story mode as well
    if (g_ragdollWaits) return ragdollWait();
    if (!g_ragdollKey || !g_ragdollWatch.pressed(g_ragdollKey) || !gameInFront() || g_typing || photoOn() || sandboxEight(g_ragdollKey)) return;
    const auto f = fromOutfits<void (*)(int)>("RykersRagdoll");
    if (!f) return fromOutfits<int (*)()>("RykersOutfits") ? void() : notify("The ragdoll needs " RYKERS_OUTFITS " in the mods folder");  // the friends' RykersOutfits.asi reads ] itself
    if (state & KEROSENE_STATE_MENU_OPEN) return notify("Close the F4 menu first, then press the key");
    f(g_ragdollKey);
}
