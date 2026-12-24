// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A map's own sounds in the game: ambient ones, doors, soundscapes. Included by mapents.h, inside namespace maplife. mapmix.h mixes; here its blocks go to Windows
// (waveOut, as the radios of stations.h), so the volume is the game's in Windows' own mixer, times Map Sounds. The files are the ones the converter made from the
// player's own games, in <mesh folder>\sounds. GTA's own audio is never played nor read here. No wall is in the way of a sound yet.
namespace noise {
constexpr int kBlocks = 5, kScape = 1 << 20;  // owners from kScape on: a soundscape's
mmix::Mixer g_mix;
Worker g_thread;  // worker.h
std::atomic<bool> g_run{false}, g_front{true};
std::atomic<ULONGLONG> g_moved{0};  // when the game's own clock last went on
std::atomic<int> g_volume{70}, g_mapVolume{-1};  // the second: what this map's .env.txt says, never saved as yours
mmix::Book g_book;
std::wstring g_dir;
std::set<int> g_owners;  // entities that sound now
std::set<std::string> g_missing;
std::vector<mmix::Playing> g_randoms;
int g_scapeNo = 0, g_scapeEnt = -1, g_timer = 0;
double g_time = 0;
uint32_t g_dice = 2463534242u;
float dice(float lo, float hi) { g_dice ^= g_dice << 13, g_dice ^= g_dice >> 17, g_dice ^= g_dice << 5; return lo + (hi - lo) * float(g_dice % 10000) / 9999; }

void loop() {
    HWAVEOUT h = nullptr;
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, mmix::kRate, mmix::kRate * 4, 4, 16, 0};
    static int16_t data[kBlocks][mmix::kBlock * 2];
    static WAVEHDR head[kBlocks];
    const auto shut = [&] {
        waveOutReset(h);
        for (WAVEHDR& w : head) if (w.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(h, &w, sizeof w);
        waveOutClose(h), h = nullptr;
    };
    int quiet = 0;
    while (g_run) {
        g_mix.hold = GetTickCount64() - g_moved > 250;  // the game is paused, or hangs
        g_mix.master = g_front ? (g_mapVolume >= 0 ? g_mapVolume : g_volume) / 100.f : 0;
        if (!h) {
            if (!g_mix.playing()) { Sleep(30); continue; }
            if (waveOutOpen(&h, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) { h = nullptr; for (int i = 0; i < 40 && g_run; ++i) Sleep(50); continue; }
            for (int i = 0; i < kBlocks; ++i) {
                head[i] = WAVEHDR{};
                head[i].lpData = reinterpret_cast<LPSTR>(data[i]), head[i].dwBufferLength = sizeof data[i];
                waveOutPrepareHeader(h, &head[i], sizeof head[i]);
                head[i].dwFlags |= WHDR_DONE;
            }
            quiet = 0;
        }
        bool wrote = false;
        for (int i = 0; i < kBlocks && !wrote; ++i) {
            if (!(head[i].dwFlags & WHDR_DONE)) continue;
            quiet = g_mix.block(data[i]) ? 0 : quiet + 1;
            head[i].dwFlags &= ~DWORD(WHDR_DONE);
            if (waveOutWrite(h, &head[i], sizeof head[i]) != MMSYSERR_NOERROR) { shut(); for (int i = 0; i < 10 && g_run; ++i) Sleep(50); break; }  // the headphones were pulled out, say
            wrote = true;
        }
        if (h && quiet > 80) { shut(); continue; }  // nothing on for 2 s: Windows gets it back
        if (!wrote) Sleep(4);
    }
    if (h) shut();
}
void start() {
    if (g_thread.joinable()) return;
    g_moved = GetTickCount64(), g_run = true, g_thread = Worker(loop);
}
void off() {
    g_run = false;
    if (g_thread.joinable()) g_thread.join();
    g_mix.clear(), g_owners.clear(), g_randoms.clear(), g_missing.clear(), g_book = mmix::Book{}, g_scapeEnt = -1, g_mapVolume = -1;
}
std::wstring pathOf(const std::string& n) { return g_dir + L"\\" + hl2core::widen(n); }
void one(int owner, const mmix::Sound& s, bool loops, float loud, float pitch, const mcore::V& at, bool everywhere, float far_, float fadeIn = 0) {
    if (s.files.empty()) return;
    start();
    const std::string& f = s.files[size_t(dice(0, float(s.files.size()) - .001f))];
    g_mix.play(owner, pathOf(f), loops, dice(s.vol[0], s.vol[1]) * loud, dice(s.pitch[0], s.pitch[1]) * pitch, at, everywhere, s.full, far_ > 0 ? far_ : s.far_, fadeIn);
}
void play(mlife::World& w, int i, const std::string& name, bool ambient) {  // a thing's: ambient by its own rules, else a door's or a button's
    const mmix::Sound* s = g_book.find(name);
    if (!s) {
        if (g_missing.size() < 100 && g_missing.insert(lower(name)).second && g_missing.size() <= 5) logf("map life: a sound of the map isn't in its list (%zu so far)", g_missing.size());
        return;
    }
    const mlife::Ent& x = w.e[size_t(i)];
    if (!ambient) return one(i, *s, false, 1, 1, w.posOf(i), mmix::heardAll(*s), 0);
    int from = i;
    std::vector<int> v;
    w.find(lower(x.str("sourceentityname")), mlife::kNobody, i, &v);
    if (!v.empty() && v[0] >= 0) from = v[0];
    g_mix.stopOwner(i);
    const float pitch = x.num("pitch", 100) / 100;
    one(i, *s, s->loop && !(x.flags & 32), within(x.num("health", 10) / 10, 0, 1), pitch > 0 ? pitch : 1, w.posOf(from), (x.flags & 1) != 0 || mmix::heardAll(*s), x.num("radius") * mlife::kInch);
    if (g_owners.size() < 512) g_owners.insert(i);
}
void motor(mlife::World& w, int i, const std::string& name) {  // a machine's own hum, till it stops: at the pitch the machine says, not its script
    if (const mmix::Sound* s = g_book.find(name)) one(i, *s, true, 1, 2 / std::max(.2f, s->pitch[0] + s->pitch[1]), w.posOf(i), false, 0);
}
mcore::V placeOf(mlife::World& w, int n) {  // a soundscape's position number: the thing its entity names
    std::vector<int> v;
    if (g_scapeEnt >= 0 && n >= 0) w.find(lower(w.e[size_t(g_scapeEnt)].str(("position" + std::to_string(n)).c_str())), mlife::kNobody, mlife::kNobody, &v);
    return !v.empty() && v[0] >= 0 ? w.posOf(v[0]) : g_scapeEnt >= 0 ? w.posOf(g_scapeEnt) : w.you.eye;
}
void scape(mlife::World& w, int i) {  // the old one goes and the new one comes, 1 s
    if (i >= 0 && w.e[size_t(i)].c == mlife::C_SCAPE_PROXY) {
        std::vector<int> v;
        w.find(lower(w.e[size_t(i)].str("mainsoundscapename")), mlife::kNobody, mlife::kNobody, &v);
        if (v.empty() || v[0] < 0) return;
        i = v[0];
    }
    if (i == g_scapeEnt) return;
    g_mix.stopOwner(kScape + g_scapeNo, 1);
    g_scapeEnt = i, g_scapeNo = (g_scapeNo + 1) % 1024, g_randoms.clear();
    if (i < 0) return;
    std::vector<mmix::Playing> loops;
    mmix::gather(g_book, w.e[size_t(i)].str("soundscape"), 1, &loops, &g_randoms);
    for (const mmix::Playing& p : loops) one(kScape + g_scapeNo, p.p.s, true, p.loud, 1, placeOf(w, p.p.place), p.p.place < 0, 0, 1);
    for (mmix::Playing& p : g_randoms) p.next = g_time + dice(p.p.every[0], p.p.every[1]);
}
void hear(const mcore::V& ear, const mcore::V& right, ULONGLONG t) {  // mapsteps.h too: footsteps need no Map Life
    const int now_ = MISC::GET_GAME_TIMER();
    if (now_ != g_timer) g_timer = now_, g_moved = t;
    g_front = gameInFront();
    g_mix.listen({ear, right});
}
void tick(mlife::World& w, const mcore::V& ear, const mcore::V& right, float dt, ULONGLONG t) {
    hear(ear, right, t);
    g_time += dt;
    for (auto it = g_owners.begin(); it != g_owners.end();) {
        if (!w.e[size_t(*it)].on) { it = g_owners.erase(it); continue; }
        if (w.e[size_t(*it)].parent >= 0) g_mix.move(*it, w.posOf(*it));
        ++it;
    }
    for (mmix::Playing& p : g_randoms) {
        if (g_time < p.next || p.p.every[1] <= 0) continue;
        p.next = g_time + std::max(.1f, dice(p.p.every[0], p.p.every[1]));
        const float a = dice(0, 6.2831853f), r = dice(4, 14);
        one(kScape + g_scapeNo, p.p.s, false, p.loud, 1, p.p.anywhere ? ear + mcore::v3(std::cos(a) * r, std::sin(a) * r, 1) : placeOf(w, p.p.place), p.p.place < 0 && !p.p.anywhere, 0);
    }
}
}  // namespace noise
