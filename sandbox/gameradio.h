// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The game's own radio on a radio prop. Included by tv.h, inside menu.h's namespace; first what it shares with gametv.h.
//
// Read from the program (build 1.0.2.1), and only proven once it runs in the game:
//   0x334FA1E99A0A0520(thing, request)   asks the sound part "radio" of a thing for a station; false: the thing has no such part
//   0x2D6C7D8A73506B74(thing, false)     it is on and plays; 0x383462BD52AD0E50(thing) which station; 0xE762788D92177600(thing, true) off
// Two ways, one after the other: the prop itself, or an unseen car that stands where the prop is and has its radio on. Whether one works is found out
// the first time somebody presses E, never by itself, never while the story is saved: "radio:" lines in the log. Before the first use of each way
// Rykers\radio-trying.txt names it and goes some seconds later; if the game stops in between, the next start moves the name to Rykers\radio-off.txt,
// and that way is left alone for good. The sound is the game's and stays in it. Friends are only told the number and two bytes that say which station.
constexpr int kGame = 100;  // a set's number: up to here ours (stations.h, kChannels), from 101 on the game's own

// ---- Our own ones, only when asked for: Options, "Rykers Mod Radio And TV" ----
bool g_ours = false;
bool ours() {
    static const bool was = [] {
        int on = 0;
        if (FILE* f = file(L"Rykers\\sets.txt", L"rb")) {
            if (fscanf_s(f, "ours=%d", &on) != 1) on = 0;
            fclose(f);
        }
        g_ours = on != 0;
        return true;
    }();
    (void)was;
    return g_ours;
}
void setOurs(bool on) {
    ours();
    g_ours = on;
    if (FILE* f = file(L"Rykers\\sets.txt", L"wb")) fprintf(f, "ours=%d\n", on), fclose(f);
}

// ---- Ways that can only be told in the real game ----
struct Sign { const char* name; uint64_t rva; uint8_t is[16]; };
struct Ways {
    const char* what;  // "radio", "tv": before each line in the log, and in the files' names
    const char* const* names;
    int n;
    const Sign* signs;
    size_t nSigns;
    bool read = false, checked = false, right = false, tried[6] = {}, off[6] = {}, sure[6] = {}, ended[6] = {};
    ULONGLONG at = 0;
    std::wstring path(const wchar_t* end) const { return L"Rykers\\" + std::wstring(what, what + strlen(what)) + end; }
    void say(const char* fmt, ...) const {
        char b[400];
        const int k = snprintf(b, sizeof b, "%s: ", what);
        va_list a;
        va_start(a, fmt);
        vsnprintf(b + k, sizeof b - k, fmt, a);
        va_end(a);
        logf("%s", b);
    }
    void readAll() {
        if (read) return;
        read = true;
        char b[100];
        const std::wstring trying_ = path(L"-trying.txt"), off_ = path(L"-off.txt");
        if (FILE* f = file(trying_.c_str(), L"rb")) {  // the game stopped while these were tried
            FILE* const o = file(off_.c_str(), L"ab");
            while (o && fgets(b, sizeof b, f)) fputs(b, o);
            if (o) fclose(o);
            fclose(f);
            DeleteFileW((modsDir() + trying_).c_str());
        }
        if (FILE* f = file(off_.c_str(), L"rb")) {
            while (fgets(b, sizeof b, f)) {
                b[strcspn(b, "\r\n")] = 0;
                for (int i = 0; i < n; ++i) if (!strcmp(b, names[i]) && !off[i]) off[i] = true, say("the game stopped once while \"%s\" was tried: left alone for good (to try again, delete Rykers\\%s-off.txt)", b, what);
            }
            fclose(f);
        }
    }
    bool build() {  // this build of the game, and its program as it was read
        if (checked) return right;
        checked = right = true;
        if (!usable()) right = false, say("another build of the game: left alone");
        for (size_t i = 0; right && i < nSigns; ++i) if (!same(signs[i].rva, signs[i].is, sizeof signs[i].is)) right = false, say("the program isn't as it was read (%s): left alone", signs[i].name);
        if (right) say("build and bytes as read: yes");
        return right;
    }
    bool waits(int w) const { return !sure[w] && counts::g_phase != counts::OFF; }  // nothing is tried while the story is saved
    bool can(int w) {
        readAll();
        return !off[w] && !waits(w) && build();
    }
    bool ready(int w) const { return tried[w] || !at; }  // one at a time: if the game stops, it is clear which it was
    void trying(int w, ULONGLONG t) {  // before the first use of each
        if (tried[w]) return;
        tried[w] = true;
        at = t;
        note(w);
    }
    void note(int w) { if (FILE* f = file(path(L"-trying.txt").c_str(), L"ab")) fprintf(f, "%s\r\n", names[w]), fclose(f); }
    void goesOn(int w, ULONGLONG t) { if (at && !sure[w]) at = t; }  // asked, but it hasn't begun: the file stays
    void ending(int w) {  // before the first time one is taken off again: that can stop the game just as well
        if (ended[w] || !tried[w]) return;
        ended[w] = true;
        at = GetTickCount64();
        note(w);
    }
    void clean() { if (at) at = 0, DeleteFileW((modsDir() + path(L"-trying.txt")).c_str()); }
    void settle(ULONGLONG t) {  // some seconds on and the game still runs
        if (!at || t - at < 2500) return;
        for (int i = 0; i < n; ++i) sure[i] = tried[i];
        clean();
    }
    void over() {  // a sandbox that ends is no game that stopped; what wasn't tried to the end gets its file again
        for (int i = 0; i < n; ++i) if (at) tried[i] &= sure[i], ended[i] = false;
        clean();
    }
};
struct Wish { Entity e; uint64_t key; int number, check; float far_; };  // a set that should play one of the game's; check: below, 0 for one of yours

