// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The war around the outbreak: helicopters, jets that bomb, burning buildings, blasts in the distance, and your criminal
// profile kept as it was. Included by outbreak.h, inside its namespace.
//
// The aircraft are flown from here (a speed set every tick, no gravity), not by the game's pilots: they go where they should
// and don't land on you. Shoot the pilot or the machine and it falls. The profile functions are from Kerosene's research
// (research/criminal, checked in game there).

struct War { int blazes, helis, jets, survivors, booms, liners; };  // booms, liners: seconds between blasts in the distance, airliners coming down; 0 none
constexpr War kWar[kStageCount] = {{0, 0, 0, 0, 0, 0}, {2, 0, 0, 3, 0, 0}, {4, 1, 0, 5, 25, 150}, {6, 2, 1, 8, 12, 110}, {8, 3, 2, 12, 6, 80}, {9, 1, 2, 6, 8, 110}, {6, 0, 0, 0, 60, 400}};
constexpr uint64_t kLinerKeys[] = {0x719E595BD68E4625ull, 0xC4B9356855245200ull};  // jet, jet2
constexpr uint64_t kHeliKeys[] = {0x58FC7079F9A30ABAull, 0x964E35F77D2E6F77ull, 0x8BE72B3190F3264Eull};  // polmav, buzzard, valkyrie
constexpr uint64_t kJetKey = 0x6C0088BE0B1440A1ull, kPilotKey = 0xF3DE794C9BFD8990ull;                   // lazer, a SWAT officer
constexpr Hash kGun = 0xB4CEB6BDu;  // carbine rifle
bool g_air = true, g_bombs = true, g_keepKarma = true;

struct Flight {
    Vehicle v;
    Ped pilot;
    int kind;  // 1 a helicopter, 2 a jet, 3 an airliner that won't make it
    Vector3 pos, dir, aim, from;
    float speed, angle, high, head;
    ULONGLONG born, shot, probe, fromAt;
    int burst, bombs;
    bool warp, gone;
};
struct Bomb { Vector3 at; ULONGLONG when; float you; };
struct Blaze { Vector3 at[4]; int n; ULONGLONG next; int tag; };
extern int g_tag;  // collapse.h
extern int g_heat;  // panic.h
void dropFx(int tag);
void crashed(const Vector3& v);
void dressBlaze(const Vector3& c, float dx, float dy, float wall, float foot, float roof, int tag);
const char* airName(int kind);
std::vector<Flight> g_flights;
std::vector<Bomb> g_falling;
std::vector<Blaze> g_blazes;
std::vector<Vehicle> g_wrecks;  // aircraft that came down
bool flightHas(const Entity& e) {
    return contains(g_wrecks, e) || std::any_of(g_flights.begin(), g_flights.end(), [&](const Flight& f) { return f.v == e || f.pilot == e; });
}

