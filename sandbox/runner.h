// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Can the runner that started this game draw maps? Ours says so itself (vodka081\PORT.md 4): vodka.exe exports VodkaRykersMapDrawing(), 1 or higher. The normal one
// hasn't got it: there mods\RykersMapDraw.dll draws them and says so the same way (vdb::drawer). Without that file, or with a Vodka or a game it does not know, the tab Maps says what happened and what to press, instead of showing maps that never come.
// Our older test builds only have the bridge (VodkaDrawBridgeV1): they draw maps too, so they count. Included by maps.h, inside menu's namespace; maps only.
namespace runner {
constexpr unsigned kNeed = 1;  // the marker of the first build with everything this Sandbox asks for
constexpr char kCant[] = "Maps can't be shown right now. Open the Rykers Mod app and press Fix.";
constexpr char kUpscaler[] = "Maps need DLSS, FSR or XeSS. Turn one on in the game's graphics settings.";      // here Fix can't help: these two say what does
constexpr char kAgain[] = "Maps are off this time: the game stopped while a map was shown. Start the game again to get them back.";
// Our own vodka.exe draws them (its settings are in F10), not mods\RykersMapDraw.dll
bool ours() { return meshdraw::ownVodka(); }
bool marks() { return vdb::drawer("VodkaRykersMapDrawing") != nullptr; }
unsigned marker() {
    const auto f = reinterpret_cast<unsigned (*)()>(vdb::drawer("VodkaRykersMapDrawing"));
    return f ? f() : 0;
}
bool drawsMaps() {  // only looks: the bridge is taken when there is something to draw
    if (marks()) return marker() >= kNeed;  // it says so itself, and also when it switched itself off since (then the bridge we hold is of no use)
    if (meshdraw::there()) return true;
    const auto f = reinterpret_cast<void* (*)()>(vdb::drawer("VodkaDrawBridgeV1"));
    return f && f();
}
unsigned needs() {  // what the drawer in the mods folder asks of the player: 1 the game's upscaler on, 2 a new start of the game
    const auto f = reinterpret_cast<unsigned (*)()>(vdb::drawer("RykersMapDrawNeeds"));
    return f ? f() : 0;
}
// What the player is told when the drawing stops, by what it needs now: Fix finds nothing wrong when only DLSS is off
const char* tell() { const unsigned n = needs(); return n == 1 ? kUpscaler : n == 2 ? kAgain : kCant; }
// The line for the tab, or nothing. Looked up again every 2 s: it may have been asked too early, or the drawer switches itself off while you play. now_: just clicked
const char* cant(bool now_ = false) {
    {
        static unsigned was = 0;
        const unsigned n = needs();
        if (n != was) was = n, logf("maps: the map drawer needs %s", n == 1 ? "the game's upscaler on" : n == 2 ? "a new start of the game" : "nothing more");
        if (n == 1 || n == 2) return n == 1 ? kUpscaler : kAgain;
    }
    static ULONGLONG at = 0;
    static bool ok = true, said = false;
    const ULONGLONG t = GetTickCount64();
    if (now_ || !at || t - at > 2000) at = t ? t : 1, ok = drawsMaps();
    if (ok) said = false;
    if (!ok && !said) {
        said = true;
        char why[200] = "no map drawer (RykersMapDraw.dll) in the mods folder";
        if (const auto f = reinterpret_cast<unsigned (*)(char*, unsigned)>(vdb::drawer("RykersMapDrawWhy"))) f(why, sizeof why);
        logf("maps: maps can't be drawn (marker %u, needs %u; %s): the tab Maps says so", marker(), kNeed, why);
    }
    return ok ? nullptr : kCant;
}
}  // namespace runner
