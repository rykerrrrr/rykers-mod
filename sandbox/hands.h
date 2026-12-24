// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The guns in the hands: taking them out and putting them away, their buttons, and what the screen says. Included by menu.h, inside its namespace.
constexpr uint32_t kFists = kFist;
uint32_t g_inHand = 0;  // the game's own gun that stands for ours
ULONGLONG g_takenAt = 0;
uint32_t weaponNow() {
    alignas(16) uint64_t out[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, me(), reinterpret_cast<Any>(out), 0, FALSE);  // GET_CURRENT_PED_WEAPON
    return uint32_t(out[0]);
}
void standInTake(ULONGLONG t);  // standin.h: the game's flare gun in the hand
void standInBack();
void takeGun(Gun g) {
    if (g == g_gun) return;
    if (g != NO_GUN && !g_input.moved) return notify("The weapons need one full restart: close the game and start it again");
    letGo();
    g_pick = Pick{};
    const bool fromNone = g_gun == NO_GUN;
    g_gun = g;
    if (g == NO_GUN) return standInBack();
    if (!fromNone) return;  // from one of ours to another: the flare gun stays in the hand
    g_takenAt = GetTickCount64();
    g_inHand = 0;
    if (!notYourself()) standInTake(g_takenAt);
}
void help(const char* title, std::initializer_list<std::string> lines) {  // top left, as in Garry's Mod
    float most = 0;
    for (const std::string& s : lines) most = std::max(most, float(s.size()));
    const float w = std::max(.12f, most * .0182f * .5f / g_wide + .016f);
    drawRect(.02f, .05f, w, .042f + .0225f * lines.size(), thin(kBack, 0xB0));
    drawRect(.02f, .05f, .002f, .042f + .0225f * lines.size(), kBlue);
    drawText(title, .028f, .057f, .024f, kText, 0);
    float y = .087f;
    for (const std::string& s : lines) {
        drawText(s.c_str(), .028f, y, .0182f, kDim, 0);
        y += .0225f;
    }
}
#include "standin.h"
#include "seats.h"
bool onLadder();  // ladders.h
#include "fly.h"
#include "emotes.h"
#include "photo.h"
void hands(bool may, bool xHit, bool vHit, ULONGLONG t, float step) {
    static Watch l, r, back, use;
    static bool armed = false;
    static Gun last = PHYSICS_GUN;
    static ULONGLONG look = 0;
    g_step = within(std::isfinite(step) && step > 0 ? step : 1.f / 60, .004f, .05f);
    g_dots = 0;
    newBodies();
    seeView();
    sprayTick(t);
    standInTick(t);
    if (g_gun != NO_GUN) last = g_gun;
    if (xHit && seated()) notify("Get up first, with E");
    else if (xHit) takeGun(g_gun == NO_GUN ? last : NO_GUN);
    const bool down = GetAsyncKeyState(VK_LBUTTON) < 0;
    const bool lHit = l.pressed(VK_LBUTTON), rHit = r.pressed(VK_RBUTTON), bHit = back.pressed('R'), eHit = use.pressed('E') && gameInFront() && !onLadder();
    g_paused = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) != FALSE;
    int wheel = 0;
    if (g_gun != NO_GUN && may && !g_open && !g_paused) {
        for (InputEvent e; g_input.next(&e);)
            if (e.what == INPUT_WHEEL) wheel += e.value > 0 ? 1 : -1;
        g_inputMode = INPUT_GUN;
        crosshair();
        if (!down) armed = true;  // the click that closed the menu isn't one for the gun
        if (g_gun == TOOL_GUN && bHit && (resizeR() || skinR())) {}
        else if (g_gun == TOOL_GUN && bHit) takeGun(PHYSICS_GUN);
        else if (g_gun == TOOL_GUN) dupeWheel(wheel), toolGun(lHit && armed, rHit), resizeHold(down && armed, GetAsyncKeyState(VK_RBUTTON) < 0, t);
        else if (g_gun == GRAVITY_GUN) gravityGun(lHit && armed, rHit, bHit, t);
        else physicsGun(down && armed, rHit, bHit, wheel, t);
        const Tool& tool = g_tools[g_tool];
        if (g_gun == TOOL_GUN) help(tool.name, {g_pick.any && g_tool == T_EYES ? std::string("Left: now click what they should look at") : g_pick.any && g_tool == T_PULLEY ? std::string(g_wheelCount == 0 ? "Left: now click where the first wheel hangs" : g_wheelCount == 1 ? "Left: now click where the second wheel hangs" : "Left: now click the other thing") : g_pick.any ? "Left: now click the second one" : std::string("Left: ") + tool.left, g_pick.any ? std::string("Right: cancel") : std::string("Right: ") + tool.right, g_tool == T_RESIZE ? "R: normal size again, or the Physics Weapon     Q: tools and settings     X: put away" : g_tool == T_SKIN ? "R: as it came, or the Physics Weapon     Q: tools and settings     X: put away" : "R: Physics Weapon     Q: tools and settings     X: put away"});
        else if (g_gun == GRAVITY_GUN && holding()) help("Gravity Weapon", {"Left: shoot it away", "Right: set it down"});
        else if (g_gun == GRAVITY_GUN) help("Gravity Weapon", {"Right: pull something to you", "Left: shove what you aim at", "Q: tools     X: put away"});
        else if (holding()) help("Physics Weapon", {"Wheel: nearer or farther     E + mouse: turn it     Shift: in steps", "Right: freeze it here     Let go: throw it"});
        else help("Physics Weapon", {"Left: pick something up", "R on a frozen thing: let it go     R twice: all of them", "Q: tools     X: put away"});
    } else {
        letGo();
        armed = false;
    }
    flyTick(may, vHit);
    const bool button = buttonsTick(may, eHit, t), set = setsTick(may && !button, eHit && !button, t) || button, pressing = laidTick(may && !set, eHit && !set, t) || set;
    seatsTick(may && !pressing, eHit && !pressing, t);
    if (t >= look) {  // another weapon was taken out
        look = t + 300;
        const uint32_t w = g_gun == NO_GUN || g_paused || notYourself() ? 0 : weaponNow();
        if (w && w != kFists && !standInBusy()) {
            if (standInOurs()) { if (w != kFlarePistol) takeGun(NO_GUN); }  // another weapon from the wheel
            else if (!g_inHand || t - g_takenAt < 3000) g_inHand = w;
            else if (w != g_inHand) takeGun(NO_GUN);
        }
    }
    cleanCars(t);
    settle(t);
    thingsMove(t);
    toolsTick(t);
    resizeTick(t);
    skinTick(t);
}