// ---- Your criminal profile --------------------------------------------------------------------------------------------
// The score the game lowers for killing (zombies are people to it). It is noted when the outbreak starts, and put back to
// exactly that whenever it drops, until a little after the end. It is never made better than it was.
const uint32_t kWhose[] = {category("", "jason"), category("", "lucia")};
float g_score[2] = {};
int g_condition[2] = {}, g_karmaSaves = 0;
bool g_karmaOn = false;
ULONGLONG g_karmaUntil = 0;
float scoreOf(int i) { return vh::invoke<float>(0xDBC5FD94E329B1B7ull, kWhose[i]); }
int conditionOf(int i) { return vh::invoke<int>(0x8E7E5529D775CC9Full, kWhose[i]); }
// The game's own way to leave crimes out of the score, so nothing is taken and no notice comes: 0xCB97AF87361838B0(kinds)
// blocks those kinds of actions, 0xC0A47B91D6754971(kinds) lets them count again (bits, at +0x178 of its score manager).
// The story may have blocked some itself: what was blocked before is read first and left as it was. Not readable: no block.
constexpr uint64_t kBlockRva = 0x028535D0, kUnblockRva = 0x028535F0, kScoresAt = 0x0A94B7A8;
const uint8_t kBlockSig[] = {0x48, 0x8B, 0x05, 0xD1, 0x81, 0x0F, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x06, 0x09, 0x88, 0x78, 0x01, 0x00, 0x00, 0xC3};
const uint8_t kUnblockSig[] = {0x48, 0x8B, 0x05, 0xB1, 0x81, 0x0F, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x08, 0xF7, 0xD1, 0x21, 0x88, 0x78, 0x01, 0x00, 0x00, 0xC3};
constexpr uint64_t kBlock = 0xCB97AF87361838B0ull, kUnblock = 0xC0A47B91D6754971ull;
bool g_blocking = false;
uint32_t g_blockedBefore = 0;
bool blockedNow(uint32_t* kinds) {
    uint64_t scores = 0;
    if (!usable() || !same(kBlockRva, kBlockSig, sizeof kBlockSig) || !same(kUnblockRva, kUnblockSig, sizeof kUnblockSig) ||
        !readable(g_base + kScoresAt, 8)) return false;
    memcpy(&scores, reinterpret_cast<const void*>(g_base + kScoresAt), 8);
    if (!readable(scores + 0x178, 4)) return false;
    memcpy(kinds, reinterpret_cast<const void*>(scores + 0x178), 4);
    return true;
}
void blockCrimes() {
    uint32_t kinds = 0;
    if (g_blocking || !blockedNow(&kinds)) return;
    g_blockedBefore = kinds;
    vh::invoke<void>(kBlock, int(~kinds));
    g_blocking = blockedNow(&kinds) && kinds == 0xFFFFFFFFu;
    logf("outbreak: crimes %s (blocked before: %08X)", g_blocking ? "don't count now" : "can't be blocked, the score is put back instead", g_blockedBefore);
    if (!g_blocking) vh::invoke<void>(kUnblock, int(~g_blockedBefore));
}
void unblockCrimes() {
    if (!g_blocking) return;
    g_blocking = false;
    vh::invoke<void>(kUnblock, int(~g_blockedBefore));
    uint32_t kinds = 0;
    if (blockedNow(&kinds)) logf("outbreak: crimes count again (blocked: %08X, before: %08X)", kinds, g_blockedBefore);
}
void noteKarma() {
    g_karmaSaves = 0;
    g_karmaOn = g_keepKarma;
    for (int i = 0; i < 2; ++i) {
        g_score[i] = scoreOf(i);
        g_condition[i] = conditionOf(i);
        // -100 to 0 is what the game is known to use: anything else means this isn't the score, so hands off.
        if (!std::isfinite(g_score[i]) || std::fabs(g_score[i]) > 101.f) g_karmaOn = false;
    }
    logf("outbreak: criminal profile noted (%.1f, %.1f)%s", g_score[0], g_score[1], g_karmaOn ? "" : ", not kept");
    if (g_karmaOn) blockCrimes();
}
void letGoKarma() {
    unblockCrimes();
    g_karmaOn = false;
}
// A save was loaded: its own score and its own rules count, so nothing of the old one is written.
void forgetKarma() {
    uint32_t kinds = 0;
    if (g_blocking && blockedNow(&kinds) && kinds == 0xFFFFFFFFu) vh::invoke<void>(kUnblock, int(~g_blockedBefore));  // still ours
    g_blocking = g_karmaOn = false;
    g_karmaUntil = 0;
}
void keepKarma() {
    if (!g_karmaOn) return;
    uint32_t kinds = 0;
    if (g_blocking && blockedNow(&kinds) && kinds != 0xFFFFFFFFu) {  // the game let some count again: a save was loaded, or the story wants them
        g_blocking = false;
        logf("outbreak: the game changed what counts (%08X): noted anew", kinds);
        noteKarma();
        return;
    }
    for (int i = 0; i < 2; ++i) {
        const float s = scoreOf(i);
        if (!std::isfinite(s)) continue;
        if (s > g_score[i]) g_score[i] = s;  // something good you did meanwhile counts
        else if (s < g_score[i] - 0.01f) {
            vh::invoke<void>(0x4FA3A918D3A62600ull, kWhose[i], g_score[i]);
            if (++g_karmaSaves <= 5) logf("outbreak: criminal profile fell to %.1f, put back to %.1f", s, g_score[i]);
        }
        if (conditionOf(i) > g_condition[i]) vh::invoke<void>(0xB99BA0E3611EFFBBull, kWhose[i], g_condition[i]);
    }
}

