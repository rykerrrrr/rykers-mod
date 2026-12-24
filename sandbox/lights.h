// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Lights. Included by tools.h, before the things with a job.
//
// A light of the Light tool is a real lamp of the game's: a lamp model has its light in it, the game keeps that on by itself, and three commands change its colour,
// its strength and how far it reaches. A light that is drawn instead (DRAW_LIGHT_WITH_RANGE) lasts one frame, so it flickers whenever our tick misses one; it is
// only used where no lamp will do. Things without a light of their own (the beach ball, the candle..) get a small bulb on top, made by each player's game for itself.
// Strength is in candela, as in the game's own lamps: a bulb 64, a street lamp 640, the strongest of all 100000. Daylight is some hundred times a street lamp, and the
// picture gets darker by as much, so by day the same light needs far more. Lamps the game turns off by day (the disco ball's own light is one) aren't used at all.
struct LampLook { const char* model; Vector3 at, to; uint8_t fade; bool hangs; };  // at: where its light is, to: which way it shines (none: all around), fade: how many metres away the game puts it out
constexpr int kFirstLamp = 4;  // the ones before have no light of their own (or one that is off by day)
const LampLook kLampLooks[] = {
    {"prop_am_beachball_01a", {}, {}, 0, false}, {"prop_am_disco_ball_03d", {}, {}, 0, false}, {"prop_am_candle_01a", {}, {}, 0, false}, {"prop_am_bowling_ball_01a", {}, {}, 0, false},
    {"prop_am_light_floor_torchiere_01a", vec(0, 0, 1.46f), {}, 14, false},
    {"prop_am_light_lantern_01b", vec(0, 0, .11f), {}, 20, false},
    {"prop_am_streetlight_08a", vec(0, 0, 4.43f), {}, 50, false},
    {"prop_am_pathlight_05a", vec(0, 0, 1.08f), {}, 40, false},
    {"prop_am_ceilinglight_05a", vec(0, 0, -.17f), {}, 30, true},
    {"prop_am_worklight_03a", vec(0, -.11f, .81f), vec(0, -1, .1f), 30, false},
    {"prop_am_floorlight_04a", vec(0, -.07f, .41f), vec(0, -.6f, .8f), 30, false},
    {"prop_am_dj_light_01a", vec(0, -.01f, .22f), vec(0, -.91f, .41f), 30, false},
    {"prop_am_light_stage_01a", vec(0, .05f, -.2f), vec(0, -.92f, -.39f), 30, true}};
constexpr int kLampCount = int(sizeof kLampLooks / sizeof *kLampLooks);
const LampLook kBulbs[] = {{"prop_am_light_socket_01a", vec(0, 0, -.13f), {}, 30, true}, {"prop_am_ceilinglight_05a", vec(0, 0, -.17f), {}, 30, true}, {"prop_am_light_lantern_01b", vec(0, 0, .11f), {}, 20, false}};  // the first the game will make
const LampLook* lampLook(uint64_t key) {  // a model with a light of its own
    static uint64_t keys[kLampCount] = {};
    if (!keys[0]) for (int i = 0; i < kLampCount; ++i) keys[i] = modelKey(kLampLooks[i].model);
    for (int i = kFirstLamp; i < kLampCount; ++i) if (keys[i] == key) return &kLampLooks[i];
    return nullptr;
}
constexpr size_t kMostLit = 24;       // at once, the nearest first
constexpr float kMostCandela = 1e6f;
constexpr uint64_t kLightReach = 0x448FEFF7E78952C7ull;  // has no name yet: writes the same field of a lamp's light as DRAW_LIGHT_WITH_RANGE's range

// ---- How strong ----
// s[5] of a light says which scale its s[3] is in: 0 the first one (.5 to 20, in saved builds), 1 this one (1 to 100).
float brightOf(const float* s) { return s[5] >= 1 ? within(s[3], 1, 100) : within(10 + s[3] * 4, 1, 100); }
float g_day = 0;       // 0 at night, 1 by day, in between at dawn and dusk
bool g_indoors = false, g_rains = false;
float daylight(bool inside) { return std::pow(inside ? 3.f : g_rains ? 150.f : 300.f, g_day); }  // how many times more it takes
float candela(float bright, bool inside) { return std::min(.8f * bright * bright * daylight(inside), kMostCandela); }
void lookOutside(ULONGLONG t) {
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 500;
    const float h = float(CLOCK::GET_CLOCK_HOURS()) + float(CLOCK::GET_CLOCK_MINUTES()) / 60;
    g_day = within(std::min((h - 5.5f) / 2.5f, (20.5f - h) / 2.5f), 0, 1);
    g_indoors = INTERIOR::GET_INTERIOR_FROM_ENTITY(me()) != 0;
    const float rain = MISC::GET_RAIN_LEVEL();
    g_rains = std::isfinite(rain) && rain > .1f;
}

