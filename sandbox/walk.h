// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Map Floors (Options > Sandbox, on unless turned off): the hidden floor under a map of the Maps tab (maps.h), so you walk on it, and drive the car you
// drive. Included by menu.h after places.h and before maps.h, inside its namespace. mounted_core.h does the work without the game (branch mounted-maps,
// ag\colmount: MOUNTED-FLOOR.md, ag\raycontact\RAYCONTACT.md); this is its game side, cut down to the Maps tab: one way in, no menu of its own.
//
// The floor file is <map>.rfloor beside the map's glb (tools\mapfloor.py of colmount, from the player's own BSP). It is read and checked in full on a thread
// of its own while Vodka loads the map, then turned into the glb's frame (mcore::toDrawFrame: the glb converter has GTA = Source (-y, x, z)), so a point of
// the floor is in the world at maps.txt's `at` plus that point, as Vodka draws the map. What holds you up is a few invisible, frozen slabs of two known props
// (BLOCKS.md: a small panel and a low slab), put every frame exactly where your feet, your wheels and the walls ahead are about to touch, tilted like the
// face there. At most kCap of them (160; never more than 200, and never into the room the game, Places, the map's lamps and Keep Maps Visible keep), at most 4
// new ones a frame. A catch puts a body that went through a floor back on top.
// - Arriving: maps.h holds you at the map's start; here, on the worker fiber, both props are made once over the map and must be solid where their size
//   says, and a moved one must be solid within 3 frames (the log says after how many). Then slabs come under you, and once a ray finds one under your
//   feet twice you are let go. When that can't be done (no file, a bad file, no room, the props): maps.h puts you in noclip as before.
// - Noclip (V) as ever: no slabs, no catches while you fly; it starts afresh when you land.
// - Off: every way off the map (maps.h leave()) takes every slab: Leave Map, another map, a load, death, sandbox off, story mode, the add-on going.
// Never on a list of things: not saved, not sent, not counted, not taken by Remove Everything or a gun (placePiece). Nothing is written to any file.
// Unproven until the game runs: that a moved frozen prop is solid in the next frame, that a slab appearing doesn't shove you, the ped's feet 1 m under
// its middle, the props' real sizes (read from the game).
bool onLadder();  // ladders.h
int mapSoundsAt();  // mapents.h: Map Sounds, 0 to 100
namespace mfloor {
constexpr uint64_t kSmall = 0x66AF8342B1F7ACE8ull, kBig = 0x2A81ED5D86BCB999ull;  // BLOCKS.md: the small panel (1.91 x 0.90 x 0.10) and the low slab (5.91 x 2.89 x 0.93)
constexpr uint64_t kSoft = 0x4C2D8C647F76FBAEull, kStone = 0xA13B2FAC152EF14Bull;  // for footsteps (stepcore.h): a foam mat (2.44 x 1.23 x 0.05) instead of the panel, a stone slab (6.01 x 3.00 x 0.75) instead of the big one
constexpr float kHip = 1.f;          // a person's middle over their feet (GUESS from areaa.h)
constexpr float kMostWide = 1000, kMostHigh = 1000;  // from the glb's origin; HL2's world is at most 832 m each way (32768 units)
constexpr int kLampRoom = 66;        // kept for the map's lamps (maplights.h, at most 64) and Keep Maps Visible's brick
constexpr char kPassenger[] = "You're a passenger: only the driver can take it to the next map. Stop, take the wheel yourself, or get out and walk through";
enum Step { OFF, WAITING, SETTLING, ON, FAILED };

struct Model { bool ok = false; uint64_t key = 0; Vector3 lo, hi; int thin = 2, lng = 0, mid = 1; float rise = 0; };
struct Reader { Worker job; std::atomic<bool> done{false}; std::unique_ptr<mcore::Floor> f; std::unique_ptr<mcore::Parts> parts; std::unique_ptr<mcore::Water> water; std::unique_ptr<mstep::Table> steps; std::string why, partsWhy, waterWhy, stepsWhy; double ms = 0; };
bool g_on = true, g_show = false;     // Map Floors; Show Slabs
std::unique_ptr<Reader> g_read;
std::wstring g_path;                  // the file asked for
std::shared_ptr<mcore::Floor> g_floor;  // settle() holds on to both while it waits: off() may come then
std::shared_ptr<mcore::Parts> g_parts;  // <map>.rparts: what moves (doors, lifts...). None: a map as before
std::unique_ptr<mstep::Table> g_steps;  // <map>.steps.json and .rsteps: the sounds of footsteps. None: GTA's own, as before
mstep::Options g_stepOptions;
bool g_soft = false, g_stone = false;   // the foam mat, the stone slab: what the floor here is made of
bool g_askedSoft = false, g_askedStone = false;  // what was asked for when it was laid (a slab that isn't in the game is asked for once)
void readStepOptions(ULONGLONG t);
bool softWanted() { return g_steps && g_stepOptions.on && g_stepOptions.soft && g_stepOptions.loud > 0 && mapSoundsAt() > 0; }  // no steps of ours: GTA's own stay
std::wstring g_soundDir;                // where the maps' sounds lie (maps.h)
ULONGLONG g_stepRead = 0;
uint64_t g_stepStamp = 1;
mcore::Contact* g_contact = nullptr;  // made once; its tables are fixed (no memory is taken per frame)
Model g_model[mcore::kSizes];
Entity g_ents[mcore::kHardCap];
std::unordered_set<uint64_t> g_ids;
Step g_step = OFF;
std::string g_why;                    // why it FAILED
uint32_t g_gen = 0;
int g_try = 0;                        // a start that failed is done once more, from nothing
int g_no = 0;                         // pieces the game refused in this start, and why
const char* g_noWhy = "";
Vector3 g_origin;                     // maps.txt's `at`: the floor's 0 0 0
struct Ask { Entity mover; Vector3 feet; float heading = 0, lift = kHip, drop = 3, up = 1.5f; bool has = false; Vector3 start; float startHeading = 0; Vector3 v; } g_ask;  // start: the map's own (the feet), if has. v: the speed a vehicle came with
struct Launch { Entity who; Vector3 v; ULONGLONG until = 0; } g_launch;  // it gets that speed until it has it
Entity g_rideSafe;                    // the vehicle on its way between two maps: nothing harms it (menu.h keptSafe)
ULONGLONG g_rideSafeTill = 0;         // 0: until it stands on the next map
int g_frames = -1, g_saidPool = -1;
uint64_t g_saidCatches = 0;
ULONGLONG g_stockAt = 0;              // when the next slabs to lie ready may be asked for
ULONGLONG g_t0 = 0, g_poolAt = 0, g_caughtAt = 0;
struct Last { bool has = false; Vector3 at; float heading = 0; ULONGLONG t = 0; } g_last;
struct Seen { bool has = false; Entity mover; bool rag = false; } g_seen;  // the last frame the floor ran: who moved, fallen over or not

mcore::V toMap(const Vector3& p) { return mcore::v3(p.x - g_origin.x, p.y - g_origin.y, p.z - g_origin.z); }
Vector3 toWorld(const mcore::V& p) { return vec(p.x + g_origin.x, p.y + g_origin.y, p.z + g_origin.z); }
bool piece(const Entity& e) { return e.valid() && g_ids.count(e.a) != 0; }
bool on() { return g_on; }
bool here() { return g_step == ON && g_floor; }
bool fileThere(const std::wstring& path) { const DWORD a = GetFileAttributesW(path.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
Entity moverOf(const Ped& p) {  // you, or the car you drive
    if (!PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return p;
    const Entity car = PED::GET_VEHICLE_PED_IS_USING(p, FALSE);
    return exists(car) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == p ? car : Entity(p);
}
mcore::Hull hullOf(const Entity& mover) {
    mcore::Hull h;
    Vector3 lo, hi;
    if (places::sizes(keyOf(mover), &lo, &hi)) h = {within((hi.x - lo.x) / 2, .2f, 3.f), within((hi.y - lo.y) / 2, .5f, 10.f), within(hi.z - lo.z, .6f, 5.f)};
    return h;
}
void keepRide(const Entity& car, ULONGLONG until = 0) {  // unharmed; until 0: as long as the trip takes
    const Entity was = g_rideSafe;
    g_rideSafe = car, g_rideSafeTill = until;
    if (was.valid() && !(was == car)) guardMe(was);
    if (car.valid()) guardMe(car);
}
float hipOf(const Entity& e) {  // resized (resize.h): their middle is that much higher or lower. An animal's is lower than a person's
    Vector3 lo, hi;
    const bool low = !(e == Entity(me())) && !PED::IS_PED_HUMAN(e) && places::sizes(keyOf(e), &lo, &hi) && lo.z > -.8f && lo.z < -.1f;  // never by the size alone: what the game tells for people isn't known
    return (low ? -lo.z : kHip) * sizeShown(e);
}
float liftOf(const Entity& mover) {  // its middle over its bottom
    if (mover == Entity(me())) return hipOf(mover);
    Vector3 lo, hi;
    return places::sizes(keyOf(mover), &lo, &hi) ? within(-lo.z, .2f, 3.f) : .5f;  // 3: a boat's keel
}
}  // namespace mfloor
#include "boats.h"  // what floats on the map's own water
namespace mfloor {
std::unordered_set<uint64_t> g_resting;        // frozen on a map by us
#include "tow.h"    // what hangs on the vehicle

// ---- The file: read, checked, turned and made into a tree off the game's threads ----
bool readAll(const std::wstring& path, long long most, std::vector<uint8_t>* out) {
    FILE* h = nullptr;
    if (_wfopen_s(&h, path.c_str(), L"rb") || !h) return false;
    _fseeki64(h, 0, SEEK_END);
    const long long n = _ftelli64(h);
    _fseeki64(h, 0, SEEK_SET);
    if (n > 0 && n <= most) out->resize(size_t(n));
    const bool ok = !out->empty() && fread(out->data(), 1, out->size(), h) == out->size();
    return fclose(h), ok;
}
// The step files beside a floor that was just parsed. "": good, or none there (no table)
std::string readSteps(const std::wstring& stem, const std::wstring& sounds, mcore::Floor* f, std::vector<std::pair<int, uint8_t>>* parts, std::unique_ptr<mstep::Table>* out) {
    if (!fileThere(stem + L".rsteps")) return "";
    std::vector<uint8_t> a, b;
    if (!readAll(stem + L".rsteps", 4 << 20, &a) || !readAll(stem + L".steps.json", 4 << 20, &b)) return "they can't be read";
    auto t = std::make_unique<mstep::Table>();
    const std::string why = mstep::read(std::string(b.begin(), b.end()), t.get());
    if (!why.empty()) return why;
    size_t some = 0;
    for (auto& s : t->book.sounds) {  // the player may have emptied the sound folder: then it stays GTA's steps, not silence
        auto& v = s.second.files;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const std::string& n) { return !fileThere(sounds + L"\\" + hl2core::widen(n)); }), v.end());
        some += !v.empty();
    }
    if (some * 2 < t->book.sounds.size() || !some) return "their sounds aren't in the sound folder";
    if (const char* bad = mcore::readSteps(a.data(), a.size(), f, parts)) return bad;
    *out = std::move(t);
    return "";
}
std::string readFloor(const std::wstring& path, const std::wstring& sounds, Reader* r, std::vector<std::pair<int, uint8_t>>* partMats) {
    mcore::Floor* f = r->f.get();
    FILE* h = nullptr;
    if (_wfopen_s(&h, path.c_str(), L"rb") || !h) return "it can't be opened";
    _fseeki64(h, 0, SEEK_END);
    const long long n = _ftelli64(h);
    _fseeki64(h, 0, SEEK_SET);
    if (n <= 0 || n > 64ll << 20) return fclose(h), "it is empty or bigger than 64 MB";
    std::vector<uint8_t> data(static_cast<size_t>(n), 0);
    const size_t got = fread(data.data(), 1, size_t(n), h);
    fclose(h);
    if (got != size_t(n)) return "it can't be read";
    if (const char* why = mcore::parse(data.data(), data.size(), f)) return why;
    const size_t dot = path.find_last_of(L'.');
    if (dot != std::wstring::npos) r->stepsWhy = readSteps(path.substr(0, dot), sounds, f, partMats, &r->steps);
    mcore::toDrawFrame(f);
    if (std::max(std::max(std::fabs(f->lo.x), std::fabs(f->hi.x)), std::max(std::fabs(f->lo.y), std::fabs(f->hi.y))) > kMostWide) return "it reaches more than 1 km from the map's middle";
    if (f->hi.z - f->lo.z > kMostHigh) return "it is higher than 1 km";
    mcore::build(f);
    return "";
}
std::string readParts(const std::wstring& path, mcore::Parts* out) {  // beside the floor. "": good, or none there (out empty)
    FILE* h = nullptr;
    if (_wfopen_s(&h, path.c_str(), L"rb") || !h) return "";
    _fseeki64(h, 0, SEEK_END);
    const long long n = _ftelli64(h);
    _fseeki64(h, 0, SEEK_SET);
    if (n <= 0 || n > 16ll << 20) return fclose(h), "it is empty or bigger than 16 MB";
    std::vector<uint8_t> data(static_cast<size_t>(n), 0);
    const size_t got = fread(data.data(), 1, size_t(n), h);
    fclose(h);
    if (got != size_t(n)) return "it can't be read";
    const char* why = mcore::parseParts(data.data(), data.size(), out);
    return why ? why : "";
}
void join() {  // the read before (a few ms at most: the biggest file is 1.6 MB)
    if (g_read && g_read->job.joinable()) g_read->job.join();
    g_read.reset();
}
// A map's trip starts (maps.h go()): its floor file is read meanwhile. No file there, or Map Floors off: no floor, noclip as before
bool want(const std::wstring& path) {
    join();
    g_path.clear();
    if (!g_on || !fileThere(path)) return false;
    g_path = path;
    g_read = std::make_unique<Reader>();
    Reader* r = g_read.get();
    r->f = std::make_unique<mcore::Floor>();
    r->parts = std::make_unique<mcore::Parts>();
    r->water = std::make_unique<mcore::Water>();
    r->job = Worker([r, path, sounds = g_soundDir] {
        const ULONGLONG t0 = GetTickCount64();
        std::vector<std::pair<int, uint8_t>> mats;
        r->why = readFloor(path, sounds, r, &mats);
        const size_t dot = path.find_last_of(L'.');
        if (r->why.empty() && dot != std::wstring::npos) r->partsWhy = readParts(path.substr(0, dot) + L".rparts", r->parts.get()), r->waterWhy = boats::read(path.substr(0, dot) + L".water.json", r->water.get());
        for (const auto& m : mats) if (mcore::Part* p = r->parts->find(m.first)) p->mat = m.second;
        r->ms = double(GetTickCount64() - t0);
        r->done = true;
    });
    return true;
}

// ---- The slabs in the game ----
void poseOf(const Model& m, const mcore::Slab& s, Vector3* at, Axes* ax) {  // where the prop's middle goes, and how it is turned, for its solid top there
    Vector3 img[3];
    img[m.lng] = vec(s.u.x, s.u.y, s.u.z);
    img[m.thin] = vec(s.n.x, s.n.y, s.n.z);
    img[m.mid] = cross(img[(m.mid + 1) % 3], img[(m.mid + 2) % 3]);
    const float lo[3] = {m.lo.x, m.lo.y, m.lo.z}, hi[3] = {m.hi.x, m.hi.y, m.hi.z};
    float c[3];
    for (int i = 0; i < 3; ++i) c[i] = (lo[i] + hi[i]) * .5f;
    c[m.thin] = hi[m.thin] + m.rise;
    *at = toWorld(s.top) - img[0] * c[0] - img[1] * c[1] - img[2] * c[2];
    *ax = {img[0], img[1], img[2]};
}
void putSlab(const Entity& e, const Model& m, const mcore::Slab& s) {
    Vector3 at;
    Axes ax;
    poseOf(m, s, &at, &ax);
    ENTITY::SET_ENTITY_ROTATION(e, places::anglesOf(ax), 2, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, 0);
}
Entity spawn(const Model& m, const mcore::Slab& s) {
    Vector3 at;
    Axes ax;
    poseOf(m, s, &at, &ax);
    Entity e;
    const uint32_t gen = g_gen;
    MakingFor what("floor slab");
    if (!makeThing(m.key, at, &e, places::roomKept() + kLampRoom) || !exists(e)) return ++g_no, g_noWhy = roomFor(places::roomKept() + kLampRoom) ? "it made none" : "too few places left", Entity{};
    if (gen != g_gen) return places::destroy(e), Entity{};  // it took the game some frames, and the map was left meanwhile: nobody else would take this one away
    g_ids.insert(e.a);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    if (m.key == kSoft) PHYSICS::SET_DISABLE_BREAKING(e, TRUE), PHYSICS::SET_DISABLE_FRAG_DAMAGE(e, TRUE);  // it is of the kind that can come apart
    putSlab(e, m, s);
    ENTITY::SET_ENTITY_VISIBLE(e, g_show);
    return e;
}
struct GameSink : mcore::Sink {
    bool cut = false;  // the map was left while one was made (settle() begins anew)
    bool over() override { return cut; }
    bool make(int slot, const mcore::Slab& s) override {  // worker fiber only: it waits
        const uint32_t gen = g_gen;
        const Entity e = spawn(g_model[s.size], s);
        if (gen != g_gen) return cut = true, false;
        if (!e.valid()) return false;
        g_ents[slot] = e;
        return true;
    }
    bool lost(int slot) override { return !exists(g_ents[slot]); }
    void renumber(int from, int to) override {
        g_ids.erase(g_ents[to].a);
        if (from != to) g_ents[to] = g_ents[from];
        g_ents[from] = Entity{};
    }
    void move(int slot, const mcore::Slab& s, bool) override { if (exists(g_ents[slot])) putSlab(g_ents[slot], g_model[s.size], s); }  // one a door carries may be gone: put() sees that (lost)
    void drop(int slot) override {
        places::destroy(g_ents[slot]);
        g_ids.erase(g_ents[slot].a);
        g_ents[slot] = Entity{};
    }
} g_sink;
struct ForgetSink : mcore::Sink {  // after a load: the game took them along
    bool make(int, const mcore::Slab&) override { return false; }
    void move(int, const mcore::Slab&, bool) override {}
    void drop(int slot) override { g_ents[slot] = Entity{}; }
} g_forget;
mcore::Contact& contact() {
    if (!g_contact) g_contact = new mcore::Contact();
    return *g_contact;
}
int removeAll(bool natives) {
    const int n = g_contact ? g_contact->slots : 0;
    if (g_contact) g_contact->stop(natives ? static_cast<mcore::Sink&>(g_sink) : static_cast<mcore::Sink&>(g_forget));
    g_ids.clear();
    if (natives)
        for (const Model& m : g_model)
            if (m.ok) vh::invoke<void>(0xD742B065B5269106ull, m.key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    return n;
}
void showAll() {
    if (!g_contact) return;
    for (int i = 0; i < g_contact->slots; ++i)
        if (exists(g_ents[i])) ENTITY::SET_ENTITY_VISIBLE(g_ents[i], g_show);
}
void dropThings();  // the made things looked at (below)
void newOver(bool natives);  // mapnew.h
// Every slab goes, the floor is forgotten. natives: false after a load (the game took them along)
void off(const char* why, bool natives = true) {
    ++g_gen;
    newOver(natives);
    const bool was = g_step != OFF || (g_contact && g_contact->slots);
    const int n = removeAll(natives);
    if (was) logf("map floor: left (%d removed) (%s)", n, why);
    join();
    if (g_contact) g_contact->parts = nullptr;
    g_floor.reset();
    g_parts.reset();
    boats::off(natives);
    g_steps.reset(), g_soft = g_stone = false;
    g_path.clear();
    g_step = OFF;
    g_why.clear();
    g_last = Last{}, g_seen = Seen{}, g_launch = Launch{};
    if (natives) keepRide(Entity{}); else g_rideSafe = Entity{};
    g_stockAt = 0;
    dropThings();
}

// ---- Arriving (worker fiber) ----
// Both props: made over the map, solid where their size says, and solid soon after a move (counted in frames)
const char* checkModels(const Vector3& over, uint32_t gen) {
    const uint64_t keys[mcore::kSizes] = {g_soft ? kSoft : kSmall, g_stone ? kStone : kBig};
    int good = 0;
    for (int s = 0; s < mcore::kSizes; ++s) {
        Model& m = g_model[s];
        m = Model{};
        m.key = keys[s];
        if (!places::valid(m.key) || !loadModel(m.key)) {
            logf("map floor: prop %d isn't in this game, or didn't load", s);
            continue;
        }
        if (gen != g_gen) return "";
        Vector3 lo, hi;
        if (!places::sizes(m.key, &lo, &hi)) {
            logf("map floor: prop %d tells no size", s);
            continue;
        }
        const float d[3] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
        m.lo = lo, m.hi = hi, m.thin = 0, m.lng = 0;
        for (int k = 1; k < 3; ++k) {
            if (d[k] < d[m.thin]) m.thin = k;
            if (d[k] > d[m.lng]) m.lng = k;
        }
        if (m.thin == m.lng) m.lng = (m.thin + 1) % 3;
        m.mid = 3 - m.thin - m.lng;
        if (d[m.thin] > 1.5f || d[m.mid] < .5f) {
            logf("map floor: prop %d is %.2f x %.2f x %.2f: no slab", s, d[0], d[1], d[2]);
            continue;
        }
        mcore::Slab t;
        t.size = uint8_t(s), t.n = mcore::v3(0, 0, 1), t.u = mcore::v3(1, 0, 0), t.top = toMap(over + vec(s * 12.f, 0, 0));
        const Entity e = spawn(m, t);
        if (gen != g_gen) return "";
        if (!e.valid()) {
            logf("map floor: prop %d: the game wouldn't make one", s);
            continue;
        }
        WAIT(0);
        WAIT(0);
        const Vector3 top = toWorld(t.top);
        int hits = 0;
        float lowest = 1e9f, highest = -1e9f, sum = 0;
        const Vector3 U = vec(1, 0, 0), W = vec(0, 1, 0);
        for (int a = -1; a <= 1; ++a)
            for (int q = -1; q <= 1; ++q) {
                const Vector3 at = top + U * (a * .4f * d[m.lng]) + W * (q * .4f * d[m.mid]);
                const Hit h = fall::ray(at + vec(0, 0, 1.5f), at - vec(0, 0, d[m.thin] + 1.f), me());
                if (!h.any || !(h.e == e)) continue;
                ++hits, sum += h.at.z, lowest = std::min(lowest, h.at.z), highest = std::max(highest, h.at.z);
            }
        const float mean = hits ? sum / hits : 0;
        logf("map floor: prop %d: %.2f x %.2f, %.2f thick, %d of 9 rays hit its top, level within %.3f m, top %.3f m off", s, d[m.lng], d[m.mid], d[m.thin], hits, hits ? highest - lowest : 0.f, hits ? mean - top.z : 0.f);
        bool ok = hits == 9 && highest - lowest <= .05f && std::fabs(mean - top.z) <= .3f;
        if (ok) {  // moved 4 m: how many frames until a ray finds it there
            m.rise = mean - top.z;
            m.ok = true;
            mcore::Slab t2 = t;
            t2.top = t.top + mcore::v3(0, 4, 0);
            putSlab(e, m, t2);
            const Vector3 at2 = toWorld(t2.top) + vec(0, 0, m.rise);
            int frames = -1;
            for (int k = 0; k <= 10 && frames < 0; ++k) {
                const Hit h = fall::ray(at2 + vec(0, 0, 1.5f), at2 - vec(0, 0, 1.5f), me());
                if (h.any && h.e == e && std::fabs(h.at.z - at2.z) < .05f) frames = k;
                else WAIT(0);
            }
            if (g_frames < 0 || frames < 0 || frames > g_frames) g_frames = frames;
            logf("map floor: prop %d: a moved one is solid %s", s, frames < 0 ? "not even after 10 frames" : frames == 0 ? "at once" : ("after " + std::to_string(frames) + " frames").c_str());
            if (frames < 0 || frames > 3) ok = false, m.ok = false;
        }
        places::destroy(e);
        g_ids.erase(e.a);
        if (ok) ++good;
        if (gen != g_gen) return "";
    }
    if (!g_model[mcore::SMALL].ok) return good ? "the small panel isn't solid where it should be" : "neither prop is solid where it should be";
    return nullptr;
}
// Slabs that lie ready under the whole map: the tick must never wait for the game to make one (frame()). Worker fiber; at most `most` now
void stock(uint32_t gen, int most) {
    for (int k = 0; k < most && gen == g_gen && g_floor; ++k) {
        const int size = contact().wanted();
        if (size < 0) return;
        mcore::Slab s;
        s.size = uint8_t(size), s.n = mcore::v3(0, 0, 1), s.u = mcore::v3(1, 0, 0);
        const mcore::V feet = toMap(g_ask.feet);
        s.top = mcore::v3(feet.x, feet.y, g_floor->lo.z - 20);
        const Entity e = spawn(g_model[s.size], s);
        if (gen != g_gen) return;
        if (!e.valid()) return contact().noMore();
        const int slot = contact().adopt(s.size, s.top);
        if (slot < 0) return places::destroy(e);
        g_ents[slot] = e;
    }
}
// The floor's code without a map, for the run next to SixM (TRY3.md): both props checked 30 m over you as on arriving, then 8 slabs side by side; all of
// it taken away again, nobody moved. Once, 100 s into sandbox, only with SixM there and the file Rykers\floor-check.txt (worker fiber)
void selfCheck() {
    if (g_step != OFF) return;
    const uint32_t gen = g_gen;
    const ULONGLONG t0 = GetTickCount64();
    const Vector3 over = ENTITY::GET_ENTITY_COORDS(me(), FALSE) + vec(0, 0, 30);
    g_origin = over;
    const char* why = checkModels(over, gen);
    Entity row[8];
    int n = 0;
    const Model& m = g_model[mcore::SMALL];
    const float d[3] = {m.hi.x - m.lo.x, m.hi.y - m.lo.y, m.hi.z - m.lo.z};
    for (int i = 0; m.ok && i < 8 && gen == g_gen && !waysStop(); ++i) {
        mcore::Slab s;
        s.size = mcore::SMALL, s.n = mcore::v3(0, 0, 1), s.u = mcore::v3(1, 0, 0), s.top = mcore::v3(0, i * d[m.mid], 0);
        row[i] = spawn(m, s);
        n += row[i].valid();
    }
    for (const Entity& e : row)
        if (e.valid() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE()) places::destroy(e), g_ids.erase(e.a);
    logf("floor check: %s, %d of 8 slabs side by side, %llu ms", why && *why ? why : why ? "stopped" : "both steps fine", n, GetTickCount64() - t0);
    notify(!why && n == 8 ? "Floor check: fine" : "Floor check: didn't work, it's in the log");
}
void selfCheckTick(ULONGLONG t, bool playing) {
    static ULONGLONG since = 0;
    static bool done = false;
    if (done) return;
    if (!playing) since = 0;
    else if (!since) since = t;
    else if (t - since > 100000) {
        done = true;
        if (sixmIn() && fileThere(modsDir() + L"Rykers\\floor-check.txt")) g_builds.push_back(selfCheck);
    }
}
// The vehicle you drive: set down where the whole of it has room (arrive.h), held there until slabs lie under its wheels and on the way ahead, then let go
// with the speed it came with. Who sits in it stays in it
template <typename Fail> void settleRide(uint32_t gen, const Ask& a, Fail fail) {
    const mcore::Hull own = hullOf(a.mover), wide = wideHull(a.mover);
    mcore::Hull hull = wide;
    const mcore::V p = toMap(a.feet);
    mcore::Stand s;
    ENTITY::SET_ENTITY_HEADING(a.mover, a.heading);
    if (boats::launch(a.mover, a.feet + vec(0, 0, .3f), g_origin, g_floor.get(), 4)) {  // a boat over the map's water: no floor to wait for
        s.at = toMap(ENTITY::GET_ENTITY_COORDS(a.mover, FALSE)) - mcore::v3(0, 0, a.lift), s.how = 1;
        const mcore::V on = mcore::goOn(*g_floor, s, mcore::v3(a.v.x, a.v.y, a.v.z), hull);
        const Vector3 v = vec(on.x, on.y, 0);
        places::g_shieldOff = GetTickCount64() + 2500;
        guardMe(me());
        keepRide(a.mover, GetTickCount64() + 2500);
        contact().making = false;  // the tick has the slabs that lie ready made (stock)
        g_launch = {a.mover, v, size(v) > .5f ? GetTickCount64() + 400 : 0};
        ENTITY::SET_ENTITY_VELOCITY(a.mover, v);
        unload(ENTITY::GET_ENTITY_COORDS(a.mover, FALSE), axesOf(a.mover), v);
        g_step = ON;
        g_last = Last{}, g_seen = Seen{};
        logf("map floor: %s: you're on its water with the boat, going on at %.0f of %.0f m/s", g_floor->name, size(v), size(a.v));
        return;
    }
    float heading = a.heading;
    mcore::V go = mcore::v3(a.v.x, a.v.y, a.v.z);
    const auto spot = [&](const mcore::V& to, float h, float up, float drop) {  // with what is welded on it, if that fits anywhere there
        return hull = wide, mcore::arriveSpot(*g_floor, to, h, wide, up, drop, &s) || (hull = own, mcore::arriveSpot(*g_floor, to, h, own, up, drop, &s));
    };
    if (!spot(p, heading, a.up, a.drop)) {
        if (!a.has || !spot(toMap(a.start), a.startHeading, 1.5f, 3)) return fail("there is no room for the vehicle there");
        heading = a.startHeading, go = mcore::v3(0, 0, 0);
        logf("map floor: no room for the vehicle near there: at the map's start");
    } else if (s.how > 1) logf("map floor: no room for the vehicle right there: %.1f m from it%s", s.apart, s.how == 3 ? ", further down" : "");
    go = mcore::goOn(*g_floor, s, go, hull);
    mcore::V ax[3];
    mcore::frameOn(s.n, heading, ax);
    Vector3 held = toWorld(s.at + ax[2] * (a.lift + .05f));
    const Axes way{vec(ax[0].x, ax[0].y, ax[0].z), vec(ax[1].x, ax[1].y, ax[1].z), vec(ax[2].x, ax[2].y, ax[2].z)};
    places::hold(a.mover, held);
    ENTITY::SET_ENTITY_HEADING(a.mover, heading);
    ENTITY::SET_ENTITY_ROTATION(a.mover, places::anglesOf(way), 2, TRUE);
    mcore::Body b;
    b.car = true, b.at = s.at, b.v = go, b.heading = heading, b.halfW = std::min(own.halfW, 2.f), b.halfL = std::min(own.halfL, 7.f);  // its wheels
    mcore::Body more[mcore::kMostBodies - 1];
    const int nMore = towBodies(held, way, go, more, mcore::kMostBodies - 1);
    int seen = 0, all = 0, under = 0;
    float over = 0;
    for (int k = 0; k < 100 && seen < 2; ++k) {
        contact().fillCar(float(GetTickCount64() - g_t0) / 1000, b, g_sink, more, nMore);
        if (gen != g_gen) return;
        WAIT(k ? 50 : 0);
        if (gen != g_gen) return;
        if (!exists(a.mover)) return fail("you were gone");
        all = under = 0, over = 0;
        for (int w = 0; w < 4; ++w) {  // from under the body: a ray from over it would meet the vehicle itself
            const mcore::V q = s.at + ax[0] * ((w & 1 ? 1.f : -1.f) * std::max(.3f, b.halfW - .2f)) + ax[1] * ((w & 2 ? 1.f : -1.f) * std::max(.5f, b.halfL - .6f));  // where carNeeds asks for slabs (a motorbike's were looked for beside them)
            mcore::V g;
            if (!mcore::groundUnder(*g_floor, q, .4f, .5f, &g)) continue;
            ++all;
            const Hit h = fall::ray(toWorld(g) + vec(0, 0, .22f), toWorld(g) - vec(0, 0, .6f), a.mover);
            const float dz = h.at.z - toWorld(g).z;
            if (h.any && piece(h.e) && dz > -.15f && dz < .23f) ++under, over = std::max(over, dz);  // .23, all the ray can see: beside a kerb its slab reaches out a little over the wheel's spot. That was "no floor", and home
        }
        seen = all && under >= std::max(1, all - 1) ? seen + 1 : 0;
    }
    if (seen < 2) return fail("no floor came under the vehicle");
    if (over >= .12f) held.z += over, logf("map floor: the slabs there stand %.2f m over a wheel's spot: it comes down onto them", over);
    stock(gen, mcore::kReady[mcore::SMALL] + mcore::kReady[mcore::BIG]);
    if (gen != g_gen) return;
    if (!exists(a.mover)) return fail("you were gone");
    contact().making = false;  // from here on it is the tick's
    places::g_shieldOff = GetTickCount64() + 2500;
    guardMe(me());
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(a.mover, held, FALSE, FALSE, TRUE, 0);
    ENTITY::SET_ENTITY_ROTATION(a.mover, places::anglesOf(way), 2, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(a.mover, FALSE);
    keepRide(a.mover, GetTickCount64() + 2500);
    const Vector3 v = vec(go.x, go.y, go.z);
    g_launch = {a.mover, v, size(v) > .5f ? GetTickCount64() + 400 : 0};
    if (g_launch.until) ENTITY::SET_ENTITY_VELOCITY(a.mover, v);
    unload(held, way, v);
    g_step = ON;
    g_last = Last{}, g_seen = Seen{};
    g_saidPool = contact().slots;
    logf("map floor: %s: you're on it with the vehicle (%.1f x %.1f m), going on at %.0f of %.0f m/s, %d slabs, cap %d", g_floor->name, hull.halfW * 2, hull.halfL * 2, size(v), size(a.v), contact().slots, contact().cfg.cap);
}
void settle(uint32_t gen) {
    int most = 0;
    std::string met = "nothing yet";  // by the last ray under you
    auto fail = [&](const std::string& why, bool again = true) {
        if (gen != g_gen) return;
        const mcore::Stats st = g_contact ? g_contact->st : mcore::Stats{};
        const Entity who = g_ask.mover;
        const bool there = exists(who);
        logf("map floor: start %d of 2 failed: %s. Slabs: %d wanted, %llu made, %d there; %llu times none fitted, %llu times none was free; the game refused %d%s%s. Under you: %s. You: frozen %d, collision %d, noclip %d, dead %d",
             g_try + 1, why.c_str(), most, static_cast<unsigned long long>(st.made), g_contact ? g_contact->slots : 0, static_cast<unsigned long long>(st.refused), static_cast<unsigned long long>(st.starved), g_no,
             g_no ? ": " : "", g_no ? g_noWhy : "", met.c_str(), there && ENTITY::_IS_ENTITY_FROZEN(who), there && !ENTITY::GET_ENTITY_COLLISION_DISABLED(who), flying(), there && ENTITY::IS_ENTITY_DEAD(who));
        removeAll(true);
        if (again && there && !g_try) {  // from nothing, as if you had just come
            WAIT(400);
            if (gen != g_gen) return;
            ++g_try, g_step = WAITING;
            return logf("map floor: once more, from the start");
        }
        g_step = FAILED, g_why = why;
        logf("map floor: none: %s", why.c_str());
    };
    if (gen != g_gen || !g_floor) return;
    const std::shared_ptr<mcore::Floor> heldFloor = g_floor;
    const std::shared_ptr<mcore::Parts> heldParts = g_parts;
    g_no = 0;
    contact().stop(g_sink), contact().st = mcore::Stats{};  // none of a start before may be left, and it isn't counted in this one
    g_sink.cut = false;
    const Ask a = g_ask;
    const Vector3 over = toWorld(mcore::v3(toMap(a.feet).x, toMap(a.feet).y, g_floor->hi.z + 40));
    readStepOptions(GetTickCount64());
    g_soft = g_askedSoft = softWanted(), g_stone = g_askedStone = g_stepOptions.stone;
    const char* why = checkModels(over, gen);
    if (gen != g_gen) return;
    if ((g_soft || g_stone) && (why || !g_model[mcore::BIG].ok)) logf("map floor: not with those slabs: the ones from before"), g_soft = g_stone = false, why = checkModels(over, gen);
    if (gen != g_gen) return;
    if (why) return *why ? fail(why) : void();
    mcore::Donor d[mcore::kSizes];
    for (int s = 0; s < mcore::kSizes; ++s) {
        const Model& m = g_model[s];
        const float e[3] = {m.hi.x - m.lo.x, m.hi.y - m.lo.y, m.hi.z - m.lo.z};
        d[s].ok = m.ok, d[s].L = e[m.lng], d[s].W = e[m.mid], d[s].T = e[m.thin];
    }
    mcore::Config cfg;
    int all = 0;
    const int left = roomLeft(&all);
    if (left >= 0) cfg.cap = std::min(cfg.cap, left - places::roomKept() - kLampRoom - 20);
    if (cfg.cap < 40) return fail("the game has too little room for things just now");
    g_t0 = GetTickCount64();
    contact().parts = g_parts.get();
    contact().start(g_floor.get(), d, cfg);
    g_saidCatches = 0, g_saidPool = -1;
    mcore::V feet = toMap(a.feet);
    if (a.mover == Entity(me())) {  // on the floor under that point
        mcore::V to;
        const int how = mcore::landing(*g_floor, feet, a.up, a.drop, &to);
        if (how) {
            if (how > 1) logf("map floor: no floor right under you there: %s, %.1f m from it", how == 2 ? "the first one further down" : "the nearest one beside you", mcore::len(to - feet));
            feet = to;
        } else {  // none anywhere near: at the map's own start, never without a floor on a map that has one
            if (!a.has) return fail("there is no floor under you there", false);
            const mcore::V start = toMap(a.start);
            if (!mcore::landing(*g_floor, start, 1.5f, 3, &to)) return fail("there is no floor under you there", false);
            logf("map floor: no floor near you there: at the map's start");
            feet = to;
        }
    }
    if (!exists(a.mover)) return fail("you were gone");
    if (!(a.mover == Entity(me()))) return settleRide(gen, a, fail);
    const auto held = [&] { return toWorld(feet) + vec(0, 0, a.lift + .05f); };
    std::vector<mcore::V> spots;  // the second start: a ledge no slab fits on, or one that never got solid there: the good spots beside it, one after the other
    size_t spot = 0;
    if (g_try) {
        if (contact().fits(feet)) spots.push_back(feet);
        for (const bool wall : {false, true})  // those with no wall between first
            for (const float r : {.6f, 1.2f, 2.5f, 5.f})
                for (int i = 0; i < 12 && spots.size() < 8; ++i) {
                    mcore::V g;
                    const mcore::V eye = mcore::v3(0, 0, 1);
                    if (!mcore::groundUnder(*g_floor, feet + mcore::v3(r * cosf(i * .5235988f), r * sinf(i * .5235988f), 0), 1.f, 6, &g)) continue;
                    if (mcore::ray(*g_floor, g + mcore::v3(0, 0, .1f), g + mcore::v3(0, 0, 1.8f), mcore::BOTH).any || mcore::ray(*g_floor, feet + eye, g + eye, mcore::BOTH).any != wall || !contact().fits(g)) continue;
                    spots.push_back(g);
                }
        if (!spots.empty()) feet = spots[spot++];
        if (mcore::len(feet - toMap(a.feet)) > .5f) logf("map floor: no slab fits there: %.1f m beside it", mcore::len(feet - toMap(a.feet)));
    }
    places::hold(a.mover, held());
    ENTITY::SET_ENTITY_HEADING(a.mover, a.heading);
    int seen = 0, high = 0;
    float above = 0;
    const bool sits = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) != FALSE;  // only a passenger (the vehicle you drive goes to settleRide): the look is from under it, or it meets its roof
    const Entity past = sits ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity(me());
    for (int k = 0; k < (g_try ? 100 : 50) && seen < 2; ++k) {  // held there until a ray finds a slab under the feet twice
        if (k && k % 12 == 0 && !seen && spot < spots.size()) feet = spots[spot++], high = 0;
        if (k && !flying() && size(ENTITY::GET_ENTITY_COORDS(a.mover, FALSE) - held()) > .5f) places::hold(a.mover, held());  // V on and off meanwhile lets go of you
        contact().fill(float(GetTickCount64() - g_t0) / 1000, feet, g_sink, g_soft && a.mover == Entity(me()));
        if (gen != g_gen) return;
        WAIT(k ? 100 : 0);
        if (gen != g_gen) return;
        if (!exists(a.mover)) return fail("you were gone");
        most = std::max(most, contact().requestsThisFrame());
        const Hit h = fall::ray(toWorld(feet) + vec(0, 0, sits ? .22f : 1.5f), toWorld(feet) - vec(0, 0, 1.f), past);
        const bool ours = h.any && piece(h.e);
        const float was = above;
        above = h.any ? h.at.z - toWorld(feet).z : 0;
        char b[80];
        snprintf(b, sizeof b, "%s %.2f m over the spot", ours ? "a slab" : "something else", above);
        met = h.any ? b : "nothing";
        seen = ours && std::fabs(above) < .12f ? seen + 1 : 0;
        high = ours && above >= .12f && std::fabs(above - was) < .02f ? high + 1 : 0;
        if (high >= 2 && !mcore::ray(*g_floor, feet + mcore::v3(0, 0, above + .1f), feet + mcore::v3(0, 0, above + 1.8f), mcore::FRONT).any) {  // on something round the slabs beside you stand a little over that point,
            feet.z += above, high = 0;                                                                                                       // for good (bm_c4a1a's return pad: 0.124 m): that is what you'll stand on
            logf("map floor: the slabs there stand %.2f m over that point: you go onto them", above);
        }
    }
    if (seen < 2) return fail("no floor came under you");
    stock(gen, mcore::kReady[mcore::SMALL] + mcore::kReady[mcore::BIG]);
    if (gen != g_gen) return;
    if (!exists(a.mover)) return fail("you were gone");
    contact().making = false;  // from here on it is the tick's
    places::g_shieldOff = GetTickCount64() + 2500;
    guardMe(me());
    if (!flying()) {  // in noclip you're where you flew to: that goes on
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(a.mover, held(), FALSE, FALSE, TRUE, 0);
        ENTITY::FREEZE_ENTITY_POSITION(a.mover, FALSE);
    }
    g_step = ON;
    g_last = Last{}, g_seen = Seen{};
    g_saidPool = contact().slots;
    logf("map floor: %s: you're on it, %d slabs round you, cap %d", g_floor->name, contact().slots, contact().cfg.cap);
}
// maps.h: you are held at a point of the map (feet, world). The floor comes under it once the file is read; heading in radians. The floor there is looked
// for from `up` over the feet to `drop` under them
void begin(const Vector3& origin, const Entity& mover, const Vector3& feet, float heading, float drop = 3, float up = 1.5f, const Vector3* start = nullptr) {
    ++g_gen;
    removeAll(true);
    g_origin = origin;
    g_ask = {mover, feet, heading, liftOf(mover), drop, up};
    if (start) g_ask.has = true, g_ask.start = *start, g_ask.startHeading = heading;
    g_step = WAITING, g_try = 0;
    g_why.clear();
}

void ride(const Vector3& v, float startHeading) { g_ask.v = v, g_ask.startHeading = startHeading; }  // after begin(): the speed it came with; which way you look at the map's own start

// ---- Made things on the floor (props and cars of g_made): the nearest moving ones are bodies, so slabs come under them too; one that settled on the
// map is frozen there ("resting", mcore::look) and needs no slab. A new one from the menu is set on the map under where it was made, frozen. A gun, a
// tool or a move lets a resting one go; what you froze yourself (g_frozen) is never touched. Resting ones stay frozen when you leave. Nothing saved or sent
struct Track { mcore::Rest r; mcore::Keep keep; bool fly = false, held = false; ULONGLONG letGo = 0, savedAt = 0; int saves = 0; bool onPart = false; Vector3 lo = vec(-.5f, -.5f, -.5f), hi = vec(.5f, .5f, .5f); bool met = false; ULONGLONG seen = 0; Vector3 off; float half = .5f, hx = .5f, hy = .5f; bool wheels = false; Vector3 up = vec(0, 0, 1); };  // wheels: a vehicle on its wheels (up: how it leans). keep: keepcore.h; fly: awake at the last look, so it is followed however far it goes; letGo: when your gun let go of it. off: from its own point to the middle of its underside, as it is turned now; half: its middle over that
std::unordered_map<uint64_t, Track> g_things;  // by handle, while on a floor
std::vector<Entity> g_loose;                   // stand-ins of a map's own loose things (maploose.h)
std::vector<Entity> g_guests;                  // people a map brings (mappeople.h): on no list of yours, but the floor holds them too
Entity g_body[mcore::kMostBodies];             // the thing each body is (body 0: you or your car)
mcore::Body g_bodies[mcore::kMostBodies];  // as at the last frame
int g_nBodies = 0;
struct Looked { Entity e; Track* k = nullptr; mcore::V bottom, v; int body = 0; bool person = false, rag = false, loose = false; bool held = false, comes = false; mcore::V lands; float under = .5f; };  // held, comes: just made (mapnew.h), and where it comes down
void turnedBox(const Entity& e, Track& k) {  // a thing on its side has its underside elsewhere: taken from how it is turned, not from its own z
    const Axes ax = axesOf(e);
    const Vector3 half = (k.hi - k.lo) * .5f, mid = ax.out((k.lo + k.hi) * .5f);
    k.hx = std::fabs(ax.r.x) * half.x + std::fabs(ax.f.x) * half.y + std::fabs(ax.u.x) * half.z;
    k.hy = std::fabs(ax.r.y) * half.x + std::fabs(ax.f.y) * half.y + std::fabs(ax.u.y) * half.z;
    k.half = std::fabs(ax.r.z) * half.x + std::fabs(ax.f.z) * half.y + std::fabs(ax.u.z) * half.z;
    if ((k.wheels = isCar(e) && ax.u.z > .7f)) k.hx = half.x, k.hy = half.y, k.half = std::min(k.half, half.z / ax.u.z), k.up = ax.u;  // on a slope: the ground is right under its middle, not under its lowest corner
    k.off = mid - vec(0, 0, k.half);
}
#include "mapkeep.h"  // nothing goes through the map: what is held, let go, thrown
constexpr int kMostLooked = 160;
Looked g_looked[kMostLooked];
ULONGLONG g_sitSince = 0;  // since when you sit in a car that rests frozen on the map
int g_nLooked = 0;
bool isNew(const Entity& e) { return std::any_of(g_new.begin(), g_new.end(), [&](const Fresh& f) { return f.e == e; }); }
void rest(const Entity& e, const Track& k, const mcore::V& bottom, bool put) {  // frozen there
    if (put) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, toWorld(bottom) + vec(0, 0, .02f) - k.off, FALSE, FALSE, FALSE, 0);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    g_resting.insert(uint64_t(e.a));
}
#include "mapnew.h"  // what is made here comes down from over everything
// Before the frame: the things near you looked at; up to kMostBodies - 1 of the moving ones as bodies (out)
int thingBodies(float dt, ULONGLONG t, const Vector3& from, const Entity& mover, mcore::Body* out) {
    mcore::Contact& c = contact();
    mcore::V at[kMostLooked];
    bool may[kMostLooked];
    int asked = 0;
    g_nLooked = 0;
    static std::vector<Thing> all;
    all.clear();
    const Entity yours = moverOf(me());  // what you drive is you, also far from the map, where `mover` is only you
    for (const Entity& e : g_loose) if (exists(e)) all.emplace_back(e, PROP, "");
    all.insert(all.end(), g_made.begin(), g_made.end());
    for (const Entity& e : g_guests) if (exists(e)) all.emplace_back(e, PERSON, "");
    for (const Entity& e : g_towed) if (exists(e)) all.emplace_back(e, isCar(e) ? CAR : PROP, "");
    static size_t turn = 0;
    static bool full = false;
    if (full && !all.empty()) std::rotate(all.begin(), all.begin() + long((turn += kMostLooked) % all.size()), all.end());  // more than can be looked at in a frame: each in its turn
    full = false;
    if (!g_newly.empty() && all.size() > size_t(kMostLooked)) std::stable_partition(all.begin(), all.end(), [](const Thing& m) { return newlyOf(m.e) != nullptr; });  // more than are looked at in a frame: what is held for its floor first
    for (const Thing& m : all) {
        if (g_nLooked >= kMostLooked) { full = true; break; }
        if ((m.kind != PROP && m.kind != CAR && m.kind != PERSON) || m.e == mover || m.e == yours || piece(m.e) || !m.there()) continue;
        const bool person = m.kind == PERSON;
        if (person && (m.e == Entity(me()) || PED::IS_PED_IN_ANY_VEHICLE(m.e, FALSE, FALSE, FALSE))) continue;
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(m.e, FALSE);
        const uint64_t id = uint64_t(m.e.a);
        const bool grabbed = m.e == g_held.e || m.e == g_half.e;
        Newly* const made_ = newlyOf(m.e);
        if (size(p - from) > mcore::kThingsWithin && !grabbed && !made_) {  // far off: only what still moves (thrown there), without slabs
            const auto far_ = g_things.find(id);
            if (far_ == g_things.end() || !far_->second.fly) continue;
        }
        Track& k = g_things[id];
        if (!k.met) {
            k.met = true;
            Vector3 lo, hi;
            if (places::sizes(keyOf(m.e), &lo, &hi)) k.lo = lo, k.hi = hi;
            turnedBox(m.e, k);
            k.r.resting = g_resting.count(id) != 0;
            k.r.restAt = toMap(p + k.off);
        }
        k.seen = t;
        const bool rag = person && PED::IS_PED_RAGDOLL(m.e);
        if (person) k.off = vec(0, 0, rag ? 0.f : -hipOf(m.e)), k.half = rag ? .1f : hipOf(m.e), k.hx = k.hy = .3f;
        else turnedBox(m.e, k);
        if (made_ && made_->held && !grabbed && !has(g_frozen, m.e)) {  // held where it was made: its floor is asked for, a few at a time
            k.r = mcore::Rest{}, k.keep = mcore::Keep{}, k.fly = false;
            if (!made_->asks || asked >= 4) continue;
            if (!made_->asked) made_->asked = t;
            ++asked;
            g_looked[g_nLooked] = {m.e, &k, toMap(p + k.off), mcore::V(), 0, person, false, false, true, true, made_->to.on, .5f + made_->to.lift};
            at[g_nLooked] = toMap(from), may[g_nLooked] = true, ++g_nLooked;
            continue;
        }
        if (has(g_frozen, m.e) || ENTITY::IS_ENTITY_ATTACHED(m.e)) {  // yours, or what carries it holds it
            g_resting.erase(id), k.r = mcore::Rest{}, k.keep = mcore::Keep{}, k.fly = k.held = false;
            continue;
        }
        if (boats::holds(m.e) && !(m.e == g_held.e) && !(m.e == g_half.e)) {  // it floats: it never settles on the bed
            if (g_resting.erase(id)) wake(m.e);  // the water came up to one that lay still
            k.r = mcore::Rest{}, k.r.has = true;
        }
        const mcore::V bottom = toMap(p + k.off);
        const bool driven = m.kind == CAR && exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(m.e, -1));
        if (k.r.resting) {
            if (mcore::keepsResting(k.r, bottom, grabbed || driven)) { k.keep = mcore::Keep{}, k.fly = false; continue; }
            g_resting.erase(id);
            if (!grabbed) wake(m.e);  // a gun woke it already
        } else if (!k.r.has && isNew(m.e) && !grabbed && !person) {  // just made from the menu: on the map under where it was made
            if (boats::launch(m.e, p, g_origin, g_floor.get(), 40, true)) continue;
            mcore::V to;
            if (mcore::spawnSpot(*g_floor, bottom, &to)) {
                rest(m.e, k, to, true);
                k.r.has = k.r.resting = true, k.r.restAt = k.r.last = to, k.r.still = 0, k.fly = false;
                continue;
            }
        }
        Vector3 v = speedOf(m.e);
        if (const Vector3* s = fall::speed(m.e)) v = *s;  // one the game won't move falls by our hand
        mcore::V mv = mcore::v3(v.x, v.y, v.z);
        if (!finite(v)) mv = mcore::v3(0, 0, 0);
        if (mcore::len(mv) < .01f && k.r.has && dt > 0) mv = (bottom - k.r.last) * (1 / dt);
        Looked& l = g_looked[g_nLooked];
        l = {m.e, &k, bottom, mv, 0, person, rag, has(g_loose, m.e)};
        if (made_ && !made_->down && !grabbed) l.comes = true, l.lands = made_->to.on, l.under = .5f + made_->to.lift;
        at[g_nLooked] = l.comes ? toMap(from) : bottom;  // one that comes down now: before all others
        may[g_nLooked] = grabbed || (person || k.onPart || k.r.still < mcore::kStillFor || mcore::len(mv) >= mcore::kStillSpeed);  // still ones too until they rest: with no slab they'd start to fall
        ++g_nLooked;
    }
    // What is yours goes first: with no hand free a map's own loose thing goes back to the simple way (maploose.h), yours would fall through
    int room = mcore::kMostBodies - 1, loose = 0;
    const auto near_ = [&](int i) { return mcore::len(at[i] - toMap(from)); };
    for (int i = 0; i < g_nLooked; ++i) if (may[i] && near_(i) <= mcore::kThingsWithin) g_looked[i].loose ? ++loose : --room;
    for (; loose > std::max(room, 0); --loose) {
        int worst = -1;
        for (int i = 0; i < g_nLooked; ++i) if (may[i] && g_looked[i].loose && near_(i) <= mcore::kThingsWithin && (worst < 0 || near_(i) > near_(worst))) worst = i;
        may[worst] = false;
    }
    int pick[mcore::kMostBodies - 1];
    const int n = mcore::nearestThings(at, may, g_nLooked, toMap(from), mcore::kMostBodies - 1, pick);
    Entity next[mcore::kMostBodies];  // the same body number as before where it can be (its last look stays good)
    int took[mcore::kMostBodies - 1], nt = 0;
    for (int b = 1; b < mcore::kMostBodies; ++b)
        for (int i = 0; i < n; ++i)
            if (g_looked[pick[i]].e == g_body[b]) took[nt++] = pick[i];
    for (int i = 0; i < n; ++i)
        if (std::find(took, took + nt, pick[i]) == took + nt) took[nt++] = pick[i];
    for (int b = 1; b < mcore::kMostBodies; ++b) {
        next[b] = b <= nt ? g_looked[took[b - 1]].e : Entity{};
        if (!(next[b] == g_body[b])) c.forget(b);
        g_body[b] = next[b];
    }
    for (int i = 0; i < nt; ++i) {
        Looked& l = g_looked[took[i]];
        l.body = i + 1;
        mcore::Body& b = out[i];
        b = mcore::Body{};
        b.at = l.bottom, b.v = l.v;
        if (l.person) b.ragdoll = l.rag, b.soft = g_soft && g_stepOptions.people, b.heading = ENTITY::GET_ENTITY_HEADING(l.e);
        else {
            b.thing = true, b.falls = l.e == g_held.e || l.e == g_half.e, b.halfW = within(l.k->hx, .1f, 8.f), b.halfL = within(l.k->hy, .1f, 8.f), b.tall = within(2 * l.k->half, .1f, 8.f);
            if (l.k->wheels) b.wheels = true, b.heading = ENTITY::GET_ENTITY_HEADING(l.e), b.n = mcore::v3(l.k->up.x, l.k->up.y, l.k->up.z);
        }
        if (l.comes) {
            if (l.person) b = mcore::Body{}, b.at = l.bottom, b.v = l.v, b.thing = true, b.halfW = b.halfL = .3f, b.tall = 1.8f;
            b.drops = true, b.lands = l.lands, b.under = l.under;
        }
    }
    if (g_things.size() > 512)  // long gone ones
        for (auto it = g_things.begin(); it != g_things.end();) it = t - it->second.seen > 60000 ? g_things.erase(it) : std::next(it);
    return nt;
}
// After the frame: a catch by a slab put back; one that settled on the map, or fell through it, frozen there
void thingsAfter(float dt, const mcore::Fix* fix) {
    for (int i = 0; i < g_nLooked; ++i) {
        Looked& l = g_looked[i];
        if (!exists(l.e) || l.held) continue;
        bool fixed = false;
        if (l.body > 0 && fix[l.body].carried) {  // the part it stands on moved
            const mcore::V by = fix[l.body].by;
            l.bottom = l.bottom + by, l.k->r.mid = l.k->r.mid + by, l.k->r.last = l.k->r.last + by;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.e, toWorld(l.bottom) - l.k->off, FALSE, FALSE, FALSE, 0);
        }
        if (l.body > 0 && fix[l.body].put) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.e, toWorld(fix[l.body].at) - l.k->off, FALSE, FALSE, FALSE, 0);
            ENTITY::SET_ENTITY_VELOCITY(l.e, vec(l.v.x, l.v.y, 0));
            l.bottom = fix[l.body].at, l.v.z = 0, fixed = true;
        }
        if (boats::holds(l.e)) { l.k->keep = mcore::Keep{}, l.k->fly = l.k->held = false; continue; }
        const bool grabbed = l.e == g_held.e || l.e == g_half.e || lentOut(l.e);
        const bool laid = keepOn(l.e, *l.k, &l.bottom, &l.v, dt, l.person, l.rag, grabbed, l.body > 0 && fix[l.body].carried, l.body);
        l.k->fly = true;
        if (grabbed) {  // never put to rest in your hand
            l.k->r.still = 0, l.k->r.resting = false, l.k->r.has = true, l.k->r.last = l.bottom, l.k->r.mid = l.bottom + mcore::v3(0, 0, l.k->half);
            mcore::V g;
            if (mcore::groundUnder(*g_floor, l.k->r.mid, 0, l.k->half + 1.f, &g)) l.k->r.safe = true, l.k->r.safeAt = g;
            continue;
        }
        if (laid) {  // it lay still on the map by our hand
            rest(l.e, *l.k, l.bottom, false);
            l.k->r.has = l.k->r.resting = true, l.k->r.still = 0, l.k->r.restAt = l.k->r.last = l.bottom, l.k->fly = false;
            continue;
        }
        mcore::V to;
        const bool onPart = l.k->onPart = l.body > 0 && contact().partUnder(l.body) > 0;
        const mcore::RestDo d = mcore::look(*g_floor, l.k->r, l.bottom, l.v, std::min(dt, .1f), fixed, &to, l.k->half, onPart || l.person);
        if (d == mcore::R_NONE) continue;
        l.k->fly = l.person;
        if (!l.person) rest(l.e, *l.k, to, d == mcore::R_PUT);
        else {  // somebody: back on their feet there, never frozen
            l.k->r.resting = false;
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.e, toWorld(to) + vec(0, 0, .03f) - l.k->off, FALSE, FALSE, FALSE, 0);
            ENTITY::SET_ENTITY_VELOCITY(l.e, vec(0, 0, 0));
        }
    }
    g_nLooked = 0;
}
void dropThings() {
    g_things.clear(), g_nLooked = 0, g_nBodies = 0, g_dropped = Dropped{};
    for (Entity& e : g_body) e = Entity{};
    for (auto it = g_resting.begin(); it != g_resting.end();) it = g_resting.size() > 256 ? g_resting.erase(it) : std::next(it);
}

