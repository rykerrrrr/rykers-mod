// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// People on a mounted map (off unless turned on: the map's page). Included by mapents.h, inside namespace maplife. Where the map has a spot for a person, one of
// GTA's own passers-by comes: picked from the menu's list by chance, never a likeness of whoever the map had there, no speech, no scene. They wander on the
// map's walk mesh (<map>.rnav, nav.h; navgta.h gives the tasks); without one they stand. At most kPeople, near you only, taken away behind you and on leaving.
// They stand on the hidden slabs like people you made (walk.h g_guests), but are on no list of yours: no undo, no save, no friends.
namespace folk {
constexpr int kPeople = 8;
constexpr float kCome = 45, kGo = 70;
bool g_want = false;
struct One { int ent; Entity e; bool walks = false; };
std::vector<One> g_all;
std::atomic<bool> g_making{false};
ULONGLONG g_next = 0;
std::string g_why;
std::set<int> g_never;  // spots that don't work: over no floor, or their person died
bool g_mesh = false;

uint64_t anybody() {
    std::vector<uint64_t> v;
    for (const Item& i : g_tabs[PEOPLE].items)
        if (i.ok && !i.special && !hidden(i) && i.key && size_t(i.cat) < g_tabs[PEOPLE].cats.size() && (g_tabs[PEOPLE].cats[size_t(i.cat)] == "Shops" || g_tabs[PEOPLE].cats[size_t(i.cat)] == "Food & Bars" || g_tabs[PEOPLE].cats[size_t(i.cat)] == "Others")) v.push_back(i.key);
    return v.empty() ? 0 : v[size_t(noise::dice(0, float(v.size()) - .001f))];
}
void guests() {
    __if_exists(mfloor::g_guests) {
        mfloor::g_guests.clear();
        for (const One& o : g_all) mfloor::g_guests.push_back(o.e);
    }
}
void off(bool loading) {
    navgta::leave();
    if (!loading) for (const One& o : g_all) if (exists(o.e)) removeIt(o.e, PERSON);
    g_all.clear(), g_never.clear(), g_mesh = false, guests();
}
void begin(const std::wstring& path) {
    g_mesh = false, g_never.clear();
    if (!g_want || !mfloor::g_floor) return;
    char p[1024];  // navgta.h reads by a plain path
    if (!WideCharToMultiByte(CP_ACP, 0, path.c_str(), -1, p, sizeof p, nullptr, nullptr)) return;
    const char* why = navgta::load(p, mfloor::g_floor->bspCrc, mfloor::g_floor->bspBytes);
    g_mesh = !why;
    if (why) logf("map life: people stand where they are: %s", why);
}
void tick(mlife::World& w, const Vector3& at, ULONGLONG t) {
    if (!g_want || mfloor::g_step != mfloor::ON || together()) { if (!g_all.empty()) off(false); return; }
    for (size_t i = g_all.size(); i-- > 0;) {
        One& o = g_all[i];
        const bool there = exists(o.e), dead = there && PED::IS_PED_DEAD_OR_DYING(o.e, TRUE);
        if (there && !dead && size(ENTITY::GET_ENTITY_COORDS(o.e, FALSE) - at) < kGo) continue;
        if (dead) g_never.insert(o.ent);
        if (dead && size(ENTITY::GET_ENTITY_COORDS(o.e, FALSE) - at) < kCome) continue;
        if (there) removeIt(o.e, PERSON);
        g_all.erase(g_all.begin() + long(i));
    }
    guests();
    if (g_mesh) {
        const mcore::Floor& f = *mfloor::g_floor;
        navgta::tick(float(t % 100000000) / 1000, g.at, mfloor::kHip, [&](nav::P a, nav::P b) { return !mcore::ray(f, mcore::v3(a.x, a.y, a.z), mcore::v3(b.x, b.y, b.z), mcore::FRONT).any; });
    }
    if (t < g_next || g_making || g_all.size() >= size_t(kPeople)) return;
    g_next = t + 700;
    int best = -1;
    float near_ = kCome;
    for (size_t i = 0; i < w.e.size(); ++i) {
        if (w.e[i].c != mlife::C_PERSON || w.e[i].dead || stand::owns(int(i)) || g_never.count(int(i)) || std::any_of(g_all.begin(), g_all.end(), [&](const One& o) { return o.ent == int(i); })) continue;
        const float d = mcore::len(w.posOf(int(i)) - w.you.mid);
        if (d < near_ && d > 6) near_ = d, best = int(i);
    }
    if (best < 0) return;
    mcore::V to;
    const uint64_t key = anybody();
    if (!key || !g_host.ground(w.posOf(best), 1, 3, &to)) { g_never.insert(best); return; }
    g_making = true;
    g_builds.push_back([best, key, spot = toWorld(to), h = w.e[size_t(best)].heading * .017453293f, map = g.map] {
        Entity e;
        const char* why = "";
        const bool ok = loadModel(key) && make(false, key, spot + vec(0, 0, mfloor::kHip), h, &e, &why) && exists(e);
        if (ok && (!g.on || g.map != map || !g_want)) removeIt(e, PERSON);
        else if (ok) {
            One o{best, e};
            o.walks = g_mesh && navgta::take(e, navwalk::WANDER, nav::pt(0, 0, 0));
            if (!o.walks) PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(e, TRUE), TASK::TASK_STAND_STILL(e, -1);
            g_all.push_back(o), guests();
        } else g_never.insert(best);
        g_making = false;
    });
}
}  // namespace folk
