// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Map Life (the tab Maps, on a map's page): a mounted map's own doors, buttons, triggers, lifts, trains, sounds, lights and weather. Included by menu.h after
// maplights.h, inside its namespace. mapcore.h runs the map's entities without the game, by their class; here is what they ask of the game (Game), and what of
// it goes to Vodka (parts, protocol 1.1) and to the hidden floor (mfloor::setPart, when walk.h has it).
//
// Beside the map's glb: <map>.ents.json, .rparts (only the boxes are read here), .sounds.json, .env.json, .env.txt. Read on a thread of its own while Vodka
// loads the map. Each may be missing or bad: that part is off, one line in the log, and the map is as it was without it.
// It begins once you stand on the map (or fly over it) and all of it ends in maps.h leave(): parts, sounds, texts, a black picture, the weather, the lights.
// Nothing is saved, nothing is sent to friends, no thing of the game is made. Sandbox proper only, as the maps are.
namespace maplife {
bool g_on = true, g_list = false, g_read = false, g_mayKill = false, g_breaks = true;
#include "mapenv.h"
#include "mapsea.h"
#include "mapsounds.h"
#include "mapsteps.h"
constexpr int kMostParts = 1024, kSettle = 2;  // part items a tick; ticks a part is still sent after it stopped
struct Files {
    Worker job;
    std::atomic<bool> done{false};
    bool still = false;  // its things do nothing (ents=0 in its .env.txt)
    std::string name, noEnts;
    std::unique_ptr<mlife::World> w;
    mmix::Book book;
    env::Want want;
    std::unordered_map<int, std::pair<mcore::V, mcore::V>> box;
    std::unordered_map<int, size_t> loose;  // the parts that are loose things, and which
    size_t sounds = 0;
    std::unique_ptr<mstand::Cast> cast;  // the map's own people (mapstand.h)
    ~Files() { if (job.joinable()) job.join(); }
};
std::unique_ptr<Files> g_files, g_ahead;  // the map's; the next one's, for its landmark
struct Sent { mlife::Xf m; bool solid = true, hidden = false, known = false; int settle = 0; };
struct Text { std::string s; uint32_t rgba; ULONGLONG until; };
struct S {
    bool on = false, said = false, toldOld = false, via = false;
    std::string map, mesh;
    Vector3 at;
    std::vector<mlife::PartNow> parts;
    std::unordered_map<int, Sent> sent;
    std::unordered_map<int, bool> lampsMoved;  // light lines that aren't where the file has them
    std::vector<Text> texts;
    mlife::Fade fade;
    ULONGLONG fadeAt = 0, shakeEnd = 0, shotAt = 0, last = 0, levelAt = 0, toldAt = 0;
    std::string nextMap, nextMark;
    struct { Entity car; Vector3 at, v; float heading = 0; } way;  // the vehicle you went into the way out with, held there; where and how fast
    bool eWas = true, floorOn = false;
    Entity noseOf;     // the vehicle you drive, and half its length
    float nose = 0;
    int items = 0;
    double ms = 0;
} g;
std::unordered_map<std::string, int> g_globals;  // env_global: from map to map, till you are off the maps

mcore::V toMap(const Vector3& p) { return mcore::v3(p.x - g.at.x, p.y - g.at.y, p.z - g.at.z); }
Vector3 toWorld(const mcore::V& p) { return vec(p.x + g.at.x, p.y + g.at.y, p.z + g.at.z); }
mlife::World* world() { return g.on && g_files && g_files->done && !g_files->still ? g_files->w.get() : nullptr; }
std::wstring beside(const maps::Map& m, const wchar_t* end) { return maps::pathOf(m.draw.substr(0, m.draw.rfind('/') + 1) + m.name) + end; }

// ---- The files, off the game's threads ----
void readBoxes(const std::wstring& path, Files* f) {  // <map>.rparts: each part's box at rest, and a loose thing's own box, along its own axes (its triangles are its model's .phy)
    std::string b;
    constexpr char magic[] = "RYKERS PARTFLOOR 1\n";
    constexpr size_t m = sizeof magic - 1;
    if (!hl2core::readSmall(path, &b, 64u << 20) || b.size() < m + 12 || b.compare(0, m, magic)) return;
    uint32_t n, tris;
    memcpy(&n, &b[m], 4), memcpy(&tris, &b[m + 4], 4);
    if (n > uint32_t(mlife::kMostPart) || tris > 200000 || b.size() != m + 8 + size_t(n) * 36 + size_t(tris) * 36 + 4) return;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t part;
        float v[6];
        memcpy(&part, &b[m + 8 + i * 36], 4), memcpy(v, &b[m + 8 + i * 36 + 12], 24);
        const mcore::V lo = mcore::v3(v[0], v[1], v[2]), hi = mcore::v3(v[3], v[4], v[5]);
        if (!part || part > uint32_t(mlife::kMostPart) || !mcore::fin(lo) || !mcore::fin(hi)) continue;
        f->box[int(part)] = {lo, hi};
        const auto own = f->loose.find(int(part));
        uint32_t first, count;
        memcpy(&first, &b[m + 8 + i * 36 + 4], 4), memcpy(&count, &b[m + 8 + i * 36 + 8], 4);
        if (own == f->loose.end() || first > tris || count > tris - first) continue;
        mlife::Ent& x = f->w->e[own->second];
        if (!count && x.hi.x > x.lo.x) continue;
        mcore::V a = mcore::v3(1e9f, 1e9f, 1e9f), z = a * -1;
        double vol = 0;
        bool good = true;
        const auto take = [&](const mcore::V& p) { const mcore::V q = x.rot.turnBack(p - x.pos); good &= mcore::fin(q); a = mcore::v3(std::min(a.x, q.x), std::min(a.y, q.y), std::min(a.z, q.z)), z = mcore::v3(std::max(z.x, q.x), std::max(z.y, q.y), std::max(z.z, q.z)); };
        for (uint32_t t = first; t < first + count; ++t) {
            mcore::V c[3];
            for (int k = 0; k < 3; ++k) { float g[3]; memcpy(g, &b[m + 8 + size_t(n) * 36 + size_t(t) * 36 + size_t(k) * 12], 12); c[k] = mcore::v3(g[0], g[1], g[2]), take(c[k]); }
            vol += double(mcore::dot(c[0] - lo, mcore::cross(c[1] - lo, c[2] - lo))) / 6;
        }
        if (!count) for (int k = 0; k < 8; ++k) take(mcore::v3(k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z));
        if (!good || !(z.x > a.x && z.y > a.y && z.z > a.z)) continue;
        x.lo = a, x.hi = z;
        if (x.mass <= 0) x.mass = float(std::min(2000., std::max(1., std::fabs(vol) * 300 * (x.num("massscale") > 0 ? x.num("massscale") : 1))));  // the file doesn't say: as light wood
    }
}
void ownBoxes(Files* f) {  // a loose thing without a shape in .rparts, whose box the map's list has: it moves too
    for (const auto& k : f->loose) {
        const mlife::Ent& x = f->w->e[k.second];
        if (!(x.hi.x > x.lo.x) || f->box.count(k.first)) continue;
        mcore::V lo = mcore::v3(1e9f, 1e9f, 1e9f), hi = lo * -1;
        for (int c = 0; c < 8; ++c) {
            const mcore::V p = x.pos + x.rot.turn(mcore::v3(c & 1 ? x.hi.x : x.lo.x, c & 2 ? x.hi.y : x.lo.y, c & 4 ? x.hi.z : x.lo.z));
            lo = mcore::v3(std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)), hi = mcore::v3(std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z));
        }
        if (mcore::fin(lo) && mcore::fin(hi)) f->box[k.first] = {lo, hi};
    }
}
namespace stand { std::unique_ptr<mstand::Cast> read(const std::wstring& path, const std::wstring& dir, const mlife::World* w); }
std::unique_ptr<Files> readFiles(const maps::Map& m, bool all) {
    auto f = std::make_unique<Files>();
    f->name = m.name;
    Files* to = f.get();
    const std::wstring ents = beside(m, L".ents.json"), boxes = beside(m, L".rparts"), snd = beside(m, L".sounds.json"), sky = beside(m, L".env.json"), own = beside(m, L".env.txt"), folks = beside(m, L".scenes.json"), dir = maps::g_list.dir;
    f->job = Worker([=] {
        std::string s;
        if (!hl2core::readSmall(ents, &s, (16u << 20) + 1)) to->noEnts = "no .ents.json beside it";
        else if (s.size() > 16u << 20) to->noEnts = "its .ents.json is over 16 MB";
        else {
            auto w = std::make_unique<mlife::World>();
            to->noEnts = w->load(s);
            if (to->noEnts.empty()) to->w = std::move(w);
        }
        if (all) {
            if (to->w) for (size_t i = 0; i < to->w->e.size(); ++i) if (to->w->e[i].c == mlife::C_PHYS && to->w->e[i].part) to->loose[to->w->e[i].part] = i;
            readBoxes(boxes, to);
            if (to->w) ownBoxes(to);
            s.clear();
            if (hl2core::readSmall(snd, &s, 16u << 20)) { const std::string why = to->book.load(s); if (!why.empty()) logf("map life: the map's sounds aren't used: %s", why.c_str()); }
            s.clear();
            if (hl2core::readSmall(sky, &s, 1u << 20)) env::fromJson(s, &to->want);
            s.clear();
            if (hl2core::readSmall(own, &s, 1u << 16)) env::fromText(s, &to->want);
            to->cast = stand::read(folks, dir, to->w.get());
        }
        to->done = true;
    });
    return f;
}

