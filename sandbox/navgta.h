// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// navgta.h: navwalk.h's people as people of the game. Include after the kit's natives. The caller owns the people, the slabs and the frame:
//   navgta::load(path, bspCrc, bspBytes)   when the floor is in; false: no mesh, people stand (one log line, the map goes on)
//   navgta::take(ped, order, aim)          a person you spawned; false when `most` walk already
//   navgta::tick(now, origin)              every frame, before mcore::Contact::frame; then bodies() gives the walkers for it (Body::walker)
//   navgta::fixed(ped, at)                 Contact's Fix put them somewhere; leave() on the way out
// PROVEN: the logic (test\walk.cpp). NOT PROVEN until the game runs: every task below on a mounted map at sea.
//   goStraight: the argument order is addon\old\outbreak-1.11.h's; the only names taken for granted there are x, y, z and the speed.
//   fight: TASK_COMBAT_PED as teams.h gives it. It may look for GTA's own paths; given only with a clear line to the target, and taken back when that ends.
#pragma once
#include <stdio.h>
#include "navwalk.h"

namespace navgta {
struct One { Entity ped, foe; bool frozen = false; };
inline nav::Mesh g_mesh;
inline navwalk::Group g_group;
inline std::vector<One> g_one;
inline std::vector<navwalk::Seen> g_seen;
inline std::vector<navwalk::Cmd> g_cmd;
inline bool g_on = false;

inline const char* load(const char* path, uint32_t bspCrc, uint32_t bspBytes) {  // null: good
    g_on = false;
    std::vector<uint8_t> b;
    FILE* f = fopen(path, "rb");
    if (!f) return "there is no walk mesh for this map";
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && n < 200 << 20) b.resize(size_t(n));
    const bool ok = !b.empty() && fread(b.data(), 1, b.size(), f) == b.size();
    fclose(f);
    if (!ok) return "its walk mesh can't be read";
    if (const char* why = nav::parse(b.data(), b.size(), &g_mesh, bspCrc, bspBytes)) return why;
    g_group = navwalk::Group{};
    g_group.cfg.most = 11;  // with you: 12 bodies on the slabs (LIVING-MAPS.md, the note on paths: measured)
    g_group.start(&g_mesh);
    g_one.assign(g_group.men.size(), One{}), g_seen.assign(g_group.men.size(), {}), g_cmd.assign(g_group.men.size(), {});
    return g_on = true, nullptr;
}
inline Vector3 speed(const Entity& e) { return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE); }  // as peers.h speedOf
inline nav::P local(const Vector3& w, const Vector3& origin) { return nav::pt(w.x - origin.x, w.y - origin.y, w.z - origin.z); }
inline Vector3 world(nav::P p, const Vector3& origin) { Vector3 v{}; v.x = p.x + origin.x, v.y = p.y + origin.y, v.z = p.z + origin.z; return v; }
inline int slotOf(const Entity& ped) { for (size_t i = 0; i < g_one.size(); ++i) if (g_group.men[i].on && g_one[i].ped == ped) return int(i); return -1; }
inline bool take(const Entity& ped, navwalk::Order o, nav::P aim, const Entity& foe = Entity{}) {
    if (!g_on) return false;
    int i = slotOf(ped);
    if (i >= 0) g_group.tell(i, o, aim);
    else if ((i = g_group.add(o, aim)) >= 0) {
        g_one[i] = One{}, g_one[i].ped = ped;
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(ped, TRUE);  // teams.h: or the game's own ideas replace the task
        PED::SET_PED_KEEP_TASK(ped, TRUE);
    }
    if (i >= 0) g_one[i].foe = foe;
    return i >= 0;
}
inline void letGo(int i) {
    if (g_one[i].frozen && ENTITY::DOES_ENTITY_EXIST(g_one[i].ped)) ENTITY::FREEZE_ENTITY_POSITION(g_one[i].ped, FALSE);
    g_group.drop(i), g_one[i] = One{};
}
inline void leave() { for (size_t i = 0; i < g_one.size(); ++i) if (g_group.men[i].on) letGo(int(i)); g_on = false; }
inline void goStraight(const Entity& p, const Vector3& to, float gait) { TASK::TASK_GO_STRAIGHT_TO_COORD(p, to.x, to.y, to.z, gait, Any(20000), 0, Any(0), .5f, 0.f, 0); }

