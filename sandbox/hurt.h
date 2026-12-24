// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Damage, shots and paint for everybody. Included by peers.h after carry.h.
//
// What a friend made, or a friend, is only a copy here, so a hit on it counts where the real one is: the copy is made tough, what you take off it is measured and
// said to its owner, whose game hurts the real one. Only what YOU did counts, or everything would be hurt twice. How the real one is, comes back with the rest
// (dead people, smoke, flat tyres, wrecks). A friend can only be hurt if they ticked "Friends Can Hurt Me".
// Cars have no colours to set in this game: paint is an item in a slot. The natives for it are from Kerosene's vehcustom.cpp (Marek-Codex, letilav0/VISE; MIT).
constexpr uint16_t kMayHurt = 2048;  // in State::flags
constexpr int kTough = 5000;
constexpr uint8_t kPlayer = 255;     // in place of a slot: the friend themself
constexpr uint32_t kPaints[4] = {0xFDB508CBu, 0x96853611u, 0x5A3D8325u, 0x32A87BF6u};
struct Hurt { uint32_t id; uint8_t who, slot, life, tyres; uint16_t body, engine; int left; ULONGLONG next; };
std::vector<Hurt> g_hurts;
uint32_t g_hurtHeard[net::kSlots][64] = {}, g_hurtAt[net::kSlots] = {};
struct { int much = 0; ULONGLONG since = 0; } g_hurtFrom[net::kSlots];
struct { Entity e; } g_toughOne[net::kSlots];                               // puppets that can be hurt here
struct Painted { uint32_t is[4] = {}; uint8_t life = 0; ULONGLONG next = 0, again = 0; } g_painted[kShared];
struct Coat { uint32_t is[4] = {}; uint8_t life = 0; bool has = false; int tries = 0; ULONGLONG next = 0; Entity on; } g_coats[net::kSlots][kShared];
void forgetCoats(int who) { for (Coat& c : g_coats[who]) c = Coat{}; }  // somebody new there counts their things from the start

