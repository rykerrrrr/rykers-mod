// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Dupes: what hangs together, copied and put down again. The Duplicator and the Dupe Saver. Included by tools.h after spray.h; the files and the tab are in builds.h.
//
// What is kept of each thing: its place and turn, frozen or not, weight, no gravity, colour, see-through, its job with all settings and keys, a vehicle's station and
// lock, the paint on it; and every tie between two of them, a pulley's wheels too. People stay out, and so do ties to the ground and what is a friend's.
// A vehicle's look is a preset of the game's (skin.h): the one the tool Skin put on, or else the one whose parts are those it had, found when it is put down.
// Its paint goes back on after that. Extras: no command is known that sets them, nor one that says whether an engine runs.
//
// Putting down: first whether all of it fits, then one thing after the other over many frames, every one held still; when all of them and their ties are there,
// the welds are waited for, and only then is anything let go.
struct Copied {
    Kind kind = PROP;
    uint64_t key = 0;
    std::string name;
    Vector3 off = {};  // as seen from the spot on the ground under it
    Axes ax = kUpright;
    bool frozen = false, job = false;
    Device d;
    float weight = 0;  // 0: its own
    bool floats = false, ok = true;  // ok false: your menu hasn't got it (builds.h)
    int tint = 0, alpha = 255, station = 0, locked = 0;
    std::string look;  // a mounted game's prop on this host: "hl2:name" (hl2props.h), drawn scaled and turned so
    float lookScale = 1;
    int lookTurn = 0;
    uint32_t skin = 0, paint[4] = {};  // a vehicle: its preset, 0 not known; its paint (skin.h)
    std::vector<uint32_t> parts;       // and the parts it had, to find its preset by
};
void skinRead(const Entity& car, uint32_t* preset, uint32_t* paint, std::vector<uint32_t>* parts);  // skin.h
void skinPut(const Entity& car, uint32_t preset, const uint32_t* paint, const std::vector<uint32_t>& parts);
struct CopiedLink { Link l; int a = 0, b = -1; };
struct CopiedMark { Mark m; int on = 0; };
struct Dupe {
    std::string name, by;  // by: a friend's
    std::vector<Copied> things;
    std::vector<CopiedLink> links;
    std::vector<CopiedMark> marks;
    int out = 0;  // of its things: can't be made here
    int lookOut = 0;  // of those: a prop of a game that isn't on this PC
    uint32_t id = 0;
    int64_t when = 0;  // which one of the server's it is
};
struct LeftOut { int people = 0, others = 0, ground = 0; };
Dupe g_copy, g_dupe;  // what the Duplicator holds, and the Dupe Saver
int g_dupeTurn = 0;   // by the mouse wheel, in steps of 15 degrees
constexpr float kDupeStep = .2617994f;
std::string dupeSize(const Dupe& d) {
    char m[80];
    snprintf(m, sizeof m, "%zu thing%s", d.things.size(), d.things.size() == 1 ? "" : "s");
    const std::string s = m;
    snprintf(m, sizeof m, ", %zu tie%s", d.links.size(), d.links.size() == 1 ? "" : "s");
    return d.links.empty() ? s : s + m;
}
template <typename See> void corners(const Sizes& s, See see) { for (int i = 0; i < 8; ++i) see(vec(i & 1 ? s.lo.x : s.hi.x, i & 2 ? s.lo.y : s.hi.y, i & 4 ? s.lo.z : s.hi.z)); }
Vector3 lesser(const Vector3& a, const Vector3& b) { return vec(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)); }
Vector3 larger(const Vector3& a, const Vector3& b) { return vec(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)); }
Sizes boxOf(const Dupe& d) {  // all of it, in its own directions
    Sizes b{vec(1e6f, 1e6f, 1e6f), vec(-1e6f, -1e6f, -1e6f)};
    for (const Copied& c : d.things) corners(sizesOf(c.key), [&](const Vector3& k) { const Vector3 p = c.off + c.ax.out(k); b.lo = lesser(b.lo, p), b.hi = larger(b.hi, p); });
    return b;
}

