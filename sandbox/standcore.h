// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A mounted map's own people, standing where the map has them: the part without the game, so test\stand.cpp can run it alone. <map>.scenes.json
// (SCENES-FORMAT.md) says who and where, made by the player's own converter from their own games, with one model file for each kind of person. Here nobody
// walks, talks or acts: each has one way to stand, or the pose the map's own script has them wait in. Never by a map's or a person's name.
// The full scenes (mapscene.h, r10-introfix) read the same file: when they come, this file and mapstand.h go.
#pragma once
#include "mapcore.h"
#include "people_core.h"

namespace mstand {
using mlife::low;
using mcore::V;
constexpr size_t kMostPeople = 512, kMostScripts = 4000, kMostModels = 256;
constexpr float kDrop = 1.2f, kDropPlaced = .35f;  // so far under them a floor is theirs: maps set people down up to 0.6 m high, and their own game lets them fall
constexpr float kSees = 3, kLooksAway = 4.5f, kTurns = 150;  // m, m, degrees a second
constexpr float kSame = .3f;  // two on one spot: their own game walks one of them away before you come, here they would stand in each other
constexpr float kBeside = 1;  // a script that hasn't begun, but whose place is where its person stands: that is how they wait

struct Move { std::string name, act; int i = -1; float s = 0; bool loop = false; };
struct Model { std::string mesh; std::vector<Move> moves; peoplecore::Kind kind; };
struct Person {
    int id = 0, ent = -1, skin = 0, body = 0, script = -1, scriptEnt = -1, move = -1;  // ent, scriptEnt: places in World::e. move: its number for Vodka
    bool start = true, loop = false, placed = false;                                   // placed: at the script's place, not at their own
    float s = 0, off = 0, heading = 0, scriptHeading = 0, turned = 0;  // turned: from their own heading, towards you
    V pos, scriptPos;
    std::vector<int> makers;                                                           // ids of the file
    std::string model, want;
};
struct Script { int id = 0; std::string pose; bool begins = false, moves = false; V pos; float heading = 0; std::vector<int> who; };

struct Cast {
    std::map<std::string, Model> models;
    std::vector<Person> people;
    std::vector<Script> scripts;
    std::set<int> ents;            // the map's entities that are one of them

    static bool vec(const mjson::Value* v, V* to) {
        if (!v || v->arr.size() != 3) return false;
        for (const mjson::Value& k : v->arr) if (!k.is(mjson::NUM)) return false;
        const V a = mcore::v3(float(v->arr[0].num), float(v->arr[1].num), float(v->arr[2].num));
        return mcore::fin(a) && fabsf(a.x) + fabsf(a.y) + fabsf(a.z) < 1e5f ? (*to = a, true) : false;
    }
    static float turn(const mjson::Value& j) { const float h = j.f("heading"); return h == h && fabsf(h) < 1e5f ? h : 0; }
    static bool meshOk(const std::string& n) {  // a plain name in the mesh folder, never a way out of it
        return n.size() > 4 && n.size() < 180 && low(n.substr(n.size() - 4)) == ".glb" && n[0] != '/' && n.find("..") == std::string::npos &&
               std::all_of(n.begin(), n.end(), [](char c) { return isalnum(uint8_t(c)) || c == '_' || c == '-' || c == '.' || c == '/'; });
    }
    static void ids(const mjson::Value* v, std::vector<int>* to) { if (v) for (const mjson::Value& k : v->arr) if (k.is(mjson::NUM) && fabs(k.num) < 1e6 && to->size() < 64) to->push_back(int(k.num)); }