// ---- What the map's things ask of the game ----
struct Game : mlife::Host {
    mlife::World* w = nullptr;
    void say(const char* s) override { logf("map life: %s", s); }
    bool partsOk() const { return meshdraw::g.b && vdb::partsOk(meshdraw::g.b->header.vodka_flags, meshdraw::g.b->header.minor); }
    bool blocked(int part, const mlife::Xf& next) override {
        if (!partsOk()) return false;
        __if_exists(mfloor::setPart) {
            mfloor::Move m;
            memcpy(m.r, next.r, sizeof m.r), m.t = vec(next.t.x, next.t.y, next.t.z);
            return mfloor::blocked(part, m);
        }
        __if_not_exists(mfloor::setPart) {  // your middle in its box
            const auto i = g_files->box.find(part);
            if (i == g_files->box.end() || flying()) return false;
            const mcore::V p = next.back(w->you.mid), lo = i->second.first, hi = i->second.second;
            return p.x > lo.x - .3f && p.y > lo.y - .3f && p.z > lo.z - .9f && p.x < hi.x + .3f && p.y < hi.y + .3f && p.z < hi.z + .9f;
        }
    }
    int under() override {
        __if_exists(mfloor::partUnder) { return flying() ? 0 : mfloor::partUnder(mfloor::moverOf(me())); }
        __if_not_exists(mfloor::partUnder) { return 0; }
    }
    bool clear(mcore::V a, mcore::V b) override { return !mfloor::g_floor || !mcore::ray(*mfloor::g_floor, a, b, mcore::FRONT).any; }
    bool ground(mcore::V p, float up, float down, mcore::V* to) override {
        if (!mfloor::g_floor) return false;
        float z = 0;
        if (solidUnder(p, up, down, 0, false, &z) < 0) return false;
        return *to = mcore::v3(p.x, p.y, z), true;
    }
    int below(mcore::V p, float up, float down, int but, float* z) override { return mfloor::g_step != mfloor::ON || !mfloor::g_floor || !partsOk() ? -2 : solidUnder(p, up, down, but, true, z); }
    int solidUnder(mcore::V p, float up, float down, int but, bool loose, float* z) {  // the highest: a part of the map (a lift), 0 its floor, -1 nothing
        const mcore::V a = p + mcore::v3(0, 0, up), b = p - mcore::v3(0, 0, down);
        mcore::Hit h = mcore::ray(*mfloor::g_floor, a, b, mcore::FRONT);
        int part = h.any && h.n.z > .5f ? 0 : -1;
        if (part == 0) *z = h.at.z;
        if (mfloor::g_parts && partsOk()) for (const auto& q : mfloor::g_parts->all) {
            if (!q->solid || q->id == but || p.x < q->lo.x || p.x > q->hi.x || p.y < q->lo.y || p.y > q->hi.y || (!loose && g_files->loose.count(q->id))) continue;
            h = mcore::ray(*q, a, b, mcore::FRONT);
            if (h.any && h.n.z > .5f && (part < 0 || h.at.z > *z)) part = q->id, *z = h.at.z;
        }
        return part;
    }
    int partBelow(mcore::V p, float up, float down, mcore::V* to) override { const mcore::Hit h = partHit(p + mcore::v3(0, 0, up), p - mcore::v3(0, 0, down)); return h.any && h.n.z > .5f ? *to = h.at, h.part : 0; }
    int partBetween(mcore::V a, mcore::V b) override { return partHit(a, b).part; }
    static mcore::Hit partHit(mcore::V a, mcore::V b) {  // what the floor knows of the map's moving parts: each where it is now, its own shape
        mcore::Hit best;
        if (mfloor::g_parts) for (const auto& p : mfloor::g_parts->all) if (p->solid) if (const mcore::Hit h = mcore::ray(*p, a, b, mcore::FRONT); h.any && (!best.any || h.t < best.t)) best = h;
        return best;
    }
    bool bounds(int part, mcore::V* lo, mcore::V* hi) override {
        const auto i = g_files->box.find(part);
        return i != g_files->box.end() ? *lo = i->second.first, *hi = i->second.second, true : false;
    }
    int onPart(int part, mcore::V p, float up, float down, mcore::V* to) override {
        const mcore::Part* const q = mfloor::g_parts ? mfloor::g_parts->find(part) : nullptr;  // looked up each time: a list kept from the map before pointed at freed parts
        if (!q) return -1;
        const mcore::Hit h = mcore::ray(q->f, p + mcore::v3(0, 0, up), p - mcore::v3(0, 0, down), mcore::FRONT);
        return h.any && h.n.z > .5f ? *to = h.at, 1 : 0;
    }
    void teleport(mcore::V feet, float heading, bool turn) override {
        const Ped p = me();
        const Entity mover = mfloor::moverOf(p);
        const Vector3 to = toWorld(feet), up = vec(0, 0, mfloor::liftOf(mover));
        float h = heading * .017453293f;
        while (h > 3.1415927f) h -= 6.2831853f;
        while (h < -3.1415927f) h += 6.2831853f;
        if (!turn) h = ENTITY::GET_ENTITY_HEADING(mover);
        if (!finite(to)) return;
        if (g_flying) { g_flyAt = to + up; if (turn) ENTITY::SET_ENTITY_HEADING(p, h); return; }
        places::hold(mover, to + up);  // held there till the floor is under you, as when you arrive (walk.h)
        ENTITY::SET_ENTITY_HEADING(mover, h);
        places::g_shieldOff = GetTickCount64() + 2500, guardMe(p);
        if (mfloor::g_step != mfloor::OFF && mfloor::g_step != mfloor::FAILED) mfloor::begin(maps::g_here.map.at, mover, to, h, 6, 1.5f, &maps::g_here.map.start);  // also while the floor of the spot before is still coming: the last one counts
        else if (mfloor::g_step == mfloor::OFF) ENTITY::FREEZE_ENTITY_POSITION(mover, FALSE);  // no floor comes here: nobody would let go of you
    }
    void push(mcore::V v) override {
        const Entity mover = mfloor::moverOf(me());
        if (flying()) return;
        const Vector3 has = speedOf(mover), d = vec(v.x, v.y, v.z);
        const float want = size(d), is = want > .01f ? dot(has, d * (1 / want)) : 0;
        if (want > .01f && is < want) ENTITY::SET_ENTITY_VELOCITY(mover, has + d * ((want - is) / want));
    }
    void hurt(float d) override {  // never to death, unless you allowed it (maplife.txt maykill=1): the game counts from half its most to the most
        const Ped p = me();
        if (flying() || isDown() || placeSafe()) return;
        const int most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), is = ENTITY::GET_ENTITY_HEALTH(p), least = g_mayKill ? 0 : most / 2 + std::max(5, most / 20);
        const int to = std::max(least, is - int(d * most / 200 + .5f));
        if (to < is) ENTITY::SET_ENTITY_HEALTH(p, to, Entity{}, FALSE, FALSE);
    }
    void level(const std::string& map, const std::string& mark) override {
        const ULONGLONG t = GetTickCount64();
        if (!g.nextMap.empty()) return;
        const int i = maps::indexOf(maps::g_list.maps, map);
        const Ped p = me();
        const Entity mover = mfloor::moverOf(p);
        if (mover == Entity(p) && PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) {
            if (t - g.toldAt > 8000) g.toldAt = t, notify(mfloor::kPassenger), logf("map life: a passenger at the way to %s", map.c_str());
            return;
        }
        if (i < 0) {
            const maps::pick::Row* const r = maps::pick::rowOf(map);
            const maps::pick::St s = r ? maps::pick::of(*r) : maps::pick::GET;
            if (t - g.toldAt > 8000) g.toldAt = t, notify(s == maps::pick::MAKING ? "The next map is being made right now. Come back here when Q > Maps shows it as ready" : s == maps::pick::WAITING ? "The next map waits to be made. Q > Maps: open it and press Do This Next" : "The way goes on to another map you haven't added yet. Q > Maps shows which ones you can add"), logf("map life: the next map (%s) isn't in the list", map.c_str());
            return;
        }
        if (!(mover == Entity(p)) && !mfloor::carries(mover)) {
            if (t - g.toldAt > 8000) g.toldAt = t, notify("The vehicle is stuck to something else: take that off first, then drive through again");
            return;
        }
        g.nextMap = map, g.nextMark = mark, g.levelAt = t, g.way = {};
        if (!(mover == Entity(p)) && maps::floorOf(maps::g_list.maps[size_t(i)]) && !maps::notNow()) {  // held at once: it doesn't run on into the end of this map
            g.way.car = mover, g.way.at = ENTITY::GET_ENTITY_COORDS(mover, FALSE), g.way.v = speedOf(mover), g.way.heading = ENTITY::GET_ENTITY_HEADING(mover);
            if (!finite(g.way.v)) g.way.v = vec(0, 0, 0);
            mfloor::pack(mover), mfloor::keepRide(mover), ENTITY::FREEZE_ENTITY_POSITION(mover, TRUE);
        }
        g_ahead = readFiles(maps::g_list.maps[size_t(i)], false);  // for its landmark
    }
    void fade(const mlife::Fade& f) override { g.fade = f, g.fadeAt = GetTickCount64(); }
    void shake(float a, float sec) override {
        if (a <= 0) { if (g.shakeEnd) CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE); g.shakeEnd = 0; return; }
        CAM::SHAKE_GAMEPLAY_CAM(int(joaat("ROAD_VIBRATION_SHAKE")), within(a, .05f, 1) * 2);  // GUESS: that this build has a shake of that name
        g.shakeEnd = GetTickCount64() + ULONGLONG(within(sec, .2f, 15) * 1000);
    }
    void text(const std::string& s, float sec, uint32_t c) override {
        std::string plain;
        for (const char k : s.substr(0, 300)) plain += uint8_t(k) < 32 ? ' ' : k;
        if (g.texts.size() >= 5) g.texts.erase(g.texts.begin());
        g.texts.push_back({plain, c, GetTickCount64() + ULONGLONG(within(sec, 1, 20) * 1000)});
    }
    void light(int line, bool on) override { maplights::setLight(line, on); }
    void sound(int i, mlife::SoundDo d, const std::string& n, float v) override {
        if (d == mlife::S_PLAY) noise::play(*w, i, n, w->e[size_t(i)].c == mlife::C_SOUND);
        else if (d == mlife::S_LOOP) noise::motor(*w, i, n);
        else if (d == mlife::S_STOP) noise::g_mix.stopOwner(i, .2f);
        else if (d == mlife::S_VOLUME) noise::g_mix.volume(i, v);
        else noise::g_mix.pitch(i, v);
    }
    void scape(int i) override { noise::scape(*w, i); }
    void boom(mcore::V at, float damage, float radius) override;
    void locked(int i) override {  // said once for a door, and again if you come back to it later
        static std::string mesh;
        static std::unordered_map<int, ULONGLONG> told;
        if (mesh != g.mesh) mesh = g.mesh, told.clear();
        const ULONGLONG t = GetTickCount64();
        if (const auto k = told.find(i); k != told.end() && t - k->second < 30000) return;
        told[i] = t;
        notify("This door is locked by the map");
        logf("map life: E at a door that is locked: %s %d", w->e[size_t(i)].cls.c_str(), w->e[size_t(i)].id);
    }
    void burn(mcore::V at) override;
} g_host;
#include "mapstand.h"
#include "mappeople.h"
#include "ladders.h"
#include "maploose.h"
#include "mapram.h"
void loose::hits(mlife::World& w, const Entity& e, int ent, const mcore::V& v) {  // a thing or a car that isn't yours to drive: hits what is before it
    if (e == mfloor::moverOf(me())) return;
    const bool own = ent >= 0;
    w.ram(smash::ramOf(e, v, own ? w.kgOf(ent) : isCar(e) ? smash::carKg(sizesOf(keyOf(e))) : 40.f, 0), .13f, mlife::kYou, ent);
}
// GUESS: 5 is a car's kind of blast (tools.h uses it), 3 a bottle of petrol; the game has no radius to set, so Source's damage (100: a whole life) and radius
// together say how strong
void Game::boom(mcore::V at, float damage, float radius) {
    const ULONGLONG t = GetTickCount64();
    smash::g_ours.push_back({toWorld(at), t});
    mapScorch(toWorld(at), within(radius * .5f, 1, 6));  // mapmarks.h: soot
    FIRE::ADD_EXPLOSION(toWorld(at), 5, within(damage / 100 * .6f + radius / 10 * .6f, .2f, 2), TRUE, FALSE, within(damage / 200, .1f, 1));
}
void Game::burn(mcore::V at) {
    const ULONGLONG t = GetTickCount64();
    smash::g_ours.push_back({toWorld(at), t});
    FIRE::ADD_EXPLOSION(toWorld(at), 3, .2f, TRUE, FALSE, 0.f);
}
void readOption() {
    g_read = true;
    FILE* f = file(L"Rykers\\maplife.txt", L"rb");
    if (!f) return;
    char b[2000] = {};
    fread(b, 1, sizeof b - 1, f), fclose(f);
    if (const char* s = strstr(b, "on=")) g_on = atoi(s + 3) != 0;
    if (const char* s = strstr(b, "sounds=")) noise::g_volume = std::max(0, std::min(100, atoi(s + 7)));
    if (const char* s = strstr(b, "maykill=")) g_mayKill = atoi(s + 8) != 0;
    if (const char* s = strstr(b, "people=")) folk::g_want = atoi(s + 7) != 0;
    if (const char* s = strstr(b, "loose=")) loose::g_want = atoi(s + 6) != 0;
    if (const char* s = strstr(b, "break=")) g_breaks = atoi(s + 6) != 0;
    if (const char* s = strstr(b, "own=")) stand::g_want = atoi(s + 4) != 0;
}
void writeOption() {
    sea::look(true);  // the player may just have changed it
    keepf(L"Rykers\\maplife.txt", "on=%d\nsounds=%d\nmaykill=%d\npeople=%d\nloose=%d\nbreak=%d\nown=%d\nsea=%d\n", int(g_on), int(noise::g_volume), int(g_mayKill), int(folk::g_want), int(loose::g_want), int(g_breaks), int(stand::g_want), int(sea::g_way));
    sea::g_add = false;
}


