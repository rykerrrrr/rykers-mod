// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What everybody spawned, for everybody: props, builds, vehicles, people and animals. Included by peers.h, inside menu.h's namespace.
//
// Each thing has one owner, whose game works out its physics, ties and devices. The others have a copy that follows it. What is welded on is stuck to
// its carrier here too, so a build moves as one. Whoever takes a friend's thing with the physics gun, or drives a friend's car, has it on loan: their game
// moves it and the owner's follows, until they let go. Ties between a thing of yours and a friend's are the work of the owner of the first.
//
// Everything sent may get lost: the roll (which places are taken) and the rest are said again and again, and who misses something asks for it.
// Nothing a friend sends does more than the menu could: only what is on the menu's lists or put down by a tool, as many as the menu allows, and
// with No Spoilers on nothing you haven't met yourself. That is counted, never named.
constexpr int kShared = 250, kOwn = 254, kNobody = 255;  // places for things; "the sender's own"; nobody or the world
constexpr float kSeeNear = 280.f, kSeeFar = 340.f, kBeside = 3.f;  // a copy comes and goes; how far beside you your double's things are
float bytesASecond() { return net::dataBudget(g_net.players(), g_net.role() == net::HOSTING); }  // a second, for all of this
enum Topic : uint8_t { S_ROLL = 1, S_WHAT, S_PLACES, S_TIES, S_HOLD, S_NEED, S_BOOM, S_DRIVE, S_CARRY, S_SKY, S_HURT, S_SHOT, S_PAINT, S_PRESS, S_SPRAY, S_POSE, S_RACE, S_VISIT, S_DUPE, S_SIZE, S_AREA, S_SKIN };
uint8_t sizeSaid(const Entity& e);       // resize.h
bool hearSize(int from, net::In in);
bool hearPose(int from, net::In in);  // photo.h
bool photoOn();
enum : uint8_t { P_LIMP = 1, P_DEAD = 2, P_STILL = 4, P_AIR = 8, P_LETGO = 16, P_FREEZE = 32, P_POSE = 64 };
struct Ref { uint8_t who = kNobody, slot = 0; bool operator==(const Ref& o) const { return who == o.who && slot == o.slot; } };
struct Place { Vector3 at, v, w; Axes ax = kUpright; uint8_t flags = 0, holder = kNobody; };
Vector3 vec0() { return vec(0, 0, 0); }

// ---- Into a packet and out of it ----
void put3(net::Out& o, const Vector3& v) { o.put(v.x).put(v.y).put(v.z); }
Vector3 get3(net::In& i, float most) {
    const float x = i.get<float>(), y = i.get<float>(), z = i.get<float>();
    if (!std::isfinite(x + y + z) || std::fabs(x) > most || std::fabs(y) > most || std::fabs(z) > most) { i.ok = false; return vec0(); }
    return vec(x, y, z);
}
void putTurn(net::Out& o, const Axes& a) {  // 6 bytes: the three smaller parts of the turn's quaternion
    const float tr = a.r.x + a.f.y + a.u.z;
    float q[4];  // w x y z
    if (tr > 0) {
        const float s = std::sqrt(tr + 1) * 2;
        q[0] = s / 4, q[1] = (a.f.z - a.u.y) / s, q[2] = (a.u.x - a.r.z) / s, q[3] = (a.r.y - a.f.x) / s;
    } else if (a.r.x > a.f.y && a.r.x > a.u.z) {
        const float s = std::sqrt(std::max(0.f, 1 + a.r.x - a.f.y - a.u.z)) * 2;
        q[0] = (a.f.z - a.u.y) / s, q[1] = s / 4, q[2] = (a.f.x + a.r.y) / s, q[3] = (a.u.x + a.r.z) / s;
    } else if (a.f.y > a.u.z) {
        const float s = std::sqrt(std::max(0.f, 1 + a.f.y - a.r.x - a.u.z)) * 2;
        q[0] = (a.u.x - a.r.z) / s, q[1] = (a.f.x + a.r.y) / s, q[2] = s / 4, q[3] = (a.u.y + a.f.z) / s;
    } else {
        const float s = std::sqrt(std::max(0.f, 1 + a.u.z - a.r.x - a.f.y)) * 2;
        q[0] = (a.r.y - a.f.x) / s, q[1] = (a.u.x + a.r.z) / s, q[2] = (a.u.y + a.f.z) / s, q[3] = s / 4;
    }
    int big = 0;
    for (int i = 1; i < 4; ++i) if (std::fabs(q[i]) > std::fabs(q[big])) big = i;
    uint64_t bits = uint64_t(big);
    int at = 2;
    for (int i = 0; i < 4; ++i) {
        if (i == big) continue;
        const float v = std::isfinite(q[i]) ? q[i] * (q[big] < 0 ? -1 : 1) : 0;
        bits |= uint64_t(int(std::lround(within(v / .70711f, -1, 1) * 16383)) + 16384) << at;
        at += 15;
    }
    o.bytes(&bits, 6);
}
Axes getTurn(net::In& i) {
    uint64_t bits = 0;
    i.bytes(&bits, 6);
    const int big = int(bits & 3);
    float q[4], sum = 0;
    int at = 2;
    for (int k = 0; k < 4; ++k) {
        if (k == big) continue;
        q[k] = within(float(int((bits >> at) & 0x7FFF) - 16384) / 16383, -1, 1) * .70711f;
        sum += q[k] * q[k];
        at += 15;
    }
    q[big] = std::sqrt(std::max(0.f, 1 - sum));
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    return square({vec(1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)), vec(2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)),
                   vec(2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y))});
}
void putPlace(net::Out& o, const Place& p) {  // 26 bytes
    for (const float v : {p.at.x, p.at.y, p.at.z}) {  // 5 mm, up to 40 km
        const int32_t n = int32_t(std::lround(within(v, -40000, 40000) * 200));
        o.bytes(&n, 3);
    }
    putTurn(o, p.ax);
    for (const float v : {p.v.x, p.v.y, p.v.z}) o.put(int16_t(std::lround(within(v, -300, 300) * 100)));
    for (const float v : {p.w.x, p.w.y, p.w.z}) o.put(int8_t(std::lround(within(v, -25, 25) * 5)));
    o.put(p.flags).put(p.holder);
}
bool getPlace(net::In& i, Place* p) {
    float a[3];
    for (float& v : a) {
        int32_t n = 0;
        i.bytes(reinterpret_cast<uint8_t*>(&n) + 1, 3);
        v = float(n >> 8) / 200;
    }
    p->at = vec(a[0], a[1], a[2]);
    p->ax = getTurn(i);
    for (float& v : a) v = i.get<int16_t>() / 100.f;
    p->v = vec(a[0], a[1], a[2]);
    for (float& v : a) v = i.get<int8_t>() / 5.f;
    p->w = vec(a[0], a[1], a[2]);
    p->flags = i.get<uint8_t>();
    p->holder = i.get<uint8_t>();
    return i.ok;
}

// ---- Yours, and the copies of theirs ----
struct Own {
    Entity e;
    bool in = false, lent = false, moves = false;  // lent: a car of the game's that you drive or tied something to
    uint8_t life = 0;                              // another one each time the place is taken anew
    Kind kind = PROP;
    uint64_t key = 0;
    std::vector<uint8_t> said;                     // what was last said about it
    int again = 0, rest = 0;
    ULONGLONG next = 0, look = 0, at = 0, until = 0;
    Place last;
    bool placed = false, stuck = false;
    int holder = -1;                               // a friend who has it on loan
    uint8_t lease = 0, over = 0, overFor = kNobody;
    Place goal;
    ULONGLONG heldAt = 0, wild = 0;
    uint32_t heldMs = 0;
    bool crowd = false, rides = false;             // of the city (crowd.h); sits in a shared vehicle
};
struct Copy : Walk {
    bool in = false, has = false, placed = false, ok = false, looks = false, upNew = false;
    uint8_t life = 0, tint = 0, alpha = 255;
    Kind kind = PROP;
    uint64_t key = 0;
    Device d;
    bool job = false;
    Ref up;  // what it is welded to
    Vector3 la;
    Axes way = kUpright;
    Place p;
    uint32_t ms = 0;
    ULONGLONG heard = 0, missed = 0, again = 0, wild = 0;
    Entity e, on;
    Link weld;
    bool busy = false, still = false;
    int loan = 0;  // 1: in your physics gun, 2: you drive it
    bool crowd = false, siren = false, wails = false, inside = false, dead = false;  // crowd.h
    bool tough = false, wreck = false, blown = false;  // hurt.h
    float engine = 1000;
    uint8_t flat = 0;  // tyres
    ULONGLONG deadAt = 0, flatAt = 0, diedAt = 0;
    int died = 0;  // times it broke here by itself in short order: made again later and later
    Ref car;       // somebody who sits in a vehicle: in which one
    int8_t seat = 0;
    uint32_t weapon = 0, armed = 0;
    int team = 0;         // teams.h
    uint8_t size = 0;     // resize.h
    int radio = 0;        // carradio.h: station | files << 8
    ULONGLONG enter = 0;
    uint8_t lease = 0;
    bool freeze = false;
    ULONGLONG since = 0, back = 0, told = 0;
    Pose pose;  // posing.h
    uint64_t model = 0;   // what c.e is: after a moment its number may be somebody else's
    ULONGLONG waits = 0, inside_ = 0;  // street.h: since when there is no room for it; since when it stands in somebody
};
struct Tie { Ref a, b; Vector3 la, lb; float len, thick; uint32_t color; bool slack, nohit, wheels, whole; };  // whole: with all that is welded to them (nohit.h)
struct Sender {
    uint32_t session = 0, roll = 0;
    std::vector<Tie> ties[16];
    uint32_t tieMs[16] = {};
    uint32_t booms[64] = {};
    int boom = 0;
    ULONGLONG boomAt = 0;
    uint32_t sprayNo = 0;
    std::vector<Mark> marks;  // spray.h
    float boomsLeft = 24;  // two dozen at once, then twelve a second: no game of ours makes more (turret.h)
};
Own g_own[kShared];
Copy g_copies[net::kSlots][kShared];
Sender g_senders[net::kSlots];
std::unordered_map<uint64_t, Ref> g_refs;  // whose is this
struct Driver { uint8_t from, slot, keys; ULONGLONG at, look; std::vector<Entity> all; };
std::vector<Driver> g_drivers;             // friends on a seat of yours
uint32_t g_session = 0, g_rollNo = 0, g_tieNo = 0, g_boomNo = 0;
int g_rollAgain = 0, g_hiddenTheirs = 0;
bool g_copying = false;
float g_allow = 0;
struct Boom { uint32_t id; uint8_t kind; Vector3 at; float power; int left; ULONGLONG next; };
std::vector<Boom> g_booms;
struct Echo { ULONGLONG at; uint8_t topic; std::vector<uint8_t> b; };
std::vector<Echo> g_echo;                  // for the double
std::vector<Entity> g_bodiesHere;
void playersHere(std::vector<Entity>* v);
void standUp();
Entity drivenCar();
bool hidden(const Item&);
bool seatRef(Entity* on);

