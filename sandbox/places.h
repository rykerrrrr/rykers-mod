// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Places: maps of our own far out at sea, to build in (Options > Places). Included by menu.h after life.h, inside its namespace.
//
// No way is known to give the game a new map file. So a map is a table of solids (places_format.h: Box, Deco) that is filled with frozen props of the
// menu's allow list (places_palette.h: kParts, ranked). Nothing of it goes over the net: every game lays the same table at the same spot, so the choices
// that could differ (which spot at sea, how high the sea is, which parts failed) are one small message (S_VISIT), the lowest player's counts.
// What nobody can know before the game runs is found out on the first trip and written to the log (`places:`): does a part load, how big is it, does a
// ray from above hit its top and is that level, is there sea, does the game move or hurt you there, how many objects come up. A part that fails is left
// for the next of its kind; a spot that fails for the next of kSites. You are held still until a ray has found the floor under you twice; if that can't
// be had you are back where you were. Never worse than "the map can't be built here".
// The pieces are not in g_made: no undo, clean up, duplicator, save or sharing touches them, and aim() takes them for the world (guns.h).
// A floor with B_ROAM (Flatgrass' field) is too big to lay whole: its parts lie only near you, your friends and what you made, and are moved along. That
// a moved part is solid at once is tried first; if not, the middle of it is laid fixed, as big as the objects allow.
// Saves: a trip is only possible in sandbox proper (lock on, autosave box off, no co-op in story), turning those on is refused while out there
// (counts.h, coop.h), and whenever sandbox ends you are put back on land first. With the lock on the game's saves go to the throwaway copy anyway.
#include "places_format.h"
#include "places_palette.h"
#include "places_none.h"
namespace places {
constexpr int kMapN = kPlaces_ ? int(sizeof kMaps / sizeof kMaps[0]) : 0, kPartN = int(sizeof kParts / sizeof kParts[0]);
static_assert(kPartN <= 128, "the choice of parts goes to friends as 128 bits");
constexpr float kApart = 1500.f, kLap = .004f;  // from one map to the next, north; how far parts reach into each other
const float kSites[][2] = {{6200, 600}, {6200, -4600}, {5800, 5400}};  // out at sea, east of everything. Unproven: the first that passes its check is taken
constexpr int kSiteN = int(sizeof kSites / sizeof kSites[0]);
enum Key { GO = 800, BACK = 820, CAR, INVITE, JOIN };  // GO + the map's number

struct Choice { bool known = false; uint8_t spot = 0, by = 255; int seaCm = 0; uint64_t out[2] = {}; } g_choice;  // by: whose it is (the lowest player's counts)
struct Known { int8_t state = 0; Vector3 lo, hi; float rise = 0; } g_part[128];  // state 1: measured in the game. rise: how far the box's top lies over the solid's
struct Piece { int part; uint64_t key; Vector3 at; Axes ax; uint8_t flags; int box; Entity e; };
struct Lay { int part, ku, i, j, n1, n2, nl; float e1, e2, h, L1, L2, rise, s, thick, over; Vector3 X, Y, Z, c; bool flat, pitched; };
struct Roam {  // the floor that moves along
    bool on = false, moves = true;
    uint8_t flags = 0;
    int box = 0, part = 0, n1 = 0, n2 = 0, most = 0, swapped = 0;
    float e1 = 0, e2 = 0, L1 = 0, L2 = 0;
    Vector3 top, X, Y;
    Lay lay;
    std::unordered_map<uint32_t, Entity> have;
    ULONGLONG next = 0;
} g_roam;
struct Back { bool valid = false; Vector3 at; float heading = 0; } g_back;
struct Landing { bool on = false; Entity who; Vector3 at; ULONGLONG since = 0; } g_land;
struct Invite { int from = -1, map = 0; ULONGLONG until = 0; } g_invite;
std::vector<Piece> g_pieces;
std::unordered_set<uint64_t> g_ids;
std::vector<Entity> g_parked;
std::unordered_set<uint64_t> g_keys;  // the models in use: kept loaded while the map stands
int g_slow = 1500;                   // g_cap at the start of a build: fewer once the game got slow with the map
int g_live = 0, g_fixedMost = 0;     // how many of g_pieces exist; how many may
uint8_t g_tint[128] = {};  // a colour number of the game's for a part (SET_OBJECT_TINT_INDEX); 0: as it is. None is known yet
int g_built = -1, g_cap = 1500, g_made_ = 0, g_peerMap[net::kSlots];
bool g_ready = false, g_car = true, g_again = false, g_test = false;
uint32_t g_gen = 0;  // one more when sandbox ends or the game loads: a trip that began before that goes no further
uint32_t g_down = 0;  // one more each time what is laid is taken down
struct Still { uint32_t gen = g_gen, down = g_down; bool ok() const { return gen == g_gen && down == g_down; } };  // for who waits on the worker fiber: the tick may take the map down meanwhile
bool g_noAsk = false;  // a trip failed here: not again by itself until you've been away
uint32_t g_stamp = 0, g_peerStamp[net::kSlots] = {}, g_heardId[net::kSlots] = {};
ULONGLONG g_busy = 0, g_running = 0, g_shieldOff = 0, g_wetSince = 0, g_awaySince = 0, g_tellAt = 0, g_layAt = 0;  // g_layAt: when the worker may be asked again for pieces that lack
Vector3 g_origin;
int g_said = 0;

bool isOut(int i) { return (g_choice.out[i >> 6] >> (i & 63) & 1) != 0; }
void putOut(int i, const char* why) {
    if (isOut(i)) return;
    g_choice.out[i >> 6] |= 1ull << (i & 63);
    logf("places: part %d (%s) is left out: %s", i, kParts[i].name, why);
}
Vector3 originOf(int spot, int mi, int seaCm) { return vec(kSites[spot][0], kSites[spot][1] + mi * kApart, seaCm / 100.f + kOver[mi]); }
int mapAt(const Vector3& p, int* spot = nullptr) {  // which map's ground that is, or -1
    if (!spot && g_built >= 0 && flat(p - g_origin) < kMaps[g_built]->radius) return g_built;  // the one that stands, also when a friend's choice has just put it elsewhere
    for (int s = 0; s < kSiteN; ++s) {
        if (g_choice.known && s != g_choice.spot) continue;
        for (int mi = 0; mi < kMapN; ++mi) {
            const float x = p.x - kSites[s][0], y = p.y - kSites[s][1] - mi * kApart;
            if (x * x + y * y < kMaps[mi]->radius * kMaps[mi]->radius) return (spot ? *spot = s : 0), mi;
        }
    }
    return -1;
}
bool farOff(const Vector3& p) {  // from every spot: nobody is at sea beside a map there
    for (const auto& s : kSites)
        for (int mi = 0; mi < kMapN; ++mi)
            if (flat(p - vec(s[0], s[1] + mi * kApart, 0)) < 2500) return false;
    return true;
}
bool piece(const Entity& e) { return e.valid() && g_ids.count(e.a) != 0; }

// ---- Laying a solid out of parts ----
int countOf(float L, float e) { return L <= e + 1e-3f ? 1 : int(std::ceil((L - kLap) / (e - kLap) - 1e-4f)); }
float posOf(float L, float e, int n, int a) { return n == 1 ? 0 : -L / 2 + e / 2 + a * (L - e) / (n - 1); }
bool flatBox(const Box& b) { return b.use == FLOOR || b.use == RAMP || (b.use == ANY && b.sz <= std::min(b.sx, b.sy)); }
void layWith(const Box& b, int part, Lay* l) {  // how that part would fill the solid
    l->flat = flatBox(b);
    l->part = part;
    const Part& p = kParts[part];
    const Known& k = g_part[part];
    const Vector3 lo = k.state ? k.lo : vec(p.lo[0], p.lo[1], p.lo[2]), hi = k.state ? k.hi : vec(p.hi[0], p.hi[1], p.hi[2]);
    const float d[3] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
    l->c = (lo + hi) * .5f;
    l->rise = k.state ? k.rise : p.gap;
    l->ku = p.up < 2 ? 2 : p.up < 4 ? 0 : 1;
    l->s = p.up & 1 ? -1.f : 1.f;
    l->i = (l->ku + 1) % 3, l->j = (l->ku + 2) % 3;
    const float yaw = b.yaw * .0174533f, pitch = l->flat ? b.pitch * .0174533f : 0;
    l->pitched = std::fabs(pitch) > 1e-4f;
    const Vector3 y0 = vec(-std::sin(yaw), std::cos(yaw), 0), up = vec(0, 0, 1);
    l->X = vec(std::cos(yaw), std::sin(yaw), 0);
    l->Y = y0 * std::cos(pitch) + up * std::sin(pitch);
    l->Z = up * std::cos(pitch) - y0 * std::sin(pitch);
    l->L1 = b.sx, l->L2 = b.sy;
    if (!l->flat && b.sy > b.sx) {  // a wall runs along its longer side
        const Vector3 t = l->X;
        l->X = l->Y, l->Y = t * -1, l->L1 = b.sy, l->L2 = b.sx;
    }
    if (l->flat ? (d[l->i] >= d[l->j]) != (l->L1 >= l->L2) : d[l->i] < d[l->j]) std::swap(l->i, l->j);  // the part's longer side along the solid's
    l->e1 = d[l->i], l->e2 = d[l->j], l->h = d[l->ku];
    l->n1 = countOf(l->L1, l->e1);
    l->n2 = l->flat ? countOf(l->L2, l->e2) : 1;
    l->nl = l->flat && (l->pitched || (b.flags & (B_HIDDEN | B_ROAM))) ? 1 : std::max(1, int(std::ceil((b.sz - .02f) / l->h)));
    l->thick = l->flat ? l->h : l->e2;  // how much room it takes: lying, its height; as a wall, its thinner side
    l->over = std::max(0.f, std::max((l->e1 - l->L1) / 2, l->flat ? (l->e2 - l->L2) / 2 : (l->h - b.sz) / 2));  // how far it sticks out of the solid
}
// The part for a solid: of those of its material and use that are not too thick and don't stick out (0.5 m), the one that takes the fewest pieces; the better
// of the palette's ranking when two take as many. If that is over 40 pieces another material may serve, if it takes under 3/4 as many. Nothing fits: the thinnest
bool layOf(const Box& b, Lay* out, int with = -1) {
    if (with >= 0) return layWith(b, with, out), true;
    const bool flat = flatBox(b);
    const uint8_t uses = flat ? uint8_t(1 << FLOOR | 1 << RAMP) : uint8_t(1 << WALL | 1 << BEAM);
    const float room = flat ? b.sz + .05f : std::min(b.sx, b.sy) + .3f;
    int best = -1, other = -1;
    Lay bl{}, ol{};
    auto count = [](const Lay& l) { return int64_t(l.n1) * l.n2 * l.nl; };
    for (int pass = 0; pass < 2; ++pass) {  // its material; any
        if (pass && best >= 0 && count(bl) <= 40) break;
        float least = 1e9f;
        for (int i = 0; i < kPartN; ++i) {
            if (isOut(i) || !(kParts[i].uses & uses) || (!pass && kParts[i].mat != b.mat)) continue;
            Lay l;
            layWith(b, i, &l);
            if (l.thick <= room) least = std::min(least, l.over);
        }
        for (int i = 0; i < kPartN; ++i) {
            if (isOut(i) || !(kParts[i].uses & uses) || (!pass && kParts[i].mat != b.mat)) continue;
            Lay l;
            layWith(b, i, &l);
            if (l.thick > room || l.over > std::max(.5f, least + .01f)) continue;
            if (pass ? other < 0 || count(l) < count(ol) : best < 0 || count(l) < count(bl)) (pass ? other : best) = i, (pass ? ol : bl) = l;
        }
        if (pass && other >= 0 && (best < 0 || count(ol) * 4 < count(bl) * 3)) best = other, bl = ol;  // its own material unless another takes clearly fewer
    }
    if (!(b.flags & B_ROAM) && (best < 0 || count(bl) > 250)) {  // only crumbs are left that are thin enough: better a thick part than none
        for (int i = 0; i < kPartN; ++i) {
            if (isOut(i) || !(kParts[i].uses & uses)) continue;
            Lay l;
            layWith(b, i, &l);
            if (l.over <= 6.f && count(l) * 4 < (best < 0 ? int64_t(1) << 40 : count(bl))) best = i, bl = l;
        }
    }
    for (int pass = 0; pass < 2 && best < 0; ++pass)  // nothing thin enough: the thinnest
        for (int i = 0; i < kPartN; ++i) {
            if (isOut(i) || !(kParts[i].uses & uses) || (!pass && kParts[i].mat != b.mat)) continue;
            Lay l;
            layWith(b, i, &l);
            if (best < 0 || l.thick < bl.thick - .01f) best = i, bl = l;
        }
    if (best < 0) return false;
    *out = bl;
    return true;
}
Piece tile(const Lay& l, const Vector3& topMid, uint8_t flags, int box) {  // the part with the middle of its solid top there
    Vector3 w[3];
    w[l.i] = l.X, w[l.j] = l.Y, w[l.ku] = l.Z * l.s;
    if (dot(cross(w[0], w[1]), w[2]) < 0) w[l.j] = w[l.j] * -1;
    const Vector3 mid = topMid + l.Z * (l.rise - l.h / 2);
    return {l.part, kParts[l.part].key, mid - (w[0] * l.c.x + w[1] * l.c.y + w[2] * l.c.z), Axes{w[0], w[1], w[2]}, flags, box, Entity{}};
}
bool fill(const Map& m, int bi, const Vector3& o, std::vector<Piece>* out) {
    const Box& b = m.boxes[bi];
    Lay l;
    if (!layOf(b, &l)) return false;
    const Vector3 mid = o + vec(b.x, b.y, b.z);
    for (int layer = 0; layer < l.nl; ++layer)
        for (int a = 0; a < l.n1; ++a)
            for (int q = 0; q < l.n2; ++q) {
                if (l.flat && layer && a && a < l.n1 - 1 && q && q < l.n2 - 1) continue;  // lower down only the rim: nobody sees inside
                const float u = posOf(l.L1, l.e1, l.n1, a);
                const float v = l.flat && l.pitched && l.n2 == 1 && l.L2 < l.e2 ? (b.pitch > 0 ? 1 : -1) * (l.L2 - l.e2) / 2 : posOf(l.L2, l.e2, l.n2, q);  // a ramp shorter than its part: flush at the high end
                out->push_back(tile(l, mid + l.X * u + l.Y * v + l.Z * (b.sz / 2 - layer * l.h), b.flags, bi));
            }
    return true;
}
// Everything fixed of a map, in the table's order. False: a floor that must be there has no part
bool plan(int mi, const Vector3& o, std::vector<Piece>* out, std::string* why) {
    const Map& m = *kMaps[mi];
    out->clear();
    for (int bi = 0; bi < m.nBoxes; ++bi) {
        if (m.boxes[bi].flags & B_ROAM) continue;
        if (!fill(m, bi, o, out) && (m.boxes[bi].flags & B_MUST)) return *why = "no part is left for a floor that must be there", false;
    }
    for (int k = 0; k < m.nDecos; ++k) {
        const Deco& d = m.decos[k];
        const float yaw = d.yaw * .0174533f;
        out->push_back({-1, d.key, o + vec(d.x, d.y, d.z), Axes{vec(std::cos(yaw), std::sin(yaw), 0), vec(-std::sin(yaw), std::cos(yaw), 0), vec(0, 0, 1)}, uint8_t(d.flags | B_SOFT), -1, Entity{}});
    }
    return true;
}

// ---- Making and taking away ----
bool valid(uint64_t key) { return (vh::invoke<uint64_t>(0xF848F103C6D37271ull, key) & 0xFF) != 0; }  // IS_MODEL_VALID
bool sizes(uint64_t key, Vector3* lo, Vector3* hi) {
    alignas(16) float a[8] = {}, b[8] = {};
    vh::invoke<void>(0x2FAB58182347222Aull, key, reinterpret_cast<Any>(a), reinterpret_cast<Any>(b));  // GET_MODEL_DIMENSIONS
    *lo = vec(a[0], a[1], a[2]), *hi = vec(b[0], b[1], b[2]);
    const Vector3 d = *hi - *lo;
    return finite(*lo) && finite(d) && std::min(d.x, std::min(d.y, d.z)) > .01f && std::max(d.x, std::max(d.y, d.z)) < 300.f;
}
Vector3 anglesOf(const Axes& a) {  // as angles() in bodies.h, and right for a part that stands on its nose too
    if (std::fabs(a.f.z) < .9999f) return angles(a);
    return vec(a.f.z > 0 ? 1.5707963f : -1.5707963f, 0, std::atan2(a.r.y, a.r.x));
}
void putPiece(const Piece& p) {
    ENTITY::SET_ENTITY_ROTATION(p.e, anglesOf(p.ax), 2, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p.e, p.at, FALSE, FALSE, FALSE, 0);
}
void destroy(Entity e);
int roomKept() {  // of the game's places for things made (making.h): what the map leaves for you, your friends and the game
    int all = 0;
    roomLeft(&all);
    return std::max(120, all / 8);
}
bool create(Piece* p) {  // worker fiber: it takes the game some frames. p: never one of g_pieces, which may be gone after that. False too when the map was taken down
    Entity e;
    const Still still;
    if (!makeThing(p->key, p->at, &e, roomKept()) || !exists(e)) return false;
    if (!still.ok()) return destroy(e), false;  // no list has it: nobody else would take it away
    p->e = e;
    g_ids.insert(e.a);
    ++g_made_;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    putPiece(*p);
    ENTITY::SET_ENTITY_VISIBLE(e, !(p->flags & B_HIDDEN));
    ENTITY::SET_ENTITY_LOD_DIST(e, 3000);  // unproven: whether this game draws a prop that far
    if (p->part >= 0 && g_tint[p->part]) OBJECT::SET_OBJECT_TINT_INDEX(e, g_tint[p->part]);
    return true;
}
void destroy(Entity e) {
    if (!e.valid()) return;
    g_ids.erase(e.a);
    if (!exists(e)) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;
    OBJECT::DELETE_OBJECT(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
}
void teardown() {
    if (g_built >= 0 || !g_pieces.empty()) logf("places: %s is taken down (%d pieces, %zu of the floor that moves)", g_built >= 0 ? kMaps[g_built]->name : "the map", g_live, g_roam.have.size());
    for (const Piece& p : g_pieces) destroy(p.e);
    for (const auto& c : g_roam.have) destroy(c.second);
    for (uint64_t key : g_keys) vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    g_keys.clear();
    g_live = g_fixedMost = 0;
    g_pieces.clear();
    g_roam = Roam{};
    g_ids.clear();
    g_built = -1;
    g_ready = false;
    g_stamp = 0;
    ++g_down, g_layAt = 0;
}
// What you made and left out there stays where it is: held while the floor is away, let go again when it is back.
void park(int mi, const Vector3& o) {
    const Entity mine_ = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity{};
    int n = 0;
    for (const Thing& t : g_made) {
        if (t.kind == LINK || !exists(t.e) || t.e == mine_ || has(g_parked, t.e) || has(g_frozen, t.e)) continue;
        const Vector3 at = outOf(t.e, vec(0, 0, 0));
        if (flat(at - o) > kMaps[mi]->radius + 50) continue;
        freeze(t.e, true);  // as if you had frozen it: falling.h and the guns leave it be
        g_parked.push_back(t.e);
        ++n;
    }
    if (n) logf("places: %d things of yours stay at %s, held still until you're back", n, kMaps[mi]->name);
}
void unpark(int mi, const Vector3& o) {  // mi < 0: all of them
    for (size_t i = g_parked.size(); i-- > 0;) {
        const Entity e = g_parked[i];
        if (exists(e) && mi >= 0 && flat(outOf(e, vec(0, 0, 0)) - o) > kMaps[mi]->radius + 50) continue;
        if (exists(e)) freeze(e, false);  // also when g_frozen was emptied meanwhile: toolsLeaving()
        g_parked.erase(g_parked.begin() + long(i));
    }
}

// ---- What only the running game can tell ----
bool checkPart(int pi, const Vector3& o) {  // worker fiber. Its size, and whether a ray from above finds its top, level
    const Part& p = kParts[pi];
    Known& k = g_part[pi];
    const uint32_t gen = g_gen;
    if (!valid(p.key)) return putOut(pi, "the game doesn't have it"), false;
    if (!loadModel(p.key)) return gen == g_gen ? putOut(pi, "it didn't load") : void(), false;  // not while the game loads: that says nothing about the part
    Vector3 lo, hi;
    const Vector3 plo = vec(p.lo[0], p.lo[1], p.lo[2]), phi = vec(p.hi[0], p.hi[1], p.hi[2]);
    if (!sizes(p.key, &lo, &hi)) lo = plo, hi = phi, logf("places: part %d (%s): the game tells no size, the table's is used", pi, p.name);
    else if (size(lo - plo) > .03f || size(hi - phi) > .03f)
        logf("places: part %d (%s): the game says %.2f %.2f %.2f to %.2f %.2f %.2f, the table %.2f %.2f %.2f to %.2f %.2f %.2f; the game's is used", pi, p.name, lo.x, lo.y, lo.z, hi.x, hi.y, hi.z, plo.x, plo.y, plo.z, phi.x, phi.y, phi.z);
    k.lo = lo, k.hi = hi, k.rise = p.gap, k.state = 1;
    Box b{p.mat, FLOOR, 0, 0, 0, 1, 1, 1, 0, 0, 0};
    Lay l;
    if (!layOf(b, &l, pi)) return putOut(pi, "it can't be laid"), false;  // laid as a floor part, whatever it is for
    const Vector3 top = o + vec(0, 0, 70);
    Piece t = tile(l, top, 0, -1);
    if (!create(&t)) return gen == g_gen ? putOut(pi, "the game wouldn't make one") : void(k.state = 0), false;
    WAIT(0);
    WAIT(0);
    if (gen != g_gen) return destroy(t.e), --g_made_, k.state = 0, false;  // the same: it is tried again on the next trip
    const bool walked = (p.uses & (1 << FLOOR | 1 << RAMP)) != 0;
    int hits = 0;
    float lowest = 1e9f, highest = -1e9f, sum = 0;
    for (int a = -1; a <= 1; ++a)
        for (int q = -1; q <= 1; ++q) {
            const Vector3 at = top + l.X * (a * .44f * l.e1) + l.Y * (q * .44f * l.e2);
            const Hit h = fall::ray(at + vec(0, 0, 1.5f), at - vec(0, 0, l.h + 1.f), me());
            if (!h.any || !(h.e == t.e)) continue;
            ++hits, sum += h.at.z, lowest = std::min(lowest, h.at.z), highest = std::max(highest, h.at.z);
        }
    destroy(t.e);
    --g_made_;
    const float mean = hits ? sum / hits : 0;
    logf("places: part %d (%s): %.2f x %.2f, %.2f thick, %d of 9 rays hit its top, level within %.3f m, top %.3f m off", pi, p.name, l.e1, l.e2, l.h, hits, hits ? highest - lowest : 0.f, hits ? mean - top.z : 0.f);
    if (!hits) return putOut(pi, "a ray goes through it: nothing to stand on"), false;
    if (!walked) return true;  // a wall only has to be there
    if (hits < 9) return putOut(pi, "its top has holes"), false;
    if (highest - lowest > .05f) return putOut(pi, "its top isn't level"), false;
    if (std::fabs(mean - top.z) > .6f) return putOut(pi, "its top isn't where its size says"), false;
    k.rise = p.gap - (mean - top.z);
    return true;
}
bool checkParts(int mi, const Vector3& o) {  // until every part the map would use is known
    const uint32_t gen = g_gen;
    for (int round = 0; round < 60; ++round) {
        int todo = -1;
        for (int bi = 0; bi < kMaps[mi]->nBoxes && todo < 0; ++bi) {
            Lay l;
            if (layOf(kMaps[mi]->boxes[bi], &l) && !g_part[l.part].state) todo = l.part;
        }
        if (todo < 0) return true;
        checkPart(todo, o);
        if (!exists(me()) || gen != g_gen) return false;
    }
    return true;
}
// The spot: is there sea, is it open, does the game leave you alone there. Null: fine
const char* checkSite(int spot, int mi, const Entity& mover, const Vector3& hold, int hp, int* seaCm) {
    const Ped p = me();
    const float x = kSites[spot][0], y = kSites[spot][1] + mi * kApart;
    bool got = false;
    float sea = 0, wave = -1e9f;
    for (int k = 0; k < 30; ++k) {
        WAIT(100);
        if (!exists(p) || !exists(mover) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || DLC::GET_IS_LOADING_SCREEN_ACTIVE()) return "the game ended it";
        if (size(outOf(mover, vec(0, 0, 0)) - hold) > 5) return "the game moved you away from there";
        if (ENTITY::GET_ENTITY_HEALTH(p) < hp - 1) return "the game hurt you there";
        alignas(16) float h[4] = {}, w[4] = {};
        if (WATER::GET_WATER_HEIGHT_NO_WAVES(vec(x, y, 60), reinterpret_cast<Any>(h)) && std::isfinite(h[0])) got = true, sea = h[0];
        if (WATER::GET_WATER_HEIGHT(vec(x, y, 60), reinterpret_cast<Any>(w)) && std::isfinite(w[0])) wave = std::max(wave, w[0]);
        if (got && k >= 9) break;
    }
    if (!got) return "there is no sea";
    const float r = kMaps[mi]->radius * .7f;
    for (int k = 0; k < 5; ++k) {
        alignas(16) float g[4] = {}, n[4] = {};
        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec(x + (k == 1) * r - (k == 2) * r, y + (k == 3) * r - (k == 4) * r, sea + 90), reinterpret_cast<Any>(g), reinterpret_cast<Any>(n)) && std::isfinite(g[0]) && g[0] > sea - 1) return "there is land";
    }
    logf("places: spot %d: the sea is %.2f m high, waves up to %.2f m, nothing moved or hurt you", spot, sea, wave - sea);
    if (kOver[mi] >= 4 && wave > sea + kOver[mi] - 1.5f) return "the waves are too high just now";
    *seaCm = int(std::lround(sea * 100));
    return nullptr;
}