// feetOver: how far a person's coords lie over their feet (the caller measures it, as places.h does for you)
template <class Clear> void tick(float now, const Vector3& origin, float feetOver, Clear&& clear) {
    if (!g_on) return;
    struct Eyes : navwalk::World { Clear* c; bool clear(nav::P a, nav::P b) override { return (*c)(a, b); } } eyes;
    eyes.c = &clear;
    for (size_t i = 0; i < g_one.size(); ++i) {
        if (!g_group.men[i].on) continue;
        One& o = g_one[i];
        if (!ENTITY::DOES_ENTITY_EXIST(o.ped)) { letGo(int(i)); continue; }
        navwalk::Seen& s = g_seen[i];
        s.at = local(ENTITY::GET_ENTITY_COORDS(o.ped, FALSE), origin), s.at.z -= feetOver;
        s.vz = speed(o.ped).z;
        s.limp = PED::IS_PED_RAGDOLL(o.ped) != FALSE, s.dead = PED::IS_PED_DEAD_OR_DYING(o.ped, TRUE) != FALSE;
        navwalk::Person& p = g_group.men[i];
        if (o.foe.valid() && ENTITY::DOES_ENTITY_EXIST(o.foe)) {  // follow, attack, flee: where that one is now
            p.aim = local(ENTITY::GET_ENTITY_COORDS(o.foe, FALSE), origin), p.aim.z -= feetOver;
            p.aimAlive = !PED::IS_PED_DEAD_OR_DYING(o.foe, TRUE);
        } else if (p.order == navwalk::ATTACK) p.aimAlive = false;
    }
    g_group.tick(now, g_seen.data(), g_cmd.data(), eyes);
    for (size_t i = 0; i < g_one.size(); ++i) {
        if (!g_group.men[i].on) continue;
        One& o = g_one[i];
        const navwalk::Cmd& c = g_cmd[i];
        const bool glide = c.what == navwalk::GLIDE;
        if (o.frozen && !glide) ENTITY::FREEZE_ENTITY_POSITION(o.ped, FALSE), o.frozen = false;
        Vector3 to = world(c.to, origin);
        switch (c.what) {
            case navwalk::NOTHING: break;
            case navwalk::WALK_TO: goStraight(o.ped, to, float(c.gait)); break;
            case navwalk::STAND: TASK::TASK_STAND_STILL(o.ped, -1); break;
            case navwalk::FIGHT: if (o.foe.valid()) TASK::TASK_COMBAT_PED(o.ped, o.foe, 0, 0, 0, 0); break;
            case navwalk::GLIDE:
                if (!o.frozen) ENTITY::FREEZE_ENTITY_POSITION(o.ped, TRUE), o.frozen = true;
                [[fallthrough]];
            case navwalk::PLACE:
                to.z += feetOver + .03f;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(o.ped, to, FALSE, FALSE, TRUE, 0);
                break;
        }
    }
}
// The walkers for Contact::frame, after your own bodies. B: mcore::Body with the field `walker` (walkers.patch)
template <class B> int bodies(B* out, int most) {
    int n = 0;
    for (size_t i = 0; g_on && i < g_one.size() && n < most; ++i) {
        if (!g_group.men[i].on || g_one[i].frozen || g_seen[i].dead) continue;
        const Vector3 v = speed(g_one[i].ped);
        B b{};
        b.at.x = g_seen[i].at.x, b.at.y = g_seen[i].at.y, b.at.z = g_seen[i].at.z, b.v.x = v.x, b.v.y = v.y, b.v.z = v.z;
        b.heading = ENTITY::GET_ENTITY_HEADING(g_one[i].ped), b.ragdoll = g_seen[i].limp, b.walker = true;
        out[n++] = b;
    }
    return n;
}
}  // namespace navgta
