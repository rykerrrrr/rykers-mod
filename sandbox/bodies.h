// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Things as bodies with a weight: where they are, how they move and spin, and joints between them. Included by menu.h, inside its namespace.
//
// The game has ropes and joints of its own, but no known command for them. So the guns and tools change the speed and the spin of things, once a
// frame: what each joint wants is worked out first (joints() below, the usual way of games: small pushes, a few rounds), then
// SET_ENTITY_VELOCITY and SET_ENTITY_ANGULAR_VELOCITY are called once for each thing. The game does the rest: falling, bumping, rolling.
Vector3 operator+(const Vector3& a, const Vector3& b) { return vec(a.x + b.x, a.y + b.y, a.z + b.z); }
Vector3 operator-(const Vector3& a, const Vector3& b) { return vec(a.x - b.x, a.y - b.y, a.z - b.z); }
Vector3 operator*(const Vector3& a, float k) { return vec(a.x * k, a.y * k, a.z * k); }
float dot(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector3 cross(const Vector3& a, const Vector3& b) { return vec(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
float size(const Vector3& a) { return std::sqrt(dot(a, a)); }
Vector3 unit(const Vector3& a) { const float l = size(a); return l > 1e-6f ? a * (1 / l) : vec(0, 0, 1); }
Vector3 atMost(const Vector3& a, float most) { const float l = size(a); return l > most ? a * (most / l) : a; }
bool finite(const Vector3& a) { return std::isfinite(a.x + a.y + a.z); }
float within(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
Vector3 turned(const Vector3& a, const Vector3& by) {  // by: an axis, as long as the angle
    const float angle = size(by);
    if (angle < 1e-6f) return a;
    const Vector3 n = by * (1 / angle);
    return a * std::cos(angle) + cross(n, a) * std::sin(angle) + n * (dot(n, a) * (1 - std::cos(angle)));
}
struct Axes {  // which way a thing's right, front and top point
    Vector3 r, f, u;
    Vector3 out(const Vector3& a) const { return r * a.x + f * a.y + u * a.z; }            // from the thing's own directions to the world's
    Vector3 in(const Vector3& a) const { return vec(dot(a, r), dot(a, f), dot(a, u)); }  // and back
};
const Axes kUpright = {vec(1, 0, 0), vec(0, 1, 0), vec(0, 0, 1)};
Axes turned(const Axes& a, const Vector3& by) { return {turned(a.r, by), turned(a.f, by), turned(a.u, by)}; }
Axes square(const Axes& a) {  // straightened after many small turns
    const Vector3 u = unit(a.u), r = unit(cross(a.f, u));
    return {r, cross(u, r), u};
}
Axes standing(const Vector3& up, const Vector3& front) {  // on a surface
    const Vector3 u = unit(up);
    Vector3 f = front - u * dot(front, u);
    if (size(f) < .05f) f = std::fabs(u.x) < .8f ? vec(1, 0, 0) - u * u.x : vec(0, 1, 0) - u * u.y;
    f = unit(f);
    return {cross(f, u), f, u};
}
Vector3 turnTo(const Axes& a, const Axes& b) {  // the turn from a to b
    const Vector3 s = (cross(a.r, b.r) + cross(a.f, b.f) + cross(a.u, b.u)) * .5f;
    const float c = (dot(a.r, b.r) + dot(a.f, b.f) + dot(a.u, b.u) - 1) * .5f, l = size(s);
    if (l > 1e-4f) return s * (std::atan2(l, c) / l);
    if (c > 0) return s;  // very small: the sine is the angle
    return (dot(a.u, b.u) > 0 ? a.u : dot(a.f, b.f) > 0 ? a.f : a.r) * 3.14159f;  // right round: any axis that stays
}
Axes inside(const Axes& a, const Axes& of) { return {of.in(a.r), of.in(a.f), of.in(a.u)}; }  // a, as seen from of
Axes outside(const Axes& a, const Axes& of) { return {of.out(a.r), of.out(a.f), of.out(a.u)}; }
Vector3 angles(const Axes& a) { return vec(std::asin(within(a.f.z, -1, 1)), std::atan2(-a.r.z, a.u.z), std::atan2(-a.f.x, a.f.y)); }  // the game's, order 2, radians

// ---- The game's things ------------------------------------------------------------------------------------------------------
Vector3 outOf(const Entity& e, const Vector3& own) { return ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e, own); }
Vector3 into(const Entity& e, const Vector3& world) { return ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS(e, world); }
Axes axesOf(const Entity& e) {
    const Vector3 o = outOf(e, vec(0, 0, 0));
    return square({unit(outOf(e, vec(10, 0, 0)) - o), unit(outOf(e, vec(0, 10, 0)) - o), unit(outOf(e, vec(0, 0, 10)) - o)});
}
uint64_t keyOf(const Entity& e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }  // GET_ENTITY_MODEL
struct Sizes { Vector3 lo, hi; };
Sizes sizesOf(uint64_t key) {
    static std::unordered_map<uint64_t, Sizes> known;
    const auto it = known.find(key);
    if (it != known.end()) return it->second;
    alignas(16) float a[8] = {}, b[8] = {};
    vh::invoke<void>(0x2FAB58182347222Aull, key, reinterpret_cast<Any>(a), reinterpret_cast<Any>(b));  // GET_MODEL_DIMENSIONS
    Sizes s{vec(a[0], a[1], a[2]), vec(b[0], b[1], b[2])};
    const Vector3 d = s.hi - s.lo;
    if (!finite(s.lo) || !finite(d) || d.x <= 0 || d.y <= 0 || d.z <= 0 || size(d) > 80.f) return {vec(-.3f, -.3f, 0), vec(.3f, .3f, .6f)};  // not told: something small
    return known[key] = s;
}
bool isCar(const Entity& e) { return ENTITY::IS_ENTITY_A_VEHICLE(e) != FALSE; }
bool isPed(const Entity& e) { return ENTITY::IS_ENTITY_A_PED(e) != FALSE; }
// Somebody limp: clearing their tasks at once, moving or seating them can free their ragdoll a second time, as they get up, and the game crashes
// (seen by SixM, limp_guard.rs). So the gentle clear, or wait until they are up, as seats.h does
bool limpNow(const Entity& e) { return e.valid() && isPed(e) && PED::IS_PED_RAGDOLL(e) != FALSE; }
Entity rootOf(Entity e) {  // what carries it, if it is stuck to something
    for (int i = 0; i < 400; ++i) {  // a floor may be welded together in a long row: as many as there can be ties
        if (!ENTITY::IS_ENTITY_ATTACHED(e)) break;
        const Entity to = ENTITY::GET_ENTITY_ATTACHED_TO(e);
        if (!exists(to) || to == e) break;
        e = to;
    }
    return e;
}
std::vector<Entity> g_frozen;
bool has(const std::vector<Entity>& v, const Entity& e) { return std::find(v.begin(), v.end(), e) != v.end(); }
bool restsOnMap(const Entity& e);  // walk.h: frozen on a map floor by the Map Floors
namespace fall {  // falling.h: props the game won't wake fall by our own hand
void watch(const Entity& e);                                           // just woken: see whether the game moves it
const Vector3* speed(const Entity& e);                                 // null: the game moves it
const Vector3* spinOf(const Entity& e);                                // the same
bool push(const Entity& e, const Vector3& v, const Vector3& w);        // false: the game moves it
bool cant(const Entity& e);
void floats(const Entity& e, bool on);
void tick();
}
void wake(const Entity& e) {  // it falls and can be pushed
    unfix(e);  // things are made with marks that FREEZE_ENTITY_POSITION doesn't take off: addon/making.h
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_DYNAMIC(e, TRUE);
    PHYSICS::ACTIVATE_PHYSICS(e);
    fall::watch(e);
}
void freeze(const Entity& e, bool on) {
    g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [&](const Entity& x) { return x == e || !exists(x); }), g_frozen.end());
    if (!on) return wake(e);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    g_frozen.push_back(e);
}
bool knock(const Entity& p) {  // goes limp, as in addon\outfits.cpp; gets up alone
    alignas(16) static uint32_t r[64];  // static: still there if the game reads it later
    memset(r, 0, sizeof r);
    r[0] = 0x4349E22B;  // joaat("relax")
    r[1] = 2500;
    r[2] = 4000;
    return PED::_0x54B629567F80CD9A(p, Any(uintptr_t(&r))) != FALSE;
}

// ---- Bodies -----------------------------------------------------------------------------------------------------------------
std::unordered_map<uint64_t, float> g_weights;  // by entity: set with the tool
float weightOf(const Entity& e) {
    const auto it = g_weights.find(e.a);
    if (it != g_weights.end()) return it->second;
    if (isPed(e)) return 80.f;
    const Sizes s = sizesOf(keyOf(e));
    const Vector3 d = s.hi - s.lo;
    return within(d.x * d.y * d.z * (isCar(e) ? 130.f : 180.f), 3.f, 8000.f);
}
int g_spinWay = 0;  // how the game takes a spin: 0 the world's directions, 1 the thing's own, 2 not at all. Found out while turning things (guns.h)
constexpr float kPull = 9.81f;  // the world's
struct Body {
    Entity e;
    Axes ax;
    Vector3 mid, v, w, v0, w0;  // the middle, the speed and the spin; as they were at first
    float light, still;         // one over its weight, and over what it takes to turn it. 0: nothing moves it
    Vector3 left;               // the speed it was left with a frame ago, if leftFine
    bool ped = false, fresh = false, hasLast = false, leftFine = false, rests = false;
    ULONGLONG used = 0;
    bool driven = false;  // something pushes it steadily, so the smallest change counts: a deck of 60 m takes a second to show a turn
    Vector3 owed = {};    // the spin it was asked for and didn't get yet, because each step alone was too small to send
    Axes axAt = kUpright; Vector3 asked = {};  // how it lay when a thruster came on, and the spin asked for since: for the log
    float air = 0;                          // what the hoverballs on it already took this frame
    ULONGLONG drivenAt = 0, told = 0;
    Vector3 speedAt(const Vector3& p) const { return v + cross(w, p - mid); }
    void push(const Vector3& at, const Vector3& j) {
        v = v + j * light;
        w = w + cross(at - mid, j) * still;
    }
};
std::list<Body> g_bodies;
float g_step = 1.f / 60;  // the time one frame takes
bool follows(const Entity& e);  // things.h: a friend's, which only their game moves
Body* body(const Entity& e) {
    auto it = std::find_if(g_bodies.begin(), g_bodies.end(), [&](const Body& b) { return b.e == e; });
    if (it == g_bodies.end()) {
        g_bodies.emplace_back();
        it = std::prev(g_bodies.end());
        it->e = e;
        it->ped = isPed(e);
    }
    Body& b = *it;
    b.used = GetTickCount64();
    if (b.fresh) return &b;
    b.fresh = true;
    const Axes now = axesOf(e);
    const Sizes s = sizesOf(keyOf(e));
    const Vector3 d = s.hi - s.lo;
    b.mid = outOf(e, b.ped ? vec(0, 0, 0) : (s.lo + s.hi) * .5f);
    b.v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);  // GET_ENTITY_SPEED_VECTOR, the world's directions
    if (const Vector3* own = fall::speed(e)) b.v = *own;
    b.w = b.hasLast ? atMost(turnTo(b.ax, now) * (1 / g_step), 40.f) : vec(0, 0, 0);
    if (!finite(b.v)) b.v = vec(0, 0, 0);
    if (!finite(b.w)) b.w = vec(0, 0, 0);
    if (const Vector3* own = fall::spinOf(e)) b.w = *own;
    if (!b.driven) b.owed = vec(0, 0, 0);
    b.driven = false;
    b.air = 0;
    b.ax = now;
    b.hasLast = true;
    const float m = weightOf(e);
    const bool fixed = has(g_frozen, e) || e == me() || follows(e);
    b.light = fixed ? 0 : 1 / m;
    b.still = fixed || b.ped ? 0 : 1 / (m * std::max(.004f, dot(d, d) / 18));
    b.v0 = b.v;
    b.w0 = b.w;
    // At rest a thing shows no gravity, and the smallest pull up would begin to float it: so its weight is put in here, and taken out again in moveBodies
    b.rests = !fixed && size(b.v0) < .03f && !(b.leftFine && b.left.z > .05f);
    if (b.rests) b.v.z -= kPull * g_step;
    return &b;
}
void spin(const Entity& e, const Axes& ax, const Vector3& w) {
    if (g_spinWay < 2) ENTITY::SET_ENTITY_ANGULAR_VELOCITY(e, g_spinWay ? ax.in(w) : w);
}
void newBodies() {
    const ULONGLONG t = GetTickCount64();
    for (auto it = g_bodies.begin(); it != g_bodies.end();) {
        if (!it->fresh) it->hasLast = it->leftFine = it->driven = false;  // a frame was missed
        it->fresh = false;
        if (t - it->used > 2000 || !exists(it->e)) it = g_bodies.erase(it);
        else ++it;
    }
}
void moveBodies() {  // what has changed goes to the game
    for (Body& b : g_bodies) {
        if (!b.fresh || !b.light || !finite(b.v) || !finite(b.w)) continue;
        if (b.rests) b.v.z = b.v.z > 0 ? b.v.z + kPull * g_step : std::min(b.v.z + kPull * g_step, 0.f);  // what pulls it up is more than its weight, or the ground holds it
        const float dv = size(b.v - b.v0), dw = size(b.w - b.w0);
        b.left = b.v0, b.leftFine = true;
        if (dv < .01f && dw < .02f && !b.driven) continue;  // let it rest
        b.left = b.v;
        if (fall::push(b.e, b.v, b.w)) continue;
        if (size(b.v0) < .02f && dv > .05f) PHYSICS::ACTIVATE_PHYSICS(b.e);
        if (b.ped && dv > .4f && !PED::IS_PED_RAGDOLL(b.e)) knock(b.e);
        ENTITY::SET_ENTITY_VELOCITY(b.e, atMost(b.v, 60.f));
        if (b.ped) continue;
        if (b.driven) {  // added up until it is enough to tell from what the game does itself
            b.owed = b.owed + (b.w - b.w0);
            const float much = size(b.owed);
            if (much < std::min(.02f, std::max(1e-4f, size(b.w0) * .35f))) continue;
            b.w = b.w0 + b.owed;
            b.owed = vec(0, 0, 0);
        } else if (dw < .02f) continue;
        b.w = atMost(b.w, 25.f);
        spin(b.e, b.ax, b.w);
    }
    fall::tick();
}