Ref refOf(const Entity& e) {  // who: kOwn for yours
    if (!e.valid()) return {};
    const auto it = g_refs.find(e.a);
    if (it == g_refs.end()) return {};
    const Ref r = it->second;
    const Entity& is = r.who == kOwn ? g_own[r.slot].e : g_copies[r.who][r.slot].e;
    return is == e ? r : Ref{};
}
void unref(const Entity& e, const Ref& r) {  // only its own entry: e may have another one by now
    const auto it = g_refs.find(e.a);
    if (it != g_refs.end() && it->second == r) g_refs.erase(it);
}
int sharedNo(const Entity& e) { const Ref r = refOf(e); return r.who == kNobody ? -1 : r.slot; }
bool theirs(const Entity& e) { const Ref r = refOf(e); return r.who != kOwn && r.who != kNobody; }
bool follows(const Entity& e) {
    const Ref r = refOf(e);
    return r.who != kOwn && r.who != kNobody && !g_copies[r.who][r.slot].loan;
}
bool known(const Ref& r) { return r.slot < kShared && (r.who == kOwn || r.who < net::kSlots); }
Ref seenFrom(Ref r, int from) {  // a friend's word for it into yours
    if (r.who == kOwn) r.who = uint8_t(from);
    else if (r.who == g_net.slot()) r.who = kOwn;
    if (!known(r)) r = Ref{};
    return r;
}
Entity thingOf(const Ref& r) {
    if (!known(r)) return {};
    const Entity e = r.who == kOwn ? (g_own[r.slot].in ? g_own[r.slot].e : Entity{}) : g_copies[r.who][r.slot].e;
    return exists(e) ? e : Entity{};
}
std::string nameOf(int i) { return g_net.peers[i].card.name.empty() ? "Player " + std::to_string(i + 1) : g_net.peers[i].card.name; }
std::string whose(const Entity& e) { const Ref r = refOf(e); return nameOf(r.who < net::kSlots ? r.who : 0) + "'s"; }
const Item* itemOf(int tab, uint64_t key) {
    static std::unordered_map<uint64_t, size_t> where[kTabs];  // asked hundreds of times a second
    static size_t had[kTabs] = {};
    const std::vector<Item>& all = g_tabs[tab].items;
    if (had[tab] != all.size()) {
        had[tab] = all.size();
        where[tab].clear();
        for (size_t i = all.size(); i-- > 0;) where[tab][all[i].key] = i;
    }
    const auto it = where[tab].find(key);
    return it != where[tab].end() && it->second < all.size() && all[it->second].key == key ? &all[it->second] : nullptr;
}
bool offered(Kind kind, uint64_t key) {  // whether your own menu has it, now
    static std::vector<uint64_t> tools;
    if (tools.empty()) {
        for (const char* n : {"prop_am_balloon_display_01f", "prop_am_balloon_display_01c", "prop_am_balloon_display_01e", "prop_am_balloon_bunch_01a", "prop_am_tank_gas_03c", "prop_am_beachball_01b",
                              "prop_am_beachball_01a", "prop_am_disco_ball_03d", "prop_am_candle_01a", "prop_am_bowling_ball_01a", "prop_am_clamp_wheel_01a", "prop_am_extinguisher_04a",
                              "prop_am_ld_firework_rocket_01a", "prop_am_tank_gas_03d", "prop_am_donk_tyre_01a", "prop_am_motorbike_tyre_front_01a", "prop_am_gym_tyre_01a"})
            tools.push_back(modelKey(n));
        tools.insert(tools.end(), std::begin(kSeatKinds), std::end(kSeatKinds));
        tools.insert(tools.end(), std::begin(kButtons), std::end(kButtons));
        for (const LampLook& l : kLampLooks) tools.push_back(modelKey(l.model));
        for (const GunLook& l : kTurretLooks) tools.push_back(modelKey(l.model));
        tools.push_back(kEmitter);
        tools.push_back(kCamera);
    }
    if (kind == PROP && std::find(tools.begin(), tools.end(), key) != tools.end()) return true;
    if (kind == PERSON && (suitFor(key) >= 0 || isZombieModel(key))) return true;
    for (const int tab : {PROPS, VEHICLES, PEOPLE, ANIMALS}) {
        if (kindOf(tab) != kind) continue;
        if (const Item* const i = itemOf(tab, key)) return i->ok && !hidden(*i);
    }
    return false;
}

size_t friendsProps() {  // what they made and you see, or would
    size_t n = 0;
    for (const auto& one : g_copies) for (const Copy& c : one) n += c.in && c.has && c.kind == PROP;
    return n;
}

