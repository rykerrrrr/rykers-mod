// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Bullet marks on a mounted map, the game's side (markcore.h: where and what; markart.h: the pictures, made by our own code). Included by menu.h, inside its
// namespace, after mapents.h. The game never meets the drawn walls, and this build has no native that puts a decal somewhere (bulletmarks\DESIGN.md), so a shot
// is followed here: the game says you shoot, the line you look along is met with the map's own triangles, one question to the game says whether something of
// its own is in front, and the drawer gets a small square for it. Nothing is written to the game but for game=1: one hidden plate behind what you aim at.
namespace mapmarks {
constexpr const char* kFolder = "rykers/marks1/";  // in the mesh folder; another number when the pictures change
constexpr int kOwner = 0x40000000;                 // the mixer's: nobody's
constexpr uint32_t kKey = 0x70000000u;             // the drawer's: 5 the map's parts, 6 their pieces (mapents.h, mapram.h)
struct Cfg { bool on = true, dust = true, chips = true, scorch = true, others = true, game = false; int most = 128, size = 100, sound = 60, pellets = 8; float spread = 1; } g_cfg;
constexpr const char* kText = "Bullet marks on mounted maps. Change a number and save: the game reads it again at once.\r\n"
    "on=%d        the button Bullet Marks on the map's page\r\nmost=%d    how many stay, 1 to 512: the oldest goes for a new one\r\nsize=%d    percent\r\ndust=%d      dust, and sparks on metal\r\n"
    "chips=%d     small bits that fall to the floor\r\nsound=%d    percent, 0: none\r\nscorch=%d    soot where something blows up\r\nothers=%d    shots of others near you too\r\n"
    "pellets=%d   marks of one shotgun shot, 1 to 16\r\nspread=%.1f  how far a shot may be off, times\r\n"
    "game=%d      1: a try. A hidden plate stands behind what you aim at, so that the game's own bullet meets it (its own dust, sound or mark?)\r\n";
struct Files { Worker job; std::atomic<bool> done{false}, bad{false}; int wrote = 0; double ms = 0; };
struct Read { Worker job; std::atomic<bool> done{false}; std::string name, why; mcore::Floor seen; marks::Skins skins; mmix::Book book; std::vector<std::string> sounds; ~Read() { if (job.joinable()) job.join(); } };
std::unique_ptr<Files> g_art;
std::unique_ptr<Read> g_skin;
marks::Marks g_m;
std::vector<uint8_t> g_unseen;
std::vector<marks::Draw> g_draws;
bool g_read = false, g_ready = false, g_dead = false, g_was = false;
ULONGLONG g_t0 = 0, g_cfgAt = 0, g_shotAt = 0, g_anyAt = 0, g_soundAt = 0, g_heldAt = 0;
uint64_t g_cfgStamp = 0;
int g_burst = 0, g_shots = 0, g_items = 0, g_nextOther = 0;
double g_msTick = 0, g_msShot = 0, g_worst = 0, g_msDraw = 0;
Entity g_plate;
struct Flying { bool on = false; Vector3 at; uint32_t what = 0; ULONGLONG since = 0; } g_flying_;
std::unordered_map<uint64_t, ULONGLONG> g_otherAt;

// ---- Rykers\bulletmarks.txt ----
uint64_t stamp() { WIN32_FILE_ATTRIBUTE_DATA a; return GetFileAttributesExW(L"Rykers\\bulletmarks.txt", GetFileExInfoStandard, &a) ? uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime : 0; }
void write() {
    const Cfg& c = g_cfg;
    if (FILE* f = file(L"Rykers\\bulletmarks.txt", L"wb")) fprintf(f, kText, c.on, c.most, c.size, c.dust, c.chips, c.sound, c.scorch, c.others, c.pellets, double(c.spread), c.game), fclose(f);
    g_cfgStamp = stamp();
}
void read() {
    g_read = true, g_cfgStamp = stamp();
    FILE* f = file(L"Rykers\\bulletmarks.txt", L"rb");
    if (!f) return;
    char b[2000] = {};
    fread(b, 1, sizeof b - 1, f), fclose(f);
    const auto num = [&](const char* k, double lo, double hi, double had) {  // at the start of a line
        for (const char* p = b; (p = strstr(p, k)) != nullptr; ++p) {
            if (p != b && p[-1] != '\n') continue;
            char* end = nullptr;
            const double v = strtod(p + strlen(k), &end);
            return end == p + strlen(k) || !std::isfinite(v) ? had : std::max(lo, std::min(hi, v));
        }
        return had;
    };
    Cfg c;
    c.on = num("on=", 0, 1, 1) != 0, c.most = int(num("most=", 1, marks::kMostMarks, 128)), c.size = int(num("size=", 25, 400, 100)), c.dust = num("dust=", 0, 1, 1) != 0, c.chips = num("chips=", 0, 1, 1) != 0;
    c.sound = int(num("sound=", 0, 100, 60)), c.scorch = num("scorch=", 0, 1, 1) != 0, c.others = num("others=", 0, 1, 1) != 0, c.pellets = int(num("pellets=", 1, 16, 8)), c.spread = float(num("spread=", 0, 10, 1)), c.game = num("game=", 0, 1, 0) != 0;
    if (c.most != g_cfg.most) g_m.clear();
    g_cfg = c;
}

// ---- The pictures, once: off the game's threads ----
bool madeAll() { return g_art && g_art->done && !g_art->bad; }
void makeArt() {
    if (g_art || maps::g_list.dir.empty()) return;
    g_art = std::make_unique<Files>();
    Files* const a = g_art.get();
    const std::wstring top = maps::g_list.dir + L"\\rykers", dir = top + L"\\marks1\\";
    a->job = Worker([a, top, dir] {
        LARGE_INTEGER q, x, y;
        QueryPerformanceFrequency(&q), QueryPerformanceCounter(&x);
        CreateDirectoryW(top.c_str(), nullptr), CreateDirectoryW(dir.c_str(), nullptr);
        for (const markart::File& f : markart::files()) {
            const std::wstring to = dir + hl2core::widen(f.name), part = to + L".new";
            if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
            const std::string s = f.make();
            FILE* h = nullptr;
            bool ok = !_wfopen_s(&h, part.c_str(), L"wb") && h;
            if (ok) ok = fwrite(s.data(), 1, s.size(), h) == s.size(), ok = fclose(h) == 0 && ok;
            if (ok) ok = MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
            if (!ok) { DeleteFileW(part.c_str()), a->bad = true; break; }
            ++a->wrote;
        }
        QueryPerformanceCounter(&y);
        a->ms = double(y.QuadPart - x.QuadPart) * 1000 / q.QuadPart, a->done = true;
    });
}
const std::string& meshOf(int i) {
    static std::string n[marks::kMeshes];
    if (n[0].empty()) for (int k = 0; k < marks::kMeshes; ++k)
        n[k] = std::string(kFolder) + (k < marks::M_SCORCH ? marks::kKindName[k / 2] + std::string(1, char('0' + k % 2)) : k < marks::M_DUST ? "scorch" + std::to_string(k - marks::M_SCORCH) : k == marks::M_DUST ? "dust" : k == marks::M_SPARK ? "spark" : "chip" + std::to_string(k - marks::M_CHIP)) + ".glb";
    return n[i];
}
bool ready(ULONGLONG t) {  // all of them with the drawer. One it can't read (the spark, say) is only left out; none of the holes: no marks
    if (g_ready || g_dead) return g_ready;
    makeArt();
    if (!g_art || !g_art->done) return false;
    if (g_art->job.joinable()) {
        g_art->job.join();
        if (g_art->bad) logf("bullet marks: their pictures can't be written to the mesh folder: none");
        else if (g_art->wrote) logf("bullet marks: %d pictures and sounds made in %.0f ms", g_art->wrote, g_art->ms);
    }
    if (g_art->bad) return !(g_dead = true);
    int bad = 0, wait = 0;
    for (int i = 0; i < marks::kMeshes; ++i) { const meshdraw::State s = meshdraw::want(meshOf(i), t); wait += s == meshdraw::WAITING || s == meshdraw::NO_BRIDGE, bad += s == meshdraw::FAILED && i < marks::M_SCORCH; }
    if (wait) return false;
    if (bad) return logf("bullet marks: the map drawing can't read %d of their pictures: none", bad), !(g_dead = true);
    return g_ready = true;
}

// ---- What the map's faces are, beside its floor file ----
void readSkin(const maps::Map& m) {
    g_skin = std::make_unique<Read>();
    Read* const r = g_skin.get();
    r->name = m.name;
    const std::wstring floor = maps::floorPath(m), stem = floor.substr(0, floor.find_last_of(L'.'));
    r->job = Worker([r, floor, stem] {
        const auto all = [](const std::wstring& p, std::string* s, long long most) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, p.c_str(), L"rb") || !f) return false;
            _fseeki64(f, 0, SEEK_END);
            const long long n = _ftelli64(f);
            bool ok = n > 0 && n <= most;
            if (ok) s->resize(size_t(n)), _fseeki64(f, 0, SEEK_SET), ok = fread(&(*s)[0], 1, size_t(n), f) == size_t(n);
            return fclose(f), ok;
        };
        std::string a, b, c;
        mcore::Floor f;
        const char* bad = all(floor, &c, 64 << 20) ? mcore::parse(reinterpret_cast<const uint8_t*>(c.data()), c.size(), &f) : "no floor file";
        if (bad) { r->why = bad, r->done = true; return; }
        mcore::toDrawFrame(&f);
        if (!all(stem + L".rsteps", &a, 4 << 20) || !all(stem + L".steps.json", &b, 4 << 20)) r->why = "no .rsteps beside it";
        else {
            mjson::Value v;
            if (const char* why = marks::parseSkins(reinterpret_cast<const uint8_t*>(a.data()), a.size(), mcore::rd<uint32_t>(reinterpret_cast<const uint8_t*>(c.data()) + c.size() - 4), uint32_t(f.faces.size()), &r->skins)) r->why = why;
            else if (const char* why2 = mjson::open(b, "RYKERS SOUNDS", &v)) r->why = why2, r->skins = marks::Skins{};
            else if (const mjson::Value* s = v.get("surfs")) {
                r->book.load(b);
                for (const mjson::Value& j : s->arr) {
                    if (r->skins.surf.size() >= 256) break;
                    marks::Surf q = marks::surfOf(mmix::Book::low(j.s("n")), j.s("k"));
                    if (const std::string n = j.s("b"); !n.empty() && r->book.find(n)) q.sound = int(r->sounds.size()), r->sounds.push_back(n);  // "b": its bullet hits, from the player's own game
                    r->skins.surf.push_back(q);
                }
            }
        }
        marks::onlySeen(&f, r->skins.any() ? &r->skins : nullptr);
        r->seen = std::move(f), r->done = true;
    });
}
bool known() { return g_skin && g_skin->done && !g_skin->seen.nodes.empty(); }
const marks::Skins* skins() { return known() && g_skin->skins.any() ? &g_skin->skins : nullptr; }
marks::World world() { marks::World w; w.f = known() ? &g_skin->seen : nullptr, w.parts = mfloor::g_parts.get(), w.skins = skins(), w.unseen = &g_unseen; return w; }
void lookParts() {  // which of the map's parts nobody sees now
    std::fill(g_unseen.begin(), g_unseen.end(), uint8_t(0));
    const auto no = [](int part) { if (part <= 0 || part >= mcore::kMostParts) return; if (g_unseen.size() <= size_t(part)) g_unseen.resize(size_t(part) + 1); g_unseen[size_t(part)] = 1; };
    if (!maplife::g_files || !maplife::g_files->done || !maplife::g_files->w) return;
    for (const mlife::Ent& e : maplife::g_files->w->e) if (e.part && !e.drawn) no(e.part);
    for (const mlife::PartNow& k : maplife::g.parts) if (k.hidden) no(k.part);
}

