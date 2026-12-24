// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// mounted_core.h: the hidden floor of a mounted map, without a single game call. Included by mounted.h (the mod) and test\mounted.cpp (the
// test with pretend physics). Everything here works in the MAP's frame (metres, x east, y north, z up; the converter's frame).
//
// 1. parse(): a .rfloor file (tools\mapfloor.py, "RYKERS MOUNTFLOOR 1") is checked to the last byte before anything is kept: text line,
//    sizes, counts against the file's length, the CRC at its end, every number finite and inside 16 km, every index inside its table.
//    At most 400,000 triangles. A file that fails is refused with one plain line; nothing of it is used.
// 2. build(): a BVH (a tree of boxes) over the triangles, made once; its size is known before it is made (at most 2 nodes a triangle).
// 3. Contact: every frame the bodies your own game moves (you; the car you drive) are ray-tested against the map, and a few slabs are put
//    exactly where feet, wheels and walls are about to touch, tilted like the face they stand for (RAYCONTACT.md section 6):
//    - floors: down-rays along the path of the next 0.5 s (feet: the middle and both sides; cars: each wheel, following the turn);
//    - walls: a fan of rays ahead and a ring that turns a little each frame;
//    - falls and jumps: the fall curve for 1.2 s ahead, a slab where it lands;
//    - a slab is the face's own plane, placed so that it sticks out over open air as little as possible (9 rays test each try),
//      and only as thick as the solid behind it allows (or over nothing at all).
//    Slabs no longer touched stay where they are (they match the map) and are taken again when needed, the farthest first. At most `cap`
//    pieces, never more than kHardCap; at most spawnsPerFrame new ones and movesPerFrame moves a frame, except for a catch.
// 4. Catch: a body that went through a floor this frame (its path crosses a face with no slab) is put back on top and a slab is put there at
//    once; one falling onto floor with no slab gets one at once; one that is far below the map's lowest floor goes back to its last safe point.
// No memory is taken per frame: requests and slots are fixed arrays.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <memory>

