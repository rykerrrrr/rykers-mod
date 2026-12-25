// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Can the runner that started this game draw maps? Ours says so itself (vodka081\PORT.md 4): vodka.exe exports VodkaRykersMapDrawing(), 1 or higher. The normal one
// hasn't got it: there mods\RykersMapDraw.dll draws them and says so the same way (vdb::drawer). Without that file, or with a Vodka or a game it does not know, the tab Maps says what happened and what to press, instead of showing maps that never come.
// Our older test builds only have the bridge (VodkaDrawBridgeV1): they draw maps too, so they count. Included by maps.h, inside menu's namespace; maps only.
namespace runner {
constexpr unsigned kNeed = 1;  // the marker of the first build with everything this Sandbox asks for
constexpr char kCant[] = "Maps can't be shown right now. Open the Rykers Mod app and press Fix.";
constexpr char kUpscaler[] = "Maps need DLSS, FSR or XeSS. Turn one on in the game's graphics settings.";      // here Fix can't help: these two say what does
constexpr char kAgain[] = "Maps are off this time: the game stopped while a map was shown. Start the game again to get them back.";
// The drawer doesn't know this Vodka (newvodka\STATE-TEXTS.md): Fix would find nothing wrong and change nothing, so nobody is sent there
constexpr char kNewVodka[] = "Maps are off: they don't work with this Vodka yet. Fix can't help, only a newer Rykers Mod can.";
constexpr char kNewRdna[] = "Maps are off: they don't work with Vodka-RDNA yet. Fix can't help, only a newer Rykers Mod can.";
constexpr char kStopped[] = "Maps are off: the game stopped with them on this Vodka. Fix can't help. A newer Rykers Mod may, or one more try.";  // the drawer switched itself off for this Vodka, until it is asked (the button Try Maps Again on a map's page)
// Vodka-RDNA is a program of its own, also called vodka.exe. It says nothing about the card: people with an NVIDIA one use it too. Known by where it lies, as the launcher puts it
bool rdna() {
    static const bool is = [] {
        wchar_t p[1024];
        const DWORD n = GetModuleFileNameW(nullptr, p, 1024);
        std::wstring s(p, n < 1024 ? n : 0);
        for (wchar_t& c : s) c = towlower(c);
        return s.find(L"vodka-rdna") != std::wstring::npos;
    }();
    return is;
}
std::string whyNot() {  // the drawer's own words, for the log
    char why[200] = "";
    if (const auto f = reinterpret_cast<unsigned (*)(char*, unsigned)>(vdb::drawer("RykersMapDrawWhy"))) f(why, sizeof why);
    return why;
}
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
unsigned needs() {  // what the drawer in the mods folder asks of the player: 1 the game's upscaler on, 2 a new start of the game, 3 nothing they can do: it doesn't fit this Vodka, 4 to ask for another try: the game stopped with it on this Vodka, or stopped early more than once
    const auto f = reinterpret_cast<unsigned (*)()>(vdb::drawer("RykersMapDrawNeeds"));
    const unsigned n = f ? f() : 0;
    // The drawer up to 0.3.3 says that only in words, and beside it that the upscaler is missing: once it has given up it doesn't look for that call any more
    return n < 2 && !marker() && whyNot().rfind("this is Vodka", 0) == 0 ? 3 : n;
}
// The game's own start menu, a loading screen and a black one have no upscaler call either: that says nothing about the player's settings
bool upscalerCounts() { return !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && !CAM::IS_SCREEN_FADED_OUT() && !STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() && exists(me()); }
bool tryAgain() {  // maps come at the next start of the game. false: the drawer can't note it
    const auto f = reinterpret_cast<unsigned (*)()>(vdb::drawer("RykersMapDrawTryAgain"));
    const bool did = f && f();
    logf("maps: another try with this Vodka was asked for: %s", did ? "at the next start" : "the drawer says no");
    return did;
}
// Maps are drawn, but were never tried so: bit 0 this Vodka, bit 1 an AMD card. Nothing if all is as tested, or if the drawer doesn't say
unsigned untested() {
    const auto f = reinterpret_cast<unsigned (*)()>(vdb::drawer("RykersMapDrawUntested"));
    return f && marker() ? f() : 0;
}
const char* untestedLine() { const unsigned u = untested(); return u & 2 ? "Maps aren't tested on AMD cards yet." : u & 1 ? "Maps aren't tested with this Vodka yet." : nullptr; }
// The tested Vodka, and maps rest because the game stopped early: the drawer (from 0.4.1 on) has the sentence, by what brings them back: a new start (needs 2) or the button (needs 4). "": it isn't that
const char* early() {
    static char t[200];
    t[0] = 0;
    const unsigned n = needs();
    const auto un = reinterpret_cast<unsigned (*)()>(vdb::drawer("RykersMapDrawUntested"));
    const auto f = reinterpret_cast<unsigned (*)(char*, unsigned)>(vdb::drawer("RykersMapDrawTell"));
    if ((n == 2 || n == 4) && un && f && !(un() & 1)) f(t, sizeof t);
    return t;
}
// What the player is told when the drawing stops, by what it needs now: Fix finds nothing wrong when only DLSS is off
const char* tell() { const unsigned n = needs(); if (const char* e = early(); *e) return e; return n == 1 ? kUpscaler : n == 2 ? kAgain : n == 3 ? rdna() ? kNewRdna : kNewVodka : n == 4 ? kStopped : kCant; }
// The line for the tab, or nothing. Looked up again every 2 s: it may have been asked too early, or the drawer switches itself off while you play. now_: just clicked
const char* cant(bool now_ = false) {
    {
        static unsigned was = 0;
        unsigned n = needs();
        if (n == 1 && !upscalerCounts()) n = 0;
        if (n != was) was = n, logf("maps: the map drawer needs %s", n == 1 ? "the game's upscaler on" : n == 2 ? "a new start of the game" : n == 3 ? "a newer Rykers Mod: it doesn't fit this Vodka" : n == 4 ? "to be asked: the game stopped with it on this Vodka" : "nothing more"), n >= 3 ? logf("maps: %s", whyNot().c_str()) : void();
        if (n) return tell();
    }
    static ULONGLONG at = 0;
    static bool ok = true, said = false;
    const ULONGLONG t = GetTickCount64();
    if (now_ || !at || t - at > 2000) at = t ? t : 1, ok = drawsMaps();
    if (ok) said = false;
    if (!ok && !said) {
        said = true;
        const std::string why = whyNot();
        logf("maps: maps can't be drawn (marker %u, needs %u; %s): the tab Maps says so", marker(), kNeed, why.empty() ? "no map drawer (RykersMapDraw.dll) in the mods folder" : why.c_str());
    }
    return ok ? nullptr : kCant;
}
}  // namespace runner
