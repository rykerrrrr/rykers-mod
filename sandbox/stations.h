// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What radios and TVs play. Included by sandbox.cpp after sounds.h, inside its namespace; tv.h says which sets are on and where.
//
// The game has no command we know for its own radios and TVs away from a car, so the programmes are ours: every note is worked out from the time of day
// alone, nothing is stored or sent. Two computers on the same station therefore play the same bar of the same tune, as well as their clocks agree.
// The sixth, Ryker's Station, plays the player's own music files instead (mystation.h) and is on the dial only where there are some.
namespace stations {
constexpr int kRate = 44100, kBlock = 1024, kBlocks = 4, kSources = 4;
enum Programme { HOWL = 1, HYENA, NEON, DEN, CAMPFIRE, RYKER, kStations = RYKER, TV_PAW = 11, TV_RUN, TV_PONG, TV_TANK, TV_FIRE, TV_SPACE, TV_CARD };
const char* const kNames[] = {"Off", "Howl FM", "Hyena House", "Neon Tiger", "The 8-Bit Den", "Campfire Radio", "Ryker's Station"};
double worldTime() {  // seconds, the same on every computer whose clock is right
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return double((uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) - 116444736000000000ull) * 1e-7;
}
uint32_t mix(uint64_t x) {
    x ^= x >> 33, x *= 0xff51afd7ed558ccdull, x ^= x >> 33, x *= 0xc4ceb9fe1a85ec53ull;
    return uint32_t(x >> 32);
}
float chance(uint64_t x) { return float(mix(x) >> 8) / 16777216.f; }  // 0 to 1
float hissAt(int64_t i) { return chance(uint64_t(i) * 2654435761ull) * 2 - 1; }
float hz(float note) { return 440 * std::pow(2.f, (note - 69) / 12); }
constexpr float kTurn = 6.2831853f;
float sine(float turns) { return std::sin(kTurn * (turns - std::floor(turns))); }
float triangle(float turns) { turns += .25f; const float f = turns - std::floor(turns); return 4 * std::fabs(f - .5f) - 1; }
float square(float turns, float wide = .5f) { return turns - std::floor(turns) < wide ? .7f : -.7f; }
float saw(float turns) { turns += .5f; const float f = turns - std::floor(turns); return (2 * f - 1) * .8f; }
float near_(float left, float over) { return left < over ? left / over : 1; }  // fades out over the last moment

struct Beat {  // where the tune is at one sample
    int64_t frame, step;
    float age, len;  // seconds since this sixteenth began, and how long it is
    int64_t bar() const { return step >> 4; }
    int in() const { return int(step & 15); }
    float since(int back) const { return age + back * len; }
};
Beat beatAt(int64_t frame, double bpm) {
    const double len = 15 / bpm, at = double(frame) / kRate / len;
    Beat b;
    b.frame = frame;
    b.step = int64_t(std::floor(at));
    b.len = float(len);
    b.age = float((at - double(b.step)) * len);
    return b;
}
int back(const Beat& b, uint16_t mask) {  // how many sixteenths ago the last hit of a pattern was; bit 0 is the first one of the bar
    for (int i = 0; i < 16; ++i) if (mask >> ((b.in() - i) & 15) & 1) return i;
    return 99;
}
bool next(const Beat& b, uint16_t mask) { return mask >> ((b.in() + 1) & 15) & 1; }
float kick(const Beat& b, uint16_t mask) {
    const float a = b.since(back(b, mask));
    return a > .35f ? 0 : sine(46 * a + 5.5f * (1 - std::exp(-a * 30))) * std::exp(-a * 11) * near_(.35f - a, .02f);
}
float snare(const Beat& b, uint16_t mask, float dies = 17) {
    const float a = b.since(back(b, mask));
    return a > .3f ? 0 : (hissAt(b.frame) * .6f + sine(185 * a) * .45f) * std::exp(-a * dies);
}
float hat(const Beat& b, uint16_t mask, float dies = 60) {
    const float a = b.since(back(b, mask));
    return a > .2f ? 0 : (hissAt(b.frame) - hissAt(b.frame - 1)) * .4f * std::exp(-a * dies);
}
struct Chord { int root; bool minor; };
const Chord kWays[5][4][4] = {  // four progressions each: semitones above the key
    {{{2, true}, {7, false}, {0, false}, {9, true}}, {{0, false}, {9, true}, {5, false}, {7, false}}, {{5, false}, {4, true}, {2, true}, {7, false}}, {{9, true}, {5, false}, {0, false}, {7, false}}},
    {{{0, true}, {0, true}, {8, false}, {10, false}}, {{0, true}, {5, true}, {8, false}, {7, true}}, {{0, true}, {3, false}, {10, false}, {5, true}}, {{0, true}, {8, false}, {3, false}, {10, false}}},
    {{{0, true}, {8, false}, {3, false}, {10, false}}, {{0, true}, {10, false}, {8, false}, {10, false}}, {{8, false}, {10, false}, {0, true}, {0, true}}, {{0, true}, {3, false}, {8, false}, {7, true}}},
    {{{0, false}, {7, false}, {9, true}, {5, false}}, {{0, false}, {5, false}, {7, false}, {0, false}}, {{9, true}, {5, false}, {0, false}, {7, false}}, {{0, false}, {4, true}, {5, false}, {7, false}}},
    {{{0, false}, {5, false}, {0, false}, {7, false}}, {{9, true}, {5, false}, {0, false}, {7, false}}, {{0, false}, {9, true}, {5, false}, {7, false}}, {{2, true}, {7, false}, {0, false}, {0, false}}}};
Chord chordAt(int station, int64_t bar) { return kWays[station - 1][mix(uint64_t(bar >> 3) * 7 + station) % 4][bar & 3]; }
float tune(int station, const Beat& b, int every, float often, int key, const int* scale, int notes, float (*how)(float freq, float a, float len), int reach) {
    // A melody: the same 2 bars come back four times, then new ones. Notes may ring for `reach` steps
    const uint64_t part = uint64_t(b.bar() >> 3) * 977 + station * 131;
    auto has = [&](int64_t s) { return s % every == 0 && chance(part * 64 + uint64_t(s & 31)) < often; };
    for (int i = 0; i < reach; ++i) {
        const int64_t s = b.step - i;
        if (!has(s)) continue;
        const int walk = int(mix(part * 64 + uint64_t(s & 31) + 5000) % uint32_t(notes));
        const Chord c = chordAt(station, s >> 4);
        int n = key + scale[walk];
        if ((s & 7) == 0) {  // on the beat: a note of the chord
            const int want = (c.root + (walk % 3 == 0 ? 0 : walk % 3 == 1 ? (c.minor ? 3 : 4) : 7)) % 12;
            n += ((want - (n - key)) % 12 + 18) % 12 - 6;
        }
        const float a = b.since(i), whole = reach * b.len;
        float v = how(hz(float(n)), a, whole) * near_(whole - a, .01f);
        if (has(b.step + 1)) v *= near_(b.len - b.age, .004f);
        return v;
    }
    return 0;
}
float chords(int station, const Beat& b, int key, float (*how)(float turns), bool seventh, float attack) {  // held for a bar
    const Chord c = chordAt(station, b.bar());
    const float a = b.since(b.in()), left = 16 * b.len - a, e = std::min(1.f, a / attack) * near_(left, .05f);
    const int up[4] = {0, c.minor ? 3 : 4, 7, c.minor ? 10 : 11};
    float v = 0;
    for (int i = 0; i < (seventh ? 4 : 3); ++i) {
        int n = key + c.root + up[i];
        while (n > key + 14) n -= 12;
        v += how(hz(float(n)) * a) + how(hz(float(n)) * 1.004f * a);
    }
    return v * e * .12f;
}
const int kMajor5[] = {0, 2, 4, 7, 9, 12, 14, 16}, kMinor5[] = {0, 3, 5, 7, 10, 12, 15, 17};
float howl(int64_t f) {  // slow and soft
    const Beat b = beatAt(f, 78);
    const bool calm = (b.bar() & 15) >= 14;
    const Chord c = chordAt(HOWL, b.bar());
    const float bass = b.since(back(b, 0x0441));
    float v = chords(HOWL, b, 60, triangle, true, .12f) * .85f;
    v += triangle(hz(float(36 + c.root)) * bass) * std::exp(-bass * 2.2f) * .30f * (next(b, 0x0441) ? near_(b.len - b.age, .004f) : 1);
    v += tune(HOWL, b, 2, .42f, 72, kMajor5, 6, [](float q, float a, float) { return (sine(q * a) + .25f * sine(q * 2.01f * a) * std::exp(-a * 6)) * std::exp(-a * 3.2f) * std::min(1.f, a / .006f); }, 10) * .20f;
    if (!calm) v += kick(b, 0x0481) * .42f + snare(b, 0x1010, 14) * .16f + hat(b, 0x5555, 70) * .07f;
    return v + hissAt(f) * .004f;  // an old record
}
float hyena(int64_t f) {  // four on the floor
    const Beat b = beatAt(f, 124);
    const int64_t in = b.bar() & 15;
    const Chord c = chordAt(HYENA, b.bar());
    const float bass = b.since(back(b, 0x4444)), pump = std::min(1.f, .25f + b.since(int(b.step & 3)) * 3.2f), stab = b.since(back(b, 0x2449));
    const int third = c.minor ? 3 : 4;
    float v = 0;
    if (in < 12 || in == 15) v += kick(b, 0x1111) * .5f;
    v += saw(hz(float(33 + c.root)) * bass) * std::exp(-bass * 5) * .22f * near_(std::max(0.f, 4 * b.len - bass), .004f) * std::min(1.f, bass / .002f);
    float s = 0;
    for (int n : {57, 57 + third, 64, 69}) s += saw(hz(float(n + c.root)) * stab);
    v += s * std::min(1.f, stab / .003f) * std::exp(-stab * 8) * .07f * pump * (next(b, 0x2449) ? near_(b.len - b.age, .004f) : 1);
    if (in >= 4) v += hat(b, 0x4444, 30) * .13f + snare(b, 0x1010, 20) * .16f;
    if (in >= 8) v += tune(HYENA, b, 1, .34f, 69, kMinor5, 8, [](float q, float a, float) { return square(q * a, .3f) * std::exp(-a * 9) * std::min(1.f, a / .003f); }, 5) * .12f;
    return v;
}
float neon(int64_t f, bool onlyPads) {  // a night drive
    const Beat b = beatAt(f, 98);
    const Chord c = chordAt(NEON, b.bar());
    float v = chords(NEON, b, 57, saw, false, .5f) * .55f;
    if (onlyPads) return v + tune(NEON, b, 8, .5f, 81, kMinor5, 6, [](float q, float a, float) { return sine(q * a) * std::exp(-a * 1.1f) * std::min(1.f, a / .05f); }, 16) * .16f;
    const float bass = b.since(b.in() & 1);
    v += saw(hz(float(33 + c.root)) * bass) * std::exp(-bass * 7) * .26f * near_(2 * b.len - bass, .004f) * std::min(1.f, bass / .002f);
    const int third = c.minor ? 3 : 4, arp[8] = {0, 7, 12, 12 + third, 19, 12 + third, 12, 7};
    v += square(hz(float(57 + c.root + arp[b.in() & 7])) * b.age, .4f) * std::exp(-b.age * 12) * .10f * near_(b.len - b.age, .004f);
    v += kick(b, 0x0101) * .45f + snare(b, 0x1010, 9) * .22f + hat(b, 0x5555) * .07f;
    if ((b.bar() & 15) >= 8) v += tune(NEON, b, 2, .5f, 69, kMinor5, 8, [](float q, float a, float) { return (saw(q * a) + saw(q * 1.006f * a)) * .5f * std::exp(-a * 2.4f) * std::min(1.f, a / .01f); }, 8) * .13f;
    return v;
}
float den(int64_t f) {  // an old game
    const Beat b = beatAt(f, 146);
    const Chord c = chordAt(DEN, b.bar());
    const int third = c.minor ? 3 : 4, fast[3] = {0, third, 7};
    const float bass = b.since(b.in() & 1);
    float v = triangle(hz(float(36 + c.root + (b.in() & 2 ? 12 : 0))) * bass) * .30f * near_(2 * b.len - bass, .004f) * std::min(1.f, bass / .002f);
    v += square(hz(float(60 + c.root + fast[int(b.age * 50) % 3])) * b.age, .125f) * .07f * near_(b.len - b.age, .003f);
    v += tune(DEN, b, 1, .52f, 72, kMajor5, 8, [](float q, float a, float) { return square(q * a, .25f) * std::max(0.f, 1 - a * 3.5f) * std::min(1.f, a / .002f); }, 4) * .17f;
    return v + snare(b, 0x1010, 30) * .15f + hat(b, 0xFFFF, 110) * .05f + kick(b, 0x0501) * .3f;
}
float crackle(int64_t f) {  // now and then a snap
    const int64_t slot = f / 2205;
    const float a = float(f % 2205) / kRate, p = chance(uint64_t(slot) * 31 + 9);
    const float snap = p < .28f ? hissAt(f) * std::exp(-a * (300 + 900 * chance(uint64_t(slot) * 17))) * (.2f + .8f * chance(uint64_t(slot) * 13)) : 0;
    float low = 0;
    for (int i = 0; i < 24; ++i) low += hissAt(f - i);
    return snap * .35f + low * .010f * (.7f + .3f * sine(float(double(f % (kRate * 60)) / kRate * .4)));
}
float camp(int64_t f) {  // a plucked string by the fire
    const Beat b = beatAt(f, 84);
    const int up[8] = {0, 7, 12, 16, 19, 16, 12, 7};  // 16: the third, one lower in a minor chord
    auto pluck = [](float q, float a) { return (triangle(q * a) + .4f * sine(q * 2 * a) * std::exp(-a * 5) + .2f * sine(q * 3 * a) * std::exp(-a * 9)) * std::exp(-a * 2.8f) * std::min(1.f, a / .002f); };
    float v = 0;
    for (int i = 0; i < 4; ++i) {  // four strings still ring
        const int64_t s = (b.step >> 1) - i;
        const Chord was = chordAt(CAMPFIRE, s >> 3);
        const float a = float(b.step & 1) * b.len + b.age + i * 2 * b.len;
        v += pluck(hz(float(45 + was.root + up[s & 7] - (up[s & 7] == 16 && was.minor))), a) * .16f * near_(8 * b.len - a, .03f);
    }
    v += tune(CAMPFIRE, b, 2, .33f, 69, kMajor5, 7, [](float q, float a, float) { return (triangle(q * a) + .3f * sine(q * 2 * a)) * std::exp(-a * 2.6f) * std::min(1.f, a / .004f); }, 12) * .16f;
    return v + crackle(f) * .35f;
}
// ---- What goes with the pictures (tv.h draws them after the same clock) ----
constexpr float kPongX = .42f, kPongY = .31f;  // how often the ball crosses in a second
float pong(int64_t f) {
    const double t = double(f) / kRate;
    auto hit = [&](double speed, float tone, float loud) {
        const double at = t * speed * 2;
        const float a = float((at - std::floor(at)) / (speed * 2));
        return a < .07f ? square(tone * a) * loud * near_(.07f - a, .005f) : 0.f;
    };
    return hit(kPongX, 460, .20f) + hit(kPongY, 230, .12f);
}
float tank(int64_t f) {
    const int64_t slot = f / 11025;
    float v = 0;
    for (int i = 0; i < 2; ++i) {
        const uint64_t s = uint64_t(slot - i);
        if (chance(s * 7 + 3) > .55f) continue;
        const float a = float(f - (slot - i) * 11025) / kRate - .12f * chance(s * 11), q = 300 + 500 * chance(s * 5);
        if (a > 0) v += sine(q * a + q * 2.2f * a * a) * std::exp(-a * 22) * std::min(1.f, a / .004f) * .22f;
    }
    float low = 0;
    for (int i = 0; i < 30; ++i) low += hissAt(f - i);
    return v + low * .006f;
}
float sample(int what, int64_t f) {
    switch (what) {
        case HOWL: return howl(f);
        case HYENA: return hyena(f);
        case NEON: return neon(f, false);
        case DEN: case TV_RUN: return den(f);
        case CAMPFIRE: return camp(f);
        case TV_PAW: return howl(f);
        case TV_PONG: return pong(f);
        case TV_TANK: return tank(f);
        case TV_FIRE: return crackle(f) * 1.6f;
        case TV_SPACE: return neon(f, true);
        case TV_CARD: return sine(float(f % 44100) / 44100 * 440) * .06f;
    }
    return 0;
}

// ---- Playing ----
struct Source { int what = 0; float left = 0, right = 0, dull = 0; };  // dull: 0 clear, towards 1 behind a wall
std::mutex g_lock;
Source g_want[kSources];
#ifndef STATIONS_ONLY
std::atomic<ULONGLONG> g_wantAt{0};
void wanted(Source (&to)[kSources]) {  // nothing once no frame has said so for a while: a loading screen, the spawn menu's key turned off, the game standing still
    const ULONGLONG at = g_wantAt;
    if (GetTickCount64() - at > 500) return;
    std::lock_guard<std::mutex> l(g_lock);
    std::copy(std::begin(g_want), std::end(g_want), std::begin(to));
}
#include "mystation.h"
Worker g_thread;
std::atomic<bool> g_run{false};
void want(const Source (&s)[kSources]) {
    g_wantAt = GetTickCount64();
    std::lock_guard<std::mutex> l(g_lock);
    std::copy(std::begin(s), std::end(s), std::begin(g_want));
}
#endif
struct Mixer {
    Source is[kSources];
    float low[kSources] = {}, low2[kSources] = {};
    void block(int64_t from, int16_t* out, const Source (&wants)[kSources]) {
        Source to[kSources];
        keepPlaces(wants, to);
        float l[kBlock] = {}, r[kBlock] = {}, one[kBlock], two[kBlock];
        for (int k = 0; k < kSources; ++k) {
            Source& s = is[k];
            Source want = to[k];
            if (s.what != want.what) {  // first this one goes, the other comes with the next block
                want.what = s.what;
                want.left = want.right = 0;
            }
            if (s.what && (s.left + s.right + want.left + want.right) > .0005f) {
                const bool files = s.what == RYKER;  // the only one in stereo
#ifndef STATIONS_ONLY
                if (files) own::fetch(from, one, two);
#endif
                if (!files) for (int i = 0; i < kBlock; ++i) one[i] = sample(s.what, from + i);
                const float keep = within01(want.dull) * .93f;
                for (int i = 0; i < kBlock; ++i) {
                    const float p = float(i) / kBlock;
                    low[k] += (one[i] - low[k]) * (1 - keep);
                    if (files) low2[k] += (two[i] - low2[k]) * (1 - keep);
                    l[i] += low[k] * (s.left + (want.left - s.left) * p);
                    r[i] += (files ? low2[k] : low[k]) * (s.right + (want.right - s.right) * p);
                }
            }
            s.left = want.left, s.right = want.right;
            if (s.what != to[k].what) s.what = to[k].what, low[k] = low2[k] = 0;
        }
        for (int i = 0; i < kBlock; ++i) {
            auto hold = [](float v) { return int16_t(std::tanh(v) * 30000); };
            out[i * 2] = hold(l[i]), out[i * 2 + 1] = hold(r[i]);
        }
    }
    void keepPlaces(const Source (&wants)[kSources], Source (&to)[kSources]) const {  // they come sorted by distance: what plays already stays in its place, or it would dip each time another one is nearer
        bool used[kSources] = {}, done[kSources] = {};
        for (int way = 0; way < 3; ++way)  // the same programme, then a free place, then any
            for (int i = 0; i < kSources; ++i)
                for (int k = 0; k < kSources && wants[i].what && !done[i]; ++k)
                    if (!used[k] && (way == 2 || is[k].what == (way ? 0 : wants[i].what))) to[k] = wants[i], used[k] = done[i] = true;
    }
    static float within01(float v) { return std::max(0.f, std::min(1.f, v)); }
};
#ifndef STATIONS_ONLY
void loop() {
    HWAVEOUT h = nullptr;
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, DWORD(kRate), DWORD(kRate) * 4, 4, 16, 0};
    static int16_t data[kBlocks][kBlock * 2];
    static WAVEHDR head[kBlocks];
    Mixer m;
    int64_t at = 0;
    int quiet = 0;
    while (g_run) {
        Source to[kSources];
        wanted(to);
        bool any = false;
        for (int k = 0; k < kSources; ++k) any |= to[k].what || m.is[k].what;
        quiet = any ? 0 : quiet + 1;
        if (!any && (!h || quiet < 40)) { Sleep(25); continue; }
        if (!any) {  // nothing on for a while: let Windows have it back
            waveOutReset(h);
            for (WAVEHDR& w : head) if (w.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &w, sizeof w);
            waveOutClose(h);
            h = nullptr;
            continue;
        }
        if (!h) {
            if (waveOutOpen(&h, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { h = nullptr; Sleep(2000); continue; }
            for (int i = 0; i < kBlocks; ++i) {
                head[i] = WAVEHDR{};
                head[i].lpData = reinterpret_cast<LPSTR>(data[i]);
                head[i].dwBufferLength = sizeof data[i];
                waveOutPrepareHeader(h, &head[i], sizeof head[i]);
                head[i].dwFlags |= WHDR_DONE;
            }
            at = 0;
        }
        bool wrote = false;
        for (int i = 0; i < kBlocks; ++i) {
            if (!(head[i].dwFlags & WHDR_DONE)) continue;
            const int64_t is = int64_t(worldTime() * kRate);
            if (std::llabs(is - at) > kRate / 5) at = is;  // the clock was put right, or we were held up
            m.block(at, data[i], to);
            at += kBlock;
            head[i].dwFlags &= ~DWORD(WHDR_DONE);
            if (waveOutWrite(h, &head[i], sizeof head[i]) != MMSYSERR_NOERROR) {  // the headphones were pulled out, say
                waveOutReset(h);
                for (WAVEHDR& w : head) if (w.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &w, sizeof w);
                waveOutClose(h);
                h = nullptr;
                Sleep(500);
                break;
            }
            wrote = true;
            break;
        }
        if (!wrote) Sleep(5);
    }
    if (!h) return;
    waveOutReset(h);
    for (WAVEHDR& w : head) if (w.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &w, sizeof w);
    waveOutClose(h);
}
void start() {
    if (g_thread.joinable()) return;
    g_run = true;
    g_thread = Worker(loop);
}
void stop() {
    g_run = false;
    if (g_thread.joinable()) g_thread.join();
    own::end();
}
#endif
}  // namespace stations