// ---- A shot ----
float nowS(ULONGLONG t) { return float(double(t - g_t0) / 1000); }
void heard(const marks::Strike& s, ULONGLONG t) {
    if (!g_cfg.sound || t < g_soundAt) return;
    g_soundAt = t + 45;  // a burst is heard as one, and a shotgun's pellets are one hit
    maplife::noise::start();
    const float loud = g_cfg.sound / 100.f;
    if (const mmix::Sound* own = s.sound >= 0 && g_skin && size_t(s.sound) < g_skin->sounds.size() ? g_skin->book.find(g_skin->sounds[size_t(s.sound)]) : nullptr; own && !own->files.empty()) {
        const std::string& f = own->files[size_t(g_m.dice(0, float(own->files.size()) - .001f))];
        maplife::noise::g_mix.play(kOwner, maps::g_list.dir + L"\\sounds\\" + hl2core::widen(f), false, g_m.dice(own->vol[0], own->vol[1]) * loud, g_m.dice(own->pitch[0], own->pitch[1]), s.at, false, 4, 60);
        return;
    }
    const wchar_t k = L"pmwgd"[s.kind];
    maplife::noise::g_mix.play(kOwner, maps::g_list.dir + L"\\rykers\\marks1\\hit_" + k + wchar_t(L'0' + int(g_m.dice(0, 2.99f))) + L".wav", false, loud * .8f, g_m.dice(.92f, 1.08f), s.at, false, 4, 60);
}
float thingAhead(const Vector3& from, const Vector3& to, const Entity& shooter) {  // metres to the first thing, car or person of the game's on the way; 1e9: none
    const Entity ride = isPed(shooter) && PED::IS_PED_IN_ANY_VEHICLE(shooter, FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(shooter, FALSE)) : Entity{};  // out of a car's window
    const Vector3 dir = unit(to - from);
    const float far_ = size(to - from);
    Vector3 at = from;
    Entity skip = shooter;
    alignas(16) uint64_t hit[2] = {}, ent[2] = {};
    alignas(16) float end[4] = {}, normal[4] = {};
    for (int tries = 0; tries < 24; ++tries) {
        hit[0] = 0;
        const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(at, to, -1, skip, 7);
        const int st = vh::invoke<int>(0xAEF704E212175383ull, test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);  // GET_SHAPE_TEST_RESULT
        if (st != 2 || !(hit[0] & 0xFF) || !std::isfinite(end[0] + end[1] + end[2])) return 1e9f;
        Entity got;
        memcpy(&got, ent, sizeof ent);
        const Vector3 met = vec(end[0], end[1], end[2]);
        if (exists(got) && !aimThrough(got) && !(got == shooter) && !(got == g_plate) && !(ride.valid() && got == ride) && (isCar(got) || isPed(got) || ENTITY::IS_ENTITY_AN_OBJECT(got)) && !(isPed(shooter) && ENTITY::IS_ENTITY_ATTACHED(got) && ENTITY::GET_ENTITY_ATTACHED_TO(got) == shooter)) return dot(met - from, dir);
        skip = got, at = met + dir * .02f;
        float in, out;
        if (exists(got) && boxRay(got, at, dir, &in, &out) && in <= 0 && out < 20) at = at + dir * (out + .01f);  // on to where it comes out of that one (guns.h aim)
        if (dot(at - from, dir) >= far_) return 1e9f;
    }
    return 1e9f;
}
bool shoot(const Vector3& from, const Vector3& dir, const Vector3& head, const Entity& shooter, ULONGLONG t, bool sounds = true) {
    const marks::World w = world();
    mcore::V from2;
    const marks::Strike s = marks::aimed(w, mfloor::toMap(from), mfloor::toMap(head), mcore::v3(dir.x, dir.y, dir.z), &from2);
    if (!s.any) return false;
    const Vector3 a2 = mfloor::toWorld(from2), to = mfloor::toWorld(s.at);
    if (thingAhead(a2, to + unit(to - a2) * .05f, shooter) < size(to - a2) - (s.part ? .3f : .1f)) return false;  // a part may have a stand-in of the game's, not quite its shape
    if (!g_m.hit(w, s, from2, nowS(t))) return false;
    if (sounds) heard(s, t);
    return true;
}
Vector3 off(const Vector3& dir, float degrees) {  // somewhere in a cone, more often near its middle
    const Vector3 r = unit(cross(dir, std::fabs(dir.z) < .95f ? vec(0, 0, 1) : vec(1, 0, 0))), u = cross(r, dir);
    const float a = g_m.dice(0, 6.2831853f), k = std::tan(degrees * .01745329f) * g_m.dice(0, 1);
    return unit(dir + r * (std::cos(a) * k) + u * (std::sin(a) * k));
}
void fired(const Vector3& from, const Vector3& dir, const Vector3& head, const Entity& who, uint32_t weapon, int burst, ULONGLONG t) {
    LARGE_INTEGER q, a, b;
    QueryPerformanceFrequency(&q), QueryPerformanceCounter(&a);
    if (t - g_anyAt > 100 || !g_anyAt) lookParts();
    g_anyAt = t, ++g_shots;
    if (WEAPON::IS_WEAPON_SHOTGUN(weapon)) for (int i = 0; i < g_cfg.pellets; ++i) shoot(from, off(dir, 2.6f * g_cfg.spread), head, who, t);
    else shoot(from, off(dir, std::min(.9f, .10f + .08f * burst) * g_cfg.spread), head, who, t);
    QueryPerformanceCounter(&b);
    const double ms = double(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart;
    g_msShot = g_msShot ? g_msShot * .9 + ms * .1 : ms, g_worst = std::max(g_worst, ms);
}
void myShots(const Ped& p, ULONGLONG t) {
    const bool now_ = PED::IS_PED_SHOOTING(p) != FALSE, edge = now_ && !g_was;
    g_was = now_;
    if (!now_ || g_gun != NO_GUN || notYourself() || (!edge && t - g_shotAt < 45)) return;
    const uint32_t w = weaponNow();
    if (!edge && t - g_shotAt < 400) {  // true for a while after one shot: only what fires by itself goes on, at most 16 a second
        const uint32_t g = WEAPON::GET_WEAPONTYPE_GROUP(w);
        if (t - g_shotAt < 60 || (g != 0xC6E9A5C5 && g != 0x39D5C192 && g != 0x451B04BC)) return;  // GROUP_SMG, GROUP_RIFLE, GROUP_MG
    }
    if (!plainGun(w)) return;
    g_burst = t - g_shotAt < 260 ? std::min(g_burst + 1, 12) : 0, g_shotAt = t;
    Vector3 c, r;
    keeplit::eye(&c, &r);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), dir = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x));
    if (!finite(c) || !finite(at) || !finite(dir)) return;
    fired(c + dir * within(dot(at - c, dir) - .3f, 0, 15), dir, at + vec(0, 0, .55f), p, w, g_burst, t);
}
void otherShots(ULONGLONG t) {  // persons of yours near you: a few looked at each tick, one shot a tick
    if (!g_cfg.others || g_made.empty()) return;
    const Vector3 here_ = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (int n = 0, asked = 0; n < 48 && asked < 8; ++n) {
        const Thing& k = g_made[size_t(g_nextOther++) % g_made.size()];
        if (size_t(n) >= g_made.size()) break;
        if (k.kind != PERSON || !exists(k.e)) continue;
        ++asked;
        if (!PED::IS_PED_SHOOTING(k.e)) continue;
        ULONGLONG& last = g_otherAt[k.e.a];
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(k.e, FALSE);
        if (t - last < 90 || size(at - here_) > 40) continue;
        if (g_otherAt.size() > 200) { g_otherAt.clear(); break; }
        last = t;
        const Entity gun = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(k.e, 0);
        const Vector3 head = at + vec(0, 0, .55f), dir = exists(gun) ? axesOf(gun).r : axesOf(k.e).f;  // a gun's model points along its x
        fired(exists(gun) ? ENTITY::GET_ENTITY_COORDS(gun, FALSE) : head, dir, head, k.e, 0, 3, t);
        break;
    }
}