// ---- Saying ----
void say(Topic topic, const net::Out& o) {
    g_allow -= float(o.b.size()) + 60;
    g_net.say(topic, o.b);
}
void tellRoll() {
    net::Out o;
    uint8_t bits[32] = {};
    for (int i = 0; i < kShared; ++i) if (g_own[i].in) bits[i / 8] |= uint8_t(1 << (i % 8));
    o.put(g_session).put(++g_rollNo).bytes(bits, 32);
    say(S_ROLL, o);
}
uint8_t flatTyres(const Entity& e);  // hurt.h
bool ballStuck(const Entity& e, Entity* up, Vector3* la, Axes* way);  // ball.h: what a ball carries and where, and how fast it rolls
const Vector3* ballSpeed(const Entity& e);
bool ballAir();
void ballThings(const std::function<void(const Entity&, Kind, uint64_t)>& each);
std::vector<uint8_t> describe(Own& s) {
    net::Out o;
    const int alpha = ENTITY::GET_ENTITY_ALPHA(s.e);
    o.put(uint8_t(s.kind)).put(s.key).put(uint8_t(s.kind == PROP ? OBJECT::GET_OBJECT_TINT_INDEX(s.e) & 255 : 0)).put(uint8_t(alpha < 25 || alpha > 255 ? 255 : alpha));
    uint8_t job = 0, a[10] = {};
    if (const Device* const d = device(s.e)) {
        auto u8 = [](float v) { return uint8_t(within(v, 0, 255)); };
        job = uint8_t(d->job + 1);
        a[5] = uint8_t((d->on ? 1 : 0) | (d->flag ? 2 : 0));
        if (d->job == J_LIGHT) a[0] = u8(d->s[0]), a[1] = u8(d->s[1]), a[2] = u8(d->s[2]), a[3] = u8(brightOf(d->s)), a[4] = u8(d->s[4]);  // the hour, and so the strength, each game sees for itself
        else if (d->job == J_MAGNET) a[0] = u8(d->s[0]), a[1] = u8(d->s[1]);
        else if (d->job == J_THRUSTER) a[5] = uint8_t(d->dir + 1);
        else if (d->job == J_TURRET) a[0] = u8(d->s[0]), a[1] = u8(d->s[1] * 10), a[2] = u8(d->s[3] * 10), a[5] = uint8_t(d->dir + 1), a[6] = u8(d->s[5]);
        else if (d->job == J_DYNAMITE) a[5] = d->fuse != 0;
        else if (d->job == J_BUTTON) a[5] = d->dir != 0;
        else if (d->job == J_SET) { a[0] = u8(d->s[0]); const int with = setFiles(s.key, a[0]); a[1] = uint8_t(with), a[2] = uint8_t(with >> 8); }
        else if (d->job == J_ITEM) a[0] = u8(d->s[0]);
        else if (d->job == J_EMITTER) a[0] = u8(d->s[0]), a[1] = u8(d->s[1]), a[2] = u8(d->s[2] * 10);
        else if (d->job == J_TRAIL) a[0] = u8(d->s[0]), a[1] = u8(d->s[1]), a[2] = u8(d->s[2]), a[6] = u8(d->s[3] * 10), a[7] = u8(d->s[4] * 10);
        else job = 0;
    }
    s.rides = false;
    if (s.kind == PERSON) {  // in which vehicle, and what is in their hands
        const Entity car = PED::IS_PED_IN_ANY_VEHICLE(s.e, FALSE, FALSE, FALSE) ? PED::GET_VEHICLE_PED_IS_USING(s.e, FALSE) : Entity{};
        const Ref in = car.valid() ? refOf(car) : Ref{};
        a[0] = kNobody;
        for (int i = -1; in.who != kNobody && i < 8; ++i)
            if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, i) == s.e) { a[0] = in.who, a[1] = in.slot, a[2] = uint8_t(i + 1), s.rides = true; break; }
        a[4] = uint8_t(teamOf(s.e));
        const uint8_t big = sizeSaid(s.e);  // in what a person leaves free: a[5] to a[7] are a trail's
        a[3] = uint8_t(big << 1), a[4] = uint8_t(a[4] | (big >> 7) << 2);
        if (!s.rides) {
            alignas(16) uint64_t w[2] = {};
            vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, s.e, reinterpret_cast<Any>(w), 0, FALSE);  // GET_CURRENT_PED_WEAPON
            const uint32_t hash = uint32_t(w[0]) == kFist ? 0 : uint32_t(w[0]);
            memcpy(a + 6, &hash, 4);
        }
    } else if (s.kind == CAR) {  // how it is
        const float engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(s.e);
        a[3] = uint8_t((VEHICLE::IS_VEHICLE_SIREN_ON(s.e) ? 2 : 0) | (ENTITY::IS_ENTITY_DEAD(s.e) ? 4 : 0));
        a[4] = uint8_t(std::isfinite(engine) ? std::ceil(within(engine, 0, 1000) / 50) : 20);
        a[5] = flatTyres(s.e);
        a[8] = uint8_t(playsAs(stationOf(s.e))), a[9] = uint8_t(filesOf(a[8], s.e));
    }
    if (!job) a[3] = uint8_t(a[3] | (s.crowd ? 1 : 0));
    o.put(job).bytes(a, 10);
    Ref up;
    const Link* by = nullptr;
    for (const Link& l : g_links)
        if (l.kind == L_WELD && l.a == s.e && ENTITY::IS_ENTITY_ATTACHED(s.e)) up = refOf(l.b), by = &l;
    Link on;
    if (!by && ballStuck(s.e, &on.b, &on.la, &on.way) && ENTITY::IS_ENTITY_ATTACHED(s.e)) up = refOf(on.b), by = &on;
    s.stuck = up.who != kNobody;
    o.put(up.who).put(up.slot);
    if (s.stuck) put3(o, by->la), putTurn(o, by->way);
    return o.b;
}
Place placeOf(const Entity& e, Kind kind) {
    Place p;
    p.at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    p.v = speedOf(e);
    if (const Vector3* own = fall::speed(e)) p.v = *own;
    if (const Vector3* own = ballSpeed(e)) p.v = *own;
    p.w = vec0();
    if (kind == PERSON) {
        p.ax = turned(kUpright, vec(0, 0, ENTITY::GET_ENTITY_HEADING(e)));
        p.flags = uint8_t((PED::IS_PED_RAGDOLL(e) ? P_LIMP : 0) | (PED::IS_PED_DEAD_OR_DYING(e, TRUE) ? P_DEAD : 0) | (ENTITY::IS_ENTITY_IN_AIR(e) || PED::IS_PED_SWIMMING(e) ? P_AIR : 0) | (inPose(e) ? P_POSE : 0));
    } else {
        p.at = outOf(e, vec0());
        p.ax = axesOf(e);
    }
    if (!finite(p.v)) p.v = vec0();
    return p;
}
void boomHere(int kind, const Vector3& at, float power) {
    if (kind == 1) blast(at, power);
    else if (kind == 2) FIRE::ADD_EXPLOSION(at, 3, 1.f, TRUE, FALSE, 0.f);  // a bottle of petrol
    else if (kind == 3) vh::invoke<void>(kStopFires, at, 6.f);
    else if (kind == 4) {  // the shared vehicle that stands there
        Entity car;
        float best = 4;
        auto look = [&](const Entity& e) {
            if (!e.valid() || !exists(e)) return;
            const float d = size(ENTITY::GET_ENTITY_COORDS(e, FALSE) - at);
            if (d < best) best = d, car = e;
        };
        for (const Own& o : g_own) if (o.in && o.kind == CAR) look(o.e);
        for (const auto& p : g_copies) for (const Copy& c : p) if (c.kind == CAR && !c.busy) look(c.e);
        if (!car.valid()) return;
        repair(car, power > 0);
        if (power > 0)  // until its owner has said so too, or the old damage would come back
            for (auto& p : g_copies) for (Copy& c : p) if (c.e == car) c.engine = 1000, c.flat = 0, c.flatAt = 0;
    }
}
void boom(int kind, const Vector3& at, float power) {  // here, and at everybody's
    boomHere(kind, at, power);
    if (together() && g_booms.size() < 40) g_booms.push_back({++g_boomNo, uint8_t(kind), at, power, 3, 0});
}
#include "crowd.h"
void takePlace(const Entity& e, Kind kind, uint64_t key, bool lent, ULONGLONG t, bool crowd = false) {
    int free = -1;
    for (int i = kShared; i-- > 0;) if (!g_own[i].in) free = i;
    for (int i = kShared; free < 0 && !crowd && i-- > 0;) if (g_own[i].crowd && g_own[i].holder < 0) free = i;  // what you made comes before the city
    if (free < 0) return;
    Own& o = g_own[free];
    const uint8_t life = uint8_t(o.life + 1);
    unref(o.e, {uint8_t(kOwn), uint8_t(free)});
    o = Own{};
    o.e = e;
    o.in = true;
    o.lent = lent;
    o.crowd = crowd;
    o.life = life;
    o.kind = kind;
    o.key = key;
    o.until = t + 60000;
    g_refs[e.a] = {uint8_t(kOwn), uint8_t(free)};
    g_rollAgain = 3;
}
constexpr size_t kZombiesShown = 12;  // of an outbreak: those first on its list
void seeMine(ULONGLONG t) {  // what there is to share
    const std::vector<Entity>& dead = zombieList(t);
    const size_t some = std::min(dead.size(), kZombiesShown);
    auto isDead = [&](const Entity& e) { return std::find(dead.begin(), dead.end(), e) != dead.end(); };
    const Entity drive = drivenCar();
    auto lend = [&](const Entity& e) {  // a car of the game's
        const Ref r = refOf(e);
        if (r.who == kOwn) { g_own[r.slot].until = t + 60000; if (g_own[r.slot].crowd) g_own[r.slot].crowd = false, g_own[r.slot].lent = true; return; }
        if (r.who != kNobody || mine(e) || weMade(e) || beingMade(e) || coop::isRide(e) || (gamesOwn(e) && !cityKept(e))) return;
        int n = 0;
        for (const Own& o : g_own) n += o.in && o.lent;
        if (n < 4) takePlace(e, CAR, keyOf(e), true, t);
    };
    seeCrowd(t);
    for (int i = 0; i < kShared; ++i) {
        Own& o = g_own[i];
        if (o.in && ballHas(o.e) && exists(o.e)) continue;
        const bool still = refOf(o.e) == Ref{uint8_t(kOwn), uint8_t(i)};  // no: it turned out to be a copy, or has another place
        if (o.in && still && o.crowd && exists(o.e) && (inCrowd(o.e) || o.holder >= 0 || t - o.heldAt < 60000)) continue;
        if (!o.in || (still && exists(o.e) && (o.lent ? t < o.until && !mine(o.e) : mine(o.e) || (o.kind == PERSON && isDead(o.e))))) continue;
        o.in = false;
        unref(o.e, {uint8_t(kOwn), uint8_t(i)});
        o.e = Entity{};  // it may get another place later: whoever takes this one then must not take that away
        g_rollAgain = 3;
    }
    for (const Thing& x : g_made)
        if (x.kind != LINK && (x.kind == PROP || !g_double) && exists(x.e) && refOf(x.e).who == kNobody) takePlace(x.e, x.kind, x.key ? x.key : keyOf(x.e), false, t);
    ballThings([&](const Entity& e, Kind kind, uint64_t key) { if (exists(e) && refOf(e).who == kNobody) takePlace(e, kind, key, false, t); });
    if (g_double) return;  // it has your props, 3 m beside: cars would stand inside their own originals and burn, and everybody in the street would be there twice
    size_t shown = 0;
    for (const Entity& e : dead) shown += refOf(e).who == kOwn;
    for (size_t i = 0; i < some && shown < kZombiesShown; ++i)
        if (exists(dead[i]) && refOf(dead[i]).who == kNobody) takePlace(dead[i], PERSON, keyOf(dead[i]), false, t), ++shown;
    for (const Entity& e : g_crowd)
        if (exists(e) && refOf(e).who == kNobody) takePlace(e, isCar(e) ? CAR : PERSON, keyOf(e), false, t, true);
    if (drive.valid()) lend(drive);
    for (const Link& l : g_links)
        for (const Entity& e : {l.a, l.b}) if (e.valid() && exists(e) && isCar(e)) lend(e);
}
void tellTies(ULONGLONG t) {
    static std::vector<uint8_t> was;
    static ULONGLONG next = 0, soon = 0;
    if (t < soon) return;
    net::Out all;
    int n = 0;
    for (const Link& l : g_links) {
        if (l.kind == L_PULLEY && exists(l.a) && exists(l.b)) {  // each end to its wheel; the second says that the wheels belong together
            const Ref ends[2] = {refOf(l.a), refOf(l.b)};
            if (ends[0].who == kNobody || ends[1].who == kNobody) continue;
            for (int i = 0; i < 2; ++i, ++n) {
                all.put(ends[i].who).put(ends[i].slot).put(uint8_t(kNobody)).put(uint8_t(0));
                put3(all, i ? l.lb : l.la);
                put3(all, i ? l.lineB : l.line);
                all.put(0.f).put(uint8_t(within(l.thick * 10, 0, 255))).put(l.color).put(uint8_t(i ? 4 : 0));
            }
            continue;
        }
        const bool past = l.nohit || l.kind == L_NOHIT || l.kind == L_SOFT;
        if (!(l.color || past) || !exists(l.a) || (l.b.valid() && !exists(l.b))) continue;
        const Ref a = refOf(l.a), b = refOf(l.b);
        if (a.who == kNobody || (l.b.valid() && b.who == kNobody)) continue;
        const bool slack = l.kind == L_ROPE || l.kind == L_WINCH;
        all.put(a.who).put(a.slot).put(b.who).put(b.slot);
        put3(all, l.la);
        put3(all, l.kind == L_SOFT ? vec0() : l.lb);  // a weld has none
        all.put(slack ? std::round(l.len * 20) / 20 : 0.f).put(uint8_t(within(l.thick * 10, 0, 255))).put(l.color).put(uint8_t((slack ? 1 : 0) | (past ? 2 : 0) | (l.nohit && (l.kind == L_AXIS || l.kind == L_BALL) ? 8 : 0)));
        ++n;
    }
    static int again = 0;
    if (all.b == was && t < next) return;
    if (!(all.b == was)) again = 2;  // something new: said twice more soon, a packet may get lost
    was = all.b;
    next = t + (again > 0 ? 400 : 2500);
    again = std::max(0, again - 1);
    soon = t + std::max<ULONGLONG>(200, ULONGLONG(float(all.b.size()) * 3000 / bytesASecond()));  // no more than a third of it all, or a running winch on a big build leaves nothing for the rest
    constexpr size_t kOne = 38, kIn = 29;
    ++g_tieNo;
    const size_t parts = std::max<size_t>(1, std::min<size_t>(16, (size_t(n) + kIn - 1) / kIn));
    for (size_t i = 0; i < parts; ++i) {
        net::Out o;
        const size_t from = std::min(all.b.size(), i * kIn * kOne), to = std::min(all.b.size(), (i + 1) * kIn * kOne);
        o.put(g_tieNo).put(uint8_t(i)).put(uint8_t(parts)).bytes(all.b.data() + from, to - from);
        say(S_TIES, o);
    }
}
void tellPlaces(ULONGLONG t) {
    struct Due { int slot; float want; Place p; };
    std::vector<Due> due;
    for (int i = 0; i < kShared; ++i) {
        Own& o = g_own[i];
        if (!o.in || o.stuck || o.rides || t < o.look || !exists(o.e)) continue;
        Place p = placeOf(o.e, o.kind);
        if (!finite(p.at)) continue;
        const bool held = g_held.e == o.e, first = !o.placed;
        p.holder = uint8_t(o.holder >= 0 ? o.holder : held ? g_net.slot() : kNobody);
        const float dt = float(t - o.at) / 1000, off = size(p.at - o.last.at), turn = size(turnTo(o.last.ax, p.ax));
        if (!first && dt > .01f && dt < .4f && o.kind != PERSON) p.w = atMost(turnTo(o.last.ax, p.ax) * (1 / dt), 25.f);
        o.moves = first || off > .012f || turn > .012f || size(p.v) > .06f || p.holder != kNobody || p.flags != (o.last.flags & ~P_STILL);
        if (!o.moves) p.v = p.w = vec0(), p.flags |= P_STILL;
        o.look = t + (o.moves ? 0 : 150);
        const bool rested = !o.moves && !(o.last.flags & P_STILL);
        if (rested) o.rest = 3;
        if (!first && !o.moves && !o.rest && t - o.at < 3000) continue;
        if (!first && !o.moves && o.rest && !rested && t - o.at < 150) continue;
        due.push_back({i, (first ? 5000.f : o.moves ? (o.crowd ? (o.kind == CAR ? 2.f : 1.2f) : 3.f) : 1.f) * float(t - o.at), p});
    }
    std::sort(due.begin(), due.end(), [](const Due& a, const Due& b) { return a.want > b.want; });
    for (size_t k = 0; k < due.size() && g_allow > 0;) {
        net::Out o;
        o.put(uint32_t(t));
        for (int n = 0; n < 40 && k < due.size() && g_allow > float(n) * 28; ++n, ++k) {
            Own& s = g_own[due[k].slot];
            const Place& p = due[k].p;
            if (!s.moves) s.rest = std::max(0, s.rest - 1);
            s.last = p;
            s.placed = true;
            s.at = t;
            o.put(uint8_t(due[k].slot)).put(s.life);
            putPlace(o, p);
        }
        say(S_PLACES, o);
    }
}
void tellMarks(ULONGLONG t) {  // the whole list: again after a change, and now and then for who missed it
    static std::vector<uint8_t> was;
    static ULONGLONG next = 0, later = 0;
    static uint32_t no = 0;
    static int again = 0;
    if (t < next) return;
    next = t + 120;
    net::Out o;
    for (const Mark& m : g_marks) {
        const Ref on = refOf(m.on);
        if (m.on.valid() && on.who == kNobody) continue;  // on something that only you have
        o.put(on.who).put(on.slot);
        put3(o, m.at);
        putTurn(o, m.ax);
        o.put(uint8_t(within(m.size * 50, 1, 150))).put(uint8_t(m.color | m.kind << 4));
    }
    if (o.b != was) was = o.b, again = 3;
    else if (!again && (!no || t < later)) return;
    again = std::max(0, again - 1);
    later = t + 5000;
    next = t + std::max<ULONGLONG>(120, ULONGLONG(float(o.b.size()) * 3000 / bytesASecond()));  // as for the ties
    net::Out all;
    all.put(++no).bytes(o.b.data(), o.b.size());
    say(S_SPRAY, all);
}
void tellThings(ULONGLONG t) {
    static ULONGLONG next = 0, roll = 0, scan = 0;
    static uint32_t who = 0;
    if (t < next) return;
    g_allow = std::min(g_allow + bytesASecond() * within(float(t - next + 50) / 1000, 0, .3f), 3000.f);
    next = t + 50;
    uint32_t in = 0;
    for (int i = 0; i < net::kSlots; ++i) in |= (g_net.peers[i].in ? 1u : 0u) << i;
    if (in & ~who)  // somebody new: everything again
        for (Own& o : g_own) o.said.clear(), o.placed = false;
    if (in != who) g_rollAgain = 3;
    who = in;
    if (t >= scan) scan = t + 100, seeMine(t);
    if (g_rollAgain > 0 || t >= roll) {
        roll = t + 1000;
        g_rollAgain = std::max(0, g_rollAgain - 1);
        tellRoll();
    }
    net::Out o;
    for (int i = 0; i < kShared && o.b.size() < net::kMostData - 50 && g_allow > float(o.b.size()); ++i) {
        Own& s = g_own[i];
        if (!s.in || t < s.next || !exists(s.e)) continue;
        s.next = t + 250 + i % 5 * 20;  // not all 250 in the same frame
        const std::vector<uint8_t> is = describe(s);
        if (is != s.said) s.said = is, s.again = 3;
        static ULONGLONG slow[kShared];
        if (!s.again && t < slow[i]) continue;
        s.again = std::max(0, s.again - 1);
        slow[i] = t + 8000 + ULONGLONG(i) * 17;
        o.put(uint8_t(i)).put(s.life).bytes(is.data(), is.size());
    }
    if (!o.b.empty()) say(S_WHAT, o);
    tellTies(t);
    for (Boom& b : g_booms) {
        if (t < b.next) continue;
        b.next = t + 120;
        --b.left;
        net::Out p;
        p.put(b.id).put(b.kind);
        put3(p, b.at);
        p.put(b.power);
        say(S_BOOM, p);
    }
    g_booms.erase(std::remove_if(g_booms.begin(), g_booms.end(), [](const Boom& b) { return b.left <= 0; }), g_booms.end());
    tellMarks(t);
    tellPlaces(t);
    for (int w = 0; w < net::kSlots; ++w) {  // what is missing
        net::Out n;
        n.put(uint8_t(w));
        for (int i = 0; i < kShared; ++i) {
            Copy& c = g_copies[w][i];
            if (!c.in || (c.has && (c.placed || c.up.who != kNobody || c.car.who != kNobody))) { c.missed = 0; continue; }
            if (!c.missed) c.missed = t + 700;
            else if (t >= c.missed) c.missed = t + 1200, n.put(uint8_t(i));
        }
        if (n.b.size() > 1) say(S_NEED, n);
    }
}
void tellLoan(int who, int slot, Copy& c, const Place& at, ULONGLONG t) {
    net::Out o;
    o.put(uint8_t(who)).put(uint8_t(slot)).put(c.life).put(c.lease).put(uint32_t(t));
    putPlace(o, at);
    say(S_HOLD, o);
}