namespace mcore {
struct V { float x = 0, y = 0, z = 0; };
inline V v3(float x, float y, float z) { V r; r.x = x, r.y = y, r.z = z; return r; }
inline V operator+(V a, V b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
inline V operator-(V a, V b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
inline V operator*(V a, float k) { return v3(a.x * k, a.y * k, a.z * k); }
inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
inline float len(V a) { return sqrtf(dot(a, a)); }
inline V unit(V a, V fallback = v3(0, 0, 1)) { const float l = len(a); return l > 1e-6f ? a * (1 / l) : fallback; }
inline bool fin(float a) { return a == a && a > -1e30f && a < 1e30f; }
inline bool fin(V a) { return fin(a.x) && fin(a.y) && fin(a.z); }
inline V flatOf(V a) { return v3(a.x, a.y, 0); }
inline V turnZ(V a, float r) { const float c = cosf(r), s = sinf(r); return v3(a.x * c - a.y * s, a.x * s + a.y * c, a.z); }

constexpr uint32_t kMostTris = 400000, kMostVerts = 1200000, kMostSpawns = 64;
constexpr float kMostCoord = 16384.f;
constexpr size_t kMagicLen = 20, kHeadLen = 160;
constexpr char kMagic[] = "RYKERS MOUNTFLOOR 1\n";
enum : uint32_t { F_WALK = 1, F_WALL = 2, F_CEIL = 4, F_TERRAIN = 8, F_CLIP = 16, F_SEE = 32 };

inline uint32_t crc32(const uint8_t* p, size_t n) {  // the same as zlib's (IEEE 802.3)
    static uint32_t table[256];
    static bool made = false;
    if (!made) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        made = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

struct Spawn { V at; float yaw = 0; };  // yaw: degrees counter-clockwise from +x (Source's)
struct Face { V n; float d = 0; uint32_t flags = 0; };
struct Tri { V a, e1, e2; uint32_t face = 0, flags = 0; uint8_t mat = 0; };  // mat: readSteps, what it is made of
struct Node { float lo[3], hi[3]; uint32_t start, count; };  // count > 0: a leaf, tris [start, start + count). Else the left child is the next node, the right one `start`
struct Floor {
    char game[32] = {}, name[64] = {};
    uint32_t bspCrc = 0, bspBytes = 0, skipped = 0;  // skipped: triangles without area, left out
    V lo, hi, shift;
    float lowest = 0;  // the lowest walkable point
    std::vector<Spawn> spawns;
    std::vector<Face> faces;
    std::vector<Tri> tris;
    std::vector<Node> nodes;
    uint32_t crc = 0;            // the file's own checksum
    std::vector<uint32_t> gone;  // the numbers of the skipped triangles, ascending
    size_t bytes() const { return spawns.size() * sizeof(Spawn) + faces.size() * sizeof(Face) + tris.size() * sizeof(Tri) + nodes.size() * sizeof(Node); }
};

template <typename T> T rd(const uint8_t* p) { T v; memcpy(&v, p, sizeof v); return v; }
inline bool plainName(const char* s, size_t most, bool strict) {  // NUL inside the field, printable, not empty
    size_t n = 0;
    while (n < most && s[n]) ++n;
    if (n == 0 || n >= most) return false;
    for (size_t i = 0; i < n; ++i) {
        const char c = s[i];
        const bool ok = strict ? ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') : (c >= 32 && c < 127);
        if (!ok) return false;
    }
    for (size_t i = n; i < most; ++i)
        if (s[i]) return false;
    return true;
}
// The whole file in memory. Null: it is good, `f` holds it (without the tree: build()). Else why not, in plain words; `f` is left empty
inline const char* parse(const uint8_t* d, size_t n, Floor* f) {
    *f = Floor{};
    if (!d || n < kMagicLen + kHeadLen + 4) return "too short to be a mounted floor";
    if (memcmp(d, kMagic, kMagicLen) != 0) return "not a RYKERS MOUNTFLOOR 1 file";
    if (crc32(d, n - 4) != rd<uint32_t>(d + n - 4)) return "its checksum is wrong (damaged or cut short)";
    f->crc = rd<uint32_t>(d + n - 4);
    const uint8_t* h = d + kMagicLen;
    memcpy(f->game, h, 32);
    memcpy(f->name, h + 32, 64);
    if (!plainName(f->game, 32, false) || !plainName(f->name, 64, true)) return *f = Floor{}, "its game or map name isn't plain";
    f->bspCrc = rd<uint32_t>(h + 96), f->bspBytes = rd<uint32_t>(h + 100);
    float hv[9];
    for (int i = 0; i < 9; ++i) hv[i] = rd<float>(h + 104 + 4 * i);
    for (float x : hv)
        if (!fin(x) || fabsf(x) > kMostCoord) return *f = Floor{}, "its bounds aren't numbers";
    f->shift = v3(hv[6], hv[7], hv[8]);
    const uint32_t ns = rd<uint32_t>(h + 140), nv = rd<uint32_t>(h + 144), nf = rd<uint32_t>(h + 148), nt = rd<uint32_t>(h + 152), flags = rd<uint32_t>(h + 156);
    if (nt > kMostTris) return *f = Floor{}, "it has more than 400,000 triangles";
    if (ns < 1 || ns > kMostSpawns || nv < 3 || nv > kMostVerts || nt < 1 || nf < 1 || nf > nt || flags != 0) return *f = Floor{}, "its counts are out of range";
    const uint64_t want = uint64_t(kMagicLen) + kHeadLen + 16ull * ns + 12ull * nv + 20ull * nf + 16ull * nt + 4;
    if (want != n) return *f = Floor{}, "its length doesn't fit its counts";
    const uint8_t* p = h + kHeadLen;
    f->spawns.resize(ns);
    for (uint32_t i = 0; i < ns; ++i, p += 16) {
        Spawn& s = f->spawns[i];
        s.at = v3(rd<float>(p), rd<float>(p + 4), rd<float>(p + 8)), s.yaw = rd<float>(p + 12);
        if (!fin(s.at) || !fin(s.yaw) || fabsf(s.at.x) > kMostCoord || fabsf(s.at.y) > kMostCoord || fabsf(s.at.z) > kMostCoord || fabsf(s.yaw) > 100000) return *f = Floor{}, "a spawn point isn't a number";
    }
    std::vector<V> vs(nv);
    for (uint32_t i = 0; i < nv; ++i, p += 12) {
        vs[i] = v3(rd<float>(p), rd<float>(p + 4), rd<float>(p + 8));
        if (!fin(vs[i]) || fabsf(vs[i].x) > kMostCoord || fabsf(vs[i].y) > kMostCoord || fabsf(vs[i].z) > kMostCoord) return *f = Floor{}, "a corner isn't a number or lies too far out";
    }
    f->faces.resize(nf);
    for (uint32_t i = 0; i < nf; ++i, p += 20) {
        Face& q = f->faces[i];
        q.n = v3(rd<float>(p), rd<float>(p + 4), rd<float>(p + 8)), q.d = rd<float>(p + 12), q.flags = rd<uint32_t>(p + 16);
        if (!fin(q.n) || !fin(q.d) || fabsf(len(q.n) - 1) > .01f || fabsf(q.d) > 3 * kMostCoord || q.flags > 63) return *f = Floor{}, "a face isn't a plane";
    }
    f->tris.reserve(nt);
    V lo = v3(1e30f, 1e30f, 1e30f), hi = v3(-1e30f, -1e30f, -1e30f);
    float lowest = 1e30f;
    for (uint32_t i = 0; i < nt; ++i, p += 16) {
        const uint32_t a = rd<uint32_t>(p), b = rd<uint32_t>(p + 4), c = rd<uint32_t>(p + 8), w = rd<uint32_t>(p + 12), face = w & 0xFFFFFF, fl = w >> 24;
        if (a >= nv || b >= nv || c >= nv || face >= nf || fl > 63) return *f = Floor{}, "a triangle points outside its tables";
        Tri t;
        t.a = vs[a], t.e1 = vs[b] - vs[a], t.e2 = vs[c] - vs[a], t.face = face, t.flags = fl;
        if (len(cross(t.e1, t.e2)) < 1e-8f) { ++f->skipped, f->gone.push_back(i); continue; }
        for (const V& q : {vs[a], vs[b], vs[c]}) {
            lo = v3(std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)), hi = v3(std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z));
            if (fl & F_WALK) lowest = std::min(lowest, q.z);
        }
        f->tris.push_back(t);
    }
    if (f->tris.empty()) return *f = Floor{}, "no triangle has an area";
    f->lo = lo, f->hi = hi, f->lowest = lowest < 1e29f ? lowest : lo.z;
    for (const Spawn& s : f->spawns)  // a start far from every triangle would put you out of the map's box, where nothing holds you and Leave can't find you
        if (s.at.x < lo.x - 64 || s.at.x > hi.x + 64 || s.at.y < lo.y - 64 || s.at.y > hi.y + 64 || s.at.z < lo.z - 64 || s.at.z > hi.z + 64) return *f = Floor{}, "a spawn point lies outside the map";
    return nullptr;
}

// The floor turned into the frame of the map's drawing, before build(): the Maps tab's glb as Vodka draws it at maps.txt's `at`, heading 0. The glb
// converter has GTA (x, y, z) = Source (-y, x, z) (hl2maps run_map.py gta_local()); the file is Source metres + shift. So p -> turn(p - shift), a quarter
// turn about z (lengths, angles and which side is the front all stay). Spawn yaws (degrees from +x) turn with it
inline void toDrawFrame(Floor* f) {
    const auto turn = [](V a) { return v3(-a.y, a.x, a.z); };
    const V s = f->shift;
    for (Tri& t : f->tris) t.a = turn(t.a - s), t.e1 = turn(t.e1), t.e2 = turn(t.e2);
    for (Face& q : f->faces) q.d -= dot(q.n, s), q.n = turn(q.n);
    for (Spawn& p : f->spawns) p.at = turn(p.at - s), p.yaw += 90;
    const V lo = f->lo - s, hi = f->hi - s;
    f->lo = v3(-hi.y, lo.x, lo.z), f->hi = v3(-lo.y, hi.x, hi.z);
    f->lowest -= s.z;
    f->shift = v3(0, 0, 0);
}

// ---- The tree ----
inline void bounds(const Tri& t, float lo[3], float hi[3]) {
    const V b = t.a + t.e1, c = t.a + t.e2;
    lo[0] = std::min(t.a.x, std::min(b.x, c.x)), lo[1] = std::min(t.a.y, std::min(b.y, c.y)), lo[2] = std::min(t.a.z, std::min(b.z, c.z));
    hi[0] = std::max(t.a.x, std::max(b.x, c.x)), hi[1] = std::max(t.a.y, std::max(b.y, c.y)), hi[2] = std::max(t.a.z, std::max(b.z, c.z));
}
inline void build(Floor* f) {  // median split on the longest side, at most 4 triangles a leaf; made depth first, so a left child is the next node
    const uint32_t n = uint32_t(f->tris.size());
    std::vector<uint32_t> idx(n);
    std::vector<float> mid(size_t(n) * 3);
    for (uint32_t i = 0; i < n; ++i) {
        idx[i] = i;
        float lo[3], hi[3];
        bounds(f->tris[i], lo, hi);
        for (int k = 0; k < 3; ++k) mid[size_t(i) * 3 + k] = (lo[k] + hi[k]) * .5f;
    }
    f->nodes.clear();
    f->nodes.reserve(size_t(n) * 2);
    struct Job { uint32_t start, count, parent; };  // parent: the node whose right child this is, or none
    std::vector<Job> stack;
    stack.reserve(128);
    stack.push_back({0, n, UINT32_MAX});
    while (!stack.empty()) {
        const Job j = stack.back();
        stack.pop_back();
        const uint32_t at = uint32_t(f->nodes.size());
        if (j.parent != UINT32_MAX) f->nodes[j.parent].start = at;
        Node nd;
        float clo[3] = {1e30f, 1e30f, 1e30f}, chi[3] = {-1e30f, -1e30f, -1e30f};
        for (int k = 0; k < 3; ++k) nd.lo[k] = 1e30f, nd.hi[k] = -1e30f;
        for (uint32_t i = j.start; i < j.start + j.count; ++i) {
            float lo[3], hi[3];
            bounds(f->tris[idx[i]], lo, hi);
            for (int k = 0; k < 3; ++k) {
                nd.lo[k] = std::min(nd.lo[k], lo[k]), nd.hi[k] = std::max(nd.hi[k], hi[k]);
                clo[k] = std::min(clo[k], mid[size_t(idx[i]) * 3 + k]), chi[k] = std::max(chi[k], mid[size_t(idx[i]) * 3 + k]);
            }
        }
        for (int k = 0; k < 3; ++k) nd.lo[k] -= 1e-4f, nd.hi[k] += 1e-4f;
        if (j.count <= 4) {
            nd.start = j.start, nd.count = j.count;
            f->nodes.push_back(nd);
            continue;
        }
        int ax = 0;
        for (int k = 1; k < 3; ++k)
            if (chi[k] - clo[k] > chi[ax] - clo[ax]) ax = k;
        const uint32_t half = j.count / 2;
        std::nth_element(idx.begin() + j.start, idx.begin() + j.start + half, idx.begin() + j.start + j.count, [&](uint32_t a, uint32_t b) { return mid[size_t(a) * 3 + ax] < mid[size_t(b) * 3 + ax]; });
        nd.start = 0, nd.count = 0;  // the right child's number is written when it is made
        f->nodes.push_back(nd);
        stack.push_back({j.start + half, j.count - half, at});
        stack.push_back({j.start, half, UINT32_MAX});  // next: the left child, at + 1
    }
    std::vector<Tri> sorted(n);
    for (uint32_t i = 0; i < n; ++i) sorted[i] = f->tris[idx[i]];
    f->tris.swap(sorted);
}

struct Hit { bool any = false; float t = 1; V at, n; uint32_t face = 0, flags = 0; int part = 0; uint8_t mat = 0; };  // part: the moving part hit, 0: the map itself; mat: its surface (readSteps), 0: the default one
enum Mode { FRONT = 1, BACK = 2, BOTH = 3 };  // which side of a face counts: the solid's outside (FRONT), its inside, or both
struct Cost { uint64_t rays = 0, boxes = 0, tests = 0; };
inline Hit ray(const Floor& f, V from, V to, int mode = FRONT, Cost* cost = nullptr) {
    Hit h;
    if (f.nodes.empty() || !fin(from) || !fin(to)) return h;
    const V dir = to - from;
    const float ix = fabsf(dir.x) > 1e-12f ? 1 / dir.x : 1e30f, iy = fabsf(dir.y) > 1e-12f ? 1 / dir.y : 1e30f, iz = fabsf(dir.z) > 1e-12f ? 1 / dir.z : 1e30f;
    uint32_t stack[96];
    int sp = 0;
    stack[sp++] = 0;
    float best = 1.f;
    uint32_t got = UINT32_MAX;
    uint64_t boxes = 0, tests = 0;
    while (sp > 0) {
        const Node& nd = f.nodes[stack[--sp]];
        ++boxes;
        float t0 = 0, t1 = best;
        const float o[3] = {from.x, from.y, from.z}, inv[3] = {ix, iy, iz};
        bool miss = false;
        for (int k = 0; k < 3 && !miss; ++k) {
            float a = (nd.lo[k] - o[k]) * inv[k], b = (nd.hi[k] - o[k]) * inv[k];
            if (inv[k] >= 1e29f) {
                if (o[k] < nd.lo[k] || o[k] > nd.hi[k]) miss = true;
                continue;
            }
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a), t1 = std::min(t1, b);
            miss = t0 > t1;
        }
        if (miss) continue;
        if (nd.count) {
            for (uint32_t i = nd.start; i < nd.start + nd.count; ++i) {
                const Tri& t = f.tris[i];
                ++tests;
                const float side = dot(dir, f.faces[t.face].n);
                if ((mode == FRONT && side >= 0) || (mode == BACK && side <= 0)) continue;
                const V p = cross(dir, t.e2);
                const float det = dot(t.e1, p);
                if (fabsf(det) < 1e-12f) continue;
                const float inv_ = 1 / det;
                const V s = from - t.a;
                const float u = dot(s, p) * inv_;
                if (u < 0 || u > 1) continue;
                const V q = cross(s, t.e1);
                const float v = dot(dir, q) * inv_;
                if (v < 0 || u + v > 1) continue;
                const float tt = dot(t.e2, q) * inv_;
                if (tt >= 0 && tt < best) best = tt, got = i;
            }
        } else if (sp + 2 <= 96) {
            stack[sp++] = nd.start;
            stack[sp++] = uint32_t(&nd - f.nodes.data()) + 1;
        }
    }
    if (cost) ++cost->rays, cost->boxes += boxes, cost->tests += tests;
    if (got == UINT32_MAX) return h;
    const Tri& t = f.tris[got];
    h.any = true, h.t = best, h.at = from + dir * best, h.n = f.faces[t.face].n, h.face = t.face, h.flags = t.flags, h.mat = t.mat;
    return h;
}

// ---- Moving parts (doors, lifts, trains...): <map>.rparts, "RYKERS PARTFLOOR 1" (r10\\LIVING-MAPS.md 2.5) ----
// Each part is a small floor of its own at its rest place, in the frame of the map's drawing. Its tree is made once: a ray is turned into the rest place
// instead. A part is not solid until setPart says so (an old Vodka draws doors shut and nobody may be locked in)
struct Pose { float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; V t; };  // rest place -> now
inline V spin(const Pose& p, V a) { return v3(p.r[0][0] * a.x + p.r[0][1] * a.y + p.r[0][2] * a.z, p.r[1][0] * a.x + p.r[1][1] * a.y + p.r[1][2] * a.z, p.r[2][0] * a.x + p.r[2][1] * a.y + p.r[2][2] * a.z); }
inline V spinBack(const Pose& p, V a) { return v3(p.r[0][0] * a.x + p.r[1][0] * a.y + p.r[2][0] * a.z, p.r[0][1] * a.x + p.r[1][1] * a.y + p.r[2][1] * a.z, p.r[0][2] * a.x + p.r[1][2] * a.y + p.r[2][2] * a.z); }
inline V place(const Pose& p, V a) { return spin(p, a) + p.t; }
inline V unplace(const Pose& p, V a) { return spinBack(p, a - p.t); }
inline bool isTurn(const Pose& p) {  // numbers, and a turn (no stretch, no mirror)
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            if (!fin(p.r[i][k])) return false;
    const V a = v3(p.r[0][0], p.r[0][1], p.r[0][2]), b = v3(p.r[1][0], p.r[1][1], p.r[1][2]), c = v3(p.r[2][0], p.r[2][1], p.r[2][2]);
    return fin(p.t) && len(p.t) < 4 * kMostCoord && fabsf(len(a) - 1) < .02f && fabsf(len(b) - 1) < .02f && len(cross(a, b) - c) < .05f;
}
inline bool same(const Pose& a, const Pose& b) { return memcmp(a.r, b.r, sizeof a.r) == 0 && a.t.x == b.t.x && a.t.y == b.t.y && a.t.z == b.t.z; }
struct Part {
    int id = 0;
    uint8_t mat = 0;     // its surface (readSteps)
    Floor f;
    Pose now, was;       // was: at the last frame of Contact
    bool solid = false, wasSolid = false;
    bool seen = true;    // false: nothing is drawn for it, it only stops you. A look goes through it
    V lo, hi;            // its box where it is now
    void box() {
        lo = v3(1e30f, 1e30f, 1e30f), hi = v3(-1e30f, -1e30f, -1e30f);
        for (int k = 0; k < 8; ++k) {
            const V q = place(now, v3(k & 1 ? f.hi.x : f.lo.x, k & 2 ? f.hi.y : f.lo.y, k & 4 ? f.hi.z : f.lo.z));
            lo = v3(std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)), hi = v3(std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z));
        }
    }
};
constexpr int kMostParts = 4096;
constexpr uint32_t kMostPartTris = 200000;
constexpr char kPartMagic[] = "RYKERS PARTFLOOR 1\n";
struct Parts {
    std::vector<std::unique_ptr<Part>> all;
    std::vector<int> at = std::vector<int>(kMostParts, -1);  // by id
    Part* find(int id) const { return id > 0 && id < kMostParts && at[size_t(id)] >= 0 ? all[size_t(at[size_t(id)])].get() : nullptr; }
    bool set(int id, const Pose& p, bool solid) {
        Part* q = find(id);
        if (!q || !isTurn(p)) return false;
        q->solid = solid;
        if (!same(q->now, p)) q->now = p, q->box();
        return true;
    }
};
inline const char* parseParts(const uint8_t* d, size_t n, Parts* out) {  // null: good
    *out = Parts{};
    constexpr size_t M = sizeof kPartMagic - 1;
    if (!d || n < M + 12) return "too short to be map parts";
    if (memcmp(d, kPartMagic, M) != 0) return "not a RYKERS PARTFLOOR 1 file";
    if (crc32(d, n - 4) != rd<uint32_t>(d + n - 4)) return "its checksum is wrong (damaged or cut short)";
    const uint32_t np = rd<uint32_t>(d + M), nt = rd<uint32_t>(d + M + 4);
    if (np >= uint32_t(kMostParts) || nt > kMostPartTris) return "its counts are out of range";
    if (uint64_t(M) + 8 + 36ull * np + 36ull * nt + 4 != n) return "its length doesn't fit its counts";
    const uint8_t* tri = d + M + 8 + 36ull * np;
    for (uint32_t i = 0; i < np; ++i) {
        const uint8_t* h = d + M + 8 + 36ull * i;
        const uint32_t id = rd<uint32_t>(h), first = rd<uint32_t>(h + 4), count = rd<uint32_t>(h + 8);
        if (id < 1 || id >= uint32_t(kMostParts) || out->at[id] >= 0 || count < 1 || first > nt || count > nt - first) return *out = Parts{}, "a part points outside its tables";
        std::unique_ptr<Part> p(new Part());
        p->id = int(id);
        V lo = v3(1e30f, 1e30f, 1e30f), hi = v3(-1e30f, -1e30f, -1e30f);
        for (uint32_t t = first; t < first + count; ++t) {
            V c[3];
            for (int k = 0; k < 3; ++k) {
                const uint8_t* q = tri + 36ull * t + 12 * k;
                c[k] = v3(rd<float>(q), rd<float>(q + 4), rd<float>(q + 8));
                if (!fin(c[k]) || fabsf(c[k].x) > kMostCoord || fabsf(c[k].y) > kMostCoord || fabsf(c[k].z) > kMostCoord) return *out = Parts{}, "a corner isn't a number or lies too far out";
            }
            Tri q;
            q.a = c[0], q.e1 = c[1] - c[0], q.e2 = c[2] - c[0], q.face = uint32_t(p->f.faces.size());
            const V nrm = cross(q.e1, q.e2);
            if (len(nrm) < 1e-8f) continue;
            Face fc;
            fc.n = nrm * (1 / len(nrm)), fc.d = dot(fc.n, q.a), fc.flags = q.flags = fc.n.z >= .7f ? F_WALK : fc.n.z <= -.7f ? F_CEIL : F_WALL;
            p->f.faces.push_back(fc), p->f.tris.push_back(q);
            for (const V& v : c) lo = v3(std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)), hi = v3(std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z));
        }
        if (p->f.tris.empty()) continue;
        p->f.lo = lo, p->f.hi = hi;
        build(&p->f);
        p->box();
        out->at[id] = int(out->all.size());
        out->all.push_back(std::move(p));
    }
    return nullptr;
}
inline Hit ray(const Part& p, V from, V to, int mode = FRONT, Cost* cost = nullptr) {
    for (int k = 0; k < 3; ++k) {
        const float a = (&from.x)[k], b = (&to.x)[k];
        if (std::max(a, b) < (&p.lo.x)[k] || std::min(a, b) > (&p.hi.x)[k]) return Hit{};
    }
    Hit h = ray(p.f, unplace(p.now, from), unplace(p.now, to), mode, cost);
    if (h.any) h.at = from + (to - from) * h.t, h.n = spin(p.now, h.n), h.part = p.id, h.mat = p.mat, h.flags = h.n.z >= .7f ? F_WALK : h.n.z <= -.7f ? F_CEIL : F_WALL;
    return h;
}
// What the floor's faces and the moving parts are made of: <map>.rsteps, "RYKERS STEPS 1" (conv colmount\\tools\\mapsteps.py): numbers of the "surfs" in
// <map>.steps.json. After parse() and before build() (which puts the triangles in another order); null: good
inline const char* readSteps(const uint8_t* d, size_t n, Floor* f, std::vector<std::pair<int, uint8_t>>* parts) {
    constexpr char kMagicS[] = "RYKERS STEPS 1\n";
    constexpr size_t M = sizeof kMagicS - 1;
    if (!d || n < M + 20 || memcmp(d, kMagicS, M) != 0) return "not a RYKERS STEPS 1 file";
    if (crc32(d, n - 4) != rd<uint32_t>(d + n - 4)) return "its checksum is wrong (damaged or cut short)";
    const uint32_t crc = rd<uint32_t>(d + M), nf = rd<uint32_t>(d + M + 4), np = rd<uint32_t>(d + M + 8), nm = rd<uint32_t>(d + M + 12);
    if (crc != f->crc || nf != f->faces.size()) return "it belongs to another floor";
    if (uint64_t(M) + 16 + nf + 4ull * np + 4ull * nm + 4 != n) return "its length doesn't fit its counts";
    const uint8_t *face = d + M + 16, *part = face + nf, *mix = part + 4ull * np;
    for (Tri& t : f->tris) t.mat = face[t.face];
    for (uint32_t i = 0; i < np; ++i) parts->push_back({rd<uint16_t>(part + 4ull * i), part[4ull * i + 2]});
    for (uint32_t i = 0; i < nm; ++i) {
        const uint32_t w = rd<uint32_t>(mix + 4ull * i), no = w >> 8;
        const auto g = std::lower_bound(f->gone.begin(), f->gone.end(), no);
        const size_t at = no - size_t(g - f->gone.begin());
        if ((g == f->gone.end() || *g != no) && at < f->tris.size()) f->tris[at].mat = uint8_t(w);
    }
    return nullptr;
}
// Does a triangle (corners from the box's middle) touch a box of that half size, square to the axes
inline bool triBox(const V* t, V half) {
    const V e[3] = {t[1] - t[0], t[2] - t[1], t[0] - t[2]}, ax[3] = {v3(1, 0, 0), v3(0, 1, 0), v3(0, 0, 1)};
    const auto apart = [&](V a) {
        const float p = dot(a, t[0]), q = dot(a, t[1]), s = dot(a, t[2]), r = half.x * fabsf(a.x) + half.y * fabsf(a.y) + half.z * fabsf(a.z);
        return std::min(p, std::min(q, s)) > r || std::max(p, std::max(q, s)) < -r;
    };
    for (int i = 0; i < 3; ++i)
        if (apart(ax[i])) return false;
    if (apart(cross(e[0], e[1]))) return false;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            if (apart(cross(ax[i], e[k]))) return false;
    return true;
}