// ---- Soot ----
void soot(const Vector3& at, float power, ULONGLONG t) {
    if (!g_cfg.on || !g_cfg.scorch || !g_ready || !known() || !mfloor::here() || !finite(at)) return;
    lookParts();
    if (g_m.scorch(world(), mfloor::toMap(at), power)) g_anyAt = t;
}
void thrown(const Ped& p, ULONGLONG t) {  // what you threw or launched: soot where it ends, if the game has an explosion there. Asked only while such a thing is in the hand, and 8 s after
    static uint32_t what = 0;
    static ULONGLONG till = 0, next = 0;
    if (!g_cfg.scorch) return;
    if (t >= next && !g_flying_.on) {
        next = t + 300;
        const uint32_t w = weaponNow();
        const Item* const i = w ? itemOf(WEAPONS, w) : nullptr;
        const std::string c = i ? g_tabs[WEAPONS].cats[size_t(i->cat)] : "";
        if (c == "Throwables" || c == "Heavy Weapons") what = w, till = t + 8000;
    }
    if (!what || t > till) { g_flying_.on = false; return; }
    alignas(16) float at[4] = {};
    if (MISC::GET_COORDS_OF_PROJECTILE_TYPE_WITHIN_DISTANCE(p, what, 300.f, reinterpret_cast<Any>(at), TRUE, FALSE) && std::isfinite(at[0] + at[1] + at[2]) && (at[0] || at[1])) {
        g_flying_ = {true, vec(at[0], at[1], at[2]), what, t}, till = std::max(till, t + 3000);
    } else if (g_flying_.on) {
        if (FIRE::IS_EXPLOSION_IN_SPHERE(-1, g_flying_.at, 6.f)) soot(g_flying_.at, 3, t), g_flying_.on = false;
        else if (t - g_flying_.since > 400) g_flying_.on = false;
    }
}

