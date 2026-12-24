// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// stepcore.h: footsteps on a mounted map that sound like what is under the feet, without a single game call, so test\life.cpp can run it alone.
// mapsteps.h asks the game and plays. The map's side: <map>.rsteps (what each face of the hidden floor is made of) goes into the floor itself
// (mounted_core.h readSteps, Hit::mat), <map>.steps.json says what sound each of those has (conv colmount\tools\mapsteps.py makes both, from the player's
// own games). A step is where a foot, on its way forward, turns back: that is when it comes down, at any frame rate and on anything that moves. Without the
// feet (or as long as they never said anything) it is the pace.
// Loudness and paces are GUESSES to be judged by ear: they are in Rykers\steps.txt.
#pragma once
#include <string.h>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "mapmix.h"

namespace mstep {
using mcore::V;
struct Options {  // Rykers\steps.txt, read again when it changes
    bool on = true, soft = true, stone = false, people = true, feet = true;
    float loud = 100, sneak = 14, walk = 28, run = 60, land = 100, paceWalk = 460, paceRun = 330;  // percent; ms
};
inline const char* kText =
    "Footsteps on mounted maps. Change a number and save: the game reads it again at once.\n"
    "on=1          0: off, GTA's own steps as before\nloud=100      all of it, 0 to 200\nsneak=14      how loud: sneaking, walking, running, landing (0 to 100)\nwalk=28\nrun=60\nland=100\n"
    "people=1      the people on the map near you too\nfeet=1        1: when the feet come down. 0: by the pace\npacewalk=460  the pace in ms\npacerun=330\n"
    "floor=soft    soft: a soft hidden floor, so GTA's own steps are quiet. hard: the one from before\ncars=metal    what tyres and bullets hear: metal (as before) or stone\n";
inline Options options(const std::string& t) {
    Options o;
    std::map<std::string, std::string> kv;
    for (size_t at = 0; at < t.size();) {
        const size_t end = std::min(t.find('\n', at), t.size()), eq = t.find('=', at);
        if (eq < end) { std::string k, v; for (size_t i = at; i < eq; ++i) if (isalpha(uint8_t(t[i]))) k += char(tolower(uint8_t(t[i]))); size_t i = eq + 1; while (i < end && isspace(uint8_t(t[i]))) ++i; for (; i < end && !isspace(uint8_t(t[i])); ++i) v += char(tolower(uint8_t(t[i]))); kv[k] = v; }  // "walk = 40" too
        at = end + 1;
    }
    const auto num = [&](const char* k, float* v, float lo, float hi) { const auto i = kv.find(k); if (i != kv.end() && !i->second.empty()) { const float x = float(atof(i->second.c_str())); if (x == x) *v = std::max(lo, std::min(hi, x)); } };
    const auto yes = [&](const char* k, bool* v) { const auto i = kv.find(k); if (i != kv.end() && !i->second.empty()) *v = i->second != "0"; };
    yes("on", &o.on), yes("people", &o.people), yes("feet", &o.feet);
    num("loud", &o.loud, 0, 200), num("sneak", &o.sneak, 0, 100), num("walk", &o.walk, 0, 100), num("run", &o.run, 0, 100), num("land", &o.land, 0, 100), num("pacewalk", &o.paceWalk, 200, 2000), num("pacerun", &o.paceRun, 150, 2000);
    if (kv.count("floor")) o.soft = kv["floor"] != "hard";
    if (kv.count("cars")) o.stone = kv["cars"] == "stone";
    return o;
}

struct Surf { std::string name, side[2]; };  // the sounds of the left and the right foot
struct Water { V lo, hi; std::vector<std::pair<V, float>> planes; };
struct Table {
    std::vector<Surf> surfs;
    std::vector<Water> water;
    int slosh = -1, wade = -1, ladder = -1;
    mmix::Book book;
    int find(const std::string& name) const { for (size_t i = 0; i < surfs.size(); ++i) if (surfs[i].name == name) return int(i); return -1; }
    // What a step on that surface plays: that foot's sound, else (its files are gone) the other foot's, else the default surface's. Null: a silent one
    const mmix::Sound* sound(int surf, int side, std::string* name) const {
        if (surf < 0 || size_t(surf) >= surfs.size()) return nullptr;
        const Surf &f = surfs[size_t(surf)], &d = surfs[0];
        if (f.side[0].empty() && f.side[1].empty()) return nullptr;
        for (const std::string* n : {&f.side[side & 1], &f.side[~side & 1], &d.side[side & 1], &d.side[~side & 1]})
            if (const mmix::Sound* s = n->empty() ? nullptr : book.find(*n)) if (!s->files.empty()) return *name = *n, s;
        return nullptr;
    }
    float depth(V p) const {  // how far under the water's top that point is, 0: dry
        for (const Water& w : water) {
            if (p.x < w.lo.x || p.x > w.hi.x || p.y < w.lo.y || p.y > w.hi.y || p.z < w.lo.z || p.z > w.hi.z) continue;
            bool in = true;
            for (const auto& q : w.planes) in = in && mcore::dot(q.first, p) <= q.second + .01f;
            if (in) return w.hi.z - p.z;
        }
        return 0;
    }
};
inline std::string read(const std::string& text, Table* t) {  // "": good
    *t = Table{};
    mjson::Value v;
    if (const char* why = mjson::open(text, "RYKERS SOUNDS", &v)) return why;
    std::string bad = t->book.load(text);
    if (!bad.empty()) return bad;
    const mjson::Value* s = v.get("surfs");
    if (!s || s->arr.empty() || s->arr.size() > 255) return "it names no surfaces";
    for (const mjson::Value& j : s->arr) t->surfs.push_back({mmix::Book::low(j.s("n")), {j.s("l"), j.s("r")}});
    const auto vec3 = [](const mjson::Value* a, V* o) {
        if (!a || a->arr.size() != 3) return false;
        *o = mcore::v3(float(a->arr[0].num), float(a->arr[1].num), float(a->arr[2].num));
        return mcore::fin(*o);
    };
    if (const mjson::Value* w = v.get("water_at")) for (const mjson::Value& j : w->arr) {
        Water x;
        if (t->water.size() >= 4096 || !vec3(j.get("lo"), &x.lo) || !vec3(j.get("hi"), &x.hi)) continue;
        if (const mjson::Value* p = j.get("p")) for (const mjson::Value& q : p->arr) if (q.arr.size() == 4 && x.planes.size() < 32) x.planes.push_back({mcore::v3(float(q.arr[0].num), float(q.arr[1].num), float(q.arr[2].num)), float(q.arr[3].num)});
        t->water.push_back(std::move(x));
    }
    const auto index = [&](const char* k) { const int i = v.i(k, -1); return i >= 0 && size_t(i) < t->surfs.size() ? i : -1; };
    t->slosh = index("water"), t->wade = index("wade"), t->ladder = index("ladder");
    return "";
}

struct Look {  // somebody now, in the map's frame
    V at, v;            // under their middle at the height of their feet; speed
    V foot[2];          // left, right: the ankles
    float size = 1;     // resized: times their own
    bool feet = false, sneak = false, ladder = false, busy = false;  // busy: fallen over, swimming, climbing over something, flying: no steps
};
struct Step { int surf = 0, side = 0; float loud = 0; V at; const char* why = ""; };
using Ground = std::function<int(V from, float up, float down, V* at)>;  // what lies under a point: an index of surfs; -1: nothing
class Walker {
public:
    bool feetWork = false;  // this game's feet do tell: from then on no pace, so whoever is pushed, slides or rides without moving their legs is quiet
    void tick(float dt, const Look& l, const Options& o, const Table& t, const Ground& ground, std::vector<Step>* out) {
        clock_ += dt;
        if (l.busy || dt > .5f) { second_ = 0, air_ = 0, fall_ = 0, forgetFeet(); return; }  // dt: a hitch, or another map
        if (second_ > 0 && (second_ -= dt) <= 0) emit(1, land_, land_ < 0 ? 0 : loudLand_, l.at, "land", out);  // the other foot, a moment after the first
        const float speed = mcore::len(mcore::v3(l.v.x, l.v.y, 0));
        if (l.ladder) {
            air_ = 0, fall_ = 0, forgetFeet();
            climbed_ += fabsf(l.v.z) * dt;
            if (climbed_ >= .45f && gap(.2f)) climbed_ = 0, emit(side_ ^ 1, t.ladder, o.run, l.at, "ladder", out);
            return;
        }
        climbed_ = .3f;
        V at;
        const int under = ground(l.at, .4f, .45f, &at);
        const float high = l.at.z - at.z;
        still_ = fabsf(l.v.z) < .3f ? still_ + dt : 0;  // longer than the top of a jump lasts: they stand, however high that seems
        if (under < 0 || (air_ > 0 ? high > .2f && still_ < .12f : high > .28f && fabsf(l.v.z) > 1)) { air_ += dt, fall_ = std::max(fall_, -l.v.z), forgetFeet(); return; }
        const float deep = t.depth(l.at + mcore::v3(0, 0, .02f));
        const int wet = deep <= 0 ? -1 : deep < .3f ? t.slosh : deep < 1.3f ? t.wade : -2;
        const auto what = [&](V p) { if (wet >= 0) return wet; V q; const int s = ground(p, .4f, .6f * std::max(1.f, l.size), &q); return s < 0 ? under : s; };
        if (air_ > .12f && fall_ > 1.5f && wet > -2) {  // landed: both feet, louder from higher up
            land_ = what(l.at), loudLand_ = o.land * std::min(1.f, .35f + (fall_ - 1.5f) * .09f), second_ = .045f;
            emit(0, land_, loudLand_, l.at, "land", out);
            air_ = 0, fall_ = 0, forgetFeet();
            return;
        }
        air_ = 0, fall_ = 0;
        const float small_ = std::min(1.f, std::max(.05f, l.size));  // small people take small steps
        if (speed < .35f * small_ || wet == -2) { forgetFeet(), goes_ = false; return; }
        if (!goes_) goes_ = true, feetAt_ = l.feet && o.feet ? clock_ : -9;  // off you go: the feet have the first word, the pace only if they say nothing
        const bool runs = speed > 2.6f;
        const float loud = l.sneak ? o.sneak : speed < 2 ? o.walk : speed > 4 ? o.run : o.walk + (o.run - o.walk) * (speed - 2) / 2;
        const float pace = (runs ? o.paceRun : o.paceWalk) * (l.sneak ? 1.35f : 1) * (wet == t.wade && wet >= 0 ? 1.5f : 1) / 1000;
        const V dir = mcore::v3(l.v.x / speed, l.v.y / speed, 0);
        const float need = l.sneak || speed < 1 ? .1f * small_ : .16f * small_;
        bool came = false;
        if (l.feet && o.feet) for (int i = 0; i < 2; ++i) {
            const float f = mcore::dot(l.foot[i] - l.at, dir);
            Foot& k = foot_[i];
            if (!k.has) { k = {true, f, f, false}; continue; }
            if (!k.fore) {  // going back (it carries the body): how far
                k.lo = std::min(k.lo, f);
                if (f > k.lo + need) k.fore = true, k.hi = f;
                continue;
            }
            k.hi = std::max(k.hi, f);
            if (f > k.hi - .02f * small_) continue;
            k.fore = false, k.lo = f;
            feetAt_ = clock_, feetWork = true;
            if (came || !gap(i == side_ && byFoot_ ? .4f : .17f)) continue;
            came = true;
            emit(i, what(l.foot[i]), loud, mcore::v3(l.foot[i].x, l.foot[i].y, at.z), "foot", out);
        }
        const bool byFeet = l.feet && o.feet;
        if (!came && !(byFeet && feetWork) && clock_ - feetAt_ > (byFeet ? 1.7f : 0.f) && gap(pace)) emit(side_ ^ 1, what(l.at), loud, l.at, "pace", out);
    }
private:
    struct Foot { bool has = false; float lo = 0, hi = 0; bool fore = false; } foot_[2];
    float clock_ = 0, last_ = -9, feetAt_ = -9, air_ = 0, fall_ = 0, climbed_ = .3f, still_ = 0, second_ = 0, loudLand_ = 0;
    int side_ = 1, land_ = 0;
    bool goes_ = false, byFoot_ = false;
    bool gap(float s) const { return clock_ - last_ >= s; }
    void forgetFeet() { foot_[0] = foot_[1] = Foot{}; }
    void emit(int side, int surf, float loud, V at, const char* why, std::vector<Step>* out) {
        side_ = side, last_ = clock_;
        byFoot_ = !strcmp(why, "foot");
        if (surf >= 0) out->push_back({surf, side, loud / 100, at, why});
    }
};
// Which file: never the same one twice in a row for that foot and sound
class Picker {
public:
    int file(const std::string& sound, size_t n, float dice01) {
        if (n < 2) return 0;
        const auto i = was_.find(sound);
        int k = i == was_.end() ? int(dice01 * float(n)) : (i->second + 1 + int(dice01 * float(n - 1))) % int(n);
        k = std::max(0, std::min(int(n) - 1, k));
        was_[sound] = k;
        return k;
    }
private:
    std::map<std::string, int> was_;
};
}  // namespace mstep