// ---- The slabs ----
enum Size : uint8_t { SMALL = 0, BIG = 1, kSizes = 2 };
enum Kind : uint8_t { K_FLOOR = 0, K_WALL = 1 };
struct Donor { bool ok = false; float L = 0, W = 0, T = 0; };  // the slab's top face is L x W (L >= W), T thick
enum State : uint8_t { S_NONE = 0, S_PARKED, S_PLACED };
struct Slab { uint8_t state = S_NONE, size = SMALL, kind = K_FLOOR; V top, n, u; float touched = -1e9f; uint32_t face = 0; bool edge = false, ramp = false; V N; int part = 0; V ltop, ln, lu, lN; };  // part: it lies on that moving part, l...: where, in the part's rest place;  // ramp: laid over the noses of open stairs, at most 0.25 m over the treads  // edge: a small panel standing in a narrow wall (a door jamb), its long narrow side level with the wall, which faces N. top: the middle of its solid top face; n: which way that faces; u: its long side
struct Body {
    V at, v;  // feet (cars: the middle of the bottom); speed in m/s
    float heading = 0, yawRate = 0;  // radians, the game's: 0 faces +y (north), counter-clockwise
    bool car = false;
    bool ragdoll = false;  // a person who fell over: `at` is its middle (the pelvis), not its feet; a ring of down-rays round it (RAYCONTACT.md section 6)
    float halfW = .95f, halfL = 2.3f;  // a car's half width and half length
    bool thing = false;    // a made thing (car is false then): a few rays under it are enough. `heading` 0, halfW/halfL: its box east and north
    float tall = 1.8f;
    bool soft = false;     // feet that must not be heard on the big slab: only small ones under them
    bool none = false;     // body 0 while you fly or climb: nobody to hold, only the others
    bool wheels = false;   // a made vehicle: heading, halfW and halfL are its own, and it leans as n says
    V n = v3(0, 0, 1);
    bool falls = false;    // a thing a gun holds: the floor it would fall on is there before it is let go
    bool drops = false;    // a new thing (mapnew.h): held, or coming down. Its floor is wanted where it lands
    V lands;
    float under = .5f;     // how far under its bottom the ground may be
};
inline bool touches(const Part& p, const Pose& at, const Body& b) {  // would that part, there, be in the body (0.15 m over its feet: what it stands on isn't in it)
    const bool person = !b.car && !b.thing;
    const float under = b.ragdoll ? -.3f : person ? .15f : std::min(.25f, b.tall * .3f), top = b.ragdoll ? .4f : b.car ? 1.4f : b.tall - .05f;
    const V half = v3(person ? .28f : b.halfW, person ? .28f : b.halfL, std::max(.05f, (top - under) / 2)), mid = b.at + v3(0, 0, (top + under) / 2);
    for (const Tri& q : p.f.tris) {
        V c[3] = {place(at, q.a), place(at, q.a + q.e1), place(at, q.a + q.e2)};
        for (V& v : c) v = turnZ(v - mid, person ? 0.f : -b.heading);
        if (triBox(c, half)) return true;
    }
    return false;
}
struct Fix { bool put = false; V at; bool carried = false; V by; float turn = 0; };  // put: the body there (feet), its speed to nothing. carried: moved by that much (and turned) by the part it stands on, its speed kept
struct Sink {  // what makes it real. make(): false when the game gives no more objects
    virtual bool make(int slot, const Slab& s) = 0;
    virtual void move(int slot, const Slab& s, bool wasParked) = 0;
    virtual void drop(int slot) = 0;
    virtual bool over() { return false; }          // make() waited, and the map was left meanwhile: stop() has run, nothing of it may be touched any more
    virtual bool lost(int) { return false; }       // the game took that piece away
    virtual void renumber(int /*from*/, int /*to*/) {}  // the last piece gets the number of a lost one
    virtual ~Sink() {}
};
struct Config { int cap = 160, spawnsPerFrame = 4, movesPerFrame = 24, holdSpawns = 12; float keepFloor = .6f, keepWall = .5f, ahead = .5f, delay = 1.f / 30; };
constexpr int kHardCap = 200, kMostReq = 512, kMostBodies = 12;  // you or your car, and the nearest made things and people
constexpr int kReady[kSizes] = {10, 5};  // so many of each size lie ready while the tick may make none (Contact::making)
struct Stats {
    uint64_t frames = 0, made = 0, moved = 0, starved = 0, refused = 0, catches = 0, putBacks = 0, deferred = 0, emergency = 0, worstSpawns = 0, worstMoves = 0;
    int most = 0;          // the most pieces there ever were at once
    bool noMore = false;   // the game gave no more objects once: cap was cut to what there was
    Cost cost;
};

