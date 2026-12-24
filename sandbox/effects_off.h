// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// effects_off.h: what stands in for effects.h in a build where the tab Effects isn't open yet (RYKERS_EFFECTS 0 or 2, edition.h). The same names, and nothing on
// the picture, no camera, no slow time. Included by menu.h in effects.h's place, inside its namespace. A name effects.h gives to other files needs its line here too.
//
// Left from a build that has it: Rykers\effects.txt (the player's own looks) is neither read nor written.
namespace effects {
void tick(bool, bool, bool, bool, ULONGLONG, float) {}
void drag(float) {}
}  // namespace effects
bool viewOurs() { return false; }
void viewOursAway() {}
void effectsOver(const char*) {}
void addEffects() {}
bool effectsClick(float, float) { return false; }
bool effectsNameClick(float, float) { return false; }
bool effectsTyped(int) { return false; }
bool effectsNaming() { return false; }
int effectsMost() { return 0; }
void drawEffects(float, float) {}
