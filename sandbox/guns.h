// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The physics gun, and what both guns share: aiming, what may be touched, and drawing in the world. Included by menu.h, inside its namespace.
//
// Left holds what you aim at by the spot that was hit, the wheel moves it nearer or farther, E and the mouse turn it (Shift: in steps of 45
// degrees), right freezes it, letting go throws it. R lets a frozen thing go, R twice all of them. The gun in the hands is one of the game's.
enum Gun { NO_GUN, PHYSICS_GUN, TOOL_GUN, GRAVITY_GUN };
Gun g_gun = NO_GUN;
bool g_paused = false;  // in a vehicle: the mouse is the game's
int g_inputMode = 0;    // what is asked of SandboxInput.dll this frame

// ---- Aiming -----------------------------------------------------------------------------------------------------------------
struct Hit { bool any = false; Vector3 at, normal; Entity e; };
struct View { Vector3 eye, from, dir, right; float yaw = 0; } g_view;  // from: beside you on the line of sight, so nothing behind you counts
void seeView() {
    Vector3 c, r, no;
    shownEye(&c, &r);
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const bool photo = photoEye(&no, &no) || ballEye(&no, &no);
    g_view.yaw = r.z;
    g_view.eye = c;
    g_view.dir = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x));  // radians
    g_view.right = vec(std::cos(r.z), std::sin(r.z), 0);
    g_view.from = c + g_view.dir * within(dot(p - c, g_view.dir) - .3f, 0, photo ? 0.f : sizeCamOn() ? 200.f : 15.f);
}
bool placeParked(const Entity& e);  // places.h: held still at a map that isn't there; let go it would fall in the sea
bool placePiece(const Entity& e);  // places.h: a piece of a map at sea is the world
bool floorSlab(const Entity& e);  // walk.h: a slab of a map's hidden floor
bool mapAim(const Vector3& from, const Vector3& to, Vector3* at, Vector3* normal, int* part = nullptr);  // walk.h: a mounted map's own surface; part: the moving one that was met
Entity looseOfPart(int part);  // maploose.h: what a weapon takes hold of for that part, if there is anything
std::string looseWord();       // maploose.h: for the log
std::string loosePartWord(int part);
bool mapHere();  // walk.h: on a mounted map
Vector3 mapGoal(const Entity& e, const Vector3& off);  // walk.h: as far that way as a mounted map lets it go
bool looseStandIn(const Entity& e);  // maploose.h: moves a loose thing of a map
void looseStandIns(std::vector<Entity>* out);
bool boxRay(const Entity& e, const Vector3& from, const Vector3& dir, float* in, float* out) {  // through its box as it is turned: metres to where the ray goes in (0: it starts inside) and comes out
    const Sizes s = sizesOf(keyOf(e));
    const Axes ax = axesOf(e);
    const Vector3 d = from - ENTITY::GET_ENTITY_COORDS(e, FALSE);
    const float o[3] = {dot(d, ax.r), dot(d, ax.f), dot(d, ax.u)}, v[3] = {dot(dir, ax.r), dot(dir, ax.f), dot(dir, ax.u)};
    const float lo[3] = {s.lo.x, s.lo.y, s.lo.z}, hi[3] = {s.hi.x, s.hi.y, s.hi.z};
    float a = 0, b = 1e9f;
    for (int i = 0; i < 3; ++i) {
        if (!(hi[i] > lo[i])) return false;
        if (std::fabs(v[i]) < 1e-6f) { if (o[i] < lo[i] || o[i] > hi[i]) return false; continue; }
        const float p = (lo[i] - o[i]) / v[i], q = (hi[i] - o[i]) / v[i];
        a = std::max(a, std::min(p, q)), b = std::min(b, std::max(p, q));
    }
    *in = a, *out = b;
    return a <= b;
}
Entity madeAhead(float far_, float* at) {  // the nearest thing of yours whose box the view goes through
    Entity best;
    const Entity yours = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity{};
    const auto look = [&](const Entity& e) {
        float in, out;
        if (!exists(e) || e == yours || size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - g_view.from) > far_ + 30 || !boxRay(e, g_view.from, g_view.dir, &in, &out) || in > far_ || in <= 0 || (best.valid() && in >= *at)) return;
        best = e, *at = in;
    };
    for (const Thing& t : g_made) if (t.kind != LINK) look(t.e);
    static std::vector<Entity> loose;  // and what moves a map's own loose thing: a slab may lie over it just the same
    looseStandIns(&loose);
    for (const Entity& e : loose) look(e);
    return best;
}
bool mayTouch(const Entity& e);
bool mine(const Entity& e);
bool pointedThing(const Entity& e);  // pointed.h: what hangs beside the menu
bool keptLit(const Entity& e);  // keeplit.h: the brick that keeps a map lit
bool mapLamp(const Entity& e);  // maplights.h: a lamp that lights a map
// On a map the aim goes through these as if they weren't there: the hidden floor, the map's helpers, you and what you hold. The game's ray leaves only one
// thing out, so once that is a slab it can meet you or the weapon in your hand (in the game: "That one belongs to the game" at everything on a map)
bool aimThrough(const Entity& e) {
    if (!e.valid() || mine(e) || looseStandIn(e)) return false;
    if (floorSlab(e) || e == Entity(me()) || keptLit(e) || mapLamp(e)) return true;
    return exists(e) && ENTITY::IS_ENTITY_ATTACHED(e) && ENTITY::GET_ENTITY_ATTACHED_TO(e) == Entity(me());
}
struct Saw { int slabs = 0, other = 0; Entity first; float firstAt = 0; const char* end = ""; int part = 0; } g_saw;  // the last aim, for the log
Hit aim(float far_) {
    Hit h;
    far_ *= reach();
    g_saw = Saw{};
    const Vector3 to = g_view.from + g_view.dir * far_;
    Vector3 from = g_view.from;
    Entity skip = me();
    alignas(16) uint64_t hit[2] = {}, ent[2] = {};
    alignas(16) float end[4] = {}, normal[4] = {};
    int st = 0;
    for (int tries = 0; tries < 40; ++tries) {  // the hidden floor's slabs are looked through, as if they weren't there (many can lie behind each other)
        const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, skip, 7);
        st = vh::invoke<int>(0xAEF704E212175383ull, test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);  // GET_SHAPE_TEST_RESULT
        if (st != 2 || !(hit[0] & 0xFF) || !std::isfinite(end[0] + end[1] + end[2])) break;
        Entity got; memcpy(&got, ent, sizeof ent);
        if (st == 2 && exists(got) && !floorSlab(got) && !g_saw.first.valid()) g_saw.first = got, g_saw.firstAt = size(vec(end[0], end[1], end[2]) - g_view.from);
        if (!(mapHere() ? aimThrough(got) : floorSlab(got))) break;
        ++(floorSlab(got) ? g_saw.slabs : g_saw.other);
        skip = got;
        hit[0] = 0;
        from = vec(end[0], end[1], end[2]) + g_view.dir * .02f;
        float in, out;  // on to where it comes out of that slab: only one can be skipped at a time, and two that overlap would be met in turns for ever
        if (boxRay(got, from, g_view.dir, &in, &out) && in <= 0) from = from + g_view.dir * (out + .01f);
        if (dot(from - g_view.from, g_view.dir) >= far_) break;
        hit[0] = 0;
    }
    h.at = to;
    const bool found = st == 2 && (hit[0] & 0xFF) && std::isfinite(end[0] + end[1] + end[2]);
    Entity direct;
    if (found) memcpy(&direct, ent, sizeof ent);
    Vector3 mapAt, mapUp;
    int part = 0;
    const bool onMap = mapAim(g_view.from, to, &mapAt, &mapUp, &part);
    g_saw.part = part;
    const float mapFar = onMap ? size(mapAt - g_view.from) : 1e9f;
    const Entity its = onMap && part ? looseOfPart(part) : Entity{};  // the drawn shape of a loose thing of the map: its stand-in may be smaller, and lie behind it
    if (mapHere() && (!exists(direct) || aimThrough(direct) || !(isCar(direct) || isPed(direct) || ENTITY::IS_ENTITY_AN_OBJECT(direct)) || !mayTouch(direct))) {  // a map's hidden floor may still hide a thing from the game's ray
        float ahead = 0;
        const Entity e = madeAhead(far_, &ahead);
        if (e.valid() && (ahead < mapFar + .3f || e == its) && !(exists(its) && e != its && looseStandIn(e))) {  // of the map's own the one whose shape you look at, not a stand-in's bigger box beside it
            g_saw.end = "a thing by its box";
            h.any = true, h.e = e, h.at = g_view.from + g_view.dir * ahead, h.normal = g_view.dir * -1;
            return h;
        }
    }
    if (exists(its) && (!found || mapFar < size(vec(end[0], end[1], end[2]) - g_view.from) || direct == its || aimThrough(direct) || !exists(direct))) {
        h.any = true, h.e = its, h.at = mapAt, h.normal = g_view.dir * -1, g_saw.end = "a loose thing of the map";
        return h;
    }
    if (onMap && (!found || mapFar + .3f < size(vec(end[0], end[1], end[2]) - g_view.from))) {  // the map is in front; a thing sunk in its ground a little is still met
        h.any = true, h.at = mapAt, h.normal = finite(mapUp) && size(mapUp) > .5f ? unit(mapUp) : g_view.dir * -1, g_saw.end = part ? "a door or another moving part of the map" : "the map itself";
        return h;
    }
    if (!found) return g_saw.end = "nothing", h;
    h.any = true;
    h.at = vec(end[0], end[1], end[2]);
    h.normal = vec(normal[0], normal[1], normal[2]);
    if (!finite(h.normal) || size(h.normal) < .5f) h.normal = g_view.dir * -1;
    h.normal = unit(h.normal);
    memcpy(&h.e, ent, sizeof ent);
    if (!exists(h.e) || (!isCar(h.e) && !isPed(h.e) && !ENTITY::IS_ENTITY_AN_OBJECT(h.e)) || placePiece(h.e) || (mapHere() && aimThrough(h.e))) h.e = Entity{};  // a house or the ground
    g_saw.end = h.e.valid() ? "a thing the ray met" : "the ground";
    return h;
}
bool mine(const Entity& e) {
    return std::any_of(g_made.begin(), g_made.end(), [&](const Thing& t) { return t.e == e && t.kind != LINK; });
}
const char* const kNotThat = "That one belongs to the game, so I leave it alone";
bool theirs(const Entity& e);  // things.h: a friend's
std::string whose(const Entity& e);
bool mayLend(const Entity& e);
int friendAt(const Entity& e);  // carry.h: whose body that is, or -1
std::string noCarry(int i);
bool cityKept(const Entity& e);  // keepcity.h: of the city, and kept as a mission entity while something of yours is tied to it
#include "poptype.h"
bool mayTouch(const Entity& e) {  // never who or what belongs to the story, nor what the game keeps for good or a mission has (poptype.h)
    if (!exists(e) || e == me()) return false;
    if (mine(e) || looseStandIn(e)) return true;  // before the map's helpers: those are never on the list of what you made
    if (keptLit(e) || mapLamp(e) || floorSlab(e) || pointedThing(e)) return false;
    if (cityKept(e)) return true;
    if (theirs(e)) return false;
    if (gamesOwn(e)) return false;
    auto story = [](const Entity& p) {
        if (PED::IS_PED_A_PLAYER(p)) return true;
        const uint64_t k = keyOf(p);
        for (const Item& i : g_tabs[PEOPLE].items)
            if (i.key == k) return i.special;
        return false;
    };
    if (isPed(e)) return !story(e);
    if (isCar(e)) {
        const Entity d = VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, -1);
        if (exists(d) && (gamesOwn(d) || story(d)) && !mine(d)) return false;
    }
    return true;
}