// ---- game=1: a hidden plate behind what you aim at. Its middle lies where the line meets the map, its top 1 cm behind the wall you see ----
void plateOff(bool loading) {
    if (!g_plate.valid()) return;
    if (!loading && exists(g_plate)) places::destroy(g_plate);
    mfloor::g_ids.erase(g_plate.a), g_plate = Entity{};
}
void plate(const Ped& p, ULONGLONG t) {
    const mfloor::Model& m = mfloor::g_model[mcore::BIG];
    if (!g_cfg.game || !m.ok || g_gun != NO_GUN) return plateOff(false);
    if (PLAYER::IS_PLAYER_FREE_AIMING(0) || g_was) g_heldAt = t;
    if (!g_heldAt || t - g_heldAt > 1000) return plateOff(false);
    Vector3 c, r;
    keeplit::eye(&c, &r);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), dir = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x));
    const mcore::V a = mfloor::toMap(c + dir * within(dot(at - c, dir) - .3f, 0, 15)), d = mcore::v3(dir.x, dir.y, dir.z);
    const marks::Strike s = marks::trace(world(), a, a + d * marks::kReach);
    if (!s.any || mcore::len(s.at - mfloor::toMap(at)) < 4) return plateOff(false);  // nothing there, or so near that it could be in your way
    mcore::Slab b;
    b.size = mcore::BIG, b.n = s.n, b.u = marks::Marks::side(s.n), b.top = s.at - s.n * .01f;
    if (exists(g_plate)) mfloor::putSlab(g_plate, m, b);
    else g_plate = mfloor::spawn(m, b);
}

