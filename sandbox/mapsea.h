// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The real sea under a map: not heard while you stand on the map, heard again once you're in the water. Included by mapents.h, inside namespace maplife.
//
// PROVEN on build 1.0.2.1, by reading the program and the running game: the open sea is one sound without a place. Its loudness is a curve over the ear's
// height above the water, in the game's audio data: 0 dB at 0 m, -8 dB at 25 m, silent from 100 m. No command reaches it, so the curve's few numbers are
// written in memory, on this build only, only where they are exactly the game's own, and put back the moment you leave. No file is touched.
// Close to the water (your feet under 3 m: a boat's deck, a beach of a map whose own sea is this one) it is heard as far as 6 m up, so that it doesn't begin with a jump.
// Rykers\maplife.txt, sea= (read again every second): 0 left alone, 1 not heard, 2 heard only up to 6 m above the water,
// 3 as 1 and flat waves, 4 as 1 and the game's five ambience zones over this sea off. 3 and 4 are for the case that 1 isn't enough.
namespace sea {
struct Code { const char* name; uint32_t rva; uint8_t n, is[17]; };
const Code kCode[] = {
    {"the sea's sound", 0x1152320, 12, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x88, 0x05, 0x00, 0x00}},
    {"its height", 0x115240D, 12, {0xC5, 0xFA, 0x10, 0x44, 0x24, 0x58, 0xC5, 0xFA, 0x5C, 0x74, 0x24, 0x4C}},
    {"its curves", 0x11524FB, 7, {0x48, 0x8B, 0x05, 0x46, 0x13, 0x8A, 0x09}},
    {"its curve's name", 0x1152533, 7, {0x41, 0x81, 0xFB, 0x02, 0x5F, 0x6E, 0x58}},
    {"its curve's use", 0x11526CA, 16, {0x48, 0x8D, 0x8C, 0x24, 0xC0, 0x00, 0x00, 0x00, 0xC5, 0xF8, 0x28, 0xCE, 0xC5, 0xF8, 0x28, 0xF8}},
    {"the curves' data", 0x4F86E60, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xCF, 0xB9, 0x08, 0x00, 0x00, 0x00, 0x48, 0x89, 0xD6}},
    {"a curve's place", 0x4DD33C4, 17, {0x4C, 0x01, 0xC0, 0x81, 0xE2, 0xFF, 0xFF, 0xFF, 0x00, 0x3B, 0x50, 0x18, 0x73, 0xC6, 0x89, 0xD2, 0x48}},
    {"audio data", 0x4DDB100, 15, {0x48, 0x63, 0xC1, 0x48, 0x8D, 0x15, 0x96, 0x32, 0x87, 0x02, 0x48, 0x8B, 0x04, 0xC2, 0xC3}},
};
constexpr uint32_t kCurves = 0xA9F3848, kData = 0x764E3A0 + 8 * 8, kLoudByHeight = 0x586E5F02;
constexpr uint32_t kHead[] = {0x42C80000, 2, 0}, kTail[] = {0, 1};  // the range's end (100 m), points, the first one's metres; the last one's loudness, bends
struct Curve { uint32_t loud, metres, bendAt, bendLoud; };  // floats as they lie there: +18h, +1Ch, +28h, +2Ch
constexpr Curve kGame = {0x3F800000, 0x42C80000, 0x41BE0000, 0x3DBA69DC}, kQuiet = {0, 0x42C80000, 0x41BE0000, 0}, kNear = {0x3F800000, 0x40C00000, 0x3FB33333, 0x3DBA69DC};
constexpr int kZones[] = {int(0xE768B7C9), int(0xD9269B45), int(0x4A95FE22), int(0x136B90AA), int(0xC1BE7B99)};  // their boxes cover the maps' sea (GUESS: how a box is read)
const char* const kSays[] = {"left alone", "not heard", "heard up to 6 m above it", "not heard, waves flat", "not heard, ambience zones off"};
int g_way = 1, g_said = -1;
enum { GAME, QUIET, NEAR_ };  // the curves
int g_want = -1;
bool g_add = false, g_calm = false, g_zones = false, g_ok = true;  // g_add: the player's file has no sea= yet
enum { HIGH, LOW, WET } g_where = HIGH;
ULONGLONG g_lookAt = 0, g_wetAt = 0, g_dryAt = 0, g_tryAt = 0;
FILETIME g_time{};
std::atomic<ULONGLONG> g_beat{0};
std::atomic<int> g_set{GAME};  // what lies there because of us
std::mutex g_lock;
HANDLE g_watch = nullptr;
const char* g_why = "";

