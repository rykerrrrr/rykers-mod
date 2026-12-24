// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The small sounds of the menu and the tools. Included by sandbox.cpp.
//
// All of them are worked out here from sines and noise when the add-on starts; no recording and nobody else's sound is in it. The menu's own are one family:
// a knuckle on wood, low, soft and over in a tenth of a second, a little different by what happened. Up: something came. Down: something went. Twice low: no.
// Those of the races (from COUNT on) are signals and may be heard. Windows mixes them in; they follow the game's volume in Windows' mixer, and the
// Options tab has an off switch and a volume (seen.h).
namespace sounds {
enum Sound { CLICK, DRIP, DRIP2, DRIP3, DRIP4, BLIP, BUZZ, ZAP, CHIRP, COUNT, GO, CHECK, FANFARE, PICK, READY, WHOOSH, THROW, OUCH, HORN, BOLT, kSounds };  // the last four: races
constexpr int kRate = 44100;
using Wave = std::vector<int16_t>;
struct Maker {
    std::vector<float> v;
    uint32_t seed = 12345;
    explicit Maker(float seconds) : v(size_t(seconds * kRate)) {}
    float noise() { seed = seed * 1664525 + 1013904223; return float(int32_t(seed)) / 2147483648.f; }
    // A tone from `from` to `to` Hz that dies away; square: 0 a pure one, 1 a hard one.
    void tone(float at, float lasts, float from, float to, float loud, float dies, float square = 0) {
        double turn = 0;
        for (size_t i = size_t(at * kRate), n = 0; i < v.size() && n < size_t(lasts * kRate); ++i, ++n) {
            const float t = float(n) / kRate, part = t / lasts;
            turn += 6.283185307 * from * std::pow(to / from, part) / kRate;
            const float s = float(std::sin(turn)), hard = s > 0 ? .6f : -.6f;
            const float edge = std::min(1.f, std::min(t / .0012f, (lasts - t) / .004f));  // no crackle at its ends
            v[i] += (s + (hard - s) * square) * loud * std::exp(-t * dies) * edge;
        }
    }
    void hiss(float at, float loud, float dies, float soft) {  // soft: 0 bright to nearly 1 dull
        float low = 0;
        for (size_t i = size_t(at * kRate), n = 0; i < v.size(); ++i, ++n) {
            low += (noise() - low) * (1 - soft);
            v[i] += low * loud * std::exp(-float(n) / kRate * dies);
        }
    }
    void knock(float at, float hz, float loud, float dies) {  // wood: a low tone that sinks a little, its second one above it gone at once, and hardly any noise
        double turn = 0;
        float low = 0;
        for (size_t i = size_t(at * kRate), n = 0; i < v.size(); ++i, ++n) {
            const float t = float(n) / kRate, now = std::exp(-t * dies);
            turn += 6.283185307 * hz * (1 + .22f * std::exp(-t * 160)) / kRate;
            low += (noise() - low) * .16f;
            const float in = std::min(1.f, t / .0025f);  // no hard edge
            v[i] += in * loud * (float(std::sin(turn)) * now + .24f * float(std::sin(turn * 2.76)) * std::exp(-t * dies * 3.2f) + .30f * low * std::exp(-t * 420));
        }
    }
    void room(float after, float part) {  // a little echo
        const size_t d = size_t(after * kRate);
        for (size_t i = d; i < v.size(); ++i) v[i] += v[i - d] * part;
    }
    Wave done() const {
        Wave w(v.size());
        const size_t fade = std::min(v.size(), size_t(kRate / 100));
        for (size_t i = 0; i < w.size(); ++i) {
            const float end = i + fade > w.size() ? float(w.size() - i) / fade : 1;
            w[i] = int16_t(std::max(-1.f, std::min(1.f, v[i] * end)) * 32000);
        }
        return w;
    }
};
Wave came(float hz) {  // something is there, or a hint: two knocks up, the second hardly heard
    Maker m(.11f);
    m.knock(0, hz, .115f, 62);
    m.knock(.038f, hz * 1.335f, .070f, 74);
    return m.done();
}
Wave make(int which) {
    switch (which) {
        case CLICK: { Maker m(.045f); m.knock(0, 410, .105f, 130); return m.done(); }
        case DRIP: return came(392);
        case DRIP2: return came(415);
        case DRIP3: return came(370);
        case DRIP4: return came(440);
        case BLIP: { Maker m(.12f); m.knock(0, 494, .10f, 72); m.knock(.040f, 349, .095f, 62); return m.done(); }  // undo: down
        case BUZZ: { Maker m(.15f); m.knock(0, 196, .17f, 48); m.knock(.066f, 175, .16f, 44); return m.done(); }  // no
        case ZAP: { Maker m(.11f); m.hiss(0, .085f, 62, .80f); m.knock(0, 294, .11f, 58); return m.done(); }  // the tool gun
        case CHIRP: { Maker m(.16f); m.knock(0, 392, .085f, 70); m.knock(.034f, 494, .080f, 70); m.knock(.068f, 587, .075f, 66); return m.done(); }  // let go
        case COUNT: { Maker m(.2f); m.tone(0, .14f, 880, 880, .22f, 6, .2f); return m.done(); }
        case GO: { Maker m(.6f); m.tone(0, .5f, 1320, 1320, .24f, 3, .2f); m.tone(0, .5f, 1760, 1760, .08f, 4); return m.done(); }
        case CHECK: { Maker m(.24f); m.tone(0, .07f, 1320, 1320, .17f, 14); m.tone(.07f, .13f, 1980, 1980, .17f, 12); return m.done(); }
        case PICK: { Maker m(.22f); m.tone(0, .05f, 990, 1480, .16f, 10); m.tone(.05f, .05f, 1320, 1980, .16f, 10); m.tone(.1f, .08f, 1760, 2640, .14f, 12); return m.done(); }
        case READY: { Maker m(.3f); m.tone(0, .08f, 1047, 1047, .17f, 8, .3f); m.tone(.09f, .16f, 1568, 1568, .17f, 8, .3f); return m.done(); }
        case WHOOSH: { Maker m(.5f); m.hiss(0, .3f, 7, .75f); m.tone(0, .4f, 180, 620, .12f, 5, .3f); return m.done(); }
        case THROW: { Maker m(.22f); m.hiss(0, .2f, 22, .5f); m.tone(0, .14f, 700, 260, .14f, 14); return m.done(); }
        case OUCH: { Maker m(.5f); m.tone(0, .4f, 520, 110, .22f, 6, .5f); m.hiss(0, .12f, 30, .6f); return m.done(); }
        case HORN: { Maker m(.5f); m.tone(0, .42f, 330, 330, .16f, 2, .7f); m.tone(0, .42f, 415, 415, .14f, 2, .7f); return m.done(); }
        case BOLT: { Maker m(.6f); m.hiss(0, .4f, 12, .2f); m.tone(0, .3f, 2400, 90, .2f, 9, .6f); m.room(.05f, .3f); return m.done(); }
        case FANFARE: { Maker m(.8f); m.tone(0, .12f, 784, 784, .18f, 6, .25f); m.tone(.13f, .12f, 988, 988, .18f, 6, .25f); m.tone(.26f, .12f, 1175, 1175, .18f, 6, .25f); m.tone(.39f, .38f, 1568, 1568, .2f, 4, .25f); m.room(.06f, .2f); return m.done(); }
    }
    return {};
}

#ifndef SOUNDS_ONLY  // test\sounds.cpp measures them and writes them to files
bool g_on = true;
int g_loud = 75;  // percent: 25, 50, 75 or 100
ULONGLONG g_lastAt = 0;
struct Voice { HWAVEOUT h = nullptr; WAVEHDR head{}; Wave now; };  // now: what it plays, as loud as it was asked for then
Voice g_voices[6];
Wave g_waves[kSounds];
Worker g_opener;
std::atomic<bool> g_ready{false};
int g_played[kSounds];
void start() {  // opening Windows' sound takes a moment: not on the game's time
    if (g_opener.joinable()) return;
    g_opener = Worker([] {
        for (int i = 0; i < kSounds; ++i) g_waves[i] = make(i);
        WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, kRate, kRate * 2, 2, 16, 0};
        for (Voice& v : g_voices)
            if (waveOutOpen(&v.h, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) v.h = nullptr;
        g_ready = true;
    });
}
void stop() {
    if (g_opener.joinable()) g_opener.join();
    g_ready = false;
    for (Voice& v : g_voices) {
        if (!v.h) continue;
        waveOutReset(v.h);
        if (v.head.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(v.h, &v.head, sizeof v.head);
        waveOutClose(v.h);
        v = Voice{};
    }
}
void play(Sound s) {
    if (!g_on || !g_ready) return;
    const ULONGLONG t = GetTickCount64();
    static int last = -1;
    if (s == DRIP) s = Sound(DRIP + int(t / 7 % 4));
    if (s == last && t - g_lastAt < 40) return;
    last = s;
    g_lastAt = t;
    ++g_played[s];
    const Wave& w = g_waves[s];
    for (Voice& v : g_voices) {
        if (!v.h || ((v.head.dwFlags & WHDR_PREPARED) && !(v.head.dwFlags & WHDR_DONE))) continue;
        if (v.head.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(v.h, &v.head, sizeof v.head);
        v.head = WAVEHDR{};
        v.now = w;
        for (int16_t& i : v.now) i = int16_t(i * g_loud / 100);
        v.head.lpData = reinterpret_cast<LPSTR>(v.now.data());
        v.head.dwBufferLength = DWORD(v.now.size() * 2);
        if (waveOutPrepareHeader(v.h, &v.head, sizeof v.head) == MMSYSERR_NOERROR && waveOutWrite(v.h, &v.head, sizeof v.head) != MMSYSERR_NOERROR) {
            waveOutUnprepareHeader(v.h, &v.head, sizeof v.head);
            v.head = WAVEHDR{};
        }
        return;
    }
}
void forWords(const char* s) {  // a message: what it says decides
    const std::string m = s;
    auto has = [&](std::initializer_list<const char*> any) {
        for (const char* a : any) if (m.find(a) != std::string::npos) return true;
        return false;
    };
    if (has({"wouldn't", "couldn't", "can't", "didn't", "Nothing to", "nothing to", "first", "First", "busy", "already", "only they", "isn't", "doesn't", "at most", "too far gone"})) return play(BUZZ);
    if (has({"Removed", "Undone", "are gone", "is gone"})) return play(BLIP);
    if (has({"Let go of"})) return play(CHIRP);
    if (GetTickCount64() - g_lastAt > 150) play(DRIP);
}
#endif
}  // namespace sounds