void fewer(const char* why);
// ---- The floor that moves along (B_ROAM) ----
uint32_t cellOf(int a, int q) { return uint32_t(a) << 16 | uint32_t(q); }
Piece roamTile(int a, int q) {
    return tile(g_roam.lay, g_roam.top + g_roam.X * posOf(g_roam.L1, g_roam.e1, g_roam.n1, a) + g_roam.Y * posOf(g_roam.L2, g_roam.e2, g_roam.n2, q), g_roam.flags, g_roam.box);
}
void roamWant(const Vector3& at, float r, std::vector<std::pair<float, uint32_t>>* out, float bias) {
    const Roam& g = g_roam;
    const float u = dot(at - g.top, g.X), v = dot(at - g.top, g.Y), s1 = g.n1 > 1 ? (g.L1 - g.e1) / (g.n1 - 1) : g.e1, s2 = g.n2 > 1 ? (g.L2 - g.e2) / (g.n2 - 1) : g.e2;
    const int a0 = int(std::floor((u - r + g.L1 / 2 - g.e1) / s1)), a1 = int(std::ceil((u + r + g.L1 / 2) / s1)), q0 = int(std::floor((v - r + g.L2 / 2 - g.e2) / s2)), q1 = int(std::ceil((v + r + g.L2 / 2) / s2));
    for (int a = std::max(0, a0); a <= std::min(g.n1 - 1, a1); ++a)
        for (int q = std::max(0, q0); q <= std::min(g.n2 - 1, q1); ++q) {
            const float du = std::max(0.f, std::fabs(posOf(g.L1, g.e1, g.n1, a) - u) - g.e1 / 2), dv = std::max(0.f, std::fabs(posOf(g.L2, g.e2, g.n2, q) - v) - g.e2 / 2), d = std::sqrt(du * du + dv * dv);
            if (d <= r) out->push_back({d + bias, cellOf(a, q)});
        }
}
// Which parts of it are needed now, nearest first: round you (as far as the objects reach), under what you made, under friends. `work`: how many may be made or moved this time.
// make: false in the tick, which must not wait for the game: then only what is there is moved. False: some lack that would have to be made
bool g_roaming = false;  // the worker is at it, perhaps waiting: the tick keeps off
bool roamUpdate(const Vector3& here, const Vector3& speed, int work, bool wait, bool make = true) {
    Roam& g = g_roam;
    if (!g.on || g.most <= 0 || g_roaming) return true;
    struct At { bool on; ~At() { if (on) g_roaming = false; } } at{make};
    g_roaming = make;
    std::vector<std::pair<float, uint32_t>> want;
    const float area = g.e1 * g.e2, reach = within(std::sqrt(g.most * area * .7f / 3.1416f), 12.f, 220.f);
    if (g.moves) {
        roamWant(here + speed * .8f, reach, &want, 0);
        for (const Thing& t : g_made)
            if (t.kind != LINK && exists(t.e)) roamWant(outOf(t.e, vec(0, 0, 0)), 3.f + size(sizesOf(keyOf(t.e)).hi - sizesOf(keyOf(t.e)).lo) / 2, &want, 5.f);
        std::vector<Entity> friends_;
        friendsHere(&friends_);
        for (const Entity& e : friends_) roamWant(outOf(e, vec(0, 0, 0)), 14.f, &want, 8.f);
    } else roamWant(g.top, 1e4f, &want, 0);  // fixed: the middle, as far as it goes
    std::sort(want.begin(), want.end());
    std::unordered_set<uint32_t> wanted;
    std::vector<uint32_t> lack;
    for (const auto& w : want) {
        if (int(wanted.size()) >= g.most) break;
        if (!wanted.insert(w.second).second) continue;
        if (!g.have.count(w.second)) lack.push_back(w.second);
    }
    std::vector<uint32_t> spare;
    for (const auto& c : g.have)
        if (!wanted.count(c.first)) spare.push_back(c.first);
    for (; int(g.have.size()) > g.most && !spare.empty(); spare.pop_back()) destroy(g.have[spare.back()]), g.have.erase(spare.back());  // more than may be
    if (lack.empty()) return true;
    int done = 0;
    const Still still;
    for (uint32_t cell : lack) {
        if (done >= work) break;
        Piece p = roamTile(int(cell >> 16), int(cell & 0xFFFF));
        if (!spare.empty() && g.moves) {  // one that lies where nobody is
            p.e = g.have[spare.back()];
            g.have.erase(spare.back());
            spare.pop_back();
            if (!exists(p.e)) { g_ids.erase(p.e.a); continue; }
            putPiece(p);
        } else if (int(g.have.size()) < g.most) {
            if (!make) return false;
            if (!create(&p)) {  // the game has no more: this many it is
                if (!still.ok()) return true;
                fewer("the game gives no more objects");
                break;
            }
        } else break;
        g.have[cell] = p.e;
        if (++done % 12 == 0 && wait) {
            WAIT(0);
            if (!still.ok()) return true;
        }
    }
    return true;
}
bool roamStart(int mi, const Vector3& o, int most) {  // worker fiber
    const Map& m = *kMaps[mi];
    Roam& g = g_roam;
    g = Roam{};
    for (int bi = 0; bi < m.nBoxes; ++bi) {
        const Box& b = m.boxes[bi];
        Lay l;
        if (!(b.flags & B_ROAM) || g.on) continue;
        if (!layOf(b, &l)) return false;
        g.on = true, g.box = bi, g.lay = l, g.flags = b.flags, g.part = l.part, g.n1 = l.n1, g.n2 = l.n2, g.e1 = l.e1, g.e2 = l.e2, g.L1 = l.L1, g.L2 = l.L2, g.X = l.X, g.Y = l.Y;
        g.top = o + vec(b.x, b.y, b.z + b.sz / 2);
        g.most = std::min(most, l.n1 * l.n2);
        if (l.n1 > 60000 || l.n2 > 60000) return false;
    }
    if (!g.on) return true;
    if (g.most < 40) return logf("places: only %d objects are left for the floor", g.most), false;
    const bool whole = g.most >= g.n1 * g.n2;
    if (!whole) {  // is a part that was moved solid at once where it is now?
        Piece p = roamTile(0, 0);
        const Piece to = roamTile(g.n1 > 1 ? 1 : 0, g.n2 > 1 ? 1 : 0);
        bool ok = create(&p);
        if (ok) {
            WAIT(0);
            p.at = to.at;
            putPiece(p);
            WAIT(0);
            const Vector3 mid = g.top + g.X * posOf(g.L1, g.e1, g.n1, g.n1 > 1 ? 1 : 0) + g.Y * posOf(g.L2, g.e2, g.n2, g.n2 > 1 ? 1 : 0);
            const Hit h = fall::ray(mid + vec(0, 0, 1.5f), mid - vec(0, 0, 2), me());
            ok = h.any && h.e == p.e && std::fabs(h.at.z - mid.z) < .08f;
            destroy(p.e);
            --g_made_;
        }
        g.moves = ok;
    }
    logf("places: the floor of %.0f x %.0f m would take %d parts, %d can be had: %s", g.L1, g.L2, g.n1 * g.n2, g.most,
         whole ? "it is laid whole" : g.moves ? "its parts lie round you, your friends and your things, and move along" : "a moved part isn't solid at once, so the middle is laid and stays");
    return true;
}