class Contact {
public:
    const Floor* f = nullptr;
    Parts* parts = nullptr;  // may be null: a map without moving parts
    Donor donor[kSizes];
    Config cfg;
    Slab slab[kHardCap];
    int slots = 0;  // slab[0, slots) have a piece in the game
    bool making = true;      // false: on the game's own tick, which must not wait for a new piece. Those that lie ready are taken; what lacked is in `wish`, for adopt()
    int wish[kSizes] = {};   // of the last frame
    Stats st;
    void start(const Floor* fl, const Donor d[kSizes], const Config& c) {
        f = fl;
        for (int i = 0; i < kSizes; ++i) donor[i] = d[i];
        cfg = c;
        cfg.cap = std::max(8, std::min(cfg.cap, kHardCap));
        full_ = cfg.cap, moreAt_ = 0;
        for (Slab& s : slab) s = Slab{};
        slots = 0;
        making = true;
        for (int& w : wish) w = 0;
        st = Stats{};
        for (int i = 0; i < kMostBodies; ++i) prev_[i] = PrevState{}, under_[i] = 0;
        for (No& n : no_) n = No{};
        near_n_ = 0, rays0_ = 0;
        n_ = spawns_ = moves_ = 0;
        frameNo_ = 0;
    }
    void stop(Sink& sink) {  // every piece goes
        for (int i = 0; i < slots; ++i) sink.drop(i), slab[i] = Slab{};
        slots = 0;
    }
    // A piece made elsewhere, lying at `at` until it's needed: its number, or -1 when there are enough
    int adopt(int size, V at) {
        if (slots >= cfg.cap || size < 0 || size >= kSizes) return -1;
        Slab s;
        s.state = S_PARKED, s.size = uint8_t(size), s.top = at, s.n = v3(0, 0, 1), s.u = v3(1, 0, 0);
        slab[slots] = s;
        ++st.made, st.most = std::max(st.most, slots + 1);
        return slots++;
    }
    int ready(int size) const {
        int n = 0;
        for (int i = 0; i < slots; ++i) n += slab[i].size == size && slab[i].state == S_PARKED;
        return n;
    }
    int wanted() const {  // the size to make next so that enough lie ready, the one that lacks most; -1: enough, or no more can be had
        int best = -1, most = 0;
        for (int s = 0; s < kSizes && slots < cfg.cap; ++s) {
            const int lack = kReady[s] - ready(s);
            if (donor[s].ok && lack > 0 && lack + wish[s] > most) most = lack + wish[s], best = s;
        }
        return best;
    }
    void noMore() { cfg.cap = slots, st.noMore = true; }  // what the game gave is all there is
    int placed(float now, float within) const {
        int n = 0;
        for (int i = 0; i < slots; ++i) n += slab[i].state == S_PLACED && now - slab[i].touched <= within;
        return n;
    }
    // A slab of that kind is solid at that point of a face with that normal (within `margin` of its edges)
    int coverOf(V p, V n, int kind, float margin, float tol = .05f, bool soft = false) const {  // soft: a big one doesn't count
        for (int i = 0; i < slots; ++i) {
            const Slab& s = slab[i];
            if (s.state != S_PLACED || s.kind != kind || (soft && s.size == BIG && kind == K_FLOOR)) continue;
            if (s.edge) {  // it stops a person whose middle is up to 0.2 m beside it
                const V d = p - (s.top + s.N * (donor[s.size].W / 2));
                if (dot(s.N, n) > .996f && fabsf(dot(d, s.N)) <= tol && fabsf(dot(d, s.n)) <= .2f && fabsf(dot(d, s.u)) <= donor[s.size].L / 2 - margin) return i;
                continue;
            }
            const V d = p - s.top;
            if (s.ramp) {
                const float over = -dot(d, s.n) / std::max(s.n.z, .3f);
                if (n.z > .9f && over > -.03f && over < .26f && fabsf(dot(d, s.u)) <= donor[s.size].L / 2 - margin && fabsf(dot(d, cross(s.n, s.u))) <= donor[s.size].W / 2 - margin) return i;
                continue;
            }
            if (dot(s.n, n) < .996f) continue;
            if (fabsf(dot(d, s.n)) > tol) continue;
            const Donor& o = donor[s.size];
            const V w = cross(s.n, s.u);
            if (fabsf(dot(d, s.u)) <= o.L / 2 - margin && fabsf(dot(d, w)) <= o.W / 2 - margin) return i;
        }
        return -1;
    }
    bool standsOn(V feet, float within_ = .35f) const {  // a floor slab of ours under that point (friends' puppets may be solid there)
        for (int i = 0; i < slots; ++i) {
            const Slab& s = slab[i];
            if (s.state != S_PLACED || s.kind != K_FLOOR || s.n.z < .3f) continue;
            const V d = feet - s.top;
            const V w = cross(s.n, s.u);
            if (fabsf(dot(d, s.u)) <= donor[s.size].L / 2 && fabsf(dot(d, w)) <= donor[s.size].W / 2 && fabsf(dot(d, s.n)) <= within_) return true;
        }
        return false;
    }
    // A slab would go under that point: on a narrow ledge or among small things none may fit
    bool fits(V feet) {
        const Hit h = rayC(feet + v3(0, 0, .3f), feet - v3(0, 0, .3f), FRONT);
        Slab s;
        return h.any && h.n.z > .35f && plan({K_FLOOR, h.at, h.n, v3(1, 0, 0), feet.z, 0, h.face, 0, true}, &s);
    }
    // Floor round a point before the body is let go there (arrival, a friend's spot): the floor under it, round it, and walls near it
    void fill(float now, V feet, Sink& sink, bool soft = false) {
        soft_[0] = soft;
        askAgain(now);
        n_ = spawns_ = moves_ = 0, rays0_ = st.cost.rays;  // its own share each time: only frame() began these anew, and with no floor there is no frame(). 12 made in a start that
                                                           // failed, and no map had a floor any more (in the game)
        const int was = cfg.spawnsPerFrame;
        for (int ring = 0; ring < 3; ++ring)
            for (int k = 0; k < (ring ? 8 : 1); ++k) {
                const V q = feet + turnZ(v3(ring * 1.2f, 0, 0), k * .7854f);
                const Hit h = rayC(q + v3(0, 0, .7f), q - v3(0, 0, 1.6f), FRONT);
                if (h.any && h.n.z > .35f) add({K_FLOOR, h.at, h.n, v3(1, 0, 0), feet.z, 0, h.face, 0, true});
            }
        for (int k = 0; k < 16; ++k)
            for (float hh : {.5f, 1.3f}) {
                const V o = feet + v3(0, 0, hh), d = turnZ(v3(1.5f, 0, 0), k * .3927f);
                const Hit h = rayC(o, o + d, FRONT);
                if (h.any && fabsf(h.n.z) < .6f) add({K_WALL, h.at, h.n, cross(v3(0, 0, 1), h.n), feet.z, h.t * 1.5f, h.face, 0, false});
            }
        cfg.spawnsPerFrame = cfg.holdSpawns;
        serve(now, sink, nullptr, 0);
        if (!sink.over()) cfg.spawnsPerFrame = was;
    }
    // The same for a vehicle that is held where it will be let go with that speed: what its wheels need there and on the way ahead
    void fillCar(float now, const Body& b, Sink& sink, const Body* more = nullptr, int nMore = 0) {  // more: what it pulls
        n_ = 0, spawns_ = moves_ = 0, ++frameNo_, rays0_ = st.cost.rays;
        for (bool& s : soft_) s = false;  // wheels: any slab will do
        carNeeds(b, 0);
        Body rest = b;
        rest.v = v3(0, 0, 0);
        carNeeds(rest, 0);
        Body all[kMostBodies];
        all[0] = b, nMore = std::min(nMore, kMostBodies - 1);
        for (int i = 0; i < nMore; ++i) all[i + 1] = more[i], thingNeeds(more[i], uint8_t(i + 1));
        const int was = cfg.spawnsPerFrame;
        cfg.spawnsPerFrame = cfg.holdSpawns;
        serve(now, sink, all, 1 + nMore);
        if (!sink.over()) cfg.spawnsPerFrame = was;
    }
    int partUnder(int body) const { return body >= 0 && body < kMostBodies ? under_[body] : 0; }  // the part it stood on at the last frame
    // One frame: parts moved since the last one take their slabs and who stands on them along; catches; then what the bodies will touch next, nearest
    // in time first
    void frame(float now, const Body* given, int nb, Sink& sink, Fix* fixes) {
        Body bodies[kMostBodies];
        ++st.frames;
        ++frameNo_;
        n_ = 0;
        spawns_ = moves_ = 0;
        for (int& w : wish) w = 0;
        nb = std::min(nb, kMostBodies);
        rays0_ = st.cost.rays;
        askAgain(now);
        for (int b = 0; b < nb; ++b) bodies[b] = given[b], fixes[b] = Fix{}, soft_[b] = given[b].soft;
        moveParts(now, bodies, nb, sink, fixes);
        for (int b = 0; b < nb; ++b) {
            if (!bodies[b].none) catchFall(now, b, bodies[b], sink, &fixes[b]);
        }
        for (int b = 0; b < nb; ++b) if (!bodies[b].none) bodies[b].thing ? thingNeeds(bodies[b], uint8_t(b)) : bodies[b].car ? carNeeds(bodies[b], uint8_t(b)) : footNeeds(bodies[b], uint8_t(b));
        serve(now, sink, bodies, nb);
        for (int b = 0; b < kMostBodies; ++b) {
            under_[b] = 0;
            if (b >= nb || !near_n_ || bodies[b].none) continue;
            const V at = fixes[b].put ? fixes[b].at : bodies[b].at;
            const Hit h = rayC(at + v3(0, 0, .4f), at - v3(0, 0, bodies[b].ragdoll ? 1.2f : .3f), FRONT);
            if (h.any && h.n.z > .35f) under_[b] = h.part;
        }
        st.worstSpawns = std::max<uint64_t>(st.worstSpawns, uint64_t(spawns_));
        st.worstMoves = std::max<uint64_t>(st.worstMoves, uint64_t(moves_));
        st.most = std::max(st.most, slots);
    }
    // The last look at a body is no good any more (a teleport, noclip, into or out of a car, falling over, getting up): no catch across the gap.
    // The last safe point stays
    void forget(int bi = -1) {
        for (int i = 0; i < kMostBodies; ++i)
            if (bi < 0 || bi == i) prev_[i].has = false, under_[i] = 0;
    }
    int spawnsThisFrame() const { return spawns_; }
    int movesThisFrame() const { return moves_; }
    int requestsThisFrame() const { return n_; }

private:
    struct Req { uint8_t kind; V p, n, along; float feetZ, due; uint32_t face; uint8_t body; bool urgent; };
    struct PrevState { bool has = false; V at; bool safe = false; V safeAt; };
    Req req_[kMostReq];
    int n_ = 0, spawns_ = 0, moves_ = 0;
    int full_ = 0;        // the cap it started with
    float moreAt_ = 0;
    uint32_t frameNo_ = 0;
    bool noBig_ = false;
    PrevState prev_[kMostBodies];
    int under_[kMostBodies] = {};
    bool soft_[kMostBodies] = {};
    Part* near_[64] = {};  // the solid parts near a body in this frame
    int near_n_ = 0;
    uint64_t rays0_ = 0;
    struct No { uint32_t key = 0; float until = -1; } no_[1024];  // where no slab fits, for a moment: not planned again every frame