    // "" or why not. A person or script that is wrong is left out
    std::string load(const std::string& text) {
        mjson::Value v;
        if (const char* why = mjson::open(text, "RYKERS SCENES", &v)) return why;
        if (const mjson::Value* l = v.get("models")) for (const auto& p : l->obj) {
            const std::string mesh = p.second.s("mesh");
            if (models.size() >= kMostModels || !meshOk(mesh)) continue;
            Model& m = models[low(p.first)];
            m.mesh = mesh;
        }
        if (const mjson::Value* l = v.get("actors")) for (const mjson::Value& j : l->arr) {
            Person p;
            if (people.size() >= kMostPeople || !j.is(mjson::OBJ) || !vec(j.get("pos"), &p.pos) || low(j.s("class")).compare(0, 5, "prop_") == 0) continue;
            p.model = low(j.s("model"));
            if (!models.count(p.model)) continue;
            p.id = j.i("id", -1), p.skin = j.i("skin"), p.body = std::max(0, j.i("body")), p.heading = turn(j), p.want = low(j.s("move")), p.start = low(j.s("there")) != "template";
            ids(j.get("makers"), &p.makers);
            people.push_back(std::move(p));
        }
        if (const mjson::Value* l = v.get("scripts")) for (const mjson::Value& j : l->arr) {
            Script s;
            if (scripts.size() >= kMostScripts || !j.is(mjson::OBJ) || !vec(j.get("pos"), &s.pos)) continue;
            bool after = false;
            if (const mjson::Value* f = j.get("flags")) for (const mjson::Value& k : f->arr) s.begins |= k.str == "start_on_spawn", after |= k.str == "loop_post";
            const std::string go = low(j.s("go")), idle = low(j.s("idle")), post = low(j.s("post"));
            s.id = j.i("id", -1), s.heading = turn(j), s.moves = !go.empty() && go != "none" && go != "turn";
            s.pose = !idle.empty() ? idle : after ? post : j.i("loop_play") ? low(j.s("play")) : "";
            ids(j.get("actors"), &s.who);
            if (!s.pose.empty()) scripts.push_back(std::move(s));
        }
        return "";
    }
    // The model's own list of moves (its .people.txt): Vodka's numbers. false: nobody is drawn with it
    bool kind(const std::string& model, const std::string& text) {
        Model& m = models[model];
        if (!peoplecore::read(text, &m.kind)) return models.erase(model), false;
        std::set<int> layers;  // differences: never to be played alone
        for (size_t at = text.find("\nlayer "); at != std::string::npos; at = text.find("\nlayer ", at + 1)) layers.insert(atoi(text.c_str() + at + 7));
        for (size_t i = 0; i < m.kind.moves.size(); ++i) if (const peoplecore::Move& k = m.kind.moves[i]; !layers.count(int(i))) m.moves.push_back({low(k.name), low(k.act), int(i), peoplecore::seconds(k), k.loop});
        return m.moves.empty() ? models.erase(model), false : true;
    }
    static const Move* find(const Model& m, const std::string& want) {
        for (int by = 0; by < 2 && !want.empty(); ++by) for (const Move& k : m.moves) if ((by ? k.act : k.name) == want) return &k;
        return nullptr;
    }
    // After the models are known: who stands how, and which of the map's things they are
    void join(const mlife::World* w) {
        std::unordered_map<int, int> at;
        if (w) for (size_t i = 0; i < w->e.size(); ++i) at.emplace(w->e[i].id, int(i));  // the first by that number: the map's own
        const auto ent = [&](int id) { const auto it = at.find(id); return it == at.end() ? -1 : it->second; };
        ents.clear();
        people.erase(std::remove_if(people.begin(), people.end(), [&](const Person& p) { return !models.count(p.model); }), people.end());
        for (Person& p : people) {
            const Model& m = models[p.model];
            p.ent = ent(p.id);
            if (p.ent >= 0) ents.insert(p.ent);
            const Move* how = nullptr;
            for (int pass = 0; pass < 2 && !how; ++pass) for (size_t i = 0; i < scripts.size() && !how; ++i) {  // one that begins by itself goes first
                const Script& s = scripts[i];
                if (s.begins == (pass != 0) || std::find(s.who.begin(), s.who.end(), p.id) == s.who.end() || (pass && !(mcore::len(s.pos - p.pos) < kBeside))) continue;
                how = find(m, s.pose);
                if (how) p.script = int(i), p.placed = s.moves, p.scriptEnt = ent(s.id), p.scriptPos = s.pos, p.scriptHeading = s.heading;
            }
            if (!how) how = find(m, p.want);
            if (!how) for (const Move& k : m.moves) if (k.act == "act_idle" && (!how || (k.loop && !how->loop))) how = &k;
            if (!how) for (const Move& k : m.moves) if (k.name.compare(0, 4, "idle") == 0) { how = &k; break; }
            if (!how) how = &m.moves[0];
            p.move = how->i, p.s = how->s, p.loop = how->loop;
            p.off = p.script < 0 && p.loop && p.s > 0 ? fmodf(float(p.id % 997) * .73f, p.s) : 0;  // two side by side don't breathe as one
        }
    }
    static bool byItself(const mlife::Ent& x) { return x.num("startdisabled") == 0; }  // a maker that is on makes its first one at once
    // Whether they are there now: from the start, or once what makes them was asked. A thing the map took away is gone
    int from(const mlife::World& w, const Person& p, bool* there) const {  // the entity whose place is theirs, -1: the file's
        *there = p.start;
        if (p.ent >= 0) {
            const mlife::Ent& x = w.e[size_t(p.ent)];
            if (x.dead) return *there = false, p.ent;
            if (x.later) return *there = true, p.ent;  // a point_template made them
        }
        if (p.start) return p.ent;
        for (const int id : p.makers) for (size_t i = 0; i < w.e.size(); ++i) {
            const mlife::Ent& x = w.e[i];
            if (x.id != id) continue;
            if (w.asked.count(int(i))) return *there = true, x.c == mlife::C_TEMPLATE ? p.ent : int(i);
            if (x.c != mlife::C_TEMPLATE && !x.dead && byItself(x)) return *there = true, int(i);
        }
        return p.ent;
    }
    bool where(mlife::World& w, const Person& p, V* at, float* heading) const {
        bool there = false;
        int i = from(w, p, &there);
        if (!there) return false;
        *at = p.pos, *heading = p.heading;
        if (p.placed) i = p.scriptEnt, *at = p.scriptPos, *heading = p.scriptHeading;
        if (i >= 0) *at = w.posOf(i), *heading = mlife::same(w.at(i), mlife::Xf()) ? w.e[size_t(i)].heading : w.headingOf(i);
        return mcore::fin(*at) && *heading == *heading;
    }
    static float drop(mlife::Host& h, const Person& p, const V& at) {  // how far the floor, or a thing of the map that holds, is under their feet
        const float most = p.placed ? kDropPlaced : kDrop;
        V a, b;
        const bool floor = h.ground(at, .1f, most, &a), part = h.partBelow(at, .1f, most, &b) != 0;
        const float z = floor && part ? std::max(a.z, b.z) : floor ? a.z : part ? b.z : at.z;
        return z == z ? std::max(-.1f, std::min(most, at.z - z)) : 0;
    }
    // Who only stands there turns to you when you come near, all of them (Vodka can't turn a head alone), and back when you go. Not who is in a pose of the map's
    static void look(Person& p, const V& at, float* heading, const V& you, float dt) {
        const float x = you.x - at.x, y = you.y - at.y, d = sqrtf(x * x + y * y);
        const bool sees = p.script < 0 && d > .3f && fabsf(you.z - at.z) < 2 && d < (p.turned != 0 ? kLooksAway : kSees);
        const auto way = [](float a) { a = fmodf(a, 360.f); return a > 180 ? a - 360 : a < -180 ? a + 360 : a; };
        const float to = sees ? way(atan2f(-x, y) / mlife::kDeg - *heading) : 0, left = way(to - p.turned), step = kTurns * std::max(0.f, std::min(.1f, dt));
        p.turned = fabsf(left) <= step ? to : way(p.turned + (left > 0 ? step : -step));
        *heading += p.turned;
    }
    static float time(const Person& p, double now) {  // seconds into their move
        const double t = std::max(0., now) + p.off;
        return p.s <= 0 ? 0 : p.loop ? float(fmod(t, double(p.s))) : float(std::min(t, double(p.s)));
    }
};
}  // namespace mstand