// ---- Building ----
uint32_t stampOf() {  // the same number in every game that planned the same thing, whatever of it exists just now
    uint32_t h = 2166136261u;
    auto add = [&](int64_t v) { for (int i = 0; i < 8; ++i) h = (h ^ uint8_t(v >> i * 8)) * 16777619u; };
    for (const Piece& p : g_pieces) {
        add(int64_t(p.key));
        for (float v : {p.at.x - g_origin.x, p.at.y - g_origin.y, p.at.z - g_origin.z}) add(std::lround(v * 200));
        for (float v : {p.ax.r.x, p.ax.r.y, p.ax.r.z, p.ax.u.x, p.ax.u.y, p.ax.u.z}) add(std::lround(v * 1000));
    }
    add(g_roam.on ? g_roam.n1 * 100000 + g_roam.n2 + g_roam.part * 7 : 0);
    return h ? h : 1;
}
// Who and what needs floor: you (and where you'll be in 2 and 4 seconds), friends, what you made
struct Anchor { Vector3 at; float bias; };
void anchors(const Vector3& here, const Vector3& speed, std::vector<Anchor>* out) {
    out->push_back({here, 0});
    if (size(speed) > 3) out->push_back({here + speed * 2.f, 0}), out->push_back({here + speed * 4.f, 0});
    std::vector<Entity> friends_;
    friendsHere(&friends_);
    for (const Entity& e : friends_) out->push_back({outOf(e, vec(0, 0, 0)), 15});
    for (const Thing& t : g_made)
        if (t.kind != LINK && exists(t.e) && out->size() < 240) out->push_back({outOf(t.e, vec(0, 0, 0)), 40});
}
void fewer(const char* why) {  // the game gives no more: this many it is, from now on
    const int have = g_live + int(g_roam.have.size());
    const int was = g_cap;
    g_cap = std::max(0, have - 6);
    if (g_roam.on) {
        g_roam.most = std::min(g_roam.most, std::max(60, g_cap / 3));
        g_fixedMost = std::max(0, g_cap - g_roam.most);
    } else g_fixedMost = g_cap;
    if (g_cap != was) logf("places: %s at %d objects: from now on at most %d, of them %d fixed pieces; what is nearest to you, your friends and your things is kept", why, have, g_cap, g_fixedMost);
}
// The fixed pieces: those nearest to who and what is there exist, at most g_fixedMost; the rest come as you move. `ms`: how long this may take now.
// True: everything wanted is there. make: false in the tick, which must not wait for the game: it only looks
constexpr uint8_t kRefused = 128;  // a flag of a Piece, beside B_...
bool stream(const Vector3& here, const Vector3& speed, int ms, bool wait, bool make = true) {
    if (g_pieces.empty()) return true;
    if (g_live == int(std::min<size_t>(g_pieces.size(), size_t(g_fixedMost))) && g_live == int(g_pieces.size())) return true;
    std::vector<Anchor> who;
    anchors(here, speed, &who);
    std::vector<std::pair<float, int>> order(g_pieces.size());
    for (size_t i = 0; i < g_pieces.size(); ++i) {
        float best = 1e18f;
        for (const Anchor& a : who) best = std::min(best, size(g_pieces[i].at - a.at) + a.bias);
        order[i] = {best + (g_pieces[i].flags & B_SOFT ? 20.f : 0.f) - (g_pieces[i].flags & B_MUST ? 8.f : 0.f), int(i)};
    }
    std::sort(order.begin(), order.end());
    const size_t keep = size_t(std::min<int>(g_fixedMost, int(g_pieces.size())));
    size_t worst = order.size();
    while (g_live > int(keep) && worst > 0) {  // more than may be: the farthest go
        Piece& far_ = g_pieces[size_t(order[--worst].second)];
        if (far_.e.valid()) destroy(far_.e), far_.e = Entity{}, --g_live;
    }
    ULONGLONG until = GetTickCount64() + ULONGLONG(ms);
    const Still still;
    bool all = true;
    for (size_t k = 0; k < keep; ++k) {
        const size_t n = size_t(order[k].second);
        Piece p = g_pieces[n];
        if (p.e.valid() || p.flags & kRefused) continue;
        if (!make) return false;
        if (GetTickCount64() >= until) {
            if (!wait) { all = false; break; }
            WAIT(0);
            if (!still.ok()) return true;  // taken down meanwhile
            until = GetTickCount64() + ULONGLONG(ms);
        }
        while (g_live >= int(keep) && worst > keep) {  // room first: the one farthest from everybody goes
            Piece& far_ = g_pieces[size_t(order[--worst].second)];
            if (far_.e.valid()) destroy(far_.e), far_.e = Entity{}, --g_live;
        }
        vh::invoke<void>(0x9DB903CF05D701C5ull, p.key, FALSE);  // REQUEST_MODEL
        if (!(vh::invoke<uint64_t>(0x622A2E49ED7C4747ull, p.key) & 0xFF)) { all = false; continue; }  // not loaded just now: next time
        if (!create(&p)) {
            if (!still.ok()) return true;
            if (p.part < 0) { g_pieces[n].flags |= kRefused; continue; }  // a single prop: the map does without. A part was made once already, so there it is the number
            fewer("the game gives no more objects");
            return false;
        }
        g_pieces[n].e = p.e;
        ++g_live;
    }
    return all;
}
bool build(int mi, const Vector3& o, const Vector3& near_, std::string* why) {  // worker fiber
    const ULONGLONG t0 = GetTickCount64();
    const uint32_t gen = g_gen;
    *why = "the game ended it";
    g_cap = g_slow;  // what didn't fit last time may fit now
    if (const int left = roomLeft(); left >= 0) {
        if (left - roomKept() < g_cap) g_cap = std::max(0, left - roomKept());
        logf("places: the game has %d places left for things made, so at most %d objects for the map", left, g_cap);
    }
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (!checkParts(mi, o)) return false;
        std::vector<Piece> all;
        if (!plan(mi, o, &all, why)) return logf("places: %s can't be laid: %s", kMaps[mi]->name, why->c_str()), false;
        bool again = false;
        std::unordered_set<uint64_t> keys;
        for (const Piece& p : all) keys.insert(p.key);
        for (int bi = 0; bi < kMaps[mi]->nBoxes; ++bi) {  // the part of the floor that moves along
            Lay l;
            if ((kMaps[mi]->boxes[bi].flags & B_ROAM) && layOf(kMaps[mi]->boxes[bi], &l)) keys.insert(kParts[l.part].key);
        }
        for (uint64_t key : keys)
            if (!valid(key) || !loadModel(key)) {
                if (gen != g_gen) return false;
                bool part = false;
                for (int pi = 0; pi < kPartN; ++pi)
                    if (kParts[pi].key == key && !isOut(pi)) putOut(pi, "it didn't load"), part = again = true;
                if (!part) all.erase(std::remove_if(all.begin(), all.end(), [&](const Piece& p) { return p.key == key; }), all.end());  // a single prop: the map does without
            }
        if (gen != g_gen) return false;
        if (again) continue;
        for (Piece& p : all)
            if (p.part < 0) {  // a single prop stands with its lowest point there
                Vector3 lo, hi;
                if (sizes(p.key, &lo, &hi)) p.at.z -= lo.z;
            }
        g_built = mi, g_origin = o, g_keys = keys;
        g_pieces = all;
        g_live = 0;
        if (g_cap < 60) return teardown(), *why = "the game doesn't give enough objects for it", false;
        int roam = 0;
        for (int bi = 0; bi < kMaps[mi]->nBoxes; ++bi) roam |= kMaps[mi]->boxes[bi].flags & B_ROAM;
        g_fixedMost = roam ? std::min<int>(int(all.size()), g_cap * 2 / 3) : g_cap;
        if (!roamStart(mi, o, roam ? g_cap - g_fixedMost : 0)) {
            teardown();
            return *why = "the game doesn't give enough objects for it", false;
        }
        g_stamp = stampOf();
        for (int round = 0; round < 40 && exists(me()) && !stream(near_, vec(0, 0, 0), 6, true); ++round) WAIT(0);  // nearest first, some each frame
        roamUpdate(near_, vec(0, 0, 0), 100000, true);
        if (gen != g_gen) return false;
        if (g_cap < 60 || (g_roam.on && g_roam.have.size() < 9)) {
            teardown();
            return *why = "the game doesn't give enough objects for it", false;
        }
        int outs = 0;
        for (int i = 0; i < kPartN; ++i) outs += isOut(i);
        logf("places: %s is laid at spot %d: %d of %zu pieces and %zu of the floor that moves (at most %d objects, %d parts left out), in %llu ms, stamp %08X", kMaps[mi]->name, g_choice.spot, g_live, g_pieces.size(), g_roam.have.size(), g_cap, outs,
             GetTickCount64() - t0, g_stamp);
        for (const Piece& p : g_pieces)
            if (p.e.valid()) { logf("places: drawn up to %d (asked 3000)", ENTITY::GET_ENTITY_LOD_DIST(p.e)); break; }
        return true;
    }
    return *why = "its parts don't come up", false;
}
bool floorAt(const Vector3& p, const Entity& not_) {  // one of our pieces lies under that point, at that height
    const Hit h = fall::ray(p + vec(0, 0, 1.5f), p - vec(0, 0, 2.5f), not_);
    return h.any && piece(h.e) && std::fabs(h.at.z - p.z) < .1f;
}