// ---- Whether our tick keeps up with the game's frames. If it doesn't, a drawn light flickers: then it stays faint ----
int g_ticksIn = 0, g_framesIn = 0;
bool g_steady = true;
void countFrames(ULONGLONG t) {
    static int first = 0, last = 0, ticks = 0, good = 0;
    static ULONGLONG since = 0;
    const int f = MISC::GET_FRAME_COUNT();
    if (!since || f < last || t - since > 20000) first = f, ticks = 0, since = t;
    else if (f != last) ++ticks;
    last = f;
    if (t - since < 4000) return;
    g_framesIn = f - first, g_ticksIn = ticks;
    good = g_framesIn <= 0 || g_ticksIn * 100 >= g_framesIn * 99 ? good + 1 : 0;
    if (g_framesIn > 0 && g_ticksIn * 100 < g_framesIn * 97) g_steady = false;
    else if (good > 1) g_steady = true;  // only after twice: at the edge it would go up and down
    first = f, ticks = 0, since = t;
}
// A glow of a gun, a rocket, a fire: drawn. strong: 3 a button, 12 a blast.
void glowLight(const Vector3& p, int r, int g, int b, float far_, float strong) { light(p, r, g, b, far_, strong * 15 * (g_steady ? std::pow(30.f, g_indoors ? g_day * .3f : g_day) : 1)); }

