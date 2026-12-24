// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The entity runtime of a mounted map, without a single game call (as mounted_core.h does the floor), so test\life.cpp can run it alone.
// It reads <map>.ents.json (LIVING-MAPS.md 1) and runs what stands in it by entity CLASS: never by a map's or a thing's name. Map frame: metres, z up.
// - One queue of events by time, then by order. 256 a tick at most, 64 deep in one tick, 8192 waiting: a map that loops for ever is slow, never stuck.
// - What it can't do is said once per class and input, then never again; the map goes on.
// - What it wants from the game goes through Host. mapents.h is that for the real game.
#pragma once
#include <algorithm>
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include "mapjson.h"
#include "mounted_core.h"

namespace mlife {
using mcore::V;
using mcore::v3;
using mcore::operator+;
using mcore::operator-;
using mcore::operator*;
constexpr float kInch = .0254f, kDeg = .017453293f;
constexpr int kNobody = -1, kYou = -2, kMostEnts = 60000, kMostPart = 4095, kMostEvents = 256, kMostDeep = 64, kMostParents = 16;
constexpr size_t kMostWaiting = 8192, kMostReached = 1024;  // reached: things all events of a tick may act on (one event can name a hundred); the last event is always done whole

struct Xf {  // rest -> now: p' = r p + t (r: rows)
    float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    V t;
    V turn(V a) const { return v3(r[0][0] * a.x + r[0][1] * a.y + r[0][2] * a.z, r[1][0] * a.x + r[1][1] * a.y + r[1][2] * a.z, r[2][0] * a.x + r[2][1] * a.y + r[2][2] * a.z); }
    V turnBack(V a) const { return v3(r[0][0] * a.x + r[1][0] * a.y + r[2][0] * a.z, r[0][1] * a.x + r[1][1] * a.y + r[2][1] * a.z, r[0][2] * a.x + r[1][2] * a.y + r[2][2] * a.z); }
    V to(V a) const { return turn(a) + t; }
    V back(V a) const { return turnBack(a - t); }
};
inline Xf operator*(const Xf& a, const Xf& b) {  // b first
    Xf o;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) o.r[i][k] = a.r[i][0] * b.r[0][k] + a.r[i][1] * b.r[1][k] + a.r[i][2] * b.r[2][k];
    o.t = a.to(b.t);
    return o;
}
inline Xf inverse(const Xf& a) {
    Xf o;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k) o.r[i][k] = a.r[k][i];
    o.t = a.turnBack(a.t) * -1;
    return o;
}
inline Xf turnAbout(V pivot, V axis, float degrees) {
    const V a = mcore::unit(axis);
    const float s = sinf(degrees * kDeg), c = cosf(degrees * kDeg), q = 1 - c;
    Xf o;
    const float m[3][3] = {{c + a.x * a.x * q, a.x * a.y * q - a.z * s, a.x * a.z * q + a.y * s}, {a.y * a.x * q + a.z * s, c + a.y * a.y * q, a.y * a.z * q - a.x * s}, {a.z * a.x * q - a.y * s, a.z * a.y * q + a.x * s, c + a.z * a.z * q}};
    memcpy(o.r, m, sizeof m);
    o.t = pivot - o.turn(pivot);
    return o;
}
inline Xf slid(V by) { Xf o; o.t = by; return o; }
inline Xf fromQuat(const float q[4]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    Xf o;
    const float m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)}, {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
    memcpy(o.r, m, sizeof m);
    return o;
}
inline bool same(const Xf& a, const Xf& b) {
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            if (fabsf(a.r[i][k] - b.r[i][k]) > 1e-5f) return false;
    return mcore::len(a.t - b.t) < 1e-4f;
}
inline std::string low(std::string s) {
    for (char& c : s) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return s;
}
inline float number(const std::string& s) { const float v = float(atof(s.c_str())); return mcore::fin(v) ? v : 0; }  // the leading number, else 0
inline V numbers(const std::string& s) {
    V v;
    const char* p = s.c_str();
    char* e = nullptr;
    float* const to[] = {&v.x, &v.y, &v.z};
    for (float* f : to) *f = strtof(p, &e), p = e;
    return mcore::fin(v) ? v : V();
}
inline V ahead(V angles) {  // an engine angle (pitch yaw roll) as a direction in our frame
    const float p = angles.x * kDeg, y = angles.y * kDeg;
    return v3(-cosf(p) * sinf(y), cosf(p) * cosf(y), -sinf(p));
}

enum Cls : uint8_t { C_OTHER, C_PASSIVE, C_RELAY, C_AUTO, C_TIMER, C_BRANCH, C_LISTENER, C_COMPARE, C_CASE, C_COUNTER, C_MANAGER, C_REMAP, C_GLOBAL, C_FILTER_NAME, C_FILTER_CLASS, C_FILTER_MULTI,
                     C_FILTER, C_ONCE, C_MULTIPLE, C_LOOK, C_PUSH, C_HURT, C_TELEPORT, C_GRAVITY, C_LEVEL, C_SCAPE_TRIGGER, C_POINT_TELEPORT, C_LANDMARK, C_DOOR, C_PROP_DOOR, C_LINEAR, C_BUTTON,
                     C_MOMENTARY, C_ROTATING, C_TRAIN, C_PLAT, C_PATH, C_BRUSH, C_WALL_TOGGLE, C_BREAK, C_PHYS, C_PROP, C_FADE, C_SHAKE, C_TEXT, C_MESSAGE, C_SOUND, C_SCAPE, C_SCAPE_TRIGGERABLE,
                      C_SCAPE_PROXY, C_SPRITE, C_LIGHT, C_SCENE, C_VEHICLE, C_PERSON, C_LADDER, C_THUMPER, C_BAR, C_TEMPLATE, C_MAKER,
                      C_PIECE };  // C_PIECE: of something broken (mapbreak.h), never in a file
inline Cls classOf(const std::string& c) {
    static const std::unordered_map<std::string, Cls> is = {
        {"logic_relay", C_RELAY}, {"logic_auto", C_AUTO}, {"logic_timer", C_TIMER}, {"logic_branch", C_BRANCH}, {"logic_branch_listener", C_LISTENER}, {"logic_compare", C_COMPARE}, {"logic_case", C_CASE},
        {"math_counter", C_COUNTER}, {"math_remap", C_REMAP}, {"multi_manager", C_MANAGER}, {"env_global", C_GLOBAL}, {"filter_activator_name", C_FILTER_NAME}, {"filter_activator_class", C_FILTER_CLASS},
        {"filter_multi", C_FILTER_MULTI}, {"trigger_once", C_ONCE}, {"trigger_multiple", C_MULTIPLE}, {"trigger_look", C_LOOK}, {"trigger_push", C_PUSH}, {"trigger_hurt", C_HURT},
        {"trigger_teleport", C_TELEPORT}, {"trigger_gravity", C_GRAVITY}, {"trigger_changelevel", C_LEVEL}, {"trigger_soundscape", C_SCAPE_TRIGGER}, {"point_teleport", C_POINT_TELEPORT},
        {"info_teleport_destination", C_PASSIVE}, {"info_landmark", C_LANDMARK}, {"func_door", C_DOOR}, {"func_door_rotating", C_DOOR}, {"prop_door_rotating", C_PROP_DOOR}, {"func_movelinear", C_LINEAR},
        {"momentary_door", C_LINEAR}, {"func_water_analog", C_LINEAR}, {"func_button", C_BUTTON}, {"func_rot_button", C_BUTTON}, {"momentary_rot_button", C_MOMENTARY}, {"func_rotating", C_ROTATING}, {"func_tracktrain", C_TRAIN},
        {"func_tanktrain", C_TRAIN}, {"func_train", C_TRAIN}, {"func_plat", C_PLAT}, {"func_platrot", C_PLAT}, {"path_track", C_PATH}, {"path_corner", C_PATH}, {"func_brush", C_BRUSH},
        {"func_wall", C_WALL_TOGGLE}, {"func_wall_toggle", C_WALL_TOGGLE}, {"func_illusionary", C_BRUSH}, {"func_breakable", C_BREAK}, {"func_breakable_surf", C_BREAK}, {"func_physbox", C_PHYS},
        {"func_physbox_multiplayer", C_PHYS}, {"prop_physics", C_PHYS}, {"prop_physics_multiplayer", C_PHYS}, {"prop_physics_override", C_PHYS}, {"item_item_crate", C_PHYS}, {"prop_dynamic", C_PROP}, {"prop_dynamic_override", C_PROP},
        {"prop_dynamic_ornament", C_PROP}, {"env_fade", C_FADE}, {"env_shake", C_SHAKE}, {"game_text", C_TEXT}, {"env_message", C_MESSAGE}, {"ambient_generic", C_SOUND}, {"env_soundscape", C_SCAPE},
        {"env_soundscape_triggerable", C_SCAPE_TRIGGERABLE}, {"env_soundscape_proxy", C_SCAPE_PROXY}, {"env_sprite", C_SPRITE}, {"env_lightglow", C_SPRITE}, {"env_glow", C_SPRITE},
        {"scripted_sequence", C_SCENE}, {"aiscripted_schedule", C_SCENE}, {"logic_choreographed_scene", C_SCENE}, {"worldspawn", C_PASSIVE}, {"info_target", C_PASSIVE}, {"info_null", C_PASSIVE},
        {"env_fog_controller", C_PASSIVE}, {"sky_camera", C_PASSIVE}, {"color_correction", C_PASSIVE}, {"env_sun", C_PASSIVE}, {"env_wind", C_PASSIVE}, {"shadow_control", C_PASSIVE},
        {"env_tonemap_controller", C_PASSIVE}, {"water_lod_control", C_PASSIVE}, {"trigger_transition", C_PASSIVE}, {"env_detail_controller", C_PASSIVE},
        {"func_useableladder", C_LADDER}, {"func_ladder", C_LADDER}, {"info_ladder_dismount", C_PASSIVE}, {"func_ladderendpoint", C_PASSIVE}, {"info_ladder", C_PASSIVE},  // laddercore.h
        {"prop_thumper", C_THUMPER}, {"prop_thumper_bar", C_BAR}, {"point_template", C_TEMPLATE}, {"env_entity_maker", C_MAKER}, {"prop_scalable", C_PROP}, {"prop_dynamic_playertouch", C_PROP},
        {"item_item_crate", C_PHYS}, {"item_crate", C_PHYS}, {"prop_physics_respawnable", C_PHYS}, {"item_healthcharger", C_PASSIVE}, {"item_suitcharger", C_PASSIVE}, {"item_ammo_crate", C_PASSIVE}};
    const auto it = is.find(c);
    if (it != is.end()) return it->second;
    if (!c.compare(0, 7, "filter_")) return C_FILTER;
    if (!c.compare(0, 5, "light") || !c.compare(0, 9, "newlight_")) return C_LIGHT;
    if (!c.compare(0, 12, "info_player_")) return C_PASSIVE;
    if (!c.compare(0, 13, "prop_vehicle_")) return C_VEHICLE;
    if (!c.compare(0, 11, "npc_turret_") || !c.compare(0, 11, "npc_sentry_") || c == "npc_combine_camera") return C_PASSIVE;  // machines that stand there switched off
    if (!c.compare(0, 4, "npc_")) return C_PERSON;
    if (!c.compare(0, 5, "item_") || !c.compare(0, 7, "weapon_")) return C_PROP;
    if (!c.compare(0, 12, "prop_physics") || !c.compare(0, 12, "func_physbox")) return C_PHYS;
    if (!c.compare(0, 12, "prop_dynamic")) return C_PROP;
    return C_OTHER;
}
inline bool isTrigger(Cls c) { return c >= C_ONCE && c <= C_SCAPE_TRIGGER; }