// ---- Going there and back ----
void hold(const Entity& e, const Vector3& at) {
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, TRUE, 0);
}
Entity moverOf(bool mayDrive) {  // what goes: you, or the car you drive
    const Ped p = me();
    if (!PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return p;
    const Entity car = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    if (mayDrive && g_car && exists(car) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == p) return car;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, TRUE);  // out of the seat
    return p;
}
void backNow(const char* say) {  // at once, from anywhere: where you were, and held until the ground there is loaded
    const Ped p = me();
    if (!exists(p)) return;
    if (g_back.valid) {
        const Entity mover = moverOf(true);
        hold(mover, g_back.at);
        ENTITY::SET_ENTITY_HEADING(mover, g_back.heading);
        g_land = {true, mover, g_back.at, GetTickCount64()};
        guardMe(p);
        logf("places: back to where you were (%s)", say ? say : "asked");
    } else if (g_land.on) {
    } else {
        ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        guardMe(p);
    }
    g_back.valid = false;
    if (say && *say) notify(say);
}
bool placeShields() { return g_shieldOff || g_land.on; }
void landing(ULONGLONG t) {
    if (!g_land.on) return;
    const bool there = exists(g_land.who);
    if (there) STREAMING::REQUEST_COLLISION_AT_COORD(g_land.at);
    if (there && t - g_land.since < 12000 && (t - g_land.since < 600 || !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_land.who))) return;
    if (there) ENTITY::FREEZE_ENTITY_POSITION(g_land.who, FALSE);
    g_land.on = false;
    guardMe(me());
}
const Spot& spotOf(const Map& m, bool car) {
    if (car) return m.car;
    const Spot& f = m.friends[mySlot() & 7];
    return friends() && (f.x != 0 || f.y != 0 || f.z != 0) ? f : m.arrive;
}
void go(int mi, bool hasTo, Vector3 to) {  // worker fiber
    const Ped p = me();
    if (!exists(p) || mi < 0 || mi >= kMapN || mapMissing(mi)) return;
    const Map& m = *kMaps[mi];
    land();
    standUp();
    const Entity mover = moverOf(true);
    const bool car = !(mover == p);
    const Vector3 was = outOf(mover, vec(0, 0, 0));
    if (!g_back.valid && mapAt(was) < 0) g_back = {true, was, ENTITY::GET_ENTITY_HEADING(mover)};
    g_wetSince = 0;
    const int hp = ENTITY::GET_ENTITY_HEALTH(p);
    const uint32_t gen = g_gen;
    Vector3 held = was;
    auto putBack = [&] {  // no way back is known: to where the trip began
        if (!exists(mover)) return;
        if (size(outOf(mover, vec(0, 0, 0)) - held) < 5) {  // still where the trip holds it
            hold(mover, was);
            if (mapAt(was) < 0 && !g_land.on) { g_land = {true, mover, was, GetTickCount64()}; return; }  // land: landing() lets go
        }
        ENTITY::FREEZE_ENTITY_POSITION(mover, FALSE);
    };
    auto off = [&] {  // called off while this fiber waited: leaveAll() has put you back if it knew where to
        if (gen == g_gen) return false;
        teardown();
        if (!g_land.on || !(g_land.who == mover)) putBack();
        return true;
    };
    auto fail = [&](const std::string& s) {
        if (!g_back.valid) putBack();
        g_noAsk = true;
        backNow(s.c_str());
    };
    std::string why = "that spot at sea doesn't work";
    bool site = false;
    const bool theirs_ = g_choice.known && g_choice.by != uint8_t(mySlot());
    for (int s = 0; s < kSiteN && !site && exists(p); ++s) {
        const bool had = g_choice.known;
        const int spot = had ? g_choice.spot : s;
        const Vector3 at = vec(kSites[spot][0] + m.arrive.x, kSites[spot][1] + mi * kApart + m.arrive.y, 95);
        hold(mover, at);
        held = at;
        int sea = g_choice.seaCm;
        const bool stands = g_ready && g_built == mi && flat(g_origin - originOf(spot, mi, 0)) < 1;  // then the spot is fine, whatever the waves do now
        const char* bad = stands ? nullptr : checkSite(spot, mi, mover, at, hp, &sea);
        if (off()) return;
        if (bad) logf("places: spot %d: %s", spot, bad), why = bad;
        else if (g_choice.known && std::abs(sea - g_choice.seaCm) > 30) logf("places: the sea is %d cm high here, %d cm where the map was laid first", sea, g_choice.seaCm), site = true;
        else site = true;
        if (site && !g_choice.known) g_choice.known = true, g_choice.spot = uint8_t(spot), g_choice.seaCm = sea, g_choice.by = uint8_t(mySlot());
        if (had) break;  // not known before: a friend's choice may have come in meanwhile, and that one is tried next
    }
    if (!site || !exists(p)) return fail("The map can't be built here: " + why + ". You're back where you were");
    (void)theirs_;
    const Vector3 o = originOf(g_choice.spot, mi, g_choice.seaCm);
    const Spot& sp = spotOf(m, car);
    Vector3 feet = hasTo ? to : o + vec(sp.x, sp.y, sp.z);
    if (g_built >= 0 && (g_built != mi || g_again)) park(g_built, g_origin), teardown();
    if (g_built != mi || g_again) {
        teardown();
        g_again = false;
        const bool built = build(mi, o, feet, &why);
        if (off()) return;
        if (!built) {
            teardown();
            return fail("The map can't be built here: " + why + ". You're back where you were");
        }
    }
    for (int round = 0; round < 40 && exists(p) && !stream(feet, vec(0, 0, 0), 6, true); ++round) WAIT(0);
    roamUpdate(feet, vec(0, 0, 0), 100000, true);
    bool proven = false;
    for (int round = 0; round < 2 && !proven && exists(p) && gen == g_gen; ++round) {  // the floor under you: there, and still there a moment later
        if (round) feet = o + vec(sp.x, sp.y, sp.z), stream(feet, vec(0, 0, 0), 50, true), roamUpdate(feet, vec(0, 0, 0), 100000, true);  // not where the friend stands: the map's own spot
        for (int k = 0; k < 20 && !proven && gen == g_gen; ++k) {
            WAIT(100);
            if (!floorAt(feet, mover)) continue;
            WAIT(400);
            proven = floorAt(feet, mover);
        }
        if (!hasTo) break;
    }
    if (off()) return;
    if (!proven || !exists(p)) {
        logf("places: no floor was found under %.1f %.1f %.1f", feet.x - o.x, feet.y - o.y, feet.z - o.z);
        teardown();
        return fail("The map can't be built here: the floor under you didn't hold. You're back where you were");
    }
    g_shieldOff = GetTickCount64() + 2500;
    guardMe(p);
    held = feet + vec(0, 0, car ? 1.2f : 1.f);
    hold(mover, held);
    ENTITY::SET_ENTITY_HEADING(mover, hasTo ? ENTITY::GET_ENTITY_HEADING(mover) : sp.yaw * .0174533f);
    WAIT(0);
    if (off()) return;
    ENTITY::FREEZE_ENTITY_POSITION(mover, FALSE);
    unpark(mi, o);
    g_ready = true;
    g_noAsk = false;
    g_tellAt = 0;
    notify((std::string(m.name) + ". Options > Places > Go Back takes you to where you were").c_str());
}
void trip(uint32_t gen, int mi, bool hasTo, const Vector3& to) {  // worker fiber. gen: g_gen when it was asked for
    if (gen != g_gen) return;
    g_running = GetTickCount64() + 120000;  // also when it is called off: until it has noticed and let go of you, no other one
    go(mi, hasTo, to);
    g_running = 0;
    if (gen == g_gen) g_busy = 0;
}
const char* notNow_() {  // why no trip can start now; null: it can
    const Ped p = me();
    if (now().state != SANDBOX_ON || counts::g_phase != counts::OFF) return counts::g_phase != counts::OFF ? "Not while autosave is on or being turned on: your story must never be saved out at sea" : "Only in sandbox mode";
    if (coop::isOn()) return "Not during co-op in story";
    if (g_busy || g_land.on || GetTickCount64() < g_running) return "One moment, I'm still at it";
    if (!exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || isDown()) return "Not while you're down";
    if (notYourself()) return "Be yourself first: Creature Puppet, Back To Yourself";
    if (racing() || (countsRacing() && g_race.order[mySlot()] != kNoPlace)) return "Not during a race";  // nor while its results show: then it still has hold of your car
    if (g_builds.size() >= 8) return "One moment, I'm still busy";
    return nullptr;
}
void ask(int mi, bool hasTo, const Vector3& to) {
    if (const char* why = notNow_()) return notify(why);
    if (const char* why = mapMissing(mi)) return notify(why);
    g_busy = GetTickCount64() + 120000;
    notify((std::string("Going to ") + kMaps[mi]->name + ": hold on while it is built...").c_str());
    g_builds.push_back([=, gen = g_gen] { trip(gen, mi, hasTo, to); });
}
bool out() { return kPlaces_ && (g_busy || g_built >= 0 || g_back.valid || (exists(me()) && mapAt(ENTITY::GET_ENTITY_COORDS(me(), FALSE)) >= 0)); }

