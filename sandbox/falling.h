// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Props the game won't wake fall by our own hand. Included at the end of guns.h, inside menu.h's namespace; bodies.h says what the others may call.
//
// Many props (an arm chair, a freight box, an airport bin) stay asleep whatever is asked of the game: no speed, no push, no fall.
// wake() hands every prop we made to watch(). If the game has it moving within a moment, it is the game's and is forgotten here. If not, it is a "stone":
// it gets a speed and a spin of its own, falls with a look straight down for what lies under it, bounces once, slides out and lies down flat. It is moved
// with SET_ENTITY_COORDS_NO_OFFSET as the physics gun does, so friends see it through the usual sharing. The tools reach it through the bodies: body() reads
// its speed from here and moveBodies() gives the new one back (push), so ropes, balloons, thrusters and the gravity gun work on it as on any thing.
// Never anything the game placed itself: only what is in g_made, and a map's stand-ins (maploose.h).
bool flying();                                // fly.h
bool isWheel(const Entity& e, Vector3* line);  // wheels.h: a tyre of the Wheel tool, and its axle
float wheelUnder(const Axes& ax, const Sizes& s, const Vector3& line);
void wheelGround(const Axes& ax, const Sizes& s, const Vector3& line, Vector3* v, Vector3* w, float dt);
bool passes(const Entity& a, const Entity& b);  // nohit.h: a wheel and what it is on
void friendsHere(std::vector<Entity>* out);  // peers.h: the bodies of friends, and what they drive
namespace fall {
enum { WATCHED, FALLS, RESTS };
struct Stone {
    Entity e;
    Vector3 v, w, last;  // its speed and spin; where it was a frame ago
    ULONGLONG since = 0, look = 0, bang = 0;
    int state = WATCHED, frames = 0;
    bool pushed = false, wasHeld = false, floats = false, lands = false, kept = false;  // kept: something else holds it
};
std::list<Stone> g_stones;
std::unordered_set<uint64_t> g_floats;  // Physical Properties: doesn't fall
constexpr float kDown = 9.81f, kFast = 45.f;
int g_said = 0;

bool asleep(const Entity& e) {  // a prop, and the game doesn't have it moving
    const Fixed f = fixedBy(e);
    return f.type == 4 && f.kind > 1;
}
Stone* find(const Entity& e) {
    for (Stone& s : g_stones)
        if (s.e == e) return &s;
    return nullptr;
}
void watch(const Entity& e) {
    if (!e.valid() || isCar(e) || isPed(e) || find(e) || !(mine(e) || looseStandIn(e)) || follows(e)) return;
    if (!asleep(e)) return;  // it moves already, or this game version isn't known
    g_stones.emplace_back();
    Stone& s = g_stones.back();
    s.e = e;
    s.v = s.w = vec(0, 0, 0);
    s.last = outOf(e, vec(0, 0, 0));
    s.since = GetTickCount64();
    s.floats = g_floats.count(e.a) != 0;
}
const Vector3* speed(const Entity& e) {
    const Stone* s = find(e);
    return s && s->state != WATCHED ? &s->v : nullptr;
}
const Vector3* spinOf(const Entity& e) {
    const Stone* s = find(e);
    return s && s->state != WATCHED ? &s->w : nullptr;
}
bool push(const Entity& e, const Vector3& v, const Vector3& w) {
    Stone* s = find(e);
    if (!s || s->state == WATCHED) return false;
    if (e == g_held.e && g_held.way == 2) return true;  // the physics gun puts it where it should be
    s->v = atMost(v, kFast);
    s->w = atMost(w, 12.f);
    s->pushed = true;
    if (s->state == RESTS) s->state = FALLS, s->lands = false;
    return true;
}
bool cant(const Entity& e) {  // for a friend's copy: speeds don't move it, so it is put there. Asked at most twice a second for each
    struct Known { bool no; ULONGLONG until; };
    static std::unordered_map<uint64_t, Known> known;
    const ULONGLONG t = GetTickCount64();
    if (known.size() > 600) known.clear();
    Known& k = known[e.a];
    if (t >= k.until) k = {!isCar(e) && !isPed(e) && asleep(e), t + 500};
    return k.no;
}
void floats(const Entity& e, bool on) {
    if (on) g_floats.insert(e.a);
    else g_floats.erase(e.a);
    if (Stone* s = find(e)) {
        s->floats = on;
        if (s->state == RESTS) s->state = FALLS, s->lands = false;
    }
}

Hit ray(const Vector3& from, const Vector3& to, const Entity& not_) {
    Hit h;
    const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, not_, 7);
    alignas(16) uint64_t hit[2] = {}, ent[2] = {};
    alignas(16) float end[4] = {}, normal[4] = {};
    const int st = vh::invoke<int>(0xAEF704E212175383ull, test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);  // GET_SHAPE_TEST_RESULT
    h.at = vec(end[0], end[1], end[2]);
    if (st != 2 || !(hit[0] & 0xFF) || !finite(h.at)) return h;
    const Vector3 d = to - from, o = h.at - from;  // only what lies on the line counts
    const float l = size(d), along = l > 1e-4f ? dot(o, d) / l : 0;
    if (along < -.05f || along > l + .05f || size(o - d * (l > 1e-4f ? along / l : 0)) > .1f) return h;
    h.any = true;
    h.normal = vec(normal[0], normal[1], normal[2]);
    if (!finite(h.normal) || size(h.normal) < .5f) h.normal = unit(from - to);
    h.normal = unit(h.normal);
    memcpy(&h.e, ent, sizeof ent);
    return h;
}
bool goesAlong(const Entity& e, const Entity& hit) {  // something stuck on it, or what it passes through: neither ground nor wall to it
    if (!hit.valid() || !exists(hit)) return false;
    if (hit == e || passes(e, hit)) return true;
    const Entity r = rootOf(hit);
    return r == e || passes(e, r);
}
bool floorUnder(const Entity& e, Vector3 from, float* z) {  // what it would land on. False: nothing known there, so it had better stay
    Entity past = e;
    for (int i = 0; i < 12; ++i) {
        const Hit h = ray(from, from - vec(0, 0, 150.f), past);
        if (!h.any) break;
        if (goesAlong(e, h.e)) {
            past = h.e;  // the look leaves out one thing only: the one it is in now
            from = h.at - vec(0, 0, .03f);
            continue;
        }
        *z = h.at.z;
        return true;
    }
    alignas(16) float g[4] = {}, n[4] = {};
    if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(from, reinterpret_cast<Any>(g), reinterpret_cast<Any>(n)) && std::isfinite(g[0]) && g[0] < from.z + .5f && g[0] > from.z - 150.f) {
        *z = g[0];
        return true;
    }
    return false;
}
float underOf(const Axes& ax, const Sizes& s) {  // how far its lowest corner lies under its own middle point
    return -(std::min(ax.r.z * s.lo.x, ax.r.z * s.hi.x) + std::min(ax.f.z * s.lo.y, ax.f.z * s.hi.y) + std::min(ax.u.z * s.lo.z, ax.u.z * s.hi.z));
}
Vector3 flatTurn(const Axes& ax) {  // the turn that lays it on the side it is closest to
    const Vector3 a = std::fabs(ax.u.z) >= std::fabs(ax.r.z) && std::fabs(ax.u.z) >= std::fabs(ax.f.z) ? ax.u : std::fabs(ax.f.z) >= std::fabs(ax.r.z) ? ax.f : ax.r;
    const Vector3 up = vec(0, 0, a.z < 0 ? -1.f : 1.f), c = cross(a, up);
    const float l = size(c);
    return l > 1e-4f ? c * (std::atan2(l, dot(a, up)) / l) : vec(0, 0, 0);
}
void rest(Stone& s, ULONGLONG t) {
    s.state = RESTS;
    s.v = s.w = vec(0, 0, 0);
    s.lands = false;
    s.look = t + 900 + (s.e.a % 7) * 60;
}
void move(Stone& s, ULONGLONG t, float dt, bool held) {
    const Entity& e = s.e;
    const Vector3 at = outOf(e, vec(0, 0, 0));
    const Axes ax = axesOf(e);
    const Sizes sz = sizesOf(keyOf(e));
    const Vector3 mid = at + ax.out((sz.lo + sz.hi) * .5f);
    Vector3 line;
    const bool wheel = isWheel(e, &line);  // it rolls on its tread, and is never laid on its side
    const float under = wheel ? wheelUnder(ax, sz, line) : underOf(ax, sz);
    float floor_ = 0;
    const bool any = floorUnder(e, vec(mid.x, mid.y, std::max(mid.z, at.z - under + .05f)), &floor_);
    if (!any && !held) return rest(s, t);  // the ground isn't there yet: don't fall through the world
    if (s.floats && !held && !s.pushed && size(s.v) < .05f && size(s.w) < .05f) return rest(s, t);
    if (!s.floats && !held) s.v.z -= kDown * dt;
    s.v = atMost(s.v, kFast);
    Vector3 to = at + s.v * dt;
    const Vector3 side = vec(s.v.x, s.v.y, 0);
    if (size(side) * dt > .004f) {  // a wall in the way?
        const Vector3 d = unit(side), half = (sz.hi - sz.lo) * .5f;
        const float r = std::min(std::min(half.x, half.y), half.z);
        const Vector3 end = mid + d * (size(side) * dt + r);
        Hit h = ray(mid, end, e);
        for (int i = 0; i < 4 && h.any && goesAlong(e, h.e); ++i) h = dot(end - h.at, d) > .03f ? ray(h.at + d * .02f, end, h.e) : Hit{};  // a wall may stand behind it
        if (h.any && dot(h.normal, d) < -.2f) {
            const Vector3 n = unit(vec(h.normal.x, h.normal.y, 0));
            s.v = s.v - n * (dot(s.v, n) * 1.3f);
            s.w = s.w * .5f;
            to.x = at.x, to.y = at.y;
        }
    }
    Vector3 turn = s.w * dt;
    if (any && to.z - under <= floor_ + .004f && s.v.z <= 0) {  // on the ground
        to.z = floor_ + under;
        if (s.v.z < -3.f && !s.lands) {  // one small bounce
            s.v = vec(s.v.x * .7f, s.v.y * .7f, -s.v.z * .22f);
            s.w = s.w * .5f;
            s.lands = true;
        } else {
            const float k = std::max(0.f, 1 - 7.f * dt);
            if (wheel) s.v.z = 0, wheelGround(ax, sz, line, &s.v, &s.w, dt);
            else s.v = vec(s.v.x * k, s.v.y * k, 0), s.w = s.w * std::max(0.f, 1 - 9.f * dt);
            const Vector3 flat = wheel ? vec(0, 0, 0) : flatTurn(ax);
            turn = turn + flat * std::min(1.f, 9.f * dt);
            if (!held && !s.pushed && size(s.v) < .3f && size(s.w) < .3f && size(flat) < .03f) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, to, TRUE, TRUE, FALSE, -1.f);
                return rest(s, t);
            }
        }
    }
    if (size(turn) > 2e-6f) {
        const Axes now = square(turned(ax, turn));
        ENTITY::SET_ENTITY_ROTATION(e, angles(now), 2, TRUE);
        const float u2 = wheel ? wheelUnder(now, sz, line) : underOf(now, sz);
        if (any && to.z - u2 < floor_) to.z = floor_ + u2;  // a corner turning down lifts it, not into the ground
    }
    if (finite(to)) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, to, TRUE, TRUE, FALSE, -1.f);
}
// What runs into them, as the game does for its own: you on foot or in a car, friends, the cars that were made; shots and explosions too.
struct Mover { Entity e; Vector3 at, v, mid, half; Axes ax; float weight; bool ped; };
Vector3 nearest(const Vector3& p, const Vector3& mid, const Axes& ax, const Vector3& half) {  // the point of a box closest to p
    const Vector3 q = ax.in(p - mid);
    return mid + ax.out(vec(within(q.x, -half.x, half.x), within(q.y, -half.y, half.y), within(q.z, -half.z, half.z)));
}
void addMover(std::vector<Mover>* out, const Entity& e) {
    if (!e.valid() || !exists(e) || e == g_held.e) return;
    Mover m;
    m.e = e;
    m.ped = e == me() || isPed(e);
    m.at = outOf(e, vec(0, 0, 0));
    m.v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);  // GET_ENTITY_VELOCITY
    if (!finite(m.at) || !finite(m.v)) return;
    m.ax = axesOf(e);
    if (m.ped && size(vec(m.v.x, m.v.y, 0)) < 1) {  // walking on the spot against it
        const float go = TASK::GET_PED_DESIRED_MOVE_BLEND_RATIO(e);
        if (go > .3f && go < 4) m.v = vec(m.ax.f.x, m.ax.f.y, 0) * (go * 1.6f);
    }
    if (size(m.v) < .3f) return;
    const Sizes sz = sizesOf(keyOf(e));
    m.mid = m.ped ? m.at : m.at + m.ax.out((sz.lo + sz.hi) * .5f);
    m.half = m.ped ? vec(.3f, .3f, .9f) : (sz.hi - sz.lo) * .5f;
    if (m.ped) m.ax = kUpright;
    m.weight = weightOf(e);
    out->push_back(m);
}
void shove(Stone& s, const Vector3& by, float spin, bool hard) {  // it gets at least this speed, this way
    const float want = size(by);
    if (want < .05f) return;
    const Vector3 d = by * (1 / want);
    const float is = dot(s.v, d);
    if (is >= want) return;
    s.v = atMost(s.v + d * (want - is), kFast);
    if (spin > 0) s.w = atMost(s.w + cross(vec(0, 0, 1), d) * spin, 8.f);
    if (s.state == RESTS || hard) s.lands = false;
    s.state = FALLS;
    s.pushed = true;
}
void shoves(ULONGLONG t) {
    static ULONGLONG shotAt = 0;
    static unsigned turn = 0;
    ++turn;
    if (g_stones.empty()) return;
    const Ped you = me();
    const Vector3 here = outOf(you, vec(0, 0, 0));
    if (PED::IS_PED_SHOOTING(you)) shotAt = t;
    std::vector<Mover> movers;
    const Entity car = PED::IS_PED_IN_ANY_VEHICLE(you, FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(you, FALSE)) : Entity{};
    if (car.valid()) addMover(&movers, car);
    else if (!flying() && !rolling() && !PED::IS_PED_RAGDOLL(you)) addMover(&movers, you);
    for (const Thing& m : g_made) if (m.kind == CAR && !(m.e == car)) addMover(&movers, m.e);
    std::vector<Entity> friends;
    friendsHere(&friends);
    for (const Entity& e : friends) addMover(&movers, e);
    unsigned k = 0;
    for (Stone& s : g_stones) {
        ++k;
        if (s.state == WATCHED || s.e == g_held.e || has(g_frozen, s.e) || follows(s.e) || restsOnMap(s.e)) continue;
        bool close_ = false;
        for (const Mover& m : movers) close_ |= size(s.last - m.mid) < size(m.half) + 6.f + size(m.v) * .2f;
        const float far_ = size(s.last - here);
        const bool shots = t - shotAt < 400 && far_ < 120, bangs = far_ < 60 && (k + turn) % 12 == 0;
        if ((!close_ && !shots && !bangs) || !exists(s.e) || ENTITY::IS_ENTITY_ATTACHED(s.e)) continue;
        const Sizes sz = sizesOf(keyOf(s.e));
        const Axes ax = axesOf(s.e);
        const Vector3 half = (sz.hi - sz.lo) * .5f, mid = outOf(s.e, vec(0, 0, 0)) + ax.out((sz.lo + sz.hi) * .5f);
        const float w = weightOf(s.e);
        for (const Mover& m : movers) {
            if (!close_) break;
            if (passes(s.e, m.e)) continue;  // its own wheels: they are held by their axle
            Vector3 p = nearest(mid, m.mid, m.ax, m.half);
            const Vector3 q = nearest(p, mid, ax, half);
            p = nearest(q, m.mid, m.ax, m.half);
            if (m.ped && (q.z < m.mid.z - .9f || std::fabs(q.z - p.z) > .1f)) continue;  // you stand on it, or it is over your head
            const Vector3 gap = vec(q.x - p.x, q.y - p.y, 0), ahead = vec(m.v.x, m.v.y, 0);
            if (std::fabs(q.z - p.z) > .25f || size(gap) > (m.ped ? .12f : .25f) + size(ahead) * .07f) continue;
            const Vector3 to = size(gap) > .02f ? gap : vec(mid.x - m.mid.x, mid.y - m.mid.y, 0), d = size(to) > .01f ? unit(to) : unit(ahead);
            const float way = dot(ahead, d);
            if (way < .2f) continue;
            const float strong = m.ped ? 350.f : m.weight * 1.5f;
            const float f = w >= strong ? 0 : w < strong * .15f ? 1.12f : 1.12f * (strong - w) / (strong * .85f);
            Vector3 by = d * (way * f);
            if (!m.ped && way > 5) by.z = way * f * .18f;  // hit by a car: it hops
            shove(s, by, m.ped ? (way > 3 ? .6f : 0) : within(way * .12f, 0, 3), !m.ped);
        }
        if (shots && MISC::HAS_BULLET_IMPACTED_IN_AREA(mid, size(half) + .1f, TRUE, TRUE)) shove(s, unit(mid - here) * within(40.f / w, .1f, 5), within(20.f / w, 0, 3), false);
        if (bangs && t >= s.bang && FIRE::IS_EXPLOSION_IN_SPHERE(-1, mid, size(half) + 3.f)) {
            s.bang = t + 1500;
            const Vector3 off = vec(mid.x - here.x, mid.y - here.y, 0);
            const float hard = within(400.f / w, .5f, 9);
            shove(s, (size(off) > .1f ? unit(off) : vec(0, 1, 0)) * (hard * .6f) + vec(0, 0, hard), 3, true);
        }
    }
}
bool keptBy(const Entity& e) { return has(g_frozen, e) || ENTITY::IS_ENTITY_ATTACHED(e) || follows(e) || restsOnMap(e); }
void tick() {
    const ULONGLONG t = GetTickCount64();
    const float dt = g_step;
    shoves(t);
    for (auto it = g_stones.begin(); it != g_stones.end();) {
        Stone& s = *it;
        const bool gone = !exists(s.e), kept = s.kept && !gone && keptBy(s.e), woke = !gone && ((s.state != RESTS && !kept) || t >= s.look) && !asleep(s.e);  // asking the game is dear: one that rests or is held is asked seldom
        if (gone || woke || (s.state != RESTS && !mine(s.e) && !looseStandIn(s.e))) {  // it is the game's after all
            if (gone) g_floats.erase(s.e.a);
            it = g_stones.erase(it);
            continue;
        }
        ++it;
        const Vector3 at = outOf(s.e, vec(0, 0, 0));
        const bool held = s.e == g_held.e, way2 = held && g_held.way == 2;
        if (kept || (!s.kept && keptBy(s.e))) {  // held by something else
            s.kept = true;
            if (t >= s.look) s.look = t + 900 + (s.e.a % 7) * 60;
            s.v = s.w = vec(0, 0, 0);
            s.last = at;
            s.pushed = s.wasHeld = false;
            if (s.state == RESTS) s.state = FALLS;  // looked at again once it is let go
            s.since = std::max(s.since, t - 1000);
            continue;
        }
        s.kept = false;
        if (s.state == WATCHED) {  // the game gets a moment to wake it
            if (++s.frames < 8 || t - s.since < 300) continue;
            s.state = FALLS;
            s.last = at;
            if (g_said++ < 30) {
                const Fixed f = fixedBy(s.e);
                logf("falling: the game won't wake %016llX (kind %d, marks %02X %02X %02X): it falls our way", static_cast<unsigned long long>(keyOf(s.e)), f.kind, f.f31, f.f36, f.fB0);
            }
        }
        if (way2 || (held && !s.pushed)) {  // carried: remember how fast, so a throw keeps its speed
            const Vector3 v = atMost((at - s.last) * (1 / dt), kFast);
            s.v = finite(v) ? s.v * .5f + v * .5f : vec(0, 0, 0);
            s.w = vec(0, 0, 0);
            s.state = FALLS;
            s.wasHeld = true;
            s.lands = false;
        } else {
            if (s.wasHeld) {  // let go: a little tumble if it was thrown
                s.wasHeld = false;
                if (size(s.v) > 3.f) s.w = atMost(cross(vec(0, 0, 1), s.v) * .2f, 4.f);
                else if (size(s.v) < .6f) s.v = vec(0, 0, 0);
            }
            if (s.state == RESTS && t >= s.look) {  // is what it stood on still there?
                s.look = t + 1000;
                const Axes ax = axesOf(s.e);
                const Sizes sz = sizesOf(keyOf(s.e));
                const Vector3 mid = at + ax.out((sz.lo + sz.hi) * .5f);
                const float under = underOf(ax, sz);
                float z = 0;
                if (!s.floats && floorUnder(s.e, vec(mid.x, mid.y, std::max(mid.z, at.z - under + .05f)), &z) && at.z - under - z > .12f) s.state = FALLS;
            }
            if (s.state == FALLS) move(s, t, dt, held);
        }
        s.pushed = false;
        s.last = outOf(s.e, vec(0, 0, 0));
    }
}
}  // namespace fall