const char* ruleOf(const Entity& e) {  // for the log: which rule of mayTouch says no
    return !exists(e) ? "nothing there to take" : e == Entity(me()) ? "that is you" : mine(e) || looseStandIn(e) ? "none: it may be taken" : keptLit(e) ? "the helper that keeps a map lit" : mapLamp(e) ? "a lamp of the map" : floorSlab(e) ? "the hidden floor" :
           theirs(e) ? "a friend's" : popOf(e) == POP_KEPT ? "the game keeps it for good" : scriptsOwn(e) ? "another script's" : isPed(e) ? "one of the story, or a player" : isCar(e) ? "who drives it" : "none: it may be taken";
}
void sayRefused(const char* gun, const Hit& h) {  // on a map one line for each pull that took nothing
    static int lines = 0;
    if (!mapHere() || lines >= 300) return;
    ++lines;
    const Entity e = h.e;
    logf("%s: nothing taken on the map: met %s%s, %.1f m off, model %016llX, rule: %s; went through %d slabs and %d helpers; first real thing %016llX at %.1f m; %s; you at %.1f %.1f %.1f looking %.2f %.2f %.2f", gun, g_saw.end, g_saw.part ? loosePartWord(g_saw.part).c_str() : "", h.any ? size(h.at - g_view.from) : 0.f,
        exists(e) ? static_cast<unsigned long long>(keyOf(e)) : 0ull, ruleOf(e), g_saw.slabs, g_saw.other, exists(g_saw.first) ? static_cast<unsigned long long>(keyOf(g_saw.first)) : 0ull, g_saw.firstAt, looseWord().c_str(), g_view.from.x, g_view.from.y, g_view.from.z, g_view.dir.x, g_view.dir.y, g_view.dir.z);
}
bool mayTie(const Entity& e) { return mayTouch(e) || (theirs(e) && !isPed(e)); }
std::string notThat(const Entity& e) { return theirs(e) ? "That's " + whose(e) + ": only they can do that" : kNotThat; }