// ---- Every tick ----
void off(bool loading) {  // the map goes: every mark with it
    plateOff(loading);
    if (g_m.count() || g_m.sooty()) logf("bullet marks: %d and %d of soot go with the map (%d shots, %.3f ms a shot, at most %.3f)", g_m.count(), g_m.sooty() / 9, g_shots, g_msShot, g_worst);
    if (g_dead && g_art && !g_art->bad) { g_dead = false; for (int i = 0; i < marks::kMeshes; ++i) meshdraw::forget(meshOf(i)); }  // the next map tries again
    g_m.clear(), g_skin.reset(), g_was = false, g_shotAt = g_anyAt = 0, g_burst = 0, g_flying_ = Flying{}, g_otherAt.clear(), g_shots = 0, g_worst = g_msShot = 0;
}
void unloading() { if (g_art && g_art->job.joinable()) g_art->job.join(); g_ready = false; }
bool can() { return g_cfg.on && maps::g_here.on && !maps::busy() && mfloor::here(); }
void tick(ULONGLONG t) {
    LARGE_INTEGER q, a, b;
    QueryPerformanceFrequency(&q), QueryPerformanceCounter(&a);
    if (!g_read) { read(); if (!g_cfgStamp) write(); }
    if (t >= g_cfgAt) { g_cfgAt = t + 1000; if (const uint64_t s = stamp(); s && s != g_cfgStamp) read(), logf("bullet marks: bulletmarks.txt read again"); }
    if (!can()) { if (g_m.count() || g_m.sooty() || g_plate.valid()) g_m.clear(), plateOff(false); g_was = false; return; }
    if (!g_t0) g_t0 = t;
    if (!g_skin || g_skin->name != maps::g_here.map.name) readSkin(maps::g_here.map);
    if (g_skin->done && g_skin->job.joinable()) g_skin->job.join(), logf("bullet marks: %s", g_skin->why.empty() ? "the map says what its walls are made of" : ("all walls count as plaster: " + g_skin->why).c_str());
    if (!ready(t) || !known()) { g_was = false; return; }
    g_m.most = g_cfg.most, g_m.size = g_cfg.size / 100.f, g_m.dust = g_cfg.dust, g_m.chips = g_cfg.chips;
    const Ped p = me();
    if (exists(p) && !isDown()) myShots(p, t), thrown(p, t), plate(p, t);
    otherShots(t);
    if (g_anyAt && t - g_anyAt < 3000 && !maplife::world()) {  // Map Life is off, or the map has none: nobody tells the mixer where you are
        namespace n = maplife::noise;
        if (const int now_ = MISC::GET_GAME_TIMER(); now_ != n::g_timer) n::g_timer = now_, n::g_moved = t;
        n::g_front = gameInFront();
        Vector3 c, r;
        keeplit::eye(&c, &r);
        n::g_mix.listen({mfloor::toMap(c), mcore::v3(std::cos(r.z), std::sin(r.z), 0)});
    }
    QueryPerformanceCounter(&b);
    g_msTick = g_msTick * .95 + double(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart * .05;
}
void draw(ULONGLONG t) {
    g_items = 0;
    if (!g_ready || !can() || !g_anyAt) return;
    LARGE_INTEGER q, a, b;
    QueryPerformanceFrequency(&q), QueryPerformanceCounter(&a);
    if (g_m.sooty() || g_m.count()) lookParts();
    Vector3 c, r;
    keeplit::eye(&c, &r);
    g_draws.clear();
    g_m.list(world(), mfloor::toMap(c), nowS(t), &g_draws);
    const vdb::MeshEntry* e[marks::kMeshes];
    for (int i = 0; i < marks::kMeshes; ++i) { e[i] = meshdraw::entry(meshOf(i)); if (e[i] && vdb::get(e[i]->state) != vdb::READY) e[i] = nullptr; }
    if (!e[0]) { g_ready = false; return; }  // the drawer let them go (another bridge, a full card): asked for again
    for (const marks::Draw& d : g_draws) {
        const vdb::MeshEntry* const m = e[d.mesh];
        if (!m) continue;
        const Vector3 at = mfloor::toWorld(d.at);
        const float x[3] = {d.x.x, d.x.y, d.x.z}, y[3] = {d.y.x, d.y.y, d.y.z}, z[3] = {d.z.x, d.z.y, d.z.z}, o[3] = {at.x, at.y, at.z};
        vdb::Item it = vdb::itemFrom(uint16_t(m - meshdraw::g.b->meshes), m->generation, kKey | (d.key & 0xFFFFFFFu), x, y, z, o);
        it.tint = _byteswap_ulong(d.tint);  // the bridge has R first in memory
        if (d.moving) it.flags |= vdb::MOVING;
        meshdraw::add(it), ++g_items;
    }
    QueryPerformanceCounter(&b);
    g_msDraw = g_msDraw * .95 + double(b.QuadPart - a.QuadPart) * 1000 / q.QuadPart * .05;
}
void click() {
    if (!g_read) read();
    g_cfg.on = !g_cfg.on, write();
    if (!g_cfg.on) g_m.clear(), plateOff(false);
    notify(g_cfg.on ? "Bullet Marks are on: shots leave holes in this map" : "Bullet Marks are off");
}
}  // namespace mapmarks
void mapMarksTick(ULONGLONG t) { mapmarks::tick(t); }
void mapMarksDraw(ULONGLONG t) { mapmarks::draw(t); }
void mapMarksOff(bool loading) { mapmarks::off(loading); }
void mapMarksUnloading() { mapmarks::unloading(); }
bool mapMarksOn() { if (!mapmarks::g_read) mapmarks::read(); return mapmarks::g_cfg.on; }
void mapMarksClick() { mapmarks::click(); }
void mapScorch(const Vector3& at, float power) { mapmarks::soot(at, power, GetTickCount64()); }
void mapShot(const Entity& who, const Vector3& from, const Vector3& to) {  // hurt.h: a friend's shot
    if (mapmarks::g_ready && mapmarks::known() && mapmarks::g_cfg.others && mapmarks::can()) mapmarks::fired(from, unit(to - from), from, who, 0, 0, GetTickCount64());
}
