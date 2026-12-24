// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Who in the world is there because of this mod: people and vehicles, from the moment the game begins to make them until they are really gone. Included by menu.h.
//
// The game puts somebody there some frames before it says who it is, and takes somebody away some frames after it is asked to. In both gaps nothing else of
// the mod knows them, and the look around of crowd.h could take them for people of the city and share them, so that a friend's game would make a copy of
// the copy. So crowd.h asks here first; and what a friend's copy leaves behind is taken away again until it is gone (strays). (People on each other's heads
// had another cause: copies made inside your own city's people and cars, street.h.)
void straggler(const Entity& e);  // online.h: the online guard closed while this was being made
uint64_t g_makes = 0;                         // the model of what is being made just now
ULONGLONG g_makesSince = 0;
struct Known { Entity e; uint64_t model; ULONGLONG gone; };
std::unordered_map<uint64_t, Known> g_weMade;  // and what was
void nowMaking(uint64_t key, const Entity* e) {  // from make() in addon\making.h: before, and after
    if (!e) return void((g_makes = key, g_makesSince = GetTickCount64()));
    g_makes = 0;
    if (e->valid()) g_weMade[e->a] = {*e, key, 0};
    if (e->valid() && !door::g_open) straggler(*e);
}
std::vector<Entity> g_things;  // and every thing (makeThing in menu.h), whichever tool made it: only for the online guard, which leaves none behind
bool thingMade(bool ok, const Entity& e) {
    static size_t most = 256;
    if (!ok || !e.valid()) return ok;
    if (g_things.size() >= most) {
        g_things.erase(std::remove_if(g_things.begin(), g_things.end(), [](const Entity& o) { return !ENTITY::DOES_ENTITY_EXIST(o); }), g_things.end());
        most = std::max<size_t>(256, g_things.size() * 2);
    }
    g_things.push_back(e);
    if (!door::g_open) straggler(e);
    return ok;
}
struct KnowMaking { KnowMaking() { g_onMake = nowMaking; } } g_knowMaking;
bool weMade(const Entity& e) {
    const auto it = g_weMade.find(e.a);
    return it != g_weMade.end() && it->second.e == e;
}
void forgetGone(ULONGLONG t) {  // once it is gone for good its number may be somebody else's
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 2000;
    for (auto i = g_weMade.begin(); i != g_weMade.end();) {
        Known& k = i->second;
        const bool there = ENTITY::DOES_ENTITY_EXIST(k.e);
        if (there ? vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, k.e) != k.model : k.gone && t - k.gone > 12000) { i = g_weMade.erase(i); continue; }  // GET_ENTITY_MODEL
        k.gone = there ? 0 : k.gone ? k.gone : t;
        ++i;
    }
}
bool beingMade(const Entity& e) {  // or somebody of the city who looks the same: shared a moment later
    if (!ways::g_late.empty() && ways::awaited(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e))) return true;  // next to SixM: it may come late (addon\builtin.h)
    return g_makes && GetTickCount64() - g_makesSince < 12000 && vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e) == g_makes;
}