// ---- Friends: the same spot and parts for everybody, and invitations ----
int whose() { return g_choice.by < net::kSlots ? g_choice.by : mySlot(); }  // a choice from before this game together is your own
void tell(uint8_t kind) {
    if (!friends() || !g_choice.known) return;
    static uint32_t id = uint32_t(GetTickCount64());
    net::Out o;
    o.put(kind).put(++id).put(uint8_t(g_built < 0 ? 255 : g_built)).put(g_choice.spot).put(uint8_t(whose())).put(int32_t(g_choice.seaCm)).put(g_choice.out[0]).put(g_choice.out[1]).put(g_ready ? g_stamp : 0u);
    say(S_VISIT, o);
}
bool hear(int from, net::In in) {
    if constexpr (!kPlaces_) return false;  // edition.h
    const uint8_t kind = in.get<uint8_t>();
    const uint32_t id = in.get<uint32_t>();
    const uint8_t map = in.get<uint8_t>(), spot = in.get<uint8_t>(), by = in.get<uint8_t>();
    const int32_t sea = in.get<int32_t>();
    const uint64_t o0 = in.get<uint64_t>(), o1 = in.get<uint64_t>();
    const uint32_t stamp = in.get<uint32_t>();
    if (!in.ok || kind > 1 || spot >= kSiteN || (map != 255 && map >= kMapN) || sea < -2000 || sea > 2000 || by >= net::kSlots) return false;
    if (id == g_heardId[from]) return true;
    g_heardId[from] = id;
    g_peerMap[from] = map == 255 ? -1 : map, g_peerStamp[from] = stamp;
    const bool differs = spot != g_choice.spot || sea != g_choice.seaCm || o0 != g_choice.out[0] || o1 != g_choice.out[1];
    if (!g_choice.known || (by < whose() && differs)) {  // the lowest player's choice is everybody's
        const bool had = g_choice.known;
        g_choice.known = true, g_choice.spot = spot, g_choice.seaCm = sea, g_choice.by = by, g_choice.out[0] |= o0, g_choice.out[1] |= o1;
        logf("places: spot %d and the parts are taken over from player %d", spot, by + 1);
        if (had && (g_built >= 0 || g_busy)) g_again = true;  // laid otherwise: once more, their way
    } else if (!differs && g_built >= 0 && int(map) == g_built && stamp && g_stamp && g_ready && stamp != g_stamp && g_said++ < 3) {
        logf("places: %s differs from player %d's (%08X, theirs %08X)", kMaps[g_built]->name, from + 1, g_stamp, stamp);
        notify((std::string("Your ") + kMaps[g_built]->name + " isn't quite the same as " + nameOf(from) + "'s: a part didn't come up for one of you").c_str());
    }
    if (kind == 1 && map != 255 && !(g_invite.from == from && g_invite.map == map && GetTickCount64() + 115000 < g_invite.until)) {  // said three times, heard once
        g_invite = {from, map, GetTickCount64() + 120000};
        notify((nameOf(from) + " invites you to " + kMaps[map]->name + ". To come along: Options > Places > Join " + nameOf(from)).c_str());
    }
    return true;
}