// ---- Copies ----
#include "street.h"
Ref refOfCopy(const Copy& c) { const ptrdiff_t n = &c - &g_copies[0][0]; return {uint8_t(n / kShared), uint8_t(n % kShared)}; }
void dropCopy(Copy& c) {  // the thing goes; what is known about it stays
    if (c.e.valid()) {
        Entity on;
        if (seatRef(&on) && on == c.e) standUp();
        if (g_held.e == c.e) g_held = Held{};
        if (exists(c.e)) {
            if (c.kind == CAR && PED::IS_PED_IN_VEHICLE(me(), c.e, TRUE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me(), FALSE, FALSE);
            removeIt(c.e, c.kind);
        }
        letGo(c.e, c.kind, c.model);  // until it is really gone
        unref(c.e, refOfCopy(c));
    }
    c.e = c.on = Entity{};
    c.loan = 0;
    c.back = 0;
    c.still = false;
}
void forgetCoats(int who);  // hurt.h
void forgetSkins(int who);  // skin.h
void forgetThings(int who) {
    for (Copy& c : g_copies[who]) {
        if (!c.in && !c.has && !c.e.valid()) continue;
        dropCopy(c);
        const bool busy = c.busy;
        const uint8_t lease = c.lease;
        c = Copy{};
        c.busy = busy;
        c.lease = lease;
    }
    g_senders[who] = Sender{};
    forgetCoats(who);
    forgetSkins(who);
}
void thingsOver() {  // you're alone again
    crowdOver();
    for (int i = 0; i < net::kSlots; ++i) forgetThings(i);
    for (Own& o : g_own) {
        const uint8_t life = o.life;
        o = Own{};
        o.life = life;
    }
    g_refs.clear();
    g_copying = false;  // what was being made is dropped with the builds
    g_drivers.clear();
    g_booms.clear();
    g_echo.clear();
    g_session = 0;
    g_hiddenTheirs = 0;
}
bool whereTo(const Copy& c, Vector3* at, Axes* ax) {  // where it should be made
    if (c.kind == PERSON && c.car.who != kNobody) {
        const Entity car = thingOf(c.car);
        if (!car.valid()) return false;
        *at = outOf(car, vec(0, 0, 3));
        *ax = kUpright;
        return true;
    }
    if (c.up.who != kNobody) {
        const Entity up = thingOf(c.up);
        if (!up.valid()) return false;
        *at = outOf(up, c.la);
        *ax = outside(c.way, axesOf(up));
        return true;
    }
    *at = c.p.at;
    *ax = c.p.ax;
    return c.placed;
}
void makeCopy(int who, int slot) {  // worker fiber
    Copy& c = g_copies[who][slot];
    Vector3 at;
    Axes ax;
    if (c.e.valid() || !offered(c.kind, c.key) || !whereTo(c, &at, &ax) || noRoom(c, at, ax, GetTickCount64())) return;  // asked again: the place may be somebody else's by now
    const uint8_t life = c.life;
    const uint64_t key = c.key;
    const Kind kind = c.kind;
    const char* why = "the model didn't load";
    Entity e;
    bool ok;
    if (kind == PERSON) {
        const int suit = suitFor(key);
        const uint64_t model = suit >= 0 ? suitModel(&why) : key;
        ok = model && loadModel(model) && make(false, model, at, std::atan2(-ax.f.x, ax.f.y), &e, &why) && exists(e);
        if (model) vh::invoke<void>(0xD742B065B5269106ull, model);  // SET_MODEL_AS_NO_LONGER_NEEDED
        if (ok) {
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE);
            PED::SET_PED_KEEP_TASK(e, TRUE);
            if (suit >= 0) {
                ENTITY::SET_ENTITY_VISIBLE(e, FALSE);
                if (const char* const no = dress(e, suit)) logf("things: a friend's " RYKERS_A_SUIT ": %s", no);
                WAIT(300);
            }
            ok = exists(e);
            if (ok) ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
        }
    } else ok = build(kind, key, at, ax, false, &e, &why);
    const uint64_t model = exists(e) ? keyOf(e) : 0;
    if (!ok) {
        if (e.valid()) letGo(e, kind, model ? model : key);  // answered, but not there yet: it may still come
        if (!c.crowd) logf("things: one of player %d's couldn't be made: %s", who + 1, why);
        cityFailed(c, why);  // the city's: in the line every 30 s (citylog.h)
        c.again = GetTickCount64() + 20000;
        return;
    }
    if (!c.in || !c.has || c.life != life || c.key != key || c.e.valid()) return removeIt(e, kind), letGo(e, kind, model);  // gone meanwhile
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    if (kind == PROP) ENTITY::SET_ENTITY_HAS_GRAVITY(e, FALSE);
    c.e = e;
    c.model = model;
    g_cityEv.made[kind == CAR] += c.crowd;
    c.on = Entity{};
    c.waits = c.inside_ = 0;
    c.weld = Link{};
    c.looks = c.upNew = true;
    c.still = kind != PERSON;  // build() leaves it frozen
    c.tough = c.blown = false;
    c.deadAt = 0;
    c.wild = 0;
    static_cast<Walk&>(c) = Walk{};
    c.pose = Pose{};
    g_refs[e.a] = {uint8_t(who), uint8_t(slot)};
}
void makeCopies(ULONGLONG t) {  // the nearest first, a few at a time
    static ULONGLONG next = 0;
    if (g_copying || t < next) return;
    next = t + 200;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    struct Want { int who, slot; float far_; };
    std::vector<Want> want;
    g_hiddenTheirs = 0;
    // Never more than the games of three friends make between them, whatever they say: of what they spawned, and of their cities
    constexpr size_t kAllMost[3] = {70, 40, 330}, kAllCrowd[3] = {66, 66, 0};
    size_t all[3] = {}, allCrowd[3] = {};
    for (const auto& one : g_copies) for (const Copy& c : one) if (c.e.valid()) ++(c.crowd ? allCrowd : all)[c.kind];
    for (int w = 0; w < net::kSlots; ++w) {
        size_t there[3] = {};
        size_t crowd[3] = {};
        for (const Copy& c : g_copies[w]) if (c.e.valid()) ++(c.crowd ? crowd : there)[c.kind];
        for (int i = 0; i < kShared; ++i) {
            Copy& c = g_copies[w][i];
            if (!c.in || !c.has) continue;
            c.ok = offered(c.kind, c.key);
            const bool why = c.crowd;  // of a friend's city: counted for the log (citylog.h)
            const int k = c.kind == CAR;
            if (!c.ok) {
                ++g_hiddenTheirs;
                if (why) ++g_cityPass.hidden[k];
                if (c.e.valid()) dropCopy(c);
                continue;
            }
            const bool city = !c.crowd || cityShown(w);  // a friend's city: only the one you see
            Vector3 at;
            Axes ax;
            if (c.e.valid()) {
                if (!c.loan && (size(ENTITY::GET_ENTITY_COORDS(c.e, FALSE) - here) > kSeeFar || (!city && cityMayGo(c)))) g_cityEv.notHere += !city, dropCopy(c);
                continue;
            }
            if (!city) { ++g_cityPass.other[k]; continue; }
            if (t < c.again) { if (why) ++(c.waits ? g_cityPass.room : g_cityPass.wait)[k]; continue; }
            if ((c.crowd ? crowd[c.kind] >= 60 : there[c.kind] >= kMost[c.kind]) || (c.crowd ? allCrowd : all)[c.kind] >= (c.crowd ? kAllCrowd : kAllMost)[c.kind]) { if (why) ++g_cityPass.limit[k]; continue; }
            if (!whereTo(c, &at, &ax)) { if (why) ++g_cityPass.wait[k]; continue; }
            const float d = size(at - here);
            if (d < kSeeNear && noRoom(c, at, ax, t)) { c.again = t + 300; if (why) ++g_cityPass.room[k]; continue; }
            if (d < kSeeNear) want.push_back({w, i, d + (c.crowd ? 100.f : 0.f)}), ++(c.crowd ? crowd : there)[c.kind], ++(c.crowd ? allCrowd : all)[c.kind];  // what friends made comes first
            else if (why) ++g_cityPass.far_[k];
        }
    }
    g_cityLast = g_cityPass;
    g_cityPass = CityPass{};
    if (want.empty()) return;
    std::sort(want.begin(), want.end(), [](const Want& a, const Want& b) { return a.far_ < b.far_; });
    if (want.size() > 12) want.resize(12);
    g_copying = true;
    const std::shared_ptr<void> over(nullptr, [](void*) { g_copying = false; });  // when it is done, and when it is dropped undone (a cutscene with autosave on)
    g_builds.push_back([want, over] {
        const ULONGLONG until = GetTickCount64() + 2500;
        for (const Want& w : want) {
            if (GetTickCount64() > until || !g_orders.empty() || !together()) break;
            if (g_copies[w.who][w.slot].in) makeCopy(w.who, w.slot);
            g_jobUntil = GetTickCount64() + 30000;
        }
    });
}

