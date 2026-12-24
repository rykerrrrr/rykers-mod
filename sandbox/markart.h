// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// markart.h: the pictures, shards and small sounds of bullet marks (markcore.h, mapmarks.h), all drawn and made by the code below: no picture and no sound of
// any game is in here or used for it. Without a game call, so test\marks.cpp can take it alone. write() puts them in one folder once; both of the drawers
// (our Vodka, the plugin) read them as any other mesh file:
// - a mark is a square of 1 m, flat, its picture's middle at 0 0 0, its front +Z (GTA's axes; in the file +Y), "rykers_look" kind "decal": it colours what lies
//   under it before the game lights that, so it is as bright or dark as its wall. A drawer that knows no kinds cuts it out at half its alpha: a dark spot
// - the cracks in glass are cut out (MASK): the glass itself isn't in the picture a decal goes on
// - a spark is kind "light" (our Vodka; the plugin draws none), a chip a small solid shard
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace markart {
constexpr int kSide = 128, kScorchCut = 3;  // the scorch is 3 x 3 squares, so that each can lie on its own bit of ground
constexpr float kPi = 3.14159265f;
struct Px { float r = 0, g = 0, b = 0, a = 0; };
using Paint = std::function<Px(float x, float y)>;  // -1..1 each way

inline float hash(int x, int y, int s) { uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(s) * 2246822519u; h = (h ^ h >> 13) * 1274126177u; return float((h ^ h >> 16) & 0xFFFF) / 65535; }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float clamp(float v, float a = 0, float b = 1) { return v < a ? a : v > b ? b : v; }
inline float step(float a, float b, float v) { const float t = clamp((v - a) / (b - a)); return t * t * (3 - 2 * t); }  // smooth; a > b: the other way round
inline float noise(float x, float y, int s) {
    const int i = int(floorf(x)), k = int(floorf(y));
    const float u = step(0, 1, x - i), v = step(0, 1, y - k);
    return mix(mix(hash(i, k, s), hash(i + 1, k, s), u), mix(hash(i, k + 1, s), hash(i + 1, k + 1, s), u), v);
}
inline float cloud(float x, float y, int s) { return noise(x, y, s) * .55f + noise(x * 2.1f, y * 2.1f, s + 1) * .3f + noise(x * 4.3f, y * 4.3f, s + 2) * .15f; }  // 0..1, .5 in the middle
inline float round_(float x, float y, float wild, float fine, int s) {  // how far out, the edge made uneven: the same way round for every distance
    const float r = sqrtf(x * x + y * y), a = r > 1e-5f ? 1 / r : 0;
    return r * (1 + wild * (cloud(x * a * fine + 9, y * a * fine + 9, s) - .5f) * 2);
}
inline Px over(Px under, Px top) {  // top on under, neither multiplied
    const float a = top.a + under.a * (1 - top.a);
    if (a <= 0) return Px{top.r, top.g, top.b, 0};
    const auto c = [&](float t, float u) { return (t * top.a + u * under.a * (1 - top.a)) / a; };
    return {c(top.r, under.r), c(top.g, under.g), c(top.b, under.b), a};
}
inline Px grey(float v, float a) { return {v, v, v, a}; }

// ---- The pictures ----
inline Px plaster(float x, float y, int s) {  // a small dark hole, broken edge, a soft grey ring that fades out unevenly
    const float r = round_(x, y, .22f, 2.2f, s), rim = round_(x, y, .5f, 3.7f, s + 20), n = cloud(x * 7, y * 7, s + 40);
    Px p = grey(.17f, .50f * step(1.0f, .12f, r) * mix(.45f, 1.2f, n));       // the smudge
    p = over(p, grey(.13f, .55f * step(.52f, .16f, r) * mix(.7f, 1.1f, n)));   // darker near the hole
    p = over(p, grey(mix(.36f, .52f, n), .40f * step(.32f, .25f, rim) * step(.17f, .22f, rim)));  // the broken edge shows what is under the paint
    p = over(p, grey(mix(.05f, .16f, step(.06f, .22f, r)), .97f * step(.25f, .16f, rim)));
    return p;
}
inline Px metal(float x, float y, int s) {  // a clean hole, a bright bent lip, a thin dark burn
    const float r = round_(x, y, .10f, 2, s), n = cloud(x * 9, y * 9, s + 7);
    Px p = grey(.13f, .40f * step(.95f, .30f, r) * mix(.5f, 1.1f, n));
    p = over(p, grey(mix(.55f, .85f, n), .90f * step(.41f, .35f, r) * step(.22f, .28f, r)));
    p = over(p, grey(.035f, .98f * step(.29f, .23f, r)));
    return p;
}
inline Px wood(float x, float y, int s) {  // along y runs the grain: long splinters, light inside, a dark hole
    const float side = fabsf(x) * (2.6f + 1.8f * noise(y * 3 + 5, x > 0 ? 1.f : 7.f, s)), r = sqrtf(x * x + y * y), n = cloud(x * 16, y * 3, s + 3);
    const float torn = sqrtf(side * side + y * y * 1.25f) * (1 + .5f * (noise(x * 14, y * 2.2f, s + 9) - .5f));
    Px p{.16f, .11f, .07f, .30f * step(1.0f, .25f, r) * mix(.4f, 1.1f, n)};
    p = over(p, {mix(.46f, .70f, n), mix(.33f, .54f, n), mix(.20f, .35f, n), .85f * step(.80f, .62f, torn)});
    p = over(p, {.10f, .065f, .04f, .75f * step(.50f, .30f, torn) * step(.35f, .60f, n + .22f)});
    p = over(p, {.035f, .025f, .018f, .97f * step(.27f, .20f, round_(x, y, .3f, 3, s + 15))});
    return p;
}
inline Px dirt(float x, float y, int s) {  // a dent with crumbs round it, no sharp edge
    const float r = round_(x, y, .35f, 2.6f, s), n = cloud(x * 6, y * 6, s + 11), c = noise(x * 13, y * 13, s + 30);
    Px p{.17f, .13f, .09f, .50f * step(.95f, .15f, r) * mix(.35f, 1.2f, n)};
    p = over(p, {.36f, .29f, .21f, .45f * step(.66f, .86f, c) * step(.95f, .5f, r) * step(.25f, .4f, r)});
    p = over(p, {.055f, .042f, .032f, .85f * step(.40f, .12f, r)});
    return p;
}
inline Px glass(float x, float y, int s) {  // a hole with a frosted edge, cracks outward and a few across. Cut out at half its alpha
    const float r = sqrtf(x * x + y * y), a = atan2f(y, x), edge = round_(x, y, .3f, 3, s);
    float line = 0;
    constexpr int kRays = 11;
    for (int i = 0; i < kRays; ++i) {
        const float long_ = mix(.45f, .98f, hash(i, 1, s)), at = (i + .7f * hash(i, 2, s)) * 2 * kPi / kRays + .22f * (noise(r * 5, i * 3.f, s) - .5f);
        float d = fabsf(remainderf(a - at, 2 * kPi)) * r;
        line = std::max(line, step(mix(.020f, .008f, r / long_), .004f, d) * (r < long_ ? 1.f : 0.f));
        const float ring = mix(.25f, .6f, hash(i, 3, s)) * (1 + .1f * noise(a * 4, 2, s)), to = remainderf(a - at, 2 * kPi);
        if (to > 0 && to < 2 * kPi / kRays * 1.1f) line = std::max(line, step(.013f, .005f, fabsf(r - ring)));
    }
    Px p = grey(.80f, line * .9f);
    if (edge < .17f) p = grey(mix(.70f, .92f, noise(x * 30, y * 30, s)), 1);
    if (edge < .085f) p = grey(.05f, 1);
    return p;
}
inline Px scorch(float x, float y, int s) {  // soot: black in the middle, tongues outward
    const float r = sqrtf(x * x + y * y), k = r > 1e-4f ? 1 / r : 0, tongue = cloud(x * k * 3.4f + 5, y * k * 3.4f + 5, s), n = cloud(x * 5, y * 5, s + 4);
    const float a = step(mix(.60f, 1.0f, tongue), .10f, r) * mix(.62f, 1.05f, n);
    return grey(mix(.030f, .085f, n), clamp(a * .96f) * step(1.f, .93f, std::max(fabsf(x), fabsf(y))));
}
inline Px puff(float x, float y, int s) {
    const float r = sqrtf(x * x + y * y), n = cloud(x * 3 + 4, y * 3 + 4, s);
    return grey(mix(.80f, 1.f, n), clamp(.62f * step(1, .05f, r) * step(.15f, .75f, n + .35f * (1 - r))));
}
inline Px spark(float x, float y, int s) {  // a few thin streaks from the middle; kind light adds it
    const float r = sqrtf(x * x + y * y), a = atan2f(y, x);
    float v = step(.12f, 0, r);
    for (int i = 0; i < 9; ++i) {
        const float at = hash(i, 5, s) * 2 * kPi, from = .05f + .2f * hash(i, 6, s), to = from + .25f + .45f * hash(i, 7, s), d = fabsf(remainderf(a - at, 2 * kPi)) * r;
        if (r > from && r < to) v = std::max(v, step(.022f, .004f, d) * step(to, from + .1f, r));
    }
    return {v, v * mix(.85f, .55f, r), v * mix(.55f, .16f, r), v};
}

// ---- The file: a PNG (stored, not packed) in a .glb ----
inline uint32_t crc(const std::string& s, size_t from, size_t n) { uint32_t c = ~0u; for (size_t i = 0; i < n; ++i) { c ^= uint8_t(s[from + i]); for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } return ~c; }
inline std::string png(int w, int h, const Paint& f) {
    std::string raw, z = "\x78\x01", out = "\x89PNG\r\n\x1a\n";
    const auto be = [](std::string& s, uint32_t v) { for (int k = 24; k >= 0; k -= 8) s += char(v >> k & 255); };
    for (int y = 0; y < h; ++y) {
        raw += '\0';
        for (int x = 0; x < w; ++x) {
            Px p;
            float a = 0;
            for (int k = 0; k < 4; ++k) { const Px q = f(((x + .25f + .5f * (k & 1)) / w) * 2 - 1, 1 - ((y + .25f + .5f * (k >> 1)) / h) * 2); p.r += q.r * q.a, p.g += q.g * q.a, p.b += q.b * q.a, a += q.a; if (k == 3 && a <= 0) p = {q.r * 4, q.g * 4, q.b * 4, 0}; }
            const float d = a > 0 ? 1 / a : .25f;
            for (float v : {p.r * d, p.g * d, p.b * d, a / 4}) raw += char(uint8_t(clamp(v) * 255 + .5f));
        }
    }
    uint32_t a = 1, b = 0;
    for (char c : raw) a = (a + uint8_t(c)) % 65521, b = (b + a) % 65521;
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - i);
        z += char(i + n >= raw.size()), z += char(n & 255), z += char(n >> 8), z += char(~n & 255), z += char(~n >> 8 & 255), z.append(raw, i, n);
    }
    be(z, b << 16 | a);
    const auto chunk = [&](const char* name, const std::string& d) { be(out, uint32_t(d.size())); const size_t from = out.size(); out += name, out += d; be(out, crc(out, from, out.size() - from)); };
    std::string head;
    be(head, uint32_t(w)), be(head, uint32_t(h)), head += std::string("\x08\x06\x00\x00\x00", 5);
    chunk("IHDR", head), chunk("IDAT", z), chunk("IEND", "");
    return out;
}
inline std::string pack(std::string json, std::string bin) {
    while (json.size() % 4) json += ' ';
    while (bin.size() % 4) bin += '\0';
    std::string o = "glTF";
    const auto u = [&](size_t v) { const uint32_t x = uint32_t(v); o.append(reinterpret_cast<const char*>(&x), 4); };
    u(2), u(12 + 8 + json.size() + 8 + bin.size()), u(json.size()), o += "JSON", o += json, u(bin.size()), o += std::string("BIN\0", 4), o += bin;
    return o;
}
// tris: corners in GTA's axes (x y z), each triangle with its own normal; uv only with a picture
struct Corner { float p[3], n[3], uv[2]; };
inline std::string glb(const std::vector<Corner>& v, const std::string& picture, const char* kind, const char* alpha, float rough) {
    std::string bin;
    const auto f = [&](float x) { bin.append(reinterpret_cast<const char*>(&x), 4); };
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (const Corner& c : v) { const float q[3] = {-c.p[0], c.p[2], c.p[1]}; for (int k = 0; k < 3; ++k) f(q[k]), lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]); }  // glTF (-x, z, y): GTA (x, y, z), hl2maps
    for (const Corner& c : v) f(-c.n[0]), f(c.n[2]), f(c.n[1]);
    for (const Corner& c : v) f(c.uv[0]), f(c.uv[1]);
    const size_t n = v.size(), pic = bin.size();
    bin += picture;
    char b[1600];
    snprintf(b, sizeof b, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Rykers Mod markart.h\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"material\":0}]}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\",\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]},{\"bufferView\":1,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\"},{\"bufferView\":2,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC2\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}",
        n, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], n, n, n * 12, n * 12, n * 12, n * 24, n * 8);
    std::string j = b;
    if (!picture.empty()) j += ",{\"buffer\":0,\"byteOffset\":" + std::to_string(pic) + ",\"byteLength\":" + std::to_string(picture.size()) + "}";
    j += "],";
    if (!picture.empty()) j += "\"images\":[{\"bufferView\":3,\"mimeType\":\"image/png\"}],\"samplers\":[{\"wrapS\":33071,\"wrapT\":33071}],\"textures\":[{\"source\":0,\"sampler\":0}],";
    snprintf(b, sizeof b, "\"materials\":[{\"name\":\"mark\",\"doubleSided\":true,\"alphaMode\":\"%s\"%s,\"pbrMetallicRoughness\":{%s\"baseColorFactor\":[1,1,1,1],\"metallicFactor\":0,\"roughnessFactor\":%g}%s%s%s}],\"buffers\":[{\"byteLength\":%zu}]}",
        alpha, strcmp(alpha, "MASK") ? "" : ",\"alphaCutoff\":0.5", picture.empty() ? "" : "\"baseColorTexture\":{\"index\":0},", rough, *kind ? ",\"extras\":{\"rykers_look\":{\"version\":1,\"kind\":\"" : "", kind, *kind ? "\"}}" : "", (bin.size() + 3) / 4 * 4);
    return pack(j + b, bin);
}
inline std::string square(const std::string& picture, const char* kind, const char* alpha = "BLEND", float in = 0) {  // the picture's top is +y; in: so far from the picture's rim
    std::vector<Corner> v;
    for (const auto& q : {std::pair<float, float>{-.5f, -.5f}, {.5f, -.5f}, {.5f, .5f}, {-.5f, -.5f}, {.5f, .5f}, {-.5f, .5f}}) v.push_back({{q.first, q.second, 0}, {0, 0, 1}, {in + (q.first + .5f) * (1 - 2 * in), in + (.5f - q.second) * (1 - 2 * in)}});
    return glb(v, picture, kind, alpha, .9f);
}
inline std::string shard(int s) {  // a flat broken bit, about 1 m long (made small where it is drawn)
    float p[6][3];
    for (int i = 0; i < 5; ++i) { const float a = i * 2 * kPi / 5, r = mix(.28f, .52f, hash(i, 1, s)); p[i][0] = cosf(a) * r, p[i][1] = sinf(a) * r * .72f, p[i][2] = .02f + .05f * hash(i, 2, s); }
    p[5][0] = .08f, p[5][1] = -.05f, p[5][2] = .30f;
    std::vector<Corner> v;
    const auto tri = [&](const float* a, const float* b, const float* c) {
        const float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, g[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float n[3] = {e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0]};
        const float l = std::max(1e-6f, sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
        for (const float* q : {a, b, c}) v.push_back({{q[0], q[1], q[2]}, {n[0] / l, n[1] / l, n[2] / l}, {0, 0}});
    };
    for (int i = 0; i < 5; ++i) tri(p[i], p[(i + 1) % 5], p[5]);
    return glb(v, "", "", "OPAQUE", .95f);
}

// ---- Small sounds, for a map whose own game's aren't there ----
inline std::string wav(const std::function<float(float)>& f, float seconds) {
    const int n = int(seconds * 44100);
    std::string o;
    const auto u = [&](uint32_t v, int bytes) { for (int k = 0; k < bytes; ++k) o += char(v >> 8 * k & 255); };
    o += "RIFF", u(uint32_t(36 + n * 2), 4), o += "WAVEfmt ", u(16, 4), u(1, 2), u(1, 2), u(44100, 4), u(88200, 4), u(2, 2), u(16, 2), o += "data", u(uint32_t(n * 2), 4);
    for (int i = 0; i < n; ++i) u(uint32_t(int(clamp(f(i / 44100.f) * std::min(1.f, (n - i) / 200.f), -1, 1) * 30000)), 2);
    return o;
}
inline std::string sound(char k, int s) {  // p plaster, m metal, w wood, g glass, d dirt
    struct Low { float y = 0; float operator()(float x, float cut) { return y += (x - y) * clamp(cut * 6.2832f / 44100, 0, 1); } };
    auto lo = std::make_shared<Low>(), lo2 = std::make_shared<Low>();
    auto at = std::make_shared<uint32_t>(77777u + uint32_t(s) * 7919u + uint32_t(k));
    const auto white = [at] { *at ^= *at << 13, *at ^= *at >> 17, *at ^= *at << 5; return float(*at & 0xFFFF) / 32768 - 1; };
    const auto ring = [](float t, float hz, float gone) { return sinf(t * hz * 2 * kPi) * expf(-t * gone); };
    const float up = 1 + .09f * s;
    if (k == 'm') return wav([=](float t) { return .5f * (*lo)(white(), 7000) * expf(-t * 160) + .30f * ring(t, 1870 * up, 13) + .22f * ring(t, 3120 * up, 18) + .14f * ring(t, 4790 * up, 26) + .2f * ring(t, 610 * up, 30); }, .42f);
    if (k == 'w') return wav([=](float t) { return .9f * (*lo)(white(), 2600) * expf(-t * 95) + .55f * ring(t, 235 * up, 42) + .28f * ring(t, 520 * up, 60); }, .20f);
    if (k == 'g') return wav([=](float t) { float v = .55f * (white() - (*lo)(white(), 3000)) * expf(-t * 60); for (int i = 0; i < 9; ++i) { const float a = t - .025f * i * (1 + hash(i, 1, s)); if (a > 0) v += .13f * ring(a, 2600 + 4200 * hash(i, 2, s), 40 + 30 * hash(i, 3, s)); } return v; }, .5f);
    if (k == 'd') return wav([=](float t) { return 1.5f * (*lo)(white(), 700) * expf(-t * 38) + .4f * ring(t, 95 * up, 45) + .16f * (*lo2)(white(), 2500) * expf(-t * 14); }, .28f);
    return wav([=](float t) { return .95f * (*lo)(white(), 4200) * expf(-t * 110) + .35f * ring(t, 180 * up, 60) + .22f * (*lo2)(white(), 5200) * expf(-t * 17) * (hash(int(t * 260), 3, s) > .55f ? 1.f : .25f); }, .30f);
}

// ---- All of them ----
struct File { std::string name; std::function<std::string()> make; };
inline std::vector<File> files() {
    std::vector<File> v;
    const auto two = [&](const char* n, Px (*f)(float, float, int), const char* kind, const char* alpha) { for (int i = 0; i < 2; ++i) v.push_back({std::string(n) + char('0' + i) + ".glb", [=] { return square(png(kSide, kSide, [=](float x, float y) { return f(x, y, 100 + i * 57); }), kind, alpha); }}); };
    two("plaster", plaster, "decal", "BLEND"), two("metal", metal, "decal", "BLEND"), two("wood", wood, "decal", "BLEND"), two("glass", glass, "", "MASK"), two("dirt", dirt, "decal", "BLEND");
    for (int i = 0; i < kScorchCut * kScorchCut; ++i) v.push_back({std::string("scorch") + char('0' + i) + ".glb", [=] { return square(png(64, 64, [=](float x, float y) {  // rim texels sit on the rim, which the next square has too: no line between them
        x = clamp(x * 64 / 63 / 2 + .5f), y = clamp(y * 64 / 63 / 2 + .5f);
        return scorch((i % kScorchCut + x) / kScorchCut * 2 - 1, (i / kScorchCut + y) / kScorchCut * 2 - 1, 5); }), "decal", "BLEND", .5f / 64); }});
    v.push_back({"dust.glb", [] { return square(png(64, 64, [](float x, float y) { return puff(x, y, 3); }), "decal"); }});
    v.push_back({"spark.glb", [] { return square(png(64, 64, [](float x, float y) { return spark(x, y, 3); }), "light"); }});
    for (int i = 0; i < 2; ++i) v.push_back({std::string("chip") + char('0' + i) + ".glb", [=] { return shard(11 + i * 5); }});
    for (const char* k = "pmwgd"; *k; ++k) for (int i = 0; i < 3; ++i) v.push_back({std::string("hit_") + *k + char('0' + i) + ".wav", [=] { return sound(*k, i); }});
    return v;
}
}  // namespace markart
