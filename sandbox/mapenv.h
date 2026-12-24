// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The weather and the hour a map of the Maps tab asks for. Included by mapents.h, inside namespace maplife. <map>.env.json is the converter's pick (LIVING-MAPS.md 6);
// <map>.env.txt is the player's own and wins; only "Keep This Weather Here" writes it. What you had before comes back when you leave the map. Weather or
// clock changed by hand on a map stays as you set it. Not while you play with friends: the sky is everybody's there. The fog's own colour and distance can't be
// set in this build (no such command is known by name): only the game's weathers.
namespace env {
struct Want { std::string weather; int hour = -1, minute = 0; float wind = -1, lights = -1; bool freeze = true, ents = true, scenes = true; int sounds = -1; };
struct Was { bool on = false, set = false, stopped = false; uint32_t weather = 0, own = 0; int h = 0, m = 0; } g_was;
Want g_want;
uint32_t g_ours = 0;
bool g_seen = false, g_byHand = false, g_owed = false;
ULONGLONG g_lookAt = 0, g_otherSince = 0;

bool known(const std::string& w) { return std::any_of(std::begin(kTypes), std::end(kTypes), [&](const Type& t) { return t.group < 6 && w == t.id; }); }  // 6: the missions' own
void fromJson(const std::string& text, Want* w) {
    mjson::Value v;
    if (const char* why = mjson::open(text, "RYKERS ENV", &v)) return void(logf("map life: the map's .env.json isn't used: %s", why));
    if (known(mlife::low(v.s("weather")))) w->weather = mlife::low(v.s("weather"));
    if (v.get("hour")) w->hour = std::max(0, std::min(23, v.i("hour"))), w->minute = std::max(0, std::min(59, v.i("minute")));
    if (v.get("wind")) w->wind = within(v.f("wind"), 0, 12);
}
void fromText(const std::string& text, Want* w) {  // the player's: key=value lines
    for (std::string s : split(text, '\n')) {
        while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
        const size_t q = s.find('=');
        if (q == std::string::npos || s[0] == '#') continue;
        const std::string k = lower(s.substr(0, q)), v = lower(s.substr(q + 1));
        const int n = atoi(v.c_str());
        if (k == "weather") { if (v.empty() || known(v)) w->weather = v; else logf("map life: .env.txt: no weather is called that"); }
        else if (k == "hour") w->hour = std::max(-1, std::min(23, n));
        else if (k == "minute") w->minute = std::max(0, std::min(59, n));
        else if (k == "freeze_clock") w->freeze = n != 0;
        else if (k == "lights") w->lights = within(float(atof(v.c_str())), 0, 100);
        else if (k == "sounds") w->sounds = std::max(0, std::min(100, n));
        else if (k == "skip_scenes") w->scenes = n != 0;
        else if (k == "ents") w->ents = n != 0;
    }
}
void force(uint32_t h) { vh::invoke<void>(kSetWeather, h, 1, 1, 0, 0.0f, 2, 0), vh::invoke<void>(kFreezeWeather, 1); }  // as menu.h setWeather
void free_() { vh::invoke<void>(kFreezeWeather, 0), MISC::CLEAR_OVERRIDE_WEATHER(), MISC::CLEAR_WEATHER_TYPE_PERSIST(); }
void apply() {
    if (together() || (g_want.weather.empty() && g_want.hour < 0)) return;
    g_was = {true, g_weatherSet, g_clockStopped, MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME(), g_ownWeather, CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES()};
    g_ours = 0, g_seen = g_byHand = false, g_otherSince = 0;
    if (!g_want.weather.empty()) g_ours = uint32_t(joaat(g_want.weather.c_str())), force(g_ours);
    if (g_want.hour >= 0) {
        CLOCK::SET_CLOCK_TIME(g_want.hour, g_want.minute, 0, FALSE);
        if (g_want.freeze) CLOCK::PAUSE_CLOCK(TRUE, 0);
    }
    logf("map life: weather %s, %d:%02d%s", g_want.weather.empty() ? "as it was" : g_want.weather.c_str(), g_want.hour, g_want.minute, g_want.hour >= 0 && g_want.freeze ? ", the clock stands" : "");
}
void back(bool loading) {  // as it was before the map
    if (!g_was.on) return;
    if (loading) { g_owed = true; return; }  // no command now: at the first moment after the load
    const bool late = g_owed;
    g_owed = false;
    if (g_ours && !g_byHand) {
        if (late || !g_was.set) free_();
        if (!late && g_was.set) force(g_was.weather);
        else if (!late && g_was.weather) vh::invoke<void>(kSetWeather, g_was.weather, 1, 0, 0, 0.0f, 0, 0);
    }
    if (g_want.hour >= 0) {
        if (!late) CLOCK::SET_CLOCK_TIME(g_was.h, g_was.m, 0, FALSE);
        CLOCK::PAUSE_CLOCK(g_clockStopped, 0);
    }
    g_was = Was{}, g_ours = 0;
}
void tick(bool loading, ULONGLONG t) {
    if (g_owed && !loading) return back(false);
    if (!g_was.on || loading || !g_ours || g_byHand || t < g_lookAt) return;
    g_lookAt = t + 500;
    const uint32_t is = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    if (is == g_ours) { g_seen = true, g_otherSince = 0; return; }
    if (!g_seen) return;  // it never took
    if (!g_otherSince) g_otherSince = t;
    else if (t - g_otherSince > 1500) g_byHand = true, logf("map life: the weather was changed by hand: it stays");
}
std::string keepText() {  // what "Keep This Weather Here" writes
    const uint32_t is = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    std::string s = "# Your own weather for this map. The mounter never changes this file.\n";
    for (const Type& t : kTypes) if (t.group < 6 && uint32_t(joaat(t.id)) == is) { s += std::string("weather=") + t.id + "\n"; break; }
    char b[60];
    snprintf(b, sizeof b, "hour=%d\nminute=%d\n", CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES());
    return s + b;
}
}  // namespace env