namespace gameradio {
enum Way { PROP_, CAR_, kWays };
const char* const kNames[kWays] = {"prop", "car"};
const Sign kSigns[] = {
    {"ask", 0x1976EC0, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x49, 0x08, 0x48, 0x89, 0x44}},
    {"ask, inside", 0x1976F80, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xD7, 0x48, 0x89, 0xCE, 0xE8, 0xFE, 0xD8}},
    {"part of a thing", 0x183B4C0, {0x48, 0x85, 0xC9, 0x74, 0x3F, 0x0F, 0xB6, 0x41, 0x30, 0x49, 0x89, 0xC8, 0x83, 0xF8, 0x02, 0x75}},
    {"part of a prop", 0x224590, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x48, 0x8B, 0xB9, 0x9C, 0x00, 0x00, 0x00, 0x48, 0x89, 0xCE, 0x89}},
    {"sound of a thing", 0x1BE5130, {0x0F, 0xB6, 0x41, 0x30, 0x49, 0x89, 0xC8, 0x83, 0xF8, 0x02, 0x75, 0x08, 0x4C, 0x89, 0xC1, 0xE9}},
    {"is on", 0x58CBD30, {0x56, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x49, 0x08, 0x48, 0x89, 0x44}},
    {"which station", 0x4C08790, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCE, 0x48, 0x8B, 0x02, 0x48, 0x8B, 0x4A, 0x08}},
    {"off", 0x4BFB230, {0x56, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0x49, 0x08, 0x48, 0x89, 0x44}},
};
Ways g_ways{"radio", kNames, kWays, kSigns, std::size(kSigns)};
std::vector<uint32_t> g_stations;       // by their codes; the game doesn't say their names as text
std::unordered_map<uint64_t, int> g_by;  // a model: the way that works for it, kWays: none
std::unordered_map<uint64_t, bool> g_did;  // a model that has played: a station that won't is then the station's fault, and no way is given up
struct On { Entity e; uint64_t key = 0; uint32_t station = 0; int way = 0; ULONGLONG at = 0, look = 0; bool asked = false, lit = false, plays = false, making = false, want = false, wont = false; Entity car; int again = 0; };
std::unordered_map<uint64_t, On> g_on;
constexpr float kFar = 45;  // farther off nobody hears one
constexpr size_t kMost = 6;