// ---- Beginning and end ----
bool g_restOn = false;  // the floor that is on knows what stands at rest
void setSolid(int part, const mlife::Xf& at, bool solid) {
    __if_exists(mfloor::setPart) {
        mfloor::Move m;
        memcpy(m.r, at.r, sizeof m.r), m.t = vec(at.t.x, at.t.y, at.t.z);
        mfloor::setPart(part, m, solid);
    }
}
void atRest() {  // nothing of the map moves: its lifts, floors and crates hold you where they are drawn, its doors let you through
    const bool floorOn = mfloor::g_step == mfloor::ON;
    if (floorOn && !g_restOn && g_files->w) for (size_t i = 0; i < g_files->w->e.size(); ++i) if (const int part = g_files->w->e[i].part) setSolid(part, mlife::Xf(), g_files->w->solidAtRest(int(i)));
    g_restOn = floorOn;
}
bool g_viaMark = false;  // the trip that is on came through a landmark
std::string g_viaFrom;   // off that map
void want(const maps::Map& m) {  // maps.h go(): read meanwhile
    if (!g_read) readOption();
    g_files.reset(), g_viaMark = g_restOn = false, g_viaFrom.clear();
    g_files = readFiles(m, true);  // also when Map Life is off: what is solid is in there (atRest)
}
void off(bool loading) {
    if (g.on) {
        logf("map life: off");
        if (g.shakeEnd && !loading) CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE);
        env::back(loading);
    }
    ladder::off(loading);
    if (!loading && exists(g.way.car)) ENTITY::FREEZE_ENTITY_POSITION(g.way.car, FALSE);  // held for a trip that hadn't begun; who goes on holds it again (maps.h)
    if (const mlife::World* w = world(); w && w->broke) logf("map life: %d of its things broke, %d pieces flew, %d blasts; your car went through %d", w->broke, w->flew, w->booms, smash::g_smashed);
    loose::off(loading);
    smash::off();
    folk::off(loading);
    stand::off();
    noise::off();
    maplights::g_dark.clear(), maplights::g_mapStrength = 1, maplights::g.sortAt = 0;
    maplights::allBack();
    g = S{};
    g_files.reset(), g_ahead.reset();
}
void begin() {
    Files& f = *g_files;
    const maps::Map& m = maps::g_here.map;
    g = S{};
    g.on = true, g.map = m.name, g.mesh = maps::g_here.mesh, g.at = m.at, g.last = GetTickCount64();
    env::g_want = f.want;
    env::apply();
    if (!f.want.ents) f.still = true, f.noEnts = "turned off in its .env.txt";
    noise::g_book = std::move(f.book), noise::g_dir = maps::g_list.dir + L"\\sounds";
    noise::g_mapVolume = f.want.sounds;
    if (f.want.lights >= 0) maplights::g_mapStrength = f.want.lights;
    if (!f.w || f.still) return void(logf("map life: %s: nothing of its own runs: %s", m.name.c_str(), f.noEnts.c_str()));
    mlife::World& w = *f.w;
    w.globals = &g_globals, w.viaLandmark = g_viaMark, w.cameFrom = g_viaFrom, w.skipScenes = f.want.scenes, g_viaMark = false;
    g_host.w = &w;
    w.start(g_host);
    stand::begin();
    if (w.settled) logf("map life: %d loose things hung in the air: put down", w.settled);
    std::string odd;
    int n = 0;
    for (const auto& u : w.unknown) { n += u.second; if (odd.size() < 300) odd += (odd.empty() ? "" : ", ") + u.first; }
    logf("map life: %s: %zu things read, %d parts (%zu boxes), %zu sounds, %d things of %zu classes aren't done%s%s", m.name.c_str(), w.e.size(), w.parts, f.box.size(), noise::g_book.sounds.size(), n, w.unknown.size(), odd.empty() ? "" : ": ", odd.c_str());
}
bool ready() {  // on the map, and standing (or flying)
    return maps::g_here.on && !maps::busy() && !places::g_land.on && (mfloor::g_step == mfloor::ON || mfloor::g_step == mfloor::OFF || mfloor::g_step == mfloor::FAILED);
}

