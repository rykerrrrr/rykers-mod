// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Ryker's Station with the game's own songs. Included by carradio.h, inside menu.h's namespace.
//
// No command is known that tunes a car's radio, and none that puts on a song by name (the two that take a name want ready-made lists and tracks
// of the story, whose names we don't know). What the program does offer, read from it:
//   0x82C12348BE8EF532(station)        a number for the song a station plays now                       "the number"
//   0xBD16.., 0xC5B4.., 0x9F04..(station)  three times of that song; which is which is found out here   "the times"
//   0x26B0B99597630CA0(station, s)     lets that one station run s seconds ahead (station+0x3A8 += s)   "the skip"
// So with the car's own radio on any station, Ryker's Station lets that station run ahead, song by song, until one of the wished songs that it
// knows there comes, lets it play, then looks for the next. Nothing is held, locked or changed for good: the station is only further on.
// Which number is which song is read from the game's own audio data (songlist below), once, when the station is first used. If that can't be
// read, the player tells it once: Options > Ryker's Station > "Playing Now: ...". That is kept in Rykers\station-songs.txt (station and song
// numbers, with our own title beside them) and always wins over the game's list.
//
// Whether all this works is found out in the game, the first time the station is chosen in a car whose own radio plays, never by itself and
// never in the story: lines "station:" in the log. Only on build 1.0.2.1 with the bytes as read. Before the first use of each of the three
// a file Rykers\station-trying.txt names it and is taken away some seconds later; from then on it counts as proven on this build and is used
// without the file. If the game stops in between, the next start finds the file and counts it: closing the window looks the same as a crash, so
// only the second time in a row writes the name into Rykers\station-off.txt and leaves the game's songs alone for good. Both are kept in
// Rykers\station-ways.txt. Then, and whenever it doesn't work, the station plays the player's own files as before (mystation.h).
namespace gamesongs {
enum Way { NUMBER, TIMES, SKIP, kWays };
const char* const kWayNames[kWays] = {"number", "times", "skip"};
enum State { UNTRIED, READING, TIMING, SKIPPING, WORKS, NO, OFF };  // OFF: left alone for good
struct Known { uint32_t station, track; int wish; };
struct Sig { const char* name; uint64_t rva; uint8_t is[16]; };
const Sig kSigs[] = {  // what the commands end in
    {"number", 0x4C08F20, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x0D, 0xC8, 0x3E, 0xF5, 0x05}},
    {"time 1", 0x4C08F70, {0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x89, 0xCA, 0x48, 0x8B, 0x0D, 0x75}},
    {"time 2", 0x4C08ED0, {0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x89, 0xCA, 0x48, 0x8B, 0x0D, 0x15}},
    {"time 3", 0x4C08E80, {0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x89, 0xCA, 0x48, 0x8B, 0x0D, 0x65}},
    {"skip", 0x4C029F0, {0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0x89, 0xCA, 0x48, 0x8B, 0x0D, 0xF5}},
    {"skip, inside", 0x243D2D0, {0x8A, 0x81, 0x50, 0x06, 0x00, 0x00, 0x84, 0xC0, 0x75, 0x10, 0xC5, 0xF3, 0x58, 0x81, 0xA8, 0x03}},
    {"station by name", 0x9C9040, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x81, 0xFA, 0x68, 0x35, 0xE2, 0xEB, 0x75, 0x30, 0x48, 0x8B, 0x05}},
    {"song of a station", 0x5103030, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x8B, 0x05, 0xF1, 0x5A, 0xD0, 0x01, 0x65, 0x48, 0x8B, 0x14, 0x25}},
    {"time 1, inside", 0x4FC4550, {0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0xC5, 0xFB, 0x10, 0xB1, 0x50, 0x03}},
    {"time 2, inside", 0x1F74620, {0x56, 0x48, 0x83, 0xEC, 0x40, 0xC5, 0xF9, 0x29, 0x7C, 0x24, 0x30, 0xC5, 0xF8, 0x29, 0x74, 0x24}},
    {"time 3, inside", 0x51D3B90, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0xC5, 0xFB, 0x10, 0xB1}},
    {"name of your station", 0x4C07EE0, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x0D, 0x09, 0x4F, 0xF5, 0x05, 0xE8}},
};
State g_state = UNTRIED;
bool g_read = false, g_checked = false, g_tried[kWays] = {}, g_toldNo = false, g_hinted = false;
bool g_fine[kWays] = {}, g_stopped = false;  // proven on this build, so no file any more; left alone because the game stopped twice
int g_leftOver[kWays] = {};                  // how often in a row the game stopped while it was tried
ULONGLONG g_tryAt = 0, g_stepAt = 0, g_lineAt = 0;
std::vector<Known> g_known;
char g_line[120] = "";             // what the radio's line says
int g_playing = -1, g_want = -1;   // wishes: the one that plays, the one looked for
// the times, once found out: which of the three runs along, which runs down, which stands; and seconds or milliseconds
int g_pos = -1, g_left = -1, g_whole = -1;
float g_unit = 1, g_t0[3] = {};
uint32_t g_station = 0, g_first = 0, g_last = 0, g_atHop = 0;
bool g_chosen = false;  // the player turned the dial to the station: only then is it tried
int g_hops = 0, g_stuck = 0;
ULONGLONG g_hopAt = 0, g_rest = 0;