const std::vector<uint32_t>& stations_() {
    static ULONGLONG next = 0;
    const ULONGLONG t = GetTickCount64();
    if ((t < next && !g_stations.empty()) || !(g_ways.can(PROP_) || g_ways.can(CAR_))) return g_stations;
    next = t + 10000;  // the story can bring one more
    std::vector<uint32_t> v;
    const int n = std::min(60, AUDIO::GET_NUM_UNLOCKED_RADIO_STATIONS());
    for (int i = 0; i < n; ++i) {
        const uint32_t s = uint32_t(AUDIO::GET_RADIO_STATION_NAME(i));
        if (s && s != 0x077E9145u && s != 0xEBE23568u && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);  // "off" and "any" are none
    }
    if (v.size() != g_stations.size()) g_ways.say("the game has %zu stations", v.size());
    return g_stations = v;
}
int checkOf(uint32_t s) { const int c = int((s >> 16 ^ s) & 0xFFFF); return c ? c : 1; }
int byteOf(int number) { const int i = number - kGame - 1; return i >= 0 && i < int(stations_().size()) ? checkOf(g_stations[size_t(i)]) : 0; }
uint32_t stationFor(int number, int check) {  // a friend's story may know other stations: the two bytes find it, not the place in the list
    const int i = number - kGame - 1;
    const auto& v = stations_();
    if (i >= 0 && i < int(v.size()) && (!check || checkOf(v[size_t(i)]) == check)) return v[size_t(i)];
    for (uint32_t s : v) if (check && checkOf(s) == check) return s;
    return 0;
}
int nextWay(uint64_t key, int from) {  // kWays: none
    const auto i = g_by.find(key);
    if (i != g_by.end() && i->second > from) from = i->second;
    while (from < kWays && !g_ways.can(from)) ++from;
    return from;
}
int count(uint64_t key) { return nextWay(key, 0) < kWays ? int(stations_().size()) : 0; }  // 0: the game's radio can't be put on here

// ---- The commands ----
bool ask(const Entity& e, uint32_t station) {
    alignas(16) uint8_t m[80] = {};
    auto put = [&](int at, int v) { memcpy(m + 8 + at, &v, 4); };  // the command skips the first eight
    put(0x00, 8), put(0x04, int(station)), put(0x14, 1), put(0x18, 1), put(0x1C, -1), put(0x20, -1);  // 0x18: on without an engine, as the game's own "on" asks; else a parked car is silent
    const uint8_t marks[6] = {1, 0, 0, 1, 1, 1};
    memcpy(m + 8 + 0x24, marks, 6);
    return (vh::invoke<uint64_t>(0x334FA1E99A0A0520ull, e, reinterpret_cast<Any>(m)) & 0xFF) != 0;
}
bool plays(const Entity& e, uint32_t station) { return (vh::invoke<uint64_t>(0x2D6C7D8A73506B74ull, e, FALSE) & 0xFF) && vh::invoke<uint32_t>(0x383462BD52AD0E50ull, e) == station; }
void quiet(const Entity& e) { vh::invoke<uint64_t>(0xE762788D92177600ull, e, TRUE); }

bool silent(const Entity& e) { const auto i = g_on.find(e.a); return i != g_on.end() && i->second.e == e && i->second.wont; }  // it should play, but the game doesn't play that one there