struct Out { std::string on, to, in, arg; float delay = 0; int times = -1; };
struct Vol { V lo, hi; std::vector<std::pair<V, float>> planes; };
enum MoveType : uint8_t { M_NONE, M_SLIDE, M_TURN, M_SPIN, M_TRACK, M_PLATROT };
struct Move {
    MoveType type = M_NONE;
    V dir, pivot, axis = v3(0, 0, 1);
    float dist = 0, deg = 0, speed = 0, start = 0, wait = 4, max = 0, accel = 0, startSpeed = 0, height = 0, wheels = 0;
    bool twoWay = false, on = false;
    int only = 0, orient = 1, first = -1;
};
enum DoorState : uint8_t { D_SHUT, D_OPENING, D_OPEN, D_CLOSING };
struct Ent {
    int id = 0, parent = kNobody, part = 0, skin = 0, skin0 = 0, light = -1;
    Cls c = C_OTHER;
    uint32_t flags = 0;
    std::string cls, name;
    V pos;
    float heading = 0;
    Xf rot;  // its angles
    Move m;
    std::vector<Vol> vol;
    std::vector<Out> out;
    std::unordered_map<std::string, std::string> kv;
    // now
    bool dead = false, off = false, locked = false, inside = false, armed = true, hidden = false, nosolid = false, spent = false, moving = false, on = false, high = false;
    DoorState door = D_SHUT;
    float s = 0, sign = 1, vel = 0, goal = 0, value = 0, other = 0, health = 0;  // s: how far along its move (0..1), or degrees (spin), or metres (track)
    double at = -1, until = 0;  // its next own thought; busy until
    int from = -1, next = -1;   // a train's points
    uint8_t ahead = 0;          // a way back you came out in front of: 1 not driven through yet, 2 in it
    int act = kNobody;          // who set it off last
    std::vector<int> order;     // logic_case
    bool drawn = true;          // its part is in the drawn file
    bool later = false;         // not there until a point_template makes it
    int of = -1;                // the thing this is a moving bit of
    std::vector<float> beat;    // a thumper's bar: how far up it is, frame by frame
    float round = 0, hitAt = 0, topAt = 0;  // a thumper: seconds a beat, and when in it (0..1) it hits and turns
    bool awake = false;         // a loose thing that moves (loose())
    V gone, speed;              // how far it went from its place, and how fast it goes
    float still = 0, turning = 0;
    Xf tilt;                    // and how it lies (only the turn, about pos): only a stand-in tips it over
    bool tilted = false, body = false, tried = false, told = false;  // body: a stand-in of the game moves it (maploose.h), not looseTick; tried: not again till it slept
    float mass = 0;             // kg, 0: not known
    V lo, hi;                   // its box in its own axes, from pos; lo = hi: not known
    int kind = -1, piece = -1;  // what it breaks into (World::kinds); a piece: which (World::chunks)
    std::string surf;           // what it is made of
    float hp = 0, reach = 0, size = 1;  // health at the start; how far its box goes from pos; a piece that goes shrinks
    bool crash = true;          // being run into hurts it
    double burnt = 0, pass = 0, bumpAt = 0;  // on fire: when it goes; pushed by a car: not solid till then; not hurt by a car again till then
    V spin;                     // a piece: degrees a second
    int over = 0;               // a piece: the moving part it lies on
    uint32_t born = 0;
    int under = -2;             // what a sleeping one lies on: another thing with a part, -1 the map itself (or nothing), -2 not looked yet
    Xf underWas, on_;            // where that was then, and how this lies on it
    std::string str(const char* k) const { const auto it = kv.find(k); return it == kv.end() ? std::string() : it->second; }
    float num(const char* k, float els = 0) const { const auto it = kv.find(k); return it == kv.end() || it->second.empty() ? els : number(it->second); }
    bool has(const char* k) const { return kv.count(k) != 0; }
};
// What a thing breaks into (mapbreak.h; the file's "breaks")
struct Chunk { int part = 0, skin = 0; V lo, hi; float kg = 1; std::string surf; };
struct Spot { int chunk = 0; V at; float fade = 0, burst = 0; };
struct Kind { std::string surf, snd; float hurt[3] = {1, 1, 1}; std::vector<Spot> pieces; std::vector<int> any; int count = 0, fire = 0; float life = 0, blast = 0, radius = 0; bool late = false, touchy = false; };
struct Surf { std::string hard, soft; };
struct Fade { float in = 1, hold = 0; uint32_t rgba = 0xFF; bool from = false, stay = false; };
struct You {  // the player this tick, in the map's frame
    bool there = false, car = false, use = false, held = false, shot = false;  // use: E went down; held: E is down; shot: a gun went off
    V mid, feet, eye, look = v3(0, 1, 0), v;
    V nose;  // from its middle to its front end: a vehicle touches a way out with its whole length
    float dt = 0;
};
enum SoundDo { S_PLAY, S_STOP, S_VOLUME, S_PITCH, S_LOOP };
struct Host {
    virtual ~Host() {}
    virtual void say(const char*) {}
    virtual bool blocked(int /*part*/, const Xf& /*next*/) { return false; }
    virtual int under() { return 0; }                             // the part you stand on
    virtual bool clear(V, V) { return true; }                     // no wall of the map between
    virtual bool ground(V, float /*up*/, float /*down*/, V*) { return false; }  // the map's floor under a point
    virtual bool bounds(int /*part*/, V* /*lo*/, V* /*hi*/) { return false; }  // its box at rest
    virtual int onPart(int /*part*/, V, float /*up*/, float /*down*/, V*) { return -1; }  // the top of a part at rest under a point: 1 there, 0 none there, -1 its shape isn't known
    virtual int partBelow(V, float /*up*/, float /*down*/, V*) { return 0; }  // the solid moving part under a point (ground() knows only the map itself)
    virtual int partBetween(V, V) { return 0; }                    // the first solid moving part between
    virtual int below(V, float /*up*/, float /*down*/, int /*but this part*/, float* /*z*/) { return -1; }  // what is under a point: a part, 0 the map's floor, -1 nothing, -2 can't be told yet
    virtual void teleport(V /*feet*/, float /*heading*/, bool /*turn*/) {}
    virtual void push(V /*velocity*/) {}
    virtual void hurt(float) {}
    virtual void level(const std::string& /*map*/, const std::string& /*landmark*/) {}
    virtual void fade(const Fade&) {}
    virtual void shake(float /*amount*/, float /*seconds*/) {}
    virtual void text(const std::string&, float /*seconds*/, uint32_t /*rgba*/) {}
    virtual void light(int /*line*/, bool) {}
    virtual void sound(int /*ent*/, SoundDo, const std::string& /*name*/, float /*v*/) {}
    virtual void scape(int /*ent, -1 none*/) {}
    virtual void boom(V, float /*damage, 100: a whole life*/, float /*radius, m*/) {}
    virtual void burn(V) {}
    virtual void locked(int /*ent*/) {}                            // E at a door that doesn't open by hand
};
struct Event { double at; uint64_t no; int deep; int target; std::string to, in, arg; int act, caller; };
struct Later { bool operator()(const Event& a, const Event& b) const { return a.at != b.at ? a.at > b.at : a.no > b.no; } };
struct PartNow { int ent = 0, part = 0, skin = 0; Xf m; bool hidden = false, solid = true, moving = false, rest = true; };

class World {
public:
    std::vector<Ent> e;
    std::map<std::string, V> landmarks;
    std::string mapName;
    std::vector<std::string> recent;                    // what happened last (the debug list)
    std::map<std::string, int> unknown;                 // class -> how many
    std::unordered_map<std::string, int>* globals = nullptr;  // env_global, kept from map to map: 0 off, 1 on, 2 dead
    double now = 0;
    uint64_t ran = 0, dropped = 0, slowed = 0;
    int parts = 0;
    bool skipScenes = true, viaLandmark = false;
    std::set<int> asked;                                // what makes people, and was told to: for standcore.h, nothing here goes by it
    std::string cameFrom;                               // the map you came from: its way back doesn't take you at once
    You you;

    // ---- Reading ----
    // "" or why not. A field that is wrong is left out; only a file that isn't one is refused
    std::string load(const std::string& text) {
        mjson::Value v;
        if (const char* why = mjson::open(text, "RYKERS ENTS", &v)) return why;
        const mjson::Value* list = v.get("ents");
        if (!list || !list->is(mjson::ARR)) return "it has no list of entities";
        if (list->arr.size() > size_t(kMostEnts)) return "it has too many entities";
        mapName = v.s("map");
        if (const mjson::Value* l = v.get("landmarks"))
            for (const auto& p : l->obj) { V at; if (vec(&p.second, &at)) landmarks[low(p.first)] = at; }
        readBreaks(v);
        std::vector<std::string> parents;
        e.reserve(list->arr.size());
        for (const mjson::Value& j : list->arr) {
            if (!j.is(mjson::OBJ)) continue;
            Ent x;
            x.id = j.i("id", int(e.size())), x.cls = low(j.s("class")), x.name = low(j.s("name"));
            x.c = classOf(x.cls);
            vec(j.get("pos"), &x.pos);
            float q[4] = {0, 0, 0, 1};
            if (const mjson::Value* r = j.get("rot"))
                if (r->arr.size() == 4) {
                    float n = 0;
                    for (int k = 0; k < 4; ++k) q[k] = float(r->arr[k].num), n += q[k] * q[k];
                    if (fabsf(n - 1) < .05f) x.rot = fromQuat(q);
                }
            x.heading = j.f("heading"), x.flags = uint32_t(j.i("flags"));
            x.part = j.i("part");
            if (x.part < 0 || x.part > kMostPart) x.part = 0;
            if (const mjson::Value* d = j.get("drawn")) x.drawn = d->num != 0;
            x.skin = x.skin0 = std::max(0, std::min(255, j.i("skin")));
            x.light = j.i("light", -1);
            if (const mjson::Value* k = j.get("kv"))
                for (const auto& p : k->obj) if (p.second.is(mjson::STR)) x.kv[low(p.first)] = p.second.str;
            if (const mjson::Value* o = j.get("out"))
                for (const mjson::Value& w : o->arr) {
                    Out u;
                    u.on = low(w.s("on")), u.to = low(w.s("to")), u.in = low(w.s("in")), u.arg = w.s("arg"), u.delay = std::max(0.f, w.f("delay")), u.times = w.i("times", -1);
                    if (!u.on.empty() && !u.to.empty()) x.out.push_back(std::move(u));
                }
            if (const mjson::Value* o = j.get("vol"))
                for (const mjson::Value& w : o->arr) {
                    Vol u;
                    if (!vec(w.get("lo"), &u.lo) || !vec(w.get("hi"), &u.hi)) continue;
                    if (const mjson::Value* pl = w.get("planes"))
                        for (const mjson::Value& f : pl->arr) if (f.arr.size() == 4) u.planes.push_back({v3(float(f.arr[0].num), float(f.arr[1].num), float(f.arr[2].num)), float(f.arr[3].num)});
                    x.vol.push_back(std::move(u));
                }
            if (const mjson::Value* m = j.get("move")) move(*m, &x);
            x.later = j.i("later") != 0, x.of = j.i("of", -1);
            if (const mjson::Value* b = j.get("beat"); b && b->is(mjson::OBJ)) {
                const float fps = b->f("fps"), n = b->f("n");
                x.round = fps >= 1 && n >= 2 && n <= 400 ? (n - 1) / fps : 0, x.hitAt = b->f("hit"), x.topAt = b->f("top");
                vec(b->get("dir"), &x.m.dir);
                if (const mjson::Value* a = b->get("at"); a && a->arr.size() <= 400) for (const mjson::Value& f : a->arr) x.beat.push_back(std::max(-100.f, std::min(100.f, float(f.num))));
            }
            if (const mjson::Value* f = j.get("phys")) {  // optional: out of its model's .phy
                V lo, hi;
                if (f->is(mjson::OBJ)) x.mass = std::max(0.f, std::min(50000.f, f->f("mass")));
                if (f->is(mjson::OBJ) && vec(f->get("lo"), &lo) && vec(f->get("hi"), &hi) && hi.x > lo.x && hi.y > lo.y && hi.z > lo.z) x.lo = lo, x.hi = hi;
                if (f->is(mjson::OBJ)) x.surf = low(f->s("surf"));
                if (const float by = x.num("massscale"); by > 0) x.mass = std::min(50000.f, x.mass * by);  // the file has the model's own
            }
            readBrk(j, &x);
            if (!x.cls.compare(0, 12, "func_physbox")) x.flags = (x.flags & 0x1000 ? 1u : 0u) | (x.flags & 0x8000 ? 8u : 0u);  // a loose brush has numbers of its own for "asleep" and "motion off": from here on as a prop
            parents.push_back(low(j.s("parent")));
            parts += x.part > 0;
            e.push_back(std::move(x));
        }
        for (size_t i = 0; i < e.size(); ++i) {
            if (!e[i].name.empty()) names_[e[i].name].push_back(int(i));
            byClass_[e[i].cls].push_back(int(i));
        }
        for (Ent& x : e) {
            if (x.of < 0) continue;
            const int id = x.of;
            x.of = -1;
            for (size_t k = 0; k < e.size() && x.c == C_BAR; ++k) if (e[k].id == id && e[k].c == C_THUMPER) { x.of = int(k), e[k].order.push_back(int(&x - e.data())); break; }
        }
        for (size_t i = 0; i < e.size(); ++i)
            if (!parents[i].empty()) {
                const auto it = names_.find(parents[i].substr(0, parents[i].find(',')));
                if (it != names_.end() && it->second[0] != int(i)) e[i].parent = it->second[0];
            }
        for (size_t i = 0; i < e.size(); ++i) {  // a loop of parents is cut, and one that is too deep
            int p = e[i].parent, n = 0;
            while (p >= 0 && p != int(i) && ++n < kMostParents) p = e[size_t(p)].parent;
            if (p >= 0) e[i].parent = kNobody;
        }
        return "";
    }
    // The map begins: everything as it starts, then logic_auto
    void start(Host& h) {
        h_ = &h, now = 0;
        for (size_t i = 0; i < e.size(); ++i) e[i].later ? void(e[i].dead = true) : begin(int(i));
        breakBegin();
        for (size_t i = 0; i < e.size(); ++i) if (e[i].c == C_TRAIN) trainBegin(int(i));
        for (size_t i = 0; i < e.size(); ++i)
            if (e[i].c == C_AUTO) {
                Ent& x = e[i];
                const std::string g = low(x.str("globalstate"));
                if (!g.empty() && global(g) != 1) continue;
                fire(int(i), "onmapspawn", kNobody);
                fire(int(i), viaLandmark ? "onmaptransition" : "onnewgame", kNobody);
                if (x.flags & 1) x.dead = true;
            }
        settle();
        for (const Ent& x : e) if (x.c == C_OTHER || x.c == C_PERSON || x.c == C_VEHICLE) ++unknown[x.cls];
        for (int i = 0; i < int(e.size()); ++i) if (thinks(e[size_t(i)])) live_.push_back(i);
    }
    // One tick: what you do, what thinks by itself, then the events that are due
    void tick(Host& h, const You& y) {
        const V last = you.mid;
        const bool was = you.there;
        h_ = &h, you = y;
        const float dt = std::max(0.f, std::min(.1f, y.dt));
        from_ = was && you.there && mcore::len(you.mid - last) < 2 + mcore::len(you.v) * dt * 3 ? last : you.mid;  // farther: you were put somewhere, that is no way through
        now += dt, ++tick_;
        place_.clear();
        if (you.there) hands();
        for (const int i : live_) if (!e[size_t(i)].dead) think(i, dt);
        lying();
        if (you.there) scapes();
        breaking();
        int n = 0;
        size_t reached = 0;
        while (!queue_.empty() && n < kMostEvents && reached < kMostReached) {
            const Event& top = queue_.top();
            if (top.at > now || (top.deep >= kMostDeep && top.no > lastTick_)) break;
            Event ev = top;
            queue_.pop();
            if (ev.deep >= kMostDeep) ev.deep = 0;
            ++n, ++ran;
            reached += deliver(ev);
        }
        if (n == kMostEvents || reached >= kMostReached) ++slowed;
        lastTick_ = no_;
    }
    size_t waiting() const { return queue_.size(); }