const char* title(int wish) { return wish >= 0 && wish < int(std::size(stations::own::kWishes)) ? stations::own::kWishes[wish].show : ""; }
void say(const char* fmt, ...) {
    char b[400] = "station: ";
    va_list a;
    va_start(a, fmt);
    vsnprintf(b + 9, sizeof b - 9, fmt, a);
    va_end(a);
    logf("%s", b);
}
void line(ULONGLONG t, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(g_line, sizeof g_line, fmt, a);
    va_end(a);
    g_lineAt = t;
}
// ---- Which number is which song: the game's own audio data (docs\SONGS.md, PROVEN on build 1.0.2.1) ----
// The number names a track record; the same record leads to the song's text id (its title is "<id>S" in the game's text table, its artist
// "<id>A"): that is how the game itself finds the title. The wished songs are known by their text ids, so no label is needed. Read at the first
// use of the station, only with the code as read; every read is a copy that may fail, and anything odd leaves the list empty: then the player's
// labels do it, as before. A label always wins over the list.
namespace songlist {
const uint16_t kIds[] = {7002, 7008, 7085, 7105, 7130, 7067, 7006, 7019, 7086, 7124, 7110, 7163, 2348, 2365, 1603, 2454, 2370, 1649, 6051, 1609, 1691};  // kWishes in order
constexpr uint32_t kFlash = 0x89290E4E, kRock = 0xC93A6878, kEmotion = 0x6C585BEC, kVice = 0xF7AA5DA0;
const uint32_t kOn[] = {0, kFlash, kFlash, kFlash, 0, kFlash, kFlash, kFlash, kFlash, kFlash, kFlash, kFlash, kRock, 0, 0, kRock, kRock, kEmotion, 0, kVice, kVice};  // its car station, where proven; 0: not yet
static_assert(std::size(kIds) == std::size(stations::own::kWishes) && std::size(kOn) == std::size(kIds), "one each");
struct Code { const char* name; uint32_t rva; uint8_t n, is[16]; };
const Code kCode[] = {
    {"title of a song", 0x11B0D2D, 15, {0x48, 0x8B, 0x86, 0xF8, 0x02, 0x00, 0x00, 0x8B, 0x48, 0x0C, 0xE8, 0x34, 0x55, 0xCB, 0x03}},
    {"title of a song, kind", 0x11B0D73, 6, {0x41, 0xB8, 0x13, 0x00, 0x00, 0x00}},
    {"text of a song", 0x4E66290, 16, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0xF9, 0xFD, 0x77, 0x2C, 0xB8, 0x14, 0x04, 0x00, 0x00}},
    {"audio data", 0x4DDB100, 6, {0x48, 0x63, 0xC1, 0x48, 0x8D, 0x15}},
    {"audio data, end", 0x4DDB10A, 5, {0x48, 0x8B, 0x04, 0xC2, 0xC3}},
    {"name of the titles", 0x6786525, 9, {'R', 'T', 'T', '_', '%', '0', '8', 'X', 0}},
};
constexpr int kLeast = 900;          // 910 songs have a title today
constexpr size_t kMost = 64u << 20;  // bytes copied in all; about 10 MB today
enum List { UNREAD, READ, FAILED };
int g_list = UNREAD, g_tries = 0, g_wishes = 0;
ULONGLONG g_againAt = 0;
uint64_t g_shape = 0;                          // how the audio data's parts were when read
std::unordered_map<uint32_t, uint32_t> g_ids;  // number -> text id
std::vector<uint32_t> g_numberOf;              // wish -> number
// It is read by a thread of its own, not on the game's time (some MB copied): only copies, nothing of the mod's or the game's is touched there
struct Got { bool ok = false, never = false; const char* why = ""; char b[120] = ""; uint64_t shape = 0; int wishes = 0; std::unordered_map<uint32_t, uint32_t> ids; std::vector<uint32_t> numberOf; };
Got g_got;
Worker g_reader;
std::atomic<bool> g_done{false};
bool g_busy = false, g_again = false;  // being read; to be read again (the old list stays in use meanwhile)
uint64_t image() {
    return usable() ? g_base : 0;
}
bool get(uint64_t p, void* to, size_t n) {  // a copy; false where nothing readable lies
    SIZE_T got = 0;
    return p >= 0x10000 && p + n > p && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(p), to, n, &got) && got == n;
}
uint32_t u32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
uint64_t u64(const uint8_t* p) { uint64_t v; memcpy(&v, p, 8); return v; }
uint64_t manager(const char** why, bool* never) {  // the audio data's manager; 0: not as read
    const uint64_t base = image();
    uint8_t b[16];
    if (!base) return *why = "another build, or no game", 0;
    for (const Code& c : kCode)
        if (!get(base + c.rva, b, c.n) || !sameCode(b, c.is, c.n)) return *why = c.name, *never = true, 0;  // another program: never again
    int32_t rel = 0;
    uint64_t m = 0;
    uint8_t whole = 1;
    if (!get(base + 0x4DDB106, &rel, 4)) return *why = "audio data", 0;
    const int64_t table = 0x4DDB10A + int64_t(rel);
    if (table < 0x1000 || table > int64_t(kImageSize) - 0x20 || !get(base + uint64_t(table) + 16, &m, 8) || !get(m + 0xD4, &whole, 1)) return *why = "the audio data's manager", 0;
    if (whole) return *why = "a record's kind is a whole number here", *never = true, 0;
    return m;
}
uint64_t shapeOf(uint64_t m, std::vector<uint8_t>* heads) {  // 0: can't be read
    uint16_t n = 0;
    uint64_t at = 0;
    if (!get(m + 0x60, &n, 2) || !get(m + 0x58, &at, 8) || !n || n > 64) return 0;
    heads->resize(size_t(n) * 0xF8);
    if (!get(at, heads->data(), heads->size())) return 0;
    uint64_t h = n;
    for (int c = 0; c < n; ++c) {
        const uint8_t* p = heads->data() + c * 0xF8;
        h = (h * 1000003) ^ (p[0xF1] | uint64_t(u32(p + 0x1C)) << 8 | uint64_t(u32(p + 0x94)) << 36) ^ u64(p + 0x10);
    }
    return h | 1;
}
struct Part { bool loaded = false; uint32_t count = 0, refs = 0; uint64_t data = 0; std::vector<uint8_t> index, refTable, d; };
bool field(const Part& k, uint32_t o, uint32_t at, uint32_t* v) {  // a dword of the object at o: from the copy, or read on its own
    if (size_t(o) + at + 4 <= k.d.size()) return memcpy(v, &k.d[o + at], 4), true;
    return get(k.data + o + at, v, 4);
}
bool build(Got* g) {  // on the reader's thread: fills only *g
    const char** const why = &g->why;
    const uint64_t m = manager(why, &g->never);
    if (!m) return false;
    std::vector<uint8_t> heads;
    const uint64_t shape = g->shape = shapeOf(m, &heads);
    if (!shape) return *why = "the audio data's parts", false;
    const int n = int(heads.size() / 0xF8);
    std::vector<Part> part(n);
    size_t all = 0;
    for (int c = 0; c < n; ++c) {
        const uint8_t* p = heads.data() + c * 0xF8;
        Part& k = part[c];
        if (p[0xF1] != 1) continue;  // not loaded
        k.count = u32(p + 0x1C), k.refs = u32(p + 0x94), k.data = u64(p + 0x10);
        if (k.count > (1u << 19) || k.refs > (1u << 19) || (all += size_t(k.count) * 8 + size_t(k.refs) * 10) > kMost) return *why = "a part of the audio data is too big", false;
        k.index.resize(size_t(k.count) * 8), k.refTable.resize(size_t(k.refs) * 10);
        if ((k.count && !get(u64(p + 0x28), k.index.data(), k.index.size())) || (k.refs && !get(u64(p + 0x98), k.refTable.data(), k.refTable.size()))) return *why = "a part's lists can't be read", false;
        uint32_t most = 0;
        for (uint32_t e = 0; e < k.count; ++e) most = std::max(most, u32(&k.index[8 * e + 4]));
        if (most > (64u << 20) || (all += most) > kMost) return *why = "a part of the audio data is too big", false;
        k.d.resize(k.count ? size_t(most) + 1 : 0);
        if (!k.d.empty() && !get(k.data, k.d.data(), k.d.size())) return *why = "a part's data can't be read", false;
        k.loaded = true;
    }
    std::unordered_map<uint32_t, std::pair<int, uint32_t>> titles;  // by name: the objects of class 13h
    std::unordered_set<uint32_t> twice;
    std::vector<std::pair<uint32_t, uint32_t>> tracks;  // number, ref
    for (int c = 0; c < n; ++c)
        for (uint32_t e = 0; e < part[c].count; ++e) {
            const uint32_t name = u32(&part[c].index[8 * e]), o = u32(&part[c].index[8 * e + 4]);
            const uint8_t kind = part[c].d[o];
            uint32_t number = 0, ref = 0;
            if (kind == 0x13 && !titles.emplace(name, std::make_pair(c, o)).second) twice.insert(name);
            if (kind == 0x0F && field(part[c], o, 8, &number) && field(part[c], o, 12, &ref) && number == name) tracks.push_back({number, ref});
        }
    std::unordered_map<uint32_t, uint32_t> ids;
    int clash = 0;
    for (const auto& r : tracks) {
        const uint32_t ref = r.second, c = ref >> 24, e = ref & 0x7FFFF;
        if (ref > 0xFFFFFFFDu || (ref >> 20 & 0xF) != 2 || c >= uint32_t(n) || !part[c].loaded) continue;
        uint32_t x = 0, pairs = 0, id = 0;
        if (ref & 0x80000) x = e < part[c].count ? u32(&part[c].index[8 * e]) : 0;
        else x = e < part[c].refs ? u32(&part[c].refTable[10 * e]) : 0;
        if (!x) continue;
        char name[16];
        snprintf(name, sizeof name, "RTT_%08X", x);
        const uint32_t h = joaat(name);
        const auto t = titles.find(h);
        if (t == titles.end() || twice.count(h)) continue;
        const Part& k = part[t->second.first];
        if (!field(k, t->second.second, 8, &pairs) || pairs < 1 || pairs > 64 || !field(k, t->second.second, 0x10, &id) || !id) continue;  // the first pair: {ms, text id}
        const auto was = ids.emplace(r.first, id);
        clash += !was.second && was.first->second != id;
    }
    std::vector<uint32_t> numberOf(std::size(kIds), 0);
    std::vector<int> found(std::size(kIds), 0);
    for (const auto& i : ids)
        for (size_t w = 0; w < std::size(kIds); ++w) if (i.second == kIds[w]) ++found[w], numberOf[w] = i.first;
    int wishes = 0;  // a song under two numbers (another station's copy, say) is still that song by its text id; only which number is on its station isn't sure
    for (size_t w = 0; w < found.size(); ++w) wishes += found[w] >= 1, numberOf[w] = found[w] == 1 ? numberOf[w] : 0;
    if (int(ids.size()) < kLeast || clash || wishes != int(std::size(kIds))) {
        snprintf(g->b, sizeof g->b, "%d songs, %d with two titles, %d of the %d wished ones", int(ids.size()), clash, wishes, int(std::size(kIds)));
        return *why = g->b, false;
    }
    g->ids.swap(ids), g->numberOf.swap(numberOf), g->wishes = wishes;
    return g->ok = true;
}
void take(ULONGLONG t) {  // what the reader found, on the game's time
    Got& g = g_got;
    if (g.never) g_tries = 99;
    if (g.ok) {
        g_ids.swap(g.ids), g_numberOf.swap(g.numberOf), g_shape = g.shape, g_wishes = g.wishes, g_list = READ;
        say("knows %d songs (%d of your wished ones)", int(g_ids.size()), g_wishes);
    } else if (g_list == READ) {  // read again, in vain: the list from before stays, till the data changes once more
        if (g.shape) g_shape = g.shape;
        say("the game's list of songs can't be read again (%s): the one read before stays", g.why);
    } else {
        g_list = FAILED, g_againAt = t + 120000, g_ids.clear(), g_numberOf.clear();
        say("the game's list of songs can't be read (%s): songs are known by your labels (Playing Now)", g.why);
    }
    g = Got{};
}
void finish() {  // wait for the reader: leaving, unloading
    if (g_reader.joinable()) g_reader.join();
    if (g_busy) g_busy = false, take(GetTickCount64());
}
void ready(ULONGLONG t) {  // at the first use of the station; again later if it failed for want of songs, or the data changed
    if (g_busy) {
        if (g_done) finish();
        return;
    }
    if (!g_again && (g_list == READ || (g_list == FAILED && (g_tries >= 3 || t < g_againAt)))) return;
    g_again = false, ++g_tries, g_got = Got{}, g_done = false;
    try {
        g_reader = Worker([] {
            try { build(&g_got); } catch (...) { g_got.ok = false, g_got.why = "no memory for it"; }
            g_done = true;
        });
        g_busy = true;
    } catch (...) { g_got.why = "no thread for it", take(t); }
}
bool reading() { return g_busy && g_list == UNREAD; }  // the first time: nothing is known yet (later tries leave the labels at work)
void unknown(ULONGLONG t) {  // a number that isn't in the list: has the game loaded other audio data since?
    if (g_list != READ || g_busy || t < g_againAt) return;
    g_againAt = t + 30000;
    const char* why = "";
    bool never = false;
    std::vector<uint8_t> heads;
    const uint64_t m = manager(&why, &never);
    if (never) g_tries = 99;
    const uint64_t shape = m ? shapeOf(m, &heads) : 0;
    if (!shape || shape == g_shape) return;  // the same; can't be told now (loading); or the code changed under us: leave the list as it is
    g_again = true, g_tries = 0;
    say("the game's audio data changed: its list of songs is read again");
}
int wish(uint32_t number) {  // -1: none of the wished
    const auto i = g_list == READ ? g_ids.find(number) : g_ids.end();
    if (i != g_ids.end())
        for (size_t w = 0; w < std::size(kIds); ++w) if (kIds[w] == i->second) return int(w);
    return -1;
}
bool titled(uint32_t number) { return g_list == READ && g_ids.count(number); }
}  // namespace songlist
// ---- What is kept ----
void keepWays() {
    std::string all;
    char b[100];
    for (int w = 0; w < kWays; ++w) snprintf(b, sizeof b, "%s %08X %d %d\r\n", kWayNames[w], kBuild, int(g_fine[w]), g_leftOver[w]), all += b;
    keepText(L"Rykers\\station-ways.txt", all);
}
void readAll() {
    if (g_read) return;
    g_read = true;
    char b[200];
    if (FILE* f = file(L"Rykers\\station-ways.txt", L"rb")) {
        while (fgets(b, sizeof b, f)) {
            char name[12] = "";
            unsigned build = 0;
            int fine = 0, left = 0;
            if (sscanf(b, "%11s %x %d %d", name, &build, &fine, &left) != 4 || build != kBuild) continue;
            for (int w = 0; w < kWays; ++w) if (!strcmp(name, kWayNames[w])) g_fine[w] = fine == 1, g_leftOver[w] = left;
        }
        fclose(f);
    }
    if (FILE* f = file(L"Rykers\\station-trying.txt", L"rb")) {  // the game stopped while one of them was tried: it crashed, or it was just closed
        bool left[kWays] = {};
        std::string again;
        while (fgets(b, sizeof b, f)) {
            b[strcspn(b, "\r\n")] = 0;
            for (int w = 0; w < kWays; ++w) left[w] |= !strcmp(b, kWayNames[w]);
        }
        fclose(f);
        for (int w = 0; w < kWays; ++w)
            if (left[w] && ++g_leftOver[w] >= 2) again += std::string(kWayNames[w]) + "\r\n", g_leftOver[w] = 0;  // 0: whoever deletes station-off.txt starts afresh
        FILE* const o = again.empty() ? nullptr : file(L"Rykers\\station-off.txt", L"ab");
        if (o) {
            fprintf(o, "%s", again.c_str());
            fclose(o);
            notify("The game stopped twice while Ryker's Station tried the game's own songs, so now it only plays your own files. To try again, delete Rykers\\station-off.txt");
        } else say("last time the game stopped while the mod tried the game's songs. Once may be chance: they will be tried again");
        keepWays();
        DeleteFileW((modsDir() + L"Rykers\\station-trying.txt").c_str());
    }
    if (FILE* f = file(L"Rykers\\station-off.txt", L"rb")) {
        if (fgets(b, sizeof b, f)) {
            b[strcspn(b, "\r\n")] = 0;
            g_state = OFF, g_stopped = true;
            say("twice in a row the game stopped while the mod tried the song's %s. The game's songs are left alone for good; the station plays your own files. (To try again: delete Rykers\\station-off.txt)", b);
        }
        fclose(f);
    }
    if (FILE* f = file(L"Rykers\\station-songs.txt", L"rb")) {
        while (fgets(b, sizeof b, f)) {
            Known k{};
            unsigned s = 0, n = 0;
            if (sscanf_s(b, "%x %x %d", &s, &n, &k.wish) == 3 && s && n && k.wish >= 0 && k.wish < int(std::size(stations::own::kWishes)) && g_known.size() < 200) k.station = s, k.track = n, g_known.push_back(k);
        }
        fclose(f);
        say("%d songs known from before", int(g_known.size()));
    }
}
void keep() {
    std::string all;  // what the player taught it, song by song: whole or not at all
    char b[300];
    for (const Known& k : g_known) snprintf(b, sizeof b, "%08X %08X %2d  %s\r\n", k.station, k.track, k.wish, title(k.wish)), all += b;
    keepText(L"Rykers\\station-songs.txt", all);
}
bool asRead() {  // this build, and the commands as they were read
    if (g_checked) return g_state != OFF;
    g_checked = true;
    if (!usable()) { g_state = OFF; say("another build of the game: its songs are left alone"); return false; }
    for (const Sig& s : kSigs)
        if (!same(s.rva, s.is, sizeof s.is)) { g_state = OFF; say("the program isn't as it was read (%s): the game's songs are left alone", s.name); return false; }
    if (g_state != OFF) say("build and bytes as read: yes");
    return g_state != OFF;
}
bool can() {
    readAll();
    return g_state != OFF && g_state != NO && asRead();  // worth a try, or proven
}
void trying(Way w, ULONGLONG t) {  // before the first use of each
    if (g_fine[w] || g_tried[w]) return;
    g_tried[w] = true;
    g_tryAt = t;
    if (FILE* f = file(L"Rykers\\station-trying.txt", L"ab")) {
        fprintf(f, "%s\r\n", kWayNames[w]);
        fclose(f);
    }
}
void settle(ULONGLONG t) {  // some seconds on and the game still runs. Each frame, whatever else goes on (menu::tick): the file must not lie there longer than it has to
    if (!g_tryAt || t <= g_tryAt + 4000) return;
    g_tryAt = 0;
    for (int w = 0; w < kWays; ++w) if (g_tried[w]) g_fine[w] = true, g_leftOver[w] = 0;
    keepWays();
    DeleteFileW((modsDir() + L"Rykers\\station-trying.txt").c_str());
}
// ---- The commands ----
bool radioOn(uint32_t* station) {  // the car's own radio plays a station, and which is certain
    if (!AUDIO::DOES_PLAYER_VEH_HAVE_RADIO()) return false;
    const int index = AUDIO::GET_PLAYER_RADIO_STATION_INDEX();
    if (index < 0 || index >= 255 || AUDIO::IS_RADIO_RETUNING()) return false;  // 255: off
    *station = uint32_t(AUDIO::GET_PLAYER_RADIO_STATION_GENRE());  // by its code: the name number
    return *station && *station == uint32_t(AUDIO::GET_RADIO_STATION_NAME(index));
}
uint32_t number(uint32_t station, ULONGLONG t) { trying(NUMBER, t); return vh::invoke<uint32_t>(0x82C12348BE8EF532ull, int(station)); }
float timeOf(int k, uint32_t station, ULONGLONG t) {
    trying(TIMES, t);
    const float v = vh::invoke<float>(k == 0 ? 0xBD161DCEA2827A85ull : k == 1 ? 0xC5B48E0FBDE625BFull : 0x9F04FC8DDB7DC4CAull, int(station));
    return std::isfinite(v) ? v : 0;
}
float leftNow(uint32_t station, ULONGLONG t) {  // seconds to the end of the song; under 0: not known
    float v = -1;
    if (g_left >= 0) v = timeOf(g_left, station, t) / g_unit;
    else if (g_pos >= 0 && g_whole >= 0) v = (timeOf(g_whole, station, t) - timeOf(g_pos, station, t)) / g_unit;
    return v >= 0 && v < 1200 ? v : -1;
}
void hop(uint32_t station, ULONGLONG t) {  // on to the next song, or as near as can be told
    const float left = leftNow(station, t);
    trying(SKIP, t);
    vh::invoke<BOOL>(0x26B0B99597630CA0ull, int(station), left >= 0 ? left + 1 : 100.f);
    g_hopAt = t;
}
// ---- Finding out, once ----
void no(ULONGLONG t, const char* why) {
    g_state = NO;
    say("NO: %s. Ryker's Station plays your own files", why);
    if (!g_toldNo) g_toldNo = true, notify("The game's own songs can't be put on from here. Ryker's Station plays your own music files instead");
    line(t, "");
}
void findOut(uint32_t station, ULONGLONG t) {
    if (g_state == UNTRIED) {
        g_state = READING, g_stepAt = t, g_station = station, g_first = 0;
        say("first try, on station %08X", station);
    }
    if (station != g_station) { g_state = UNTRIED; return; }  // turned on: from the start
    line(t, "Ryker's Station: trying the game's songs...");
    if (g_state == READING) {
        g_first = number(station, t);
        if (g_first) {
            say("the song's number can be read: %08X", g_first);
            g_state = TIMING, g_stepAt = t;
            for (int k = 0; k < 3; ++k) g_t0[k] = timeOf(k, station, t);
        } else if (t - g_stepAt > 20000) no(t, "the game gives no number for the song that plays");
    } else if (g_state == TIMING && t - g_stepAt >= 3000) {
        const float dt = (t - g_stepAt) / 1000.f;
        float v[3];
        for (int k = 0; k < 3; ++k) {
            v[k] = timeOf(k, station, t);
            const float by = (v[k] - g_t0[k]) / dt;
            for (float unit : {1.f, 1000.f}) {
                if (std::fabs(by - unit) < .25f * unit && g_pos < 0) g_pos = k, g_unit = unit;
                if (std::fabs(by + unit) < .25f * unit && g_left < 0) g_left = k, g_unit = unit;
            }
        }
        for (int k = 0; k < 3; ++k) if (k != g_pos && k != g_left && std::fabs(v[k] - g_t0[k]) < .01f * g_unit && v[k] > 20 * g_unit && (g_pos < 0 || v[k] > v[g_pos])) g_whole = k;
        say("the times: %.1f %.1f %.1f, then %.1f %.1f %.1f after %.1f s. Runs along: %d, runs down: %d, the whole song: %d (0: none), in %s", g_t0[0], g_t0[1], g_t0[2], v[0], v[1], v[2], dt, g_pos + 1, g_left + 1,
            g_whole + 1, g_unit > 1 ? "milliseconds" : "seconds");
        if (number(station, t) != g_first) g_first = number(station, t);
        hop(station, t);
        g_state = SKIPPING, g_stepAt = t;
    } else if (g_state == SKIPPING) {
        const uint32_t now = number(station, t);
        if (now && now != g_first) {
            g_state = WORKS, g_last = 0, g_playing = g_want = -1, g_hops = 0;  // the song it ran ahead to is new to play(): a wished one is named and heard too
            say("let the station run ahead: another song (%08X) after %.1f s", now, (t - g_stepAt) / 1000.f);
            say("YES: the game's songs can be put on. Songs are found by letting the station run ahead%s", leftNow(station, t) < 0 ? ", 100 seconds at a time: the end of a song can't be told" : " to the end of each song");
        } else if (t - g_stepAt > 8000) no(t, "letting the station run ahead doesn't bring another song");
    }
}
// ---- Playing ----
std::vector<Known> g_heard;  // wished songs the game's list named on a station, this session
std::vector<uint32_t> g_none;  // stations searched all round in vain, this session
int wishOf(uint32_t station, uint32_t track) {  // the player's label first, then the game's list
    for (const Known& k : g_known) if (k.station == station && k.track == track) return k.wish;
    return songlist::wish(track);
}
std::vector<Known> here(uint32_t station) {  // the wished songs known on this station
    std::vector<Known> v;
    for (const Known& k : g_known) if (k.station == station) v.push_back(k);
    const auto add = [&](uint32_t track, int wish) {
        for (const Known& k : v) if (k.track == track || k.wish == wish) return;
        v.push_back({station, track, wish});
    };
    for (const Known& k : g_heard) if (k.station == station) add(k.track, k.wish);
    if (songlist::g_list == songlist::READ)
        for (size_t w = 0; w < std::size(songlist::kOn); ++w) if (songlist::kOn[w] == station && songlist::g_numberOf[w]) add(songlist::g_numberOf[w], int(w));
    return v;
}
int nextWish(uint32_t station, int after) {  // the next known one on this station, round and round; -1: none
    int first = -1, next = -1;
    for (const Known& k : here(station)) {
        if (first < 0 || k.wish < first) first = k.wish;
        if (k.wish > after && (next < 0 || k.wish < next)) next = k.wish;
    }
    return next >= 0 ? next : first;
}
void play(uint32_t station, int asked, ULONGLONG t) {  // asked: a friend's song, or -1
    if (station != g_station) g_station = station, g_playing = g_want = -1, g_hops = 0, g_rest = 0, g_last = 0;
    static ULONGLONG asked_ = 0;  // some times a second is enough
    if (t - asked_ < 150) return;
    asked_ = t;
    const uint32_t now = number(station, t);
    const int is = wishOf(station, now);
    const bool list = songlist::g_list == songlist::READ;  // the game names every song: any wished one is welcome, and unknown stations are searched
    if (now != g_last) {
        g_last = now, g_stuck = 0;
        if (is >= 0) say("plays %s", title(is));
        if (is >= 0 && std::none_of(g_heard.begin(), g_heard.end(), [&](const Known& k) { return k.station == station && k.wish == is; }) && g_heard.size() < 200) g_heard.push_back({station, now, is});
        if (is < 0 && now && !songlist::titled(now)) songlist::unknown(t);
    }
    if (asked >= 0) {  // what the car's owner plays, if this game knows it here
        bool known = false;
        for (const Known& k : here(station)) known |= k.wish == asked;
        if (!known) { g_playing = -1; line(t, "Friend's radio: %s. Not known on your station yet", title(asked)); return; }
        if (g_want != asked && is != asked) g_want = asked, g_hops = 0, g_rest = 0;
    }
    if (is >= 0 && (g_want < 0 || is == g_want || g_playing == is || (list && asked < 0))) {  // one of ours: let it play
        if (g_playing != is) g_playing = is, g_want = is, g_hops = 0, line(t, "Ryker's Station: %s", title(is));
        return;
    }
    if (g_playing >= 0) g_want = asked >= 0 ? asked : nextWish(station, g_playing), g_playing = -1, g_hops = 0;  // it is over: the next
    if (g_want < 0) g_want = asked >= 0 ? asked : nextWish(station, int(uint64_t(stations::worldTime() / 240) % std::size(stations::own::kWishes)) - 1);
    if (g_want < 0 && list && std::count(g_none.begin(), g_none.end(), station)) return line(t, "Ryker's Station: none of your wished songs on this station");
    if (g_want < 0 && !list) {
        if (!g_hinted) g_hinted = true, notify("Ryker's Station knows no wished song on this station yet. When one plays: Q, Options, Ryker's Station, Playing Now");
        line(t, "Ryker's Station: no wished song known on this station yet");
        return;
    }
    if (t < g_rest) return;
    if (g_hops && t - g_hopAt < (now != g_atHop ? 300u : 1500u)) return;  // give the game a moment to change the song
    if (g_hops && now == g_atHop && ++g_stuck > 8) { g_rest = t + 60000, g_hops = 0, g_stuck = 0; say("the station doesn't move on any more: a rest of a minute"); return; }
    if (g_hops >= 90) {  // all round and it didn't come
        if (g_want < 0) {
            say("no wished song came on station %08X after %d songs: it is left to play as it is", station, g_hops);
            if (g_none.size() < 64) g_none.push_back(station);
            notify("None of your wished songs came on this station. Ryker's Station lets it play: try another station");
        } else say("%s didn't come after %d songs: on to the next", title(g_want), g_hops), g_want = nextWish(station, g_want), g_rest = t + 20000;
        g_hops = 0;
        return;
    }
    ++g_hops, g_atHop = now;
    line(t, "Ryker's Station: looking for %s...", g_want < 0 ? "a wished song" : title(g_want));
    hop(station, t);
}
// ---- The menu's "Now Playing: ..." button: what the car's own radio plays (the "Playing Now: ..." ones are for the player's labels) ----
constexpr uint64_t kNow = 71;  // a key in the tab OPTIONS
std::string nowShown(bool live, bool whole) {  // whole: with the artist; else short enough for a button
    if (!live || g_state != WORKS || !g_last) return "nothing";
    const int is = wishOf(g_station, g_last);
    const std::string s = is >= 0 ? title(is) : "";
    return is >= 0 ? whole ? s : s.substr(0, s.find(" (")) : songlist::titled(g_last) ? whole ? "a song not on your list" : "another song" : whole ? "a song the mod doesn't know" : "unknown song";
}
void showNow(bool live) {
    const std::string s = "Now Playing: " + nowShown(live, false);
    for (Item& i : g_tabs[OPTIONS].items) if (i.key == kNow && i.name != s) i.name = s, i.low = lower(s);
}
// Each frame while you sit in a car that is on Ryker's Station. True: the game's radio does it, our own stays quiet
bool tick(bool mayStart, int asked, ULONGLONG t) {
    stations::own::g_game = can(), stations::own::g_proven = g_state == WORKS;
    struct Shown { bool live = false; ~Shown() { showNow(live); } } shown;  // once a frame, whichever way it ends
    if (!can()) return false;
    uint32_t station = 0;
    if (!radioOn(&station)) {
        if (!stations::own::g_id) line(t, "Ryker's Station: turn the car's own radio on, any station");
        if (g_state != WORKS && g_state != UNTRIED) g_state = UNTRIED;
        g_playing = -1;
        return false;
    }
    if (g_state != WORKS) {
        if (g_state == UNTRIED && !mayStart) return false;
        findOut(station, t);
        return g_state != NO && g_state != OFF;
    }
    songlist::ready(t);
    if (songlist::reading()) return line(t, "Ryker's Station: reading the game's list of songs..."), true;  // a moment, the first time
    play(station, asked, t);
    shown.live = true;
    return true;
}
void idle(ULONGLONG t) {  // not in such a car
    stations::own::g_game = can(), stations::own::g_proven = g_state == WORKS;
    if (g_state > UNTRIED && g_state < WORKS) g_state = UNTRIED;
    g_playing = g_want = -1;
    showNow(false);
}
// ---- The menu: Options > Ryker's Station ----
constexpr uint64_t kNextSong = 70, kPlayingNow = 300;  // keys in the tab OPTIONS; kPlayingNow + the wish
void addToMenu() {
    put(OPTIONS, "Ryker's Station", "Now Playing: " + nowShown(false, false), kNow);
    put(OPTIONS, "Ryker's Station", "Next Song On The Car Radio", kNextSong);
    for (size_t i = 0; i < std::size(stations::own::kWishes); ++i) {
        const std::string all = title(int(i));  // without the artist, so it fits on a button
        put(OPTIONS, "Ryker's Station", "Playing Now: " + all.substr(0, all.find(" (")), kPlayingNow + i);
    }
}
bool act(uint64_t key) {  // true: it was one of ours
    if (key == kNow) {
        const std::string s = nowShown(g_state == WORKS && PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE), true);
        return notify(s == "nothing" ? "Ryker's Station plays nothing of the game's songs now: sit in a car, turn its radio on and choose Ryker's Station" : ("Now playing: " + s + (wishOf(g_station, g_last) >= 0 ? "" : ". If it is a wished song, click its name below")).c_str()), true;
    }
    if (key != kNextSong && (key < kPlayingNow || key >= kPlayingNow + std::size(stations::own::kWishes))) return false;
    const ULONGLONG t = GetTickCount64();
    uint32_t station = 0;
    if (!can()) return notify(g_state == NO ? "The game's own songs can't be put on from here" : g_stopped ? "The game stopped twice while they were tried. To try again, delete Rykers\\station-off.txt" : "The game's own songs are left alone here: see the log"), true;
    if (!PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) || !radioOn(&station)) return notify("Sit in a car and turn its own radio on first"), true;
    if (key == kNextSong) {
        if (g_state != WORKS) return notify("First choose Ryker's Station in this car (the full stop key), so the mod can try it out"), true;
        hop(station, t);
        g_playing = g_want = -1, g_rest = t + 30000;
        return notify("On to the next song"), true;
    }
    const int wish = int(key - kPlayingNow);
    const uint32_t now = number(station, t);
    if (!now) return notify("The game doesn't say which song plays right now. Try again in a moment"), true;
    g_known.erase(std::remove_if(g_known.begin(), g_known.end(), [&](const Known& k) { return (k.station == station && k.track == now) || k.wish == wish; }), g_known.end());
    g_known.push_back({station, now, wish});
    keep();
    say("learned: %s is %08X on station %08X (%d known)", title(wish), now, station, int(g_known.size()));
    notify((std::string(title(wish)) + ": got it. Ryker's Station will find it on this station").c_str());
    return true;
}
void over() {  // leaving sandbox mode, Insert, unloading: nothing is held, so nothing to give back but the file; and the reader is waited for
    if (songlist::g_reader.joinable()) songlist::g_reader.join();
    if (g_tryAt) g_tryAt = 0, DeleteFileW((modsDir() + L"Rykers\\station-trying.txt").c_str());
    for (int w = 0; w < kWays; ++w) g_tried[w] = g_fine[w];  // that proved nothing: the next use says so again
    if (g_state > UNTRIED && g_state < WORKS) g_state = UNTRIED;
    g_playing = g_want = -1;
}
}  // namespace gamesongs
void addStation() { gamesongs::addToMenu(); }
bool stationClick(uint64_t key) { return gamesongs::act(key); }