// ---- Copying ----
void addStanding(std::vector<Entity>& all) {  // what isn't tied, but stands on it: a car that is parked there, a crate
    for (int round = 0; round < 4; ++round) {
        Vector3 lo = vec(1e6f, 1e6f, 1e6f), hi = vec(-1e6f, -1e6f, -1e6f);
        for (const Entity& e : all) if (exists(e)) corners(sizesOf(keyOf(e)), [&](const Vector3& k) { const Vector3 p = outOf(e, k); lo = lesser(lo, p), hi = larger(hi, p); });
        bool more = false;
        for (const Thing& t : g_made) {
            if ((t.kind != PROP && t.kind != CAR) || !exists(t.e) || has(all, t.e) || all.size() > 260) continue;
            const Sizes s = sizesOf(keyOf(t.e));
            const Vector3 mid = outOf(t.e, (s.lo + s.hi) * .5f);
            if (mid.x < lo.x || mid.y < lo.y || mid.z < lo.z || mid.x > hi.x || mid.y > hi.y || mid.z > hi.z + 4) continue;
            float low = mid.z;
            corners(s, [&](const Vector3& k) { low = std::min(low, outOf(t.e, k).z); });
            const Vector3 way = (s.hi - s.lo) * .3f;
            bool on = false;
            for (int i = 0; i < 5 && !on; ++i) {  // under its middle, and towards its four corners
                Vector3 from = i ? outOf(t.e, (s.lo + s.hi) * .5f + vec(i & 1 ? way.x : -way.x, i & 2 ? way.y : -way.y, 0)) : mid;
                const Hit h = fall::ray(from, vec(from.x, from.y, low - .4f), t.e);
                on = h.any && h.e.valid() && has(all, h.e);
            }
            if (!on) continue;
            for (const Entity& e : tiedTo(t.e)) if (!has(all, e)) all.push_back(e);
            more = true;
        }
        if (!more) return;
    }
}
bool take(const Hit& h, bool standing_, Dupe* out, LeftOut* left) {  // standing_: what stands on it too, and its middle counts, not the spot that was clicked
    std::vector<Entity> all = tiedTo(h.e), got;
    if (standing_) addStanding(all);
    Dupe d;
    for (const Entity& e : all) {
        if (!exists(e)) continue;
        if (isPed(e)) { ++left->people; continue; }
        if (!mayTouch(e) || looseStandIn(e)) { ++left->others; continue; }
        Copied c;
        c.kind = isCar(e) ? CAR : PROP;
        c.key = keyOf(e);
        c.name = "Copy";
        for (const Thing& t : g_made) if (t.e == e && t.kind != LINK) c.name = t.name;
        c.off = outOf(e, vec(0, 0, 0));
        c.ax = axesOf(e);
        c.frozen = has(g_frozen, e);
        if (const Device* const j = device(e)) c.job = true, c.d = *j;
        const auto w = g_weights.find(e.a);
        if (w != g_weights.end()) c.weight = w->second;
        c.floats = fall::g_floats.count(e.a) != 0;
        if (c.kind == PROP) c.tint = OBJECT::GET_OBJECT_TINT_INDEX(e) & 255;
        else {
            c.station = stationOf(e);
            c.locked = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(e);
            if (c.locked < 2 || c.locked > 10) c.locked = 0;
            skinRead(e, &c.skin, c.paint, &c.parts);
        }
        c.alpha = ENTITY::GET_ENTITY_ALPHA(e);
        if (c.alpha < 25 || c.alpha > 255) c.alpha = 255;
        hl2::carried(e, &c.look, &c.lookScale, &c.lookTurn);
        d.things.push_back(c);
        got.push_back(e);
    }
    if (d.things.empty()) return notify("People and animals can't be copied, and nothing of the story"), false;
    const int n = int(got.size());
    auto at = [&](const Entity& e) { return int(std::find(got.begin(), got.end(), e) - got.begin()); };
    for (const Link& l : g_links) {
        const int a = at(l.a), b = l.b.valid() ? at(l.b) : -1;
        if (a >= n && (b < 0 || b >= n)) continue;
        if (a < n && b < n && (b >= 0 || l.kind == L_UPRIGHT)) d.links.push_back({l, a, b});
        else if (b < 0) ++left->ground;
    }
    for (const Mark& m : g_marks) if (m.on.valid() && at(m.on) < n) d.marks.push_back({m, at(m.on)});
    // As seen from the ground under it, with your front as its front
    const Vector3 back = vec(0, 0, -g_view.yaw);
    for (Copied& c : d.things) c.off = turned(c.off - h.at, back), c.ax = turned(c.ax, back);
    const Sizes box = boxOf(d);
    const Vector3 foot = vec(standing_ ? (box.lo.x + box.hi.x) / 2 : 0, standing_ ? (box.lo.y + box.hi.y) / 2 : 0, standing_ ? box.lo.z : std::min(0.f, box.lo.z));
    for (Copied& c : d.things) c.off = c.off - foot;
    for (CopiedLink& c : d.links) if (c.l.kind == L_PULLEY) c.l.line = turned(c.l.line - h.at, back) - foot, c.l.lineB = turned(c.l.lineB - h.at, back) - foot;  // its wheels hang in the world
    *out = d;
    return true;
}
void copyThis(const Hit& h) {  // the Duplicator
    if (!h.any || !h.e.valid()) return notify("Click on something first");
    LeftOut left;
    if (!take(h, false, &g_copy, &left)) return;
    notify(("Copied: " + dupeSize(g_copy) + ". Left click puts it down").c_str());
}