    // ---- Where things are ----
    Xf at(int i) {  // rest -> now
        const auto it = place_.find(i);
        if (it != place_.end()) return it->second;
        Xf o = own(e[size_t(i)]);
        if (const auto b = base_.find(i); b != base_.end()) o = o * b->second;  // given another parent on the way (attach)
        if (e[size_t(i)].parent >= 0) o = at(e[size_t(i)].parent) * o;
        return place_[i] = o;
    }
    V posOf(int i) { return i == kYou ? you.feet : at(i).to(e[size_t(i)].pos); }
    float headingOf(int i) {
        const V f = at(i).turn(e[size_t(i)].rot.turn(v3(0, 1, 0)));
        return fabsf(f.x) + fabsf(f.y) < 1e-4f ? e[size_t(i)].heading : atan2f(-f.x, f.y) / kDeg;
    }
    // Every part that isn't as the file draws it, or that has to be solid: for Vodka and the floor
    void partsNow(std::vector<PartNow>* to) {
        to->clear();
        for (size_t i = 0; i < e.size(); ++i) {
            const Ent& x = e[i];
            if (!x.part) continue;
            PartNow p;
            p.ent = int(i), p.part = x.part, p.skin = x.skin, p.hidden = x.dead || x.hidden, p.solid = !p.hidden && !x.nosolid && !x.body && x.pass <= now;  // body: its stand-in is the solid one
            p.m = at(int(i)), p.rest = same(p.m, Xf()), p.moving = moves(int(i));
            to->push_back(p);
        }
    }
    // The drawing at rest (Map Life off, or a Vodka that can't move parts): what is drawn there holds you, lifts and floors too. Never a door: nobody is locked in
    bool solidAtRest(int i) const {
        const Ent& x = e[size_t(i)];
        for (int n = 0, p = i; p >= 0 && n <= kMostParents; ++n, p = e[size_t(p)].parent) if (e[size_t(p)].c == C_DOOR || e[size_t(p)].c == C_PROP_DOOR || e[size_t(p)].cls == "momentary_door") return false;
        switch (x.c) {
            case C_BUTTON: return !(x.cls == "func_rot_button" && x.flags & 1);
            case C_ROTATING: return !(x.flags & 64);
            case C_BRUSH: return x.num("startdisabled") == 0 && x.num("solidity") != 1 && x.cls != "func_illusionary";
            case C_WALL_TOGGLE: return !(x.cls == "func_wall_toggle" && x.flags & 1);
            case C_PROP: return x.num("startdisabled") == 0 && !(x.has("solid") && x.num("solid") == 0);
            case C_SPRITE: return false;
            default: return true;
        }
    }
    bool moves(int i) const { for (int n = 0; i >= 0 && n < kMostParents; ++n, i = e[size_t(i)].parent) if (e[size_t(i)].moving) return true; return false; }
    bool inside(int i, V p) {
        const V q = e[size_t(i)].parent >= 0 || e[size_t(i)].m.type != M_NONE ? at(i).back(p) : p;
        for (const Vol& v : e[size_t(i)].vol) {
            if (q.x < v.lo.x || q.y < v.lo.y || q.z < v.lo.z || q.x > v.hi.x || q.y > v.hi.y || q.z > v.hi.z) continue;
            if (std::all_of(v.planes.begin(), v.planes.end(), [&](const std::pair<V, float>& f) { return mcore::dot(f.first, q) <= f.second + .001f; })) return true;
        }
        return false;
    }

    bool crosses(int i, V a, V b) {  // the way from a to b goes through it, however thin it is
        const Ent& x = e[size_t(i)];
        if (x.parent >= 0 || x.m.type != M_NONE) { const Xf m = at(i); a = m.back(a), b = m.back(b); }
        const V d = b - a;
        for (const Vol& v : x.vol) {
            float t0 = 0, t1 = 1;
            const auto cut = [&](V n, float edge) {  // what is left of the way on the inside of that plane
                const float p = mcore::dot(n, a) - edge - .001f, q = mcore::dot(n, d);
                if (std::fabs(q) < 1e-9f) return p <= 0;
                if (q > 0) t1 = std::min(t1, -p / q); else t0 = std::max(t0, -p / q);
                return t0 <= t1;
            };
            if (cut(v3(1, 0, 0), v.hi.x) && cut(v3(-1, 0, 0), -v.lo.x) && cut(v3(0, 1, 0), v.hi.y) && cut(v3(0, -1, 0), -v.lo.y) && cut(v3(0, 0, 1), v.hi.z) && cut(v3(0, 0, -1), -v.lo.z) &&
                std::all_of(v.planes.begin(), v.planes.end(), [&](const std::pair<V, float>& f) { return cut(f.first, f.second); })) return true;
        }
        return false;
    }