    void askAgain(float now) {  // the game gave none a moment ago: that mustn't leave your whole stay with the handful there was
        if (!st.noMore) return;
        if (moreAt_ <= 0) moreAt_ = now + 3;
        else if (now >= moreAt_) cfg.cap = full_, st.noMore = false, moreAt_ = 0;
    }
    Hit rayC(V a, V b, int mode) {
        Hit h = ray(*f, a, b, mode, &st.cost);
        for (int i = 0; i < near_n_; ++i) {
            const Hit q = ray(*near_[i], a, b, mode, &st.cost);
            if (q.any && (!h.any || q.t < h.t)) h = q;
        }
        return h;
    }
    void moveParts(float now, Body* bodies, int nb, Sink& sink, Fix* fixes) {
        near_n_ = 0;
        if (!parts) return;
        for (int b = 0; b < nb; ++b) {
            const Part* p = parts->find(under_[b]);
            if (!p || !p->solid || same(p->now, p->was)) continue;
            const V to = place(p->now, unplace(p->was, bodies[b].at)), by = to - bodies[b].at;
            if (len(by) > 3) { under_[b] = 0; continue; }  // it jumped: nobody rides that
            const V x = spin(p->now, spinBack(p->was, v3(1, 0, 0)));
            fixes[b].carried = true, fixes[b].by = by, fixes[b].turn = atan2f(x.y, x.x);
            bodies[b].at = to;
            if (prev_[b].has) prev_[b].at = prev_[b].at + by;
        }
        bool any = false;
        for (const std::unique_ptr<Part>& p : parts->all) {
            any = any || p->solid != p->wasSolid || !same(p->now, p->was);
            if (!p->solid || near_n_ >= 64) continue;
            for (int b = 0; b < nb; ++b) {
                if (bodies[b].none) continue;
                const float r = 10 + len(bodies[b].v) * 1.2f;
                const V a = bodies[b].at;
                if (a.x < p->lo.x - r || a.x > p->hi.x + r || a.y < p->lo.y - r || a.y > p->hi.y + r || a.z < p->lo.z - r || a.z > p->hi.z + r) continue;
                near_[near_n_++] = p.get();
                break;
            }
        }
        if (!any) return;
        for (No& n : no_) n.until = -1;
        for (const std::unique_ptr<Part>& p : parts->all) {  // broken or taken away: a wall panel laid on what stands beside it may still reach over its place (one of 5.9 m over
            if (p->solid || !p->wasSolid) continue;          // three pieces of a fence). Those go too; the neighbours get theirs anew
            for (int i = 0; i < slots; ++i) {
                Slab& s = slab[i];
                if (s.state != S_PLACED || s.kind != K_WALL) continue;  // never a floor: somebody may stand on it
                const Donor& o = donor[s.size];
                const V w = cross(s.n, s.u), c = s.top - s.n * (o.T * .5f), h = v3(fabsf(s.u.x) * o.L + fabsf(w.x) * o.W + fabsf(s.n.x) * o.T, fabsf(s.u.y) * o.L + fabsf(w.y) * o.W + fabsf(s.n.y) * o.T, fabsf(s.u.z) * o.L + fabsf(w.z) * o.W + fabsf(s.n.z) * o.T) * .5f;
                if (c.x - h.x > p->hi.x || c.x + h.x < p->lo.x || c.y - h.y > p->hi.y || c.y + h.y < p->lo.y || c.z - h.z > p->hi.z || c.z + h.z < p->lo.z) continue;
                s.state = S_PARKED, s.part = 0, s.top = v3(f->lo.x, f->lo.y, f->lo.z - 60);
                sink.move(i, s, false);
            }
        }
        for (int i = 0; i < slots; ++i) {
            Slab& s = slab[i];
            if (!s.part || s.state != S_PLACED) continue;
            const Part* p = parts->find(s.part);
            if (!p || !p->solid) {  // gone (broken, opened for good): its slab out of the way at once
                s.state = S_PARKED, s.part = 0, s.top = v3(f->lo.x, f->lo.y, f->lo.z - 60);
                sink.move(i, s, false);
            } else if (!same(p->now, p->was)) {
                s.top = place(p->now, s.ltop), s.n = spin(p->now, s.ln), s.u = spin(p->now, s.lu), s.N = spin(p->now, s.lN);
                sink.move(i, s, false);
            }
        }
        for (const std::unique_ptr<Part>& p : parts->all) p->was = p->now, p->wasSolid = p->solid;
        (void)now;
    }
    void tie(Slab* s, V p, V n) {  // it lies on a moving part: it goes with it
        s->part = 0;
        if (!near_n_) return;
        const Hit h = rayC(p + n * .06f, p - n * .06f, FRONT);
        const Part* q = h.any ? parts->find(h.part) : nullptr;
        if (q) s->part = q->id, s->ltop = unplace(q->now, s->top), s->ln = spinBack(q->now, s->n), s->lu = spinBack(q->now, s->u), s->lN = spinBack(q->now, s->N);
    }
    void thingNeeds(const Body& b, uint8_t bi) {  // a made thing: its middle and corners now and in a moment, where it falls, and a wall it flies at
        if (b.drops) {
            Body c = b;
            c.at = b.lands, c.v = V(), c.drops = c.falls = false;
            thingNeeds(c, bi);
        }
        const V vh = flatOf(b.v);
        const float s = len(vh), up = std::min(.6f, .2f + b.tall * .3f);
        const V dir = s > .3f ? vh * (1 / s) : v3(1, 0, 0);
        const float hx = std::max(0.f, b.halfW - .08f), hy = std::max(0.f, b.halfL - .08f);
        for (int when = 0; when < (s > .5f ? 2 : 1); ++when)
            for (int k = 0; k < (b.wheels ? 9 : 5); ++k) {
                V o = k > 4 ? v3((k & 1 ? hx : -hx) * .8f, (k & 2 ? hy : -hy) * .64f, 0) /* where its wheels are: a slab only they stand on was taken away after 3 s */ : k ? v3(k & 1 ? hx : -hx, k & 2 ? hy : -hy, 0) : v3(0, 0, 0);
                if (b.wheels) o = turnZ(o, b.heading), o.z = -(b.n.x * o.x + b.n.y * o.y) / std::max(b.n.z, .5f);  // on a slope its nose is higher than its middle
                const V q = b.at + vh * (when * .15f) + o;
                const Hit h = rayC(q + v3(0, 0, up), q - v3(0, 0, b.under), FRONT);
                if (h.any && h.n.z > .35f) add({K_FLOOR, h.at, h.n, dir, h.at.z, when * .15f, h.face, bi, true});
            }
        if (b.v.z < -1.f || b.falls) fallPath(b.at, b.v, bi, dir, false);
        static const float fan[] = {0, -35, 35};
        const float hs[] = {std::max(.1f, b.tall / 2)};
        if (s > 1.f) wallRays(b.at, dir, fan, 3, hs, 1, std::max(b.halfW, b.halfL) + .4f + s * .3f, b.at.z, s, bi);
    }
    void add(const Req& r) {
        if (n_ < kMostReq) req_[n_++] = r;
    }
    float keepOf(int kind) const { return kind == K_WALL ? cfg.keepWall : cfg.keepFloor; }

    // ---- What a body will touch ----
    void floorPath(V start, V vel, float yawRate, float ahead, bool car, uint8_t body, V along) {  // down-rays along the path, each from the height the one before found
        float ref = start.z;
        V at = start;
        const int steps = int(ahead / .1f + .5f);
        for (int k = 0; k <= steps; ++k) {
            const float t = k * .1f;
            if (k) at = at + turnZ(flatOf(vel), yawRate * (t - .05f)) * .1f;
            const V top = v3(at.x, at.y, ref + (car ? 1.6f : .75f)), bottom = v3(at.x, at.y, ref - (car ? 2.f : 1.5f));  // a car's wheels: slopes up to 30 degrees from its middle
            const Hit h = rayC(top, bottom, FRONT);
            if (!h.any || h.n.z < .35f) continue;
            ref = h.at.z;
            add({K_FLOOR, h.at, h.n, turnZ(along, yawRate * t), start.z, t, h.face, body, t < .15f});
        }
    }
    void fallPath(V p, V v, uint8_t body, V along, bool car) {  // where the fall curve meets the map
        V was = p;
        for (int k = 1; k <= 12; ++k) {
            const float t = k * .1f;
            const V at = p + v * t + v3(0, 0, -4.9f * t * t);
            const Hit h = rayC(was + v3(0, 0, .05f), at + v3(0, 0, .05f), FRONT);
            if (h.any) {
                const float due = t - .1f + .1f * h.t;
                if (h.n.z > .35f) add({K_FLOOR, h.at, h.n, along, h.at.z, due, h.face, body, due < .2f});
                else add({K_WALL, h.at, h.n, cross(v3(0, 0, 1), h.n), car ? p.z : h.at.z - 1.f, due, h.face, body, due < .2f});
                return;
            }
            was = at;
        }
        (void)car;
    }
    void wallRays(V o, V dir, const float* angles, int na, const float* heights, int nh, float length, float feetZ, float speed, uint8_t body) {
        for (int a = 0; a < na; ++a)
            for (int k = 0; k < nh; ++k) {
                const V from = o + v3(0, 0, heights[k]), d = turnZ(dir, angles[a] * .0174533f) * length;
                const Hit h = rayC(from, from + d, FRONT);
                if (!h.any || fabsf(h.n.z) >= .6f) continue;
                add({K_WALL, h.at, h.n, cross(v3(0, 0, 1), h.n), feetZ, h.t * length / std::max(speed, .5f), h.face, body, h.t * length < .45f});
            }
    }
    void footNeeds(const Body& b, uint8_t bi) {
        const V vh = flatOf(b.v);
        const float s = len(vh);
        const V face = v3(-sinf(b.heading), cosf(b.heading), 0), dir = s > .3f ? vh * (1 / s) : face;
        if (b.ragdoll) {  // fallen over: the body touches up to 0.9 m round its middle. A ring of 9 down-rays, now and 0.15 s along its slide
            for (int when = 0; when < 2; ++when)
                for (int k = 0; k < 9; ++k) {
                    const V q = b.at + vh * (when * .15f) + (k ? turnZ(v3(.9f, 0, 0), k * .7854f) : v3(0, 0, 0));
                    const Hit h = rayC(q + v3(0, 0, .6f), q - v3(0, 0, 1.8f), FRONT);
                    if (h.any && h.n.z > .35f) add({K_FLOOR, h.at, h.n, dir, h.at.z, when * .15f, h.face, bi, true});
                }
            if (b.v.z < -1.f) fallPath(b.at, b.v, bi, dir, false);
            static const float rfan[] = {0, -40, 40};
            static const float rhs[] = {.3f};
            wallRays(b.at - v3(0, 0, .3f), dir, rfan, s > .5f ? 3 : 0, rhs, 1, .9f + s * .5f, b.at.z - .3f, s, bi);
            return;
        }
        const Hit g = rayC(b.at + v3(0, 0, .5f), b.at - v3(0, 0, 1.2f), FRONT);
        const bool air = b.v.z > 1.f || !g.any || b.at.z - g.at.z > .35f;
        if (!air || b.at.z - (g.any ? g.at.z : -1e9f) < .8f) {
            floorPath(b.at, vh, 0, cfg.ahead, false, bi, dir);
            const V side = v3(-dir.y, dir.x, 0) * .22f;
            for (int sgn : {-1, 1}) {
                floorPath(b.at + side * float(sgn), vh * .0f, 0, 0, false, bi, dir);
                floorPath(b.at + side * float(sgn) + vh * .3f, vh * .0f, 0, 0, false, bi, dir);
            }
        }
        if (air || b.v.z > .5f) fallPath(b.at, b.v, bi, dir, false);
        static const float fan[] = {0, -25, 25, -50, 50, -80, 80};
        static const float hs[] = {.5f, 1.3f};
        wallRays(b.at, dir, fan, 7, hs, 2, .65f + s * .5f, b.at.z, s, bi);
        const float ring = float((frameNo_ * 37) % 360);
        const float rh[] = {.4f + .6f * float(frameNo_ % 3)};
        float angles[12];
        for (int k = 0; k < 12; ++k) angles[k] = ring + k * 30.f;
        wallRays(b.at, v3(1, 0, 0), angles, 12, rh, 1, .75f, b.at.z, std::max(s, 1.f), bi);
    }
    void carNeeds(const Body& b, uint8_t bi) {
        const V f_ = v3(-sinf(b.heading), cosf(b.heading), 0), r = v3(cosf(b.heading), sinf(b.heading), 0);
        const V vh = flatOf(b.v);
        const float s = len(vh);
        const Hit g = rayC(b.at + v3(0, 0, .8f), b.at - v3(0, 0, 1.5f), FRONT);
        const bool air = b.v.z > 1.5f || !g.any || b.at.z - g.at.z > .6f;
        const float ahead = s > 12 ? std::min(1.f, cfg.ahead + (s - 12) * .03f) : cfg.ahead;
        for (int w = 0; w < 4; ++w) {
            const V off = r * ((w & 1 ? 1.f : -1.f) * std::max(.3f, b.halfW - .2f)) + f_ * ((w & 2 ? 1.f : -1.f) * std::max(.5f, b.halfL - .6f));
            if (!air || b.at.z - (g.any ? g.at.z : -1e9f) < 1.2f) floorPath(b.at + off, vh, b.yawRate, ahead, true, bi, s > .5f ? vh * (1 / s) : f_);
        }
        if (air || b.v.z > 1.f) fallPath(b.at, b.v, bi, f_, true);
        static const float fan[] = {0, -10, 10, -20, 20, -30, 30, -40, 40};
        static const float hs[] = {.5f, 1.f};
        wallRays(b.at, s > .5f ? vh * (1 / s) : f_, fan, 9, hs, 2, b.halfL + .5f + s * .5f, b.at.z, s, bi);
        float angles[12];
        const float ring = float((frameNo_ * 37) % 360);
        for (int k = 0; k < 12; ++k) angles[k] = ring + k * 30.f;
        const float rh[] = {.6f};
        wallRays(b.at, v3(1, 0, 0), angles, 12, rh, 1, std::max(b.halfW, b.halfL) + .6f, b.at.z, std::max(s, 1.f), bi);
    }