// ---- The menu: Options > Places ----
void items(ULONGLONG t) {
    if constexpr (!kMapN) return;
    static std::string was;
    std::vector<std::pair<std::string, int>> v;
    const int here = g_ready ? g_built : -1;
    for (int mi = 0; mi < kMapN; ++mi) v.push_back({std::string(here == mi ? "You're At " : "Go To ") + kMaps[mi]->name, GO + mi});
    v.push_back({"Go Back", BACK});
    v.push_back({g_car ? "Bring My Car Along: On" : "Bring My Car Along: Off", CAR});
    if (friends() && here >= 0) v.push_back({"Take Friends Along (Invite)", INVITE});
    if (g_invite.from >= 0 && t < g_invite.until && g_net.peers[g_invite.from].in) v.push_back({"Join " + nameOf(g_invite.from) + " At " + kMaps[g_invite.map]->name, JOIN});
    std::string is;
    for (const auto& i : v) is += i.first + "|";
    std::vector<Item>& all = g_tabs[OPTIONS].items;
    auto ours = [](const Item& i) { return i.key >= GO && i.key <= JOIN; };
    if (is == was && std::any_of(all.begin(), all.end(), ours)) return;
    was = is;
    all.erase(std::remove_if(all.begin(), all.end(), ours), all.end());
    for (const auto& i : v) put(OPTIONS, "Places", i.first, uint64_t(i.second));
}
bool act(const Item& i) {
    if constexpr (!kPlaces_) return false;  // edition.h
    if (g_tab != OPTIONS) return false;
    if ((i.key == AUTOSAVE || i.key == GO_ON_WORLD || i.key == GO_ON_STORY || i.key == COOP_STORY) && out() && counts::g_phase == counts::OFF && !coop::isOn())
        return notify("Go back to land first (Options > Places > Go Back): your story must never be saved out at sea"), true;
    if (i.key < GO || i.key > JOIN) return false;
    if (i.key < GO + kMapN || i.key == JOIN) staysHere();  // peers.h
    const Ped p = me();
    if (i.key < GO + kMapN) {
        const int mi = int(i.key) - GO;
        if (g_ready && g_built == mi && !g_busy) {  // there already: to its arrival spot
            if (const char* why = notNow_()) return notify(why), true;
        }
        return ask(mi, false, vec(0, 0, 0)), true;
    }
    switch (int(i.key)) {
        case BACK:
            if (g_busy || g_land.on) return notify("One moment, I'm still at it"), true;
            if (!g_back.valid) return notify(exists(p) && mapAt(ENTITY::GET_ENTITY_COORDS(p, FALSE)) >= 0 ? "You came out here by yourself, so I know no way back. Go to a friend, or use Back To Story Mode" : "You're not at one of the places"), true;
            if (isDown()) return notify("Not while you're down"), true;
            if (rolling()) return notify("Be yourself first: Creature Puppet, Back To Yourself"), true;
            land();
            standUp();
            if (g_built >= 0 && PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && !(moverOf(true) == p)) {}
            return backNow("Back where you were"), true;
        case CAR:
            g_car = !g_car;
            return notify(g_car ? "The car you drive comes along, there and back" : "You go on foot: a car you sit in stays where it is"), true;
        case INVITE:
            if (!friends() || !g_ready) return notify("Go to a place first, with friends in your game"), true;
            for (int k = 0; k < 3; ++k) tell(1);
            return notify("Your friends are invited. Each of them decides"), true;
        case JOIN:
            if (g_invite.from < 0) return true;
            return ask(g_invite.map, false, vec(0, 0, 0)), true;
    }
    return true;
}

