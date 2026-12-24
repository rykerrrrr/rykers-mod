// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The page with all keys: Options, "Help: All Keys". Over the whole menu, and a click, Q or Esc takes it away. Included by menu.h after panel.h, inside its namespace.
//
// A new key gets its line here and in pack\README-sandbox.txt. No key: a heading; "|": the next column starts here.
struct KeyLine { const char *key, *what; };
#include "ragdollkey.h"
const KeyLine kKeys[] = {
    {nullptr, "Everywhere"},
    {"*", "To sandbox mode, and back to your story. Press it twice. Shift+8 works too, and * on the number pad"},
    {"", "After loading you go in when you walk or look around. * in those 3 seconds: your story"},
    {"F4", "The Kerosene menu"},
    {kRagdollRow, "Flop over. Again: get up. Click this line for another key"},
    {nullptr, "In sandbox mode"},
    {"Q", "The spawn menu. Held: only while you hold it. While you fly a plane or helicopter: Shift + Q"},
    {"Mouse 5", "Take cover, as Q does in your story"},
    {"Z", "Undo the last thing"},
    {"X", "Weapon out, or away"},
    {"V", "Noclip: fly through everything. In a vehicle V is the game's map key, as in your story"},
    {"Esc", "The game's own menu. The map is in there, also on foot"},
    {"E", "Sit down, ride along, press a button, TV or radio on and to the next one. Held: TV or radio off"},
    {".", "In a vehicle: Ryker's Station. Held: off"},
    {"N", "Emotes: point with the mouse and click. Walk off to stop. In a vehicle: the horn"},
    {"O", "Photo Mode: a camera that flies. Its keys show on the screen"},
    {"|", "Physics Weapon"},
    {"Left", "Hold what you aim at. Let go: drop or throw it"},
    {"Right", "While you hold it: freeze it there"},
    {"Wheel", "Nearer or farther"},
    {"E + mouse", "Turn it. With Shift: in steps"},
    {"R", "Let the frozen thing you aim at go. Twice: all of them"},
    {nullptr, "Gravity Weapon"},
    {"Right", "Pull something to you. Again: set it down"},
    {"Left", "Shove it, or shoot away what you hold"},
    {nullptr, "Tool Weapon"},
    {"Left, Right", "What the tool says, top left on the screen"},
    {"R", "Back to the Physics Weapon"},
    {"Right", "All three weapons: the flare gun in your hand also aims"},
    {"Wheel", "With the Dupe Saver: turn what you put down"},
    {nullptr, "In the spawn menu"},
    {"Left", "Make it, take it or do it"},
    {"Right", "Keep it in the tab Favorites, or take it out of there. On a dupe: name, throw away"},
    {"Shift + left", "Tab Items: put it down where you look"},
    {"Wheel", "Up and down. Page Up and Page Down too"},
    {"Q or Esc", "Close"},
    {"|", "Flying (V)"},
    {"W A S D", "Where you look"},
    {"Space, Ctrl", "Up, down"},
    {"Shift, Alt", "Faster, slower"},
    {"V", "Stop: you drop from where you are"},
    {nullptr, "On a seat"},
    {"W   S", "The same as 8 and 5 on the number pad"},
    {"A   D", "Turn what you sit on"},
    {"Arrows", "Move yourself on the seat"},
    {"E", "Get up"},
    {nullptr, "Number pad: what you built"},
    {"8   5", "Thrusters, wheels and motors: forward, back"},
    {"9   3", "Hoverballs: up, down. Winches: in, out"},
    {"7", "Turrets: shoot"},
    {"1", "Dynamite"},
    {"0", "Look through your camera, and back"},
    {"", "Every tool's settings, beside the menu, say which key it uses. Num Lock has to be on"},
    {"Other", "Any other key instead, like W. The game sees it too: W still walks"},
    {nullptr, "As an animal (Creature Puppet)"},
    {"R", "Attack"},
    {"Space", "Jump or fly"},
    {"E", "Call"},
};
bool keysClick(float x, float y) {  // any click takes it away, and does nothing else
    const bool was = g_keysShown;
    if (was && ragdollClick(x, y)) return true;  // but the ragdoll's line asks for another key
    g_keysShown = false;
    return was;
}
void drawKeys() {
    constexpr float top = Y0 + .052f, bottom = Y1 - .012f, colW = (P1 - X0 - .016f) / 3, keyW = .07f;
    drawRect(X0 - .004f, kEdge, P1 - X0 + .006f, Y1 + .007f - kEdge, thin(kBack, 0xFA));
    text("All Keys", X0 + .008f, Y0 + .004f, kBig, kText, 0, .3f);
    text("Rykers Mod, " RYKERS_NAMED, X0 + .016f + textWide("All Keys", kBig), Y0 + .009f, kText2, kDim, 0, .4f);
    text("Click anywhere to go back", P1 - .01f, Y0 + .009f, kText2, kDim, 2, .3f);
    float size = .0195f, step = .0245f;
    for (int pass = 0; pass < 2; ++pass) {  // the longest column first: on a narrow screen more lines, and then smaller ones
        float x = X0 + .01f, y = top, most = 0;
        for (const KeyLine& k : kKeys) {
            const bool next = k.key && *k.key == '|', head = !k.key || next;
            if (next) x += colW, y = top;
            if (head) {
                if (y > top) y += step * .45f;
                if (pass) rule(x + .002f, y + step * 1.02f, colW - .018f), text(k.what, x + .002f, y - size * .1f, size, kSand, 0, colW);
                y += step * 1.2f;
                continue;
            }
            const float in = *k.key ? keyW : 0;
            if (k.key == kRagdollRow) {
                y = drawRagdollRow(k.what, x, y, colW, in, size, step, pass != 0);
                most = std::max(most, y - top);
                continue;
            }
            if (pass && *k.key) text(k.key, x + .002f, y, size, kText, 0, keyW);
            for (const std::string& s : wrapped(k.what, size, colW - in - .018f)) {
                if (pass) text(s, x + .002f + in, y, size, kDim, 0, 1.f);
                y += step;
            }
            most = std::max(most, y - top);
        }
        if (!pass && most > bottom - top) size *= (bottom - top) / most, step *= (bottom - top) / most;
    }
}
