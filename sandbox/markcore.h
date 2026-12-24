// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// markcore.h: bullet marks on a mounted map without a game call (mapmarks.h: the game's side; test\marks.cpp: the tests). All in the map's frame (metres).
// A shot is a line: trace() finds the first face of the map or of a moving part there. World::f is a floor of only what is seen (onlySeen): invisible faces, the
// sky's shell and grates aren't in it, so one that lies flush on a wall can't take the wall away, nor hold a chip or soot in the air.
// Marks::hit() puts a mark on it, fitted to the edges by four short rays, kept in the rest frame of its part, so that a door takes it along. Fixed numbers:
// the oldest mark goes for a new one. list() says what to draw, each frame, by the mesh files of markart.h.
#pragma once
#include "mounted_core.h"

namespace marks {
using namespace mcore;
enum Kind : uint8_t { PLASTER, METAL, WOOD, GLASS, DIRT, kKinds };
constexpr const char* kKindName[kKinds] = {"plaster", "metal", "wood", "glass", "dirt"};
constexpr float kWide[kKinds] = {.125f, .070f, .105f, .230f, .130f};  // the whole square; the hole itself is about a fifth of it
constexpr float kReach = 300, kScorchWide = 2.6f;
enum Mesh : uint8_t { M_HOLE = 0, M_SCORCH = 10, M_DUST = 19, M_SPARK, M_CHIP, kMeshes = M_CHIP + 2 };  // holes: kind * 2 + which of two; scorch: 9 squares

// ---- What the faces are made of: <map>.rsteps (r10-steps, tools\mapsteps.py), its names in <map>.steps.json ----
struct Surf { Kind kind = PLASTER; bool through = false; int sound = -1; };  // sound: whatever the reader numbers it by
struct Skins {
    std::vector<uint8_t> face;             // by Hit.face
    std::vector<std::pair<int, int>> part;  // part, surface; in order
    std::vector<Surf> surf;
    bool any() const { return !face.empty() && !surf.empty(); }
    const Surf* of(uint32_t f, int p) const {
        int s = -1;
        if (p) { const auto i = std::lower_bound(part.begin(), part.end(), std::make_pair(p, -1)); if (i != part.end() && i->first == p) s = i->second; }
        else if (f < face.size()) s = face[f];
        return s >= 0 && size_t(s) < surf.size() ? &surf[size_t(s)] : nullptr;
    }
};
inline Surf surfOf(const std::string& name, const std::string& k) {  // Source's game material letters; its name where there is none
    Surf s;
    const auto has = [&](const char* t) { return name.find(t) != std::string::npos; };
    const char c = k.empty() ? 0 : k[0];
    s.through = (c == 'G' && (has("grate") || has("chain"))) || name == "default_silent";  // the last: Source's tool textures, nobody sees them (nodraw, the sky)
    if (c == 'M' || c == 'V' || c == 'G' || c == 'P' || (!c && (has("metal") || has("grate")))) s.kind = METAL;
    else if (c == 'W' || (!c && has("wood"))) s.kind = WOOD;
    else if (c == 'Y' || (!c && has("glass"))) s.kind = GLASS;
    else if (c == 'N' || c == 'S' || c == 'J' || c == 'K' || has("dirt") || has("grass") || has("sand") || has("mud") || has("snow") || has("gravel")) s.kind = DIRT;  // D alone says little: plaster, paper and rubber have it too
    return s;
}
inline const char* parseSkins(const uint8_t* d, size_t n, uint32_t floorCrc, uint32_t faces, Skins* s) {  // null: good. Else why not, and s has none
    constexpr size_t kLen = 15;
    s->face.clear(), s->part.clear();
    if (n < kLen + 20 || memcmp(d, "RYKERS STEPS 1\n", kLen)) return "not a RYKERS STEPS 1 file";
    if (crc32(d, n - 4) != rd<uint32_t>(d + n - 4)) return "its checksum is wrong";
    const uint32_t crc = rd<uint32_t>(d + kLen), nf = rd<uint32_t>(d + kLen + 4), np = rd<uint32_t>(d + kLen + 8), nm = rd<uint32_t>(d + kLen + 12);
    if (crc != floorCrc || nf != faces) return "it belongs to another floor file";
    if (nf > kMostTris || np > 4096 || nm > kMostTris || uint64_t(kLen) + 16 + nf + 4ull * np + 4ull * nm + 4 != n) return "its length doesn't fit its counts";
    const uint8_t* p = d + kLen + 16;
    s->face.assign(p, p + nf), p += nf;
    for (uint32_t i = 0; i < np; ++i, p += 4) s->part.push_back({rd<uint16_t>(p), p[2]});
    std::sort(s->part.begin(), s->part.end());
    return nullptr;
}

// ---- Where a shot meets the map ----
inline bool passed(const Surf* k, uint32_t flags) { return (k && k->through) || ((flags & F_SEE) && k && k->kind == METAL); }  // nobody sees that one, or a bullet goes through it
inline void onlySeen(Floor* f, const Skins* skins) {  // after parse() and toDrawFrame(), instead of build(). The faces keep their numbers
    f->tris.erase(std::remove_if(f->tris.begin(), f->tris.end(), [&](const Tri& t) { return (t.flags & F_CLIP) || passed(skins ? skins->of(t.face, 0) : nullptr, t.flags); }), f->tris.end());
    f->nodes.clear();
    if (!f->tris.empty()) build(f);
}
struct World {
    const Floor* f = nullptr;     // onlySeen()
    const Parts* parts = nullptr;
    const Skins* skins = nullptr;
    const std::vector<uint8_t>* unseen = nullptr;  // by part: not drawn now (broken, gone, or never seen)
    bool hides(int part) const { return unseen && size_t(part) < unseen->size() && (*unseen)[size_t(part)]; }
};
inline Hit nearest(const World& w, V a, V b, Cost* cost = nullptr) {
    Hit h = ray(*w.f, a, b, FRONT, cost);
    if (w.parts) for (const auto& p : w.parts->all) {
        if (w.hides(p->id) || (w.skins && passed(w.skins->of(0, p->id), 0))) continue;
        const Hit q = ray(*p, a, b, FRONT, cost);
        if (q.any && (!h.any || q.t < h.t)) h = q;
    }
    return h;
}
struct Strike { bool any = false; V at, n; int part = 0; Kind kind = PLASTER; int sound = -1; };
inline Strike trace(const World& w, V from, V to, Cost* cost = nullptr) {
    Strike s;
    if (!w.f || !fin(from) || !fin(to) || len(to - from) < .01f) return s;
    const Hit h = nearest(w, from, to, cost);
    if (!h.any) return s;
    const Surf* k = w.skins ? w.skins->of(h.face, h.part) : nullptr;
    s.any = true, s.at = h.at, s.n = unit(h.n), s.part = h.part, s.kind = !h.part && (h.flags & F_SEE) ? GLASS : k ? k->kind : PLASTER, s.sound = k ? k->sound : -1;
    return s;
}
// A shot of yours: cam lies on the line you look along, beside your head. The bullet comes from you, not from the camera, so a corner nearer to you takes it; and with
// a wall between you and cam (the camera looks over your shoulder, and the game doesn't know our walls) the line starts at your head. *from: where it came from
inline Strike aimed(const World& w, V cam, V head, V dir, V* from) {
    if (len(cam - head) > .02f && trace(w, head, cam).any) cam = head;
    *from = cam;
    Strike s = trace(w, cam, cam + dir * kReach);
    if (!s.any) return s;
    const V way = s.at - head;
    if (const float l = len(way); l > 1.5f) {
        const Strike s2 = trace(w, head, head + way * ((l - .15f) / l));
        if (s2.any && len(s2.at - head) > 1.2f && len(s2.at - s.at) > .3f) s = s2, *from = head;
    }
    return s;
}

// ---- The marks ----
struct Mark { uint8_t mesh = 0; int part = 0; V at, n, u; float wide = 0; uint32_t no = 0; };  // in its part's rest frame. no: 0 none
struct Chip { V from, to, n, u, spin; float up = 0, wide = 0, fly = 0, born = -1e9f, turn = 0; uint32_t tint = 0, no = 0; uint8_t mesh = M_CHIP; };
struct Puff { V at, go; float born = -1e9f, wide = 0, life = .6f; uint32_t tint = 0, no = 0; uint8_t mesh = M_DUST; };
struct Draw { uint8_t mesh; bool moving; uint32_t key, tint; V x, y, z, at; };
constexpr int kMostMarks = 512, kMostScorch = 6, kMostChips = 60, kMostPuffs = 12;
constexpr float kChipStay = 8, kFar = 70, kFarScorch = 220;

struct Marks {
    int most = 128;           // holes kept
    float size = 1;           // times kWide
    bool chips = true, dust = true;
    int made = 0;             // since the start
    std::vector<Mark> ring = std::vector<Mark>(kMostMarks);
    std::vector<Mark> soot = std::vector<Mark>(size_t(kMostScorch) * 9);
    Chip chip[kMostChips]; Puff puff[kMostPuffs];
    int at = 0, sootAt = 0, chipAt = 0, puffAt = 0;
    uint32_t no = 0, seed = 88172645;

