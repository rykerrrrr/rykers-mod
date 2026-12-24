// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// ball_off.h: what stands in for ball.h in a build without the rolling ball (RYKERS_BALL 0, edition.h: the public one). The same names, and nobody is ever a ball.
// Included by menu.h in ball.h's place, inside its namespace. A name ball.h gives to other files needs its line here too.
//
// Left from a build that has it: a favorite of it stays in favorites.txt and isn't shown (favorites.h only shows what a tab has), and so does Rykers\ball.txt.
// A friend who is one: their ball comes as things of theirs, as ever (peers.h: hasBody makes no body for it); only the words behind their name are missing.
bool rolling() { return false; }
void ballStop() {}
void ballMake() {}
void ballOver(const char*, bool, bool) {}
bool ballHas(const Entity&) { return false; }
bool ballKeeps(const Entity&) { return false; }
bool ballStuck(const Entity&, Entity*, Vector3*, Axes*) { return false; }
const Vector3* ballSpeed(const Entity&) { return nullptr; }
bool ballAir() { return false; }
void ballThings(const std::function<void(const Entity&, Kind, uint64_t)>&) {}
bool ballEye(Vector3*, Vector3*) { return false; }
void ballWatch(bool, bool, ULONGLONG) {}
bool ballTick(bool, bool, ULONGLONG, float) { return false; }
void ballUnloading() {}
void ballReloaded() {}