// ---- The next map: where you stand from the landmark, there as here ----
void letRide() {  // no way on after all: it drives on as it was
    const auto way = g.way;
    g.way = {};
    if (maps::busy() || !exists(way.car)) return;
    ENTITY::FREEZE_ENTITY_POSITION(way.car, FALSE);
    mfloor::unpack(true, way.v);
    mfloor::keepRide(way.car, GetTickCount64() + 1000);
    mfloor::g_launch = {way.car, way.v, GetTickCount64() + 400};
    ENTITY::SET_ENTITY_VELOCITY(way.car, way.v);
}
void levelTick(ULONGLONG t) {
    if (g.nextMap.empty()) return;
    if (g_ahead && !g_ahead->done && t < g.levelAt + 10000) return;  // levelAt may be a moment after t: t - levelAt would be huge, and the landmark never waited for
    const int i = maps::indexOf(maps::g_list.maps, g.nextMap);
    const std::string to = g.nextMap, mark = g.nextMark;
    g.nextMap.clear();
    mlife::World* w = world();
    if (i < 0 || !w || maps::notNow()) { g_ahead.reset(), letRide(); return; }
    const maps::Map m = maps::g_list.maps[size_t(i)];
    maps::Link k;
    k.to = to;
    const mlife::World* next = g_ahead && g_ahead->done ? g_ahead->w.get() : nullptr;
    if (next && w->landmarks.count(mark) && next->landmarks.count(mark)) {
        const bool ride = exists(g.way.car);
        const mcore::V feet = ride ? toMap(g.way.at) - mcore::v3(0, 0, mfloor::liftOf(g.way.car)) : w->you.feet;
        const mcore::V p = next->landmarks.at(mark) + (feet - w->landmarks.at(mark));
        if (ride) k.v = g.way.v;
        k.at = vec(m.at.x + p.x, m.at.y + p.y, m.at.z + p.z);
        const float v[3] = {k.at.x, k.at.y, k.at.z};
        k.heading = (ride ? g.way.heading : ENTITY::GET_ENTITY_HEADING(mfloor::moverOf(me()))) * 57.29578f;
        if (k.heading < 0) k.heading += 360;
        k.spot = maps::inBox(v);
    }
    for (const maps::Link* l : {&maps::g_here.map.next, &maps::g_here.map.prev}) if (!k.spot && l->to == to && l->spot) k = *l;  // else as maps.txt says
    g_ahead.reset();
    logf("map life: on to %s%s", to.c_str(), k.spot ? "" : ", at its start (no landmark in both)");
    const std::string here = g.map;
    maps::go(m, &k);  // when it goes, all of this map (g) is gone
    g_viaMark = k.spot && maps::busy(), g_viaFrom = g_viaMark ? here : std::string();
    if (!maps::busy()) letRide();
}