// ---- Where --------------------------------------------------------------------------------------------------------------
float flat(const Vector3& a, const Vector3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
float length(const Vector3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
// The highest thing at this spot: a roof, or the street.
bool topOf(float x, float y, float* z) {
    alignas(16) float got[4] = {}, n[4] = {};
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec(x, y, 1000.f), reinterpret_cast<Any>(got), reinterpret_cast<Any>(n)) || !std::isfinite(got[0])) return false;
    *z = got[0];
    return true;
}
// Far enough from you, from your cars and from whatever a mission put there?
bool clearOf(const Vector3& v, const Vector3& c, float you) {
    if (flat(v, c) < you || nearStory(v, you * 0.7f)) return false;
    return std::none_of(g_yours.begin(), g_yours.end(), [&](const Vehicle& y) { return exists(y) && flat(at(y), v) < 18.f; });
}
void explode(Vector3 v) {
    FIRE::ADD_EXPLOSION(v, 5, 1.5f, TRUE, FALSE, 0.6f);  // a tank's shell, if the types are GTA V's. Nobody's: not held against you
    v.z += 0.2f;
    if (g_fires.size() >= 40) return;
    FIRE::START_SCRIPT_FIRE(v, 25.f, Any(0), 1.5f, 0);
    g_fires.push_back({v, GetTickCount64()});
}

// ---- Burning buildings --------------------------------------------------------------------------------------------------
// Walks outward until the ground jumps up: that is a wall. Fire along the edge of the roof, and at its foot.
void findBuilding(const Vector3& c, ULONGLONG now) {
    const float t = float(rnd(628)) / 100.f, dx = std::cos(t), dy = std::sin(t);
    float was = 0;
    if (!topOf(c.x + dx * 14.f, c.y + dy * 14.f, &was)) return;
    for (float d = 18.f; d < 95.f; d += 4.f) {
        float z = 0;
        if (!topOf(c.x + dx * d, c.y + dy * d, &z)) return;
        if (z - was < 4.5f || z - c.z > 90.f) { was = z; continue; }
        Blaze b = {};
        const Vector3 edge = vec(c.x + dx * (d + 1.f), c.y + dy * (d + 1.f), z);
        if (!clearOf(edge, c, 20.f)) return;
        for (const Blaze& o : g_blazes) if (flat(o.at[0], edge) < 25.f) return;
        b.at[b.n++] = edge;
        for (float side : {-6.f, 6.f}) {
            float s = 0;
            if (topOf(edge.x - dy * side, edge.y + dx * side, &s) && std::fabs(s - z) < 2.f) b.at[b.n++] = vec(edge.x - dy * side, edge.y + dx * side, s);
        }
        const Vector3 foot = vec(c.x + dx * (d - 4.5f), c.y + dy * (d - 4.5f), was);
        if (clearOf(foot, c, 16.f)) b.at[b.n++] = foot;
        float lo = d - 4.f, hi = d;  // where exactly the wall is
        for (int k = 0; k < 4; ++k) {
            const float mid = (lo + hi) / 2.f;
            float m = 0;
            if (topOf(c.x + dx * mid, c.y + dy * mid, &m) && m - was > (z - was) * 0.7f) hi = mid;
            else lo = mid;
        }
        b.next = now;
        b.tag = ++g_tag;
        g_blazes.push_back(b);
        dressBlaze(c, dx, dy, hi, was, z, b.tag);
        logf("outbreak: building %zu on fire, %.0f m away, roof %.0f m up", g_blazes.size(), d, z - was);
        return;
    }
}
void feedBlazes(const Vector3& c, ULONGLONG now) {
    for (size_t i = 0; i < g_blazes.size(); ++i) {
        Blaze& b = g_blazes[i];
        if (flat(b.at[0], c) > 340.f) {
            for (int k = 0; k < b.n; ++k) FIRE::STOP_FIRE_IN_RANGE(b.at[k], 10.f);
            dropFx(b.tag);
            g_blazes.erase(g_blazes.begin() + i);
            return;
        }
        if (now < b.next || flat(b.at[0], c) > 160.f) continue;  // further off the smoke and flames of collapse.h are enough
        b.next = now + 6000;  // a fire in the open dies after a while: keep it going
        for (int k = 0; k < b.n; ++k)
            if (flat(b.at[k], c) > 15.f && FIRE::GET_NUMBER_OF_FIRES_IN_RANGE(b.at[k], 4.f) <= 0) FIRE::START_SCRIPT_FIRE(b.at[k], 25.f, Any(0), 2.5f, 0);
        return;  // one building a time
    }
}