    // ---- Where a slab goes ----
    int ghostOf(const Slab& s, float bandLo, float bandHi) {  // of 9 points on its top: how many lie over open air (not on the face, nor under a solid)
        const Donor& o = donor[s.size];
        const V w = cross(s.n, s.u);
        int ghost = 0;
        for (int a = -1; a <= 1; ++a)
            for (int c = -1; c <= 1; ++c) {
                float du = a * (o.L / 2 - .06f), dv = c * (o.W / 2 - .06f);
                V p = s.top + s.u * du + w * dv;
                if (s.kind == K_WALL) {  // only the band the body is in
                    const float z = std::min(std::max(p.z, bandLo), bandHi);
                    if (fabsf(z - p.z) > .01f) continue;
                }
                const Hit h = rayC(p + s.n * .5f, p - s.n * .25f, FRONT);
                const float d = h.any ? dot(h.at - p, s.n) : -1;
                // a small floor slab may hang 0.2 m over a lower floor (a kerb, a low step): a lip, not a bridge. Stairs (0.25) and the rest: air
                const float lip = s.kind == K_FLOOR && s.size == SMALL ? -.2f : -.05f;
                if (!h.any || d < lip) ++ghost;
            }
        return ghost;
    }
    bool inSolid(V p) {  // the first face met going up (a little askew, so not along an edge) is one seen from inside
        const V to = p + v3(.037f, .053f, 8);
        const Hit in = rayC(p, to, BACK);
        if (!in.any) return false;
        const Hit out = rayC(p, to, FRONT);
        return !out.any || in.t <= out.t + 1e-5f;
    }
    bool shut(V p) { return inSolid(p) || !rayC(p, p - v3(0, 0, 3), FRONT).any; }  // in the wall, or where nobody can stand
    // A step, a kerb, any floor that ends near the point: the panel with its long side level with that edge, the rest of it under the higher steps. Laid
    // over the lower steps instead it stops your legs (stairs, test\floorprobe.cpp)
    bool alongEdge(const Req& r, V n, Slab* out) {
        const Donor& o = donor[SMALL];
        if (!o.ok || n.z < .9f) return false;
        Hit nose;
        float best = 1e9f;
        for (int k = 0; k < 8; ++k) {
            const V d = turnZ(v3(.55f, 0, 0), k * .7854f), from = r.p - n * .04f;
            const Hit h = rayC(from, from + d, BACK);
            if (!h.any || fabsf(h.n.z) > .3f) continue;
            const float e = dot(h.at - r.p, unit(flatOf(h.n)));
            if (e < best) best = e, nose = h;
        }
        if (!nose.any) return false;
        const V m = unit(nose.n - n * dot(nose.n, n)), u = cross(n, m);
        for (float along : {0.f, .5f, -.5f, .8f, -.8f}) {
            Slab s;
            s.size = SMALL, s.kind = K_FLOOR, s.n = n, s.u = u, s.face = r.face;
            s.top = r.p + m * (best - o.W / 2) + u * along;
            bool good = true;
            for (int a = -2; a <= 2 && good; ++a)
                for (int c = -2; c <= 2 && good; ++c) {
                    const V p = s.top + u * (a * .5f * (o.L / 2 - .05f)) + m * (c * .5f * (o.W / 2 - .03f));
                    const Hit h = rayC(p + n * .05f, p - n * .06f, FRONT);
                    good = h.any || inSolid(p + n * .01f);
                }
            if (good) return *out = s, true;
        }
        return false;
    }
    // Open stairs (thin treads, nothing behind them): one panel along the slope of their noses
    bool overStairs(const Req& r, V n, Slab* out) {
        const Donor& o = donor[SMALL];
        if (!o.ok || n.z < .9f) return false;
        constexpr int K = 10;  // each way, 0.1 m apart
        for (int k = 0; k < 4; ++k) {
            const V d = turnZ(unit(flatOf(r.along), v3(1, 0, 0)), k * .7854f);
            float z[2 * K + 1];
            bool good = true;
            int up = 0, down = 0;
            z[K] = r.p.z;
            for (int s : {1, -1})
                for (int i = 1; i <= K && good; ++i) {
                    const float was = z[K + s * (i - 1)];
                    const Hit h = rayC(v3(r.p.x + d.x * .1f * i * s, r.p.y + d.y * .1f * i * s, was + .4f), v3(r.p.x + d.x * .1f * i * s, r.p.y + d.y * .1f * i * s, was - .4f), FRONT);
                    if (!h.any || h.n.z < .9f) { good = false; break; }
                    z[K + s * i] = h.at.z;
                    const float step = (h.at.z - was) * s;
                    if (step > .05f) ++up;
                    if (step < -.05f) ++down;
                }
            if (!good || (up && down) || up + down < 3) continue;
            const float slope = (z[2 * K] - z[0]) / (2 * K * .1f);
            if (fabsf(slope) < .3f || fabsf(slope) > 1.2f) continue;
            float lift = -1e9f, low = 1e9f;
            for (int i = 0; i <= 2 * K; ++i) { const float over = z[i] - (r.p.z + slope * .1f * (i - K)); lift = std::max(lift, over), low = std::min(low, over); }
            if (lift - low > .3f) continue;
            Slab s;
            s.size = SMALL, s.kind = K_FLOOR, s.face = r.face, s.ramp = true;
            s.u = unit(d + v3(0, 0, slope)), s.n = unit(cross(s.u, cross(v3(0, 0, 1), s.u)));
            s.top = v3(r.p.x, r.p.y, r.p.z + lift);
            return *out = s, true;
        }
        return false;
    }
    // The 9 points are up to 2.9 m apart on the big slab: a doorway fits between them (half the doorways of four maps were shut by it, test\floorprobe.cpp).
    // So one that passed them is looked at every 0.3 m: open air in front where the slab would be, or its back sticking out into the room behind
    bool overOpening(const Slab& s, float bandLo, float bandHi) {
        const Donor& o = donor[s.size];
        const V w = cross(s.n, s.u);
        const float hu = o.L / 2 - .03f, hv = o.W / 2 - .03f;
        const int nu = std::max(2, int(ceilf(2 * hu / .3f))), nv = std::max(2, int(ceilf(2 * hv / .3f)));
        for (int a = 0; a <= nu; ++a)
            for (int c = 0; c <= nv; ++c) {
                const V p = s.top + s.u * (hu * (2.f * a / nu - 1)) + w * (hv * (2.f * c / nv - 1));
                if (s.kind == K_WALL && (p.z < bandLo || p.z > bandHi)) continue;
                const Hit h = rayC(p + s.n * .5f, p - s.n * .25f, FRONT);
                if (!h.any || dot(h.at - p, s.n) < -.06f) return true;
                if (o.T > .2f && protrusion(p, s.n, o.T) > .1f) return true;
            }
        return false;
    }
    float protrusion(V p, V n, float T) {  // how far a slab T thick laid under this point sticks out of the solid's far side into room (0: not, or into nothing)
        const Hit e = rayC(p - n * .01f, p - n * (T + .05f), BACK);
        if (!e.any) return 0;
        const float depth = dot(p - e.at, n);
        if (depth >= T - .08f) return 0;
        const Hit beyond = rayC(e.at - n * .02f, e.at - n * 3.f, FRONT);  // a room on the other side (something within 3 m): it matters
        return beyond.any ? T - depth : 0;
    }
    // A wall too narrow for a panel laid on it (door jambs, wall ends, posts): the panel stands in the wall, only its 0.1 m side at the surface
    bool standOnEdge(const Req& r, V n, float down, Slab* out) {
        const Donor& o = donor[SMALL];
        if (!o.ok || fabsf(n.z) > .2f) return false;
        const V up = unit(v3(0, 0, 1) - n * n.z), side = cross(up, n);
        const V base = r.p + up * ((r.feetZ + 1.f - down - r.p.z) / up.z);
        for (float off : {0.f, .1f, -.1f}) {
            const V p = base + side * off;
            bool good = true;
            for (float h : {-.75f, -.3f, .15f, .6f, .85f})
                for (float a : {-.04f, .04f}) {
                    const V q = p + up * h + side * a;
                    if (q.z < r.feetZ + .15f) continue;
                    const Hit f_ = good ? rayC(q + n * .4f, q - n * .1f, FRONT) : Hit{};
                    good = good && f_.any && fabsf(dot(f_.at - q, n)) < .06f && shut(q - n * (o.W * .35f)) && shut(q - n * (o.W * .7f)) && shut(q - n * (o.W - .1f));
                }
            if (!good) continue;
            Slab s;
            s.size = SMALL, s.kind = K_WALL, s.face = r.face, s.edge = true, s.N = n, s.n = side, s.u = up;
            s.top = p - n * (o.W / 2) + side * (o.T / 2);
            *out = s;
            return true;
        }
        return false;
    }
    // How many of the 9 points may lie over open air. A wall slab: none (it would block the way). The big slab: none (one end out would be
    // an invisible bridge of up to 2 m). The small one: one point, or a whole short end (3) when it is needed in the next 0.15 s
    int ghostAllowed(const Req& r, int size) const { return r.kind == K_WALL || size == BIG ? 0 : r.urgent ? 3 : 1; }
    // A wall lower than the panel is tall (a railing, a half wall, a crate): the panel stands lower, its foot in the floor
    bool plan(const Req& r, Slab* out) {
        if (planAt(r, out, 0)) return true;
        if (r.kind == K_WALL)
            for (float down : {.35f, .7f, 1.05f, 1.4f})
                if (planAt(r, out, down)) return true;
        return ++st.refused, false;
    }
    bool planSmall(const Req& r, Slab* out) {  // the big one reaches into a vehicle: the panel may not
        noBig_ = true;
        const bool ok = plan(r, out);
        return noBig_ = false, ok;
    }
    bool planAt(const Req& r, Slab* out, float down) {
        const V n = unit(r.n);
        int bestGhost = 99;  // of the candidates allowed: the fewest points over open air, the big slab first
        Slab best;
        const bool wall = r.kind == K_WALL;
        for (int size : {int(BIG), int(SMALL)}) {
            const Donor& o = donor[size];
            if (!o.ok || (size == BIG && (noBig_ || down > 0 || (!wall && soft_[r.body])))) continue;
            if (protrusion(r.p, n, o.T) > .1f) continue;
            if (!wall && size == SMALL && (alongEdge(r, n, &best) || overStairs(r, n, &best))) { bestGhost = 0; break; }
            V u0, v0;
            if (wall) {
                const V up = unit(v3(0, 0, 1) - n * n.z), across = unit(cross(up, n), v3(1, 0, 0));
                u0 = size == BIG ? across : up, v0 = size == BIG ? up : across;
            } else {
                V a = r.along - n * dot(r.along, n);
                if (len(a) < .1f) a = cross(n, fabsf(n.z) < .9f ? v3(0, 0, 1) : v3(1, 0, 0));
                u0 = unit(a), v0 = cross(n, u0);
            }
            for (int turn = 0; turn < (wall ? 1 : 2); ++turn) {
                const V u = turn ? v0 : u0;
                const V w = cross(n, u);
                const float L = o.L, W_ = o.W, m = .15f;
                const float du = std::max(0.f, L / 2 - m), dv = std::max(0.f, W_ / 2 - m);
                V base = r.p;
                float bandLo = -1e9f, bandHi = 1e9f;
                if (wall) {  // the slab's middle at the height of the body's middle
                    const V up = size == BIG ? w : u;
                    const float want = r.feetZ + (size == BIG ? 1.1f : 1.f - down);
                    if (fabsf(up.z) > .3f) base = r.p + up * ((want - r.p.z) / up.z);
                    bandLo = r.feetZ + .15f, bandHi = r.feetZ + 1.9f;
                }
                const float offs[9][2] = {{du, 0}, {0, 0}, {-du, 0}, {du, dv}, {du, -dv}, {0, dv}, {0, -dv}, {-du, dv}, {-du, -dv}};
                for (int c = 0; c < 9; ++c) {
                    float ou = offs[c][0], ov = offs[c][1];
                    if (wall) {  // along the wall only; the height stays
                        if (ov != 0) continue;
                        const V along = size == BIG ? u : w;
                        Slab s;
                        s.size = uint8_t(size), s.kind = K_WALL, s.n = n, s.u = u, s.face = r.face;
                        s.top = base + along * (size == BIG ? ou : (c == 0 ? dv : c == 2 ? -dv : 0));
                        const int g = ghostOf(s, bandLo, bandHi);
                        if (g <= ghostAllowed(r, size) && g < bestGhost && !overOpening(s, bandLo, bandHi)) bestGhost = g, best = s;
                        else if (!g) continue;
                        if (!g) break;
                        continue;
                    }
                    Slab s;
                    s.size = uint8_t(size), s.kind = K_FLOOR, s.n = n, s.u = u, s.face = r.face;
                    s.top = base + u * ou + w * ov;
                    const int g = ghostOf(s, bandLo, bandHi);
                    if (g <= ghostAllowed(r, size) && g < bestGhost && (size != BIG || !overOpening(s, bandLo, bandHi))) bestGhost = g, best = s;
                    else if (!g) continue;
                    if (!g) break;
                }
                if (!bestGhost) break;
            }
            if (!bestGhost) break;
        }
        if (bestGhost == 99 && wall && standOnEdge(r, n, down, &best)) bestGhost = 0;
        if (bestGhost == 99) return false;
        *out = best;
        return true;
    }