void forget(int i);  // peers.h
bool isDown();       // life.h
int lifeBlow(int much);
bool raceKeeps();    // races.h
bool raceCarKept(const Entity& e);
void blowFrom(int who);
void hurtThem(int who, uint8_t slot, uint8_t life, int body, int engine, uint8_t tyres) {
    if (g_hurts.size() >= 60) return;
    static uint32_t id = uint32_t(GetTickCount64());
    g_hurts.push_back({++id, uint8_t(who), slot, life, tyres, uint16_t(std::min(body, kTough)), uint16_t(std::min(engine, kTough)), 3, 0});
}
bool byMe(const Entity& e) {  // what hurt it last: you, or what you drive
    const Entity car = drivenCar();
    return ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(e, me(), TRUE, TRUE) || (car.valid() && exists(car) && ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(e, car, TRUE, TRUE));
}
std::unordered_map<uint64_t, int> g_toughHas;  // what a copy really got: the game may give less than it is asked for (the player got 200 of 5000)
void makeTough(const Entity& e) {  // a person: the game keeps a list of which script thread made it invincible, and ours can change (menu.h guardMe), so the flag itself as well
    ENTITY::SET_ENTITY_INVINCIBLE(e, FALSE);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(e, TRUE);
    ENTITY::SET_ENTITY_MAX_HEALTH(e, kTough);
    ENTITY::SET_ENTITY_HEALTH(e, kTough, Ped{}, FALSE, FALSE);
    if (g_toughHas.size() > 400) g_toughHas.clear();
    g_toughHas.erase(e.a);
}
int toughOf(const Entity& e) {
    const auto it = g_toughHas.find(e.a);
    if (it != g_toughHas.end()) return it->second;
    const int h = std::max(1, std::min(kTough, ENTITY::GET_ENTITY_MAX_HEALTH(e, FALSE)));
    static int said = 0;
    if (said++ < 4) logf("hurt: a copy of somebody has %d health here (asked for %d)", h, kTough);
    return g_toughHas[e.a] = h;
}
int takenOff(const Entity& e) {  // what you took off somebody since the last look; whole again
    const bool dead = PED::IS_PED_DEAD_OR_DYING(e, TRUE) != FALSE;
    const int h = ENTITY::GET_ENTITY_HEALTH(e);
    const int full = toughOf(e);
    if (h >= full && !dead) return 0;
    const bool mine_ = byMe(e);
    ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(e);
    if (!dead) ENTITY::SET_ENTITY_HEALTH(e, full, Ped{}, FALSE, FALSE);
    return mine_ ? dead ? full : full - h : 0;
}
uint8_t flatTyres(const Entity& e) {
    uint8_t m = 0;
    for (int i = 0; i < 8; ++i) if (VEHICLE::IS_VEHICLE_TYRE_BURST(e, i, FALSE)) m = uint8_t(m | 1 << i);
    return m;
}
// A car's body health. SixM saw it live in this game: it is 0 to 1 (the old games: 0 to 1000), it reads back as 0.2 + 0.8 of what is set, and every set
// keeps a record of ~6 KB in the game for good: set every check, it ran out of memory. So a copy is only set after a real dent, at most every 2 s.
struct Hull { float top = -1, unit = 1; ULONGLONG at = 0; bool owed = false; int owe = 0; };  // top: what it read after the last dent or set; owe: a friend's dents on your own car, in thousandths, still to take off
std::unordered_map<uint64_t, Hull> g_hulls;
int g_hullSets = 0;
float hullUnit(float b) { return b <= 1.5f ? 1.f : 1000.f; }  // read when it is whole: which of the two this game is (not seen here yet)
void setHull(const Entity& car, float to, float unit) {  // so that it reads `to`
    VEHICLE::SET_VEHICLE_BODY_HEALTH(car, unit == 1 ? within((to - .2f) / .8f, 0, 1) : to);
    if (++g_hullSets <= 3 || g_hullSets % 100 == 0) logf("hurt: car body health set %d times so far (each keeps ~6 KB in the game)", g_hullSets);
}
void takeHull(const Entity& car, Hull& h, ULONGLONG t) {  // your own car: all the dents that came in 2 s, in one set
    if (!h.owe || t - h.at < 2000 || !exists(car) || ENTITY::IS_ENTITY_DEAD(car)) return;
    const float b = VEHICLE::GET_VEHICLE_BODY_HEALTH(car), u = hullUnit(b);
    if (std::isfinite(b)) setHull(car, std::max(0.f, b - h.owe * u / 1000), u);
    h.owe = 0, h.at = t;
}
void hullWhole(const Entity& car) {  // tools.h repair(): full on the scale this game uses, and the next dent counts from there
    const auto i = g_hulls.find(car.a);
    const float b = VEHICLE::GET_VEHICLE_BODY_HEALTH(car), u = i != g_hulls.end() && i->second.top >= 0 ? i->second.unit : std::isfinite(b) ? hullUnit(b) : 1.f;  // just fixed: whole
    setHull(car, u, u);
    if (i != g_hulls.end()) i->second.top = VEHICLE::GET_VEHICLE_BODY_HEALTH(car), i->second.owed = false, i->second.owe = 0;
}
void hurtCar(int who, int slot, Copy& c, ULONGLONG t) {
    if (!c.tough) {
        c.tough = true;
        ENTITY::SET_ENTITY_INVINCIBLE(c.e, FALSE);
        if (g_hulls.size() > 400) g_hulls.clear();
        g_hulls[c.e.a] = Hull{};
    }
    if (c.wreck) {  // there it blew up
        if (!c.blown) c.blown = true, spareMe(ENTITY::GET_ENTITY_COORDS(c.e, FALSE), t), VEHICLE::EXPLODE_VEHICLE(c.e, TRUE, FALSE, Entity{});
        return;
    }
    if (ENTITY::IS_ENTITY_DEAD(c.e)) {  // only here
        if (!c.deadAt) {
            c.deadAt = t;
            if (byMe(c.e)) hurtThem(who, uint8_t(slot), c.life, kTough, kTough, 0);
        } else if (t - c.deadAt > 2500) {  // it stands whole at the owner's: a new one
            dropCopy(c);  // you get out first, or the wreck would stay
            c.died = t - c.diedAt < 60000 ? std::min(c.died + 1, 5) : 1;
            c.diedAt = t;
            if (c.died > 1) c.again = t + 4000ull * c.died * c.died;  // again and again: something is wrong with the place, so not a wreck every three seconds
            if (c.died == 3) logf("hurt: a copy of a vehicle breaks again and again where it stands");
        }
        return;
    }
    const float is = c.engine, engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(c.e), body = VEHICLE::GET_VEHICLE_BODY_HEALTH(c.e);
    const uint8_t flat = flatTyres(c.e), news = uint8_t(flat & ~c.flat);
    Hull& h = g_hulls[c.e.a];
    if (std::isfinite(body) && (h.top < 0 || body > h.top)) h.unit = h.top < 0 ? hullUnit(body) : h.unit, h.top = body;
    const float dent = h.top - body;
    if (std::isfinite(engine + body) && (engine < is - 1 || dent > .01f * h.unit || (news && t - c.flatAt > 2500))) {
        if (byMe(c.e)) hurtThem(who, uint8_t(slot), c.life, int(std::max(0.f, dent) * 1000 / h.unit), int(std::max(0.f, is - engine)), news);
        ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(c.e);
        if (dent > .01f * h.unit) h.owed = true;
        h.top = body;
        if (news) c.flatAt = t;
    }
    if (h.owed && t - h.at >= 2000) {  // whole again here: the dent counts at the owner's
        setHull(c.e, h.unit, h.unit);
        h.at = t, h.owed = false;
        h.top = VEHICLE::GET_VEHICLE_BODY_HEALTH(c.e);
    }
    if (std::fabs(engine - is) > 1) VEHICLE::SET_VEHICLE_ENGINE_HEALTH(c.e, is);
    for (int i = 0; i < 8; ++i) {
        const bool want = (c.flat >> i & 1) != 0, now = (flat >> i & 1) != 0;
        if (want && !now) VEHICLE::SET_VEHICLE_TYRE_BURST(c.e, i, TRUE, 1000.f);
        if (!want && now && t - c.flatAt > 2500) VEHICLE::SET_VEHICLE_TYRE_FIXED(c.e, i);
    }
}
void hurtCopies(ULONGLONG t) {
    for (Own& o : g_own)
        if (o.in && o.kind == CAR)
            if (auto i = g_hulls.find(o.e.a); i != g_hulls.end() && i->second.owe) takeHull(o.e, i->second, t);
    for (int w = 0; w < net::kSlots; ++w) {
        if (!g_net.peers[w].in) continue;
        for (int i = 0; i < kShared; ++i) {
            Copy& c = g_copies[w][i];
            if (!c.e.valid() || c.kind == PROP || c.busy || !exists(c.e)) continue;
            if (c.kind == CAR) { hurtCar(w, i, c, t); continue; }
            if (c.p.flags & P_DEAD) continue;
            if (!c.tough) { c.tough = true; makeTough(c.e); continue; }
            if (const int n = takenOff(c.e)) hurtThem(w, uint8_t(i), c.life, n, 0, 0);
            if (!PED::IS_PED_DEAD_OR_DYING(c.e, TRUE)) c.deadAt = 0;
            else if (!c.deadAt) c.deadAt = t;
            else if (t - c.deadAt > 2500) {  // alive at the owner's: a new one
                dropCopy(c);
            }
        }
        // The friend themself
        Puppet& q = g_puppets[w];
        if (!exists(q.e) || g_double) continue;
        const bool may = (g_net.peers[w].state.flags & kMayHurt) && !(g_net.peers[w].state.flags & (net::DEAD | net::FLYING)) && !carryBusy(w) && !q.unseen;
        if (!may) {
            if (g_toughOne[w].e == q.e) ENTITY::SET_ENTITY_CAN_BE_DAMAGED(q.e, FALSE), g_toughOne[w].e = Entity{};
            continue;
        }
        if (!(g_toughOne[w].e == q.e)) { g_toughOne[w].e = q.e; makeTough(q.e); continue; }
        if (const int n = takenOff(q.e)) hurtThem(w, kPlayer, 0, n, 0, 0);
        if (PED::IS_PED_DEAD_OR_DYING(q.e, TRUE)) forget(w);  // only their own game says when they die: made anew
    }
}
bool hearHurt(int from, net::In in, ULONGLONG t) {
    const uint32_t id = in.get<uint32_t>();
    const uint8_t who = in.get<uint8_t>(), slot = in.get<uint8_t>(), life = in.get<uint8_t>(), tyres = in.get<uint8_t>();
    const int body = in.get<uint16_t>(), engine = in.get<uint16_t>();
    if (!in.ok || body > kTough || engine > kTough) return false;
    if (who != g_net.slot() || g_double || std::find(std::begin(g_hurtHeard[from]), std::end(g_hurtHeard[from]), id) != std::end(g_hurtHeard[from])) return true;
    g_hurtHeard[from][g_hurtAt[from]++ % 64] = id;
    auto& f = g_hurtFrom[from];  // no game deals this many blows
    if (t - f.since > 1000) f.since = t, f.much = 0;
    if (++f.much > 40) return true;
    const Entity by = exists(g_puppets[from].e) ? g_puppets[from].e : Entity{};
    if (slot == kPlayer) {
        const Ped p = me();
        Vector3 fly;
        if (!g_mayHurt || raceKeeps() || isDown() || notYourself() || flying(&fly) || g_carried.by >= 0 || g_carried.soft.valid() || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || !ENTITY::GET_ENTITY_CAN_BE_DAMAGED(p)) return true;
        blowFrom(from);
        PED::APPLY_DAMAGE_TO_PED(p, lifeBlow(std::min(body, 400)), 0, by, FALSE, kFist);
        if (PED::IS_PED_DEAD_OR_DYING(p, TRUE) || ENTITY::GET_ENTITY_HEALTH(p) <= 0) notify((nameOf(from) + " got you").c_str());
        return true;
    }
    if (slot >= kShared) return false;
    Own& o = g_own[slot];
    if (!o.in || o.life != life || !exists(o.e) || o.kind == PROP) return true;
    if (o.kind == PERSON) {
        if (!PED::IS_PED_DEAD_OR_DYING(o.e, TRUE)) PED::APPLY_DAMAGE_TO_PED(o.e, body, 0, by, FALSE, kFist);
        return true;
    }
    if (raceCarKept(o.e)) return true;  // no race car is broken by a friend
    if (!g_mayHurt && PED::IS_PED_IN_VEHICLE(me(), o.e, FALSE, FALSE, FALSE)) return true;  // nor what you sit in
    if (ENTITY::IS_ENTITY_DEAD(o.e)) return true;
    if (engine >= kTough) return spareMe(ENTITY::GET_ENTITY_COORDS(o.e, FALSE), t), VEHICLE::EXPLODE_VEHICLE(o.e, TRUE, FALSE, Entity{}), true;
    if (body) {  // body comes in thousandths
        Hull& h = g_hulls[o.e.a];
        h.owe = std::min(h.owe + body, 1000);
        takeHull(o.e, h, t);
    }
    if (engine) VEHICLE::SET_VEHICLE_ENGINE_HEALTH(o.e, VEHICLE::GET_VEHICLE_ENGINE_HEALTH(o.e) - engine);
    for (int i = 0; i < 8; ++i) if (tyres >> i & 1) VEHICLE::SET_VEHICLE_TYRE_BURST(o.e, i, TRUE, 1000.f);
    return true;
}
// ---- Shots: they are seen and heard, what they do is said above ----
bool plainGun(uint32_t w) {  // one that shoots bullets, off your own list
    const Item* const i = itemOf(WEAPONS, w);
    if (!i || !i->ok || hidden(*i) || w == kFlarePistol) return false;  // the flare pistol is in with the pistols: the bullet command makes nothing with it
    const std::string& c = g_tabs[WEAPONS].cats[size_t(i->cat)];
    return c == "Pistols" || c == "Revolvers" || c == "SMGs" || c == "Machine Guns" || c.find("Rifle") != std::string::npos || c.find("Shotgun") != std::string::npos || c.find("Sniper") != std::string::npos;
}
void tellShots(ULONGLONG t) {
    static ULONGLONG next = 0;
    if (t < next || g_gun != NO_GUN || notYourself() || !PED::IS_PED_SHOOTING(me()) || !plainGun(weaponNow())) return;
    next = t + 85;
    net::Out o;
    put3(o, aim(250.f).at);
    say(S_SHOT, o);
}
void mapShot(const Entity& who, const Vector3& from, const Vector3& to);  // mapmarks.h: a mark on a mounted map
bool hearShot(int from, net::In in, ULONGLONG t) {
    static ULONGLONG next[net::kSlots] = {};
    const Vector3 to = get3(in, 40000);
    if (!in.ok) return false;
    const Entity e = g_puppets[from].e;
    const uint32_t w = g_net.peers[from].state.weapon;
    if (t < next[from] || !exists(e) || g_puppets[from].unseen || !plainGun(w)) return true;
    next[from] = t + 50;
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE) + vec(0, 0, .45f);
    if (size(p - to) < 1.2f || size(p - g_view.eye) > 250) return true;
    MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(p + unit(to - p) * .9f, to, 0, TRUE, w, e, TRUE, -1.f, FALSE);
    mapShot(e, p, to);
    return true;
}
// ---- Paint ----
uint32_t paintIn(const Entity& e, uint32_t slot) {  // 1: the game won't say
    const uint32_t r = vh::invoke<uint32_t>(0x5F92584040AFFA8Bull, e, uint64_t(slot));
    return r == slot ? 1u : r;
}
bool isPaint(uint32_t item, uint32_t slot) {  // the game itself knows it as a colour, for that slot
    alignas(16) int32_t r[4] = {}, g[4] = {}, b[4] = {};
    return vh::invoke<BOOL>(0xCC9674C536710C5Cull, uint64_t(item), reinterpret_cast<Any>(r), reinterpret_cast<Any>(g), reinterpret_cast<Any>(b)) && vh::invoke<uint32_t>(0xAC7E989CA0303B7Aull, uint64_t(item)) == slot;
}
void paintIt(const Entity& e, uint32_t slot, uint32_t item) {
    const uint32_t now = paintIn(e, slot);
    if (now == item || now == 1u) return;
    if (now) vh::invoke<void>(0xBAF45734DD937C4Eull, e, uint64_t(now));
    vh::invoke<void>(0xF8D9720AB9633C40ull, e, uint64_t(item), uint64_t(0));
}
void tellPaint(ULONGLONG t) {
    static int from = 0;
    net::Out o;
    for (int n = 0, done = 0; n < kShared && done < 6; ++n) {  // a few each time: the next ones after that
        const int i = (from + n) % kShared;
        const Own& s = g_own[i];
        Painted& p = g_painted[i];
        if (!s.in || s.kind != CAR || (t < p.next && p.life == s.life) || !exists(s.e)) continue;
        ++done;
        if (done == 6) from = i + 1;
        p.next = t + 1500;
        uint32_t now[4];
        bool any = false;
        for (int k = 0; k < 4; ++k) now[k] = paintIn(s.e, kPaints[k]), now[k] = now[k] == 1u ? 0 : now[k], any |= now[k] != 0;
        const bool news = p.life != s.life || memcmp(now, p.is, sizeof now);
        if (news) memcpy(p.is, now, sizeof now), p.life = s.life, p.again = 0;
        if (!any || t < p.again) continue;
        p.again = t + (news ? 1400 : 9000);
        o.put(uint8_t(i)).put(s.life);
        for (const uint32_t x : now) o.put(x);
    }
    if (!o.b.empty()) say(S_PAINT, o);
}
bool hearPaint(int from, net::In in) {
    while (in.n) {
        const uint8_t slot = in.get<uint8_t>(), life = in.get<uint8_t>();
        uint32_t is[4];
        for (uint32_t& x : is) x = in.get<uint32_t>();
        if (!in.ok || slot >= kShared) return false;
        Coat& c = g_coats[from][slot];
        if (c.has && c.life == life && !memcmp(c.is, is, sizeof is)) continue;
        memcpy(c.is, is, sizeof is);
        c.life = life;
        c.has = true;
        c.tries = 0;
        c.next = 0;
    }
    return true;
}
void paintCopies(ULONGLONG t) {
    int done = 0;
    for (int w = 0; w < net::kSlots; ++w)
        for (int i = 0; i < kShared && done < 3; ++i) {
            Coat& k = g_coats[w][i];
            const Copy& c = g_copies[w][i];
            if (!k.has || !c.in || c.kind != CAR || c.life != k.life || c.busy || !exists(c.e)) continue;
            if (!(k.on == c.e)) k.on = c.e, k.tries = 0, k.next = t + 300;
            if (k.tries >= 3 || t < k.next) continue;
            ++k.tries;
            ++done;
            k.next = t + 900;
            for (int s = 0; s < 4; ++s) if (k.is[s] && isPaint(k.is[s], kPaints[s])) paintIt(c.e, kPaints[s], k.is[s]);
        }
}
void hurtTick(ULONGLONG t) {  // each frame
    static ULONGLONG next = 0, nextPaint = 0;
    tellShots(t);
    for (Hurt& h : g_hurts) {
        if (t < h.next) continue;
        h.next = t + 70;
        --h.left;
        net::Out o;
        o.put(h.id).put(h.who).put(h.slot).put(h.life).put(h.tyres).put(h.body).put(h.engine);
        say(S_HURT, o);
    }
    g_hurts.erase(std::remove_if(g_hurts.begin(), g_hurts.end(), [](const Hurt& h) { return h.left <= 0; }), g_hurts.end());
    if (t >= next) next = t + 60, hurtCopies(t);
    if (t >= nextPaint) nextPaint = t + 250, tellPaint(t), paintCopies(t);
}
void skinsHeardOver();  // skin.h
void hurtOver() {
    skinsHeardOver();
    g_hurts.clear();
    for (auto& q : g_toughOne) q.e = Entity{};
    for (auto& p : g_painted) p = Painted{};
    for (auto& a : g_coats) for (Coat& c : a) c = Coat{};
}