// ---- Joints -----------------------------------------------------------------------------------------------------------------
struct Row {  // one thing a joint wants: b moves by `want` along n, as seen from a
    Body *a, *b;  // null: the world
    Vector3 pa, pb, n;
    float want, lo, hi;
    bool turn;   // a spin around n, not a movement
    float soft;  // 1: hard
    float sum = 0;
    Vector3 nb;   // a pulley: b is pulled along this one, a along n
    bool over = false;
    void pull(const Vector3& b_) { nb = b_, over = true; }
};
std::vector<Row> g_rows;
constexpr float kAny = 1e9f;
Row& row(Body* a, Body* b, const Vector3& pa, const Vector3& pb, const Vector3& n, float want, float lo = -kAny, float hi = kAny, bool turn = false, float soft = 1) {
    g_rows.push_back({a, b, pa, pb, n, want, lo, hi, turn, soft});
    return g_rows.back();
}
float sway(const Body* b, const Vector3& p, const Vector3& n) { return b ? b->light + dot(cross(p - b->mid, n), cross(p - b->mid, n)) * b->still : 0; }
void joints() {
    for (int round = 0; round < 10; ++round)
        for (Row& r : g_rows) {
            if (r.over) {
                const float k = sway(r.a, r.pa, r.n) + sway(r.b, r.pb, r.nb);
                if (k <= 0) continue;
                const float v = (r.a ? dot(r.a->speedAt(r.pa), r.n) : 0) + (r.b ? dot(r.b->speedAt(r.pb), r.nb) : 0), was = r.sum;
                r.sum = within(was + (r.want - v) / k, r.lo, r.hi);
                if (r.a) r.a->push(r.pa, r.n * (r.sum - was));
                if (r.b) r.b->push(r.pb, r.nb * (r.sum - was));
                continue;
            }
            const float k = r.turn ? (r.a ? r.a->still : 0) + (r.b ? r.b->still : 0) : sway(r.a, r.pa, r.n) + sway(r.b, r.pb, r.n);
            if (k <= 0) continue;
            const Vector3 rel = r.turn ? (r.b ? r.b->w : vec(0, 0, 0)) - (r.a ? r.a->w : vec(0, 0, 0)) : (r.b ? r.b->speedAt(r.pb) : vec(0, 0, 0)) - (r.a ? r.a->speedAt(r.pa) : vec(0, 0, 0));
            const float was = r.sum;
            r.sum = within(was + (r.want - dot(rel, r.n)) * r.soft / k, r.lo, r.hi);
            const Vector3 j = r.n * (r.sum - was);
            if (r.turn) {
                if (r.b) r.b->w = r.b->w + j * r.b->still;
                if (r.a) r.a->w = r.a->w - j * r.a->still;
            } else {
                if (r.b) r.b->push(r.pb, j);
                if (r.a) r.a->push(r.pa, j * -1);
            }
        }
    g_rows.clear();
}
float back(float off) { return within(-off * 10.f, -8.f, 8.f); }  // how fast a joint that is `off` goes back
void together(Body* a, Body* b, const Vector3& pa, const Vector3& pb) {
    const Vector3 d = pb - pa;
    row(a, b, pa, pb, vec(1, 0, 0), back(d.x));
    row(a, b, pa, pb, vec(0, 1, 0), back(d.y));
    row(a, b, pa, pb, vec(0, 0, 1), back(d.z));
}
void sameWay(Body* a, Body* b, const Axes& is, const Axes& should) {  // b turns until what lies like `is` lies as it should
    const Vector3 t = turnTo(is, should);
    for (const Vector3& n : {vec(1, 0, 0), vec(0, 1, 0), vec(0, 0, 1)}) row(a, b, n, n, n, within(dot(t, n) * 10.f, -8.f, 8.f), -kAny, kAny, true);
}
