// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// lamphide.h: a place for the body of a map's lamp where nobody on the map can see it. No game calls. Included by sandbox.cpp before menu.h (maplights.h uses
// it) and by test\lamphide.cpp.
//
// The game's lamp is a bulb socket with a light in it; maplights.h can put the socket somewhere else and leave its light where the map has it. This file reads
// what is drawn of the map (the solid triangles of its .glb: no see-through ones, and no moving parts, so a door counts as open) and where a player can be (the
// walkable faces of its .rfloor, as far as you can get from the map's starts and its lit rooms), on a thread of its own. For each light, from near to far:
//   CLOSED  every line out of the socket meets the BACK of a face first: it is inside a wall, over a ceiling, under a floor.
//   UNSEEN  open to something, but no line to it from anywhere a player's eyes can be.
//   NONE    neither within kFarUnseen: the place that the fewest see.
// Eyes are over every floor you can walk, jump or drop to, standing and jumping; and (noclip) in the air and on the roofs you can fly to. A place that only
// somebody who flies can see is taken when no other is near. Both kinds are looked at from the eyes round them. Without the .glb the .rfloor's own faces
// have to do (it has walls that aren't drawn), without the .rfloor the drawn floors.
#pragma once
#include <cmath>
#include "mapjson.h"
#include "mounted_core.h"
#include <stdio.h>
#include <atomic>
#include <functional>
#include <unordered_map>

