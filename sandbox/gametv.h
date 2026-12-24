// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The game's own TV on a TV prop. Included by tv.h after gameradio.h, inside menu.h's namespace.
//
// The old way, channels with a list of programmes, is dead in this game. What its own screens show are films it carries (clips.inc: their names as numbers),
// and eight of them at a time can be a script's. Read from the program (build 1.0.2.1), and only proven once it runs in the game:
//   0x41A3B779106F0024(name, new, ..)    a film: a slot from 0 to 7, or -1; 0xA5016779EEC949E3 plays it, 0x2A7CF556B27DD496 stops it, and
//   0x1F33DC2C833FD48B(slot)             gives the slot back: always, for every one that was made
//   0xCACA84DF879BF2D4(slot)             how far it is, 0 to 100; 0 while it loads
//   0x48A2E72C85A0662A(slot, thing, how) its sound comes from that thing
//   0xBB2B5BD41887D70D(model)            how many places for a film the model has; 0xB385BE27CFC70B7A(thing, place, slot) puts it on one (-1: off),
//   0xDFBDBA6EC647BCFA(thing, place)     and whether it is on it; 0x8355B9036B837360(model, place, slot): on every thing of that model
// So for the picture: the prop's own screen, or else that of its model, or else laid flat over the screen, where nothing stands in front and you see it straight.
// The films stay the game's: it plays them, nothing is taken out of it and nothing is sent but the channel. Which film is worked out from the shared clock,
// anew every couple of minutes, so friends fall in step. Only everyday ones are in the list; what could tell the story stays away while No Spoilers is on.
// Found out with the first E, and what it leaves in the log ("tv:"), the two files and "never in the story": as in gameradio.h.
#include "clips.inc"
namespace gametv {
enum Way { FILM, SOUND, SCREEN, MODEL_, FLAT, kWays };
const char* const kNames[kWays] = {"film", "sound", "own screen", "model's screen", "flat picture"};
const Sign kSigns[] = {
    {"make", 0x3C284A0, {0x56, 0x57, 0x48, 0x81, 0xEC, 0xB8, 0x00, 0x00, 0x00, 0xC5, 0xF8, 0x29, 0xB4, 0x24, 0xA0, 0x00}},
    {"play", 0x1743C50, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x2C, 0x89, 0xCA, 0x48, 0x89, 0xF1, 0xE8}},
    {"stop", 0x14A5E50, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x2C, 0x89, 0xCA, 0x48, 0x89, 0xF1, 0xE8}},
    {"give back", 0x20837A0, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x89, 0xCE, 0xE8, 0xE4, 0x15, 0x9D, 0xFE, 0x4C, 0x8B, 0x10, 0x48}},
    {"how far", 0x3C31830, {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x2C, 0x89, 0xCA, 0x48, 0x89, 0xF1, 0xE8}},
    {"film of a slot", 0xDC57F0, {0x31, 0xC0, 0x83, 0xFA, 0xFF, 0x74, 0x14, 0x83, 0xFA, 0x07, 0x7F, 0x0F, 0x48, 0x63, 0xC2, 0x4C}},
    {"sound", 0x15A0850, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xD7, 0x48, 0x85, 0xD2, 0x74, 0x26, 0x48}},
    {"places", 0x171F5C0, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x48, 0x8B, 0x15, 0xDC, 0x1B, 0xF4, 0x05, 0x31, 0xC0, 0x48, 0x89}},
    {"own screen", 0x13EB740, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9, 0x74, 0x2E, 0x41, 0x83, 0xF8, 0xFF}},
    {"own screen, inside", 0x1A01820, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x41, 0x89, 0xD2, 0x45, 0x84, 0xC9, 0x0F, 0x84, 0xD0}},
    {"own screen, inside 2", 0x1A01960, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x78}},
    {"is on it", 0x1BF49E0, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x0F, 0x84, 0xD6, 0x01, 0x00, 0x00, 0x44}},
    {"model's screen", 0x3C21A90, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x83, 0xF8, 0xFF, 0x74, 0x2C, 0x48, 0x8D, 0x5C}},
    {"flat", 0x3C34CC0, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00, 0xC5, 0x78, 0x29}},
    {"flat, inside", 0x3C34710, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88}},
    {"name of a film", 0x19F23A0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88}},
};
Ways g_ways{"tv", kNames, kWays, kSigns, std::size(kSigns)};
struct Channel { const char* name; const uint32_t* clips; int n; double block; };  // block: seconds until everybody starts anew
const Channel kChannels[] = {{"Sport", kSport, int(std::size(kSport)), 120}, {"Station Breaks", kBreaks, int(std::size(kBreaks)), 60}, {"Adverts", kAdverts, int(std::size(kAdverts)), 120}, {"Shows", kShows, int(std::size(kShows)), 900}};
constexpr int kAll = int(std::size(kChannels)), kPlain = 2;  // the first two tell nothing
constexpr int kFilms = 3, kPlaces = 4;
constexpr size_t kMost = 12;
constexpr float kFar = 60;
constexpr uint32_t kNormal = 0x05D79562u;  // the game's own name for how loud a TV is
enum Over { UNKNOWN, ON_SCREEN, ON_MODEL, LAID_FLAT, DARK };  // DARK: only its sound
struct On { Entity e; uint64_t key = 0; Over how = UNKNOWN; int places = 0, place = 0, misses = 0; ULONGLONG at = 0; bool bound = false, sounds = false; };
struct Film { int channel = 0, slot = -1, k = 0, fails = 0; int64_t block = -1; uint32_t clip = 0; ULONGLONG at = 0, again = 0, moved = 0, look = 0; float last = 0; bool plays = false; std::vector<On> sets; };
std::vector<Film> g_films;
std::unordered_map<uint64_t, Over> g_by;  // a model: what works for it
bool g_no = false, g_works = false;