// ---- Putting down ----
struct Making { uint32_t group = 0; std::string name; size_t done = 0, all = 0, left[2] = {}; bool begun = false, stop = false, over = false; };
struct Whole { uint32_t group; std::string said; std::vector<Entity> e; std::vector<char> still; ULONGLONG from, until; };  // all there, and still held
std::list<Making> g_making;
size_t stillComing(Kind k) {  // parts of a paste that is being made, or waits: menu.h
    size_t n = 0;
    if (k == PROP || k == CAR) for (const Making& m : g_making) if (!m.stop && !m.over) n += m.left[k == CAR];
    return n;
}
std::vector<Whole> g_whole;
std::unordered_map<uint32_t, std::string> g_groupNames;
uint32_t g_groups = 0;
bool roomFor(const Dupe& d, const std::string& name) {  // before anything of it is made
    prune();
    size_t cars = 0;
    for (const Copied& c : d.things) cars += c.kind == CAR;
    const size_t need[3] = {d.things.size() - cars, cars, d.links.size()};
    const size_t had[3] = {count(PROP) + coming(PROP), count(CAR) + coming(CAR), g_links.size()}, can[3] = {most(PROP), most(CAR), kMostTies};
    const char* const what[3][2] = {{" prop", " props"}, {" vehicle", " vehicles"}, {" tie", " ties"}};
    std::string why;
    for (int i = 0; i < 3; ++i) {
        if (had[i] + need[i] <= can[i]) continue;
        const size_t fits = can[i] > had[i] ? can[i] - had[i] : 0;
        why += (why.empty() ? "" : ", and ") + std::to_string(need[i]) + what[i][need[i] != 1] + (fits ? " where only " + std::to_string(fits) + " more fit" + (fits == 1 ? "s" : "") : " where no more fit");
    }
    if (why.empty()) return true;
    const bool ever = need[0] <= can[0] && need[1] <= can[1] && need[2] <= can[2];
    notify((name + " has " + why + (playing() > 1 ? ", now that you play together" : "") + ". Nothing was made" + (ever ? ": take some away first, in the Options tab" : "")).c_str());
    logf("dupes: doesn't fit: %zu props, %zu vehicles, %zu ties", need[0], need[1], need[2]);
    return false;
}
void lookLike(const Entity& e, const Copied& c) {
    float weight = c.weight;
    if (!weight && c.job && c.d.job == J_BALLOON) weight = std::max(3.f, c.d.s[0] * .1f);  // files of before don't say it
    if (weight > 0) {
        g_weights[e.a] = weight;
        if (c.kind == PROP && !(c.job && (c.d.job == J_BALLOON || c.d.job == J_HOVER))) OBJECT::SET_OBJECT_PHYSICS_PARAMS(e, weight, -1, vec(-1, -1, -1), vec(-1, -1, -1), -1, -1, -1);
    }
    if (c.floats) {
        ENTITY::SET_ENTITY_HAS_GRAVITY(e, FALSE);
        fall::floats(e, true);
        if (c.kind == CAR) VEHICLE::SET_VEHICLE_GRAVITY(e, FALSE);
    }
    if (c.kind == PROP && c.tint) OBJECT::SET_OBJECT_TINT_INDEX(e, c.tint);
    if (c.alpha < 255) ENTITY::SET_ENTITY_ALPHA(e, c.alpha, FALSE);
    if (c.kind == CAR && c.station) setStation(e, c.station);
    if (c.kind == CAR && c.locked) VEHICLE::SET_VEHICLE_DOORS_LOCKED(e, c.locked);
    if (c.kind == CAR && (c.skin || !c.parts.empty())) skinPut(e, c.skin, c.paint, c.parts);  // worker fiber: it may wait a few frames
}
bool mapDupe(const Vector3& lo, const Vector3& hi, float yaw, bool still, Vector3* at, float* drop);  // walk.h: on a mounted map, over all that lies there. false: no room
void mapDupeHeld(const std::vector<Entity>& all, uint32_t group, float drop);
bool mapDupeWaits(uint32_t group, ULONGLONG t);
void mapDupeGoes(uint32_t group, ULONGLONG t);
void putDown(const Dupe& what, const std::string& name, const Vector3& where, float yaw, bool still, const std::string& said) {  // still: frozen, all of it
    if (g_builds.size() >= 2 || !g_making.empty()) return notify("One moment, I'm still busy");
    if (!roomFor(what, name)) return;
    const uint32_t group = ++g_groups;
    g_groupNames[group] = name;
    g_making.push_back({group, name, 0, what.things.size()});
    Making* const how = &g_making.back();  // stays where it is: dupesTick() takes it off the list only when it's over
    for (const Copied& c : what.things) ++how->left[c.kind == CAR];
    const Dupe d = what;
    const Vector3 turn = vec(0, 0, yaw);
    g_builds.push_back([=] {
        how->begun = true;
        MakingFor what_("dupe's thing");
        Vector3 at = where;
        float drop = 0;
        const Sizes box = boxOf(d);
        const bool fixed = still || std::any_of(d.things.begin(), d.things.end(), [](const Copied& c) { return c.frozen; });  // it stays where it is made
        if (!mapDupe(box.lo, box.hi, yaw, fixed, &at, &drop)) {
            notify("There's no room for it here. Look at open ground");
            how->over = true;
            return;
        }
        std::vector<Entity> made;
        int bad = 0;
        const ULONGLONG began = GetTickCount64();
        for (const Copied& c : d.things) {
            if (how->stop || !counts::playing()) break;
            Entity e;
            const char* why = "";
            const Vector3 p = at + turned(c.off, turn);
            if (build(c.kind, c.key, p, turned(c.ax, turn), false, &e, &why)) {
                g_made.push_back({e, c.kind, c.name, 0, 0, group});
                if (!c.look.empty()) hl2::adopt(e, c.look, c.lookScale, c.lookTurn);  // drawn on it from now on, hidden once Vodka draws it
            } else {
                logf("dupes: %016llX: %s", static_cast<unsigned long long>(c.key), why);
                e = Entity{};
                ++bad;
            }
            made.push_back(e);
            ++how->done;
            --how->left[c.kind == CAR];
            g_jobUntil = GetTickCount64() + 30000;
        }
        if (how->stop || !counts::playing()) {  // taken back meanwhile: the last one was made after that
            if (counts::playing()) undoGroup(group, true);
            else if (!DLC::GET_IS_LOADING_SCREEN_ACTIVE())  // the story goes on, and g_made may have been emptied
                for (size_t i = 0; i < made.size(); ++i)
                    if (exists(made[i]) && keyOf(made[i]) == d.things[i].key && !removeIt(made[i], d.things[i].kind)) freeze(made[i], false);
            how->over = true;
            return;
        }
        for (size_t i = 0; i < made.size(); ++i) {
            if (!exists(made[i])) continue;
            const Copied& c = d.things[i];
            lookLike(made[i], c);
            if (!c.job) continue;
            Device j = c.d;
            j.e = made[i];
            j.was = true;  // a key that is held down now was meant for something else
            j.fuse = 0, j.dir = 0;
            j.height = j.job == J_EMITTER ? 0 : (at + turned(c.off, turn)).z;
            if (j.job == J_BUTTON) j.on = false;
            g_devices.push_back(j);
        }
        std::vector<int> up(made.size(), -1);  // what each is stuck to: a file's welds may go round in a ring, or stick one thing to two
        for (const CopiedLink& c : d.links) {
            Link l = c.l;
            l.a = made[size_t(c.a)];
            l.b = c.b < 0 ? Entity{} : made[size_t(c.b)];
            l.tries = l.dir = 0;
            l.was = true;
            if (l.kind == L_PULLEY) l.line = at + turned(l.line, turn), l.lineB = at + turned(l.lineB, turn);
            if (!exists(l.a) || (c.b >= 0 && !exists(l.b))) continue;
            if (l.kind == L_WELD) {
                int i = up[size_t(c.a)] >= 0 ? c.a : c.b;
                while (i >= 0 && i != c.a) i = up[size_t(i)];
                if (i >= 0) continue;
                up[size_t(c.a)] = c.b;
            }
            tie(l, name.c_str(), false);
        }
        for (const CopiedMark& c : d.marks) {
            if (!exists(made[size_t(c.on)])) continue;
            Mark m = c.m;
            m.on = made[size_t(c.on)];
            m.who = 255, m.slot = 0, m.next = 0, m.clear = 0x1FF;
            if (g_marks.size() >= kMostMarks) g_marks.erase(g_marks.begin());  // the oldest fades, as when painting
            g_marks.push_back(m);
        }
        const ULONGLONG t = GetTickCount64();
        Whole w{group, said, {}, {}, t + 60, t + 2500};
        if (bad) w.said += ". The game wouldn't make " + std::to_string(bad) + " of its parts";
        for (size_t i = 0; i < made.size(); ++i) {
            if (!exists(made[i])) continue;
            const bool stuck = std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return l.kind == L_WELD && l.a == made[i]; });
            if (stuck) ENTITY::FREEZE_ENTITY_POSITION(made[i], FALSE);  // what carries it holds it
            else w.e.push_back(made[i]), w.still.push_back(still || d.things[i].frozen);
        }
        g_whole.push_back(w);
        if (!fixed) mapDupeHeld(made, group, drop);
        logf("dupes: %zu things and %zu ties are there after %.1f s, %d couldn't be made", made.size() - size_t(bad), d.links.size(), (t - began) / 1000.f, bad);
        how->over = true;
    });
}
bool stopNew() {  // Z before anything of a dupe is there: then it's that one that is taken back, and not what was made before it
    for (Making& m : g_making) {
        if (m.stop || m.over || std::any_of(g_made.begin(), g_made.end(), [&](const Thing& t) { return t.group == m.group; })) continue;
        m.stop = true;
        notify(("Stopped: " + m.name).c_str());
        return true;
    }
    return false;
}
// Nothing more of a dupe comes. putAway: the rest is gone already, for a mission or the story; what is left is the vehicle you sit in, and that has to drive.
bool stopMaking(bool putAway) {
    bool any = false;
    for (Making& m : g_making) any = any || (!m.stop && !m.over), m.stop = true;
    if (!putAway) return any;
    for (const Thing& t : g_made)
        if (t.kind == CAR && exists(t.e) && (has(g_frozen, t.e) || std::any_of(g_whole.begin(), g_whole.end(), [&](const Whole& w) { return has(w.e, t.e); }))) freeze(t.e, false);
    g_whole.clear();
    return any;
}
bool undoGroup(uint32_t group, bool quiet) {  // all that was put down together
    for (Making& m : g_making) if (m.group == group) m.stop = true;
    g_whole.erase(std::remove_if(g_whole.begin(), g_whole.end(), [&](const Whole& w) { return w.group == group; }), g_whole.end());
    int n = 0, kept = 0;
    std::string in;
    for (size_t i = g_made.size(); i-- > 0;) {
        if (g_made[i].group != group) continue;
        if (removeIt(g_made[i].e, g_made[i].kind)) g_made.erase(g_made.begin() + long(i)), ++n;
        else {
            ++kept, in = lower(g_made[i].name), g_made[i].group = 0;
            if (!has(g_frozen, g_made[i].e)) freeze(g_made[i].e, false);  // build() held it, and nobody else would let it go now
        }
    }
    if (quiet || (!n && !kept)) return n > 0;
    notify(("Removed: " + g_groupNames[group] + ", " + std::to_string(n) + (n == 1 ? " thing" : " things") + (kept ? ", but not the " + in + " you're in" : "")).c_str());
    return true;
}
void letWholeGo(ULONGLONG t) {
    for (size_t i = 0; i < g_whole.size();) {
        const Whole& w = g_whole[i];
        const bool looking = std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return l.kind == L_WELD && l.look && l.b.valid() && has(w.e, rootOf(l.b)); });
        if (t < w.from || (looking && t < w.until) || mapDupeWaits(w.group, t)) { ++i; continue; }
        const Whole it = w;
        g_whole.erase(g_whole.begin() + long(i));
        mapDupeGoes(it.group, t);
        for (size_t k = 0; k < it.e.size(); ++k) if (exists(it.e[k])) freeze(it.e[k], it.still[k] != 0);
        if (std::any_of(it.e.begin(), it.e.end(), exists)) notify(it.said.c_str());
    }
}