// ---- Every tick on the map ----
void tick(ULONGLONG t) {
    if (!g_files || !g_files->done || g_files->name != maps::g_here.map.name) return;
    if (!g_on) return atRest();
    if (!g.on) { if (!ready()) return; begin(); }
    if (g_files->still) return atRest();
    mlife::World* w = world();
    if (!w) return;
    LARGE_INTEGER q, a, b;
    QueryPerformanceFrequency(&q), QueryPerformanceCounter(&a);
    const Ped p = me();
    const Entity mover = mfloor::moverOf(p);
    mlife::You y;
    Vector3 c, r;
    keeplit::eye(&c, &r);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(mover, FALSE), dir = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x)), v = speedOf(mover);
    const bool held = ready() && !isDown();
    y.there = held && finite(at) && finite(c), y.car = !(mover == Entity(p)), y.dt = float(t - g.last) / 1000;
    y.mid = toMap(at), y.feet = y.mid - mcore::v3(0, 0, mfloor::liftOf(mover));
    y.look = mcore::v3(dir.x, dir.y, dir.z), y.eye = toMap(c + dir * within(dot(at - c, dir) - .3f, 0, 15));  // beside you, on the line you look along
    if (finite(v)) y.v = mcore::v3(v.x, v.y, v.z);
    if (y.car) {
        if (!(g.noseOf == mover)) g.noseOf = mover, g.nose = mfloor::hullOf(mover).halfL;
        y.nose = mcore::aheadOf(ENTITY::GET_ENTITY_HEADING(mover)) * g.nose;
    }
    const bool may = held && gameInFront() && !g_open && !g_typing && !holding(), e = may && (GetAsyncKeyState('E') & 0x8000) != 0;
    y.use = e && !g.eWas, y.held = e, g.eWas = e || !may;
    g.last = t;
    loose::before(*w, t);
    if (ladder::busy() && w->lookedAt() < 0) y.use = false;  // E is the ladder's, but for a hatch or a button you look at
    w->breaksOn = g_breaks, w->debris = g_breaks && g_host.partsOk();
    w->tick(g_host, y);
    ladder::tick(*w, y, held, t);
    if (w->debris) smash::tick(*w, y, t);  // else the map stays as it is drawn, and solid
    if (held && !y.car && t >= g.shotAt && PED::IS_PED_SHOOTING(p)) g.shotAt = t + 90, w->shot(y.eye, y.look);
    loose::after(*w, y, t);
    w->partsNow(&g.parts);
    if (boats::here()) for (mcore::Pool& pool : boats::g_water->all) if (pool.ent >= 0) {  // water that goes up and down
        const auto i = std::find_if(w->e.begin(), w->e.end(), [&](const mlife::Ent& x) { return x.id == pool.ent; });
        if (i == w->e.end()) continue;
        const float up = w->at(int(i - w->e.begin())).to(i->pos).z - i->pos.z;
        pool.rate = y.dt > 0 ? within((up - pool.up) / y.dt, -5.f, 5.f) : 0, pool.up = up;
    }
    const bool floorOn = mfloor::g_step == mfloor::ON;
    if (floorOn && !g.floorOn) folk::begin(beside(maps::g_here.map, L".rnav"));
    if (floorOn && !g.floorOn && mfloor::g_parts) for (const mlife::Ent& x : w->e) if (!x.drawn && x.part) if (mcore::Part* q = mfloor::g_parts->find(x.part)) q->seen = false;
    if (floorOn && !g.floorOn) for (auto& s : g.sent) s.second.solid = !s.second.solid;  // a floor read anew knows no part yet: all of them again
    g.floorOn = floorOn;
    const bool ok = g_host.partsOk();
    if (!ok && w->parts && !g.toldOld) g.toldOld = true, logf("map life: this Vodka can't move parts (bridge below 1.1): they stay as drawn, you walk through the doors and the rest holds you");
    for (const mlife::PartNow& k : g.parts) {
        Sent& s = g.sent[k.part];
        const mlife::Xf at = ok ? k.m : mlife::Xf();  // where it is drawn
        const bool solid = ok ? k.solid : w->solidAtRest(k.ent), change = !s.known || !mlife::same(s.m, at) || s.solid != solid || s.hidden != k.hidden;
        if (!change) continue;
        if (s.known ? !mlife::same(s.m, at) || s.hidden != k.hidden : !k.rest) s.settle = kSettle;
        s.m = at, s.solid = solid, s.hidden = k.hidden, s.known = true;
        setSolid(k.part, at, solid);
        if (folk::g_mesh && k.part < 65535) navgta::g_group.doors.set(uint16_t(k.part), k.rest && solid ? nav::D_CLOSED : nav::D_OPEN);
    }
    for (const mlife::Ent& x : w->e) {  // a lamp that hangs on a door, a lift, a train: it goes along where that is drawn
        if (x.light < 0 || (x.parent < 0 && !g.lampsMoved.count(x.light))) continue;
        const mlife::Xf now = ok && x.parent >= 0 ? w->at(int(&x - w->e.data())) : mlife::Xf();
        if (mlife::same(now, mlife::Xf()) ? !g.lampsMoved.erase(x.light) : !(g.lampsMoved[x.light] = true)) continue;
        maplights::moveLight(x.light, now.r, vec(now.t.x, now.t.y, now.t.z));
    }
    const Vector3 right = vec(std::cos(r.z), std::sin(r.z), 0);
    noise::tick(*w, toMap(c), mcore::v3(right.x, right.y, right.z), y.dt, t);
    folk::tick(*w, at, t);
    levelTick(t);
    QueryPerformanceCounter(&b);
    g.ms = g.ms * .95 + double(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart * .05;
}
void draw(vdb::Item it) {  // the map for Vodka, and each part that isn't as the file has it
    g.items = 0;
    mlife::World* w = world();
    if (!w || !maps::g_here.on || g.mesh != maps::g_here.mesh || !g_host.partsOk()) return meshdraw::add(it);
    std::vector<std::pair<float, const mlife::PartNow*>> v;
    for (const mlife::PartNow& k : g.parts) {
        const mlife::Ent& x = w->e[size_t(k.ent)];
        Sent& s = g.sent[k.part];
        if (!x.drawn || (k.rest && !k.hidden && k.skin == x.skin0 && !s.settle)) continue;
        v.push_back({mcore::len(k.m.to(x.pos) - w->you.mid), &k});
    }
    const size_t most = size_t(kMostParts - w->piecesNow());
    if (v.size() > most) std::nth_element(v.begin(), v.begin() + long(most), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; }), v.resize(most);
    if (!v.empty() || w->piecesNow()) it.flags |= vdb::SPLIT;
    meshdraw::add(it);
    g.items = smash::draw(it);
    for (const auto& n : v) {
        const mlife::PartNow& k = *n.second;
        Sent& s = g.sent[k.part];
        vdb::Item o = it;
        o.flags = vdb::partFlags(k.part, k.skin == w->e[size_t(k.ent)].skin0 ? 0 : k.skin) | (k.moving || s.settle ? vdb::MOVING : 0u) | (k.hidden ? vdb::HIDDEN : 0u);
        o.key = 0x50000000u | uint32_t(k.part);
        for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) o.m[a][b] = k.m.r[b][a];  // rows: its axes in the world
        o.m[3][0] = it.m[3][0] + k.m.t.x, o.m[3][1] = it.m[3][1] + k.m.t.y, o.m[3][2] = it.m[3][2] + k.m.t.z;
        if (!k.moving && s.settle) --s.settle;
        meshdraw::add(o), ++g.items;
    }
}
void overlay(ULONGLONG t) {  // fades, the map's texts, the small list
    if (!g.on) return;
    if (g.shakeEnd && t >= g.shakeEnd) g.shakeEnd = 0, CAM::STOP_GAMEPLAY_CAM_SHAKING(FALSE);
    if (g.fadeAt) {
        const float s = float(t - g.fadeAt) / 1000, in = std::max(.01f, g.fade.in), hold = g.fade.stay ? 8.f : g.fade.hold;  // "stays" ends after 8 s: nobody is left in the dark
        const float k = g.fade.from ? (s < hold ? 1 : 1 - (s - hold) / in) : s < in ? s / in : s < in + hold ? 1.f : 0.f;
        if (k <= 0 && s > 0) g.fadeAt = 0;
        else if (meshdraw::drawing(t)) drawRect(0, 0, 1, 1, (g.fade.rgba & 0xFFFFFF00u) | uint32_t(float(g.fade.rgba & 255) * within(k, 0, 1)));
    }
    g.texts.erase(std::remove_if(g.texts.begin(), g.texts.end(), [&](const Text& x) { return t >= x.until; }), g.texts.end());
    float y = .66f;
    for (const Text& x : g.texts) for (const std::string& l : wrapped(x.s, .024f, .6f)) drawText(l.c_str(), .5f, y, .024f, x.rgba, 1), y += .03f;
    mlife::World* w = world();
    if (!g_list || !w) return;
    drawRect(.015f, .2f, .3f, .3f, thin(kBack, 0xC8));
    char s[200];
    y = .206f;
    const auto say = [&](const char* k, uint32_t c) { drawText(k, .021f, y, .0155f, c, 0), y += .0195f; };
    snprintf(s, sizeof s, "Map Life: %zu things, %d parts, %d moved, %d sounds, %.2f ms", w->e.size(), w->parts, g.items, noise::g_mix.playing(), g.ms), say(s, kText);
    snprintf(s, sizeof s, "%zu events wait, %llu done, %llu dropped", w->waiting(), static_cast<unsigned long long>(w->ran), static_cast<unsigned long long>(w->dropped)), say(s, kDim);
    if (const int i = w->lookedAt(); i >= 0) snprintf(s, sizeof s, "E: %s %s%s", w->e[size_t(i)].cls.c_str(), w->e[size_t(i)].name.c_str(), w->e[size_t(i)].locked ? " (locked)" : ""), say(s, kPink);
    for (size_t i = w->recent.size(); i-- > 0;) say(w->recent[i].substr(0, 60).c_str(), kDim);
}
void idle(bool loading, ULONGLONG t) {  // every tick, on a map or not: what is still owed after a load
    if (!g_read) readOption();
    env::tick(loading, t);
    if (!loading) ladder::handsBack(t);  // here: also when the map is gone
    sea::tick(maps::g_here.on || (maps::busy() && maps::g_trip.from), loading, t);  // also with Map Life off, and on the way to the next map
    if (maps::g_here.on && !loading && sea::g_add) sea::addLine();  // so that sea= can be found there
    if (!maps::out() && !g_globals.empty()) g_globals.clear();
}
void turn(bool on) {
    g_on = on, writeOption();
    off(false);
    if (maps::g_here.on && !maps::busy()) want(maps::g_here.map);
}
const char* line() {  // on the map's page
    if (!g_on) return "Map Life is off: doors, sounds and triggers of the map do nothing.";
    if (!g.on) return "";
    if (!world()) return "This map has no life file yet: the mounter makes it.";
    return !g_host.partsOk() && world()->parts ? "Doors can't move right now: you walk through them. Open the Rykers Mod app and press Fix." : "Map Life is on: E opens doors and presses buttons.";
}
bool keepWeather() {  // the player's own choice, by their own click
    if (!maps::g_here.on) return false;
    const std::wstring to = beside(maps::g_here.map, L".env.txt"), now = to + L".new";  // first beside it: a full disk leaves the one from before
    FILE* f = nullptr;
    if (_wfopen_s(&f, now.c_str(), L"wb") || !f) return false;
    const std::string s = env::keepText();
    const bool whole = fwrite(s.data(), 1, s.size(), f) == s.size(), ok = fclose(f) == 0 && whole && MoveFileExW(now.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(now.c_str());
    return ok;
}
}  // namespace maplife
bool onLadder() { return maplife::ladder::holds(); }
void mapLifeWant(const maps::Map& m) { maplife::want(m); }
void mapLifeOff(bool loading) { maplife::off(loading); }
void mapSeaOff(bool loading) { maplife::sea::off(loading); }
void mapLifeIdle(bool loading, ULONGLONG t) { maplife::idle(loading, t); }
void mapLifeTick(ULONGLONG t) { maplife::tick(t); }
void mapStepsTick(ULONGLONG t) { maplife::footsteps::tick(t); }
// For ladders and for what breaks: a surface by its name in scripts/surfaceproperties ("wood_crate", "metal"); "" when the map has no such data
std::string mapSurface(const Vector3& from, const Vector3& to) { return maplife::footsteps::at(from, to); }  // where that line meets the map or a part of it
std::string mapPartSurface(int part) { return maplife::footsteps::ofPart(part); }
void mapStep(const char* surface, int side, float loud, const Vector3& feet) { maplife::footsteps::play(surface, side, loud, feet); }  // a rung: mapStep("ladder", rung & 1, .6f, feet)
void mapLifeDraw(const vdb::Item& it) { maplife::draw(it), maplife::stand::draw(GetTickCount64()); }
void mapLifeOverlay(ULONGLONG t) { maplife::overlay(t); }
const char* mapLifeLine() { return maplife::line(); }
bool mapLifeOn() { return maplife::g_on; }
bool mapLooseOn() { return maplife::loose::g_want; }
bool mapBreaksOn() { return maplife::g_breaks; }
bool looseStandIn(const Entity& e) { return maplife::loose::standIn(e); }
Entity looseOfPart(int part) { return maplife::loose::ofPart(part); }
std::string loosePartWord(int part) {  // for the log: which of the map's things is drawn as that part
    const mlife::World* w = maplife::world();
    if (w) for (const mlife::Ent& x : w->e) if (x.part == part) return " (" + std::to_string(x.id) + " " + x.cls + ")";
    return " (part " + std::to_string(part) + ")";
}
std::string looseWord() { return maplife::loose::word(); }
void looseStandIns(std::vector<Entity>* out) { out->clear(); for (const auto& l : maplife::loose::g_all) out->push_back(l.e); }
void looseRemoved(const Entity& e) { maplife::loose::removed(e); }
bool mapPeopleOn() { return maplife::folk::g_want; }
bool mapStandThere() { return maplife::stand::there(); }  // this map has people of its own, and they can be drawn
bool mapStandOn() { return maplife::stand::g_want; }
int mapSoundsAt() { return maplife::noise::g_mapVolume >= 0 ? maplife::noise::g_mapVolume : maplife::noise::g_volume; }
void mapLifeClick(int what) {  // the page's buttons: 0 on or off, 1 the volume, 2 the list, 3 this weather kept
    if (what == 0) maplife::turn(!maplife::g_on), notify(maplife::g_on ? "Map Life is on: the map's own doors, sounds and triggers" : "Map Life is off: the map stands still");
    else if (what == 1) { const int v = (mapSoundsAt() / 10 * 10 + 10) % 110; maplife::noise::g_volume = v, maplife::noise::g_mapVolume = -1, maplife::writeOption(); }
    else if (what == 2) maplife::g_list = !maplife::g_list;
    else if (what == 4) {
        if (!maplife::folk::g_want) maplife::folk::g_want = true, maplife::folk::begin(maplife::beside(maps::g_here.map, L".rnav"));
        else maplife::folk::off(false), maplife::folk::g_want = false;
        maplife::writeOption();
    } else if (what == 5) maplife::loose::g_want = !maplife::loose::g_want, maplife::writeOption(), notify(maplife::loose::g_want ? "The map's loose things move when you touch them" : "The map's loose things stay where they lie");
    else if (what == 6) maplife::g_breaks = !maplife::g_breaks, maplife::writeOption(), notify(maplife::g_breaks ? "The map's things break: hit them, shoot them, drive into them" : "The map's things don't break");
    else if (what == 7) maplife::stand::g_want = !maplife::stand::g_want, maplife::writeOption(), notify(maplife::stand::g_want ? "The map's own people stand on it" : "The map is empty of its own people");
    else if (what == 3) notify(maplife::keepWeather() ? "Kept: this map has this weather and hour from now on" : "That couldn't be written");
}
