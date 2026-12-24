// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What was built works with the number pad, and only while Num Lock is on. Off, the keys do nothing and nobody says why: so that is said once, when the first such thing
// is there. Included by menu.h, inside its namespace, after panel.h. Whether it is on only the game's window knows (SandboxInputNumLock); an older DLL: nothing is said.
int numLock() {  // 1 on, 0 off, -1 not known
    static const auto f = reinterpret_cast<int (*)()>(GetProcAddress(GetModuleHandleW(L"SandboxInput.dll"), "SandboxInputNumLock"));
    return f ? f() : -1;
}
void numTick(ULONGLONG t) {
    static bool told = false;
    static ULONGLONG next = 0, since = 0;
    if (told || t < next) return;
    next = t + 500;
    const auto pad = [](int k) { return k >= 0 && k <= 9; };
    const bool any = std::any_of(g_devices.begin(), g_devices.end(), [&](const Device& d) { return pad(d.plus) || pad(d.minus); }) ||
                     std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return pad(l.plus) || pad(l.minus); });
    if (!any || numLock() != 0) return void(since = 0);
    if (!since) since = t;
    if (t - since < 2000) return;  // the tool's own line first
    told = true;
    notify("Num Lock is off, so the number pad can't work what you built. Turn Num Lock on, or pick Other in the tool's settings for another key");
}