// ---- Where it would stand ----
extern ULONGLONG g_flashAt;  // tools.h: the last click
struct Stand { Vector3 at; float yaw; };
Stand spotFor(const Dupe& d, const Sizes& box, const Hit& h) {  // never on you, never in the ground or in a wall
    const float yaw = g_view.yaw + g_dupeTurn * kDupeStep;
    const Vector3 turn = vec(0, 0, yaw), ahead = vec(-std::sin(g_view.yaw), std::cos(g_view.yaw), 0), me_ = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const Vector3 half = (box.hi - box.lo) * .5f;
    auto reach = [&](const Vector3& way) { const Vector3 q = turned(way, turn * -1); return std::fabs(q.x) * half.x + std::fabs(q.y) * half.y; };
    Vector3 c = h.any ? h.at : me_ + ahead * 12.f - vec(0, 0, 1);
    const bool wall = h.any && h.normal.z < .5f;
    if (wall && std::fabs(h.normal.z) < .9f) { const Vector3 n = unit(vec(h.normal.x, h.normal.y, 0)); c = c + n * (reach(n) + .1f); }
    const float is = dot(c - me_, ahead), least = reach(ahead) + 2.5f;
    if (is < least) c = c + ahead * (least - is);
    float high = -1e6f;
    for (int i = 0; i < 5; ++i) {  // the ground under its middle and its corners: the highest counts
        const Vector3 p = c + turned(i ? vec((i & 1 ? 1 : -1) * half.x * .9f, (i & 2 ? 1 : -1) * half.y * .9f, 0) : vec(0, 0, 0), turn);
        const Hit g = fall::ray(vec(p.x, p.y, c.z + (wall ? .5f : 2.5f)), vec(p.x, p.y, c.z - 40), me());
        if (g.any) high = std::max(high, g.at.z);
    }
    if (high > -1e5f) c.z = !h.any || wall ? high : std::max(c.z, high);
    alignas(16) float sea[4] = {};
    if (WATER::GET_WATER_HEIGHT_NO_WAVES(vec(c.x, c.y, c.z + 1.f), reinterpret_cast<Any>(sea)) && std::isfinite(sea[0]) && sea[0] > c.z && sea[0] < c.z + 300) c.z = sea[0];
    const Vector3 mid = vec((box.lo.x + box.hi.x) / 2, (box.lo.y + box.hi.y) / 2, box.lo.z);
    return {c - turned(mid, turn) + vec(0, 0, .03f), yaw};
}
void drawSpot(ULONGLONG t) {  // its box on the ground, while the Dupe Saver is in your hands
    if (g_gun != TOOL_GUN || g_tool != T_DUPE || g_open || g_paused || g_dupe.things.empty() || !g_making.empty() || (g_flashAt && t - g_flashAt < 400)) return;
    const Hit h = aim(100.f);
    if (h.e.valid() && mayTouch(h.e) && mine(h.e)) return;  // that would be copied
    const Sizes box = boxOf(g_dupe);
    const Stand s = spotFor(g_dupe, box, h);
    const Vector3 turn = vec(0, 0, s.yaw);
    auto corner = [&](int i, float z) { const int k = i & 3; return s.at + turned(vec(k == 1 || k == 2 ? box.hi.x : box.lo.x, k >= 2 ? box.hi.y : box.lo.y, z), turn); };
    auto edge = [&](const Vector3& a, const Vector3& b, uint32_t c) {
        Vector3 p[5];
        for (int i = 0; i < 5; ++i) p[i] = a + (b - a) * (i / 4.f);
        stroke(p, 5, .0032f, c);
    };
    for (int i = 0; i < 4; ++i) {
        edge(corner(i, box.lo.z), corner(i + 1, box.lo.z), i == 2 ? 0xFFD83AFFu : 0x7FC0FFFFu);  // its front another colour
        edge(corner(i, box.hi.z), corner(i + 1, box.hi.z), 0x7FC0FF90u);
        edge(corner(i, box.lo.z), corner(i, box.hi.z), 0x7FC0FF90u);
    }
    float x, y;
    if (onScreen(s.at + turned(vec((box.lo.x + box.hi.x) / 2, (box.lo.y + box.hi.y) / 2, box.hi.z + .3f), turn), &x, &y)) {
        drawText(g_dupe.name.c_str(), x, y - .03f, .02f, kText, 1);
        drawText("Right: put it down     Wheel: turn it", x, y - .008f, .016f, kDim, 1);
    }
}