bool get(uint64_t p, void* to, size_t n) {
    SIZE_T got = 0;
    return p >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(p), to, n, &got) && got == n;
}
bool codeOk() {
    static int ok = 0;
    if (ok) return ok > 0;
    ok = -1;
    if (!usable()) return g_why = "another build", false;
    for (const Code& c : kCode) if (!same(c.rva, c.is, c.n)) return g_why = c.name, false;
    return ok = 1, true;
}
uint64_t curve() {  // found anew each time, as the game does: its audio data may move
    uint64_t set = 0, m = 0, parts = 0, data = 0;
    uint32_t n = 0, ref = ~0u, size = 0, e[2];
    uint16_t many = 0;
    uint8_t loaded = 0;
    if (!codeOk()) return 0;
    g_why = "the audio data isn't as read";
    if (!get(g_base + kCurves, &set, 8) || !get(set + 8, &n, 4) || n > 64) return 0;
    for (uint32_t i = 0; i < n && ref == ~0u; ++i) if (get(set + 12 + 8 * i, e, 8) && e[0] == kLoudByHeight) ref = e[1];
    if (ref > 0xFFFFFFFDu || !get(g_base + kData, &m, 8) || !get(m + 0x60, &many, 2) || !get(m + 0x58, &parts, 8) || ref >> 24 >= many) return 0;
    const uint64_t head = parts + (ref >> 24) * 0xF8, at = ref & 0xFFFFFF;
    if (!get(head + 0xF1, &loaded, 1) || loaded != 1 || !get(head + 0x18, &size, 4) || at + 0x30 > size || !get(head + 0x10, &data, 8) || (data + at) % 4) return 0;
    return data + at;
}
bool is(const uint32_t* w, const Curve& c) { return w[6] == c.loud && w[7] == c.metres && w[10] == c.bendAt && w[11] == c.bendLoud; }
bool put(uint64_t at, const Curve& c) {  // the game may let the data go at any moment (a load)
    const auto one = [&](int i, uint32_t v) { InterlockedExchange(reinterpret_cast<volatile LONG*>(at + 4 * i), LONG(v)); };
    __try { one(6, c.loud), one(7, c.metres), one(10, c.bendAt), one(11, c.bendLoud); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return true;
}
bool sound(int which) {
    std::lock_guard<std::mutex> hold(g_lock);
    const uint64_t at = curve();
    uint32_t w[12];
    if (!at || !get(at, w, sizeof w)) return false;
    g_why = "the curve isn't the game's";
    if (uint8_t(w[0]) != 0x11 || memcmp(w + 3, kHead, sizeof kHead) || memcmp(w + 8, kTail, sizeof kTail)) return false;
    const Curve& want = which == GAME ? kGame : which == NEAR_ ? kNear : kQuiet;
    if (is(w, want)) return g_set = which, true;
    if (!is(w, kGame) && !is(w, kQuiet) && !is(w, kNear)) return false;  // neither the game's nor ours (another mod's?): left alone
    g_why = "its memory can't be written";
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect != PAGE_READWRITE && mi.Protect != PAGE_EXECUTE_READWRITE) || at + 0x30 > uint64_t(mi.BaseAddress) + mi.RegionSize) return false;
    return put(at, want) && (g_set = which, true);
}
void CALLBACK watch(void*, BOOLEAN) { if (g_set != GAME && GetTickCount64() - g_beat > 10000) sound(GAME); }  // the mod stands still while the game runs on: the sea comes back
void calm(bool on) { if (on != g_calm) g_calm = on, WATER::SET_CALMED_WAVE_HEIGHT_SCALER(on ? .05f : 1.f); }  // 1: as the game starts; 0 is ignored
void zones(bool off) {  // read in the command's code: "on" doesn't take "off" back but holds the zone on till our script ends (a load). These five are on by themselves: the same sound
    if (off != g_zones) { g_zones = off; for (const int z : kZones) AUDIO::SET_AMBIENT_ZONE_STATE(z, !off, TRUE); }
}
void look(bool now) {  // the player may change it while they play
    const ULONGLONG t = GetTickCount64();
    if (!now && t < g_lookAt) return;
    g_lookAt = t + 1000;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW((modsDir() + L"Rykers\\maplife.txt").c_str(), GetFileExInfoStandard, &a)) return void(g_add = !g_time.dwHighDateTime);  // there never was one
    if (!now && !CompareFileTime(&a.ftLastWriteTime, &g_time)) return;
    FILE* const f = file(L"Rykers\\maplife.txt", L"rb");
    if (!f) return;
    char b[400] = {};
    const size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    if (!n) return;  // an editor is just writing it: again in a second
    g_time = a.ftLastWriteTime;
    const char* const s = strstr(b, "sea=");
    g_add = !s, g_way = s ? std::max(0, std::min(4, atoi(s + 4))) : 1;
}
void addLine() {  // only this line: whatever the player wrote there stays
    g_add = false;
    if (FILE* const f = file(L"Rykers\\maplife.txt", L"ab")) fprintf(f, "\nsea=%d\n", g_way), fclose(f);
}
void where(ULONGLONG t) {  // you, or what you sit in, in the real sea; or just above it
    if (t < g_wetAt) return;
    g_wetAt = t + 200;
    const Ped p = me();
    if (!exists(p)) return;
    const float z = ENTITY::GET_ENTITY_COORDS(p, FALSE).z;  // your middle; the sea is at 0, the lowest floor of a map at 4.4 (place.py)
    bool in = z < 0 || ENTITY::IS_ENTITY_IN_WATER(p);  // below 0: noclip under water
    if (!in && PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) in = ENTITY::IS_ENTITY_IN_WATER(PED::GET_VEHICLE_PED_IS_USING(p, FALSE));
    if (in) g_dryAt = t + 1000;
    g_where = in || t < g_dryAt ? WET : z < 4 ? LOW : HIGH;
}
void off(bool loading) {  // everything as the game had it: the sound at once (no command), the rest at the first moment after a load
    if (g_set != GAME) sound(GAME);
    if (g_watch) DeleteTimerQueueTimer(nullptr, g_watch, INVALID_HANDLE_VALUE), g_watch = nullptr;
    if (!loading) calm(false), zones(false);
    g_where = HIGH, g_wetAt = g_dryAt = 0, g_said = g_want = -1;
}
void tick(bool on, bool loading, ULONGLONG t) {  // every tick, on a map or not
    g_beat = t;
    if (!on || loading) {
        if (g_watch || (g_set != GAME && t >= g_tryAt) || (!loading && (g_calm || g_zones))) off(loading), g_tryAt = t + 1000;  // it didn't come back: again each second
        return;
    }
    look(false), where(t);
    const int want = !g_way || g_where == WET ? GAME : g_way == 2 || g_where == LOW ? NEAR_ : QUIET;
    if (!g_watch && g_way) CreateTimerQueueTimer(&g_watch, nullptr, watch, nullptr, 2000, 2000, WT_EXECUTEDEFAULT);
    if (want != g_want || g_way != g_said || t >= g_tryAt) {  // each second again: the audio data may have come anew
        const bool ok = sound(want);
        if (g_way != g_said || ok != g_ok) logf("map life: the real sea: %s%s%s", kSays[g_way], ok ? "" : ", but its sound can't be changed: ", ok ? "" : g_why);
        g_said = g_way, g_ok = ok, g_want = want, g_tryAt = t + 1000;
    }
    calm(g_way == 3), zones(g_way == 4 && g_where != WET);
}
}  // namespace sea