// ---- Hearing ----
bool hearWhat(int from, net::In in) {
    while (in.n) {
        const uint8_t slot = in.get<uint8_t>(), life = in.get<uint8_t>(), kind = in.get<uint8_t>();
        const uint64_t key = in.get<uint64_t>();
        const uint8_t tint = in.get<uint8_t>(), alpha = in.get<uint8_t>(), job = in.get<uint8_t>();
        uint8_t a[10];
        in.bytes(a, 10);
        Ref up;
        up.who = in.get<uint8_t>();
        up.slot = in.get<uint8_t>();
        Vector3 la = vec0();
        Axes way = kUpright;
        if (up.who != kNobody) la = get3(in, 200), way = getTurn(in);
        if (!in.ok || slot >= kShared || kind > PROP || job > kLastJob + 1 || (kind != PROP && job && job != J_TRAIL + 1)) return false;
        up = seenFrom(up, from);
        Copy& c = g_copies[from][slot];
        if (c.has && c.life != life && int8_t(life - c.life) < 0) continue;  // an older one, late
        if (!c.has || c.life != life || c.key != key || c.kind != kind) {
            dropCopy(c);
            const bool in_ = c.in, busy = c.busy;
            const uint8_t lease = c.lease;
            c = Copy{};
            c.in = in_;
            c.busy = busy;
            c.lease = lease;
            c.has = c.looks = true;
            c.life = life;
            c.kind = Kind(kind);
            c.key = key;
        }
        c.crowd = !job && kind != PROP && (a[3] & 1);
        c.siren = c.kind == CAR && (a[3] & 2);
        c.wreck = c.kind == CAR && (a[3] & 4);
        if (c.kind == CAR) c.engine = std::max(1.f, std::min<float>(a[4], 20) * 50), c.flat = a[5], c.radio = a[8] ? std::min<int>(a[8], stations::kStations) | a[9] << 8 : 0;
        const bool rode = c.car.who != kNobody;
        c.car = Ref{};
        if (c.kind == PERSON && a[0] != kNobody && a[2] < 9) c.car = seenFrom({a[0], a[1]}, from), c.seat = int8_t(a[2] - 1);
        if (rode && c.car.who == kNobody) c.placed = false, c.missed = 0;  // got out: where, comes next
        if (c.kind == PERSON) memcpy(&c.weapon, a + 6, 4), c.team = a[4] & 3, c.size = uint8_t(a[3] >> 1 | (a[4] & 4) << 5);
        c.looks |= c.tint != tint || c.alpha != alpha;
        c.tint = tint;
        c.alpha = std::max<uint8_t>(alpha, 25);
        c.job = job != 0;
        const float due = c.d.height;
        const ULONGLONG shots = c.d.job == J_TURRET ? c.d.fuse : 0;
        c.d = Device{};
        c.d.height = job == J_EMITTER + 1 ? within(due, 0, 1) : 0;
        c.d.stays = c.d.was = true;
        if (job) {
            c.d.job = JobKind(job - 1);
            c.d.on = (a[5] & 1) != 0;
            c.d.flag = (a[5] & 2) != 0;
            if (c.d.job == J_LIGHT) c.d.s[0] = a[0], c.d.s[1] = a[1], c.d.s[2] = a[2], c.d.s[3] = within(a[3], 1, 100), c.d.s[4] = std::min<float>(60, a[4]), c.d.s[5] = 1;
            if (c.d.job == J_MAGNET) c.d.s[0] = std::min<float>(50, std::max<float>(1, a[0])), c.d.s[1] = std::min<float>(80, a[1]);
            if (c.d.job == J_THRUSTER) c.d.dir = int(std::min<uint8_t>(a[5], 2)) - 1;
            if (c.d.job == J_TURRET) c.d.s[0] = std::min<float>(kTurretGunCount - 1, a[0]), c.d.s[1] = within(a[1] / 10.f, .5f, 20), c.d.s[2] = 1, c.d.s[3] = std::min(12.f, a[2] / 10.f), c.d.s[5] = std::min<float>(kTurretLookCount - 1, a[6]), c.d.dir = int(std::min<uint8_t>(a[5], 2)) - 1, c.d.fuse = shots;
            if (c.d.job == J_DYNAMITE) c.d.fuse = a[5];
            if (c.d.job == J_BUTTON) c.d.dir = a[5] & 1;
            if (c.d.job == J_SET) c.d.s[0] = float(setNumber(key, a[0])), c.d.s[1] = float(a[1] | a[2] << 8);
            if (c.d.job == J_ITEM) c.d.s[0] = a[0] < kLaidKinds ? a[0] : 0;
            if (c.d.job == J_EMITTER) c.d.s[0] = std::min<float>(4, a[0]), c.d.s[1] = std::min<float>(60, a[1]), c.d.s[2] = a[2] / 10.f;
            if (c.d.job == J_TRAIL) c.d.s[0] = a[0], c.d.s[1] = a[1], c.d.s[2] = a[2], c.d.s[3] = std::min(12.f, a[6] / 10.f), c.d.s[4] = std::min(10.f, a[7] / 10.f);
        }
        if (!(up == c.up) || (up.who != kNobody && (size(la - c.la) > .02f || size(turnTo(way, c.way)) > .02f))) c.upNew = true, c.placed = c.placed && c.up.who == kNobody;
        c.up = up;
        c.la = la;
        c.way = way;
    }
    return true;
}
bool hearPlaces(int from, net::In in, ULONGLONG t) {
    const uint32_t ms = in.get<uint32_t>();
    while (in.n) {
        const uint8_t slot = in.get<uint8_t>(), life = in.get<uint8_t>();
        Place p;
        if (!getPlace(in, &p) || slot >= kShared) return false;
        Copy& c = g_copies[from][slot];
        if (!c.has || c.life != life || (c.placed && int32_t(ms - c.ms) <= 0)) continue;
        if (g_double) p.at.x += kBeside;
        c.p = p;
        c.ms = ms;
        c.heard = t;
        c.placed = true;
    }
    return in.ok;
}
ULONGLONG g_othersPass = 0;  // when what passes through what in friends' builds is looked at again
bool hearTies(int from, net::In in) {
    const uint32_t no = in.get<uint32_t>();
    const uint8_t part = in.get<uint8_t>(), parts = in.get<uint8_t>();
    if (!in.ok || part >= parts || parts > 16) return false;
    Sender& s = g_senders[from];
    if (s.tieMs[part] && int32_t(no - s.tieMs[part]) <= 0) return true;
    std::vector<Tie> all;
    while (in.n) {
        Tie x;
        x.a.who = in.get<uint8_t>(), x.a.slot = in.get<uint8_t>(), x.b.who = in.get<uint8_t>(), x.b.slot = in.get<uint8_t>();
        x.la = get3(in, 200);
        x.lb = get3(in, 40000);
        x.len = in.get<float>();
        x.thick = in.get<uint8_t>() / 10.f;
        x.color = in.get<uint32_t>();
        const uint8_t how = in.get<uint8_t>();
        if (!in.ok || !std::isfinite(x.len) || x.len < 0 || x.len > 400) return false;
        x.slack = (how & 1) != 0;
        x.nohit = (how & 2) != 0;
        x.wheels = (how & 4) != 0;
        x.whole = (how & 8) != 0;
        if (x.color) x.color |= 0xFF;
        const bool world = x.b.who == kNobody;
        x.a = seenFrom(x.a, from);
        x.b = seenFrom(x.b, from);
        if (world && g_double) x.lb.x += kBeside;
        if (x.a.who != kNobody && (world || x.b.who != kNobody)) all.push_back(x);
    }
    s.ties[part] = all;
    g_othersPass = 0;
    s.tieMs[part] = no;
    for (int i = parts; i < 16; ++i) if (int32_t(no - s.tieMs[i]) > 0) s.ties[i].clear();
    return true;
}
constexpr uint8_t kTeam = 3, kArm = 7;  // S_PRESS: 3 to 6 a team, 7 a weapon
bool hearMarks(int from, net::In in) {
    const uint32_t no = in.get<uint32_t>();
    Sender& s = g_senders[from];
    if (!in.ok) return false;
    if (s.sprayNo && int32_t(no - s.sprayNo) <= 0) return true;
    std::vector<Mark> all;
    while (in.n) {
        Ref on;
        on.who = in.get<uint8_t>(), on.slot = in.get<uint8_t>();
        const bool world = on.who == kNobody;
        Mark m;
        m.at = get3(in, world ? 40000.f : 200.f);
        m.ax = getTurn(in);
        m.size = in.get<uint8_t>() / 50.f;
        const uint8_t look = in.get<uint8_t>();
        m.color = look & 15, m.kind = look >> 4;
        if (!in.ok || all.size() >= kMostMarks || m.color >= kPaintCount || m.kind >= kMarkKinds || m.size < .02f || m.size > 3.01f) return false;
        on = seenFrom(on, from);
        if (!world && on.who == kNobody) continue;
        m.who = on.who, m.slot = on.slot;
        if (world && g_double) m.at.x += kBeside;
        const Mark* const old = all.size() < s.marks.size() ? &s.marks[all.size()] : nullptr;
        if (old && size(old->at - m.at) < .01f) m.clear = old->clear, m.next = old->next;
        all.push_back(m);
    }
    s.marks = all;
    s.sprayNo = no;
    return true;
}
void friendsMarks(ULONGLONG t) {
    if (!together()) return;
    for (Sender& s : g_senders)
        for (Mark& m : s.marks) {
            m.on = m.who == kNobody ? Entity{} : thingOf({m.who, m.slot});
            if (m.who == kNobody || m.on.valid()) drawMark(m, t);
        }
}
bool hearPress(int from, net::In in, ULONGLONG t) {  // again and again while a friend holds it
    static uint32_t was[net::kSlots] = {};
    const uint32_t id = in.get<uint32_t>();
    const uint8_t who = in.get<uint8_t>(), slot = in.get<uint8_t>(), life = in.get<uint8_t>(), what = in.get<uint8_t>();
    const uint32_t weapon = what == kArm ? in.get<uint32_t>() : 0;
    if (!in.ok || slot >= kShared || what > kGiven) return false;
    if (who != g_net.slot() || g_double) return true;
    if (what == kGiven) {  // yes to what you asked for; slot: which item
        if (g_asked.who == from && g_asked.id == id && slot < kLaidKinds) g_asked.who = -1, getItem(slot);
        return true;
    }
    const Own& o = g_own[slot];
    if (what == kTake) {
        if (was[from] == id || !o.in || o.life != life) return true;
        was[from] = id;
        const Device* const d = device(o.e);
        const int kind = d && d->job == J_ITEM ? int(d->s[0]) : -1;
        if (kind < 0 || !giveAway(o.e)) return true;
        net::Out yes;
        yes.put(id).put(uint8_t(from)).put(uint8_t(kind)).put(life).put(kGiven);
        for (int i = 0; i < 3; ++i) say(S_PRESS, yes);
        return true;
    }
    if (what >= kRadio) {
        if (was[from] != id && o.in && o.life == life && o.kind == CAR && exists(o.e)) was[from] = id, setStation(o.e, what == kRadio ? nextCar(playsAs(stationOf(o.e))) : 0);
        return true;
    }
    if (what >= kTeam) {  // one of your people gets a side, or a weapon, from a friend
        if (was[from] == id || !o.in || o.life != life || o.kind != PERSON || !exists(o.e) || fallen(o.e) || !mayTouch(o.e)) return true;
        was[from] = id;
        const Item* const w = itemOf(WEAPONS, weapon);
        if (what == kArm) { if (!weapon || (w && w->ok && !hidden(*w))) arm(o.e, weapon); }
        else setTeam(o.e, what - kTeam, exists(g_puppets[from].e) ? g_puppets[from].e : me());
        return true;
    }
    if (what) {
        if (was[from] != id && o.in && o.life == life) was[from] = id, tuneSet(o.e, what == 2);
        return true;
    }
    Device* const d = o.in && o.life == life ? device(o.e) : nullptr;
    if (!d || d->job != J_BUTTON) return true;
    d->fuse = std::max(d->fuse, t + 250);
    if (was[from] != id) was[from] = id, d->on = !d->on;
    return true;
}
bool hearHold(int from, net::In in, ULONGLONG t) {
    const uint8_t who = in.get<uint8_t>(), slot = in.get<uint8_t>(), life = in.get<uint8_t>(), lease = in.get<uint8_t>();
    const uint32_t ms = in.get<uint32_t>();
    Place p;
    if (!getPlace(in, &p) || slot >= kShared) return false;
    if (std::fabs(p.at.x) > 20000 || std::fabs(p.at.y) > 20000 || p.at.z < -500 || p.at.z > 5000) return false;  // out of the world: nobody would find it again
    if (who != g_net.slot()) return true;
    Own& o = g_own[slot];
    if (!o.in || o.life != life || !exists(o.e) || (o.overFor == from && o.over == lease)) return true;
    if (o.holder >= 0 && o.holder != from && t - o.heldAt < 600) return true;  // somebody else has it
    if (o.holder == from && o.lease == lease && int32_t(ms - o.heldMs) <= 0) return true;
    if (g_held.e == o.e || drivenCar() == o.e) return true;  // you have it yourself
    if (o.holder < 0) {
        if (o.stuck || rootOf(o.e) != o.e) return true;  // only the root is moved
        freeze(o.e, false);
        o.wild = t;
        const Entity at = o.kind == CAR ? VEHICLE::GET_PED_IN_VEHICLE_SEAT(o.e, -1) : Entity{};
        if (exists(at) && !(at == me()) && friendAt(at) < 0 && !mine(at) && !gamesOwn(at)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(at, FALSE, FALSE);
    }
    o.holder = from;
    o.lease = lease;
    o.heldMs = ms;
    o.heldAt = t;
    o.goal = p;
    if (p.flags & P_LETGO) {
        o.over = lease;
        o.overFor = uint8_t(from);
        o.holder = -1;
        if (p.flags & P_FREEZE) {
            if (o.kind != PERSON) put(o.e, p.at, p.ax);
            freeze(o.e, true);
        } else if (o.kind != PERSON || (p.flags & P_LIMP)) {
            ENTITY::SET_ENTITY_VELOCITY(o.e, atMost(p.v, 60.f));
            if (o.kind != PERSON) spin(o.e, axesOf(o.e), p.w);
        }
    }
    return true;
}
void wheelsAgree(const Entity& seat);
bool hearDrive(int from, net::In in, ULONGLONG t) {
    const uint8_t who = in.get<uint8_t>(), slot = in.get<uint8_t>(), life = in.get<uint8_t>(), keys = in.get<uint8_t>();
    if (!in.ok || slot >= kShared) return false;
    if (who != g_net.slot() || !g_own[slot].in || g_own[slot].life != life) return true;
    for (Driver& d : g_drivers) if (d.from == from && d.slot == slot) { d.keys = keys; d.at = t; return true; }
    if (g_drivers.size() < 16) {
        g_drivers.push_back({uint8_t(from), slot, keys, t, 0, {}});
        wheelsAgree(g_own[slot].e);
    }
    return true;
}
bool hearCarry(int from, net::In in, ULONGLONG t);  // carry.h
void carryAll(ULONGLONG t);
void carryOver();
bool hearHurt(int from, net::In in, ULONGLONG t);  // hurt.h
bool hearShot(int from, net::In in, ULONGLONG t);
bool hearPaint(int from, net::In in);
void hurtTick(ULONGLONG t);
bool hearSky(int from, net::In in);  // peers.h
bool hearRace(int from, net::In in, ULONGLONG t);  // races.h
bool hearVisit(int from, net::In in);  // places.h
bool hearArea(int from, net::In in);   // areaa.h
bool hearRoll(int from, net::In in) {
    const uint32_t session = in.get<uint32_t>(), no = in.get<uint32_t>();
    uint8_t bits[32];
    if (!in.bytes(bits, 32)) return false;
    if (g_senders[from].session != session) {  // another player in that place, or the same one anew
        forgetThings(from);
        g_senders[from].session = session;
    } else if (int32_t(no - g_senders[from].roll) <= 0) return true;
    g_senders[from].roll = no;
    for (int i = 0; i < kShared; ++i) {
        Copy& c = g_copies[from][i];
        const bool is = (bits[i / 8] >> (i % 8)) & 1;
        if (c.in && !is) g_cityEv.ownerGone += c.crowd && c.e.valid(), dropCopy(c);
        c.in = is;
    }
    return true;
}
void spareMe(const Vector3& at, ULONGLONG t);  // carry.h
bool hearBoom(int from, net::In in, ULONGLONG t) {
    const uint32_t id = in.get<uint32_t>();
    const uint8_t kind = in.get<uint8_t>();
    const Vector3 at = get3(in, 40000) + (g_double ? vec(kBeside, 0, 0) : vec0());
    const float power = in.get<float>();
    if (!in.ok || kind < 1 || kind > 4 || !(power >= 0 && power <= 10)) return false;
    Sender& s = g_senders[from];
    for (const uint32_t x : s.booms) if (x == id) return true;
    s.boomsLeft = std::min(24.f, s.boomsLeft + float(t - std::min(t, s.boomAt)) * .012f);
    s.boomAt = t;
    if (s.boomsLeft < 1) return true;  // it is said three times: perhaps the next time
    s.boomsLeft -= 1;
    s.booms[s.boom++ % 64] = id;
    if (kind < 3) spareMe(at, t);
    if (kind == 4 || size(at - ENTITY::GET_ENTITY_COORDS(me(), FALSE)) < 400) boomHere(kind, at, power);
    return true;
}
bool hearDupe(int from, net::In in, ULONGLONG t);  // dupegive.h
bool hearSkins(int from, net::In in);  // skin.h
void giveTick(ULONGLONG t);
void hearThings(ULONGLONG t) {
    std::vector<net::Heard> all;
    all.swap(g_net.heard);
    int bad = 0;
    for (const net::Heard& h : all) {
        if (h.from < 0 || h.from >= net::kSlots || !g_net.peers[h.from].in) continue;
        const net::In in{h.b.data(), h.b.size()};
        bool ok = false;
        switch (h.topic) {
            case S_ROLL: ok = hearRoll(h.from, in); break;
            case S_WHAT: ok = hearWhat(h.from, in); break;
            case S_PLACES: ok = hearPlaces(h.from, in, t); break;
            case S_TIES: ok = hearTies(h.from, in); break;
            case S_HOLD: ok = hearHold(h.from, in, t); break;
            case S_BOOM: ok = hearBoom(h.from, in, t); break;
            case S_DRIVE: ok = hearDrive(h.from, in, t); break;
            case S_SKY: ok = hearSky(h.from, in); break;
            case S_SPRAY: ok = hearMarks(h.from, in); break;
            case S_PRESS: ok = hearPress(h.from, in, t); break;
            case S_HURT: ok = hearHurt(h.from, in, t); break;
            case S_SHOT: ok = hearShot(h.from, in, t); break;
            case S_PAINT: ok = hearPaint(h.from, in); break;
            case S_POSE: ok = hearPose(h.from, in); break;
            case S_CARRY: ok = hearCarry(h.from, in, t); break;
            case S_RACE: ok = hearRace(h.from, in, t); break;
            case S_VISIT: ok = hearVisit(h.from, in); break;
            case S_DUPE: ok = hearDupe(h.from, in, t); break;
            case S_SIZE: ok = hearSize(h.from, in); break;
            case S_AREA: ok = hearArea(h.from, in); break;
            case S_SKIN: ok = hearSkins(h.from, in); break;
            case S_NEED: {
                net::In n = in;
                ok = true;
                if (n.get<uint8_t>() != g_net.slot()) break;
                while (n.n) {
                    const uint8_t i = n.get<uint8_t>();
                    if (i < kShared) g_own[i].again = std::max(1, g_own[i].again), g_own[i].next = 0, g_own[i].placed = false, g_own[i].look = 0;
                }
                break;
            }
        }
        bad += !ok;
    }
    static int said = 0;
    if (bad && said++ < 10) logf("things: %d messages from friends made no sense", bad);
}

// ---- Moving ----
void friendsButtons(const std::function<void(const Entity&)>& see) {
    if (!together() || g_double) return;
    for (const auto& all : g_copies) for (const Copy& c : all) if (c.job && c.d.job == J_BUTTON && c.e.valid()) see(c.e);
}
void friendsSets(const std::function<void(const Set&)>& see) {
    if (!together()) return;
    for (const auto& all : g_copies) for (const Copy& c : all)
        if (c.kind == PROP && c.e.valid() && programmes(c.key) && exists(c.e)) see({c.e, c.key, c.job && c.d.job == J_SET ? int(c.d.s[0]) : 0, c.job && c.d.job == J_SET ? int(c.d.s[1]) : 0});
}
uint32_t g_pressWeapon = 0, g_pressId = uint32_t(GetTickCount64());
void friendsItems(const std::function<void(const Entity&, const Device&)>& see) {
    if (!together() || g_double) return;
    for (const auto& all : g_copies) for (const Copy& c : all) if (c.job && c.d.job == J_ITEM && c.e.valid()) see(c.e, c.d);
}
void pressFar(const Entity& e, bool anew, uint8_t what) {  // what: 0 a button, 1 a set's next station, 2 a set off, then kTeam and kArm
    uint32_t& id = g_pressId;
    static ULONGLONG next = 0;
    const ULONGLONG t = GetTickCount64();
    const Ref r = refOf(e);
    if (r.who >= net::kSlots || (!anew && t < next)) return;
    if (anew) ++id;
    next = t + 70;
    net::Out o;
    o.put(id).put(r.who).put(r.slot).put(g_copies[r.who][r.slot].life).put(what);
    if (what == kArm) o.put(g_pressWeapon);
    say(S_PRESS, o);
    if (what) say(S_PRESS, o), say(S_PRESS, o);  // only said now: three times, in case one gets lost
}
uint32_t askFar(const Entity& e, int* who) {  // laid.h
    const Ref r = refOf(e);
    *who = r.who < net::kSlots ? int(r.who) : -1;
    if (*who >= 0) pressFar(e, true, kTake);
    return g_pressId;
}
void toFar(const Entity& e, int team, uint32_t weapon) {
    g_pressWeapon = weapon;
    pressFar(e, true, team >= 0 ? uint8_t(kTeam + team) : kArm);
}
void copiesOf(int team, std::vector<Entity>* v) {
    if (!together()) return;
    for (const auto& all : g_copies) for (const Copy& c : all) if (c.kind == PERSON && c.team == team && c.e.valid() && exists(c.e)) v->push_back(c.e);
}
void copyRadios(std::vector<std::pair<Entity, int>>* v) {
    if (!together()) return;
    for (const auto& all : g_copies) for (const Copy& c : all) if (c.kind == CAR && c.radio && !c.wreck && c.e.valid() && exists(c.e)) v->push_back({c.e, c.radio});
}
void playersHere(std::vector<Entity>* v) {
    if (together()) for (const auto& p : g_puppets) if (p.e.valid() && !p.unseen && exists(p.e)) v->push_back(p.e);
}
void ownNow(const Entity& e) {
    const Ref r = refOf(e);
    if (r.who == kOwn) g_own[r.slot].crowd = false;
}
bool follow(const Entity& e, const Place& p, ULONGLONG heard, ULONGLONG t, ULONGLONG* wild, Vector3* v, Vector3* w) {  // false: it was put there
    const float age = within(float(t - std::min(t, heard)) / 1000, 0, .25f);
    const Axes is = axesOf(e), ax = turned(p.ax, p.w * age);
    const Vector3 to = p.at + p.v * age, off = to - outOf(e, vec0()), turn = turnTo(is, ax);
    const float far_ = size(off);
    if (far_ < .5f && size(turn) < .6f) *wild = t;
    if (!*wild) *wild = t;
    if (!finite(off) || far_ > 4 + size(p.v) * .5f || t - *wild > 900 || ((far_ > .02f || size(turn) > .02f) && fall::cant(e))) {
        put(e, to, ax);
        ENTITY::SET_ENTITY_VELOCITY(e, p.v);
        *wild = t;
        return false;
    }
    *v = p.v + atMost(off * 8.f, 15.f);
    *w = atMost(p.w + turn * 8.f, 20.f);
    return true;
}
void stuckOn(Copy& c, ULONGLONG t) {
    const Entity up = thingOf(c.up);
    if (c.upNew && up == c.on && up.valid() && c.weld.kind == L_WELD && c.weld.a == c.e) {  // only turned, as a turret that follows an aim: no letting go in between
        c.upNew = false;
        c.weld.la = c.la, c.weld.way = c.way;
        stick(c.weld);
        c.weld.look = t + 150;
        return;
    }
    if (c.upNew || !(up == c.on)) {
        c.upNew = false;
        if (c.on.valid()) {
            ENTITY::DETACH_ENTITY(c.e, TRUE, TRUE);
            wake(c.e);
            c.still = false;
        }
        c.on = up;
        if (!up.valid() || up == c.e || rootOf(up) == c.e) return;  // never on itself, or in a ring
        c.still = false;
        Link l;
        l.kind = L_WELD;
        l.a = c.e;
        l.b = up;
        l.la = c.la;
        l.way = c.way;
        ENTITY::FREEZE_ENTITY_POSITION(c.e, FALSE);
        stick(l);
        l.look = t + 150;
        c.weld = l;
    }
    if (!c.on.valid()) return;
    if (c.weld.kind == L_WELD) return checkWeld(c.weld, t);
    Vector3 v, w;  // the game doesn't stick it: it is kept there instead
    Place p;
    p.at = outOf(up, c.la);
    p.ax = outside(c.way, axesOf(up));
    p.v = speedOf(rootOf(up));
    p.w = vec0();
    if (follow(c.e, p, t, t, &c.wild, &v, &w)) ENTITY::SET_ENTITY_VELOCITY(c.e, v), spin(c.e, axesOf(c.e), w);
}
void beamOf(int who, const Vector3& to) {  // a friend's physics gun
    if (who < 0 || who >= net::kSlots || !exists(g_puppets[who].e) || g_puppets[who].unseen) return;
    const Vector3 a = ENTITY::GET_ENTITY_COORDS(g_puppets[who].e, FALSE) + vec(0, 0, .25f);
    if (std::min(size(a - g_view.eye), size(to - g_view.eye)) > 120.f) return;
    Vector3 p[9];
    for (int i = 0; i < 9; ++i) p[i] = a + (to - a) * (i / 8.f) + vec(0, 0, std::sin(i / 8.f * 3.14159f) * .15f);
    stroke(p, 9, .003f, 0x9FE8FFFFu);
    shineAt(to, .8f, .6f);
}
void moveCopy(int who, int slot, Copy& c, ULONGLONG t, const Entity& drive) {
    if (!exists(c.e)) {  // a save was loaded, or the game took it
        letGo(c.e, c.kind, c.model);  // should it come back, a new one is there by then
        unref(c.e, {uint8_t(who), uint8_t(slot)});
        c.e = c.on = Entity{};
        c.loan = 0;
        c.again = t + 1500;
        return;
    }
    if (c.looks) {
        c.looks = false;
        if (c.kind == PROP) OBJECT::SET_OBJECT_TINT_INDEX(c.e, c.tint);
        if (c.alpha >= 255) ENTITY::RESET_ENTITY_ALPHA(c.e);
        else ENTITY::SET_ENTITY_ALPHA(c.e, c.alpha, FALSE);
    }
    if (c.job) {
        c.d.e = c.e;
        if (c.d.job != J_DYNAMITE) doJob(c.d, t);
        else if (c.d.fuse && t / 120 % 2) shineAt(outOf(c.e, vec(0, 0, .3f)), .5f, 1.f);
    }
    // ---- On loan
    const int use = g_held.e == c.e ? 1 : drive == c.e ? 2 : 0;
    if (use) {
        if (!c.loan) {
            ++c.lease;
            c.since = t;
            c.freeze = false;
            c.still = false;
            c.pose = Pose{};
            if (c.kind != PERSON) wake(c.e);
            if (c.kind == PROP) ENTITY::SET_ENTITY_HAS_GRAVITY(c.e, TRUE);
        }
        c.loan = use;
        c.back = 0;
        if (c.p.holder == g_net.slot()) c.since = 0;
        else if (!c.since) c.since = t;  // lost, as after a gap in the line or a pause: its owner's game has as long as at first to say yes again
        if (c.since && t - c.since > 2500) {  // the owner, or somebody else, has it
            const std::string by = c.p.holder < net::kSlots ? nameOf(c.p.holder) : nameOf(who);
            if (use == 1) g_held = Held{}, g_noGrab = true, notify((by + " has hold of that").c_str());
            else {
                int free = -1;
                for (int i = VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(c.e); i-- > 0;) if (VEHICLE::IS_VEHICLE_SEAT_FREE(c.e, i)) free = i;
                if (free >= 0) PED::SET_PED_INTO_VEHICLE(me(), c.e, free);
                else TASK::CLEAR_PED_TASKS_IMMEDIATELY(me(), FALSE, FALSE);
                notify((by + " is driving").c_str());
            }
            c.loan = 0;
            c.wild = 0;
            return;
        }
        if (t >= c.told) {
            c.told = t + 50;
            tellLoan(who, slot, c, placeOf(c.e, c.kind), t);
        }
        return;
    }
    if (c.loan) {  // just let go
        c.loan = 0;
        c.back = t;
        c.told = 0;
        if (c.freeze) ENTITY::SET_ENTITY_VELOCITY(c.e, vec0()), ENTITY::FREEZE_ENTITY_POSITION(c.e, TRUE);
    }
    if (c.back) {
        if (t - c.back < 260) {
            if (t < c.told) return;
            c.told = t + 60;
            Place p = placeOf(c.e, c.kind);
            p.flags |= uint8_t(P_LETGO | (c.freeze ? P_FREEZE : 0));
            return tellLoan(who, slot, c, p, t);
        }
        if (t - c.back < 900) return;  // until the owner's word about it comes back
        c.back = 0;
        c.wild = 0;
        c.still = false;
        if (c.kind == PROP) ENTITY::SET_ENTITY_HAS_GRAVITY(c.e, FALSE);
        if (c.freeze) ENTITY::FREEZE_ENTITY_POSITION(c.e, FALSE);
    }
    // ---- Where its owner has it
    if (c.p.holder != kNobody && c.p.holder != g_net.slot()) beamOf(c.p.holder, ENTITY::GET_ENTITY_COORDS(c.e, FALSE));
    if (c.up.who != kNobody || c.on.valid() || c.upNew) {
        stuckOn(c, t);
        if (c.up.who != kNobody) return;
    }
    if (c.kind == CAR && c.siren != c.wails) {
        c.wails = c.siren;
        vh::invoke<void>(0xBF8DB1700AE93DC1ull, c.e, c.siren ? TRUE : FALSE);  // SET_VEHICLE_SIREN
    }
    if (c.kind == PERSON && c.car.who != kNobody) {  // in a vehicle
        const Entity car = thingOf(c.car);
        if (!car.valid() || t < c.enter || c.seat >= VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(car) || VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, c.seat) == c.e) return;
        c.enter = t + 700;
        if (PED::GET_VEHICLE_PED_IS_USING(me(), FALSE) == car && !PED::IS_PED_IN_VEHICLE(me(), car, FALSE, FALSE, FALSE)) return;  // you're getting in: perhaps in this very seat
        if (!VEHICLE::IS_VEHICLE_SEAT_FREE(car, c.seat)) return;
        c.inside = true;
        PED::SET_PED_INTO_VEHICLE(c.e, car, c.seat);
        if (c.seat == -1) VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);
        return;
    }
    if (!c.placed) return;
    if (c.inside) {  // and out
        c.inside = false;
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(c.e, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(c.e, c.p.at, FALSE, FALSE, TRUE, 0);
        c.gait = -1;
    }
    if (c.kind == PERSON && c.weapon != c.armed) {
        c.armed = c.weapon;
        const Item* const w = itemOf(WEAPONS, c.weapon);
        if (w && w->ok && !hidden(*w)) g_builds.push_back([who, slot, gun = c.weapon] {  // the one that was looked at, whatever is said meanwhile
            const Copy& k = g_copies[who][slot];
            const char* why = "";
            if (k.e.valid() && exists(k.e)) giveWeapon(k.e, gun, &why);
        });
        else WEAPON::SET_CURRENT_PED_WEAPON(c.e, kFist, TRUE, 0, FALSE, FALSE, 0);
    }
    if (c.kind == PERSON && (c.p.flags & P_POSE)) return c.limp = true, copyPose(c.e, c.pose, c.p.at, std::atan2(-c.p.ax.f.x, c.p.ax.f.y), t);
    if (c.kind == PERSON) {
        if (c.pose.since) letPose(c.e, c.pose);
        net::State s;
        s.at[0] = c.p.at.x, s.at[1] = c.p.at.y, s.at[2] = c.p.at.z;
        s.speed[0] = c.p.v.x, s.speed[1] = c.p.v.y, s.speed[2] = c.p.v.z;
        s.heading = std::atan2(-c.p.ax.f.x, c.p.ax.f.y);
        s.flags = uint16_t((c.p.flags & P_LIMP ? net::LIMP : 0) | (c.p.flags & P_DEAD ? net::DEAD : 0) | (c.p.flags & P_AIR ? net::IN_AIR : 0));
        return movePed(c.e, c, s, c.heard, t, g_step);
    }
    if (c.p.flags & P_STILL) {
        if (c.still && size(outOf(c.e, vec0()) - c.p.at) < .05f && size(turnTo(axesOf(c.e), c.p.ax)) < .05f) return;
        const float off = size(c.p.at - outOf(c.e, vec0())), turn = size(turnTo(axesOf(c.e), c.p.ax));
        if ((off < .06f && turn < .06f) || off > 4) {
            put(c.e, c.p.at, c.p.ax);
            ENTITY::SET_ENTITY_VELOCITY(c.e, vec0());
            ENTITY::FREEZE_ENTITY_POSITION(c.e, TRUE);
            c.still = true;
            return;
        }
    }
    if (c.still) {
        c.still = false;
        wake(c.e);
        if (c.kind == PROP) ENTITY::SET_ENTITY_HAS_GRAVITY(c.e, FALSE);
    }
    Vector3 v, w;
    if (!follow(c.e, c.p, c.heard, t, &c.wild, &v, &w)) return;
    ENTITY::SET_ENTITY_VELOCITY(c.e, v);
    const Axes is = axesOf(c.e);
    if (g_spinWay < 2) spin(c.e, is, w);
    else if (size(turnTo(is, c.p.ax)) > .02f) ENTITY::SET_ENTITY_ROTATION(c.e, angles(turned(is, turnTo(is, c.p.ax) * .3f)), 2, TRUE);
}
std::vector<Entity> stuckWith(const Entity& e) {  // of friends' things, as they are stuck together here
    const Entity r = rootOf(e);
    std::vector<Entity> v{e};
    if (!(r == e)) v.push_back(r);
    for (auto& one : g_copies)
        for (const Copy& c : one)
            if (c.on.valid() && c.e.valid() && exists(c.e) && !has(v, c.e) && rootOf(c.e) == r) v.push_back(c.e);
    return v;
}
void othersPass(ULONGLONG t) {  // friends' wheels and what they are on, as nohit.h does for yours
    static std::vector<Through> all;
    if (t >= g_othersPass) {
        g_othersPass = t + 250;
        all.clear();
        for (int w = 0; w < net::kSlots; ++w) {
            if (!g_net.peers[w].in) continue;
            for (const auto& part : g_senders[w].ties)
                for (const Tie& x : part) {
                    if (!x.nohit || x.b.who == kNobody) continue;
                    const Entity a = thingOf(x.a), b = thingOf(x.b);
                    if (!a.valid() || !b.valid() || all.size() >= kMostThrough) continue;
                    if (x.whole) throughAll(a, b, outOf(a, x.la), stuckWith(a), stuckWith(b), &all);
                    else all.push_back({a, b});
                }
        }
    }
    for (const Through& x : all) if (exists(x.a) && exists(x.b)) letPass(x.a, x.b);
}
void thingsMove(ULONGLONG t) {  // each frame, before the tools: yours that friends have on loan, and the copies
    if (!together()) return;
    carryAll(t);
    hurtTick(t);
    quietCity(t);
    const Entity drive = drivenCar();
    for (Own& o : g_own) {
        if (!o.in || o.holder < 0 || !exists(o.e)) continue;
        if (t - o.heldAt > 1200 || g_held.e == o.e || drive == o.e || !g_net.peers[o.holder].in) {  // not heard of any more
            o.holder = -1;
            continue;
        }
        Vector3 v, w;
        beamOf(o.kind == CAR ? -1 : o.holder, ENTITY::GET_ENTITY_COORDS(o.e, FALSE));
        if (o.kind == PERSON) {
            if ((o.goal.flags & P_LIMP) && !PED::IS_PED_RAGDOLL(o.e)) knock(o.e);
            ENTITY::SET_ENTITY_VELOCITY(o.e, o.goal.v + atMost((o.goal.at - ENTITY::GET_ENTITY_COORDS(o.e, FALSE)) * 6.f, 20.f));
            continue;
        }
        if (!follow(o.e, o.goal, o.heldAt, t, &o.wild, &v, &w)) continue;
        Body& b = *body(o.e);
        if (!b.light) continue;
        b.v = v;
        b.w = w;
        b.light *= .02f;
        b.still = 0;
        if (size(v) > .05f) PHYSICS::ACTIVATE_PHYSICS(o.e);
    }
    for (int w = 0; w < net::kSlots; ++w) {
        if (!g_net.peers[w].in) continue;
        for (int i = 0; i < kShared; ++i) if (g_copies[w][i].e.valid()) moveCopy(w, i, g_copies[w][i], t, drive);
    }
    throughOthers(t);
    othersPass(t);
    for (int w = 0; w < net::kSlots; ++w) {
        if (!g_net.peers[w].in) continue;
        for (const auto& part : g_senders[w].ties)
            for (const Tie& x : part) {
                const Entity a = thingOf(x.a), b = x.b.who == kNobody ? Entity{} : thingOf(x.b);
                if (!a.valid() || (x.b.who != kNobody && !b.valid())) continue;
                if (!x.color) continue;
                Link l;
                l.kind = x.slack ? L_ROPE : L_BAR;
                l.a = a;
                l.b = b;
                l.la = x.la;
                l.lb = x.lb;
                l.len = x.len;
                l.thick = x.thick;
                l.color = x.color;
                drawLink(l);
                if (x.wheels && &x != part.data() && !b.valid() && size(x.lb - g_view.eye) < 90) {
                    const Vector3 top[2] = {(&x)[-1].lb, x.lb};
                    stroke(top, 2, within(.03f / std::max(1.f, size(x.lb - g_view.eye)), .0012f, .012f), x.color);
                }
            }
    }
}