    float dice(float a, float b) { seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5; return a + (b - a) * float(seed & 0xFFFF) / 65535; }
    int count() const { int n = 0; for (const Mark& m : ring) n += m.no != 0; return n; }
    int sooty() const { int n = 0; for (const Mark& m : soot) n += m.no != 0; return n; }
    void clear() { for (Mark& m : ring) m = Mark{}; for (Mark& m : soot) m = Mark{}; for (Chip& c : chip) c = Chip{}; for (Puff& p : puff) p = Puff{}; at = sootAt = chipAt = puffAt = 0; }
    static V side(V n) { return fabsf(n.z) < .9f ? unit(cross(v3(0, 0, 1), n)) : unit(cross(v3(0, 1, 0), n)); }  // level on a wall
    static bool rests(const World& w, const Strike& s, V at, float deep) {  // is that same surface there
        const Hit h = s.part ? (w.parts && w.parts->find(s.part) ? ray(*w.parts->find(s.part), at + s.n * deep, at - s.n * deep) : Hit{}) : ray(*w.f, at + s.n * deep, at - s.n * deep);
        return h.any && dot(h.n, s.n) > .9f;
    }
    // At an edge: moved in from it, at most half its width, then made smaller. false: no room for one
    static bool fit(const World& w, const Strike& s, V u, V* at, float* wide) {
        const V v = cross(s.n, u);
        for (int k = 0; k < 4; ++k) {
            const float r = *wide * .42f;
            V to;
            int gone = 0;
            for (const V& d : {u, u * -1, v, v * -1}) if (!rests(w, s, *at + d * r, .02f)) to = to - d, ++gone;
            if (!gone) return true;
            if (k == 0 && len(to) > .5f) *at = *at + to * (*wide * .3f);
            else *wide *= .62f;
            if (!rests(w, s, *at, .02f)) *at = s.at;
        }
        return *wide > .012f;
    }
    void keep(const World& w, const Strike& s, V at, V u, float wide, uint8_t mesh, Mark* m) {
        *m = Mark{mesh, s.part, at, s.n, u, wide, ++no};
        const Part* p = s.part && w.parts ? w.parts->find(s.part) : nullptr;
        if (p) m->at = unplace(p->now, at), m->n = spinBack(p->now, s.n), m->u = spinBack(p->now, u);
    }
    bool hit(const World& w, const Strike& s, V from, float now) {
        if (!s.any || !w.f) return false;
        const float roll = s.kind == WOOD ? dice(-.12f, .12f) : dice(0, 6.2832f);  // wood: along the boards of a wall, a guess
        const V u0 = side(s.n), v0 = cross(s.n, u0), u = u0 * cosf(roll) + v0 * sinf(roll);
        V at_ = s.at;
        float wide = kWide[s.kind] * size * dice(.85f, 1.2f);
        if (!fit(w, s, u, &at_, &wide)) return false;
        most = std::max(1, std::min(kMostMarks, most)), at %= most;
        keep(w, s, at_, u, wide, uint8_t(s.kind * 2 + (dice(0, 1) > .5f)), &ring[size_t(at)]);
        at = (at + 1) % most, ++made;
        if (dust) {
            const V back = unit(from - s.at, s.n), out = unit(s.n + back * .4f);
            Puff& p = puff[puffAt];
            puffAt = (puffAt + 1) % kMostPuffs;
            static constexpr uint32_t kTint[kKinds] = {0x8C867CFF, 0xFFFFFFFF, 0x735236FF, 0xD0D8DAFF, 0x4A3826FF};
            p = Puff{}, p.at = s.at + s.n * .03f, p.born = now, p.no = ++no, p.tint = kTint[s.kind];
            if (s.kind == METAL) p.mesh = M_SPARK, p.life = .09f, p.wide = .34f;
            else p.go = out * dice(.25f, .5f) + v3(0, 0, .08f), p.wide = s.kind == GLASS ? .10f : .16f, p.life = dice(.5f, .8f);
        }
        if (chips && s.kind != METAL) for (int i = 0, n = 3; i < n; ++i) fall(w, s, now);
        return true;
    }
    void fall(const World& w, const Strike& s, float now) {  // a bit of it: out from the wall and down to the floor there, one ray each
        const V u = side(s.n), v = cross(s.n, u), out = s.n * dice(.12f, .55f) + u * dice(-.3f, .3f) + v * (fabsf(s.n.z) > .7f ? dice(-.3f, .3f) : 0), over = s.at + s.n * .04f;
        const Hit wall = nearest(w, over, over + out);
        const V top = wall.any ? over + out * std::max(0.f, wall.t - .15f) : over + out;
        const Hit g = nearest(w, top + v3(0, 0, .05f), top - v3(0, 0, 9));
        if (!g.any || g.n.z < .6f || g.part) return;
        Chip& c = chip[chipAt];
        chipAt = (chipAt + 1) % kMostChips;
        static constexpr uint32_t kTint[kKinds] = {0x4A4742FF, 0xFFFFFFFF, 0x5A3A20FF, 0x7A888CFF, 0x261C12FF};
        c = Chip{};
        c.from = s.at + s.n * .01f, c.to = g.at, c.n = unit(g.n), c.turn = dice(0, 6.2832f), c.u = side(c.n), c.spin = v3(dice(-9, 9), dice(-9, 9), 0);
        c.up = s.n.z > .7f ? dice(1.2f, 2.4f) : dice(-.2f, 1.1f), c.born = now, c.no = ++no, c.tint = kTint[s.kind], c.wide = dice(0, 1) < .7f ? dice(.010f, .025f) : dice(.030f, .055f), c.mesh = uint8_t(M_CHIP + (dice(0, 1) > .5f));
        c.fly = (c.up + sqrtf(std::max(0.f, c.up * c.up + 2 * 9.8f * (c.from.z - c.to.z)))) / 9.8f;
    }
    bool scorch(const World& w, V at_, float power) {  // the nearest surface round an explosion takes the soot; 9 squares, each on its own bit of it
        if (!w.f || !fin(at_)) return false;
        const float reach = std::min(3.f, 1.f + power * .4f);
        Strike best;
        float far_ = 1e9f;
        for (const V& d : {v3(0, 0, -1), v3(0, 0, 1), v3(1, 0, 0), v3(-1, 0, 0), v3(0, 1, 0), v3(0, -1, 0)}) {
            const Strike s = trace(w, at_ + d * -.05f, at_ + d * reach);
            if (s.any && s.kind != GLASS && len(s.at - at_) < far_) best = s, far_ = len(s.at - at_);
        }
        if (!best.any) return false;
        const float roll = dice(0, 6.2832f);
        const V u0 = side(best.n), v0 = cross(best.n, u0), u = u0 * cosf(roll) + v0 * sinf(roll), v = cross(best.n, u);
        float wide = kScorchWide * std::min(1.8f, .7f + power * .15f) / 3;
        Mark got[9];
        int have = 0;
        V mid0 = best.at;
        for (int go = 0; go < 7 && have < 9; ++go) {  // near an edge: moved in from it, then smaller, so that it isn't cut off; what never fits is left out
            Mark now_[9];
            int n = 0;
            V in;
            for (int i = 0; i < 9; ++i) {
                const V off = u * ((i % 3 - 1) * wide) + v * ((i / 3 - 1) * wide), mid = mid0 + off;
                const Hit h = best.part ? Hit{} : ray(*w.f, mid + best.n * .35f, mid - best.n * .35f);
                Strike s = best;
                bool all = best.part || (h.any && dot(h.n, best.n) > .6f);
                if (!best.part && all) s.at = h.at, s.n = unit(h.n); else s.at = mid;
                const V su = unit(u - s.n * dot(u, s.n)), sv = cross(s.n, su);
                for (int k = 0; k < 4 && all; ++k) all = rests(w, s, s.at + su * (k & 1 ? wide * .47f : -wide * .47f) + sv * (k & 2 ? wide * .47f : -wide * .47f), .10f);
                if (all) keep(w, s, s.at, su, wide, uint8_t(M_SCORCH + i), &now_[i]), ++n;
                else in = in - off;
            }
            if (n > have) have = n, std::copy(now_, now_ + 9, got);
            if (n && len(in) > wide * .5f && !(go & 1)) mid0 = mid0 + unit(in) * (wide * .5f);
            else wide *= .75f;
        }
        if (!have) return false;
        std::copy(got, got + 9, &soot[size_t(sootAt) * 9]);
        sootAt = (sootAt + 1) % kMostScorch;
        return true;
    }
    static uint32_t fade(uint32_t tint, float a) { return (tint & 0xFFFFFF00u) | uint32_t(std::max(0.f, std::min(1.f, a)) * float(tint & 255)); }
    void flat(const World& w, const Mark& m, V eye, float far_, std::vector<Draw>* out, float lift = 0) const {
        if (!m.no) return;
        V a = m.at, n = m.n, u = m.u;
        bool moving = false;
        if (m.part) {
            const Part* p = w.parts ? w.parts->find(m.part) : nullptr;
            if (!p || w.hides(m.part)) return;
            a = place(p->now, a), n = spin(p->now, n), u = spin(p->now, u), moving = !same(p->now, p->was);
        }
        const V to = eye - a;
        const float d = len(to);
        if (d > far_ || dot(to, n) < 0) return;  // behind its wall
        out->push_back({m.mesh, moving, m.no, 0xFFFFFFFFu, u * m.wide, cross(n, u) * m.wide, n * m.wide, a + n * (lift > 0 ? lift : .003f + d * .0004f)});
    }
    void list(const World& w, V eye, float now, std::vector<Draw>* out) {
        for (size_t g = 0; g < soot.size(); g += 9) {  // the nine of one patch at one height, or light shows between them
            float d = 1e9f;
            for (size_t i = g; i < g + 9; ++i) if (soot[i].no) d = std::min(d, len(eye - (soot[i].part && w.parts && w.parts->find(soot[i].part) ? place(w.parts->find(soot[i].part)->now, soot[i].at) : soot[i].at)));
            for (size_t i = g; i < g + 9; ++i) flat(w, soot[i], eye, kFarScorch, out, .002f + std::min(d, 220.f) * .0004f);
        }
        for (const Mark& m : ring) flat(w, m, eye, m.mesh / 2 == GLASS ? kFar * .6f : kFar, out);
        for (Chip& c : chip) {
            const float t = now - c.born;
            if (!c.no || t < 0) continue;
            if (t > c.fly + kChipStay) { c.no = 0; continue; }
            if (len(c.to - eye) > 25) continue;
            V at_ = c.to, n = c.n, u = c.u * cosf(c.turn) + cross(c.n, c.u) * sinf(c.turn);
            if (t < c.fly) {
                const float k = t / c.fly;
                at_ = v3(c.from.x + (c.to.x - c.from.x) * k, c.from.y + (c.to.y - c.from.y) * k, c.from.z + c.up * t - 4.9f * t * t);
                const float x = c.spin.x * (c.fly - t), z = c.spin.y * (c.fly - t);  // tumbles, flat as it lands
                n = unit(c.n * cosf(x) + cross(c.u, c.n) * sinf(x)), u = unit(u * cosf(z) + v3(0, 0, 1) * sinf(z)), u = unit(u - n * dot(u, n), side(n));
            }
            const float s = c.wide * std::min(1.f, (c.fly + kChipStay - t) * 2);  // gone small in the last half second
            out->push_back({c.mesh, t < c.fly + .1f, c.no, c.tint, u * s, cross(n, u) * s, n * s, at_});
        }
        for (Puff& p : puff) {
            const float t = now - p.born, k = t / p.life;
            if (!p.no || t < 0) continue;
            if (k >= 1) { p.no = 0; continue; }
            const V at_ = p.at + p.go * (p.life * (1 - (1 - k) * (1 - k)) * .7f), n = unit(eye - at_), u = side(n);
            if (len(eye - at_) > 40) continue;
            const float s = p.mesh == M_SPARK ? p.wide * (.6f + k * .6f) : p.wide * (.5f + 1.9f * sqrtf(k));
            out->push_back({p.mesh, true, p.no, fade(p.tint, p.mesh == M_SPARK ? 1 - k : (1 - k) * (1 - k) * .85f), u * s, cross(n, u) * s, n * s, at_});
        }
    }
};
}  // namespace marks