    // ---- Outputs and inputs ----
    void fire(int i, const char* on, int act, const std::string& value = std::string()) {
        Ent& x = e[size_t(i)];
        for (Out& o : x.out) {
            if (!o.times || o.on != on) continue;
            if (o.times > 0) --o.times;
            add(o.to, o.in, o.arg.empty() ? value : o.arg, o.delay, act, i);
        }
    }
    void add(const std::string& to, const std::string& in, const std::string& arg, float delay, int act, int caller, int target = kNobody) {
        if (queue_.size() >= kMostWaiting) {
            if (!dropped++) say("too many events wait: the newest are dropped (a loop in the map)");
            return;
        }
        queue_.push({now + delay, ++no_, delay > 0 ? 0 : deep_ + 1, target, to, in, arg, act, caller});
    }
    // From outside (a test, a gun): as if a thing sent it
    void send(const std::string& to, const std::string& in, const std::string& arg = std::string(), int act = kYou) { add(low(to), low(in), arg, 0, act, kNobody); }
    void find(const std::string& to, int act, int caller, std::vector<int>* v) const {
        v->clear();
        if (to.empty()) return;
        if (to[0] == '!') {
            const int i = to == "!self" || to == "!caller" ? caller : to == "!activator" ? act : to == "!player" ? kYou : kNobody;
            if (i != kNobody) v->push_back(i);
            return;
        }
        if (to.back() == '*') {
            const std::string b = to.substr(0, to.size() - 1);
            for (auto it = names_.lower_bound(b); it != names_.end() && !it->first.compare(0, b.size(), b); ++it) v->insert(v->end(), it->second.begin(), it->second.end());
            return;
        }
        if (const auto it = names_.find(to); it != names_.end()) { *v = it->second; return; }
        if (to == "player") { v->push_back(kYou); return; }
        if (const auto it = byClass_.find(to); it != byClass_.end()) *v = it->second;
    }
    void shot(V from, V dir, float damage = 20) {  // a gun of yours went off: the nearest thing that can break
        float best = 200;
        const int i = aimed(from, dir, 200, [](const Ent& x) { return x.c == C_BREAK || x.c == C_PHYS || (x.c == C_PROP && x.kind >= 0) || (x.c == C_BUTTON && x.flags & 512); }, &best);
        if (i == kNobody || !h_->clear(from, from + dir * std::max(0.f, best - .1f))) return;
        if (e[size_t(i)].c == C_BUTTON) press(i, kYou);
        else {
            if (e[size_t(i)].c == C_PHYS) wake(i, dir * 2.5f + v3(0, 0, .6f));
            if (!(e[size_t(i)].flags & 1 && e[size_t(i)].c == C_BREAK) && e[size_t(i)].health > 0) hit(i, damage, kYou, H_BULLET, dir * 1.5f);
        }
    }
    // ---- For the stand-ins (maploose.h) ----
    bool looseOn = true;
    bool mayTumble(int i) { return e[size_t(i)].c == C_PHYS && mayMove(i); }
    bool mayTake(int i) {  // by a weapon: what the map holds and what is too heavy to be pushed as well, but nothing that is part of something else
        const Ent& x = e[size_t(i)];
        return x.c == C_PHYS && x.part && x.parent < 0 && !x.hidden && !x.dead;
    }
    void bump(int i, V v) { wake(i, v); }
    void take(int i) {  // a stand-in has it from now on
        Ent& x = e[size_t(i)];
        if (!x.awake) x.awake = true, ++awake_, fire(i, "onawakened", kYou);
        x.body = x.on = true, x.flags &= ~8u;
    }
    void give(int i, V v) { Ent& x = e[size_t(i)]; if (x.body) x.body = false, x.tried = true, x.speed = v, x.turning = 0, x.still = 0; }  // and here it is again
    void rest(int i) { sleep(i); if (V lo, hi, g; e[size_t(i)].c == C_PIECE && boxOf(i, &lo, &hi)) e[size_t(i)].over = h_->partBelow(v3((lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, lo.z), .3f, .1f, &g); }
    void setPose(int i, const Xf& m, V v) {
        Ent& x = e[size_t(i)];
        Xf o = m;
        if (const auto b = base_.find(i); b != base_.end()) o = m * inverse(b->second);
        x.gone = o.to(x.pos) - x.pos, x.s = 0, x.tilt = o, x.tilt.t = V(), x.tilt.t = x.pos - x.tilt.turn(x.pos), x.tilted = true;
        x.speed = v, x.moving = x.body && mcore::len(v) > .02f;
        place_.erase(i);
    }
    void home(int i) { Ent& x = e[size_t(i)]; if (x.c == C_PIECE) return pieceGone(i); x.gone = V(), x.s = 0, x.tilt = Xf(), x.tilted = false, place_.erase(i), sleep(i); }
    void lay(int i) {  // nobody looks after it any more: flat on the ground below it, else back in its place
        V lo, hi, g;
        lean(i, 1);
        if (!boxOf(i, &lo, &hi) || !h_->ground(v3((lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, lo.z), .5f, 100, &g)) return home(i);
        e[size_t(i)].gone.z += g.z - lo.z, place_.erase(i), sleep(i);
    }
    void knock(int i, float by, bool thrown = false) {  // its speed changed at once by so much; thrown: by a weapon of yours, a moment ago
        Ent& x = e[size_t(i)];
        landed(i, by);
        if (x.c != C_PHYS || x.health <= 0) return;
        const Kind* k = kindOf(x);
        if (thrown && k && k->touchy && by > 4) destroy(i, kYou);
        else if (by > 7 && x.crash) hit(i, (by - 7) * 6 + 10, kYou, H_CLUB);
    }
    void remove(int i) { Ent& x = e[size_t(i)]; sleep(i), x.dead = x.hidden = true; }  // the Remover: till the map is loaded again
    int aimedLoose(V from, V dir, float reach) {  // the loose thing on the line, unless a wall of the map is before it
        float d = reach;
        const int i = aimed(from, dir, reach, [](const Ent& x) { return x.c == C_PHYS && x.part && x.parent < 0; }, &d);
        return i != kNobody && h_->clear(from, from + dir * std::max(0.f, d - .1f)) ? i : kNobody;
    }
    bool boxNow(int i, V* lo, V* hi) { return boxOf(i, lo, hi); }
#include "mapbreak.h"
public:
    int lookedAt(float reach = 2) {  // the door or button that E would work
        return aimed(you.eye, you.look, reach, [](const Ent& x) { return usable(x); }, nullptr);
    }

private:
    std::map<std::string, std::vector<int>> names_;
    std::unordered_map<std::string, std::vector<int>> byClass_;
    std::vector<int> live_;
    std::priority_queue<Event, std::vector<Event>, Later> queue_;
    std::unordered_map<int, Xf> place_;
    std::set<std::string> said_;
    Host* h_ = nullptr;
    uint64_t no_ = 0, lastTick_ = 0, tick_ = 0;
    V from_, start_;       // where you were a tick ago; where you were at the first look at the ways out
    std::set<int> began_;  // ways out looked at once
    int deep_ = 0, scape_ = kNobody, held_ = kNobody;
    double scapeAt_ = 0;
    uint32_t rnd_ = 0x9E3779B9u;

    void say(const std::string& s) { h_->say(s.c_str()); }
    void once(const std::string& what) { if (said_.size() < 200 && said_.insert(what).second) say(what); }
    void note(const Ent& x, const char* what) {
        if (recent.size() >= 12) recent.erase(recent.begin());
        recent.push_back((x.name.empty() ? x.cls : x.name + " (" + x.cls + ")") + ": " + what);
    }
    float roll(float lo, float hi) { rnd_ ^= rnd_ << 13, rnd_ ^= rnd_ >> 17, rnd_ ^= rnd_ << 5; return lo + (hi - lo) * float(rnd_ % 10000) / 9999; }
    static bool vec(const mjson::Value* v, V* to) {
        if (!v || v->arr.size() != 3) return false;
        const V a = v3(float(v->arr[0].num), float(v->arr[1].num), float(v->arr[2].num));
        return mcore::fin(a) && fabsf(a.x) + fabsf(a.y) + fabsf(a.z) < 1e5f ? (*to = a, true) : false;
    }
    static void move(const mjson::Value& j, Ent* x) {
        Move& m = x->m;
        const std::string t = j.s("type");
        m.type = t == "slide" ? M_SLIDE : t == "turn" ? M_TURN : t == "spin" ? M_SPIN : t == "track" ? M_TRACK : t == "platrot" ? M_PLATROT : M_NONE;
        m.pivot = x->pos;
        vec(j.get("dir"), &m.dir), vec(j.get("pivot"), &m.pivot), vec(j.get("axis"), &m.axis);
        if (mcore::len(m.axis) < .1f) m.axis = v3(0, 0, 1);
        m.dist = j.f("dist"), m.deg = j.f("deg"), m.speed = fabsf(j.f("speed")), m.start = std::max(0.f, std::min(1.f, j.f("start"))), m.wait = j.f("wait", 4);
        m.max = j.f("max"), m.accel = j.f("accel"), m.startSpeed = j.f("start_speed"), m.height = j.f("height"), m.wheels = j.f("wheels");
        m.twoWay = j.i("two_way") != 0, m.on = j.i("on") != 0, m.only = j.i("only"), m.orient = j.i("orient", 1), m.first = j.i("first", -1);
        if (m.speed <= 0 && m.type != M_TRACK) m.speed = m.type == M_TURN ? 100.f : 2.54f;
        if (m.type == M_SLIDE && fabsf(m.dist) < 1e-4f) m.dist = 0;
    }
    int global(const std::string& g) const { if (!globals) return 0; const auto it = globals->find(g); return it == globals->end() ? 0 : it->second; }
    static bool usable(const Ent& x) {
        if (x.dead || x.hidden) return false;
        if (x.c == C_PROP_DOOR) return !(x.flags & 32768);
        if (x.c == C_DOOR) return (x.flags & 256) != 0;
        if (x.c == C_BUTTON) return (x.flags & 1024) != 0 || !(x.flags & (256 | 512));
        return x.c == C_MOMENTARY;
    }
    static bool thinks(const Ent& x) {
        switch (x.c) {
            case C_TIMER: case C_ONCE: case C_MULTIPLE: case C_LOOK: case C_PUSH: case C_HURT: case C_TELEPORT: case C_LEVEL: case C_SCAPE_TRIGGER: case C_DOOR: case C_PROP_DOOR: case C_LINEAR:
            case C_BUTTON: case C_MOMENTARY: case C_ROTATING: case C_TRAIN: case C_PLAT: case C_SCENE: case C_BREAK: case C_PHYS: case C_THUMPER: case C_PIECE: return true;
            default: return false;
        }
    }

    // ---- Where one thing is by its own move ----
    Xf own(const Ent& x) {
        const Move& m = x.m;
        if ((x.c == C_PHYS || x.c == C_PIECE) && (x.tilted || x.s != 0 || mcore::len(x.gone) > 0)) {
            const Xf o = slid(x.gone) * turnAbout(x.pos, v3(0, 0, 1), x.s);
            return x.tilted ? o * x.tilt : o;
        }
        if (x.c == C_BAR && x.of >= 0 && x.beat.size() > 1) {
            const float f = std::max(0.f, std::min(1.f, e[size_t(x.of)].s)) * float(x.beat.size() - 1);
            const size_t k = std::min(size_t(f), x.beat.size() - 2);
            return slid(m.dir * (x.beat[k] + (x.beat[k + 1] - x.beat[k]) * (f - float(k))));
        }
        switch (m.type) {
            case M_SLIDE: return slid(m.dir * (m.dist * x.s));
            case M_TURN: return turnAbout(m.pivot, m.axis, m.deg * x.s * x.sign);
            case M_SPIN: return turnAbout(m.pivot, m.axis, x.s);
            case M_PLATROT: return slid(m.dir * (m.dist * x.s)) * turnAbout(m.pivot, m.axis, m.deg * x.s);
            case M_TRACK: return trainAt(x);
            default: return Xf();
        }
    }

    // ---- Trains: along their points ----
    int pointAfter(int i) const {
        if (i < 0) return -1;
        const auto it = names_.find(low(e[size_t(i)].str("target")));
        if (it == names_.end()) return -1;
        for (const int k : it->second) if (e[size_t(k)].c == C_PATH && k != i) return k;
        return -1;
    }
    int pointBefore(int i) const {
        if (i < 0 || e[size_t(i)].name.empty()) return -1;
        for (size_t k = 0; k < e.size(); ++k) if (e[k].c == C_PATH && int(k) != i && low(e[k].str("target")) == e[size_t(i)].name) return int(k);
        return -1;
    }
    float leg(const Ent& x) const { return x.from >= 0 && x.next >= 0 ? mcore::len(e[size_t(x.next)].pos - e[size_t(x.from)].pos) : 0; }
    V along(const Ent& x, float d) const {  // d metres past where it is, over the coming points
        int a = x.from, b = x.next;
        float s = x.s + d;
        for (int n = 0; a >= 0 && b >= 0 && n < 8; ++n) {
            const V p = e[size_t(a)].pos, q = e[size_t(b)].pos;
            const float l = mcore::len(q - p);
            if (s <= l || pointAfter(b) < 0) return l < 1e-4f ? q : p + (q - p) * (std::min(s, l + .01f) / l);
            s -= l, a = b, b = pointAfter(b);
        }
        return a >= 0 ? e[size_t(a)].pos : x.pos;
    }
    Xf trainAt(const Ent& x) const {
        if (x.from < 0) return Xf();
        const V p = along(x, 0), to = p + v3(0, 0, x.m.height);
        Xf o;
        V d = v3(0, 0, 0);
        if (x.m.orient && x.next >= 0) d = x.m.orient == 2 && x.m.wheels > .1f ? along(x, x.m.wheels) - p : e[size_t(x.next)].pos - e[size_t(x.from)].pos;
        if (x.flags & 1) d.z = 0;  // it never tilts
        if (mcore::len(d) > .01f) {  // its model points the other way
            const V y = mcore::unit(d) * -1, side = mcore::cross(y, v3(0, 0, 1));
            if (mcore::len(side) > .01f) {
                const V a = mcore::unit(side), z = mcore::cross(a, y);
                Xf t;
                const float m[3][3] = {{a.x, y.x, z.x}, {a.y, y.y, z.y}, {a.z, y.z, z.z}};
                memcpy(t.r, m, sizeof m);
                Xf back = inverse(x.rot);
                back.t = V();
                o = t * back;
            }
        }
        o.t = to - o.turn(x.m.pivot);
        return o;
    }
    void trainBegin(int i) {
        Ent& x = e[size_t(i)];
        if (x.m.type != M_TRACK) return;
        for (size_t k = 0; k < e.size() && x.m.first >= 0; ++k) if (e[k].id == x.m.first && e[k].c == C_PATH) x.from = int(k);
        if (x.from < 0)
            if (const auto it = names_.find(low(x.str("target"))); it != names_.end()) for (const int k : it->second) if (e[size_t(k)].c == C_PATH) { x.from = k; break; }
        x.next = pointAfter(x.from), x.s = 0, x.sign = 1;
        if (x.m.startSpeed > 0) x.vel = x.m.startSpeed, x.on = true;
        else if (x.cls == "func_train" && x.name.empty()) x.vel = x.m.speed, x.on = true;  // one without a name goes by itself
    }
    void trainStop(int i) { Ent& x = e[size_t(i)]; if (x.on) x.on = false, x.moving = false, note(x, "stops"); }
    void trainGo(int i, float speed, float way, int act) {
        Ent& x = e[size_t(i)];
        if (speed <= 0) return trainStop(i);
        const bool was = x.on;
        x.vel = speed, x.sign = way, x.on = true;
        if (!was) note(x, "goes"), fire(i, "onstart", act);
    }
    void trainTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        x.moving = x.on && now >= x.until && x.from >= 0;
        if (!x.moving) return;
        float d = x.vel * dt;
        for (int n = 0; n < 16 && d > 0; ++n) {
            if (x.sign > 0) {
                const float left = leg(x) - x.s;
                if (x.next < 0) return trainEnd(i);
                if (d < left) { x.s += d; return; }
                d -= std::max(0.f, left);
                x.from = x.next, x.next = pointAfter(x.from), x.s = 0;
                if (!pass(i, x.from)) return;
            } else {
                if (d < x.s) { x.s -= d; return; }
                d -= x.s;
                x.s = 0;
                const int at = x.from, b = pointBefore(x.from);
                if (!pass(i, at)) return;
                if (b < 0) return trainEnd(i);
                x.next = at, x.from = b, x.s = leg(x);
            }
        }
    }
    void trainEnd(int i) { trainStop(i), fire(i, "onarrivedatdestinationnode", i); }
    bool pass(int i, int k) {  // the train i is at the point k; false: it doesn't go on now
        Ent &x = e[size_t(i)], &p = e[size_t(k)];
        fire(k, "onpass", i);
        fire(i, "onnextpoint", i), fire(i, "onnext", i);
        const float v = p.num("speed") * kInch, w = p.num("wait");
        if (v > 0) x.vel = v;
        if (p.flags & 2) p.dead = true;
        if (p.cls == "path_track" && p.flags & 16 && x.sign > 0 && x.next >= 0) {  // the next point by a jump
            x.from = x.next, x.next = pointAfter(x.from), x.s = 0;
            fire(x.from, "onteleport", i);
        }
        if (p.cls == "path_track" && p.flags & 8) return trainStop(i), false;
        if (x.next < 0 && x.sign > 0) return trainEnd(i), false;
        if (p.cls == "path_corner" && w < 0) return trainStop(i), false;
        if (p.cls == "path_corner" && w > 0) return x.until = now + w, x.moving = false, false;
        return true;
    }

    // ---- The start ----
    void begin(int i) {
        Ent& x = e[size_t(i)];
        x.off = x.num("startdisabled") != 0;
        x.health = x.num("health");
        switch (x.c) {
            case C_TIMER: if (!x.off) x.at = now + period(x); break;
            case C_BRANCH: x.value = x.num("initialvalue") != 0; break;
            case C_COMPARE: x.value = x.num("initialvalue"), x.other = x.num("comparevalue"); break;
            case C_COUNTER: x.value = x.num("startvalue"); break;
            case C_GLOBAL: if (globals && x.flags & 1 && !globals->count(low(x.str("globalstate")))) (*globals)[low(x.str("globalstate"))] = int(x.num("initialstate")); break;
            case C_DOOR: case C_PROP_DOOR:
                x.locked = (x.flags & 2048) != 0, x.s = x.m.start, x.nosolid = x.c == C_DOOR && (x.flags & 8);
                x.door = x.s > .001f ? D_OPEN : D_SHUT;
                if (x.m.only == 2) x.sign = -1;
                break;
            case C_LINEAR: x.s = x.goal = x.m.start; break;
            case C_PLAT: x.s = x.goal = x.m.start; break;
            case C_MOMENTARY: x.s = x.m.start, x.locked = (x.flags & 2048) != 0; break;
            case C_BUTTON: x.locked = (x.flags & 2048) != 0, x.nosolid = x.cls == "func_rot_button" && x.flags & 1; break;
            case C_ROTATING: x.on = x.m.on, x.sign = 1, x.goal = x.on ? x.m.max : 0, x.vel = x.goal, x.nosolid = (x.flags & 64) != 0; break;
            case C_BRUSH: x.hidden = x.off, x.nosolid = x.num("solidity") == 1 || x.cls == "func_illusionary"; break;
            case C_WALL_TOGGLE: x.hidden = x.cls == "func_wall_toggle" && x.flags & 1; break;
            case C_PROP: x.hidden = x.off, x.nosolid = x.has("solid") && x.num("solid") == 0; break;
            case C_SPRITE: x.hidden = x.cls != "env_lightglow" && !x.name.empty() && !(x.flags & 1); break;
            case C_LIGHT: x.on = !(x.flags & 1); if (!x.on && x.light >= 0) h_->light(x.light, false); break;
            case C_SOUND: if (!(x.flags & 16)) x.on = true, play(i, true); break;
            case C_THUMPER: x.on = true, x.vel = 1, x.other = 0, x.at = now + 1; break;
            case C_LEVEL: x.armed = false; break;  // you may come out in it: only once you have been outside it
            default: break;
        }
    }
    float period(const Ent& x) {
        const float t = x.num("userandomtime") != 0 ? roll(x.num("lowerrandombound"), std::max(x.num("lowerrandombound"), x.num("upperrandombound"))) : x.other > 0 ? x.other : x.num("refiretime", 1);
        return std::max(.05f, t);
    }
    void play(int i, bool on) {
        Ent& x = e[size_t(i)];
        const std::string s = x.str("message");
        if (!s.empty()) h_->sound(i, on ? S_PLAY : S_STOP, s, 0);
    }
    void noise(int i, const char* key) { const std::string s = e[size_t(i)].str(key); if (!s.empty()) h_->sound(i, S_PLAY, s, 1); }

    // ---- What a thing does by itself ----
    void think(int i, float dt) {
        Ent& x = e[size_t(i)];
        if (isTrigger(x.c)) { if (you.there) touch(i, dt); return; }
        switch (x.c) {
            case C_TIMER:
                if (x.off || x.at < 0 || now < x.at) return;
                x.at = now + period(x);
                fire(i, "ontimer", i);
                if (x.flags & 1) x.high = !x.high, fire(i, x.high ? "ontimerhigh" : "ontimerlow", i);
                return;
            case C_SCENE:
                if (x.at >= 0 && now >= x.at) {
                    x.at = -1;
                    fire(i, "onendsequence", i), fire(i, "onpostidleendsequence", i), fire(i, "oncompletion", i);
                }
                return;
            case C_DOOR: case C_PROP_DOOR: return doorTick(i, dt);
            case C_BUTTON: return buttonTick(i, dt);
            case C_LINEAR: case C_PLAT: return linearTick(i, dt);
            case C_MOMENTARY: x.moving = false; return;
            case C_ROTATING: {
                const float want = x.goal * x.sign, step = x.m.accel > 0 ? x.m.accel * dt : 1e9f;
                x.vel += std::max(-step, std::min(step, want - x.vel));
                x.moving = fabsf(x.vel) > .01f;
                x.s = fmodf(x.s + x.vel * dt, 360.f);
                return;
            }
            case C_TRAIN: return trainTick(i, dt);
            case C_PHYS: return looseTick(i, dt);
            case C_THUMPER: return thumperTick(i, dt);
            case C_PIECE: return pieceTick(i, dt);
            case C_BREAK: if (x.flags & 6 && x.part && !x.hidden && (h_->under() == x.part || (breaksOn && x.flags & 2 && !you.car && mcore::len(you.v) > .5f && mcore::len(you.v) * .3937f >= x.health && walksInto(i)))) destroy(i, kYou); return;
            default: return;
        }
    }

    // ---- Thumpers: they pound until the map stops them, slower and slower, and start again the same way ----
    void thumperTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        if (now < x.at || x.round <= 0) return;
        x.vel = std::max(0.f, std::min(1.f, x.vel + (x.on ? .2f : -.2f) * dt));  // 5 s from still to full
        for (const int k : x.order) e[size_t(k)].moving = x.vel > 0;
        if (fabsf(x.vel - x.other) > .04f || (x.vel != x.other && (x.vel <= 0 || x.vel >= 1))) {  // its motor
            const std::string s = x.str("soundloop");
            if (!s.empty() && x.other <= 0) h_->sound(i, S_LOOP, s, 1);
            if (!s.empty() && x.vel > 0) h_->sound(i, S_PITCH, s, std::max(.1f, x.vel));
            else if (!s.empty()) h_->sound(i, S_STOP, s, 0);
            x.other = x.vel;
        }
        const float was = x.s;
        x.s += x.vel * dt / x.round;
        const auto past = [&](float at) { return (was < at && x.s >= at) || x.s - 1 >= at; };
        if (past(x.topAt)) noise(i, "soundtop");
        if (past(x.hitAt)) {
            noise(i, "sounddust");
            const float far_ = mcore::len(posOf(i) - you.mid), reach = 1000 * kInch * x.vel;
            if (you.there && far_ < reach) h_->shake(.625f * x.vel * (1 - far_ / reach), std::max(.2f, x.vel * .5f));
            if (x.vel >= .7f) noise(i, "soundhit"), fire(i, "onthumped", i);
        }
        if (x.s >= 1) x.s = fmodf(x.s, 1.f);
    }