// ---- Drawing in the world -----------------------------------------------------------------------------------------------------
float g_wide = 16.f / 9;
bool onScreen(const Vector3& p, float* x, float* y) {
    if (dot(p - g_view.eye, g_view.dir) < .15f) return false;
    alignas(16) float a[4] = {}, b[4] = {};
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(p, reinterpret_cast<Any>(a), reinterpret_cast<Any>(b))) return false;
    *x = a[0];
    *y = b[0];
    return *x >= -.2f && *x <= 1.2f && *y >= -.2f && *y <= 1.2f;
}
int g_dots = 0;  // drawn this frame: there is an end to it
void stroke(const Vector3* p, int n, float thick, uint32_t color) {  // through these points. Only upright boxes can be drawn: a row of small ones
    float x0 = 0, y0 = 0;
    bool had = false;
    for (int i = 0; i < n; ++i) {
        float x, y;
        const bool on = onScreen(p[i], &x, &y);
        if (on && had) {
            const float w = (x - x0) * g_wide, h = y - y0;
            const int k = std::max(1, std::min(60, int(std::sqrt(w * w + h * h) / (thick * .7f))));
            for (int j = 0; j < k && g_dots < 4000; ++j, ++g_dots) {
                const float f = float(j) / k;
                drawRect(x0 + (x - x0) * f - thick / g_wide / 2, y0 + (y - y0) * f - thick / 2, thick / g_wide, thick, color);
            }
        }
        had = on;
        x0 = x;
        y0 = y;
    }
}
int glow() {  // a soft round light
    static int t = -2;
    if (t == -2) t = createTexture("Rykers\\glow.png");
    return t;
}
void shine(float x, float y, float high, float strong) {
    if (glow() >= 0) drawImage(glow(), x - high / g_wide / 2, y - high / 2, high / g_wide, high, strong);
}
void shineAt(const Vector3& p, float metres, float strong) {
    float x, y;
    if (onScreen(p, &x, &y)) shine(x, y, within(metres / std::max(1.f, size(p - g_view.eye)) * 1.2f, .01f, .7f), strong);
}
uint32_t gunColour(Gun g) { return g == TOOL_GUN ? 0xD8E6FFFFu : g == GRAVITY_GUN ? 0xFFB54AFFu : 0x9FE8FFFFu; }  // physics light blue, tool white-blue, gravity amber
Vector3 standInMuzzle(bool* ok);  // standin.h: the weapon's muzzle, else its front, else the hand
Vector3 muzzle() {  // about where the gun is
    bool ok = false;
    const Vector3 m = standInMuzzle(&ok);
    if (ok) return m;
    return m + g_view.right * .25f + vec(g_view.dir.x, g_view.dir.y, 0) * .45f + vec(0, 0, .25f);  // beside you
}
void beam(const Vector3& a, const Vector3& b, float strong) {  // bends: it leaves the gun straight ahead
    const float t = float(GetTickCount64() % 100000) / 1000.f, far_ = size(b - a);
    const Vector3 c = a + g_view.dir * (far_ * .55f);
    Vector3 p[26];
    for (int i = 0; i < 26; ++i) {
        const float f = i / 25.f, wave = std::sin(f * 22.f - t * 16.f) * .025f * std::sin(f * 3.14159f);
        p[i] = a * ((1 - f) * (1 - f)) + c * (2 * f * (1 - f)) + b * (f * f) + vec(0, 0, wave) + g_view.right * (wave * .8f);
    }
    float x0 = 0, y0 = 0;
    bool had = false;
    for (const Vector3& q : p) {  // the soft light around it
        float x, y;
        const bool on = onScreen(q, &x, &y);
        if (on && had) {
            const float w = (x - x0) * g_wide, h = y - y0;
            const int k = std::max(1, std::min(14, int(std::sqrt(w * w + h * h) / .012f)));
            for (int j = 0; j < k; ++j) shine(x0 + (x - x0) * j / k, y0 + (y - y0) * j / k, .034f, .34f * strong);
        }
        had = on;
        x0 = x;
        y0 = y;
    }
    stroke(p, 26, .0035f, gunColour(g_gun));
}
void light(const Vector3& p, int r, int g, int b, float far_, float strong) { GRAPHICS::DRAW_LIGHT_WITH_RANGE(p, r, g, b, far_, strong); }  // one frame, in candela
void glowLight(const Vector3& p, int r, int g, int b, float far_, float strong);  // lights.h: stronger by day
void crosshair() {  // where you aim
    const float s = .0022f;
    drawRect(.5f - s / g_wide, .5f - s, 2 * s / g_wide, 2 * s, 0xFFFFFFE0u);
    for (float d : {-.011f, .011f}) {
        drawRect(.5f + d / g_wide - s / g_wide / 2, .5f - s / 2, s / g_wide, s, 0xFFFFFFA0u);
        drawRect(.5f - s / g_wide / 2, .5f + d - s / 2, s / g_wide, s, 0xFFFFFFA0u);
    }
}

