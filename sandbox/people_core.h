// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Mounted people, the part without the game: a model's <name>.people.txt (people.py writes it next to the .glb), which sequence
// plays, how two of them mix, and the two bridge items a person is. No natives: test_people_core.cpp checks all of it.
// Nothing of another game is in here: names of moves come from the player's own converted file.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX  // std::min and std::max, not the macros of windows.h
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "vodka_draw_bridge.h"

namespace peoplecore {
constexpr uint32_t kPerson = 1u << 6, kPose = 1u << 7;   // Item::flags; bits 3 to 5 are parts and lights, 8 and up a part's numbers
constexpr uint32_t PEOPLE_OK = 1u << 7;                // vodka_flags: without it none of these items may be sent
constexpr float kFade = .22f;                          // seconds from one move to the next
constexpr size_t kMost = 32;                           // Vodka poses this many a frame (skin.rs MOST_PEOPLE)

struct Move { std::string name, act; int frames = 1; float fps = 0, speed = 0; bool loop = false; };
struct Group { std::string name; int choices = 1; };
struct Kind {                                          // one model
    std::string mesh;
    int joints = 0, skins = 1;
    std::vector<Group> groups;
    std::vector<Move> moves;
    int idle = -1, walk = -1, run = -1;
};
std::string low(std::string s) { for (char& c : s) c = char(tolower(uint8_t(c))); return s; }
float seconds(const Move& m) { return m.fps > 0 && m.frames > 1 ? (m.frames - 1) / m.fps : 0; }

bool read(const std::string& text, Kind* k) {          // false: not such a file, or no moves in it
    *k = Kind{};
    size_t at = 0; int line = 0;
    while (at < text.size()) {
        size_t to = text.find('\n', at);
        if (to == std::string::npos) to = text.size();
        const std::string l = text.substr(at, std::min<size_t>(to - at, 400));
        at = to + 1;
        char a[128] = "", b[128] = ""; int i = 0, n = 0, loop = 0; float fps = 0, sp = 0;
        if (!line++) { if (l.rfind("people 1", 0)) return false; continue; }
        if (sscanf_s(l.c_str(), "mesh %127s", a, 128u) == 1) k->mesh = a;
        else if (sscanf_s(l.c_str(), "joints %d", &i) == 1) k->joints = i;
        else if (sscanf_s(l.c_str(), "skins %d", &i) == 1) k->skins = std::clamp(i, 1, 64);
        else if (sscanf_s(l.c_str(), "group %d %127s %d", &i, a, 128u, &n) == 3) { if (i == int(k->groups.size()) && i < 64) k->groups.push_back({a, std::clamp(n, 1, 256)}); }
        else if (sscanf_s(l.c_str(), "seq %d %127s %127s %d %f %d %f", &i, a, 128u, b, 128u, &n, &fps, &loop, &sp) == 7) {
            if (i != int(k->moves.size()) || i > 4095 || n < 1 || !(fps >= 0 && fps <= 1000) || !(sp >= 0 && sp < 100)) return false;  // numbers are Vodka's: a gap would play another move
            k->moves.push_back({a, strcmp(b, "-") ? b : "", n, fps, sp, loop != 0});
        }
    }
    auto pick = [&](const char* act, const char* word) {  // looped ones first
        for (int pass = 0; pass < 4; ++pass)
            for (int i = 0; i < int(k->moves.size()); ++i) {
                const Move& m = k->moves[i];
                if ((pass < 2 ? low(m.act) == act : low(m.name).rfind(word, 0) == 0) && (m.loop || pass % 2)) return i;
            }
        return -1;
    };
    k->idle = pick("act_idle", "idle"), k->walk = pick("act_walk", "walk"), k->run = pick("act_run", "run");
    if (k->idle < 0 && !k->moves.empty()) k->idle = 0;
    return !k->mesh.empty() && !k->moves.empty();
}
int find(const Kind& k, const std::string& want) {     // a move's name, else its activity; -1: this model hasn't got it
    const std::string w = low(want);
    for (int by = 0; by < 2; ++by)
        for (int i = 0; i < int(k.moves.size()); ++i)
            if (!w.empty() && low(by ? k.moves[i].act : k.moves[i].name) == w) return i;
    return -1;
}

struct Play {                                          // what one person's body does
    int now = -1, before = -1;                         // moves; before: the one it fades from
    float t = 0, tb = 0, mix = 1;                      // seconds into each; mix: 1 = all of now
    float rate = 1;
    int asked = -1; bool hold = false, askedLoop = false;  // the map's request
};
void start(Play& p, int move) {
    if (move == p.now) return;
    if (p.now >= 0 && p.mix >= .5f) p.before = p.now, p.tb = p.t;  // more than half there: fade from it, else still from the older one
    p.now = move, p.t = 0, p.mix = p.before >= 0 ? 0.f : 1.f;
}
// The map asks for a move ("play this animation"). loop: until stop(); hold: stays at its end; neither: once, then back to walking and standing.
bool ask(Play& p, const Kind& k, const std::string& move, bool loop = false, bool hold = false) {
    const int m = find(k, move);
    if (m < 0) return false;
    if (m == p.now) p.t = 0;                           // the same again: from its start
    p.asked = m, p.askedLoop = loop, p.hold = hold;
    return true;
}
void stop(Play& p) { p.asked = -1; }
int bySpeed(const Kind& k, float v, int now) {         // v in m/s; a little slack, so nobody flickers between two moves
    const float w = k.walk >= 0 && k.moves[k.walk].speed > .2f ? k.moves[k.walk].speed : 1.4f, r = k.run >= 0 && k.moves[k.run].speed > w ? k.moves[k.run].speed : 3.8f;
    const bool moving = now >= 0 && (now == k.walk || now == k.run);
    if (v < (moving ? .12f : .25f)) return k.idle;
    const float mid = (w + r) / 2;
    const int go = v > (now == k.run ? mid * .88f : mid * 1.05f) ? k.run : k.walk;
    return go >= 0 ? go : k.walk >= 0 ? k.walk : k.run >= 0 ? k.run : k.idle;
}
void tick(Play& p, const Kind& k, float v, float dt) { // each tick
    dt = std::clamp(dt, 0.f, .25f);
    if (p.asked >= 0) {
        start(p, p.asked);
        const Move& m = k.moves[p.now];
        if (!p.askedLoop && !p.hold && p.t >= seconds(m) - kFade) p.asked = -1;
    }
    if (p.asked < 0) start(p, bySpeed(k, v, p.now));
    if (p.now < 0) return;
    const Move& m = k.moves[p.now];
    p.rate = (p.now == k.walk || p.now == k.run) && m.speed > .2f ? std::clamp(v / m.speed, .5f, 1.8f) : 1.f;  // feet keep up with the ground
    p.t += dt * p.rate, p.tb += dt, p.mix = std::min(1.f, p.mix + dt / kFade);
    const float n = seconds(m);
    if (n > 0 && p.t > n) p.t = m.loop || (p.asked >= 0 && p.askedLoop) ? fmodf(p.t, n) : n;
    if (p.mix >= 1) p.before = -1;
}

// A person as Vodka takes one: the thing, and right after it the pose. at: the feet; heading in radians, 0 = north.
void items(const vdb::MeshEntry* meshes, int id, uint32_t key, const float at[3], float heading, float scale, const Play& p, int skin, uint32_t groups, uint32_t tint, vdb::Item out[2]) {
    const float s = sinf(heading), c = cosf(heading), r[3] = {c, s, 0}, f[3] = {-s, c, 0}, u[3] = {0, 0, 1};
    out[0] = vdb::itemFrom(uint16_t(id), meshes[id].generation, key, r, f, u, at, scale);
    out[0].flags = vdb::MOVING | kPerson, out[0].tint = tint;
    out[1] = out[0], out[1].flags = kPose;
    memset(out[1].m, 0, sizeof out[1].m);
    const bool two = p.before >= 0 && p.mix < 1;
    const uint32_t words[5] = {uint32_t(std::max(p.now, 0)) | uint32_t(two ? p.before : 0) << 16, 0, 0, 0, uint32_t(skin & 255) | (groups & 0xFFFFFF) << 8};
    memcpy(&out[1].m[0][0], words, sizeof words);
    const float t[3] = {p.t, two ? p.tb : 0, two ? 1 - p.mix : 0};  // Vodka's mix: 0 = the first alone
    memcpy(&out[1].m[0][0] + 1, t, sizeof t);
}
uint32_t group(uint32_t groups, int i, int choice) { return i < 0 || i > 5 ? groups : (groups & ~(15u << 4 * i)) | uint32_t(choice & 15) << 4 * i; }
}  // namespace peoplecore