// ---- Every frame ----
void leaveAll(const char* say) {  // sandbox ends, or something that saves for real begins
    ++g_gen;
    if (g_back.valid) backNow(say);  // also from beside the map: tick() forgets the way back once you're really gone
    g_back.valid = false;
    if (g_built >= 0) park(g_built, g_origin);
    teardown();
    g_busy = 0;
}
void landAgain(ULONGLONG t) {  // once, after a reload of the add-ons: held still on land until the ground is there
    static bool first = true;
    if (!first) return;
    first = false;
    char b[100] = "";
    float x, y, z;
    const DWORD n = GetEnvironmentVariableA("RYKERS_SANDBOX_LAND", b, sizeof b);
    SetEnvironmentVariableA("RYKERS_SANDBOX_LAND", nullptr);
    if (n && n < sizeof b && sscanf(b, "%f %f %f", &x, &y, &z) == 3 && exists(me())) g_land = {true, PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity(me()), vec(x, y, z), t};  // backNow() held your car, if you were in one
}
void landed(const Ped& p, ULONGLONG t) {  // every frame: the ground under you, then nothing keeps you from harm any more
    landing(t);
    if (g_shieldOff && t >= g_shieldOff && !g_land.on) g_shieldOff = 0, guardMe(p);
}
void tick(bool on, bool loading, ULONGLONG t) {
    landAgain(t);
    if constexpr (!kPlaces_) {  // edition.h. The way back from a map (maps.h) lands here as well: without this you'd be held still for good
        if (!loading && exists(me())) landed(me(), t);
        return;
    }
    static bool first = true;
    if (first) {
        first = false;
        for (int& m : g_peerMap) m = -1;
    }
    if (kPlaces_ && on) items(t);
    if (!friends()) g_choice.by = 255;  // nobody's number: the next game together has its own
    const Ped p = me();
    if (loading || !exists(p)) {
        if (loading && (g_built >= 0 || g_back.valid || g_busy)) {  // the world is made anew (a death, a load): nothing of it is left
            logf("places: the game loads: the map is gone with it");
            ++g_gen, ++g_down, g_layAt = 0;
            g_pieces.clear(), g_keys.clear(), g_live = g_fixedMost = 0, g_roam = Roam{}, g_ids.clear(), g_built = -1, g_ready = false, g_back.valid = false, g_land.on = false, g_shieldOff = 0, g_busy = 0, g_parked.clear();
        }
        return;
    }
    landed(p, t);
    if (g_busy && t > g_busy) g_busy = 0;  // the job was thrown away
    const bool allowed = on && now().state == SANDBOX_ON && counts::g_phase == counts::OFF && !coop::isOn();
    if (!allowed) {
        if (g_built >= 0 || g_back.valid || g_busy) leaveAll(counts::g_phase != counts::OFF ? "You're back on land: your story is never saved out at sea" : "You're back on land");
        return;
    }
    if (g_busy) return;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    const int here = mapAt(at);
    if (g_built >= 0 && here != g_built && !g_land.on) {  // you're gone: so is the map
        if (!g_awaySince) g_awaySince = t;
        if (t - g_awaySince > 1500) park(g_built, g_origin), teardown();
    } else g_awaySince = 0;
    if (here < 0) g_noAsk = false;
    if (g_built < 0 && here < 0 && g_back.valid && !g_land.on && (farOff(at) || flat(at - g_back.at) < 300)) g_back.valid = false, logf("places: on land again, by another way");
    if (here >= 0 && g_built < 0 && !g_land.on && !g_noAsk && !notNow_() && !flying() && !rolling()) ask(here, true, vec(at.x, at.y, originOf(g_choice.spot, here, g_choice.seaCm).z));  // come by another way: the map all the same
    if (g_again && g_ready && here == g_built && !g_noAsk && !notNow_()) ask(here, false, vec(0, 0, 0));
    {  // does the game get slow with the map? Then fewer pieces, those that are near
        static float idle = 0, sum = 0;
        static int n = 0, of = -2;
        if (g_built < 0) idle = idle > 0 ? idle * .98f + g_step * .02f : g_step;
        if (of != g_built || !g_ready) of = g_built, n = 0, sum = 0;
        else if (g_ready && here == g_built && n >= 0) {
            sum += g_step;
            if (++n == 200) {
                const float avg = sum / n;
                const int have = g_live + int(g_roam.have.size());
                logf("places: a frame takes %.0f ms here with %d objects, %.0f ms before", avg * 1000, have, idle * 1000);
                n = -1;
                if (avg > .05f && idle > 0 && avg > idle * 2.2f && have > 200) {
                    g_cap = g_slow = have * 6 / 10;
                    if (g_roam.on) g_roam.most = std::min(g_roam.most, std::max(60, g_cap / 3));
                    g_fixedMost = g_cap - (g_roam.on ? g_roam.most : 0);
                    logf("places: that is too slow: from now on at most %d objects, those nearest to you, your friends and your things", g_cap);
                }
            }
        }
    }
    if (g_ready && here == g_built) {
        static Vector3 last;
        static ULONGLONG lastAt = 0;
        const Vector3 v = lastAt && t > lastAt && t - lastAt < 500 ? (at - last) * (1000.f / float(t - lastAt)) : vec(0, 0, 0);
        last = at, lastAt = t;
        if (t >= g_roam.next) {  // here only what is there is moved: making one takes the game some frames, and that is the worker's to wait for
            g_roam.next = t + 100;
            const Vector3 fast = atMost(v, 80.f);
            const bool whole = roamUpdate(at, fast, 60, false, false);
            if (t >= g_layAt && g_builds.size() < 8 && !(whole && stream(at, fast, 3, false, false))) {
                g_layAt = t + 5000;  // or as soon as that is done
                g_builds.push_back([at, fast, still = Still()] {
                    for (int k = 0; k < 4 && still.ok() && !stream(at, fast, 3, false); ++k) WAIT(0);
                    if (still.ok()) roamUpdate(at, fast, 12, false);
                    if (still.ok()) g_layAt = 0;
                });
            }
        }
        // In the sea beside it, on foot: up again on the map (not where the map reaches down to the water and has its own way out)
        const bool wet = kOver[g_built] >= 4 && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && !flying() && !rolling() && at.z < g_origin.z - kOver[g_built] + 1.2f && ENTITY::IS_ENTITY_IN_WATER(p);
        if (!wet) g_wetSince = 0;
        else if (!g_wetSince) g_wetSince = t;
        else if (t - g_wetSince > 2500 && !notNow_()) {
            g_wetSince = 0;
            notify("You fell in the sea: up again on the map");
            g_busy = t + 120000;
            const int mi = g_built;
            g_builds.push_back([mi, gen = g_gen] { trip(gen, mi, false, vec(0, 0, 0)); });
        }
    }
    static ULONGLONG parkAt = 0;
    if (t >= parkAt) {  // what lies at a map that isn't there is held still
        parkAt = t + 2000;
        if (g_choice.known)
            for (int mi = 0; mi < kMapN; ++mi)
                if (mi != g_built) park(mi, originOf(g_choice.spot, mi, g_choice.seaCm));
    }
    if (friends() && g_choice.known && t >= g_tellAt) g_tellAt = t + 5000, tell(0);
}
void unloading() {  // Insert, or the game closes: nothing may be left that nobody could take away
    const Ped p = me();
    if (g_land.on && exists(g_land.who)) {
        char b[100];
        snprintf(b, sizeof b, "%f %f %f", g_land.at.x, g_land.at.y, g_land.at.z);
        SetEnvironmentVariableA("RYKERS_SANDBOX_LAND", b);
    } else if (exists(p) && g_back.valid) {
        char b[100];
        snprintf(b, sizeof b, "%f %f %f", g_back.at.x, g_back.at.y, g_back.at.z);
        SetEnvironmentVariableA("RYKERS_SANDBOX_LAND", b);
        backNow(nullptr);
    }
    unpark(-1, vec(0, 0, 0));
    teardown();
}
int goTo(const Vector3& to, bool quiet) {  // peers.h, on the worker fiber: Go To a friend who is out there
    const int mi = mapAt(to);
    if (mi < 0 || (g_ready && g_built == mi && !g_again)) return PLACE_LAND;
    if (const char* why = notNow_()) return quiet ? void() : notify(why), PLACE_LATER;
    g_busy = GetTickCount64() + 120000;
    trip(g_gen, mi, true, to);
    return g_ready && g_built == mi ? PLACE_THERE : PLACE_NOT;
}
bool up(const Ped& p, const Vector3& fell, Vector3* to) {  // life.h, on the worker fiber: Quick Respawn out there. True: you are put on the map
    if (!g_ready || g_built < 0 || mapAt(fell) != g_built) return false;
    const Spot& s = spotOf(*kMaps[g_built], false);
    *to = g_origin + vec(s.x, s.y, s.z + 1.f);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, *to, FALSE, FALSE, TRUE, 0);
    stream(*to, vec(0, 0, 0), 30, false);
    roamUpdate(*to, vec(0, 0, 0), 100000, false);
    return true;
}
}  // namespace places
#include "areaa_off.h"  // public.h: Area A is not in the public build

