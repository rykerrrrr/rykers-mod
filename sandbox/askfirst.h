// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// One click beside the right button mustn't cost an evening of building: taking away a lot is asked twice. Included by menu.h, inside its namespace.
constexpr size_t kAskFrom = 25;  // fewer: gone at once, as ever
bool askFirst(int what, size_t n) {  // true: asked, and nothing is to happen yet
    static int asked = 0;
    static ULONGLONG until = 0;
    const ULONGLONG t = GetTickCount64();
    const bool again = asked == what && t < until, busy = stillComing(PROP) + stillComing(CAR) > 0;  // while a build is still being put down it is the way to stop it: at once
    asked = 0;
    if (n < kAskFrom || again || busy) return false;
    asked = what, until = t + 8000;
    notify(("That takes away " + std::to_string(n) + " things, and Z can't bring them back. Click it once more to do it").c_str());
    return true;
}