bool holds(const Entity& e) {  // it is one of the bodies: slabs come under it
    for (int b = 1; b < g_nBodies; ++b) if (g_body[b] == e) return true;
    return false;
}
int bodiesFree() {  // how many stand-ins there can be beside your own things and people
    int n = mcore::kMostBodies - 1;
    for (int b = 1; b < g_nBodies; ++b) if (g_body[b].valid() && !has(g_loose, g_body[b])) --n;
    return n;
}
void forget(const Entity& e) { g_resting.erase(uint64_t(e.a)), g_things.erase(uint64_t(e.a)); }

// ---- What moves: called by the map's own runtime (mapents.h), in the frame of the map's drawing ----
struct Move { float r[3][3]; Vector3 t; };  // rest place -> now, map-local
mcore::Pose poseFrom(const Move& m) {
    mcore::Pose p;
    memcpy(p.r, m.r, sizeof p.r);
    p.t = mcore::v3(m.t.x, m.t.y, m.t.z);
    return p;
}
void setPart(int part, const Move& m, bool solid) {  // when it changes; cheap. Until the first call a part isn't solid
    if (g_parts) g_parts->set(part, poseFrom(m), solid);
}
int partUnder(const Entity& who) {  // the part somebody or something stands on, 0: none
    if (!g_parts || !here()) return 0;
    for (int b = 0; b < g_nBodies; ++b)
        if (g_body[b] == who) return contact().partUnder(b);
    return 0;
}
bool blocked(int part, const Move& next) {  // you, your car, or a made thing or person is in the way there
    const mcore::Part* p = g_parts && here() ? g_parts->find(part) : nullptr;
    if (!p) return false;
    const mcore::Pose at = poseFrom(next);
    if (!mcore::isTurn(at)) return false;
    for (int b = 0; b < g_nBodies; ++b)
        if (!g_bodies[b].none && contact().partUnder(b) != part && mcore::touches(*p, at, g_bodies[b])) return true;
    return false;
}