int channels() { return g_noSpoilers ? kPlain : kAll; }
int count() { return !g_no && g_ways.can(FILM) ? channels() : 0; }  // 0: the game's TV can't be put on here
const char* name(int number) { const int i = number - kGame - 1; return i >= 0 && i < kAll ? kChannels[i].name : ""; }

// ---- The commands ----
bool there(uint32_t clip) {  // the film is in the game's list; only looked up
    uint32_t groups = 0;
    uint64_t at = 0;
    if (!readable(g_base + 0x9165908, 16)) return false;
    memcpy(&groups, reinterpret_cast<const void*>(g_base + 0x9165908), 4), memcpy(&at, reinterpret_cast<const void*>(g_base + 0x9165910), 8);
    if (!groups || groups & (groups - 1) || groups > 1u << 20) return false;
    for (uint32_t g = clip >> 7 & (groups - 1), n = 0; n < groups; g = (g + 1) & (groups - 1), ++n) {
        const uint64_t p = at + uint64_t(g) * 0x290;
        if (!readable(p, 0x290)) return false;
        const uint8_t* const b = reinterpret_cast<const uint8_t*>(p);
        bool end = false;
        for (int i = 0; i < 16; ++i) {
            uint32_t is;
            memcpy(&is, b + 0x10 + i * 40, 4);
            if (b[i] == (clip & 0x7F) && is == clip) return true;
            end |= b[i] == 0x80;  // free from the start; one that was taken out doesn't end the row
        }
        if (end) return false;
    }
    return false;
}
int make(uint32_t clip) { return vh::invoke<int>(0x41A3B779106F0024ull, int(clip), TRUE, FALSE, 0, FALSE, 0.f); }
void start(int slot) { vh::invoke<void>(0xA5016779EEC949E3ull, slot); }
float howFar(int slot) { const float v = vh::invoke<float>(0xCACA84DF879BF2D4ull, slot); return std::isfinite(v) ? v : 0; }
bool isOn(const Entity& e, int place) { return (vh::invoke<uint64_t>(0xDFBDBA6EC647BCFAull, e, place) & 0xFF) != 0; }
void onScreenOf(const Entity& e, int place, int slot) { vh::invoke<void>(0xB385BE27CFC70B7Aull, e, place, slot); }
bool onModel(uint64_t key, int place, int slot) { return (vh::invoke<uint64_t>(0x8355B9036B837360ull, key, place, slot) & 0xFF) != 0; }

void off(On& s) {  // the screen is the game's again
    if (s.bound && s.how == ON_MODEL) onModel(s.key, 0, -1);
    else if (s.bound && exists(s.e)) onScreenOf(s.e, s.place, -1);
    s.bound = s.sounds = false, s.at = 0;
}
void giveBack(Film& f) {
    if (f.slot >= 0) g_ways.ending(FILM);
    for (On& s : f.sets) off(s);
    if (f.slot >= 0) vh::invoke<void>(0x2A7CF556B27DD496ull, f.slot), vh::invoke<void>(0x1F33DC2C833FD48Bull, f.slot);
    f.slot = -1, f.plays = false, f.last = 0;
}
void allBack() {
    for (Film& f : g_films) giveBack(f);
    g_films.clear();
}
void goes(const Entity& e) {  // before a thing is taken away: its film starts anew for the others
    for (Film& f : g_films)
        for (size_t i = 0; i < f.sets.size(); ++i)
            if (f.sets[i].e == e) { giveBack(f), f.sets.erase(f.sets.begin() + long(i)); return; }
}
void over() { allBack(), g_ways.over(); }
void no(const char* why) {
    g_no = true;
    allBack();
    g_ways.say("NO: %s. The game's own TV can't be put on here", why);
}