    // ---- Things a point_template makes: they are in the file once, so they come once, and again only after they went ----
    void spawn(int i, const Xf* by, int act) {
        Ent& x = e[size_t(i)];
        const bool back = x.dead || x.hidden || x.spent;
        if (x.c == C_PHYS) sleep(i), x.tilt = Xf(), x.tilted = x.told = false;  // its stand-in lets go of it (maploose.h)
        x.dead = x.hidden = x.spent = x.nosolid = false, x.gone = x.speed = V(), x.s = 0, x.at = -1;
        base_.erase(i);
        if (by && x.m.type == M_NONE && !(x.parent >= 0 && e[size_t(x.parent)].later)) base_[i] = x.parent >= 0 ? inverse(at(x.parent)) * *by : *by;
        place_.clear();
        V lo, hi, g;
        if (x.parent < 0 && (!x.cls.compare(0, 5, "item_") || !x.cls.compare(0, 7, "weapon_")) && x.c == C_PROP && boxOf(i, &lo, &hi) && h_->ground(v3((lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, lo.z), .1f, 3, &g))
            base_[i] = slid(v3(0, 0, g.z - lo.z)) * at(i), place_.clear();  // the game drops it to the ground
        if (back) begin(i), whole(x), x.burnt = 0, x.bumpAt = 0;
        if ((x.cls == "item_item_crate" || x.cls == "item_crate") && !(x.flags & 9)) wake(i, V());  // a crate falls to the ground by itself
        if (x.c == C_AUTO) fire(i, "onmapspawn", act);
        for (const int k : x.order) if (x.c == C_THUMPER) spawn(k, by, act);
    }
    void make(int i, const Xf* by, int act) {
        asked.insert(i);
        Ent& t = e[size_t(i)];
        std::vector<int> v;
        int n = 0;
        for (int k = 1; k <= 16; ++k) {
            char key[16];
            snprintf(key, sizeof key, "template%02d", k);
            find(low(t.str(key)), kNobody, kNobody, &v);
            for (const int g : v) if (g >= 0 && g != i && e[size_t(g)].later) spawn(g, by, act), ++n;
        }
        if (!n) return once("a point_template that keeps its things makes no second ones");
        note(t, "made its things"), fire(i, "onentityspawned", act);
    }

    // ---- Loose things: they slide, fall and lie still again. Asleep they cost nothing, and only near you do they wake. A stand-in of the game's own makes them
    // tumble (maploose.h: Ent::body); this is what moves them when there is none ----
    static constexpr float kWakeWithin = 40, kHeavy = 3, kFall = 9.8f;
    static constexpr int kMostAwake = 32;
    int awake_ = 0;
    bool meets(int i) {  // you touch it, or will in a moment: a sleeping one is as solid as a wall
        const float by = you.car ? 1.6f : .08f, ahead = you.car ? .3f : .15f;
        if (touches(i, by)) return true;
        const V was = you.mid;
        you.mid = was + v3(you.v.x, you.v.y, 0) * ahead;
        const bool m = touches(i, by);
        you.mid = was;
        return m;
    }
    void lean(int i, float part) {  // turns one that was tipped over towards the side it is nearest to
        Ent& x = e[size_t(i)];
        V lo, hi;
        if (!x.tilted || !boxOf(i, &lo, &hi)) return;
        const Xf m = at(i);
        V a = v3(0, 0, 0);
        for (int k = 0; k < 3; ++k) {
            const V c = m.turn(x.rot.turn(v3(k == 0, k == 1, k == 2)));
            if (fabsf(c.z) > fabsf(a.z)) a = c;
        }
        const V up = v3(0, 0, a.z < 0 ? -1.f : 1.f), ax = mcore::cross(a, up);
        const float l = mcore::len(ax), angle = atan2f(l, mcore::dot(a, up));
        if (angle > .002f) setPose(i, turnAbout((lo + hi) * .5f, ax, angle / kDeg * part) * m, x.speed);
    }
    bool boxOf(int i, V* lo, V* hi) {  // where it is now, upright
        V a, b;
        const Ent& x = e[size_t(i)];
        if (x.c == C_PIECE) a = x.lo, b = x.hi;
        else if (!x.part || !h_->bounds(x.part, &a, &b)) return false;
        Xf m = at(i);
        if (x.c != C_PIECE && x.tilted && x.hi.x > x.lo.x) {  // tipped over, the box of its place at rest says too much: its own one
            Xf own = x.rot;
            own.t = x.pos, m = m * own, a = x.lo, b = x.hi;
        }
        const V c = m.to((a + b) * .5f), h = (b - a) * .5f;
        float k[3];
        for (int n = 0; n < 3; ++n) k[n] = fabsf(m.r[n][0]) * h.x + fabsf(m.r[n][1]) * h.y + fabsf(m.r[n][2]) * h.z;
        *lo = c - v3(k[0], k[1], k[2]), *hi = c + v3(k[0], k[1], k[2]);
        return true;
    }
public:
    // Map makers leave loose things hanging a little (or tilted into the air): their own game drops them as the map starts. So here, the lowest first, onto
    // the floor, a part or another loose thing. Not what the map holds (flag 8), what is tied to something, or what hangs high (more than kSettle: meant so)
    static constexpr float kSettle = 2.5f, kSettleAsleep = .5f;
    int settled = 0;
    void settle() {
        std::unordered_set<std::string> tied;
        for (const Ent& x : e) for (const char* k : {"attach1", "attach2"}) { const std::string s = low(x.str(k)); if (!s.empty()) tied.insert(s); }
        struct One { int i; V lo, hi; };
        std::vector<One> all, solid;
        for (size_t i = 0; i < e.size(); ++i) {
            const Ent& x = e[i];
            One o{int(i), V(), V()};
            if (!x.part || x.hidden || x.dead || !boxOf(int(i), &o.lo, &o.hi)) continue;
            if (!x.nosolid) solid.push_back(o);
            if (x.c == C_PHYS && x.parent < 0 && !(x.flags & 8) && (x.name.empty() || !tied.count(low(x.name)))) all.push_back(o);
        }
        std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.lo.z < b.lo.z; });
        settled = 0;
        for (const One& o : all) {
            Ent& x = e[size_t(o.i)];
            const V c = (o.lo + o.hi) * .5f;
            const float w = (o.hi.x - o.lo.x) * .3f, l = (o.hi.y - o.lo.y) * .3f;
            bool on = false;
            float top = 0;
            for (int k = 0; k < 5; ++k) {
                const V p = v3(c.x + (k == 1 || k == 2 ? w : k ? -w : 0), c.y + (k == 1 || k == 3 ? l : k ? -l : 0), o.lo.z);
                V g;
                if (h_->ground(p, .3f, kSettle, &g) && (!on || g.z > top)) on = true, top = g.z;
                for (const One& s : solid) {
                    if (s.i == o.i || p.x < s.lo.x || p.x > s.hi.x || p.y < s.lo.y || p.y > s.hi.y) continue;
                    const V by = e[size_t(s.i)].gone;  // it may have settled itself
                    if (s.lo.z + by.z > p.z + .3f || s.hi.z + by.z < p.z - kSettle) continue;
                    const int n = h_->onPart(e[size_t(s.i)].part, p - by, .3f, kSettle, &g);
                    const float z = n > 0 ? g.z + by.z : s.hi.z + by.z;
                    if (n && z <= p.z + .3f && (!on || z > top)) on = true, top = z;
                }
            }
            const float gap = o.lo.z - top;
            if (!on || gap < .015f || gap > (x.flags & 1 ? kSettleAsleep : kSettle)) continue;
            x.gone.z -= gap, ++settled;
        }
        place_.clear();
    }