    // ---- Which piece goes there ----
    float nearestBody(const Slab& s, const Body* bodies, int nb) const {
        float d = 1e9f;
        for (int b = 0; b < nb; ++b) d = std::min(d, len(s.top - bodies[b].at));
        return d;
    }
    int pick(int size, float now, const Body* bodies, int nb, bool emergency) {
        int best = -1;
        float far_ = -1;
        int prio = 9;
        for (int i = 0; i < slots; ++i) {  // one nobody needed for a while, the farthest first; then one that lies ready
            const Slab& s = slab[i];
            if (s.size != size) continue;
            int p;
            if (s.state == S_PARKED) p = 1;
            else if (now - s.touched > keepOf(s.kind)) p = 0;
            else continue;
            const float d = s.state == S_PARKED ? 1e9f : nearestBody(s, bodies, nb);
            if (p < prio || (p == prio && d > far_)) prio = p, far_ = d, best = i;
        }
        if (best >= 0) return best;
        if (slots < cfg.cap && !making) ++wish[size];
        else if (slots < cfg.cap && spawns_ < cfg.spawnsPerFrame) return slots;  // a new one (a catch too: never more a frame)
        for (int i = 0; i < slots; ++i) {  // the farthest one not needed this very moment
            const Slab& s = slab[i];
            if (s.size != size || now - s.touched < .1f) continue;
            const float d = nearestBody(s, bodies, nb);
            if (d > far_) far_ = d, best = i;
        }
        if (best < 0 && emergency)  // a catch: any of that size not touched in this frame
            for (int i = 0; i < slots; ++i)
                if (slab[i].size == size && slab[i].touched < now - 1e-4f) { best = i; break; }
        return best;
    }
    bool put(const Slab& want, float now, Sink& sink, const Body* bodies, int nb, bool emergency) {
        if (!emergency && moves_ >= cfg.movesPerFrame) return ++st.deferred, false;
        int i = pick(want.size, now, bodies, nb, emergency);
        for (; i >= 0 && i < slots && sink.lost(i); i = pick(want.size, now, bodies, nb, emergency)) {  // gone: the last one takes its number
            slab[i] = slab[--slots], slab[slots] = Slab{};
            sink.renumber(slots, i);
        }
        if (i < 0) return ++st.starved, false;
        Slab s = want;
        s.state = S_PLACED, s.touched = now;
        if (i == slots) {
            if (!sink.make(i, s)) {
                if (sink.over()) return false;
                noMore();
                return ++st.starved, false;
            }
            slab[slots++] = s;
            ++spawns_, ++st.made;
            if (emergency) ++st.emergency;
            return true;
        }
        const bool parked = slab[i].state == S_PARKED;
        slab[i] = s;
        sink.move(i, s, parked);
        ++moves_, ++st.moved;
        if (emergency) ++st.emergency;
        return true;
    }
    // A floor's slab reaches up to 0.95 m past the edge of what it is laid on: from a bench or a kerb into the side of a car, which then stood still for no
    // reason you could see (test\mapcars.inc). Its middle part under the car's belly is no harm
    bool inVehicle(const Slab& s, const Body* bodies, int nb) {
        const bool wall = s.kind == K_WALL;
        if (wall ? s.edge : s.n.z < .5f) return false;
        const Donor& o = donor[s.size];
        const V w = cross(s.n, s.u);
        for (int b = 0; b < nb; ++b) {
            const Body& c = bodies[b];
            if ((!c.car && !c.wheels) || c.none || (len(s.top - c.at) > o.L + c.halfL + 3 && !c.drops)) continue;
            const V f_ = v3(-sinf(c.heading), cosf(c.heading), 0), side = v3(f_.y, -f_.x, 0);
            const float go = dot(c.v, f_) * .25f;
            for (int where = 0; where < (c.drops ? 2 : 1); ++where) for (int i = -4; i <= 4; ++i) for (int k = -4; k <= 4; ++k) {  // a new one: where it is, and where it comes down
              for (int deep = 0; deep < (wall ? 2 : 1); ++deep) {  // a wall's slab is 0.93 m thick: behind a thin wall it comes out on the other side
                const float in = wall ? deep ? o.T - .02f : o.T * .5f : 0;
                const V at = where ? c.lands : c.at, p = s.top + s.u * (o.L / 8 * i) + w * (o.W / 8 * k) - s.n * in - at;
                const float a = dot(p, f_);
                if (p.z > .4f && p.z < 1.5f && fabsf(dot(p, side)) < c.halfW + .05f && a < c.halfL + .05f + std::max(0.f, go) && a > -c.halfL - .05f + std::min(0.f, go)) {
                    const V q = p + at;
                    if (wall) {  // no wall between it and the middle of the car: it is out in the open there (walls often have no face on their back)
                        if (!rayC(at + v3(0, 0, .9f), q, BOTH).any) return true;
                    } else if (!rayC(q + s.n * .15f, q - s.n * .15f, FRONT).any) return true;  // else the map itself is there too: a ramp it drives up
                }
              }
            }
        }
        return false;
    }
    void serve(float now, Sink& sink, const Body* bodies, int nb) {
        std::sort(req_, req_ + n_, [](const Req& a, const Req& b) { return a.due < b.due; });
        for (int i = 0; i < slots; ++i)  // laid before the car came
            if (Slab& s = slab[i]; s.state == S_PLACED && inVehicle(s, bodies, nb)) {
                s.state = S_PARKED, s.part = 0, s.top = v3(f->lo.x, f->lo.y, f->lo.z - 60);
                sink.move(i, s, false);
            }
        int plans = 0;  // a plan tries up to 36 places of 9 rays each: on a map where few fit, unbounded planning could take milliseconds a frame
        for (int k = 0; k < n_; ++k) {
            const Req& r = req_[k];
            const int c = coverOf(r.p, unit(r.n), r.kind, r.kind == K_WALL ? 0.f : .08f, .05f, soft_[r.body]);
            if (c >= 0) {
                slab[c].touched = now;
                continue;
            }
            const uint32_t key = (uint32_t(int(floorf(r.p.x * 4))) * 73856093u ^ uint32_t(int(floorf(r.p.y * 4))) * 19349663u ^ uint32_t(int(floorf(r.p.z * 4))) * 83492791u ^ r.face * 2654435761u ^ uint32_t(int(floorf(r.feetZ * 2))) * 7919u ^ (r.kind ? 1u : 0u) ^ (r.urgent ? 2u : 0u)) | 1u;
            No& no = no_[(key >> 7) & 1023];
            if (no.key == key && now < no.until) continue;
            if (plans && st.cost.rays - rays0_ > 5000) {
                ++st.deferred;
                continue;
            }
            if (plans >= std::max(48, 2 * cfg.movesPerFrame)) {  // the rest next frame (nearest in time came first)
                ++st.deferred;
                continue;
            }
            ++plans;
            Slab s;
            if (!plan(r, &s)) {
                no.key = key, no.until = now + .5f;
                continue;
            }
            if (inVehicle(s, bodies, nb) && (s.size != BIG || !planSmall(r, &s) || inVehicle(s, bodies, nb))) { ++st.refused, no.key = key, no.until = now + .2f; continue; }
            tie(&s, r.p, unit(r.n));
            put(s, now, sink, bodies, nb, false);
            if (sink.over()) return;
        }
        if (soft_[0]) for (int i = 0; i < slots; ++i) {  // out of the car: the big slabs it had go once small ones are there, or they'd be heard under the feet
            Slab& s = slab[i];
            if (s.state != S_PLACED || s.size != BIG || s.kind != K_FLOOR || now - s.touched < .7f) continue;
            s.state = S_PARKED, s.part = 0, s.top = v3(f->lo.x, f->lo.y, f->lo.z - 60);
            sink.move(i, s, false);
        }
    }