// ---- The picture ----
void found(On& s, Over how, const char* what) {
    s.how = how;
    if (g_by.count(s.key) && g_by[s.key] == how) return;
    g_by[s.key] = how;
    g_ways.say("%016llX: %s", static_cast<unsigned long long>(s.key), what);
}
void flat(const On& s, int slot, ULONGLONG t) {  // laid over the screen. It can't lean: only where that isn't seen, and nothing may stand in front
    const Screen* const is = screenOf(s.key);
    if (!is) return;
    const Vector3 mid = outOf(s.e, vec(is->at[0], is->at[1], is->at[2])), up = outOf(s.e, vec(is->at[0], is->at[1] + is->up[0], is->at[2] + is->up[1])) - mid, right = outOf(s.e, vec(is->at[0] + is->half, is->at[1], is->at[2])) - mid;
    const Vector3 front = unit(cross(right, up)), eye = g_view.eye - mid;
    const float far_ = size(eye);
    Sight& see = g_sights[s.e.a];
    see.seen = t;
    if (far_ > 30 || dot(front, eye) < .3f * far_) return;
    float x[4], y[4];
    const Vector3 corner[4] = {mid - right + up, mid + right + up, mid - right - up, mid + right - up};
    for (int i = 0; i < 4; ++i) if (!onScreen(corner[i], &x[i], &y[i])) return;
    const float w = (x[1] + x[3] - x[0] - x[2]) / 2, h = (y[2] + y[3] - y[0] - y[1]) / 2;
    if (w < .01f || h < .01f || std::max(std::fabs(y[0] - y[1]), std::fabs(y[2] - y[3])) > .15f * h || std::max(std::fabs(x[0] - x[2]), std::fabs(x[1] - x[3])) > .15f * w) return;
    if (t >= see.next) {
        see.next = t + (far_ < 12 ? 90 : 250);
        for (int j = 0; j < kSeeY; ++j) for (int i = 0; i < kSeeX; ++i) see.clear[j][i] = clearTo(mid + right * ((i + .5f) / kSeeX * 1.9f - .95f) + up * (.95f - (j + .5f) / kSeeY * 1.9f) + front * .03f, s.e);
    }
    for (const auto& row : see.clear) for (const bool clear : row) if (!clear) return;
    GRAPHICS::DRAW_BINK_MOVIE(slot, (x[0] + x[1] + x[2] + x[3]) / 4, (y[0] + y[1] + y[2] + y[3]) / 4, w, h, 0, 255, 255, 255, 255);
}
void picture(On& s, int slot, ULONGLONG t) {
    if (s.how == UNKNOWN) {
        const auto i = g_by.find(s.key);
        if (i != g_by.end()) s.how = i->second;
    }
    if (!s.places) s.places = int(within(float(vh::invoke<int>(0xBB2B5BD41887D70Dull, s.key)), 0, kPlaces));
    if (s.how == UNKNOWN) s.how = ON_SCREEN;  // to be shown
    if (s.how == ON_SCREEN) {
        if (!s.places || !g_ways.can(SCREEN)) s.how = ON_MODEL;
        else if (!s.bound) {
            if (!g_ways.ready(SCREEN)) return;
            g_ways.trying(SCREEN, t);
            onScreenOf(s.e, s.place, slot);
            s.bound = true, s.at = t;
        } else if (s.at && t - s.at > 400) {  // a thing holds one film, on one of its places
            if (isOn(s.e, s.place)) { s.at = 0; char b[90]; snprintf(b, sizeof b, "YES: the picture is on its own screen (place %d of %d)", s.place + 1, s.places); found(s, ON_SCREEN, b); }
            else if (s.at += 250; ++s.misses % 4 == 0 && s.place + 1 < s.places) off(s), ++s.place;
            else if (s.misses % 4 == 0) g_ways.say("%016llX: its own screen doesn't take it", static_cast<unsigned long long>(s.key)), off(s), s.how = ON_MODEL;
        }
    }
    if (s.how == ON_MODEL && !s.bound) {
        bool any = false;
        if (s.places && g_ways.can(MODEL_)) {
            if (!g_ways.ready(MODEL_)) return;
            g_ways.trying(MODEL_, t);
            any = onModel(s.key, 0, slot);
        }
        if (any) s.bound = true, found(s, ON_MODEL, "the picture is on the screen of every TV of that kind, says the game");
        else s.how = LAID_FLAT;
    }
    if (s.how == LAID_FLAT && !g_ways.can(FLAT)) found(s, DARK, "no picture here, only the sound");
    if (s.how != LAID_FLAT || !g_ways.ready(FLAT)) return;
    g_ways.trying(FLAT, t);
    found(s, LAID_FLAT, s.places ? "neither screen takes it: the picture is laid flat over it" : "the model has no place for a film: the picture is laid flat over it");
    flat(s, slot, t);
}
// ---- A channel ----
uint32_t pick(const Channel& c, int64_t block, int k) {
    for (int go = 0; go < 8; ++go) {
        const uint32_t clip = c.clips[mix(uint64_t(block) * 1000003 + uint64_t(k) * 131 + uint64_t(go)) % uint64_t(c.n)];
        if (there(clip)) return clip;
    }
    return 0;
}
void run(Film& f, ULONGLONG t, double now) {
    const Channel& c = kChannels[f.channel];
    const int64_t block = int64_t(std::floor(now / c.block));
    if (block != f.block) giveBack(f), f.block = block, f.k = 0, f.again = 0;  // where everybody begins
    if (f.slot < 0) {
        if (t < f.again) return;
        f.again = t + 400;
        f.clip = pick(c, f.block, f.k);
        if (!f.clip) return no("none of the films is in the game's list");
        g_ways.trying(FILM, t);
        f.slot = make(f.clip);
        if (f.slot < 0 || f.slot > 7) {
            f.slot = -1, ++f.k;
            if (++f.fails >= (g_works ? 25 : 6)) no("the game gives no film");
            return;
        }
        f.at = f.moved = t, f.look = 0, f.last = 0, f.plays = false;
        start(f.slot);
    }
    if (t >= f.look) {
        f.look = t + 100;
        const float is = howFar(f.slot);
        if (is > f.last + .001f) {
            if (!f.plays && !g_works) g_works = true, g_ways.say("YES: one of the game's own films plays, after %.1f s", (t - f.at) / 1000.f);
            f.plays = true, f.moved = t, f.fails = 0;
        }
        const bool done = f.plays && (is >= 99.5f || is < f.last - 1 || t - f.moved > 3000);
        if (!f.plays) g_ways.goesOn(FILM, t);
        if (!f.plays && t - f.at > 300) start(f.slot), f.look = t + 300;  // it may not hear it while it loads
        const bool stuck = !f.plays && t - f.at > 10000;
        f.last = is;
        if (done || stuck) {
            giveBack(f), ++f.k, f.again = 0;
            if (stuck && ++f.fails >= 2 && !g_works) no("a film is there, but it doesn't run");
            return;
        }
    }
    if (g_ways.can(SOUND) && (g_ways.ready(SOUND) && (f.plays || g_ways.tried[SOUND]))) for (On& s : f.sets) if (!s.sounds) {
        g_ways.trying(SOUND, t);
        vh::invoke<void>(0x48A2E72C85A0662Aull, f.slot, s.e, int(kNormal));
        s.sounds = true;
    }
    if (f.plays) for (On& s : f.sets) picture(s, f.slot, t);
}
// Each frame: these should play, the nearest first. True: the game's TV can't be put on at all
bool tick(const std::vector<Wish>& wishes, ULONGLONG t, double now) {
    g_ways.settle(t);
    if (wishes.empty() && g_films.empty()) return false;
    if (g_no || !g_ways.can(FILM)) { allBack(); return true; }
    std::vector<std::pair<int, std::vector<const Wish*>>> want;
    size_t n = 0;
    for (const Wish& w : wishes) {
        const int c = w.number - kGame - 1;
        if (c < 0 || c >= channels() || w.far_ > kFar || n >= kMost) continue;
        auto i = std::find_if(want.begin(), want.end(), [&](const auto& q) { return q.first == c; });
        if (i == want.end()) {
            if (want.size() >= size_t(kFilms)) continue;
            want.push_back({c, {}}), i = want.end() - 1;
        }
        i->second.push_back(&w), ++n;
    }
    for (size_t i = g_films.size(); i-- > 0;)
        if (std::none_of(want.begin(), want.end(), [&](const auto& q) { return q.first == g_films[i].channel; })) giveBack(g_films[i]), g_films.erase(g_films.begin() + long(i));
    for (const auto& q : want) {
        auto f = std::find_if(g_films.begin(), g_films.end(), [&](const Film& x) { return x.channel == q.first; });
        if (f == g_films.end()) g_films.push_back({}), f = g_films.end() - 1, f->channel = q.first;
        bool same_ = f->sets.size() == q.second.size();
        for (const Wish* w : q.second) same_ &= std::any_of(f->sets.begin(), f->sets.end(), [&](const On& s) { return s.e == w->e; });
        if (!same_) {  // another set: from the start of this film, so none keeps a sound or a picture it shouldn't
            giveBack(*f), f->again = 0;
            f->sets.clear();
            for (const Wish* w : q.second) { On s; s.e = w->e, s.key = w->key, f->sets.push_back(s); }
        }
        const size_t had = g_films.size();
        run(*f, t, now);
        if (g_no || g_films.size() != had) return true;
    }
    return false;
}
}  // namespace gametv