namespace lhide {
using mcore::V;
using mcore::v3;
constexpr float kFarClosed = 8, kFarUnseen = 30, kSight = 62;  // metres; the socket itself is drawn to 60
constexpr uint64_t kEnough = 3000000;  // rays for one light, once it has a place that nobody on foot can see
constexpr size_t kMostDrawn = 3000000;  // triangles
constexpr size_t kMostAccessor = 64u << 20;  // bytes one accessor may ask for
const V kLo = v3(-.08f, -.08f, -.17f), kHi = v3(.08f, .08f, .01f);  // the socket with its bulb, round its own middle
constexpr float kMore = .05f;  // and so much more all round, as the eyes are only a sample
enum Kind { NOT_YET, CLOSED, UNSEEN, NONE };
struct Spot { Kind kind = NOT_YET; V at, near_; bool nearOk = false; };  // at: where the socket goes; near_: the nearest hidden place of any kind (for a lamp that takes its light along)
enum Who { FLIES, CLIMBS, WALKS };  // who can be there: only somebody who flies, one who climbs as high as the game lets you, one who only walks and jumps
struct Eye { V at; uint8_t walks; uint8_t level; uint32_t stand; };  // level 0: one in every few metres, 1: more, 2: all; the far ones needn't be asked so closely

struct Map {
    mcore::Floor f;          // the faces that hide
    bool twoSided = false;   // they are the drawn ones: Vodka draws both sides
    std::vector<Eye> eyes;   // walks: a Who, of one who came there on foot
    std::vector<V> stands;   // the floors under them
    float apart = 1, near_ = 40;  // near_: so far away every one of them is asked, for a place that is to be taken
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells;  // the eyes by 16 m columns
    std::vector<uint32_t> hot;                                  // the eyes that saw the last tries: asked first
    uint64_t rays = 0;
    bool all = false;        // ask every eye, whatever its distance (the test's judge)
    const std::atomic<bool>* stop = nullptr;
    bool stopped() const { return stop && stop->load(std::memory_order_relaxed); }
};
inline uint64_t cellOf(float x, float y) { return uint64_t(uint32_t(int(floorf(x / 16)))) << 32 | uint32_t(int(floorf(y / 16))); }

inline bool cuts(Map& m, V from, V to) {  // does a face stand between? As mcore::ray, but the first hit will do
    ++m.rays;
    const mcore::Floor& f = m.f;
    if (f.nodes.empty()) return false;
    const V dir = to - from;
    const float o[3] = {from.x, from.y, from.z}, d[3] = {dir.x, dir.y, dir.z};
    float inv[3];
    for (int k = 0; k < 3; ++k) inv[k] = fabsf(d[k]) > 1e-12f ? 1 / d[k] : 1e30f;
    uint32_t stack[96];
    int sp = 0;
    stack[sp++] = 0;
    while (sp > 0) {
        const uint32_t at = stack[--sp];
        const mcore::Node& nd = f.nodes[at];
        float t0 = 0, t1 = 1;
        bool miss = false;
        for (int k = 0; k < 3 && !miss; ++k) {
            if (inv[k] >= 1e29f) { miss = o[k] < nd.lo[k] || o[k] > nd.hi[k]; continue; }
            float a = (nd.lo[k] - o[k]) * inv[k], b = (nd.hi[k] - o[k]) * inv[k];
            if (a > b) std::swap(a, b);
            t0 = std::max(t0, a), t1 = std::min(t1, b);
            miss = t0 > t1;
        }
        if (miss) continue;
        if (!nd.count) {
            if (sp + 2 <= 96) stack[sp++] = nd.start, stack[sp++] = at + 1;
            continue;
        }
        for (uint32_t i = nd.start; i < nd.start + nd.count; ++i) {
            const mcore::Tri& t = f.tris[i];
            if (!m.twoSided && dot(dir, f.faces[t.face].n) >= 0) continue;
            const V p = cross(dir, t.e2);
            const float det = dot(t.e1, p);
            if (fabsf(det) < 1e-12f) continue;
            const float k = 1 / det;
            const V s = from - t.a;
            const float u = dot(s, p) * k;
            if (u < 0 || u > 1) continue;
            const V q = cross(s, t.e1);
            const float v = dot(dir, q) * k;
            if (v < 0 || u + v > 1) continue;
            const float tt = dot(t.e2, q) * k;
            if (tt >= 0 && tt < 1) return true;
        }
    }
    return false;
}

inline void addEyes(Map& m, const mcore::Floor& shell, const std::vector<mcore::Tri>& walk, float shift, float least) {  // where a player's eyes can be, `least` or more apart. shift: other ones
    float area = 0;
    for (const mcore::Tri& t : walk) area += len(cross(t.e1, t.e2)) / 2;
    const float wide = std::max(1.f, sqrtf(area / 40000)), step = least * std::max(1.f, wide / 2);  // a big map: farther apart, and only half as many are asked from afar
    m.apart = step, m.near_ = wide > 1 ? 40 * step / (least * wide) : 40;
    std::unordered_map<uint64_t, bool> had, some;
    const auto key = [&](V p, float s) { return uint64_t(uint32_t(int(floorf(p.x / s + shift))) & 0x1FFFFF) << 43 | uint64_t(uint32_t(int(floorf(p.y / s + shift))) & 0x1FFFFF) << 22 | (uint32_t(int(floorf(p.z / .8f))) & 0x1FFFFF) << 1; };
    const auto stand = [&](V p) {
        if (had.count(key(p, step))) return;
        const mcore::Hit up = mcore::ray(shell, p + v3(0, 0, .05f), p + v3(0, 0, 60), mcore::BOTH);
        ++m.rays;
        const float room = up.any ? up.t * 59.95f : 60;
        if (room < .8f) return;
        had.emplace(key(p, step), true);
        const bool far_ = had.emplace(key(p, least * wide * 5) | 1, true).second;  // one in many: flying too
        const uint8_t level = far_ ? 0 : some.emplace(key(p, least * wide * 2.4f), true).second ? 1 : 2;
        m.stands.push_back(p);
        for (const float h : {.7f, 1.7f, 2.6f, 5.f, 9.f, 15.f}) {
            if (h > room - .1f || (h > 3 && !far_)) break;
            m.cells[cellOf(p.x, p.y)].push_back(uint32_t(m.eyes.size()));
            m.eyes.push_back({p + v3(0, 0, h), h < 3, level, uint32_t(m.stands.size() - 1)});
        }
    };
    for (const mcore::Tri& t : walk) {
        if (m.stopped()) return;
        const float a = len(t.e1), b = len(t.e2), c = len(t.e2 - t.e1);
        const int n = std::max(1, std::min(400, int(std::max(a, std::max(b, c)) / (step * .7f)) + 1));
        for (int i = 0; i < n; ++i)
            for (int k = 0; k < n - i; ++k) stand(t.a + t.e1 * ((i + 1 / 3.f) / n) + t.e2 * ((k + 1 / 3.f) / n));
    }
}
// Who came on foot: from the floors round the map's starts and under its lights, on over floors next to each other, `up` metres up at most, down any drop you live.
inline std::vector<char> onFoot(Map& m, const mcore::Floor& shell, const std::vector<V>& starts, const std::vector<V>& lights, float up) {
    const float reach = std::max(1.5f, m.apart * 1.9f);
    std::unordered_map<uint64_t, std::vector<uint32_t>> left;
    const auto cell = [&](float x, float y) { return uint64_t(uint32_t(int(floorf(x / reach)))) << 32 | uint32_t(int(floorf(y / reach))); };
    for (uint32_t i = 0; i < m.stands.size(); ++i) left[cell(m.stands[i].x, m.stands[i].y)].push_back(i);
    std::vector<char> in(m.stands.size(), 0);
    std::vector<uint32_t> from;
    const auto clear = [&](V a, V b) { ++m.rays; return !mcore::ray(shell, a, b, mcore::BOTH).any; };
    const auto around = [&](V p, const auto& may) {
        for (int x = -1; x < 2; ++x)
            for (int y = -1; y < 2; ++y) {
                const auto c = left.find(cell(p.x + float(x) * reach, p.y + float(y) * reach));
                if (c == left.end()) continue;
                std::vector<uint32_t>& v = c->second;
                for (size_t k = 0; k < v.size();) {
                    if (!may(m.stands[v[k]])) { ++k; continue; }
                    in[v[k]] = 1, from.push_back(v[k]), v[k] = v.back(), v.pop_back();
                }
            }
    };
    for (const V& s : starts) around(s, [&](V q) { return fabsf(q.z - s.z) < 2.5f && len(mcore::flatOf(q - s)) < 1.5f; });
    for (const V& s : lights) around(s, [&](V q) { return q.z < s.z && q.z > s.z - 12 && len(mcore::flatOf(q - s)) < 2.5f && (clear(s, q + v3(0, 0, .5f)) || clear(s - v3(0, 0, .5f), q + v3(0, 0, .5f))); });
    while (!from.empty()) {
        if (m.stopped()) break;
        const V p = m.stands[from.back()];
        from.pop_back();
        around(p, [&](V q) {
            if (len(mcore::flatOf(q - p)) > reach || q.z > p.z + up || q.z < p.z - 12) return false;
            const float h = std::max(p.z, q.z) + .9f;
            const V a = v3(p.x, p.y, h), b = v3(q.x, q.y, h);
            return clear(p + v3(0, 0, .2f), a) && clear(a, b) && clear(b, q + v3(0, 0, .2f));
        });
    }
    return in;
}
// Only the eyes in rooms you can get to: from the seeds (the map's starts, and its lights: whatever is lit is a room) on through the air, a few metres at a
// time. The rest are on the outside of the map's shell or inside it. shell: all its faces, the clip walls too (glass lets you on: it may be broken).
inline void onlyReached(Map& m, const mcore::Floor& shell, const std::vector<V>& starts, const std::vector<V>& lights) {
    const std::vector<char> climbs = onFoot(m, shell, starts, lights, 2.4f), walks = onFoot(m, shell, starts, lights, 1.4f);
    std::vector<V> seeds = starts;
    seeds.insert(seeds.end(), lights.begin(), lights.end());
    constexpr float kCell = 4;
    std::unordered_map<uint64_t, std::vector<uint32_t>> left;
    const auto cell = [&](int x, int y) { return uint64_t(uint32_t(x)) << 32 | uint32_t(y); };
    const auto of = [&](float a) { return int(floorf(a / kCell)); };
    for (uint32_t i = 0; i < m.eyes.size(); ++i) left[cell(of(m.eyes[i].at.x), of(m.eyes[i].at.y))].push_back(i);
    std::vector<char> in(m.eyes.size(), 0);
    std::vector<V> from = seeds;
    while (!from.empty()) {
        if (m.stopped()) return;
        const V p = from.back();
        from.pop_back();
        for (int x = of(p.x) - 1; x <= of(p.x) + 1; ++x)
            for (int y = of(p.y) - 1; y <= of(p.y) + 1; ++y) {
                const auto c = left.find(cell(x, y));
                if (c == left.end()) continue;
                std::vector<uint32_t>& v = c->second;
                for (size_t k = 0; k < v.size();) {
                    const V q = m.eyes[v[k]].at;
                    if (fabsf(q.x - p.x) > kCell || fabsf(q.y - p.y) > kCell || fabsf(q.z - p.z) > 12 || (++m.rays, mcore::ray(shell, p, q, mcore::BOTH).any)) { ++k; continue; }
                    in[v[k]] = 1, from.push_back(q), v[k] = v.back(), v.pop_back();
                }
            }
    }
    std::vector<Eye> keep;
    m.cells.clear();
    for (size_t i = 0; i < m.eyes.size(); ++i) if ((m.eyes[i].walks = !m.eyes[i].walks ? FLIES : walks[m.eyes[i].stand] ? WALKS : climbs[m.eyes[i].stand] ? CLIMBS : FLIES)) in[i] = 1;
    for (size_t i = 0; i < m.eyes.size(); ++i) if (in[i]) m.cells[cellOf(m.eyes[i].at.x, m.eyes[i].at.y)].push_back(uint32_t(keep.size())), keep.push_back(m.eyes[i]);
    m.eyes.swap(keep);
}
// The solid triangles of a .glb as it is drawn, in the map's frame: glTF (x, y, z) -> (-x, z, y). Null: good
inline const char* drawn(FILE* file, mcore::Floor* to, const std::atomic<bool>* stop = nullptr) {
    uint32_t head[5];
    if (!file || fread(head, 4, 5, file) != 5 || head[0] != 0x46546C67 || head[4] != 0x4E4F534A || head[3] > 64u << 20) return "no .glb";
    std::string text(head[3], ' ');
    uint32_t bin[2];
    if (fread(&text[0], 1, text.size(), file) != text.size() || fread(bin, 4, 2, file) != 2) return "its .glb is cut short";
    const long long start = 20ll + head[3] + 8;
    _fseeki64(file, 0, SEEK_END);
    const long long fileEnd = _ftelli64(file);
    if (bin[1] != 0x004E4942 || start > fileEnd || (long long)bin[0] > fileEnd - start) return "its .glb is cut short";
    const long long binEnd = start + (long long)bin[0];
    mjson::Value j;
    while (!text.empty() && (text.back() == ' ' || !text.back())) text.pop_back();
    if (!mjson::parse(text, &j)) return "its .glb isn't good JSON";
    std::string().swap(text);
    const auto list = [&](const char* k) { const mjson::Value* v = j.get(k); static const std::vector<mjson::Value> none; return v ? &v->arr : &none; };
    const std::vector<mjson::Value>&nodes = *list("nodes"), &meshes = *list("meshes"), &accs = *list("accessors"), &views = *list("bufferViews"), &mats = *list("materials"), &scenes = *list("scenes");
    const auto raw = [&](int i, int type, int parts, std::vector<uint8_t>* d, size_t* n, int size) {  // an accessor's numbers, packed as our converter writes them
        if (i < 0 || size_t(i) >= accs.size()) return false;
        const mjson::Value& a = accs[size_t(i)];
        const int v = a.i("bufferView", -1), count = a.i("count");
        if (a.i("componentType") != type || v < 0 || size_t(v) >= views.size() || count <= 0 || count > 20000000) return false;
        const int stride = views[size_t(v)].i("byteStride", size * parts);
        if (stride != size * parts || views[size_t(v)].i("buffer") != 0) return false;
        const auto off = [](const mjson::Value& x, const char* k) -> long long {
            const mjson::Value* p = x.get(k);
            if (!p) return 0;
            if (!p->is(mjson::NUM) || p->num < 0 || p->num > 2000000000.0 || p->num != double(long long(p->num))) return -1;
            return (long long)p->num;
        };
        const long long vo = off(views[size_t(v)], "byteOffset"), vl = off(views[size_t(v)], "byteLength"), ao = off(a, "byteOffset");
        if (vo < 0 || vl < 0 || ao < 0) return false;
        const size_t elem = size_t(size * parts);
        if (elem && size_t(count) > kMostAccessor / elem) return false;
        const size_t bytes = size_t(count) * elem;
        if (vo > binEnd - start || vl > binEnd - start - vo || ao > vl || (long long)bytes > vl - ao || (long long)bytes > binEnd - start - vo - ao) return false;
        *n = size_t(count);
        d->resize(bytes);
        return _fseeki64(file, start + vo + ao, SEEK_SET) == 0 && fread(d->data(), 1, d->size(), file) == d->size();
    };
    struct M { float r[3][3], t[3]; };
    const auto by = [](const M& a, const M& b) {
        M o;
        for (int i = 0; i < 3; ++i) {
            for (int k = 0; k < 3; ++k) o.r[i][k] = a.r[i][0] * b.r[0][k] + a.r[i][1] * b.r[1][k] + a.r[i][2] * b.r[2][k];
            o.t[i] = a.r[i][0] * b.t[0] + a.r[i][1] * b.t[1] + a.r[i][2] * b.t[2] + a.t[i];
        }
        return o;
    };
    const auto own = [](const mjson::Value& n) {
        M m = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, 0, 0}};
        const auto num = [&](const char* k, size_t c, float* v) { const mjson::Value* a = n.get(k); if (!a || a->arr.size() != c) return false; for (size_t i = 0; i < c; ++i) v[i] = float(a->arr[i].num); return true; };
        float v[16], q[4], s[3];
        if (num("matrix", 16, v)) {
            for (int i = 0; i < 3; ++i) { for (int k = 0; k < 3; ++k) m.r[i][k] = v[k * 4 + i]; m.t[i] = v[12 + i]; }
            return m;
        }
        if (num("rotation", 4, q)) {
            const float x = q[0], y = q[1], z = q[2], w = q[3], r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)}, {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
            memcpy(m.r, r, sizeof r);
        }
        if (num("scale", 3, s)) for (int i = 0; i < 3; ++i) for (int k = 0; k < 3; ++k) m.r[i][k] *= s[k];
        num("translation", 3, m.t);
        return m;
    };
    struct Job { int node, deep; M m; };
    std::vector<Job> todo;
    const M same = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {0, 0, 0}};
    const int scene = j.i("scene");
    if (scene >= 0 && size_t(scene) < scenes.size()) if (const mjson::Value* n = scenes[size_t(scene)].get("nodes")) for (const mjson::Value& v : n->arr) todo.push_back({int(v.num), 0, same});
    std::vector<uint8_t> pos, idx;
    while (!todo.empty()) {
        if (stop && stop->load()) return "stopped";
        const Job k = todo.back();
        todo.pop_back();
        if (k.node < 0 || size_t(k.node) >= nodes.size() || k.deep > 32) continue;
        const mjson::Value& n = nodes[size_t(k.node)];
        if (!n.s("name").compare(0, 5, "part:")) continue;
        const M m = by(k.m, own(n));
        if (const mjson::Value* c = n.get("children")) for (const mjson::Value& v : c->arr) todo.push_back({int(v.num), k.deep + 1, m});
        const int mesh = n.i("mesh", -1);
        if (mesh < 0 || size_t(mesh) >= meshes.size()) continue;
        const mjson::Value* prims = meshes[size_t(mesh)].get("primitives");
        if (prims) for (const mjson::Value& p : prims->arr) {
            const int mat = p.i("material", -1);
            if (mat >= 0 && size_t(mat) < mats.size()) {
                const std::string way = mats[size_t(mat)].s("alphaMode");
                const mjson::Value* x = mats[size_t(mat)].get("extras");
                if ((!way.empty() && way != "OPAQUE") || (x && x->i("additive"))) continue;
            }
            const mjson::Value* at = p.get("attributes");
            size_t np = 0, ni = 0;
            if (!at || p.i("mode", 4) != 4 || !raw(at->i("POSITION", -1), 5126, 3, &pos, &np, 4)) continue;
            const int ia = p.i("indices", -1), wide = ia >= 0 && size_t(ia) < accs.size() && accs[size_t(ia)].i("componentType") == 5125 ? 4 : 2;
            if (!raw(ia, wide == 4 ? 5125 : 5123, 1, &idx, &ni, wide)) continue;
            std::vector<V> v(np);
            for (size_t i = 0; i < np; ++i) {
                float q[3], w[3];
                memcpy(q, &pos[i * 12], 12);
                for (int c = 0; c < 3; ++c) w[c] = m.r[c][0] * q[0] + m.r[c][1] * q[1] + m.r[c][2] * q[2] + m.t[c];
                v[i] = v3(-w[0], w[2], w[1]);
            }
            for (size_t i = 0; i + 2 < ni; i += 3) {
                uint32_t c[3] = {};
                for (int e = 0; e < 3; ++e) memcpy(&c[e], &idx[(i + size_t(e)) * size_t(wide)], size_t(wide));
                if (c[0] >= np || c[1] >= np || c[2] >= np || !mcore::fin(v[c[0]]) || !mcore::fin(v[c[1]]) || !mcore::fin(v[c[2]])) continue;
                mcore::Tri t;
                t.a = v[c[0]], t.e1 = v[c[1]] - t.a, t.e2 = v[c[2]] - t.a, t.face = uint32_t(to->faces.size());
                const V across = cross(t.e1, t.e2);
                if (len(across) < 1e-8f) continue;
                if (to->tris.size() >= kMostDrawn) return "its .glb has too many triangles";
                mcore::Face f;
                f.n = unit(across), f.d = dot(f.n, t.a);
                to->faces.push_back(f), to->tris.push_back(t);
            }
        }
    }
    return to->tris.empty() ? "nothing solid in its .glb" : nullptr;
}
// ready: called as soon as guess() can be asked, long before the eyes are there.
// From the .rfloor's bytes (none: n 0), the .glb (or null) and the map's lights. Null: good. told: what wasn't there. judge: other eyes (the test's)
inline const char* begin(Map& m, const uint8_t* d, size_t n, FILE* glb, const std::vector<V>& lights, std::string* told = nullptr, bool judge = false, const std::function<void()>& ready = {}) {
    mcore::Floor floor, shell;
    const char* const noFloor = mcore::parse(d, n, &floor);
    if (!noFloor) mcore::toDrawFrame(&floor);
    const char* const noGlb = drawn(glb, &m.f, m.stop);
    if (m.stopped()) return "stopped";
    m.twoSided = !noGlb;
    if (told) *told = std::string(noFloor ? noFloor : "") + (noFloor && noGlb ? "; " : "") + (noGlb ? noGlb : "");
    if (noFloor && noGlb) return "neither its .rfloor nor its .glb can be read";
    if (noGlb) {
        m.f = mcore::Floor{};
        m.f.faces = floor.faces;
        for (const mcore::Tri& t : floor.tris) if (!(t.flags & (mcore::F_CLIP | mcore::F_SEE))) m.f.tris.push_back(t);
        if (m.f.tris.empty()) return "nothing in its .rfloor is drawn";
    }
    std::vector<mcore::Tri> walk;
    const auto eyes = [&](const mcore::Floor& f) {  // two grids, one between the other: a small spot is on one of them
        if (judge) return addEyes(m, f, walk, .3f, 1);
        addEyes(m, f, walk, 0, .8f), addEyes(m, f, walk, .5f, .8f);
    };
    if (noFloor) {
        for (const mcore::Tri& t : m.f.tris) if (m.f.faces[t.face].n.z > .7f) walk.push_back(t);
        mcore::build(&m.f);
        if (ready) ready();
        eyes(m.f);
        onlyReached(m, m.f, {}, lights);
        return nullptr;
    }
    mcore::build(&m.f);
    if (ready) ready();
    shell.faces = floor.faces;
    for (const mcore::Tri& t : floor.tris) {
        if (t.flags & mcore::F_WALK) walk.push_back(t);
        if (!(t.flags & mcore::F_SEE)) shell.tris.push_back(t);
    }
    if (shell.tris.empty()) return "its .rfloor is all glass";
    mcore::build(&shell);
    eyes(shell);
    std::vector<V> starts;
    for (const mcore::Spawn& s : floor.spawns) starts.push_back(s.at + v3(0, 0, 1));
    onlyReached(m, shell, starts, lights);
    return nullptr;
}
constexpr int kPoints = 23;
inline void corners(const Map& m, V at, V to[kPoints]) {  // its middle, its corners with kMore round it; and its sides' middles and own corners: one half behind a pipe has its far corners out of sight
    const float e = m.all ? 0 : kMore;
    const V mid = at + (kLo + kHi) * .5f, half = (kHi - kLo) * .5f;
    for (int k = 0; k < 6; ++k) to[9 + k] = mid + v3(k == 0 ? half.x : k == 1 ? -half.x : 0, k == 2 ? half.y : k == 3 ? -half.y : 0, k == 4 ? half.z : k == 5 ? -half.z : 0);
    for (int k = 0; k < 8; ++k) to[15 + k] = at + v3(k & 1 ? kHi.x : kLo.x, k & 2 ? kHi.y : kLo.y, k & 4 ? kHi.z : kLo.z);
    to[0] = at + (kLo + kHi) * .5f;
    for (int k = 0; k < 8; ++k) to[k + 1] = at + v3(k & 1 ? kHi.x + e : kLo.x - e, k & 2 ? kHi.y + e : kLo.y - e, k & 4 ? kHi.z + e : kLo.z - e);
}
inline bool sees(Map& m, V eye, const V to[kPoints], int points = kPoints) {
    for (int k = 0; k < points; ++k) if (!cuts(m, eye, to[k])) return true;
    return false;
}
inline bool seen(Map& m, V at, float sight = kSight, Who least = FLIES, bool every = false) {  // least: whose eyes count; every: ask all eyes, whatever their distance
    V to[kPoints];
    corners(m, at, to);
    const auto asks = [&](uint32_t i) {
        const Eye& e = m.eyes[i];
        const float d = len(e.at - at);
        return e.walks >= least && d < sight && (every || m.all || d < (e.level == 0 ? sight : e.level == 1 ? 32 : 14)) && sees(m, e.at, to, m.all || d < 20 ? kPoints : every ? 9 : 4);
    };
    for (size_t k = 0; k < m.hot.size(); ++k) if (asks(m.hot[k])) { std::swap(m.hot[k], m.hot[k / 2]); return true; }
    const int cx = int(floorf(at.x / 16)), cy = int(floorf(at.y / 16)), most = int(sight / 16) + 1;
    for (int r = 0; r <= most; ++r)  // the near ones first
        for (int x = -r; x <= r; ++x)
            for (int y = -r; y <= r; ++y) {
                if (std::max(abs(x), abs(y)) != r) continue;
                const auto c = m.cells.find(uint64_t(uint32_t(cx + x)) << 32 | uint32_t(cy + y));
                if (c == m.cells.end()) continue;
                if (m.stopped()) return true;
                for (const uint32_t i : c->second)
                    if (asks(i)) {
                        if (m.hot.size() >= 24) m.hot.pop_back();
                        m.hot.insert(m.hot.begin(), i);
                        return true;
                    }
            }
    return false;
}
inline const std::vector<V>& ball() {  // 128 directions, evenly
    static const std::vector<V> all = [] {
        std::vector<V> v;
        for (int i = 0; i < 128; ++i) { const float z = 1 - (2 * i + 1) / 128.f, r = sqrtf(1 - z * z), a = i * 2.39996f; v.push_back(v3(r * cosf(a), r * sinf(a), z)); }
        return v;
    }();
    return all;
}
inline bool closed(Map& m, V at) {
    V to[kPoints];
    corners(m, at, to);
    const std::vector<V>& w = ball();
    const auto open = [&](V p, V q) { const mcore::Hit h = mcore::ray(m.f, p, p + q * 80, mcore::BOTH); ++m.rays; return h.any && dot(h.n, q) < 0; };
    for (size_t i = 0; i < w.size(); ++i) if (open(to[0], w[i])) return false;
    for (int k = 1; k < 9; ++k)
        for (size_t i = size_t(k); i < w.size(); i += 4) if (open(to[k], w[i])) return false;
    return !seen(m, at) && !seen(m, at, m.near_, CLIMBS, true);
}
inline const std::vector<V>& ways() {  // 26 directions: the sides, edges and corners of a cube
    static const std::vector<V> way = [] {
        std::vector<V> v;
        for (int x = -1; x < 2; ++x) for (int y = -1; y < 2; ++y) for (int z = -1; z < 2; ++z) if (x || y || z) v.push_back(unit(v3(float(x), float(y), float(z))));
        return v;
    }();
    return way;
}
// Until find() has been there: behind the nearest face round the light, the one behind which the fewest places in its own room see it. Needs no eyes, takes milliseconds
inline V guess(Map& m, V light) {
    const V up = v3(0, 0, .13f);
    std::vector<V> room;
    for (const V& q : ball()) {
        const mcore::Hit h = mcore::ray(m.f, light, light + q * 25, mcore::BOTH);
        ++m.rays;
        const float far_ = h.any ? h.t * 25 : 25;
        for (const float k : {.35f, .65f, .92f}) if (far_ * k > .5f) room.push_back(light + q * (far_ * k));
    }
    std::vector<std::pair<float, V>> tries;
    for (const V& q : ways()) {
        const mcore::Hit h = mcore::ray(m.f, light, light + q * 10, mcore::BOTH);
        ++m.rays;
        if (h.any) for (const float in : {.3f, .6f, 1.2f}) tries.push_back({h.t * 10 + in, light + q * (h.t * 10 + in) + up});
    }
    std::sort(tries.begin(), tries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    V best = light - v3(0, 0, 20);
    int least = int(room.size()) + 1;
    for (const auto& t : tries) {
        if (m.stopped() || !least) break;
        V to[kPoints];
        corners(m, t.second, to);
        int n = 0;
        for (size_t i = 0; i < room.size() && n < least; ++i) n += sees(m, room[i], to, 9);
        if (n < least) least = n, best = t.second;
    }
    return best;
}
inline Spot find(Map& m, V light) {
    const std::vector<V>& way = ways();
    Spot s;
    const uint64_t before = m.rays;
    const V up = v3(0, 0, .13f);  // the bulb is under the socket: this puts the bulb there
    bool footOk = false;
    V foot;                      // the nearest that only somebody who flies can see
    float footFar = 0;
    for (const float r : {.25f, .35f, .5f, .7f, .9f, 1.2f, 1.6f, 2.f, 2.5f, 3.2f, 4.f, 5.f, 6.5f, kFarClosed, 10.f, 13.f, 16.f, 20.f, 25.f, kFarUnseen}) {
        if (s.nearOk && (r > kFarClosed || r > 2.5f * len(s.near_ - up - light) + 1)) break;  // a closed place is better, but not from far away
        if (footOk && (r > footFar + 3 || m.rays - before > kEnough)) break;
        for (const V& q : way) {
            if (m.stopped()) return s;
            const V at = light + q * r + up;
            if (r > kFarClosed || !closed(m, at)) continue;
            if (!s.nearOk) s.near_ = at, s.nearOk = true;
            return s.kind = CLOSED, s.at = at, s;
        }
        if (!s.nearOk) for (const V& q : way) {
            if (m.stopped()) return s;
            const V at = light + q * r + up;
            if (seen(m, at, kSight + r, CLIMBS) || seen(m, at, m.near_, CLIMBS, true)) continue;  // so much farther away it is drawn (maplights.h)
            if (!footOk) footOk = true, foot = at, footFar = r;
            if (m.rays - before > kEnough) break;  // a big map: good enough
            if (!seen(m, at)) { s.near_ = at, s.nearOk = true; break; }
        }
    }
    if (!s.nearOk && footOk) s.near_ = foot, s.nearOk = true;
    for (const Who who : {CLIMBS, WALKS}) {  // finer; and if there is none, one that only somebody who climbs can see
        for (const float r : {.3f, .4f, .8f, 1.2f, 1.7f, 2.3f, 3.f, 3.6f, 4.5f, 5.5f, 7.f, 9.f, 11.f, 14.f, 18.f, 23.f, 28.f}) {
            if (s.nearOk) break;
            for (const V& q : ball()) {
                if (m.stopped()) return s;
                if (const V at = light + q * r + up; !seen(m, at, kSight + r, who) && !seen(m, at, m.near_, who, true)) { s.near_ = at, s.nearOk = true; break; }
            }
        }
    }
    if (s.nearOk) return s.kind = UNSEEN, s.at = s.near_, s;
    int least = 1 << 30;  // seen from somewhere wherever it is: where the fewest eyes see it, of one in five
    for (const float r : {.25f, .5f, 1.f, 1.7f, 2.5f, 4.f, 6.f, 9.f, 13.f})
        for (const V& q : way) {
            if (m.stopped()) return s;
            const V at = light + q * r + up;
            V to[kPoints];
            corners(m, at, to);
            int n = 0;
            for (size_t i = 0; i < m.eyes.size() && n < least; i += 5) if (m.eyes[i].walks && len(m.eyes[i].at - at) < kSight && sees(m, m.eyes[i].at, to)) ++n;
            if (n < least) least = n, s.at = s.near_ = at;
        }
    return s.kind = NONE, s;
}
}  // namespace lhide
