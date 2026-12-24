// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Taking a thing away while somebody sits or hangs on it crashed the game. SixM saw the same with a vehicle
// that still had somebody in it: the game's list of things it tears down goes wrong, and it crashes a moment later. So removeIt() first lets go
// whoever sits or hangs on it (seats.h freeFirst: you, friends' bodies, people), and the thing itself goes in a later frame of the game. While the game
// tears it down (some frames, in which it still exists) nothing is stuck on it again: going(). Included by menu.h before removeIt, inside its namespace.
struct Late { Entity e; Kind kind; int frame; ULONGLONG at; uint64_t key; };
std::vector<Late> g_late;                            // let go of: goes in the next frame
std::vector<std::pair<Entity, ULONGLONG>> g_gone;    // asked to go lately
bool g_unloadingNow = false;                         // there is no next frame: at once, after letting go
bool freeFirst(const Entity& e);                     // seats.h: true when somebody had to let go
void deleteNow(Entity e, Kind k);                    // below removeIt
bool later(const Entity& e) {
    for (const Late& l : g_late) if (l.e == e) return true;
    return false;
}
bool goingSelf(const Entity& e, ULONGLONG t) {
    if (later(e)) return true;
    for (const auto& g : g_gone) if (g.first == e && t - g.second < 500) return true;
    return false;
}
bool going(const Entity& e) {  // on its way out, or what it is stuck on is (a seat welded to a car that goes): sit on it or stick anybody on it, and the game may crash
    if (!e.valid() || (g_late.empty() && g_gone.empty())) return false;
    const ULONGLONG t = GetTickCount64();
    Entity x = e;
    for (int i = 0; i < 40 && x.valid() && exists(x); ++i) {
        if (goingSelf(x, t)) return true;
        if (!ENTITY::IS_ENTITY_ATTACHED(x)) return false;
        const Entity to = ENTITY::GET_ENTITY_ATTACHED_TO(x);
        if (to == x) return false;
        x = to;
    }
    return x.valid() && goingSelf(x, t);
}
void gone(const Entity& e) {
    const ULONGLONG t = GetTickCount64();
    g_gone.erase(std::remove_if(g_gone.begin(), g_gone.end(), [&](const std::pair<Entity, ULONGLONG>& g) { return t - g.second >= 500 || g.first == e; }), g_gone.end());
    if (g_gone.size() < 200) g_gone.push_back({e, t});
}
void goLater(const Entity& e, Kind k) { g_late.push_back({e, k, MISC::GET_FRAME_COUNT(), GetTickCount64(), keyOf(e)}); }
void lateTick(bool loading) {  // once a frame
    if (g_late.empty()) return;
    if (loading) return g_late.clear();  // a load takes them along, and their numbers may be somebody else's after it
    const int f = MISC::GET_FRAME_COUNT();
    const ULONGLONG t = GetTickCount64();
    const std::vector<Late> all = g_late;
    g_late.clear();
    for (const Late& l : all) {
        if (l.frame == f && t - l.at < 2000) g_late.push_back(l);  // the same frame still
        else if (keyOf(l.e) == l.key) deleteNow(l.e, l.kind);  // its number may be somebody else's by now
    }
}
void lateNow() {  // the add-on goes
    g_unloadingNow = true;
    const std::vector<Late> all = g_late;
    g_late.clear();
    for (const Late& l : all) if (keyOf(l.e) == l.key) deleteNow(l.e, l.kind);
}