void stop(On& o) {
    if (o.lit) g_ways.ending(o.way);
    if (o.lit && o.way == PROP_ && exists(o.e)) quiet(o.e);
    if (exists(o.car)) {
        if (o.lit) quiet(o.car);
        removeIt(o.car, CAR);
    }
    o.car = Entity{};
    o.asked = o.lit = o.plays = false;
}
void goes(const Entity& e) {  // before a thing is taken away
    const auto i = g_on.find(e.a);
    if (i != g_on.end() && i->second.e == e) stop(i->second), g_on.erase(i);
}
void over() {
    for (auto& i : g_on) stop(i.second);
    g_on.clear();
    g_ways.over();
}
uint64_t plainCar() {  // any everyday one
    for (const Item& i : g_tabs[VEHICLES].items)
        if (i.ok && !i.special && g_tabs[VEHICLES].cats[size_t(i.cat)] == "Coupes & Sedans") return i.key;
    return 0;
}
void makeCar(On& o) {  // on the worker fiber
    o.making = true;
    const uint64_t id = o.e.a;
    g_builds.push_back([id] {
        const uint64_t key = plainCar();
        const char* why = "there is no plain car";
        auto i = g_on.find(id);
        if (i == g_on.end() || !exists(i->second.e)) return;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(i->second.e, FALSE);
        Entity car;
        const bool ok = key && loadModel(key) && make(true, key, at + vec(0, 0, 20), 0, &car, &why) && exists(car);  // up there first: it would push the prop away
        if (key) vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
        if (ok) {
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(car, TRUE, TRUE);
            ENTITY::SET_ENTITY_VISIBLE(car, FALSE);
            ENTITY::SET_ENTITY_COLLISION(car, FALSE, FALSE, FALSE);
            ENTITY::FREEZE_ENTITY_POSITION(car, TRUE);
            VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 2);
            VEHICLE::SET_VEHICLE_IS_CONSIDERED_BY_PLAYER(car, FALSE);  // or the game's key for getting in would try its doors
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(car, at, FALSE, FALSE, FALSE, 0);
        }
        i = g_on.find(id);  // making it took some frames
        if (i == g_on.end() || i->second.way != CAR_ || !i->second.making) { if (ok) removeIt(car, CAR); return; }
        i->second.making = false;
        i->second.car = car;
        i->second.at = GetTickCount64();
        if (!ok) g_ways.say("no unseen car could be made: %s", why), i->second.at = 0;
    });
}
// Each frame: these should play, the nearest first. failed: a set where no way is left
void tick(const std::vector<Wish>& wishes, ULONGLONG t, const std::function<void(const Entity&)>& failed) {
    g_ways.settle(t);
    for (auto& i : g_on) i.second.want = false;
    size_t n = 0;
    for (const Wish& w : wishes) {
        const uint32_t s = stationFor(w.number, w.check);
        const bool was = g_on.count(w.e.a) != 0;
        if (!s || n >= kMost || w.far_ > kFar + (was ? 8 : 0)) continue;
        ++n;
        On& o = g_on[w.e.a];
        if (!(o.e == w.e)) stop(o), o = On{}, o.e = w.e, o.key = w.key, o.way = nextWay(w.key, 0);
        o.want = true;
        if (o.station != s) o.station = s, o.at = t, o.look = 0, o.again = 0, o.asked = o.plays = o.wont = false;  // one that plays is only asked for another
    }
    std::vector<Entity> gone;
    for (auto i = g_on.begin(); i != g_on.end();) {
        On& o = i->second;
        if (!o.want || !exists(o.e)) { stop(o), i = g_on.erase(i); continue; }
        ++i;
        if (t < o.look) continue;
        o.look = t + 100;
        if (o.way >= kWays || !g_ways.can(o.way)) { gone.push_back(o.e); continue; }
        const Entity on = o.way == PROP_ ? o.e : o.car;
        const char* bad = nullptr;
        if (o.way == CAR_ && !exists(o.car)) {
            if (!o.at) bad = "no car";
            else if (!o.making) o.at = t, makeCar(o);
            else if (t - o.at > 25000) o.making = false, bad = "no car came";
        } else if (!o.plays && (!o.asked || t - o.at < 250)) {
            if (!o.asked && !g_ways.ready(o.way)) continue;
            if (!o.asked) g_ways.trying(o.way, t), o.at = t, o.asked = o.lit = true, bad = ask(on, o.station) ? nullptr : "it has no radio in it";
        } else if (plays(on, o.station)) {
            if (!o.plays && !g_did[o.key]) g_did[o.key] = true, g_by[o.key] = o.way, g_ways.say("YES: the game says its own radio plays on %016llX, by the %s, after %.1f s", static_cast<unsigned long long>(o.key), kNames[o.way], (t - o.at) / 1000.f);
            o.plays = true, o.wont = false, o.again = 0, o.look = t + 1000;
            if (o.way == CAR_) {
                const Vector3 p = ENTITY::GET_ENTITY_COORDS(o.e, FALSE);  // where the prop was carried to
                if (size(p - ENTITY::GET_ENTITY_COORDS(o.car, FALSE)) > 1) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(o.car, p, FALSE, FALSE, FALSE, 0);
            }
        } else if (o.plays) {  // something else turned it: ask again
            if (++o.again > 3) bad = "it doesn't stay on";
            else ask(on, o.station), o.look = t + 2000;
        } else if (t - o.at > 6000) bad = "asked, but nothing plays";
        else g_ways.goesOn(o.way, t);
        if (!bad) continue;
        if (g_did[o.key]) {  // it has played there: quiet for a while, then once more
            if (!o.wont) g_ways.say("%016llX, by the %s: not now, %s", static_cast<unsigned long long>(o.key), kNames[o.way], bad);
            stop(o);
            o.wont = true, o.at = t, o.look = t + 20000, o.again = 0, o.making = false;
            continue;
        }
        g_ways.say("%016llX, by the %s: no, %s", static_cast<unsigned long long>(o.key), kNames[o.way], bad);
        stop(o);
        o.way = g_by[o.key] = nextWay(o.key, o.way + 1);
        o.at = t, o.look = 0, o.again = 0, o.making = false;
        if (o.way >= kWays) g_ways.say("NO: the game's own radio can't be put on there"), gone.push_back(o.e);
    }
    for (const Entity& e : gone) goes(e), failed(e);
}
}  // namespace gameradio