private:
    bool mayMove(int i) {
        const Ent& x = e[size_t(i)];
        V lo, hi;
        if (x.hidden || x.dead || x.parent >= 0 || (x.flags & 8 && !x.on) || !boxOf(i, &lo, &hi)) return false;  // flag 8: held till the map lets it go
        const V d = x.c != C_PIECE && x.hi.x > x.lo.x ? x.hi - x.lo : hi - lo;  // its own box: the upright one round a pallet that leans is as big as a car
        return d.x * d.y * d.z < kHeavy;
    }
    // What a sleeping one lies on. A lift, a train or a door takes it along; another loose thing that goes from under it, or anything that breaks, wakes it
    void lookUnder(int i) {
        Ent& x = e[size_t(i)];
        V lo, hi;
        x.under = -1;
        if (x.flags & 8 || !boxOf(i, &lo, &hi)) return;  // the map holds it
        const V c = (lo + hi) * .5f, h = (hi - lo) * .35f;
        float top = -1e9f;
        int part = 0;
        for (int k = 0; k < 5; ++k) {
            float z = 0;
            const int p = h_->below(v3(c.x + (k == 0 ? 0 : k < 3 ? h.x : -h.x), c.y + (k == 0 ? 0 : k & 1 ? h.y : -h.y), lo.z), .1f, .2f, x.part, &z);
            if (p == -2) return void(x.under = -2);
            if (p >= 0 && z > top) top = z, part = p;
        }
        if (!part) return;
        if (partEnt_.empty()) for (size_t k = 0; k < e.size(); ++k) if (e[k].part && e[k].c != C_PIECE) partEnt_[e[k].part] = int(k);
        if (const auto it = partEnt_.find(part); it != partEnt_.end() && it->second != i) x.under = it->second, x.underWas = at(it->second), x.on_ = inverse(x.underWas) * at(i);
    }
    void lying() {
        int looks = 24;  // a tick
        for (const int i : live_) {
            Ent& x = e[size_t(i)];
            if (x.c != C_PHYS || !x.part || x.awake || x.dead || x.hidden || x.parent >= 0 || x.under == -1) continue;
            if (x.under < 0) { if (looks-- > 0) lookUnder(i); continue; }
            const Ent& u = e[size_t(x.under)];
            const bool gone = u.dead || u.hidden || u.nosolid;
            x.moving = false;
            if (!gone) {
                const Xf m = at(x.under);
                if (same(m, x.underWas)) continue;
                if (u.c != C_PHYS || !u.awake) {  // along with it, as it lies
                    const int on = x.under;
                    setPose(i, m * x.on_, V()), x.under = on, x.underWas = m, x.moving = true;
                    continue;
                }
                const V c = posOf(i);
                if (mcore::len(m.to(x.underWas.back(c)) - c) < .015f) continue;
            }
            if (!looseOn || !mayMove(i)) { x.under = -1; continue; }
            if (mcore::len(posOf(i) - you.mid) > kWakeWithin) { lay(i); continue; }
            wake(i, V());  // too many are awake: again at the next tick
        }
    }
    std::unordered_map<int, int> partEnt_;
    void wake(int i, V v) {
        Ent& x = e[size_t(i)];
        if (x.c != C_PHYS || x.dead || x.hidden || !mayMove(i)) return;
        if (!looseOn) {  // they stay where they lie; the map's logic goes on
            if (!x.told) x.told = true, fire(i, "onawakened", kYou);
            return;
        }
        if (x.body) return;  // the game pushes it
        if (!x.awake) {
            if (awake_ >= kMostAwake) return;
            x.awake = true, x.under = -2, ++awake_;
            fire(i, "onawakened", kYou);
        }
        x.still = 0, x.speed = x.speed + v;
        const float l = mcore::len(x.speed);
        if (l > 8) x.speed = x.speed * (8 / l);
    }
    void sleep(int i) { Ent& x = e[size_t(i)]; if (x.awake) x.awake = false, --(x.c == C_PIECE ? flying_ : awake_); x.speed = V(), x.turning = 0, x.moving = x.body = x.tried = false, x.under = -2; }
    void looseTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        if (x.hidden || x.parent >= 0) return sleep(i);
        if (x.body) return;
        if (!x.awake) {
            const float fast = mcore::len(v3(you.v.x, you.v.y, 0));
            if (!you.there || x.flags & 8 || fast < .4f || mcore::len(posOf(i) - you.mid) > (you.car ? 5 + fast * .3f : 3.f) || !meets(i)) return;  // posOf: a template's may be made elsewhere
            wake(i, V());
            if (!x.awake) return;
            if (breaksOn && x.flags & 16 && fast > 4.5f && canHurt(x)) return destroy(i, kYou, you.v);  // a pane that a runner goes through
        }
        if (mcore::len(posOf(i) - you.mid) > kWakeWithin) return x.speed.z < -1 ? lay(i) : sleep(i);
        V lo, hi;
        if (!boxOf(i, &lo, &hi)) return sleep(i);
        const V c = (lo + hi) * .5f;
        if (you.there && touches(i, you.car ? 1.6f : .08f)) {  // you walk or drive into it
            V d = c - you.mid;
            d.z = 0;
            const float by = std::max(0.f, mcore::dot(you.v, mcore::unit(d, v3(0, 1, 0)))), has = mcore::dot(x.speed, mcore::unit(d, v3(0, 1, 0)));
            if (by > .3f && has < by) x.speed = x.speed + mcore::unit(d, v3(0, 1, 0)) * (std::min(by, 8.f) - has), x.turning = std::max(-90.f, std::min(90.f, (d.x * you.v.y - d.y * you.v.x) * 30)), x.still = 0;
        }
        x.speed.z -= kFall * dt;
        const V flat = v3(x.speed.x, x.speed.y, 0);
        const float side = std::max(hi.x - lo.x, hi.y - lo.y) * .5f, go = mcore::len(flat) * dt;
        if (go > 1e-5f && !h_->clear(c, c + mcore::unit(flat) * (side + go))) x.speed.x *= -.2f, x.speed.y *= -.2f, x.turning = 0;  // a wall
        V to = x.gone + x.speed * dt, g;
        const float fall = -x.speed.z * dt;
        bool on = false;
        float floor = 0;
        if (h_->ground(v3(c.x + x.speed.x * dt, c.y + x.speed.y * dt, lo.z), .5f, std::max(.05f, fall + .05f), &g)) on = true, floor = g.z;
        for (size_t k = 0; k < e.size(); ++k) {  // or another loose thing under it
            if (int(k) == i || e[k].c != C_PHYS || e[k].hidden || e[k].dead || mcore::len(posOf(int(k)) - c) > 4) continue;
            V a, b;
            if (!boxOf(int(k), &a, &b) || c.x < a.x || c.x > b.x || c.y < a.y || c.y > b.y || b.z > lo.z + .15f || b.z < lo.z - std::max(.05f, fall + .05f)) continue;
            if (!on || b.z > floor) on = true, floor = b.z;
        }
        if (on) {
            to.z = x.gone.z + floor - lo.z, x.speed.z = x.speed.z < -3 ? x.speed.z * -.15f : 0;
            const float slow = std::max(0.f, 1 - 4 * dt);
            x.speed.x *= slow, x.speed.y *= slow, x.turning *= slow;
        }
        x.gone = to, x.s = fmodf(x.s + x.turning * dt, 360.f), x.moving = true;
        place_.erase(i);
        if (on) lean(i, std::min(1.f, 9 * dt));
        x.still = on && mcore::len(x.speed) < .12f ? x.still + dt : 0;
        if (x.still > .4f || x.pos.z + x.gone.z < -400) sleep(i);
    }

    // ---- Doors ----
    float rate(const Ent& x) const { const float all = x.m.type == M_TURN ? fabsf(x.m.deg) : fabsf(x.m.dist); return all > .001f ? (x.vel > 0 ? x.vel : x.m.speed) / all : 1000.f; }  // of the whole way, a second
    bool tryTo(int i, float s) {  // moves it there unless something is in the way
        Ent& x = e[size_t(i)];
        const float was = x.s;
        x.s = s;
        place_.erase(i);
        const bool no = x.part && !x.nosolid && !x.hidden && h_->blocked(x.part, at(i));
        if (no) x.s = was;
        place_.clear();
        return !no;
    }
    void open(int i, int act, bool others = true) {
        Ent& x = e[size_t(i)];
        if (x.door == D_OPEN || x.door == D_OPENING) return;
        if (x.door == D_SHUT) {
            x.sign = x.m.only == 2 ? -1.f : 1.f;
            if (x.m.twoWay && !x.m.only && act == kYou) x.sign = away(i);
        }
        x.door = D_OPENING, x.act = act;
        note(x, "opens"), noise(i, x.c == C_PROP_DOOR ? "soundopenoverride" : "noise1");
        fire(i, "onopen", act);
        if (others) for (const int k : pals(i)) if (!e[size_t(k)].locked) open(k, act, false);
    }
    void shut(int i, int act, bool others = true) {
        Ent& x = e[size_t(i)];
        if (x.door == D_SHUT || x.door == D_CLOSING) return;
        x.door = D_CLOSING, x.act = act;
        note(x, "closes");
        fire(i, "onclose", act);
        if (others) for (const int k : pals(i)) shut(k, act, false);
    }
    std::vector<int> pals(int i) const {  // the other half of a double door: the same name, or the one it names
        std::vector<int> v;
        const Ent& x = e[size_t(i)];
        const std::string n = x.c == C_PROP_DOOR ? low(x.str("slavename")) : x.name;
        const auto it = n.empty() ? names_.end() : names_.find(n);
        if (it != names_.end()) for (const int k : it->second) if (k != i && e[size_t(k)].c == x.c && !e[size_t(k)].dead && v.size() < 8) v.push_back(k);
        return v;
    }
    V middle(int i) {  // at rest
        V lo, hi;
        return e[size_t(i)].part && h_->bounds(e[size_t(i)].part, &lo, &hi) ? (lo + hi) * .5f : e[size_t(i)].pos;
    }
    float away(int i) {  // which way its middle goes from you
        const Ent& x = e[size_t(i)];
        const V m = middle(i), p = x.parent >= 0 ? at(x.parent).back(you.mid) : you.mid;
        const float half = x.m.deg * .5f, a = mcore::len(turnAbout(x.m.pivot, x.m.axis, half).to(m) - p), b = mcore::len(turnAbout(x.m.pivot, x.m.axis, -half).to(m) - p);
        return a >= b ? 1.f : -1.f;
    }
    void doorTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        x.moving = false;
        if (x.c == C_DOOR && x.flags & 1024) {  // opens by a touch; a locked one says so once a touch
            const bool in = touches(i, .3f);
            if (in && !x.inside && x.door == D_SHUT) use(i, kYou);
            x.inside = in;
        }
        if (x.door == D_OPEN) { if (x.at >= 0 && now >= x.at) x.at = -1, shut(i, x.act); return; }
        if (x.door == D_SHUT) return;
        const bool opening = x.door == D_OPENING;
        const float to = opening ? std::min(1.f, x.s + rate(x) * dt) : std::max(0.f, x.s - rate(x) * dt);
        if (!tryTo(i, to)) {
            fire(i, opening ? "onblockedopening" : "onblockedclosing", kYou);
            if (!opening && x.num("forceclosed") == 0) x.door = D_OPENING;  // it lets you out
            return;
        }
        x.moving = true;
        if (opening && x.s >= 1) {
            x.door = D_OPEN, x.at = x.m.wait >= 0 && !(x.c == C_DOOR && x.flags & 32) ? now + x.m.wait : -1;
            noise(i, "noise2"), fire(i, "onfullyopen", x.act);
        } else if (!opening && x.s <= 0) {
            x.door = D_SHUT, x.moving = false;
            noise(i, "noise2"), fire(i, "onfullyclosed", x.act);
        }
    }
    bool touches(int i, float by) {  // you touch its box
        V lo, hi;
        const Ent& x = e[size_t(i)];
        if (!you.there || !x.part || x.hidden || !h_->bounds(x.part, &lo, &hi)) return false;
        const V p = at(i).back(you.mid);
        by += .3f;
        return p.x > lo.x - by && p.y > lo.y - by && p.z > lo.z - by - .7f && p.x < hi.x + by && p.y < hi.y + by && p.z < hi.z + by + .7f;
    }

    bool walksInto(int i) {  // you touch it, and go towards it rather than along it
        V lo, hi;
        if (!touches(i, .08f) || !h_->bounds(e[size_t(i)].part, &lo, &hi)) return false;
        const Xf m = at(i);
        const V p = m.back(you.mid), d = v3(std::max(lo.x, std::min(hi.x, p.x)), std::max(lo.y, std::min(hi.y, p.y)), std::max(lo.z, std::min(hi.z, p.z))) - p;
        return mcore::len(d) < .05f || mcore::dot(mcore::unit(d), mcore::unit(m.turnBack(you.v))) > .5f;
    }

    // ---- Buttons, lifts, things that slide ----
    void press(int i, int act) {
        Ent& x = e[size_t(i)];
        if (x.locked) return noise(i, "locked_sound"), fire(i, "onuselocked", act);
        if (x.door == D_OPENING || x.door == D_CLOSING || now < x.until) return;
        x.act = act;
        note(x, "pressed"), noise(i, "unlocked_sound");
        if (x.door == D_OPEN) {  // stays in: pressing it again brings it out
            if (x.flags & 32) x.door = D_CLOSING, fire(i, "onpressed", act);
            return;
        }
        fire(i, "onpressed", act);
        if (x.flags & 1 || x.m.type == M_NONE) { x.until = now + std::max(.2f, x.m.type == M_NONE ? x.num("wait", 1) : x.m.wait); if (x.m.wait < 0) x.locked = true; return; }  // it doesn't move
        x.door = D_OPENING;
    }
    void buttonTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        x.moving = false;
        if (x.flags & 256) {
            const bool in = touches(i, .1f);
            if (in && !x.inside && x.door == D_SHUT) press(i, kYou);
            x.inside = in;
        }
        if (x.door == D_OPEN) { if (x.at >= 0 && now >= x.at) x.at = -1, x.door = D_CLOSING; return; }
        if (x.door == D_SHUT) return;
        const bool in = x.door == D_OPENING;
        x.s = std::max(0.f, std::min(1.f, x.s + (in ? 1 : -1) * rate(x) * dt)), x.moving = true;
        place_.clear();
        if (in && x.s >= 1) x.door = D_OPEN, x.at = x.m.wait >= 0 && !(x.flags & 32) ? now + x.m.wait : -1, fire(i, "onin", x.act);
        else if (!in && x.s <= 0) x.door = D_SHUT, x.moving = false, fire(i, "onout", x.act);
    }
    void linearTick(int i, float dt) {
        Ent& x = e[size_t(i)];
        if (x.c == C_PLAT && x.name.empty() && you.there && x.part) {  // a lift without a name: up while you stand on it, down again after 3 s
            if (h_->under() == x.part) x.goal = 0, x.at = now + 3;
            else if (x.at >= 0 && now >= x.at) x.goal = 1, x.at = -1;
        }
        x.moving = false;
        if (fabsf(x.goal - x.s) < 1e-5f) return;
        const float step = rate(x) * dt, to = x.goal > x.s ? std::min(x.goal, x.s + step) : std::max(x.goal, x.s - step);
        if (h_->under() != x.part && !tryTo(i, to)) return;
        x.s = to, x.moving = true;
        place_.clear();
        if (x.s == x.goal && (x.s >= 1 || x.s <= 0)) x.moving = false, fire(i, x.s >= 1 ? "onfullyopen" : "onfullyclosed", x.act);
    }

    // ---- You: the use key and the doors you look at ----
    template <class F> int aimed(V from, V dir, float reach, F want, float* dist) {  // the first thing of that kind on the line, by its box
        int best = kNobody;
        float bd = reach;
        for (size_t i = 0; i < e.size(); ++i) {
            const Ent& x = e[i];
            if (x.dead || x.hidden || !want(x)) continue;
            V lo, hi;
            Xf m = at(int(i));
            if (x.part && x.hi.x > x.lo.x) { Xf own = x.rot; own.t = x.pos, m = m * own, lo = x.lo, hi = x.hi; }  // along its own axes: a fence that stands askew has a wide box in the map's
            else if (!x.part || !h_->bounds(x.part, &lo, &hi)) lo = x.pos - v3(.5f, .5f, .5f), hi = x.pos + v3(.5f, .5f, .5f);
            const V o = m.back(from), d = m.turnBack(dir);
            const float O[3] = {o.x, o.y, o.z}, D[3] = {d.x, d.y, d.z}, L[3] = {lo.x - .05f, lo.y - .05f, lo.z - .05f}, H[3] = {hi.x + .05f, hi.y + .05f, hi.z + .05f};
            float a = 0, b = bd;
            for (int k = 0; k < 3 && a <= b; ++k) {
                if (fabsf(D[k]) < 1e-6f) { if (O[k] < L[k] || O[k] > H[k]) b = -1; continue; }
                float p = (L[k] - O[k]) / D[k], q = (H[k] - O[k]) / D[k];
                if (p > q) std::swap(p, q);
                a = std::max(a, p), b = std::min(b, q);
            }
            if (a <= b && a < bd) bd = a, best = int(i);
        }
        if (dist) *dist = bd;
        return best;
    }
    void use(int i, int act) {  // E, or a touch
        Ent& x = e[size_t(i)];
        if (x.c == C_BUTTON) return press(i, act);
        if (x.locked) return noise(i, x.c == C_PROP_DOOR ? "soundlockedoverride" : "locked_sound"), fire(i, "onlockeduse", act), note(x, "is locked"), act == kYou ? h_->locked(i) : void();
        if (x.door == D_SHUT || x.door == D_CLOSING) return open(i, act);
        if (x.c == C_PROP_DOOR || x.flags & 32 || x.m.wait < 0) shut(i, act);
    }
    void hands() {
        if (you.use) {
            float dist = 0;
            const int i = aimed(you.eye, you.look, 2, [](const Ent& x) { return usable(x); }, &dist);
            if (i != kNobody && h_->clear(you.eye, you.eye + you.look * std::max(0.f, dist - .15f))) {
                if (e[size_t(i)].c == C_MOMENTARY) held_ = i;
                else use(i, kYou);
            } else if (i == kNobody) {  // a door only the map itself opens (one with flag 1024 opens when you walk into it)
                const int d = aimed(you.eye, you.look, 2, [](const Ent& x) { return x.part && x.door == D_SHUT && ((x.c == C_DOOR && !(x.flags & (256 | 1024))) || (x.c == C_PROP_DOOR && x.flags & 32768)); }, &dist);
                if (d != kNobody && h_->clear(you.eye, you.eye + you.look * std::max(0.f, dist - .15f))) note(e[size_t(d)], "is the map's to open"), h_->locked(d);
            }
        }
        if (!you.held || held_ == kNobody) { held_ = kNobody; return; }
        Ent& x = e[size_t(held_)];  // a wheel: turns while you hold it
        if (x.dead || x.locked) { held_ = kNobody; return; }
        const float was = x.s;
        x.s = std::min(1.f, x.s + rate(x) * std::min(.1f, you.dt)), x.moving = x.s != was;
        place_.clear();
        if (x.s != was) fire(held_, "position", kYou, std::to_string(x.s));
        if (x.s >= 1 && was < 1) fire(held_, "onfullyopen", kYou);
    }

    // ---- Triggers ----
    bool passes(const std::string& filter, int deep = 0) {  // you, through a filter
        if (filter.empty() || deep > 4) return true;
        const auto it = names_.find(low(filter));
        if (it == names_.end()) return true;
        const Ent& f = e[size_t(it->second[0])];
        const bool not_ = low(f.str("negated")).find("not") == std::string::npos && f.num("negated") != 0;
        bool ok = true;
        if (f.c == C_FILTER_NAME) { const std::string n = low(f.str("filtername")); ok = n == "!player" || n == "player"; }
        else if (f.c == C_FILTER_CLASS) ok = low(f.str("filterclass")) == "player";
        else if (f.c == C_FILTER_MULTI) {
            const bool any = f.num("filtertype") != 0;
            ok = !any;
            for (int k = 1; k <= 10; ++k) {
                char key[12];
                snprintf(key, sizeof key, "filter%02d", k);
                const std::string g = f.str(key);
                if (!g.empty()) ok = any ? ok || passes(g, deep + 1) : ok && passes(g, deep + 1);
            }
        } else once("filter " + f.cls + " isn't known: everybody passes");
        return ok != not_;
    }
    void touch(int i, float dt) {
        Ent& x = e[size_t(i)];
        // By your whole height, as in their games: slime a hand deep hurts, a pad on the ground takes you, though your middle is over it
        const bool sees = x.c == C_SCAPE_TRIGGER || x.c == C_LEVEL || x.flags & 65 || !x.flags;  // flags 1 players, 64 everything
        const bool in = !x.off && sees && (x.flags & 32 ? you.car : true) && (x.flags & 512 ? !you.car : true) && (inside(i, you.mid) || crosses(i, from_, you.mid) || crosses(i, you.feet + v3(0, 0, .05f), you.car ? you.mid : you.feet + v3(0, 0, 1.7f)) || (x.c == C_LEVEL && you.car && crosses(i, you.mid - you.nose, you.mid + you.nose)));
        if (x.c == C_LEVEL && !began_.count(i)) {  // where you came out: a way back that lies in front of you is driven through once, it doesn't take you
            began_.insert(i), start_ = you.mid;
            const V go = mcore::len(mcore::flatOf(you.v)) > 2 ? you.v : you.nose;
            if (!in && !cameFrom.empty() && low(x.str("map")) == cameFrom && mcore::len(go) > .5f && crosses(i, you.mid, you.mid + mcore::unit(go) * 30)) x.ahead = 1;
        }
        if (!in) {
            if (x.inside) x.inside = false, x.other = 0, fire(i, "onendtouch", kYou), fire(i, "onendtouchall", kYou);
            if (x.ahead == 1 && mcore::len(you.mid - start_) < 40) return;
            x.ahead = 0, x.armed = true;
            return;
        }
        if (x.ahead) x.ahead = 2;
        if (!x.armed) return;
        if (!passes(x.str("filtername"))) return;
        const bool fresh = !x.inside;
        x.inside = true;
        if (fresh) fire(i, "onstarttouch", kYou), fire(i, "onstarttouchall", kYou);
        switch (x.c) {
            case C_ONCE: note(x, "touched"), fire(i, "ontrigger", kYou), x.dead = true; break;
            case C_MULTIPLE:
                if (now < x.until) break;
                note(x, "touched"), fire(i, "ontrigger", kYou);
                { const float w = x.num("wait", .2f); x.until = now + std::max(.05f, w); if (w < 0) x.dead = true; }
                break;
            case C_LOOK: {
                std::vector<int> v;
                find(low(x.str("target")), kYou, i, &v);
                const bool sees_ = !v.empty() && mcore::dot(mcore::unit(posOf(v[0]) - you.eye), you.look) >= x.num("fieldofview", .9f);
                x.other = sees_ ? x.other + dt : 0;
                if (sees_ && x.other >= x.num("looktime", .5f)) note(x, "looked at"), fire(i, "ontrigger", kYou), x.dead = true;
                break;
            }
            case C_PUSH: {
                const V d = at(i).turn(ahead(numbers(x.has("pushdir") ? x.str("pushdir") : x.str("angles"))));
                h_->push(d * (x.num("speed", 40) * kInch));
                if (x.flags & 128) x.dead = true;
                break;
            }
            case C_HURT:
                if (now < x.until) break;
                x.until = now + .5;
                h_->hurt(x.num("damage", 10) * .5f), fire(i, "onhurtplayer", kYou);
                break;
            case C_TELEPORT: {
                std::vector<int> v;
                find(low(x.str("target")), kYou, i, &v);
                if (v.empty() || v[0] < 0) { once("a trigger_teleport has no place to go to"); break; }
                V to = posOf(v[0]);
                std::vector<int> l;
                find(low(x.str("landmark")), kYou, i, &l);
                if (!l.empty() && l[0] >= 0) to = to + you.feet - posOf(l[0]);
                note(x, "teleports you"), h_->teleport(to, headingOf(v[0]), l.empty() && !(x.flags & 4096));
                x.inside = false;
                break;
            }
            case C_GRAVITY: once("trigger_gravity isn't done: the gravity stays"); break;
            case C_LEVEL: if (fresh && !(x.flags & 2)) level(i); break;
            case C_SCAPE_TRIGGER: if (fresh) useScape(x.str("soundscape")); break;
            default: break;
        }
    }
    void level(int i) { Ent& x = e[size_t(i)]; note(x, "next map"), fire(i, "onchangelevel", kYou), h_->level(low(x.str("map")), low(x.str("landmark"))); }

    // ---- Soundscapes: the last one whose circle holds you and that you can see ----
    void useScape(const std::string& name) {
        const auto it = names_.find(low(name));
        if (it != names_.end() && it->second[0] != scape_) scape_ = it->second[0], h_->scape(scape_);
    }
    void scapes() {
        if (now < scapeAt_) return;
        scapeAt_ = now + .5;
        for (const char* c : {"env_soundscape", "env_soundscape_proxy"}) {
            const auto it = byClass_.find(c);
            if (it == byClass_.end()) continue;
            for (const int i : it->second) {
                const Ent& x = e[size_t(i)];
                const float r = x.num("radius", 128) * kInch, d = mcore::len(posOf(i) - you.eye);
                if (x.dead || x.off || i == scape_ || (r > 0 && d > r)) continue;
                if (scape_ != kNobody && !e[size_t(scape_)].dead) {  // the nearer one, unless you left the other's circle
                    const float r2 = e[size_t(scape_)].num("radius", 128) * kInch, d2 = mcore::len(posOf(scape_) - you.eye);
                    if ((r2 <= 0 || d2 <= r2) && d2 <= d) continue;
                }
                if (h_->clear(you.eye, posOf(i))) scape_ = i, h_->scape(i);
            }
        }
    }

    // ---- An event arrives ----
    size_t deliver(const Event& ev) {  // how many things it reached
        std::vector<int> v;
        if (ev.target != kNobody) v.push_back(ev.target);
        else find(ev.to, ev.act, ev.caller, &v);
        deep_ = ev.deep;
        for (const int i : v) {
            if (i == kYou) { toYou(ev); continue; }
            if (i >= 0 && !e[size_t(i)].dead) input(i, ev);
        }
        deep_ = 0;
        return v.size();
    }
    void toYou(const Event& ev) { if (ev.in != "addoutput" && ev.in.compare(0, 8, "fireuser")) once("you, " + ev.in + ": not done"); }
    void kill(int i, bool children) {
        if (e[size_t(i)].awake) sleep(i);  // else it counts as awake for good
        e[size_t(i)].dead = true;
        if (e[size_t(i)].c == C_SOUND) play(i, false);
        if (e[size_t(i)].c == C_THUMPER) { h_->sound(i, S_STOP, "", 0), e[size_t(i)].other = 0; for (const int k : e[size_t(i)].order) e[size_t(k)].dead = true; }
        for (size_t k = 0; k < e.size(); ++k) if (e[k].parent == i && !e[k].dead && (children || e[k].part)) kill(int(k), children);
    }
    static std::string trim(float v) { char b[32]; snprintf(b, sizeof b, "%g", v); return b; }
    void counter(int i, float to, int act, bool quiet = false) {
        Ent& x = e[size_t(i)];
        const float lo = x.num("min"), hi = x.num("max");
        const bool limits = lo != 0 || hi != 0;
        x.value = limits ? std::max(lo, std::min(hi, to)) : to;
        if (quiet) return;
        if (limits && to >= hi) { if (!x.high) x.high = true, fire(i, "onhitmax", act); } else x.high = false;
        if (limits && to <= lo) { if (!x.on) x.on = true, fire(i, "onhitmin", act); } else x.on = false;
        fire(i, "outvalue", act, trim(x.value));
    }
    void branch(int i, int act) {
        fire(i, e[size_t(i)].value != 0 ? "ontrue" : "onfalse", act);
    }
    void listen(int act) {  // a branch changed: who listens to it
        const auto it = byClass_.find("logic_branch_listener");
        if (it != byClass_.end()) for (const int i : it->second) if (!e[size_t(i)].dead) listener(i, act);
    }
    void listener(int i, int act) {
        Ent& x = e[size_t(i)];
        int yes = 0, no = 0;
        for (int k = 1; k <= 16; ++k) {
            char key[12];
            snprintf(key, sizeof key, "branch%02d", k);
            const auto it = names_.find(low(x.str(key)));
            if (it != names_.end()) for (const int b : it->second) if (e[size_t(b)].c == C_BRANCH) ++(e[size_t(b)].value != 0 ? yes : no);
        }
        const float is = float(!no && yes ? 1 : !yes && no ? 2 : 3);
        if (is != x.value) x.value = is, fire(i, is == 1 ? "onalltrue" : is == 2 ? "onallfalse" : "onmixed", act);
    }
    void compare(int i, int act) {
        const Ent& x = e[size_t(i)];
        const std::string v = trim(x.value);
        if (x.value == x.other) fire(i, "onequalto", act, v);
        else fire(i, "onnotequalto", act, v), fire(i, x.value < x.other ? "onlessthan" : "ongreaterthan", act, v);
    }
    void input(int i, const Event& ev) {
        Ent& x = e[size_t(i)];
        const std::string& in = ev.in;
        const std::string arg = ev.arg;
        const int act = ev.act;
        if (x.spent && (now > x.until || in.compare(0, 8, "fireuser"))) return;  // broken: it is gone, for the map too (what it still calls on itself gets through at once, not for ever)
        if (in == "kill") return note(x, "removed"), kill(i, false);
        if (in == "killhierarchy") return note(x, "removed"), kill(i, true);
        if (x.c != C_MAKER && (in == "spawn" || in == "forcespawn" || in == "enable") && x.cls.size() > 5 && !x.cls.compare(x.cls.size() - 5, 5, "maker")) asked.insert(i);
        if (!in.compare(0, 8, "fireuser") && in.size() == 9) return fire(i, ("onuser" + in.substr(8)).c_str(), act);
        if (in == "addoutput") return addOutput(x, arg);
        if (in == "skin") { x.skin = std::max(0, std::min(255, int(number(arg)))); return; }
        if (in == "setparent") {
            std::vector<int> v;
            find(low(arg.substr(0, arg.find(','))), act, ev.caller, &v);
            if (!v.empty() && v[0] >= 0 && v[0] != i) attach(i, v[0]);
            return;
        }
        if (in == "clearparent") return attach(i, kNobody);
        if (in == "setparentattachment" || in == "setparentattachmentmaintainoffset" || in == "alpha" || in == "color" || in == "disableshadow" || in == "enableshadow") return;
        const bool enable = in == "enable", disable = in == "disable", toggle = in == "toggle";
        switch (x.c) {
            case C_RELAY:
                if (enable || disable || toggle) { x.off = toggle ? !x.off : disable; return; }
                if (in == "trigger") {
                    if (x.off || now < x.until) return;
                    float last = 0;
                    for (const Out& o : x.out) if (o.on == "ontrigger") last = std::max(last, o.delay);
                    if (!(x.flags & 2)) x.until = now + last;
                    note(x, "triggered"), fire(i, "ontrigger", act);
                    if (x.flags & 1) x.dead = true;
                    return;
                }
                if (in == "cancelpending") {
                    std::vector<Event> keep;
                    for (; !queue_.empty(); queue_.pop()) if (queue_.top().caller != i) keep.push_back(queue_.top());
                    for (Event& k : keep) queue_.push(std::move(k));
                    x.until = now;
                    return;
                }
                break;
            case C_AUTO: if (enable || disable) return; break;
            case C_TIMER:
                if (enable || disable || toggle) { const bool off = toggle ? !x.off : disable; if (x.off && !off) x.at = now + period(x); x.off = off; return; }
                if (in == "refiretime") { x.other = number(arg); x.at = now + period(x); return; }
                if (in == "resettimer") { x.at = now + period(x); return; }
                if (in == "firetimer") { x.at = now + period(x); return fire(i, "ontimer", act); }
                break;
            case C_BRANCH: {
                const float was = x.value;
                if (in == "test") return branch(i, act);
                if (in == "setvalue" || in == "setvaluetest") x.value = number(arg) != 0;
                else if (toggle || in == "toggletest") x.value = x.value == 0;
                else break;
                if (in.size() > 4 && !in.compare(in.size() - 4, 4, "test")) branch(i, act);
                if (x.value != was) listen(act);
                return;
            }
            case C_LISTENER: if (in == "test" || in == "_oncondition") { x.value = 0; return listener(i, act); } break;
            case C_COMPARE:
                if (in == "setvalue") { x.value = number(arg); return; }
                if (in == "setcomparevalue") { x.other = number(arg); return; }
                if (in == "compare") return compare(i, act);
                if (in == "setvaluecompare") { x.value = number(arg); return compare(i, act); }
                break;
            case C_CASE: {
                std::vector<int> have;
                for (int k = 1; k <= 16; ++k) {
                    char on[16];
                    snprintf(on, sizeof on, "oncase%02d", k);
                    if (std::any_of(x.out.begin(), x.out.end(), [&](const Out& o) { return o.on == on; })) have.push_back(k);
                }
                char on[16];
                if (in == "invalue") {
                    for (int k = 1; k <= 16; ++k) {
                        char key[12];
                        snprintf(key, sizeof key, "case%02d", k), snprintf(on, sizeof on, "oncase%02d", k);
                        if (x.has(key) && low(x.str(key)) == low(arg)) return fire(i, on, act);
                    }
                    return fire(i, "ondefault", act, arg);
                }
                if (in != "pickrandom" && in != "pickrandomshuffle") break;
                if (have.empty()) return;
                int k;
                if (in == "pickrandom") k = have[size_t(roll(0, float(have.size()) - .001f))];
                else {
                    if (x.order.empty()) x.order = have;
                    const size_t n = size_t(roll(0, float(x.order.size()) - .001f));
                    k = x.order[n], x.order.erase(x.order.begin() + long(n));
                }
                snprintf(on, sizeof on, "oncase%02d", k);
                return fire(i, on, act);
            }
            case C_COUNTER: {
                if (enable || disable) { x.off = disable; return; }
                const float v = number(arg);
                if (in == "getvalue") return fire(i, "ongetvalue", act, trim(x.value));
                if (x.off) return;
                if (in == "add") return counter(i, x.value + v, act);
                if (in == "subtract") return counter(i, x.value - v, act);
                if (in == "multiply") return counter(i, x.value * v, act);
                if (in == "divide") return v != 0 ? counter(i, x.value / v, act) : void();
                if (in == "setvalue") return counter(i, v, act);
                if (in == "setvaluenofire") return counter(i, v, act, true);
                if (in == "sethitmax" || in == "sethitmin") { x.kv[in == "sethitmax" ? "max" : "min"] = arg; return counter(i, x.value, act); }
                break;
            }
            case C_REMAP:
                if (enable || disable) { x.off = disable; return; }
                if (in == "invalue") {
                    const float a = x.num("in1"), b = x.num("in2", 1), c = x.num("out1"), d = x.num("out2"), v = number(arg);
                    if (x.off || (x.flags & 1 && (v < std::min(a, b) || v > std::max(a, b)))) return;
                    return fire(i, "outvalue", act, trim(b == a ? d : c + (v - a) * (d - c) / (b - a)));
                }
                break;
            case C_TEMPLATE: if (in == "forcespawn") return make(i, nullptr, act); break;
            case C_MAKER:
                if (enable || disable || toggle) { x.off = toggle ? !x.off : disable; return; }
                if (in == "forcespawn" || in == "forcespawnatentityorigin") {
                    std::vector<int> t, w;
                    find(low(x.str("entitytemplate")), act, i, &t);
                    if (in != "forcespawn") find(low(arg), act, ev.caller, &w);
                    if (x.off || t.empty() || t[0] < 0 || e[size_t(t[0])].c != C_TEMPLATE) return;
                    const int by = !w.empty() && w[0] >= 0 ? w[0] : i;  // the template's things, as they stand to it, stand so to the maker
                    const auto pose = [&](int k) { Xf a = e[size_t(k)].rot; a.t = e[size_t(k)].pos; return at(k) * a; };
                    const Xf m = pose(by) * inverse(pose(t[0]));
                    make(t[0], &m, act);
                    return fire(i, "onentityspawned", act);
                }
                break;
            case C_THUMPER:
                if (enable || disable) { if (x.on != enable) x.on = enable, note(x, enable ? "starts" : "stops"); return noise(i, enable ? "soundstart" : "soundstop"); }
                break;
            case C_MANAGER:
                if (in == "trigger" || in == "use") {
                    int n = 0;
                    for (const auto& k : x.kv) if (names_.count(k.first) && ++n <= 64) add(k.first, "use", "", std::max(0.f, number(k.second)), act, i);
                    return;
                }
                break;
            case C_GLOBAL:
                if (!globals) return;
                { int& g = (*globals)[low(x.str("globalstate"))];
                  if (in == "turnon") { g = 1; return; }
                  if (in == "turnoff") { g = 0; return; }
                  if (in == "remove") { g = 2; return; }
                  if (toggle) { g = g != 1; return; } }
                break;
            case C_ONCE: case C_MULTIPLE: case C_LOOK: case C_PUSH: case C_HURT: case C_TELEPORT: case C_GRAVITY: case C_LEVEL: case C_SCAPE_TRIGGER:
                if (enable || disable || toggle) { x.off = toggle ? !x.off : disable; return; }
                if (in == "changelevel" && x.c == C_LEVEL) return level(i);
                if (in == "trigger") return fire(i, "ontrigger", act);
                if (in == "touchtest" || in == "starttouch" || in == "endtouch") return;
                if (in == "setdamage") { x.kv["damage"] = arg; return; }
                break;
            case C_POINT_TELEPORT:
                if (in == "teleport" || in == "teleportentity") {
                    std::vector<int> v;
                    find(low(x.str("target")), act, i, &v);
                    for (const int k : v) {
                        if (k == kYou) h_->teleport(posOf(i), headingOf(i), true);
                        else if (k >= 0) once("point_teleport moves only you, not a thing");
                    }
                    return;
                }
                break;
            case C_DOOR: case C_PROP_DOOR:
                if (in == "lock") { x.locked = true; return; }
                if (in == "unlock") { x.locked = false; return; }
                if (in == "open" || in == "openawayfrom") {
                    if (x.locked && x.c == C_PROP_DOOR) return;
                    if (in == "openawayfrom" && x.door == D_SHUT) return open(i, kYou, false);
                    return open(i, act == kYou && x.c == C_DOOR ? kNobody : act, false);  // by an output: its own way round
                }
                if (in == "close") return shut(i, act, false);
                if (toggle || in == "use") { if (x.door == D_SHUT || x.door == D_CLOSING) { if (!x.locked || x.c == C_DOOR) open(i, kNobody, false); } else shut(i, act, false); return; }
                if (in == "setspeed") { x.vel = std::max(0.f, x.c == C_PROP_DOOR || x.m.type == M_TURN ? number(arg) : number(arg) * kInch); return; }
                if (in == "settoggle" || in == "sethealth" || enable || disable) return;
                break;
            case C_BUTTON:
                if (in == "lock") { x.locked = true; return; }
                if (in == "unlock") { x.locked = false; return; }
                if (in == "press" || in == "use") { const bool l = x.locked; x.locked = false; press(i, act); if (l) x.locked = true; return; }
                if (in == "pressin") { if (x.door == D_SHUT) x.door = D_OPENING; return; }
                if (in == "pressout") { if (x.door == D_OPEN) x.door = D_CLOSING; return; }
                break;
            case C_MOMENTARY:
                if (in == "lock" || in == "unlock") { x.locked = in == "lock"; return; }
                if (in == "setposition" || in == "setpositionimmediate") { x.s = std::max(0.f, std::min(1.f, number(arg))); return fire(i, "position", act, trim(x.s)); }
                if (enable || disable) { x.locked = disable; return; }
                break;
            case C_LINEAR: case C_PLAT:
                x.act = act;
                if (in == "open" || in == "goup") { x.goal = in == "open" ? 1.f : 0.f; return; }
                if (in == "close" || in == "godown") { x.goal = in == "close" ? 0.f : 1.f; return; }
                if (toggle) { x.goal = x.goal > .5f ? 0.f : 1.f; return; }
                if (in == "stop") { x.goal = x.s; return; }
                if (in == "setposition") { x.goal = std::max(0.f, std::min(1.f, number(arg))); return; }
                if (in == "setspeed") { x.vel = number(arg) * kInch; return; }
                break;
            case C_ROTATING:
                if (in == "start" || in == "startforward" || in == "startbackward") { x.on = true, x.goal = x.goal > 0 ? x.goal : x.m.max; if (in != "start") x.sign = in == "startforward" ? 1.f : -1.f; return; }
                if (in == "stop" || in == "stopatstartpos") { x.on = false, x.goal = 0; return; }
                if (toggle) { x.on = !x.on, x.goal = x.on ? x.m.max : 0; return; }
                if (in == "reverse") { x.sign = -x.sign; return; }
                if (in == "setspeed") { x.goal = x.m.max * std::max(0.f, std::min(1.f, number(arg))), x.on = x.goal > 0; return; }
                if (enable || disable) return;
                break;
            case C_TRAIN:
                if (in == "startforward" || in == "resume" || in == "start") return trainGo(i, in == "resume" && x.vel > 0 ? x.vel : x.m.speed, in == "resume" ? x.sign : 1, act);
                if (in == "startbackward") return trainGo(i, x.m.speed, -1, act);
                if (in == "stop") return trainStop(i);
                if (toggle) return x.on ? trainStop(i) : trainGo(i, x.vel > 0 ? x.vel : x.m.speed, x.sign, act);
                if (in == "reverse") { x.sign = -x.sign; return; }
                if (in == "setspeed") return trainGo(i, x.m.speed * std::max(0.f, std::min(1.f, number(arg))), x.sign, act);
                if (in == "setspeedreal" || in == "setmaxspeed") {
                    const float v = std::max(0.f, number(arg)) * kInch;
                    if (in == "setmaxspeed") { x.m.speed = v; return; }
                    return trainGo(i, v, x.sign, act);
                }
                if (in == "setspeeddir" || in == "setspeeddiraccel") { const float v = number(arg); return trainGo(i, x.m.speed * std::min(1.f, fabsf(v)), v < 0 ? -1.f : 1.f, act); }
                if (in == "teleporttopathtrack" || in == "teleporttopathnode") {
                    std::vector<int> v;
                    find(low(arg), act, i, &v);
                    for (const int k : v) if (k >= 0 && e[size_t(k)].c == C_PATH) { x.from = k, x.next = pointAfter(k), x.s = 0; place_.clear(); break; }
                    return;
                }
                if (in == "lockorientation" || in == "unlockorientation") return;
                break;
            case C_PATH: if (in == "enablepath" || in == "disablepath" || in == "enablealternatepath" || in == "disablealternatepath" || toggle) return once(x.cls + ", " + in + ": the way stays as it is"); if (in == "inpass") return fire(i, "onpass", act); break;
            case C_BRUSH: case C_WALL_TOGGLE:
                if (x.cls == "func_wall") break;
                if (enable || disable || toggle) { const bool gone = toggle ? !x.hidden : disable; if (x.num("solidity") == 2) { x.off = gone; x.hidden = gone; x.nosolid = false; } else x.hidden = gone; return; }
                if (in == "setsolidity") return;
                break;
            case C_BREAK: case C_PHYS:
                if (in == "break") return destroy(i, act);
                if (in == "sethealth") { x.health = number(arg); return x.health <= 0 ? destroy(i, act) : void(); }
                if (in == "removehealth") return hit(i, number(arg), act);
                if (in == "addhealth") { x.health += number(arg); return; }
                if (in == "wake" || in == "sleep" || in == "enablemotion" || in == "disablemotion" || in == "enable" || in == "disable" || in == "physdamagescale") { if (x.c != C_PHYS) return; if (in == "enablemotion" || in == "wake") x.on = true, x.flags &= ~8u, wake(i, V()); else if (in == "disablemotion") x.on = false, x.flags |= 8, sleep(i); else if (in == "sleep") sleep(i); return; }
                break;
            case C_PROP:
                if (enable || in == "turnon") { x.hidden = false; return; }
                if (disable || in == "turnoff") { x.hidden = true; return; }
                if (in == "sethealth") { x.health = number(arg); return x.health <= 0 ? destroy(i, act) : void(); }
                if (in == "removehealth") return hit(i, number(arg), act);
                if (in == "addhealth") { x.health += number(arg); return; }
                if (in == "enablecollision" || in == "disablecollision") { x.nosolid = in == "disablecollision"; return; }
                if (in == "break") return destroy(i, act);
                if (in == "setanimation") { once("an animated prop stays still; what comes after its animation still comes"); fire(i, "onanimationbegun", act); return add("!self", "_animdone", "", 1, act, i); }
                if (in == "_animdone") return fire(i, "onanimationdone", act);
                if (in == "setdefaultanimation" || in == "setbodygroup" || in == "setplaybackrate") return;
                break;
            case C_FADE: if (in == "fade") {
                Fade f;
                const V c = numbers(x.str("rendercolor"));
                const auto b = [](float v) { return uint32_t(std::max(0.f, std::min(255.f, v))); };
                f.in = std::max(0.f, x.num("duration", 2)), f.hold = std::max(0.f, x.num("holdtime")), f.from = (x.flags & 1) != 0, f.stay = (x.flags & 8) != 0;
                f.rgba = b(c.x) << 24 | b(c.y) << 16 | b(c.z) << 8 | b(x.num("renderamt", 255));
                h_->fade(f);
                return fire(i, "onbeginfade", act);
            } break;
            case C_SHAKE:
                if (in == "startshake") { if (x.flags & 1 || mcore::len(posOf(i) - you.mid) < x.num("radius", 500) * kInch) h_->shake(std::min(1.f, x.num("amplitude", 4) / 16), x.num("duration", 1)); return; }
                if (in == "stopshake") return h_->shake(0, 0);
                if (in == "amplitude" || in == "frequency") return;
                break;
            case C_TEXT:
                if (in == "display") { const V c = numbers(x.str("color")); h_->text(x.str("message"), std::max(1.f, x.num("fadein") + x.num("holdtime", 3)), uint32_t(c.x) << 24 | uint32_t(c.y) << 16 | uint32_t(c.z) << 8 | 255); return; }
                if (in == "settext") { x.kv["message"] = arg; return; }
                break;
            case C_MESSAGE:
                if (in == "showmessage") { const std::string s = x.str("message"); if (s.find(' ') != std::string::npos) h_->text(s, 5, 0xFFFFFFFFu); else once("env_message names a text of its game: not shown"); return fire(i, "onshowmessage", act); }
                break;
            case C_SOUND:
                if (in == "playsound") { x.on = true; return play(i, true); }
                if (in == "stopsound") { x.on = false; return play(i, false); }
                if (in == "togglesound") { x.on = !x.on; return play(i, x.on); }
                if (in == "volume") return h_->sound(i, S_VOLUME, "", std::max(0.f, std::min(10.f, number(arg))) / 10);
                if (in == "fadein" || in == "fadeout") { x.on = in == "fadein"; return play(i, x.on); }
                if (in == "pitch") return h_->sound(i, S_PITCH, "", std::max(1.f, std::min(255.f, number(arg))) / 100);
                break;
            case C_SCAPE: case C_SCAPE_TRIGGERABLE: case C_SCAPE_PROXY: if (enable || disable || in == "toggleenabled") { x.off = in == "toggleenabled" ? !x.off : disable; return; } break;
            case C_SPRITE:
                if (in == "showsprite" || in == "turnon") { x.hidden = false; return; }
                if (in == "hidesprite" || in == "turnoff") { x.hidden = true; return; }
                if (in == "togglesprite") { x.hidden = !x.hidden; return; }
                break;
            case C_LIGHT:
                if (in == "turnon" || in == "turnoff" || toggle) { x.on = toggle ? !x.on : in == "turnon"; if (x.light >= 0) h_->light(x.light, x.on); return; }
                if (in == "setpattern" || in == "fadetopattern" || in == "brightness" || in == "distance") return;
                break;
            case C_SCENE:
                if (in == "beginsequence" || in == "start" || in == "startschedule" || in == "resume") {
                    if (!skipScenes) return;
                    once(x.cls + " isn't played: nobody acts it, and what comes after it comes 3 s later");
                    fire(i, "onbeginsequence", act), fire(i, "onstart", act);
                    x.at = now + 3;
                    return;
                }
                if (in == "cancelsequence" || in == "cancel" || in == "stopschedule") { if (x.at >= 0) fire(i, "oncancelsequence", act), fire(i, "oncanceled", act); x.at = -1; return; }
                if (in == "movetoposition" || in == "pause") return;
                break;
            case C_LADDER: if (enable || disable || toggle) { x.off = toggle ? !x.off : disable; return; } break;
            case C_PASSIVE: case C_LANDMARK: if (enable || disable || toggle) return; break;
            default: break;
        }
        once(x.cls + ", " + in + ": not done here");
    }
    void attach(int i, int to) {  // it stays where it is, and from now on goes along
        for (int p = to, n = 0; p >= 0; p = e[size_t(p)].parent) if (p == i || ++n > kMostParents) return;
        Ent& x = e[size_t(i)];
        if (x.parent == to) return;
        const Xf was = at(i);
        if (x.m.type != M_NONE) { once("a thing that moves by itself keeps its parent"); return; }
        const Xf by = to >= 0 ? inverse(at(to)) * was : was;  // its own rest place, moved so that nothing jumps
        x.parent = to, base_[i] = by;
        place_.clear();
    }
    std::unordered_map<int, Xf> base_;
    void addOutput(Ent& x, const std::string& arg) {  // "OnX target:input:arg:delay:times"; any other key only when it is one we read
        const size_t sp = arg.find(' ');
        if (sp == std::string::npos) return;
        const std::string on = low(arg.substr(0, sp)), rest = arg.substr(sp + 1);
        if (std::count(rest.begin(), rest.end(), ':') < 2) { x.kv[on] = rest; return; }
        std::vector<std::string> f;
        for (size_t a = 0;;) { const size_t b = rest.find(':', a); f.push_back(rest.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; a = b + 1; }
        if (x.out.size() >= 256) return;
        Out o;
        o.on = on, o.to = low(f[0]), o.in = low(f[1]), o.arg = f.size() > 2 ? f[2] : "", o.delay = f.size() > 3 ? std::max(0.f, number(f[3])) : 0, o.times = f.size() > 4 && !f[4].empty() ? int(number(f[4])) : -1;
        x.out.push_back(o);
    }
};
}  // namespace mlife
