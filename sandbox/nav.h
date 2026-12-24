// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// nav.h: the walk mesh of a mounted map, without a single game call. Works in the map's frame (metres, z up), like mounted_core.h.
// Areas are upright rectangles seen from above with a height at each corner; links join them over a portal (the piece of edge you cross).
// 1. parse()/write(): "RYKERS WALKMESH 1", checked to the last byte before anything is kept.
// 2. nearest(): the area under or next to a point, through a grid.
// 3. Path: A* that can stop after any number of steps and go on next frame; pull(): the shortest line through the portals.
// 4. Doors: a link or area may carry a door's number; its state (open, closed, locked) is asked at search time, so nothing is rebuilt.
// 5. Crowd: many askers, a fixed number of steps a frame, first come first served.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>

namespace nav {
struct P { float x = 0, y = 0, z = 0; };
inline P pt(float x, float y, float z) { P p; p.x = x, p.y = y, p.z = z; return p; }
inline P operator+(P a, P b) { return pt(a.x + b.x, a.y + b.y, a.z + b.z); }
inline P operator-(P a, P b) { return pt(a.x - b.x, a.y - b.y, a.z - b.z); }
inline P operator*(P a, float k) { return pt(a.x * k, a.y * k, a.z * k); }
inline float flat(P a) { return sqrtf(a.x * a.x + a.y * a.y); }
inline float dist(P a, P b) { const P d = a - b; return sqrtf(d.x * d.x + d.y * d.y + d.z * d.z); }
inline bool good(float a) { return a == a && fabsf(a) <= 16384.f; }

enum Kind : uint8_t { WALK = 0, DROP, JUMP, LADDER_UP, LADDER_DOWN, kKinds };  // DROP: one way down; JUMP: up onto something
enum AreaFlag : uint16_t { A_MAIN = 1, A_CROUCH = 2, A_WATER = 4, A_AVOID = 8 };  // A_MAIN: joined to a player start
constexpr uint16_t kNoDoor = 0xFFFF;
constexpr uint32_t kNone = 0xFFFFFFFFu, kMostAreas = 400000, kMostLinks = 3000000;

struct Area {
    float x0, y0, x1, y1, z[4];  // z at (x0,y0) (x1,y0) (x0,y1) (x1,y1)
    uint32_t first;              // its links: [first, first + links)
    uint16_t links, flags, door, island;
    P mid() const { return pt((x0 + x1) / 2, (y0 + y1) / 2, (z[0] + z[1] + z[2] + z[3]) / 4); }
    float at(float x, float y) const {
        const float u = x1 > x0 ? std::min(1.f, std::max(0.f, (x - x0) / (x1 - x0))) : 0, v = y1 > y0 ? std::min(1.f, std::max(0.f, (y - y0) / (y1 - y0))) : 0;
        return (z[0] * (1 - u) + z[1] * u) * (1 - v) + (z[2] * (1 - u) + z[3] * u) * v;
    }
    P clamp(P p) const { const float x = std::min(x1, std::max(x0, p.x)), y = std::min(y1, std::max(y0, p.y)); return pt(x, y, at(x, y)); }
};
struct Link { uint32_t to; uint8_t kind, pad; uint16_t door; P a, b, land; };  // a, b: the portal on this side; land: where you come down (a walk link: unused, 0)
static_assert(sizeof(Area) == 44 && sizeof(Link) == 44, "the file holds these as they are");

struct Mesh {
    uint32_t floorCrc = 0, floorBytes = 0, doors = 0;  // which floor it was made from (the .rfloor's bsp checksum and size)
    float tall = 0, wide = 0, step = 0;                // the person it was made for
    P lo, hi;
    std::vector<Area> areas;
    std::vector<Link> links;
    // the grid: made by index(), not in the file
    float cell = 4;
    int gx = 0, gy = 0;
    std::vector<uint32_t> start, item;
    size_t bytes() const { return areas.size() * sizeof(Area) + links.size() * sizeof(Link) + (start.size() + item.size()) * 4; }
    void index() {
        const float w = std::max(1.f, hi.x - lo.x), h = std::max(1.f, hi.y - lo.y);
        cell = std::max(4.f, sqrtf(w * h / 1.0e6f));
        gx = int(w / cell) + 1, gy = int(h / cell) + 1;
        start.assign(size_t(gx) * gy + 1, 0);
        const auto each = [&](auto&& fn) {
            for (uint32_t i = 0; i < areas.size(); ++i) {
                const Area& a = areas[i];
                for (int y = cy(a.y0); y <= cy(a.y1); ++y)
                    for (int x = cx(a.x0); x <= cx(a.x1); ++x) fn(size_t(y) * gx + x, i);
            }
        };
        each([&](size_t c, uint32_t) { ++start[c + 1]; });
        for (size_t c = 1; c < start.size(); ++c) start[c] += start[c - 1];
        item.resize(start.back());
        std::vector<uint32_t> at(start.begin(), start.end() - 1);
        each([&](size_t c, uint32_t i) { item[at[c]++] = i; });
    }
    int cx(float x) const { return std::min(gx - 1, std::max(0, int((x - lo.x) / cell))); }
    int cy(float y) const { return std::min(gy - 1, std::max(0, int((y - lo.y) / cell))); }
    // The area nearest to p within `reach` metres to the side, at most `down` under and `up` over it. Heights count double: a floor over you isn't near
    uint32_t nearest(P p, float reach = 2, P* on = nullptr, float down = 3, float up = 1, uint16_t need = 0) const {
        if (areas.empty() || start.empty() || !good(p.x) || !good(p.y) || !good(p.z)) return kNone;
        uint32_t best = kNone;
        float bd = 1e30f;
        P bp;
        for (int y = cy(p.y - reach); y <= cy(p.y + reach); ++y)
            for (int x = cx(p.x - reach); x <= cx(p.x + reach); ++x)
                for (uint32_t k = start[size_t(y) * gx + x]; k < start[size_t(y) * gx + x + 1]; ++k) {
                    const Area& a = areas[item[k]];
                    if ((a.flags & need) != need) continue;
                    const P q = a.clamp(p);
                    const float f = flat(q - p), dz = q.z - p.z;
                    if (f > reach || dz > up || dz < -down) continue;
                    const float d = f + 2 * fabsf(dz);
                    if (d < bd) bd = d, best = item[k], bp = q;
                }
        if (on && best != kNone) *on = bp;
        return best;
    }
};

// Can you walk the straight line p -> q on the mesh, starting in area `a`? Only plain links without a door count
inline bool straight(const Mesh& m, uint32_t a, P p, P q, int* cost = nullptr, int mostHops = 400) {
    const float dx = q.x - p.x, dy = q.y - p.y;
    uint32_t was = kNone;
    float done = 0;
    for (int hops = 0; hops < mostHops && a != kNone; ++hops) {
        if (cost) ++*cost;
        const Area& r = m.areas[a];
        if (r.door != kNoDoor) return false;
        const float tx = dx > 1e-6f ? (r.x1 - p.x) / dx : dx < -1e-6f ? (r.x0 - p.x) / dx : 1e9f, ty = dy > 1e-6f ? (r.y1 - p.y) / dy : dy < -1e-6f ? (r.y0 - p.y) / dy : 1e9f;
        const float t = std::max(done, std::min(tx, ty));  // where the line leaves this area
        if (t >= 1) return fabsf(r.at(q.x, q.y) - q.z) < .6f;
        const float x = p.x + dx * t, y = p.y + dy * t;
        uint32_t next = kNone;
        float best = .02f;
        for (uint32_t k = r.first; k < r.first + r.links; ++k) {
            const Link& l = m.links[k];
            if (l.kind != WALK || l.door != kNoDoor || l.to == was) continue;
            const float ox = std::max(0.f, std::max(std::min(l.a.x, l.b.x) - x, x - std::max(l.a.x, l.b.x))), oy = std::max(0.f, std::max(std::min(l.a.y, l.b.y) - y, y - std::max(l.a.y, l.b.y)));
            const float o = std::max(ox, oy);
            if (o < best) best = o, next = l.to;
        }
        was = a, a = next, done = t;
    }
    return false;
}

inline uint32_t crc(const uint8_t* p, size_t n) {  // IEEE 802.3, as the floors
    static const std::vector<uint32_t> table = [] {
        std::vector<uint32_t> t(256);
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}
// The file: 20 bytes of text, a 64 byte head, the areas, the links, a CRC-32 of all before it. Little-endian
constexpr char kMagic[21] = "RYKERS WALKMESH 1\n\0\0";
struct Head { uint32_t size, floorCrc, floorBytes, areas, links, doors; float tall, wide, step; P lo, hi; uint32_t spare; };
static_assert(sizeof(Head) == 64, "the head is 64 bytes");
inline std::vector<uint8_t> write(const Mesh& m) {
    Head h{};
    h.floorCrc = m.floorCrc, h.floorBytes = m.floorBytes, h.areas = uint32_t(m.areas.size()), h.links = uint32_t(m.links.size()), h.doors = m.doors;
    h.tall = m.tall, h.wide = m.wide, h.step = m.step, h.lo = m.lo, h.hi = m.hi;
    const size_t na = m.areas.size() * sizeof(Area), nl = m.links.size() * sizeof(Link), n = 20 + sizeof h + na + nl + 4;
    h.size = uint32_t(n);
    std::vector<uint8_t> b(n);
    memcpy(b.data(), kMagic, 20);
    memcpy(b.data() + 20, &h, sizeof h);
    if (na) memcpy(b.data() + 20 + sizeof h, m.areas.data(), na);
    if (nl) memcpy(b.data() + 20 + sizeof h + na, m.links.data(), nl);
    const uint32_t c = crc(b.data(), n - 4);
    memcpy(b.data() + n - 4, &c, 4);
    return b;
}
// Null: good, and *m is ready to ask. Else why not, and *m is empty. wantCrc/wantBytes: the floor it must belong to (0, 0: any)
inline const char* parse(const uint8_t* d, size_t n, Mesh* m, uint32_t wantCrc = 0, uint32_t wantBytes = 0) {
    *m = Mesh{};
    if (!d || n < 20 + sizeof(Head) + 4) return "too short to be a walk mesh";
    if (memcmp(d, kMagic, 16) != 0) return "not a walk mesh";
    if (memcmp(d, kMagic, 20) != 0) return "a walk mesh of another version";
    Head h;
    memcpy(&h, d + 20, sizeof h);
    if (h.areas < 1 || h.areas > kMostAreas || h.links > kMostLinks || h.doors > 4096) return "its counts are out of range";
    const uint64_t want = 20ull + sizeof(Head) + uint64_t(h.areas) * sizeof(Area) + uint64_t(h.links) * sizeof(Link) + 4;
    if (want != n || h.size != n) return "its length doesn't fit its counts";
    uint32_t c;
    memcpy(&c, d + n - 4, 4);
    if (crc(d, n - 4) != c) return "its checksum is wrong (damaged or cut short)";
    if ((wantCrc || wantBytes) && (h.floorCrc != wantCrc || h.floorBytes != wantBytes)) return "made from another version of the map";
    for (float f : {h.lo.x, h.lo.y, h.lo.z, h.hi.x, h.hi.y, h.hi.z, h.tall, h.wide, h.step})
        if (!good(f)) return "its sizes aren't numbers";
    if (h.hi.x < h.lo.x || h.hi.y < h.lo.y || h.hi.z < h.lo.z) return "its box is inside out";
    Mesh r;
    r.floorCrc = h.floorCrc, r.floorBytes = h.floorBytes, r.doors = h.doors, r.tall = h.tall, r.wide = h.wide, r.step = h.step, r.lo = h.lo, r.hi = h.hi;
    r.areas.resize(h.areas), r.links.resize(h.links);
    memcpy(r.areas.data(), d + 20 + sizeof h, h.areas * sizeof(Area));
    if (h.links) memcpy(r.links.data(), d + 20 + sizeof h + h.areas * sizeof(Area), h.links * sizeof(Link));
    const auto in = [&](P p) { return good(p.x) && good(p.y) && good(p.z) && p.x >= h.lo.x - 1 && p.x <= h.hi.x + 1 && p.y >= h.lo.y - 1 && p.y <= h.hi.y + 1; };
    for (const Area& a : r.areas) {
        if (!in(pt(a.x0, a.y0, a.z[0])) || !in(pt(a.x1, a.y1, a.z[3])) || !good(a.z[1]) || !good(a.z[2]) || a.x1 < a.x0 || a.y1 < a.y0) return "an area lies outside its box";
        if (uint64_t(a.first) + a.links > h.links || (a.door != kNoDoor && a.door >= h.doors)) return "an area points outside its tables";
    }
    for (const Link& l : r.links)
        if (l.to >= h.areas || l.kind >= kKinds || (l.door != kNoDoor && l.door >= h.doors) || !in(l.a) || !in(l.b) || (l.kind != WALK && !in(l.land))) return "a link points outside its tables";
    r.index();
    *m = std::move(r);
    return nullptr;
}

// ---- Doors ----
enum DoorState : uint8_t { D_OPEN = 0, D_CLOSED, D_LOCKED };  // D_CLOSED: opened on the way, costs a little; D_LOCKED: no way through
struct Doors {
    std::vector<uint8_t> state;
    uint32_t changes = 0;  // a path made before the last change may be stale
    void set(uint16_t d, DoorState s) {
        if (d == kNoDoor || d >= 4096) return;
        if (d >= state.size()) state.resize(size_t(d) + 1, D_OPEN);
        if (state[d] != s) state[d] = s, ++changes;
    }
    DoorState of(uint16_t d) const { return d < state.size() ? DoorState(state[d]) : D_OPEN; }
};
struct Who { bool drops = true, jumps = true, ladders = true, opens = true; float mostDrop = 4; };  // what this walker can do

// ---- A path ----
struct Corner { P at; uint8_t kind = WALK; uint16_t door = kNoDoor; };  // go straight to `at`; kind: how you leave it (a drop, a jump, a ladder starts here), door: one you cross on the way to it
struct Path { std::vector<Corner> at; bool whole = false; float length = 0; };  // whole: it reaches the goal; else it ends as near as you can get

class Search {  // one worker's memory: a stamp says which entries belong to this search, so starting costs nothing
public:
    enum State { IDLE, BUSY, FOUND, PART, NOWAY };
    State state = IDLE;
    uint32_t steps = 0;  // areas opened; the line checks count too, 12 areas crossed for one opened
    bool start(const Mesh& m, P from, P to, const Who& w) {
        m_ = &m, who_ = w, steps = 0, heap_.clear();
        if (seen_.size() != m.areas.size()) seen_.assign(m.areas.size(), Node{}), stamp_ = 0;
        if (++stamp_ == 0) seen_.assign(m.areas.size(), Node{}), stamp_ = 1;
        a_ = m.nearest(from, 2, &from_), b_ = m.nearest(to, 3, &to_, 4, 2);
        if (a_ == kNone || b_ == kNone) return state = NOWAY, false;
        Node& s = seen_[a_];
        s = Node{0, stamp_, kNone, kNone, from_, false, from_, 0, a_};
        near_ = a_, nearD_ = dist(from_, to_);
        push(a_, nearD_);
        state = BUSY;
        return true;
    }
    State run(const Doors& doors, int most) {  // at most `most` areas now
        while (state == BUSY && most-- > 0) {
            if (heap_.empty()) { state = near_ == a_ ? NOWAY : PART; break; }
            std::pop_heap(heap_.begin(), heap_.end(), Later{});
            const uint32_t i = heap_.back().i;
            heap_.pop_back();
            if (seen_[i].shut) { ++most; continue; }
            seen_[i].shut = true;
            ++steps;
            if (i == b_) { near_ = b_, state = FOUND; break; }
            int hops = 0;
            const Area& a = m_->areas[i];
            for (uint32_t k = a.first; k < a.first + a.links; ++k) {
                const Link& l = m_->links[k];
                float extra = 0;
                if (!may(l, doors, &extra)) continue;
                const Node& n = seen_[i];
                P q = near2(l.a, l.b, n.at, to_);
                float cost = n.g + dist(n.at, q) + extra, turnG = n.g;
                P turn = n.at;  // the corner the string bends round last, seen from q: measured from there, not along the rectangles' middles
                uint32_t turnIn = i;
                if (l.kind == WALK && l.door == kNoDoor && n.turnIn != kNone) {
                    const P back = q + (n.turn - q) * std::min(1.f, .02f / std::max(.02f, dist(q, n.turn)));
                    if (straight(*m_, n.turnIn, n.turn, back, &hops, 40)) turn = n.turn, turnG = n.turnG, turnIn = n.turnIn, cost = std::min(cost, turnG + dist(turn, q) + extra);
                }
                if (l.kind != WALK) cost += dist(q, l.land), q = l.land;
                if (l.kind != WALK || l.door != kNoDoor) turn = q, turnG = cost, turnIn = l.to;
                if (m_->areas[l.to].flags & (A_AVOID | A_WATER)) cost += 8;
                Node& t = seen_[l.to];
                if (t.stamp == stamp_ && (t.shut || t.g <= cost)) continue;
                t = Node{cost, stamp_, i, k, q, false, turn, turnG, turnIn};
                const float h = dist(q, to_);
                if (h < nearD_) nearD_ = h, near_ = l.to;
                push(l.to, cost + h);
            }
            steps += uint32_t(hops / 12), most -= hops / 12;
        }
        return state;
    }
    void path(Path* out) const {  // after FOUND or PART
        out->at.clear(), out->whole = state == FOUND, out->length = 0;
        if (state != FOUND && state != PART) return;
        std::vector<uint32_t> via;
        for (uint32_t i = near_; i != a_; i = seen_[i].from) via.push_back(seen_[i].link);
        std::reverse(via.begin(), via.end());
        const P end = state == FOUND ? to_ : m_->areas[near_].clamp(to_);
        P at = from_;
        size_t k = 0;
        while (true) {  // pieces of plain walking between the drops, jumps and ladders
            size_t e = k;
            while (e < via.size() && m_->links[via[e]].kind == WALK) ++e;
            const bool last = e == via.size();
            const P goal = last ? end : nearest(m_->links[via[e]].a, m_->links[via[e]].b, at);
            pull(at, goal, via, k, e, out);
            if (last) break;
            const Link& l = m_->links[via[e]];
            out->at.back().kind = l.kind;
            out->at.push_back({l.land, WALK, l.door});
            at = l.land, k = e + 1;
        }
        shorten(out);
        P was = from_;
        for (const Corner& c : out->at) out->length += dist(was, c.at), was = c.at;
    }

private:
    struct Node { float g = 0; uint32_t stamp = 0, from = kNone, link = kNone; P at; bool shut = false; P turn; float turnG = 0; uint32_t turnIn = kNone; };
    struct Item { float f; uint32_t i; };
    struct Later { bool operator()(const Item& a, const Item& b) const { return a.f > b.f; } };
    const Mesh* m_ = nullptr;
    Who who_;
    uint32_t stamp_ = 0, a_ = kNone, b_ = kNone, near_ = kNone;
    float nearD_ = 0;
    P from_, to_;
    std::vector<Node> seen_;
    std::vector<Item> heap_;
    void push(uint32_t i, float f) { heap_.push_back({f, i}), std::push_heap(heap_.begin(), heap_.end(), Later{}); }
    bool may(const Link& l, const Doors& doors, float* extra) const {
        if (l.kind == DROP) { if (!who_.drops || l.a.z - l.land.z > who_.mostDrop) return false; *extra += 1; }
        if (l.kind == JUMP) { if (!who_.jumps) return false; *extra += 3; }
        if (l.kind == LADDER_UP || l.kind == LADDER_DOWN) { if (!who_.ladders) return false; *extra += 4; }
        const DoorState s = doors.of(l.door);
        if (s == D_LOCKED || (s == D_CLOSED && !who_.opens)) return false;
        if (s == D_CLOSED) *extra += 2;
        return true;
    }
    static P nearest(P a, P b, P p) {
        const P d = b - a;
        const float n = d.x * d.x + d.y * d.y;
        return n < 1e-9f ? a : a + d * std::min(1.f, std::max(0.f, ((p.x - a.x) * d.x + (p.y - a.y) * d.y) / n));
    }
    static P near2(P a, P b, P from, P to) {  // where the straight line from -> to crosses the portal, else the end nearer to it
        const P d = b - a, r = to - from;
        const float c = r.x * d.y - r.y * d.x;
        if (fabsf(c) < 1e-6f) return nearest(a, b, from);
        const float t = ((a.x - from.x) * r.y - (a.y - from.y) * r.x) / -c;
        return a + d * std::min(1.f, std::max(0.f, t));
    }
    void shorten(Path* p) const {  // corners you can walk straight past go; one with a drop, a jump, a ladder or a door stays
        std::vector<Corner> v;
        P at = from_;
        uint32_t in = a_;
        const std::vector<Corner>& c = p->at;
        for (size_t i = 0; i < c.size();) {
            size_t best = i;
            for (size_t j = i; j + 1 < c.size() && j < i + 12 && c[j].kind == WALK && c[j].door == kNoDoor; ++j)
                if (in != kNone && straight(*m_, in, at, c[j + 1].at)) best = j + 1;
            v.push_back(c[best]);
            at = c[best].at, i = best + 1;
            if (c[best].kind != WALK && i < c.size()) v.push_back(c[i]), at = c[i++].at;  // where it lands
            in = m_->nearest(at, .3f, nullptr, .7f, .7f);
        }
        p->at.swap(v);
    }
    static float side(P o, P a, P b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }  // > 0: b lies left of o -> a
    // The string pulled tight from `at` to `goal` through the portals via[k, e)
    void pull(P at, P goal, const std::vector<uint32_t>& via, size_t k, size_t e, Path* out) const {
        struct Gate { P l, r; uint16_t door; };
        std::vector<Gate> g;
        uint32_t in = k ? m_->links[via[k - 1]].to : a_;
        for (size_t i = k; i < e; ++i) {
            const Link& l = m_->links[via[i]];
            const P c = m_->areas[in].mid(), n = m_->areas[l.to].mid();
            const bool turn = (n.x - c.x) * (l.a.y - l.b.y) - (n.y - c.y) * (l.a.x - l.b.x) < 0;  // a must be on the left as you go through
            g.push_back({turn ? l.b : l.a, turn ? l.a : l.b, l.door});
            in = l.to;
        }
        g.push_back({goal, goal, kNoDoor});
        P apex = at, L = at, R = at;
        size_t li = 0, ri = 0, done = 0;
        const auto put = [&](P p, size_t upTo) {
            uint16_t door = kNoDoor;
            for (size_t i = done; i < upTo && i < g.size(); ++i)
                if (g[i].door != kNoDoor) { door = g[i].door; break; }
            done = std::max(done, upTo);
            if (!out->at.empty() && dist(out->at.back().at, p) < .05f && door == kNoDoor) return;
            out->at.push_back({p, WALK, door});
        };
        bool open = false;  // the funnel has two sides
        for (size_t i = 0; i < g.size(); ++i) {
            if (!open) L = g[i].l, R = g[i].r, li = ri = i, open = true;
            else {
                if (side(apex, R, g[i].r) >= 0) {
                    if (dist(apex, R) < 1e-4f || side(apex, L, g[i].r) <= 0) R = g[i].r, ri = i;
                    else { put(L, li + 1); apex = L; i = li; open = false; continue; }
                }
                if (side(apex, L, g[i].l) <= 0) {
                    if (dist(apex, L) < 1e-4f || side(apex, R, g[i].l) >= 0) L = g[i].l, li = i;
                    else { put(R, ri + 1); apex = R; i = ri; open = false; continue; }
                }
            }
        }
        put(goal, g.size());
        if (out->at.empty()) out->at.push_back({goal, WALK, kNoDoor});
    }
};

// ---- Many at once ----
class Crowd {  // ask() now, poll() later: a fixed number of areas is opened a frame, however many ask
public:
    int perFrame = 600;
    uint32_t ask(P from, P to, const Who& w) {
        ++next_;
        if (!next_) ++next_;
        wait_.push_back({next_, from, to, w, 0});
        return next_;
    }
    void drop(uint32_t id) {
        for (size_t i = 0; i < wait_.size(); ++i)
            if (wait_[i].id == id) { if (!i) busy_ = false; wait_.erase(wait_.begin() + long(i)); return; }
        for (size_t i = 0; i < done_.size(); ++i)
            if (done_[i].id == id) { done_.erase(done_.begin() + long(i)); return; }
    }
    int frame(const Mesh& m, const Doors& doors) {  // the areas opened
        int left = perFrame;
        for (int starts = 0; !wait_.empty() && left > 0 && starts < 16; ++starts) {
            Ask& a = wait_.front();
            if (busy_ && seenChange_ != doors.changes) busy_ = false;  // a door moved in the middle: from the start
            if (!busy_) s_.start(m, a.from, a.to, a.who), busy_ = true, seenChange_ = doors.changes, base_ = 0;
            s_.run(doors, left);
            left -= int(s_.steps - base_) + 1, base_ = s_.steps;
            if (s_.state == Search::BUSY) break;
            Done d;
            d.id = a.id, d.ok = s_.state != Search::NOWAY;
            s_.path(&d.path);
            done_.push_back(std::move(d));
            wait_.erase(wait_.begin());
            busy_ = false;
        }
        return perFrame - left;
    }
    enum Got { WAITING, READY, NOPATH, UNKNOWN };
    Got poll(uint32_t id, Path* out) {
        for (size_t i = 0; i < done_.size(); ++i)
            if (done_[i].id == id) {
                const bool ok = done_[i].ok;
                if (ok) *out = std::move(done_[i].path);
                done_.erase(done_.begin() + long(i));
                return ok ? READY : NOPATH;
            }
        for (const Ask& a : wait_)
            if (a.id == id) return WAITING;
        return UNKNOWN;
    }
    size_t waiting() const { return wait_.size(); }
    void clear() { wait_.clear(), done_.clear(), busy_ = false; }

private:
    struct Ask { uint32_t id; P from, to; Who who; int spare; };
    struct Done { uint32_t id = 0; bool ok = false; Path path; };
    std::vector<Ask> wait_;
    std::vector<Done> done_;
    Search s_;
    uint32_t next_ = 0, seenChange_ = 0, base_ = 0;
    bool busy_ = false;
};
}  // namespace nav