// ---- Every frame (the script's own fiber), while on the map ----
// You are none of the bodies: you fly, climb, or are beside the map. What you made still needs its floor: in noclip a car that was awake fell into the sea
// under the map, and was put back when you landed (in the game)
void without(ULONGLONG t, const Entity& mover, const Vector3& at) {
    static ULONGLONG was = 0;
    const float dt = t > was && t - was < 500 ? float(t - was) / 1000 : 1.f / 30;
    was = t;
    contact().forget(0);
    mcore::Body bs[mcore::kMostBodies];
    mcore::Fix fixes[mcore::kMostBodies];
    bs[0].at = toMap(at), bs[0].none = true;
    const int nb = 1 + thingBodies(dt, t, at, mover, bs + 1);
    g_body[0] = Entity{};
    contact().frame(float(t - g_t0) / 1000, bs, nb, g_sink, fixes);
    for (int i = 0; i < nb; ++i) g_bodies[i] = bs[i], g_bodies[i].at = fixes[i].put ? fixes[i].at : bs[i].at + fixes[i].by;
    g_nBodies = nb;
    boats::frame(g_origin, mover, at, false, g_made, t);  // the water goes on without you
    thingsAfter(dt, fixes);
    newTick(t, Entity{});
    keepSays(t);
}
void frame(ULONGLONG t, const Ped& p) {
    mcore::Contact& c = contact();
    if (flying() || onLadder()) {  // noclip (fly.h), or a ladder (ladders.h), moves you through everything by itself: no catches, no slabs, nothing remembered across it
        g_seen = Seen{}, g_last = Last{};
        return without(t, p, ENTITY::GET_ENTITY_COORDS(p, FALSE));
    }
    const Entity mover = moverOf(p);
    const bool car = !(mover == Entity(p));
    const bool rag = !car && PED::IS_PED_RAGDOLL(p);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(mover, FALSE);
    const mcore::V m = toMap(at);
    if (m.x < g_floor->lo.x - 40 || m.x > g_floor->hi.x + 40 || m.y < g_floor->lo.y - 40 || m.y > g_floor->hi.y + 40 || m.z < g_floor->lo.z - 60 || m.z > g_floor->hi.z + 200) {  // not over it (on the way somewhere else)
        g_seen = Seen{};
        return without(t, mover, at);
    }
    if (!g_seen.has || !(g_seen.mover == mover) || g_seen.rag != rag) {  // into or out of a car, fell over or got up, or the floor wasn't run: start afresh.
        c.forget(0);                                                      // Not after a hitch: a fall through the floor then is just what the catch is for
        if (!g_seen.has || !(g_seen.mover == mover)) g_last = Last{};
    }
    g_seen = {true, mover, rag};
    if (g_launch.until) {  // the game may not take a speed in the frame a body is let go
        if (!(g_launch.who == mover) || t > g_launch.until || dot(speedOf(mover), g_launch.v) >= .8f * dot(g_launch.v, g_launch.v)) g_launch = Launch{};
        else ENTITY::SET_ENTITY_VELOCITY(mover, g_launch.v);
    }
    const float heading = ENTITY::GET_ENTITY_HEADING(mover);  // radians, 0 north, counter-clockwise
    Vector3 v = speedOf(mover);
    const float dt = g_last.has && t > g_last.t ? float(t - g_last.t) / 1000 : 0;
    if (!finite(v) || (size(v) < .01f && dt > 0 && dt < .5f && size(at - g_last.at) > .02f)) v = dt > 0 && dt < .5f ? (at - g_last.at) * (1 / dt) : vec(0, 0, 0);
    if (g_last.has && dt > 0 && size(at - g_last.at) > 4 + 120 * dt && size(v) > 120) v = vec(0, 0, 0);  // put somewhere else (a teleport): no speed. A catch gave it back to you, 2,400 m/s
    float yawRate = 0;
    if (dt > 0 && dt < .5f) {
        float d = heading - g_last.heading;
        while (d > 3.1415927f) d -= 6.2831853f;
        while (d < -3.1415927f) d += 6.2831853f;
        yawRate = d / dt;
    }
    g_last = {true, at, heading, t};
    mcore::Body b;
    b.car = car, b.ragdoll = rag, b.v = mcore::v3(v.x, v.y, v.z), b.heading = heading, b.yawRate = yawRate, b.soft = g_soft && !car;
    float bottom = rag ? 0.f : hipOf(mover);  // fallen over: the body's own middle is what is tracked
    if (car) {
        Vector3 lo, hi;
        if (places::sizes(keyOf(mover), &lo, &hi)) bottom = within(-lo.z, .2f, 3.f), b.halfW = within((hi.x - lo.x) / 2, .4f, 2.f), b.halfL = within((hi.y - lo.y) / 2, .8f, 7.f);
        else bottom = .5f;
    }
    b.at = toMap(at - vec(0, 0, bottom));
    mcore::Body bs[mcore::kMostBodies];
    mcore::Fix fixes[mcore::kMostBodies];
    bs[0] = b;
    const int nb = 1 + thingBodies(dt, t, at, mover, bs + 1);
    g_body[0] = mover;
    c.frame(float(t - g_t0) / 1000, bs, nb, g_sink, fixes);
    g_nBodies = nb;
    // You sit in a car that rests here, frozen: it is you now, so thingBodies leaves it out and nobody would let it go (in the game: no car drove on
    // a map). A moment later, with slabs under its wheels, it is let go
    const uint64_t sat = car ? uint64_t(mover.a) : 0;
    if (!sat || !g_resting.count(sat)) g_sitSince = 0;
    else if (!g_sitSince) g_sitSince = t;
    else if (t - g_sitSince >= 200) {
        g_resting.erase(sat), g_things.erase(sat), g_sitSince = 0;
        if (!has(g_frozen, mover)) wake(mover), logf("map floor: the car you got into is let go");
    }
    for (int i = 0; i < nb; ++i) g_bodies[i] = bs[i], g_bodies[i].at = fixes[i].put ? fixes[i].at : bs[i].at + fixes[i].by;
    if (t >= g_stockAt && c.wanted() >= 0 && g_builds.size() < 8) {
        g_stockAt = t + 3000;  // or as soon as that is done
        g_builds.push_back([gen = g_gen] { stock(gen, 4); if (gen == g_gen) g_stockAt = 0; });
    }
    const mcore::Fix& fix = fixes[0];
    if (fix.carried && !fix.put) {  // the lift, train or door you stand on moved: you with it, at your own speed
        const Vector3 to = at + vec(fix.by.x, fix.by.y, fix.by.z);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(mover, to, FALSE, FALSE, car ? FALSE : TRUE, 0);
        if (std::fabs(fix.turn) > 1e-4f) ENTITY::SET_ENTITY_HEADING(mover, heading + fix.turn), g_last.heading = heading + fix.turn;
        ENTITY::SET_ENTITY_VELOCITY(mover, v);
        g_last.at = to;
    }
    if (fix.put) {
        const Vector3 to = toWorld(fix.at) + vec(0, 0, bottom);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(mover, to, FALSE, FALSE, car ? FALSE : TRUE, 0);
        ENTITY::SET_ENTITY_VELOCITY(mover, vec(v.x, v.y, 0));
        g_last.at = to;
    }
    boats::frame(g_origin, mover, at, car, g_made, t);  // last: the water has the last word on a speed
    thingsAfter(dt > 0 ? dt : 1.f / 30, fixes);
    newTick(t, mover);
    keepSays(t);
    if (c.st.catches + c.st.putBacks != g_saidCatches && t >= g_caughtAt) {
        g_caughtAt = t + 2000;
        logf("map floor: caught a fall (%llu caught, %llu put back where you last stood)", static_cast<unsigned long long>(c.st.catches), static_cast<unsigned long long>(c.st.putBacks));
        g_saidCatches = c.st.catches + c.st.putBacks;
    }
    if (t >= g_poolAt && c.slots != g_saidPool) {
        g_poolAt = t + 10000;
        g_saidPool = c.slots;
        logf("map floor: pool %d/%d (most %d, %llu moves, %llu refused, %llu short)%s", c.slots, c.cfg.cap, c.st.most, static_cast<unsigned long long>(c.st.moved), static_cast<unsigned long long>(c.st.refused), static_cast<unsigned long long>(c.st.starved), c.st.noMore ? ", the game gave no more" : "");
    }
}
// Rykers\\steps.txt, read again when it changes; made once, for whoever wants to change it. Another kind of slab: the floor is laid anew where you stand
void readStepOptions(ULONGLONG t) {
    if (t < g_stepRead) return;
    g_stepRead = t + 1000;
    const wchar_t* at = L"Rykers\\steps.txt";
    FILE* f = file(at, L"rb");
    if (!f) {
        if (g_stepStamp == 0) return;
        g_stepStamp = 0, g_stepOptions = mstep::Options{};
        if ((f = file(at, L"wb"))) fputs(mstep::kText, f), fclose(f);
        return;
    }
    char b[4000] = {};
    const size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    uint64_t stamp = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) stamp = (stamp ^ uint8_t(b[i])) * 1099511628211ull;
    if (stamp == g_stepStamp) return;
    g_stepStamp = stamp, g_stepOptions = mstep::options(std::string(b, n));
}
void park() {  // the slabs go for a moment: what of yours is awake on the map is laid to rest where it is
    for (const Thing& m : g_made) {
        if ((m.kind != PROP && m.kind != CAR) || !exists(m.e) || m.e == g_ask.mover || m.e == g_held.e || g_resting.count(uint64_t(m.e.a)) || has(g_frozen, m.e) || ENTITY::IS_ENTITY_ATTACHED(m.e) || boats::holds(m.e)) continue;
        const auto k = g_things.find(uint64_t(m.e.a));
        mcore::V g;
        if (k == g_things.end()) continue;
        turnedBox(m.e, k->second);
        const mcore::V mid = toMap(ENTITY::GET_ENTITY_COORDS(m.e, FALSE) + k->second.off) + mcore::v3(0, 0, k->second.half);
        if (mcore::groundUnder(*g_floor, mid, 0, 40, &g)) rest(m.e, k->second, g, true);
    }
}
// maps.h, every tick while you are on a map (or held at its start)
void tick(ULONGLONG t) {
    if (g_rideSafe.valid() && g_rideSafeTill && t >= g_rideSafeTill) keepRide(Entity{});
    if (!g_newly.empty() || g_safeYou.valid()) newGuards(t);
    if (g_read && g_read->done) {  // the read is over: its floor, or why not
        g_read->job.join();
        if (g_read->why.empty()) {
            g_floor = std::move(g_read->f);
            g_parts = g_read->parts && !g_read->parts->all.empty() ? std::move(g_read->parts) : nullptr;
            if (g_parts) logf("map floor: %d moving parts", int(g_parts->all.size()));
            boats::g_water = g_read->water && !g_read->water->all.empty() ? std::move(g_read->water) : nullptr;
            if (boats::g_water) logf("boats: %zu pieces of water in this map", boats::g_water->all.size());
            if (!g_read->waterWhy.empty()) logf("boats: its water is left out: %s", g_read->waterWhy.c_str());
            g_steps = std::move(g_read->steps);
            if (!g_read->stepsWhy.empty()) logf("map floor: its footsteps are left out: %s", g_read->stepsWhy.c_str());
            if (!g_read->partsWhy.empty()) logf("map floor: its moving parts are left out: %s", g_read->partsWhy.c_str());
            logf("map floor: %s loaded (%u tris) in %.2f s, %.1f MB", g_floor->name, unsigned(g_floor->tris.size()), g_read->ms / 1000, double(g_floor->bytes()) / 1048576);
        } else {
            g_why = "the file isn't a good map floor: " + g_read->why;
            logf("map floor: %s: %s", hl2core::narrow(g_path).c_str(), g_why.c_str());
        }
        g_read.reset();
    }
    if (g_step == WAITING && !g_read) {
        if (!g_floor) {
            g_step = FAILED;
            if (g_why.empty()) g_why = "no floor file";
            return;
        }
        g_step = SETTLING;
        g_builds.push_back([gen = g_gen] { settle(gen); });
        return;
    }
    if (g_step != ON || places::g_land.on) return void(g_seen.has = false);
    const Ped p = me();
    const bool soft = softWanted();
    if (exists(p) && !flying() && (soft != g_askedSoft || g_stepOptions.stone != g_askedStone) && std::fabs(speedOf(moverOf(p)).z) < 1 && (!(moverOf(p) == Entity(p)) || !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE))) {  // steps.txt says another kind of slab: held a moment while they are laid. Not while you're a passenger: nobody would hold the vehicle
        const Entity mover = moverOf(p);
        g_ask = Ask{};
        g_ask.mover = mover, g_ask.lift = liftOf(mover), g_ask.feet = ENTITY::GET_ENTITY_COORDS(mover, FALSE) - vec(0, 0, g_ask.lift), g_ask.heading = ENTITY::GET_ENTITY_HEADING(mover);
        if (!(mover == Entity(p))) g_ask.v = speedOf(mover);  // a car goes on as fast as it was
        places::hold(mover, g_ask.feet + vec(0, 0, g_ask.lift));
        newOver(true), park(), removeAll(true), dropThings();
        g_step = SETTLING;
        g_builds.push_back([gen = ++g_gen] { settle(gen); });
        return;
    }
    if (exists(p)) frame(t, p);
}
void unloading() {
    off("the add-on goes");
    delete g_contact;
    g_contact = nullptr;
}
}  // namespace mfloor
bool floorSlab(const Entity& e) { return e.valid() && mfloor::g_ids.count(e.a) > 0; }  // guns.h: the hidden floor is never aimed at nor touched
bool walkPiece(const Entity& e) { return mfloor::piece(e); }  // places.h placePiece: a slab is the world, not a thing
bool mapAim(const Vector3& from, const Vector3& to, Vector3* at, Vector3* normal, int* part) {  // menu.h look, guns.h aim: the map itself, and its moving parts where they are now
    if (!mfloor::here()) return false;
    const mcore::V a = mfloor::toMap(from), b = mfloor::toMap(to);
    mcore::Hit h = mcore::ray(*mfloor::g_floor, a, b, mcore::FRONT);
    if (mfloor::g_parts) for (const auto& p : mfloor::g_parts->all) {
        if (!p->solid || !p->seen) continue;
        const mcore::Hit q = mcore::ray(*p, a, b, mcore::FRONT);
        if (q.any && (!h.any || q.t < h.t)) h = q;
    }
    if (!h.any) return false;
    *at = mfloor::toWorld(h.at), *normal = vec(h.n.x, h.n.y, h.n.z);
    if (part) *part = h.part;
    return true;
}
bool mapHere() { return mfloor::here(); }
Vector3 mapGoal(const Entity& e, const Vector3& off) { return mfloor::goalOn(e, off); }  // guns.h
bool mapInView(const Vector3& eye, const Vector3& you, const Vector3& to, const Vector3* hit, Vector3* at) {
    const Vector3 dir = unit(to - eye);
    Vector3 m, up;
    if (!mapAim(eye + dir * within(dot(you - eye, dir), 0, 15), to, &m, &up)) return false;  // from beside you: a wall between the camera and you doesn't count
    if (hit && size(m - eye) > size(*hit - eye) + .3f) return false;  // .3: what is met is the hidden floor just under the map's surface
    *at = m;
    return true;
}
bool mapUnder(const Vector3& p, Vector3* at) {
    if (!mfloor::here()) return false;
    mcore::V g;
    for (const float up : {1.5f, 4.f}) if (mcore::groundUnder(*mfloor::g_floor, mfloor::toMap(p), up, 40.f, &g)) return *at = mfloor::toWorld(g), true;
    return false;
}
// A boat from the menu: where you look at the map's water, at least `least` m from you. *at: where the look ends; it comes back as the water's surface there
bool mapWater(uint64_t key, const Vector3& eye, const Vector3& you, float yaw, float least, Vector3* at) {
    if (!mfloor::here() || !boats::here() || !boats::boatModel(key)) return false;
    mcore::V on;
    const mcore::V to = mfloor::toMap(*at), from = mfloor::toMap(eye);
    const mcore::Pool* w = boats::g_water->seen(from, to + (to - from) * .001f, &on);
    if (!w && (w = boats::g_water->in(to))) on = mcore::v3(to.x, to.y, w->z + w->up);
    if (!w || w->sea) return false;
    const mcore::V me_ = mfloor::toMap(you), d = mcore::flatOf(on - me_);
    if (mcore::len(d) < least) {
        const mcore::V n = me_ + mcore::unit(d, mcore::aheadOf(yaw)) * least;
        if (mcore::Water::over(*w, n.x, n.y)) on = mcore::v3(n.x, n.y, on.z);
    }
    return *at = mfloor::toWorld(on), true;
}
// Where a new thing goes on a mounted map. *at: where you look; it comes back as the map's ground there, or the nearest good spot: `least` m from you at
// least, in your sight (never behind the wall you look at), at first with level ground and no wall or low roof within `wide` m of its middle. false: none
bool mapSpot(const Vector3& you, float yaw, float least, float wide, Vector3* at) {
    if (!mfloor::here()) return false;
    const Vector3 want = *at, eye = you + vec(0, 0, .6f);
    const auto open = [](const Vector3& a, const Vector3& b) {  // nothing of the map between them
        Vector3 m, n;
        return !mapAim(a, b, &m, &n) || size(m - a) > size(b - a) - .1f;
    };
    const auto good = [&](const Vector3& p, bool roomy) {
        Vector3 g;
        if (!mapUnder(p, &g) || !open(eye, g + vec(0, 0, .9f))) return false;
        if (roomy) {
            const Vector3 mid = g + vec(0, 0, .8f);
            if (!open(mid, g + vec(0, 0, 2.f))) return false;
            for (int i = 0; i < 8; ++i) {
                const Vector3 c = g + vec(wide * cosf(i * .7853982f), wide * sinf(i * .7853982f), 0);
                Vector3 q;
                if (!open(mid, c + vec(0, 0, .8f)) || !mapUnder(c, &q) || std::fabs(q.z - g.z) > .7f) return false;
            }
        }
        return *at = g, true;
    };
    Vector3 to = vec(want.x - you.x, want.y - you.y, 0);
    const float far_ = size(to);
    to = far_ > .1f ? to * (1 / far_) : vec(-std::sin(yaw), std::cos(yaw), 0);
    const float ahead = std::atan2(to.y, to.x);
    for (const bool roomy : {true, false}) {
        if (far_ < least && good(want, roomy) && you.z - at->z > 8) return true;  // you fly and look down at it: right under you is fine then
        for (int i = 0; i < 9 && far_ - i * .75f >= least; ++i) {  // where you look, or nearer
            const Vector3 p = you + to * (far_ - i * .75f);
            if (good(vec(p.x, p.y, want.z), roomy)) return true;
        }
        for (const float r : {least, least + 2.5f, least * .75f})  // round you, what is in front of you first
            for (int k = 0; k < 19; ++k) {
                const float a = ahead + (k % 2 ? 1 : -1) * ((k + 1) / 2) * .3490659f;
                if (good(you + vec(r * std::cos(a), r * std::sin(a), 0), roomy) && std::fabs(at->z + 1 - you.z) < 3) return true;
            }
    }
    return *at = want, false;
}
// Where a thing that isn't made yet goes, near `at` on the map (menu.h, dupes.h; worker fiber): over all that lies under the whole of it
MapSpot mapOver(Kind kind, uint64_t key, const Vector3& at, float heading) {
    MapSpot o;
    if (!mfloor::here()) return o;
    mcore::V p = mfloor::toMap(at), g;
    const mcore::Pool* const wet = kind == CAR && boats::here() && boats::boatModel(key) ? boats::g_water->under(p + mcore::v3(0, 0, .5f), 6) : nullptr;
    if (wet && (p.z + .4f <= wet->z + wet->up || !mcore::ray(*mfloor::g_floor, p + mcore::v3(0, 0, .5f), mcore::v3(p.x, p.y, wet->z + wet->up + .05f), mcore::FRONT).any)) return o.how = 2, o.at = at, o.heading = heading, o;
    if (mcore::groundUnder(*mfloor::g_floor, p, .1f, 5.f, &g)) p = g;  // from there on: what is over a low roof isn't looked at
    Vector3 lo, hi;
    mfloor::sizesNew(kind, key, &lo, &hi);
    const mcore::NewThing w = mfloor::newThing(kind, lo, hi);
    const uint32_t gen = mfloor::g_gen;
    mcore::Scene s;
    const mfloor::Breath rest{gen};
    for (int pass = 0; pass < 3; ++pass) {
        if (pass) WAIT(0);
        if (!rest.same()) return o;
        mfloor::sceneAt(p, w.near_ + w.halfL + 3, Entity{}, &s);
        if (!mcore::aboveSpot(s, p, heading, w, 1.5f, 3, pass, &o.to, rest)) continue;
        if (!rest.same()) return o;  // found, but on a map that is gone
        mfloor::Newly n;
        n.to = o.to;
        mfloor::heldAt(&n, lo, hi);
        o.how = 1, o.at = n.at, o.heading = o.to.heading;
        logf("map new: %.1f x %.1f m: %.1f m from where you looked, held %.2f m up, %.2f m over the ground there, %.0f degrees, try %d, found in %.0f ms", 2 * w.halfW, 2 * w.halfL, o.to.apart, o.to.drop, o.to.drop + o.to.lift, std::acos(within(o.to.n.z, -1.f, 1.f)) * 57.29578f, pass + 1, rest.took());
        return o;
    }
    logf("map new: %.1f x %.1f m: no room within %.0f m of there, looked for %.0f ms", 2 * w.halfW, 2 * w.halfL, w.near_, rest.took());
    return o;
}
bool mapHold(const Entity& e, Kind kind, const MapSpot& s) { return mfloor::here() && exists(e) && s.how == 1 && (mfloor::holdNew(e, kind, s.to), true); }
bool mapFloats(const Entity& e, const Vector3& at) { return mfloor::here() && exists(e) && boats::launch(e, at + vec(0, 0, .2f), mfloor::g_origin, mfloor::g_floor.get(), 6, true); }
// A dupe: all of it as one box (lo, hi: seen from its own middle), its turn kept. *at: where it was wanted. still: nothing will let it go, so it isn't held up in the air
bool mapDupe(const Vector3& lo, const Vector3& hi, float yaw, bool still, Vector3* at, float* drop) {
    if (!mfloor::here()) return true;
    const Vector3 mid = vec((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, 0), t = turned(mid, vec(0, 0, yaw));
    mcore::NewThing w = mfloor::newThing(PROP, lo, hi);
    w.level = true, w.near_ = 13;
    const uint32_t gen = mfloor::g_gen;
    if (still) w.drop = .06f;
    const mcore::V p = mfloor::toMap(vec(at->x + t.x, at->y + t.y, at->z + .05f));
    mcore::Scene s;
    mfloor::sceneAt(p, w.near_ + std::max(w.halfL, w.halfW) + 3, Entity{}, &s);
    mcore::Above a;
    if (still) {  // frozen where it was wanted, if nothing is in its way there
        mcore::V ax[3];
        mcore::frameOn(mcore::v3(0, 0, 1), yaw, ax);
        const mcore::V c = p + mcore::v3(0, 0, w.tall / 2), half = mcore::v3(w.halfW, w.halfL, w.tall / 2);
        bool free_ = !mcore::boxTouches(*s.f, c, ax, half) && !mcore::inWall(*s.f, c);
        for (const mcore::Solid& q : s.solids) free_ = free_ && (!q.alive || mcore::clearOf(q, p, yaw, w, .25f, p.z, p.z + w.tall));
        if (free_ && (!s.has || mcore::beside(s.you, p, yaw, w.halfW, w.halfL) > .6f || std::fabs(s.you.z - c.z) > w.tall / 2 + 1)) return *drop = 0, true;
    }
    const mfloor::Breath rest{gen};
    for (int pass = 0; pass < 3; ++pass) if (mcore::aboveSpot(s, p, yaw, w, 1.5f, 40, pass, &a, rest) && rest.same()) {
        *drop = a.drop;
        *at = mfloor::toWorld(a.on) + vec(0, 0, a.drop - lo.z) - t;
        logf("map new: a dupe of %.1f x %.1f m: %.1f m from where you looked, held %.2f m up", 2 * w.halfW, 2 * w.halfL, a.apart, a.drop);
        return true;
    }
    return false;
}
void mapDupeHeld(const std::vector<Entity>& all, uint32_t group, float drop) {  // it is there, and held: the floor under its lowest parts first
    if (!mfloor::here()) return;
    mcore::Above a;
    a.drop = drop;
    const size_t first = mfloor::g_newly.size();
    for (const Entity& e : all) if (exists(e)) mfloor::holdNew(e, isCar(e) ? CAR : PROP, a, group);
    auto& v = mfloor::g_newly;
    std::sort(v.begin() + long(first), v.end(), [](const mfloor::Newly& x, const mfloor::Newly& y) { return x.to.on.z < y.to.on.z; });
    for (size_t i = first; i < v.size(); ++i) v[i].asks = i < first + 8 && v[i].to.on.z < v[first].to.on.z + .35f;
    v.erase(std::remove_if(v.begin() + long(first), v.end(), [](const mfloor::Newly& n) { return !n.asks && n.kind != CAR; }), v.end());
}
bool mapDupeWaits(uint32_t group, ULONGLONG t) { return mfloor::groupWaits(group, t); }
void mapDupeGoes(uint32_t group, ULONGLONG t) { mfloor::groupGoes(group, t); }
bool restsOnMap(const Entity& e) { return e.valid() && !(e == g_held.e) && (mfloor::g_resting.count(uint64_t(e.a)) != 0 || mfloor::isHeld(e) || boats::holds(e)); }  // menu.h settle, falling.h: frozen on a map floor here
bool mapFloorsOn() { return mfloor::g_on; }
bool slabsShown() { return mfloor::g_show; }
void showSlabs(bool on) { mfloor::g_show = on, mfloor::showAll(); }