// What the other files ask
bool placeParked(const Entity& e) { return has(places::g_parked, e); }              // guns.h: yours, held still at a map that isn't there
bool walkPiece(const Entity& e);  // walk.h: a slab of a map's floor
bool placePiece(const Entity& e) { return places::piece(e) || walkPiece(e); }                       // guns.h: it is the world, not a thing
bool placesOn(const Vector3& p) { return places::g_built >= 0 && places::mapAt(p) == places::g_built; }  // menu.h: the floor there is ours
bool mapsOut();  // maps.h
bool countsAtSea() { return places::out() || areaa::out() || mapsOut(); }          // counts.h, coop.h
bool hearVisit(int from, net::In in) { return places::hear(from, in); }             // things.h
bool hearArea(int from, net::In in) { return areaa::hear(from, in); }
int areaBox(uint64_t key) { return key == areaa::kShow ? int(areaa::g_show) : -1; }  // races.h: the tick box Area A
bool placeAct(const Item& i) { return areaa::act(i) || places::act(i); }
void placesTick(bool on, bool loading, ULONGLONG t) { places::tick(on, loading, t), areaa::tick(on, loading, t); }
void placesUnloading() { areaa::unloading(), places::unloading(); }  // Area A first: places.h keeps where it put you
int placeGoTo(const Vector3& to, bool quiet) { const int a = areaa::goTo(to, quiet); if (a >= 0) return a; if (places::mapAt(to) >= 0 && !places::notNow_()) areaa::handOver(); return places::goTo(to, quiet); }  // peers.h
bool placeSafe() { return places::placeShields(); }
bool placeWaits(const Vector3& to) { return places::g_choice.by != 0 && places::mapAt(to) >= 0; }
bool placeUp(const Ped& p, const Vector3& fell, Vector3* to) { return places::up(p, fell, to); }  // life.h
