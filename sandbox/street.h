// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Copies of people and vehicles among those who are there already. Included by things.h; who is ours at all is in ours.h.
//
// Why people stood on each other's heads: a copy made inside somebody is lifted onto them by the game. With your double (as it was in race5) its copies of the
// street were put 3 m beside their originals, at the originals' heights, so each landed in the next one of your own. With a friend the same happens at 0 m:
// two games that come together have the same people on the same spots (those who always stand there, and the parked cars), and the copies of the friend's
// were made inside your own city's people and cars. So a copy of what belongs to a friend's city is made only where there is room: not in somebody of your own
// city, and not where you are. It waits, unseen, until there is; your own go by themselves as soon as nobody looks (crowd.h). Copies that get into somebody
// later (they are put where their owner has them) go through them, instead of one being lifted onto the other's head or you being pushed away.
struct Stray { Entity e; Kind kind; uint64_t model; ULONGLONG next, until; };
std::vector<Stray> g_strays;  // was a copy, and is to be gone
void letGo(const Entity& e, Kind kind, uint64_t model) {
    if (!e.valid() || !model) return;
    const ULONGLONG t = GetTickCount64();
    if (g_strays.size() > 600) g_strays.erase(g_strays.begin());
    g_strays.push_back({e, kind, model, t + 300, t + 10000});
}
bool copyThere(const Entity& e) {
    for (const auto& all : g_copies) for (const Copy& c : all) if (c.e == e) return true;
    return false;
}
void clearStrays(ULONGLONG t, bool on, bool loading) {  // each frame, with friends or not
    if (!loading) forgetGone(t);
    if (loading) g_weMade.clear(), g_makes = 0;  // the load takes it all, and the numbers are given out anew
    if (!on || loading) return g_strays.clear();  // a load takes them along, and in the story nothing is taken away
    static int said = 0;
    for (size_t i = 0; i < g_strays.size();) {
        Stray& s = g_strays[i];
        if (t < s.next) { ++i; continue; }
        s.next = t + 300;
        const bool there = exists(s.e);
        if ((!there && t > s.until) || (there && (copyThere(s.e) || mine(s.e) || keyOf(s.e) != s.model || refOf(s.e).who != kNobody ||
                                                  (s.kind != PROP && !ofOurScript(s.e) && !weMade(s.e))))) {  // long gone, or somebody else by now: of the mod's, or of the city or the story (props are no city people: made by makeThing, never in g_weMade)
            g_strays.erase(g_strays.begin() + long(i));
            continue;
        }
        if (there) {
            if (t > s.until - 8500 && said++ < 5) logf("things: a copy was still there after it was taken away: once more");
            if (removeIt(s.e, s.kind)) s.until = std::max(s.until, t + 5000);
        }
        ++i;
    }
}

void whereTheyStand(ULONGLONG t) {  // asked for dozens of copies at once, and each frame: at most every 100 ms
    if (t - g_streetAt < 100) return;
    g_streetAt = t;
    for (size_t i = g_street.size(); i-- > 0;)
        if (exists(g_street[i].e)) g_street[i].at = ENTITY::GET_ENTITY_COORDS(g_street[i].e, FALSE);
        else g_street.erase(g_street.begin() + long(i));
}
bool noRoom(Copy& c, const Vector3& at, const Axes& ax, ULONGLONG t) {  // to make it there now
    if (c.kind == PROP || c.up.who != kNobody || (c.kind == PERSON && c.car.who != kNobody)) return false;
    const bool car = c.kind == CAR;
    auto in = [&](const Vector3& who, bool isCar) {
        const Vector3 d = who - at;
        if (std::fabs(d.z) > 2) return false;
        return car ? std::fabs(dot(d, ax.f)) < (isCar ? 4.f : 3.f) && std::fabs(dot(d, ax.r)) < (isCar ? 1.7f : 1.5f) : d.x * d.x + d.y * d.y < .36f;
    };
    const Vector3 you = ENTITY::GET_ENTITY_COORDS(me(), FALSE), d = you - at;
    bool is;
    if (car) {  // you in the car's own size, and a little more
        const Sizes s = sizesOf(c.key);
        const float f = dot(d, ax.f), r = dot(d, ax.r);
        is = std::fabs(d.z) < 2 && f > s.lo.y - .3f && f < s.hi.y + .3f && r > s.lo.x - .3f && r < s.hi.x + .3f;
    } else is = in(you, false);
    if (c.crowd && !is) whereTheyStand(t);
    if (c.crowd) for (size_t i = 0; i < g_street.size() && !is; ++i) is = g_street[i].car == car && in(g_street[i].at, car);
    if (!is) return c.waits = 0, false;
    if (!c.waits) c.waits = t;
    return c.crowd || t - c.waits < 3000;  // what a friend made has to come some time
}
void dropCopy(Copy& c);
void throughOthers(ULONGLONG t) {  // each frame: it holds for one
    struct Body { Entity e; Vector3 at; Copy* copy; bool city; };
    static std::vector<Body> all;
    all.clear();
    auto add = [&](const Entity& e, Copy* copy, bool city = false) { if (e.valid() && exists(e)) all.push_back({e, ENTITY::GET_ENTITY_COORDS(e, FALSE), copy, city}); };
    for (auto& one : g_copies) for (Copy& c : one) if (c.kind == PERSON && c.e.valid() && c.car.who == kNobody && !c.loan) add(c.e, &c);
    if (all.empty()) return;
    const size_t copies = all.size();
    add(me(), nullptr);
    playersHere(&g_bodiesHere);
    for (const Entity& e : g_bodiesHere) add(e, nullptr);
    g_bodiesHere.clear();
    whereTheyStand(t);
    for (const Stands& s : g_street) if (!s.car) all.push_back({s.e, s.at, nullptr, true});  // at most 100 ms old: no question for each of them each frame
    for (size_t i = 0; i < copies; ++i) {
        bool in = false;
        for (size_t k = i + 1; k < all.size(); ++k) {
            const float x = all[i].at.x - all[k].at.x, y = all[i].at.y - all[k].at.y;
            if (x * x + y * y < .36f && std::fabs(all[i].at.z - all[k].at.z) < 2.1f) ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(all[i].e, all[k].e, TRUE), in |= all[k].city;
        }
        Copy& c = *all[i].copy;
        if (!in || !c.crowd) c.inside_ = 0;
        else if (!c.inside_) c.inside_ = t;
        else if (t - c.inside_ > 1200) c.inside_ = 0, c.again = t + 300, ++g_cityEv.inside, dropCopy(c);  // not just passing: it waits unseen, as if not made yet
    }
}