// ---- A friend's keys on a seat of yours, and yours on a friend's ----
Entity g_keyOf;  // whose key is asked for: set by the tools
int driverKeys(const Entity& e, int* from = nullptr) {  // of whoever sits on what this hangs together with
    const ULONGLONG t = GetTickCount64();
    int keys = 0;
    for (Driver& d : g_drivers) {
        if (t - d.at > 500 || !exists(g_own[d.slot].e)) continue;
        if (t >= d.look) d.look = t + 500, d.all = tiedTo(g_own[d.slot].e);
        if (has(d.all, e)) keys |= d.keys, from ? void(*from = d.from) : void();
    }
    return keys;
}
void tellDrive(ULONGLONG t) {
    static ULONGLONG next = 0;
    Entity on;
    if (t < next || !seatRef(&on)) return;
    const Ref r = refOf(on);
    if (r.who >= net::kSlots) return;
    next = t + 60;
    const bool may = gameInFront() && !g_open && !photoOn();
    net::Out o;
    auto down = [&](int vk, int bit) { return uint8_t(may && GetAsyncKeyState(vk) < 0 ? bit : 0); };
    o.put(r.who).put(r.slot).put(g_copies[r.who][r.slot].life).put(uint8_t(down('W', 1) | down('S', 2) | down('A', 4) | down('D', 8)));
    say(S_DRIVE, o);
}

