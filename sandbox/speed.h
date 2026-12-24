// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// How fast the game runs, for the log only: nothing on the screen (Vodka shows its own number there), nothing sent. Included by menu.h, inside its namespace.
//
// A line for every five minutes, in the story and in sandbox apart, so that a bug report says whether it is the mod or the PC. Counted are the game's own frames, one
// for each tick of the add-on: what frame generation puts between them isn't in it. Frames of over a second (a load, a pause, another window) are left out.
struct Speed {
    int mode = -1, frames = 0;  // 0 story, 1 sandbox
    double all = 0, most = 0;   // milliseconds
    int by[256] = {};           // how many frames took so many milliseconds
    LONGLONG was = 0;
} g_speed;
double g_speedEvery = 300;
void speedSay() {
    Speed& s = g_speed;
    if (s.frames < 100 || s.all < g_speedEvery * 200) return;  // a fifth of the time at least
    int left = s.frames / 100, ms = 255;
    while (ms > 1 && (left -= s.by[ms]) > 0) --ms;
    size_t made[4] = {};
    for (const Thing& t : g_made) ++made[t.kind];
    logf("speed: %s, %.1f minutes: %.0f frames a second, the slowest 1 in 100 at %.0f, the longest took %.0f ms; made now: %zu props, %zu vehicles, %zu people, %zu ties", s.mode ? "sandbox" : "story",
         s.all / 60000, s.frames * 1000 / s.all, 1000. / ms, s.most, made[PROP], made[CAR], made[PERSON], made[LINK]);
}
void speedTick(bool on, bool counted) {  // each frame
    static const double per = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000. / double(f.QuadPart); }();
    Speed& s = g_speed;
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    const double ms = s.was ? double(c.QuadPart - s.was) * per : 0;
    s.was = counted ? c.QuadPart : 0;
    if (s.mode != int(on) || s.all >= g_speedEvery * 1000) {
        speedSay();
        s = Speed{};
        s.mode = on, s.was = counted ? c.QuadPart : 0;
        return;
    }
    if (!counted || ms <= 0 || ms > 1000) return;
    ++s.frames, s.all += ms, s.most = std::max(s.most, ms);
    ++s.by[std::min(255, int(ms) + 1)];  // rounded up: never faster than it was
}