// ---- Holding ----------------------------------------------------------------------------------------------------------------
bool leaveFrozen(const Entity& e);  // things.h: a friend's, so their game does it
struct Held {
    Entity e;
    bool ped = false;
    Vector3 spot, last;  // where it is held, in its own directions; where that was
    float far_ = 0, yaw = 0, off = 0;
    Axes want;
    ULONGLONG since = 0, stuck = 0, wild = 0, knocked = 0;
    int way = 0;  // 0: by its speed, 1: by pushing, 2: put there
} g_held;
bool g_noGrab = false;  // the button has to be let go first
bool holding() { return g_held.e.valid(); }
void letGo() {
    if (!holding()) return;
    if (exists(g_held.e) && g_held.way == 2) wake(g_held.e);
    g_held = Held{};
}
void grab() {
    const Hit h = aim(150.f);
    if (!h.any || !exists(h.e)) return;
    const int who = friendAt(h.e);
    const Entity e = who >= 0 ? h.e : rootOf(h.e);
    if (who >= 0) {
        const std::string no = noCarry(who);
        if (!no.empty()) return g_noGrab = true, notify(no.c_str());
    } else if (!(mayTouch(e) || mayLend(e)) || !(mayTouch(h.e) || mayLend(h.e))) {
        g_noGrab = true;
        for (const Entity& x : {h.e, e}) {  // what it was, for the log
            logf("guns: not to be held: %016llX (%llX %llX), %.1f m off, kind %d, population %d, mission %d: you %d, slab %d, brick %d, lamp %d, yours %d, the game's %d", static_cast<unsigned long long>(keyOf(x)),
                static_cast<unsigned long long>(x.a), static_cast<unsigned long long>(x.b), size(h.at - g_view.from), isPed(x) ? 0 : isCar(x) ? 1 : 2, int(ENTITY::GET_ENTITY_POPULATION_TYPE(x)), ENTITY::IS_ENTITY_A_MISSION_ENTITY(x) != FALSE,
                x == Entity(me()), floorSlab(x), keptLit(x), mapLamp(x), mine(x), gamesOwn(x));
            if (h.e == e) break;
        }
        sayRefused("guns", h);
        static Entity told;  // the same thing again and again: said once
        const char* const no = theirs(e) ? "Your double only copies you: that's not a thing to hold" : kNotThat;
        return e == told ? notifyOnce(no) : (told = e, notify(no));
    }
    if (isCar(e) && PED::IS_PED_IN_VEHICLE(me(), e, FALSE, FALSE, FALSE)) return;
    g_held = Held{};
    g_held.e = e;
    g_held.ped = isPed(e);
    g_held.far_ = std::max(1.5f * reach(), dot(h.at - g_view.from, g_view.dir));
    g_held.yaw = g_view.yaw;
    g_held.since = GetTickCount64();
    if (who < 0) freeze(e, false);
    if (g_held.ped) {
        knock(e);
        g_held.knocked = g_held.since;
    }
    g_held.spot = into(e, h.at);
    g_held.last = h.at;
    g_held.want = axesOf(e);
    if (!g_held.ped && (mine(e) || looseStandIn(e))) {  // many props can't be woken: those are carried at once, without trying the other ways first
        const Fixed f = fixedBy(e);
        if (f.type == 4 && f.kind > 1) g_held.way = 2;
    }
    logf("guns: holding %016llX at %.1f m, way %d", static_cast<unsigned long long>(keyOf(e)), g_held.far_, g_held.way);
}
Axes stepped(const Axes& a) {  // to the next 45 degrees
    const float q = 3.14159265f / 4;
    const Vector3 r = angles(a);
    const float x = std::round(r.x / q) * q, y = std::round(r.y / q) * q, z = std::round(r.z / q) * q;
    Axes b = turned(kUpright, vec(0, y, 0));  // order 2: around its front, then its right, then upright
    b = turned(b, vec(x, 0, 0));
    return turned(b, vec(0, 0, z));
}
void hold(ULONGLONG t) {
    Held& h = g_held;
    const float yaw = g_view.yaw - h.yaw;  // it turns along with you
    h.yaw = g_view.yaw;
    h.want = square(turned(h.want, vec(0, 0, yaw)));
    if (GetAsyncKeyState('E') < 0 && !h.ped) {
        g_inputMode = INPUT_TURN;
        float x = 0, y = 0;
        if (g_input.moved) g_input.moved(&x, &y);
        h.want = square(turned(turned(h.want, vec(0, 0, x * .006f)), g_view.right * (y * -.006f)));
    } else g_inputMode = INPUT_HOLD;
    const Axes want = g_inputMode == INPUT_TURN && GetAsyncKeyState(VK_SHIFT) < 0 ? stepped(h.want) : h.want;

    Body& b = *body(h.e);
    const Vector3 at = outOf(h.e, h.spot), goal = g_view.from + g_view.dir * h.far_, off = mapGoal(h.e, goal - at);
    if (h.ped && t - h.knocked > 1500) {  // stays limp
        knock(h.e);
        h.knocked = t;
    }
    // Does it come along? If not by its speed, then by pushing it, then by putting it there.
    const float far_ = size(off), went = size(at - h.last);
    if (far_ < .6f || went > .02f) h.stuck = t;
    if (!h.stuck) h.stuck = t;
    if (t - h.stuck > (h.ped ? 900u : 300u) && h.way < 2 && !(h.way == 1 && !h.ped && !mine(h.e) && !looseStandIn(h.e))) {
        ++h.way;
        h.stuck = t;
        logf("guns: it doesn't move by %s: next way", h.way == 1 ? "its speed" : "pushing");
        wake(h.e);
    }
    h.last = at;
    const Vector3 turn = turnTo(b.ax, want), w = atMost(turn * 10.f, 12.f), v = atMost(off * 11.f, 32.f);
    if (!h.ped && !h.way) {  // and does it turn the right way? Only what moves by itself can tell
        const float a = size(turn);
        if (a < .5f || a < h.off - .004f) h.wild = t;
        if (!h.wild) h.wild = t;
        if (t - h.wild > 1200 && g_spinWay < 2) {
            ++g_spinWay;
            h.wild = t;
            logf("guns: turning it doesn't work this way: next way (%d)", g_spinWay);
        }
        h.off = a;
    }
    if (h.way == 2) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(h.e, outOf(h.e, vec(0, 0, 0)) + atMost(off * .45f, 4.f), TRUE, TRUE, FALSE, -1.f);
        ENTITY::SET_ENTITY_VELOCITY(h.e, vec(0, 0, 0));
    } else if (h.way == 1) {
        const Vector3 f = atMost((v - b.v) * 1.2f, 25.f);
        ENTITY::APPLY_FORCE_TO_ENTITY(h.e, 1, f, vec(0, 0, 0), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
    }
    if (h.way != 1 && !h.ped) {
        if (g_spinWay < 2 && !h.way) b.w = w;
        else if (size(turn) > .004f) ENTITY::SET_ENTITY_ROTATION(h.e, angles(turned(b.ax, turn * .45f)), 2, TRUE);
    }
    if (h.way == 0) b.v = h.ped ? v : v - cross(g_spinWay < 2 ? w : vec(0, 0, 0), at - b.mid);
    b.light *= .02f;  // ropes on it pull the other end, not your hand
    b.still = 0;
    beam(muzzle(), at, 1);
    const float puls = 1 + .12f * std::sin(float(t % 10000) / 90.f);
    shineAt(at, .9f * puls, .75f);
    shineAt(b.mid, size(sizesOf(keyOf(h.e)).hi - sizesOf(keyOf(h.e)).lo) * 1.3f * puls, .28f);
    glowLight(at + g_view.dir * -.4f, 80, 190, 255, 6.f, 4.f);
}
void thaw(ULONGLONG t) {  // R
    static ULONGLONG last = 0;
    if (t - last < 500) {
        int n = 0;
        const std::vector<Entity> all = g_frozen;
        for (const Entity& e : all)
            if (exists(e) && !placeParked(e)) freeze(e, false), ++n;
        last = 0;
        if (!n) return notifyOnce("Nothing is frozen");
        char m[60];
        snprintf(m, sizeof m, "Let go of %d frozen thing%s", n, n == 1 ? "" : "s");
        return notify(m);
    }
    last = t;
    const Hit h = aim(150.f);
    if (h.any && exists(h.e) && has(g_frozen, rootOf(h.e))) sounds::play(sounds::CHIRP), freeze(rootOf(h.e), false);
}
void physicsGun(bool left, bool rightHit, bool rHit, int wheel, ULONGLONG t) {
    static ULONGLONG since = 0;  // the button is down, and nothing is held
    if (!left) g_noGrab = false, since = 0;
    if (holding() && !exists(g_held.e)) logf("guns: what you held is gone"), g_held = Held{};
    if (holding() && !left) letGo();
    if (!holding() && left && !g_noGrab) {
        grab();
        if (!holding()) {  // nothing there: a short beam
            const Hit h = aim(150.f);
            if (!since) since = t;
            else if (since != 1 && t - since > 600 && !g_noGrab) since = 1, sayRefused("guns", h);
            beam(muzzle(), h.any ? h.at : g_view.from + g_view.dir * (25 * reach()), .4f);
        }
    }
    if (holding()) {
        if (wheel) g_held.far_ = within(g_held.far_ * (wheel > 0 ? 1.12f : 1 / 1.12f), 1.5f * reach(), 150.f * reach());
        if (rightHit) {
            const Entity e = g_held.e;
            g_held = Held{};
            g_noGrab = true;
            sounds::play(sounds::BLIP);
            if (!leaveFrozen(e)) freeze(e, true);
            shineAt(ENTITY::GET_ENTITY_COORDS(e, FALSE), 3.f, 1.f);
            return;
        }
        hold(t);
    } else if (rHit) thaw(t);
}
#include "gravity.h"
#include "falling.h"
