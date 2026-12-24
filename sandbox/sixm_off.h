// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Without RYKERS_SIXM (edition.h): what the rest asks of sixmctl.h and sixmjoin.h. Nothing is looked for, named, written or joined. Included by peers.h.
struct NoSixm {
    bool on = false;
    static constexpr bool ours() { return false; }
    void byHand() {}
    void rearm() {}
} g_sixm;
struct NoSixmSays { static constexpr bool present = false; } g_sixmSays;
void sixmTick(bool, ULONGLONG) {}
namespace sixm {
void tick(ULONGLONG) {}
void bye() {}
int test(int) { return -1; }
}  // namespace sixm