// ---- Each frame, from friendsTick ----
void thingsTick(ULONGLONG t) {
    if (!g_session) {
        LARGE_INTEGER c;
        QueryPerformanceCounter(&c);
        g_session = uint32_t(c.QuadPart) | 1;
        g_rollAgain = 3;
        g_net.echo = [](uint8_t topic, const std::vector<uint8_t>& b) {
            if (g_double && topic != S_HOLD && topic != S_DRIVE && topic != S_HURT && topic != S_SKY && topic != S_CARRY && topic != S_NEED && topic != S_RACE && topic != S_DUPE && g_echo.size() < 3000) g_echo.push_back({GetTickCount64() + 1500, topic, b});
        };
    }
    hearThings(t);
    if (g_double && g_double->role() == net::IN_GAME) {
        size_t n = 0;
        while (n < g_echo.size() && t >= g_echo[n].at) g_double->say(g_echo[n].topic, g_echo[n].b), ++n;
        g_echo.erase(g_echo.begin(), g_echo.begin() + long(n));
        g_double->heard.clear();
    }
    static uint8_t lives[net::kSlots] = {};
    for (int i = 0; i < net::kSlots; ++i) {
        const bool other = g_net.peers[i].in && lives[i] != g_net.peers[i].life;  // somebody else has that place now
        if (other) lives[i] = g_net.peers[i].life;
        if ((!g_net.peers[i].in || other) && g_senders[i].session) forgetThings(i);
    }
    g_drivers.erase(std::remove_if(g_drivers.begin(), g_drivers.end(), [&](const Driver& d) { return t - d.at > 1500 || !g_net.peers[d.from].in; }), g_drivers.end());
    tellThings(t);
    giveTick(t);
    tellDrive(t);
    makeCopies(t);
}