// ---- The Dupe Saver ----
bool saveDupe(Dupe d, const LeftOut& left);  // builds.h
bool lastDupe();                             // builds.h: the newest file, into g_dupe
std::string howTo(const Dupe& d);            // starters.h: one of the examples says how it is used
void pasteAt(const Hit& h, bool still) {  // the Duplicator
    if (g_copy.things.empty()) return notify("Copy something first, with the right button");
    if (!h.any) return notify("Click where it should stand");
    putDown(g_copy, "Copy", h.at + vec(0, 0, .03f), g_view.yaw, still, still ? "Put down, frozen. With the Physics Weapon: R on it lets it go, R twice all" : "Put down");
}
void dupeTool(const Hit& h, bool left) {
    if (left) {
        if (!h.any || !h.e.valid()) return notify("Click on something you built: all that hangs together with it is saved");
        if (!mayTouch(h.e)) return notify(notThat(h.e).c_str());
        Dupe d;
        LeftOut out;
        if (take(h, yes(0), &d, &out)) saveDupe(d, out);
        return;
    }
    if (g_dupe.things.empty() && !lastDupe()) return notify("Nothing saved yet: click on a build of yours with the left button");
    const Stand s = spotFor(g_dupe, boxOf(g_dupe), h);
    const bool still = yes(1);
    putDown(g_dupe, g_dupe.name, s.at, s.yaw, still, g_dupe.name + (still ? " is there, frozen. With the Physics Weapon: R on it lets it go" : " is there. " + howTo(g_dupe) + "Z takes all of it back"));
}
void dupeWheel(int n) { if (n && g_tool == T_DUPE && !g_dupe.things.empty()) g_dupeTurn = ((g_dupeTurn + n) % 24 + 24) % 24; }
void cloudsTick(ULONGLONG t);  // builds.h
void dupesTick(ULONGLONG t) {
    cloudsTick(t);
    g_making.remove_if([](const Making& m) { return m.over || (!m.begun && g_builds.empty() && !g_jobUntil); });
    for (const Making& m : g_making) {
        char s[120];
        snprintf(s, sizeof s, "Making %s: %zu of %zu", m.name.c_str(), m.done, m.all);
        drawText(s, .5f, .82f, .024f, kText, 1);
        drawRect(.42f, .855f, .16f, .006f, thin(kPanel, 0xC0));
        drawRect(.42f, .855f, .16f * m.done / std::max<size_t>(1, m.all), .006f, kSand);
    }
    letWholeGo(t);
    drawSpot(t);
}
void dupesOver() {  // sandbox ends. What is under way sees it by itself
    for (Making& m : g_making) m.stop = true;
    g_whole.clear();
}