    // ---- Catches ----
    void catchFall(float now, int bi, const Body& b, Sink& sink, Fix* fix) {
        PrevState& pv = prev_[bi];
        const V at = b.at;
        const float lift = b.ragdoll ? .25f : .03f;  // where a catch puts it: feet just on the floor; a fallen body's middle a little over it
        if (pv.has && len(at - pv.at) > 4.f + len(b.v) * .5f) pv.has = false;  // farther than it could have gone (a teleport, a friend's spot): no catch across the gap
        if (pv.has && at.z < pv.at.z - .02f) {  // went through a floor since the last look?
            const Hit h = rayC(pv.at + v3(0, 0, .05f), at + v3(0, 0, .02f), FRONT);
            if (h.any && h.n.z > .35f && coverOf(h.at, h.n, K_FLOOR, 0.f, .1f, soft_[bi]) < 0) {
                Req r{K_FLOOR, h.at, h.n, flatOf(b.v), h.at.z, 0, h.face, uint8_t(bi), true};
                Slab s;
                if (plan(r, &s) && (tie(&s, r.p, unit(r.n)), put(s, now, sink, nullptr, 0, true))) {
                    fix->put = true, fix->at = h.at + v3(0, 0, lift);
                    ++st.catches;
                    pv.at = fix->at;
                    return;
                }
            }
        }
        if (b.v.z < -1.5f) {  // falling onto floor that has no slab: one at once
            const Hit h = rayC(at + v3(0, 0, .3f), at - v3(0, 0, std::max(b.ragdoll ? 1.8f : .8f, -b.v.z * cfg.delay * 2)), FRONT);
            if (h.any && h.n.z > .35f && coverOf(h.at, h.n, K_FLOOR, 0.f, .1f, soft_[bi]) < 0) {
                Req r{K_FLOOR, h.at, h.n, flatOf(b.v), h.at.z, 0, h.face, uint8_t(bi), true};
                Slab s;
                if (plan(r, &s) && (tie(&s, r.p, unit(r.n)), put(s, now, sink, nullptr, 0, true))) {
                    ++st.catches;
                    if (h.at.z > at.z + .06f) {  // already a little under that floor: a slab there would come up inside the body and could throw it. On top instead
                        fix->put = true, fix->at = h.at + v3(0, 0, lift);
                        pv.has = true, pv.at = fix->at;
                        return;
                    }
                }
            }
        }
        if (at.z < f->lowest - 2.5f && pv.safe && !b.thing) {  // under the whole map: back where it last stood. (A thing: look(), which puts it to rest there; with its speed it went over the edge again and again)
            fix->put = true, fix->at = pv.safeAt + v3(0, 0, .05f);
            ++st.putBacks;
            pv.at = fix->at;
            return;
        }
        if (fabsf(b.v.z) < 1.5f && !b.ragdoll) {  // a safe point: where feet stood on a slab of ours
            const Hit h = rayC(at + v3(0, 0, .3f), at - v3(0, 0, .3f), FRONT);
            if (h.any && h.n.z > .35f && coverOf(h.at, h.n, K_FLOOR, 0.f, .1f) >= 0) pv.safe = true, pv.safeAt = h.at;
        }
        pv.has = true, pv.at = at;
    }
};

// ---- Made things on the floor (walk.h): a moving one is a body (the nearest kMostBodies - 1 of them); one that settled on the map is frozen there
// ("resting") and needs no slab. Nothing of it is saved or sent ----
constexpr float kStillSpeed = .1f, kStillFor = .5f, kRestGap = .15f, kThingsWithin = 40.f;
struct Rest { bool has = false, resting = false, safe = false; float still = 0; V last, restAt, mid, safeAt; };  // mid: its middle at the last look; safeAt: the last floor it was over
inline bool groundUnder(const Floor& f, V p, float up, float down, V* at) {  // the map's walkable surface under p, from `up` over it to `down` under it
    const Hit h = ray(f, p + v3(0, 0, up), p - v3(0, 0, down), FRONT);
    if (!h.any || h.n.z <= .35f) return false;
    *at = h.at;
    return true;
}
// Where you come down when you arrive over p: 1: a floor from `up` over it to `drop` under it; 2: the first one further down (you left the last map in the
// air, or in a shaft); 3: the nearest one in a ring round it (it is inside a wall, or past an edge); 0: none
inline int landing(const Floor& f, V p, float up, float drop, V* to) {
    if (groundUnder(f, p, up, drop, to)) return 1;
    if (groundUnder(f, p, up, 60.f, to)) return 2;
    for (const float r : {.6f, 1.2f, 2.5f, 5.f}) {
        bool any = false;
        for (int i = 0; i < 12; ++i) {
            const float a = i * .5235988f;
            V g;
            if (groundUnder(f, p + v3(r * cosf(a), r * sinf(a), 0), up, r < 2 ? 6.f : 60.f, &g) && (!any || fabsf(g.z - p.z) < fabsf(to->z - p.z))) *to = g, any = true;
        }
        if (any) return 3;
    }
    return 0;
}
inline bool spawnSpot(const Floor& f, V bottom, V* to) { return groundUnder(f, bottom, 1.5f, 40.f, to); }  // a new thing: on the map under where it was made
enum RestDo { R_NONE, R_FREEZE, R_PUT };  // R_FREEZE: frozen where it is; R_PUT: set on *to (the map's surface it fell through) and frozen
// One look at a made thing that isn't resting. bottom: the middle of its bottom; fixed: a slab's catch put it back this frame
inline RestDo look(const Floor& f, Rest& r, V bottom, V v, float dt, bool fixed, V* to, float half = .05f, bool onPart = false) {  // half: its middle over its bottom; onPart: it stands on a moving part, never frozen there
    if (r.resting) return R_NONE;
    RestDo out = R_NONE;
    const V mid = bottom + v3(0, 0, half);
    if (r.has && !fixed && mid.z < r.mid.z - .02f) {  // its middle went through the map's floor since the last look (no slab under it): back on top
        const Hit h = ray(f, r.mid, mid, FRONT);
        if (h.any && h.n.z > .35f) *to = h.at, out = R_PUT;
    }
    if (out == R_NONE && mid.z < f.lowest - 2.5f && r.safe) *to = r.safeAt, out = R_PUT;  // under the whole map: back on the last floor it was over
    V g;
    if (out == R_NONE && groundUnder(f, mid, 0, half + 1.f, &g)) r.safe = true, r.safeAt = g;
    if (out == R_NONE) {
        r.still = len(v) < kStillSpeed ? r.still + dt : 0;
        if (!onPart && r.still >= kStillFor && groundUnder(f, bottom, .3f, .3f, &g) && fabsf(g.z - bottom.z) <= kRestGap) out = R_FREEZE, *to = bottom;
    }
    if (out != R_NONE) r.resting = true, r.still = 0, r.restAt = *to;
    r.has = true, r.last = out == R_NONE ? bottom : *to, r.mid = r.last + v3(0, 0, half);
    return out;
}
// A resting thing: still resting, or let go (held by a gun or a tool, or moved off its spot by anything). Let go: it may be a body again
inline bool keepsResting(Rest& r, V bottom, bool held) {
    if (!r.resting) return false;
    if (!held && len(bottom - r.restAt) <= .05f) return true;
    r.resting = false, r.still = 0, r.has = false, r.last = bottom;
    return false;
}
// Which made things are bodies: the nearest `most` that may be, within kThingsWithin of `from`. out: their indices, nearest first
inline int nearestThings(const V* at, const bool* may, int n, V from, int most, int* out) {
    int k = 0;
    for (int i = 0; i < n; ++i) {
        if (!may[i] || len(at[i] - from) > kThingsWithin) continue;
        int j = k < most ? k++ : most;
        if (j == most && len(at[i] - from) >= len(at[out[most - 1]] - from)) continue;
        if (j == most) j = most - 1;
        while (j > 0 && len(at[out[j - 1]] - from) > len(at[i] - from)) out[j] = out[j - 1], --j;
        out[j] = i;
    }
    return k;
}

// ---- Friends: what goes on the wire (name and checksum, nothing else of the map) ----
struct Visit { bool on = false; std::string name; uint32_t crc = 0; };
inline std::vector<uint8_t> putVisit(const Visit& v, uint32_t id) {
    std::vector<uint8_t> b;
    b.push_back(v.on ? 1 : 0);
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(id >> (8 * i)));
    const size_t n = std::min<size_t>(v.name.size(), 63);
    b.push_back(uint8_t(n));
    b.insert(b.end(), v.name.begin(), v.name.begin() + long(n));
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v.crc >> (8 * i)));
    return b;
}
inline bool getVisit(const uint8_t* p, size_t n, Visit* v, uint32_t* id) {
    if (n < 10 || p[0] > 1 || p[5] > 63 || n != size_t(10) + p[5]) return false;
    *id = uint32_t(p[1]) | uint32_t(p[2]) << 8 | uint32_t(p[3]) << 16 | uint32_t(p[4]) << 24;
    v->on = p[0] != 0;
    v->name.assign(reinterpret_cast<const char*>(p + 6), p[5]);
    char buf[64] = {};
    memcpy(buf, v->name.data(), v->name.size());
    if (v->on && !plainName(buf, 64, true)) return false;
    const uint8_t* c = p + 6 + p[5];
    v->crc = uint32_t(c[0]) | uint32_t(c[1]) << 8 | uint32_t(c[2]) << 16 | uint32_t(c[3]) << 24;
    return true;
}
}  // namespace mcore