// ---- What is really in the lamp. Read from build 1.0.2.1, and on no other: usable() ----
struct LampRead { int lights = -1; float reach = 0, strong = 0; uint32_t colour = 0; uint64_t record = 0; bool placed = false; Vector3 at; };  // lights -1: can't be told, 0: none. at: where the game itself has the light, if placed
constexpr uint64_t kLightTables = 0xABBF3B0;
LampRead readLamp(const Entity& e) {
    LampRead r;
    const Fixed f = fixedBy(e);
    if (!f.thing) return r;
    r.lights = 0;
    const uint32_t h = rd32(f.thing + 0x9C);
    const uint64_t table = g_base + kLightTables + (h >> 17 & 31) * 0x238ull;
    if (!readable(table, 0x64)) return r;
    const uint32_t wide = rd32(table + 0x14), b = *reinterpret_cast<uint8_t*>(table + 0x60);
    const uint64_t slots = rd64(table + 0x20), pools = rd64(table + 0x30);
    if (!wide || wide > 256 || b >= wide || !slots || !pools) return r;
    const uint64_t at = slots + (uint64_t(h & 0x1FFFF) * wide + b) * 2;
    if (!readable(at, 2) || *reinterpret_cast<uint16_t*>(at) == 0xFFFF) return r;
    const uint64_t pool = rd64(pools + b * 16ull), big = rd64(pools + b * 16ull + 8) & 0xFFFFFFFFu, part = pool ? pool + big * *reinterpret_cast<uint16_t*>(at) : 0;
    const uint64_t list = part ? rd64(part + 0x30) : 0;
    const uint32_t n = part ? rd32(part + 0x2C) : 0;
    if (!list || !n || n > 32) return r;
    const uint64_t one = rd64(list), rec = one ? rd64(one + 0xE0) : 0;
    if (!rec || !readable(one + 0xF8, 4) || !readable(rec, 0x130)) return r;
    const uint8_t type = *reinterpret_cast<uint8_t*>(rec + 0x11D);
    const float reach = *reinterpret_cast<float*>(rec + 0x0C), strong = *reinterpret_cast<float*>(rec + 0x2C);
    if ((type != 1 && type != 2 && type != 4 && type != 32) || !std::isfinite(reach) || !std::isfinite(strong)) return r;
    r.lights = int(n), r.reach = reach, r.strong = strong, r.colour = rd32(rec + 0x3C);
    if (rd32(one + 0xF8) & 0x40) r.record = rec;  // this lamp's own: before the first change it is shared by all of its kind
    if (type != 2 && type != 4 && readable(one + 0x100, 0x20)) {  // its box in the world, made anew when its lamp moves (0x1DF2A0): a cube round the light (0x55BFCC0), so its middle is where the light is
        const float* const lo = reinterpret_cast<const float*>(one + 0x100), * const hi = lo + 4;
        const float w = hi[0] - lo[0];
        r.placed = std::isfinite(w) && w > .1f && w < 1000 && std::fabs(hi[1] - lo[1] - w) < .02f && std::fabs(hi[2] - lo[2] - w) < .02f;
        if (r.placed) r.at = vec((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
    }
    return r;
}
// The game puts a lamp's light out some metres away (14 for a floor lamp, 50 for a street lamp). The byte that says so is only changed if it holds what this model has.
constexpr uint8_t kFarFade = 150;
bool seenFar(const LampRead& r, uint8_t fade) {
    if (!r.record || !fade) return false;
    uint8_t* const p = reinterpret_cast<uint8_t*>(r.record + 0x11A);
    if (*p == fade) *p = kFarFade;
    return *p == kFarFade;
}

// ---- The lamps ----
struct Lamp {
    Entity e, bulb;
    const LampLook* look = nullptr;  // of whichever of the two shines
    Link weld;
    float bright = 0, reach = 0, strong = 0, far_ = 0;
    int r = 0, g = 0, b = 0;
    bool on = false, lit = false, inside = false, drawn = false, wide = false, told = false, seesIt = false, noBulb = false, asked = false;
    float sentI = -1, sentR = -1;
    uint32_t sentC = 1;
    ULONGLONG seen = 0, since = 0, next = 0, again = 0, look_ = 0, see = 0, tryBulb = 0;
};
std::unordered_map<uint64_t, Lamp> g_lamps;
int g_lampLines = 0;
int sharedNo(const Entity& e);  // things.h: the same number at all players, -1: it isn't shared
bool clearTo(const Vector3& to, const Entity& not_);  // tv.h
void put(const Entity& e, const Vector3& at, const Axes& ax);
const Entity& shines(const Lamp& l) { return l.bulb.valid() ? l.bulb : l.e; }
const Axes kOver = {{1, 0, 0}, {0, -1, 0}, {0, 0, -1}};  // upside down
bool isBulb(const Lamp& l) { return l.bulb.valid() && exists(l.bulb) && std::any_of(std::begin(kBulbs), std::end(kBulbs), [&](const LampLook& b) { return keyOf(l.bulb) == modelKey(b.model); }); }  // a number may be somebody else's after a load
void dropBulb(Lamp& l) {
    if (isBulb(l)) removeIt(l.bulb, PROP);
    l.bulb = Entity{};
    l.sentI = -1, l.told = l.wide = false;
}
void makeBulbs() {  // for those that have no light: one after the other, on the worker fiber
    static bool busy = false;
    static int which = 0;
    const ULONGLONG t = GetTickCount64();
    if (busy && g_builds.empty() && t > g_jobUntil + 30000) busy = false;  // the job was thrown away
    if (busy || g_builds.size() >= 8) return;
    std::vector<uint64_t> want;
    for (auto& i : g_lamps) if (!i.second.look && !i.second.bulb.valid() && i.second.lit && t >= i.second.tryBulb) want.push_back(i.first);
    if (want.empty()) return;
    busy = true;
    g_builds.push_back([want] {
        for (const uint64_t id : want) {
            auto i = g_lamps.find(id);
            if (i == g_lamps.end() || !exists(i->second.e)) continue;
            const Entity on = i->second.e;
            const Sizes s = sizesOf(keyOf(on));
            Entity e;
            for (; which < int(sizeof kBulbs / sizeof *kBulbs); ++which) {
                const uint64_t key = modelKey(kBulbs[which].model);
                if (!loadModel(key)) continue;
                const bool ok = makeThing(key, outOf(on, vec(0, 0, s.hi.z + .1f)), &e) && exists(e);
                vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
                if (ok) break;
            }
            i = g_lamps.find(id);  // making it took some frames
            if (!exists(e)) {
                if (i != g_lamps.end()) i->second.tryBulb = GetTickCount64() + 20000, i->second.noBulb = true;
                logf("light: no bulb could be made, so it is drawn");
                which = 0;
                break;
            }
            if (i == g_lamps.end() || !exists(on) || i->second.bulb.valid()) { removeIt(e, PROP); continue; }
            Lamp& l = i->second;
            const LampLook& b = kBulbs[which];
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
            ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);  // neither the guns nor what it stands on feel it
            l.bulb = e;
            l.noBulb = false;
            l.weld = Link{};
            l.weld.kind = L_WELD;
            l.weld.a = e, l.weld.b = on;
            l.weld.la = vec((s.lo.x + s.hi.x) / 2, (s.lo.y + s.hi.y) / 2, s.hi.z - (b.hangs ? 0 : sizesOf(modelKey(b.model)).lo.z));
            l.weld.way = b.hangs ? kOver : kUpright;
            stick(l.weld);
            l.weld.look = GetTickCount64() + 150;
            l.sentI = -1, l.told = l.wide = false, l.since = GetTickCount64();
        }
        busy = false;
    });
}
// What a light should be, told every frame by its owner's device or a friend's copy of it. s: red, green, blue, brightness, reach, scale.
void lampWants(const Entity& e, const float* s, bool on, bool changes, ULONGLONG t) {
    Lamp& l = g_lamps[e.a];
    if (!(l.e == e)) dropBulb(l), l = Lamp{}, l.e = e, l.look = lampLook(keyOf(e)), l.since = t, l.again = t;
    l.seen = t;
    l.on = on;
    l.bright = brightOf(s);
    l.reach = within(s[4], 1, 60);
    l.r = int(within(s[0], 0, 255)), l.g = int(within(s[1], 0, 255)), l.b = int(within(s[2], 0, 255));
    if (!changes) return;
    FILETIME f;
    GetSystemTimeAsFileTime(&f);  // the computer's clock: friends see the same colour at the same time
    const uint64_t ms = (uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime) / 10000;
    const int no = sharedNo(e);
    rainbow(float((ms + (no >= 0 ? uint64_t(no) : e.a) * 977) % 6000) / 6000.f, &l.r, &l.g, &l.b);
}
Vector3 lampAt(const Lamp& l) {  // where its light is. Never where you stand: that made it wander
    if (l.look) return outOf(l.e, l.look->at);
    const Sizes s = sizesOf(keyOf(l.e));
    return outOf(l.e, vec((s.lo.x + s.hi.x) / 2, (s.lo.y + s.hi.y) / 2, s.hi.z + .2f));
}
void setLamp(Lamp& l, const Entity& e, float strong, ULONGLONG t) {
    const uint32_t c = uint32_t(l.r) << 16 | uint32_t(l.g) << 8 | uint32_t(l.b);
    const bool all = t >= l.again;  // now and then anew: the game may have made the lamp afresh, or an outbreak's blackout put it out
    if (all) l.again = t + (l.told ? 2000 : 400);
    if (all || c != l.sentC) GRAPHICS::_SET_LIGHTS_COLOR_FOR_ENTITY(e, l.r, l.g, l.b);
    if (all || std::fabs(strong - l.sentI) > l.sentI * .01f) GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(e, strong);
    if (all || l.reach != l.sentR) vh::invoke<void>(kLightReach, e, l.reach);
    l.sentC = c, l.sentI = strong, l.sentR = l.reach;
}
void checkLamp(Lamp& l, const Entity& e, ULONGLONG t) {  // did it take?
    if (t < l.look_) return;
    l.look_ = t + (l.told ? 2000 : 250);
    const LampRead r = readLamp(e);
    const uint8_t fade = l.bulb.valid() ? uint8_t(30) : l.look ? l.look->fade : uint8_t(0);
    const bool took = r.lights > 0 && std::fabs(r.strong - l.sentI) <= 1 + l.sentI * .02f;
    if (took) l.wide = seenFar(r, fade);
    const bool was = l.drawn;
    if (took) l.drawn = false;
    else if (r.lights >= 0 && l.far_ < 60 && t - l.since > 3000) l.drawn = true;
    else if (r.lights < 0) l.drawn = true;  // another build of the game, and nothing can be told: both
    if ((took && !l.told) || was != l.drawn) {
        if (g_lampLines++ < 30) logf("light: %s: %d light%s in it, strength %.0f (wanted %.0f), reach %.1f (wanted %.1f), %s, from %.0f m, %s", l.bulb.valid() ? "a bulb on top" : "a lamp", r.lights, r.lights == 1 ? "" : "s", r.strong, l.sentI, r.reach, l.reach, l.wide ? "seen from far" : "fades as the game's do", l.far_, took ? "it took" : "drawn instead");
    }
    l.told = took;
}
void lampsTick(ULONGLONG t) {
    countFrames(t);
    lookOutside(t);
    std::vector<std::pair<float, Lamp*>> by;
    for (auto i = g_lamps.begin(); i != g_lamps.end();) {
        Lamp& l = i->second;
        if (t - l.seen > 1000 || !exists(l.e)) {
            dropBulb(l);
            i = g_lamps.erase(i);
            continue;
        }
        l.far_ = size(ENTITY::GET_ENTITY_COORDS(l.e, FALSE) - g_view.eye);
        if (l.bulb.valid() && !exists(l.bulb)) l.bulb = Entity{}, l.told = false;
        if (l.on) by.push_back({l.far_ * (l.lit ? .85f : 1.f), &l});  // what is lit stays lit: two at the edge would take turns
        else l.lit = false;
        ++i;
    }
    std::sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < by.size(); ++i) by[i].second->lit = i < kMostLit;
    int drawn = 0, took = 0;
    for (auto& i : g_lamps) {
        Lamp& l = i.second;
        const bool has = l.look || l.bulb.valid();
        const Entity e = shines(l);
        if (l.bulb.valid()) {
            if (l.weld.kind == L_WELD) checkWeld(l.weld, t);
            else if (!ENTITY::IS_ENTITY_ATTACHED(e)) put(e, outOf(l.e, l.weld.la), outside(l.weld.way, axesOf(l.e)));
        }
        if (t >= l.next) {
            l.next = t + 100;
            if (t >= l.again) l.inside = INTERIOR::GET_INTERIOR_FROM_ENTITY(l.e) != 0;
            const float want = l.lit ? candela(l.bright, l.inside || (g_indoors && l.far_ < 40)) : 0;
            l.strong = want <= 0 || l.strong <= 0 || std::fabs(want / l.strong - 1) < .02f ? want : l.strong * within(want / l.strong, .7f, 1.4f);  // through a door, or at dawn: no jump
            if (has) setLamp(l, e, l.strong, t);
        }
        if (!l.lit) continue;
        if (has) checkLamp(l, e, t);
        else l.drawn = l.noBulb;
        took += l.told, drawn += l.drawn;
        if (l.far_ > 250) continue;
        const Vector3 at = lampAt(l), to = l.look && size(l.look->to) > 0 ? axesOf(l.e).out(unit(l.look->to)) : vec(0, 0, 0);
        const bool far_ = l.told && !l.wide && l.look && l.far_ > l.look->fade * .85f;  // the game's own light is out from here
        if (l.drawn || (far_ && g_steady)) light(at + to * .35f, l.r, l.g, l.b, l.reach, g_steady ? l.strong : std::min(l.strong, 60.f));
        if (l.far_ < 120 && g_dots < 4000) {  // so that you see by day too that it is on
            if (t >= l.see) l.see = t + 250 + i.first % 5 * 20, l.seesIt = clearTo(at + to * .1f, e);
            const float faces = size(to) > 0 ? within(dot(to, unit(g_view.eye - at)) * 1.5f, .1f, 1) : 1;
            if (l.seesIt) shineAt(at, (.25f + .006f * l.bright) * faces, (.2f + .4f * g_day) * faces * within(l.bright / 30, .3f, 1));
        }
    }
    makeBulbs();
    static ULONGLONG say = 0;
    static int lines = 0;
    if (by.empty()) say = std::max(say, t + 5000);
    else if (t >= say && lines++ < 40) {
        say = t + 60000;
        logf("light: %zu on, %zu lit, %d took, %d drawn; hour %d, day %.2f, %s%s; our tick saw %d of %d frames", by.size(), std::min(by.size(), kMostLit), took, drawn, int(CLOCK::GET_CLOCK_HOURS()), g_day, g_indoors ? "indoors" : "outdoors", g_rains ? ", rain" : "", g_ticksIn, g_framesIn);
    }
}
void lampsOver() {  // leaving: the bulbs aren't in the list of what you made
    const bool loading = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE;
    for (auto& i : g_lamps) if (!loading) dropBulb(i.second);  // also where what was under it has just been removed
    g_lamps.clear();
}