// ---- Aircraft -----------------------------------------------------------------------------------------------------------
void orderAir(int kind, const Vector3& from, const Vector3& dir, const Vector3& aim) {
    Order o = {};
    o.key = kind == 3 ? kLinerKeys[rnd(2)] : kind == 2 ? kJetKey : kHeliKeys[rnd(g_stage >= 4 ? 3 : 2)];
    o.at = from;
    o.heading = std::atan2(-dir.x, dir.y);  // radians, this game's unit
    o.air = kind;
    o.dir = dir;
    o.aim = aim;
    g_orders.push_back(o);
}
size_t flying(int kind) {
    size_t n = 0;
    for (const Flight& f : g_flights) n += f.kind == kind;
    for (const Order& o : g_orders) n += o.air == kind;
    return n;
}
void bringHeli(const Vector3& c) {
    const float t = float(rnd(628)) / 100.f;
    Vector3 from = vec(c.x + 190.f * std::cos(t), c.y + 190.f * std::sin(t), c.z + 75.f);
    float z = 0;
    if (topOf(from.x, from.y, &z)) from.z = std::max(from.z, z + 40.f);
    orderAir(1, from, vec(-std::cos(t), -std::sin(t), 0), from);
}
// An airliner, low over the roofs and going down somewhere in the city. You see it come; it never lands on you.
void bringLiner(const Vector3& c) {
    for (int tries = 0; tries < 10; ++tries) {
        const float t = float(rnd(628)) / 100.f, r = 170.f + float(rnd(110));
        Vector3 aim = vec(c.x + r * std::cos(t), c.y + r * std::sin(t), c.z);
        if (!clearOf(aim, c, 130.f)) continue;
        topOf(aim.x, aim.y, &aim.z);
        const float s = rnd(2) ? 1.f : -1.f, nx = std::cos(t), ny = std::sin(t);  // across your view
        const Vector3 dir = vec(-ny * s, nx * s, 0);
        orderAir(3, vec(aim.x - dir.x * 520.f, aim.y - dir.y * 520.f, aim.z + 165.f), dir, aim);
        logf("outbreak: an airliner is coming down, %.0f m from you", r);
        return;
    }
}
// A bomb run: over something 60 to 140 m from you, where the dead are if possible.
bool bringJets(const Vector3& c) {
    for (int tries = 0; tries < 10; ++tries) {
        const float t = float(rnd(628)) / 100.f, r = 65.f + float(rnd(65));
        Vector3 aim = vec(c.x + r * std::cos(t), c.y + r * std::sin(t), c.z);
        if (!g_zombies.empty() && rnd(3)) aim = g_zombies[size_t(rnd(int(g_zombies.size())))].at;
        const float d = flat(aim, c);
        if (d < 60.f || d > 140.f || !clearOf(aim, c, 60.f)) continue;
        // Across your view rather than over your head, so no bomb of the row comes near you.
        const float nx = (aim.x - c.x) / d, ny = (aim.y - c.y) / d, s = rnd(2) ? 1.f : -1.f;
        const Vector3 dir = vec(-ny * s, nx * s, 0);
        const int count = g_stage >= 4 ? 2 : 1;
        for (int i = 0; i < count; ++i) {
            const float out = 28.f * float(i), back = 480.f + 50.f * float(i);
            const Vector3 a = vec(aim.x + nx * out, aim.y + ny * out, aim.z);
            orderAir(2, vec(a.x - dir.x * back, a.y - dir.y * back, c.z + 115.f + 12.f * float(i)), dir, a);
        }
        logf("outbreak: %d jet%s called in, %.0f m from you", count, count > 1 ? "s" : "", d);
        return true;
    }
    return false;
}
void takeOff(const Order& o, const Vehicle& v, const Ped& pilot, ULONGLONG now) {
    Flight f = {};
    f.v = v;
    f.pilot = pilot;
    f.kind = o.air;
    f.pos = f.from = o.at;
    f.dir = o.dir;
    f.aim = o.aim;
    f.speed = o.air == 3 ? 80.f : 115.f;
    f.head = o.heading;
    f.angle = std::atan2(-o.dir.y, -o.dir.x);
    f.high = o.at.z;
    f.born = now + (o.air == 1 ? 4000 : 0);  // a helicopter hangs there, far off, until its rotor is going
    f.fromAt = f.born;
    g_flights.push_back(f);
}
void shotDown(Flight& f) {
    if (exists(f.v)) {
        ENTITY::FREEZE_ENTITY_POSITION(f.v, FALSE);
        ENTITY::SET_ENTITY_HAS_GRAVITY(f.v, TRUE);
        g_wrecks.push_back(f.v);
    }
    if (exists(f.pilot)) g_bodies.push_back(f.pilot);
    f.gone = true;
    logf("outbreak: a %s comes down", airName(f.kind));
}
void sendAway(Flight& f) {
    removeEntity(f.pilot);
    if (!removeEntity(f.v, true)) g_wrecks.push_back(f.v);
    f.gone = true;
}
Vector3 jetWay(Flight& f, const Vector3& p, ULONGLONG now) {
    const float along = (p.x - f.aim.x) * f.dir.x + (p.y - f.aim.y) * f.dir.y;
    const int row = g_stage >= 4 ? 6 : 4;
    while (g_bombs && f.bombs < row && along > -70.f + 14.f * float(f.bombs)) {  // each lands a second or so later
        const float s = (float(f.bombs) - float(row - 1) / 2.f) * 14.f;
        g_falling.push_back({vec(f.aim.x + f.dir.x * s, f.aim.y + f.dir.y * s, f.aim.z), now + 1100, 45.f});
        ++f.bombs;
    }
    if (along > 600.f || now - f.born > 20000) sendAway(f);
    return vec(f.dir.x * f.speed, f.dir.y * f.speed, 0);
}
Vector3 heliWay(Flight& f, int n, const Vector3& p, const Vector3& c, ULONGLONG now, float dt) {
    f.angle += 0.16f * dt;
    if (f.angle > 6.2832f) f.angle -= 6.2832f;
    const float r = 55.f + 22.f * float(n);
    const Vector3 to = vec(c.x + r * std::cos(f.angle), c.y + r * std::sin(f.angle), 0);
    if (now >= f.probe) {  // over the roofs, whatever is there
        f.probe = now + 400;
        f.high = c.z + 42.f + 12.f * float(n);
        const float l = std::max(1.f, flat(to, p));
        float z = 0;
        for (float k = 0; k <= 60.f; k += 10.f)
            if (topOf(p.x + (to.x - p.x) / l * k, p.y + (to.y - p.y) / l * k, &z)) f.high = std::max(f.high, z + 20.f);
    }
    Vector3 go = vec((to.x - p.x) * 0.7f, (to.y - p.y) * 0.7f, std::max(-8.f, std::min(16.f, f.high - p.z)));
    const float l = std::max(0.1f, std::sqrt(go.x * go.x + go.y * go.y));
    const float pace = std::min(l, 25.f) * std::max(0.f, std::min(1.f, (p.z - (f.high - 16.f)) / 10.f));  // up first, then across
    go.x *= pace / l;
    go.y *= pace / l;
    // The nose along its way, turning no faster than it could.
    float turn = std::atan2(-go.x, go.y) - f.head;
    while (turn > 3.1416f) turn -= 6.2832f;
    while (turn < -3.1416f) turn += 6.2832f;
    f.head += std::max(-1.1f * dt, std::min(1.1f * dt, turn));
    if (flat(p, c) > 420.f) sendAway(f);  // you left
    if (f.gone || now < f.shot || now < f.born + 4000) return go;
    // Bursts at the dead, never near you.
    f.shot = now + (++f.burst % 12 ? 90 : 2500);
    if (g_zombies.size() < least() / 2) return go;  // they mustn't win
    for (int i = 0; i < 5; ++i) {
        const Zombie& q = g_zombies[size_t(rnd(int(g_zombies.size())))];
        if (!exists(q.p) || flat(q.at, c) < 14.f || flat(q.at, p) > 80.f || nearStory(q.at, 8.f)) continue;
        const Vector3 t = at(q.p);
        const float k = 4.f / std::max(4.f, dist(t, p));
        const Vector3 muzzle = vec(p.x + (t.x - p.x) * k, p.y + (t.y - p.y) * k, p.z + (t.z - p.z) * k);
        const Vector3 hit = vec(t.x + float(rnd(40) - 20) / 10.f, t.y + float(rnd(40) - 20) / 10.f, t.z);
        if (std::any_of(g_safe.begin(), g_safe.end(), [&](const Vector3& s) { return dist(s, hit) < 6.f; })) continue;
        MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(muzzle, hit, 30, FALSE, kGun, f.pilot, TRUE, -1.f, FALSE);
        break;
    }
    return go;
}
Vector3 linerWay(Flight& f, const Vector3& p, const Vector3& c, ULONGLONG now) {
    float z = 0;
    const bool low = topOf(p.x, p.y, &z) && p.z < z + 7.f && now - f.born > 1500;
    if (low || dist(p, f.aim) < 18.f || now - f.born > 25000) {
        if (clearOf(p, c, 75.f)) {
            ENTITY::SET_ENTITY_HAS_GRAVITY(f.v, TRUE);
            VEHICLE::EXPLODE_VEHICLE(f.v, TRUE, FALSE, Entity{});
            crashed(vec(p.x, p.y, low ? z : f.aim.z));
            g_wrecks.push_back(f.v);
            f.gone = true;
        } else sendAway(f);  // you drove under it: then not
        return vec(0, 0, 0);
    }
    const Vector3 to = vec(f.aim.x - p.x, f.aim.y - p.y, f.aim.z - p.z);
    const float l = std::max(1.f, length(to));
    ENTITY::SET_ENTITY_ROTATION(f.v, vec(std::asin(std::max(-1.f, std::min(1.f, to.z / l))), 0.22f, f.head), 2, TRUE);  // nose down, one wing low
    return vec(to.x / l * f.speed, to.y / l * f.speed, to.z / l * f.speed);
}
void fly(const Vector3& c, ULONGLONG now, float dt) {
    int n = 0;
    for (Flight& f : g_flights) {
        if (!exists(f.v)) { removeEntity(f.pilot); f.gone = true; continue; }
        if (f.kind == 1) ++n;
        if (now < f.born) continue;
        if (f.kind != 3 && (ENTITY::IS_ENTITY_DEAD(f.v) || !exists(f.pilot) || down(f.pilot))) { shotDown(f); continue; }
        const Vector3 p = at(f.v);
        const Vector3 go = f.kind == 3 ? linerWay(f, p, c, now) : f.kind == 2 ? jetWay(f, p, now) : heliWay(f, n - 1, p, c, now, dt);
        if (f.gone) continue;
        if (f.from.x == f.pos.x && f.from.y == f.pos.y && !f.warp && f.fromAt == f.born) {  // off it goes
            ENTITY::FREEZE_ENTITY_POSITION(f.v, FALSE);
            ENTITY::SET_ENTITY_HAS_GRAVITY(f.v, FALSE);
            f.fromAt = now + 1;
            f.from = p;
        }
        if (f.kind != 3) ENTITY::SET_ENTITY_HEADING(f.v, f.head);
        if (f.warp) {
            f.pos = vec(f.pos.x + go.x * dt, f.pos.y + go.y * dt, f.pos.z + go.z * dt);
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(f.v, f.pos, TRUE, TRUE, TRUE, -1.f);
            continue;
        }
        ENTITY::SET_ENTITY_VELOCITY(f.v, go);
        if (now < f.fromAt + 1500) continue;
        const float did = dist(p, f.from);  // does it go at all?
        if (length(go) > 8.f && did < length(go) * 0.3f) {
            f.warp = true;
            f.pos = p;
            logf("outbreak: a %s doesn't move by its speed (%.1f m), so it is placed", airName(f.kind), did);
        }
        f.from = p;
        f.fromAt = now;
    }
    g_flights.erase(std::remove_if(g_flights.begin(), g_flights.end(), [](const Flight& f) { return f.gone; }), g_flights.end());
    for (size_t i = 0; i < g_falling.size(); ++i) {
        if (now < g_falling[i].when) continue;
        Vector3 v = g_falling[i].at;
        const float you = g_falling[i].you;
        g_falling.erase(g_falling.begin() + i);
        if (clearOf(v, c, you)) {  // else you drove into it meanwhile
            topOf(v.x, v.y, &v.z);
            explode(v);
        }
        return;
    }
}
void clearAir() {
    for (Flight& f : g_flights) if (!f.gone) sendAway(f);
    g_flights.clear();
    g_falling.clear();
    g_orders.erase(std::remove_if(g_orders.begin(), g_orders.end(), [](const Order& o) { return o.air != 0; }), g_orders.end());
}
void war(const Vector3& c, bool arriving, ULONGLONG now) {
    static ULONGLONG nextHeli = 0, nextJet = 0, nextBoom = 0, nextLiner = 0;
    War w = kWar[g_stage];
    if (g_heat >= 3 && g_stage < 5) w.helis = std::max(w.helis, g_heat - 2);  // three stars: one is up, whatever the stage
    static uint32_t of = 0;
    if (of != g_run) { of = g_run; nextLiner = 0; }
    feedBlazes(c, now);
    int near_ = 0;
    for (const Blaze& b : g_blazes) near_ += flat(b.at[0], c) < 150.f;
    if (near_ < w.blazes && g_blazes.size() < 16)
        for (int i = 0; i < (arriving ? 3 : 1); ++i) findBuilding(c, now);
    if (g_air && int(flying(1)) < w.helis && now >= nextHeli) {
        nextHeli = now + 14000;
        bringHeli(c);
    }
    if (g_air && w.jets && !flying(2) && now >= nextJet) nextJet = bringJets(c) ? now + (w.jets > 1 ? 22000 : 50000) + rnd(12000) : now + 3000;
    if (g_air && g_bombs && w.liners) {
        if (!nextLiner) nextLiner = now + 30000;
        if (now >= nextLiner && !flying(3)) {
            nextLiner = now + ULONGLONG(w.liners) * 1000 + rnd(w.liners * 400);
            bringLiner(c);
        }
    }
    for (Flight& f : g_flights)  // fewer are still up there later on
        if (f.kind == 1 && !f.gone && int(flying(1)) > w.helis) { sendAway(f); break; }
    if (w.booms && g_bombs && now >= nextBoom) {  // the rest of the city isn't doing well either
        nextBoom = now + w.booms * 1000 + rnd(w.booms * 700);
        const float t = float(rnd(628)) / 100.f, r = 110.f + float(rnd(90));
        Vector3 v = vec(c.x + r * std::cos(t), c.y + r * std::sin(t), c.z);
        if (clearOf(v, c, 90.f) && topOf(v.x, v.y, &v.z)) explode(v);
    }
    g_wrecks.erase(std::remove_if(g_wrecks.begin(), g_wrecks.end(), [&](const Vehicle& v) { return !exists(v) || (dist(at(v), c) > 250.f && removeEntity(v, true)); }), g_wrecks.end());
}
