// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The spawn menu (Q), only while sandbox is on. Included by sandbox.cpp. What it offers is in lists.h; the mouse and the keys come
// through SandboxInput.dll (input.cpp).
//
// Everything made here is on a list: Z takes the last one back, the Options tab the rest. The pictures on
// the buttons are Rykers\icons\<key>.png (texture-kit\icons\build.py); one is read when its button first comes into view. Giving a weapon and the weather calls
// follow spawn.cpp, weapons.cpp and weather.cpp of the MIT-licensed Kerosene (addon\kit\KEROSENE-LICENSE).
namespace menu {
bool guardOpen() { return ::door::g_open; }  // addon\making.h: in Sandbox the door is the guard
#define MAKING_DIAG 1  // read-only logging, only next to SixM (addon\diag.h)
#define MAKING_BUILTIN 1  // the ways to make things next to SixM (addon\builtin.h)
#include "../addon/making.h"
std::wstring modsDir() {
    static std::wstring dir;
    if (!dir.empty()) return dir;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&modsDir), &self);
    wchar_t p[1024];
    const DWORD n = GetModuleFileNameW(self, p, 1024);
    dir.assign(p, n < 1024 ? n : 0);
    dir.resize(dir.find_last_of(L'\\') + 1);
    return dir;
}
FILE* file(const wchar_t* name, const wchar_t* how) {
    FILE* f = nullptr;
    return _wfopen_s(&f, (modsDir() + name).c_str(), how) ? nullptr : f;
}
// A small file of settings, whole or not at all: to the disk first, and only then in the old one's place. "wb" empties the old one before anything is written.
bool keepText(const wchar_t* name, const std::string& text) {
    const std::wstring to = modsDir() + name, now = to + L".new";
    const HANDLE h = CreateFileW(now.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD n = 0, why = GetLastError();
    if (h != INVALID_HANDLE_VALUE) {
        const bool whole = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size() && FlushFileBuffers(h);
        CloseHandle(h);
        if (whole && MoveFileExW(now.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        why = GetLastError();
        DeleteFileW(now.c_str());
    }
    return logf("menu: %ls couldn't be written (%lu); the old one is still there", name, why), false;
}
bool keepf(const wchar_t* name, const char* how, ...) {  // keepText with numbers put in. For what a player set or taught the mod: file(name, L"wb") would leave it empty on a full disk
    char b[4000];
    va_list v;
    va_start(v, how);
    const int n = vsnprintf(b, sizeof b, how, v);
    va_end(v);
    return n >= 0 && n < int(sizeof b) && keepText(name, b);
}
bool waysOffByFile() { return GetFileAttributesW((modsDir() + L"Rykers\\sixm-ways-off.txt").c_str()) != INVALID_FILE_ATTRIBUTES; }  // addon\builtin.h, asked at each make next to SixM
#include "ours.h"
#include "lists.h"
namespace coop { bool isGhost(const Entity& e); bool isOn(); }  // coop.h: a guest in the host's story isn't something the host has "met"
#include "seen.h"

bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 vec(float x, float y, float z) { Vector3 v; v.x = x; v.y = y; v.z = z; return v; }
Ped me() { return PLAYER::PLAYER_PED_ID(); }
bool notMade(uint64_t key, const char* why) {  // the log: at most 5 lines in 10 s (a floor or lamps ask again and again)
    static ULONGLONG from = 0;
    static int n = 0;
    const ULONGLONG t = GetTickCount64();
    if (t - from > 10000) {
        if (n > 5) logf("makeThing: and %d more that couldn't be made", n - 5);
        from = t, n = 0;
    }
    if (++n <= 5) logf("makeThing: %016llX: %s", static_cast<unsigned long long>(key), why);
    return false;
}
bool makeThing(uint64_t key, const Vector3& at, Entity* e, int keep = kRoomKeep) {  // a prop: spawnObject, but never into a full table (making.h)
    const char* why = "";  // where spawnObject can't (next to SixM: lend.h), the same call of ours
    InMake busy(e);        // builtin.h
    if (roomFor(keep)) return thingMade(hereHas(kObjectTask) ? spawnObject(key, at, e) != FALSE : makeObject(key, at, false, false, e, &why, keep) || notMade(key, why), *e);
    static ULONGLONG told = 0;
    if (GetTickCount64() - told > 5000) told = GetTickCount64(), logf("room: only %d places are left for things made: no more", roomLeft());
    return false;
}
Ped g_still;  // you, held until the ground is there: let go when the add-on is taken out meanwhile (life.h)
Ped g_stillOwed;  // a loading screen hid the body that should be let go: done as soon as it is there again
void holdStill(const Ped& p, bool on) {
    g_still = on ? p : Ped{};
    if (exists(p)) ENTITY::FREEZE_ENTITY_POSITION(p, on), g_stillOwed = Ped{};
    else if (!on) g_stillOwed = p;
}
// Nothing may hurt your own body: several have a reason for it, each knows its own, and this says it from all of them. Not SET_ENTITY_INVINCIBLE: for a person
// the game keeps a list of which script thread asked, FALSE takes away only the entry of the thread it runs in, and ours can change (read in the program:
// 1A33B30, 19D0A70). One TRUE left behind would stay into the story. This one sets the same flag and keeps no list.
bool keptSafe(const Entity& body);  // after places.h
std::vector<Entity> g_guarded;
void guardMe(const Entity& body) {
    if (!exists(body)) return;
    const bool safe = keptSafe(body);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(body, !safe);
    const auto at = std::find(g_guarded.begin(), g_guarded.end(), body);
    if (safe && at == g_guarded.end()) g_guarded.push_back(body);
    if (!safe && at != g_guarded.end()) g_guarded.erase(at);
}
void guardTick() {  // each frame, in a story too: should a reason end without a word, or a loading screen hide the body just then
    for (const Entity& e : std::vector<Entity>(g_guarded)) if (exists(e) && !keptSafe(e)) guardMe(e);
    if (g_guarded.size() > 20) g_guarded.erase(g_guarded.begin());
}

// ---- What was made --------------------------------------------------------------------------------------------------------
enum Kind { PERSON, CAR, PROP, LINK };  // LINK: a rope, a weld and so on (tools.h)
uint64_t keyOf(const Entity& e);  // bodies.h
struct Thing {
    Entity e; Kind kind; std::string name; uint32_t link; uint64_t key; uint32_t group;
    uint64_t model;  // as it was made: after a load the game may give its number to something else, a person of the story even
    Thing(const Entity& e_, Kind kind_, std::string name_, uint32_t link_ = 0, uint64_t key_ = 0, uint32_t group_ = 0) : e(e_), kind(kind_), name(std::move(name_)), link(link_), key(key_), group(group_), model(kind_ == LINK ? 0 : keyOf(e_)) {}
    bool there() const { return exists(e) && (!model || keyOf(e) == model); }  // 0: the game didn't say it
};  // key: where the model doesn't say it (people in suits). group: put down together (dupes.h)
bool linked(uint32_t id);
bool unlink(uint32_t id);
Kind kindOf(int tab) { return tab == PROPS ? PROP : tab == VEHICLES ? CAR : PERSON; }
std::vector<Thing> g_made;
constexpr size_t kMost[] = {30, 20, 200, 400};
int playing();     // peers.h: how many of you there are
size_t friendsProps();  // things.h
size_t most(Kind k) {  // fewer each when you play together: everybody has everything
    const int n = playing();
    const size_t two[] = {15, 12, 170, 400}, more[] = {10, 8, 90, 400};
    if (n > 2 && k == PROP) return std::max(more[k], std::min(two[k], 340 - std::min<size_t>(340, friendsProps())));  // more for who builds while the others don't: never more in all than two of you can have
    return n < 2 ? kMost[k] : n == 2 ? two[k] : more[k];
}
std::string tooMany(Kind k) {
    const char* const what[] = {" people and animals", " vehicles", " props", " ties"};
    return "That's " + std::to_string(most(k)) + what[k] + (playing() > 1 ? ", the most each of you can have together" : "") + ": take some away first, with Z or the Options tab";
}
size_t count(Kind k) {
    size_t n = 0;
    for (const Thing& t : g_made) n += t.kind == k;
    return n;
}
void prune() {
    g_made.erase(std::remove_if(g_made.begin(), g_made.end(), [](const Thing& t) { return t.kind == LINK ? !linked(t.link) : !t.there(); }), g_made.end());
}
void setGoes(const Entity& e);  // tv.h: its radio or TV off first
void removesCity(const Entity& e, Kind k);  // keepcity.h: says so in the log if it isn't the mod's
#include "letgo.h"
bool removeIt(Entity e, Kind k) {  // false: you sit in it, or it is you. The game takes it away a moment later
    if (!exists(e)) return true;
    if (k == CAR ? PED::IS_PED_IN_VEHICLE(me(), e, FALSE, FALSE, FALSE) != FALSE : k == PERSON && (e == me() || PED::IS_PED_A_PLAYER(e))) return false;
    if (later(e)) return true;  // on its way already
    if (freeFirst(e) && !g_unloadingNow) return goLater(e, k), true;
    return deleteNow(e, k), true;
}
void deleteNow(Entity e, Kind k) {
    if (!exists(e)) return;
    gone(e);
    removesCity(e, k);
    if (k == PROP) setGoes(e);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    Entity ref = e;  // these take the address of a reference, and clear it
    if (k == CAR) VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&ref));
    else if (k == PROP) OBJECT::DELETE_OBJECT(reinterpret_cast<Any>(&ref));
    else PED::DELETE_PED(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
}
bool undoGroup(uint32_t group, bool quiet = false);  // dupes.h
struct HalfMade { Entity e; Kind kind = PROP; } g_half;  // (no Thing: that one asks the game about its model) what build() in tools.h is placing just now: on no list yet
bool stopNew();                 // dupes.h
bool stopMaking(bool putAway);  // dupes.h
unsigned g_undone = 0;  // how often something was taken back (firststeps.h)
void undo() {
    prune();
    if (stopNew()) return;
    if (g_made.empty()) return notifyOnce("Nothing to undo");
    const Thing t = g_made.back();
    if (t.group) return void(g_undone += undoGroup(t.group));
    const bool gone = t.kind == LINK ? unlink(t.link) : removeIt(t.e, t.kind);
    if (gone) g_made.pop_back(), ++g_undone;
    char m[160];
    snprintf(m, sizeof m, gone && t.kind == LINK ? "Undone: %s" : gone ? "Removed: %s" : "Get out of the %s first", t.name.c_str());
    notify(m);
}
int wipeMarks();  // spray.h
void removeAll(std::initializer_list<Kind> what) {
    prune();
    int n = 0, kept = 0;
    for (size_t i = g_made.size(); i-- > 0;) {
        if (std::find(what.begin(), what.end(), g_made[i].kind) == what.end()) continue;
        if (g_made[i].kind == LINK ? unlink(g_made[i].link) : removeIt(g_made[i].e, g_made[i].kind)) {
            g_made.erase(g_made.begin() + i);
            ++n;
        } else ++kept;
    }
    if (what.size() > 3) n += wipeMarks();  // everything: the paint too
    const bool stopped = (std::find(what.begin(), what.end(), PROP) != what.end() || std::find(what.begin(), what.end(), CAR) != what.end()) && stopMaking(false);  // or the rest of a dupe would still come
    char m[160];
    if (stopped && !n && !kept) snprintf(m, sizeof m, "Stopped what was being made");
    else if (n || kept) snprintf(m, sizeof m, "Removed %d%s", n, kept ? ", but not the one you're in" : "");
    else snprintf(m, sizeof m, "There was nothing to remove");
    notify(m);
}

// ---- Where you look -------------------------------------------------------------------------------------------------------
float g_yaw = 0;
bool photoEye(Vector3* at, Vector3* turn);  // photo.h: its camera is where you look from, while it is on
bool ballEye(Vector3* at, Vector3* turn);   // ball.h: the same
bool photoOn();
bool sizeCamOn();                           // sizecam.h: our camera further out or closer, because of your size
bool gameCam();                             // the game as you play it, through its own camera, that one or the one of the effects: no cutscene
void shownEye(Vector3* at, Vector3* turn);  // what you look through, whoever's camera it is
float reach();                              // times what your hands and tools reach at normal size
bool viewOurs();                            // effects.h: a camera of the effects stands where the game's own is
bool photoSlow();
bool mapInView(const Vector3& eye, const Vector3& you, const Vector3& to, const Vector3* hit, Vector3* at);  // walk.h: a mounted map's own surface is met first there (the game's rays don't know it), before hit if there is one
bool mapUnder(const Vector3& p, Vector3* at);                                      // walk.h: the map's ground there
bool mapHere();                                                                     // walk.h: on a mounted map
bool mapSpot(const Vector3& you, float yaw, float least, float wide, Vector3* at);  // walk.h: a good spot on it for a new thing
bool mapWater(uint64_t key, const Vector3& eye, const Vector3& you, float yaw, float least, Vector3* at);  // walk.h: a boat goes on the map's water you look at
struct MapSpot { int how = 0; Vector3 at; float heading = 0; mcore::Above to; };             // how: 0 no room, 1 held over the ground, 2 a boat on the map's water
MapSpot mapOver(Kind kind, uint64_t key, const Vector3& at, float heading);           // walk.h, worker fiber: where a new thing goes on a mounted map, before it is made
bool mapHold(const Entity& e, Kind kind, const MapSpot& s);                           // mapnew.h: held there until the floor is under it, then it comes down
bool mapFloats(const Entity& e, const Vector3& at);                                    // walk.h: a boat, on the map's water there
bool look(Vector3* at, Entity* what) {  // false: nothing within 60 m, and *at is 12 m ahead
    Vector3 c, r;
    shownEye(&c, &r);
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE), f = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x));  // radians
    const float far_ = 12 * reach(), ahead = (p.x - c.x) * f.x + (p.y - c.y) * f.y + (p.z - c.z) * f.z;
    if (sizeCamOn() && ahead > .3f) c = vec(c.x + f.x * (ahead - .3f), c.y + f.y * (ahead - .3f), c.z + f.z * (ahead - .3f));  // far behind a giant: what is behind you doesn't count
    const float most = 60 * reach();
    const Vector3 to = vec(c.x + f.x * most, c.y + f.y * most, c.z + f.z * most);
    g_yaw = r.z;
    *at = vec(p.x - std::sin(r.z) * far_, p.y + std::cos(r.z) * far_, p.z);
    *what = Entity{};
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(c, to, -1, me(), 7);
    alignas(16) uint64_t hit[2] = {}, ent[2] = {};
    alignas(16) float end[4] = {}, normal[4] = {};
    const int st = vh::invoke<int>(0xAEF704E212175383ull, h, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);  // GET_SHAPE_TEST_RESULT
    if (st != 2 || !(hit[0] & 0xFF) || !std::isfinite(end[0] + end[1] + end[2])) return mapInView(c, p, to, nullptr, at);
    const Vector3 met = vec(end[0], end[1], end[2]);
    if (mapInView(c, p, to, &met, at)) return true;
    *at = met;
    static_assert(sizeof(Entity) == sizeof ent, "a reference is 16 bytes");
    memcpy(what, ent, sizeof ent);
    return true;
}

// ---- Making ---------------------------------------------------------------------------------------------------------------
bool placesOn(const Vector3& p);  // places.h
struct Order { int tab; Item item; Vector3 at; float heading; bool water; std::string look; float lookScale = 1; int lookTurn = 0; bool onMap = false; };  // a weapon without a name: without a word. look: a mounted game's prop on this host (hl2props.h)
std::vector<Order> g_orders;
ULONGLONG g_jobUntil = 0;
std::vector<std::function<void()>> g_builds;  // what the tools put down, one after the other on the worker fiber
size_t stillComing(Kind k);  // dupes.h
size_t coming(Kind k) {  // asked for and not made yet: it counts for the limit as well
    size_t n = stillComing(k) + (k == PROP ? g_builds.size() : 0);
    for (const Order& w : g_orders) n += w.tab != WEAPONS && w.tab != ITEMS && w.tab != PILLS && w.tab != OUTFIT && w.tab != MODEL && kindOf(w.tab) == k;
    return n;
}
bool loadModel(uint64_t key) {
    for (int ms = 0; ms < 8000; ms += 50) {
        vh::invoke<void>(0x9DB903CF05D701C5ull, key, FALSE);                         // REQUEST_MODEL
        if (vh::invoke<uint64_t>(0x622A2E49ED7C4747ull, key) & 0xFF) return true;  // HAS_MODEL_LOADED
        WAIT(50);
    }
    return false;
}
bool waysStop() { return !(counts::playing() || coop::isOn()) || DLC::GET_IS_LOADING_SCREEN_ACTIVE(); }  // addon\builtin.h. Co-op in story makes the friends' bodies outside of sandbox
void putAwayLate(int kind, const Entity& e) { removeIt(e, kind == 0 ? PERSON : kind == 1 ? CAR : PROP); }
unsigned g_putAways = 0;  // how often all that was made was put away (countsmenu.h)
bool tooLate(unsigned since) { return since != g_putAways || !counts::playing(); }  // asked after every wait while something is made: from then on it would stay, on no list
void drop(const Entity& e, Kind k) { if (!DLC::GET_IS_LOADING_SCREEN_ACTIVE()) removeIt(e, k); }  // a load takes it along by itself
bool giveSend(const uint64_t* cells, uint64_t lent, Entity*, const char** why) {  // the call that ask() has ready, and its answer
    (void)cells;
    const uint64_t task = callLent(lent);
    *why = "no task came back";
    if (!readable(task, 0x40)) return false;
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_base + kPinRva)(holder, reinterpret_cast<void*>(task));
    if (!uint32_t(holder[0])) return true;
    for (int frame = 0; frame < 300; ++frame) {
        const uint64_t t = resolveStrong(uint32_t(holder[0]));
        const uint32_t st = t && readable(t, 0x40) ? uint32_t((reinterpret_cast<const uint64_t*>(t)[2] >> 16) & 0xFF) : 0;
        if (st >= 5) {
            reinterpret_cast<void (*)(void*, void*)>(g_base + kUnpinRva)(holder, nullptr);
            *why = "the game refused";
            return st == 5;
        }
        WAIT(0);
    }
    *why = "it never finished";  // left pinned, as in make()
    return false;
}
bool giveItem(const Ped& p, uint32_t item, uint64_t fit, const char** why) {  // Kerosene's giveItemRaw
    const uint64_t cells[10] = {p.a, p.b, 0, 0, item, 1ull | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, fit, 0, 0};  // the last: the type token
    if (waysWanted(kVehicleTask)) return waysGive(p, item, cells, 10, giveSend, why);  // next to SixM: builtin.h
    *why = "this game version isn't known";
    if (!usable() || !same(kPinRva, kPinSig, sizeof kPinSig) || !same(kUnpinRva, kUnpinSig, sizeof kUnpinSig)) return false;
    uint64_t lent = 0;
    const uint32_t token = tokenHere(kVehicleTask, &lent, why);  // next to SixM perhaps from another script's program (lend.h)
    if (!token) return false;
    ways::ask(3, cells, 10, token);
    return giveSend(cells, lent, nullptr, why);
}
bool carried(const Ped& p, uint32_t w) { return WEAPON::IS_PED_CARRYING_WEAPON(p, Hash(w)) != FALSE; }
bool giveWeapon(const Ped& p, uint32_t w, const char** why, bool standIn = false) {  // standIn: only where there is room, and not into the hand yet (standin.h)
    for (uint64_t fit : {0ull, 1ull | (2ull << 32)}) {  // where there is room; else in the place of one of that kind
        if (carried(p, w) || (standIn && fit)) break;
        giveItem(p, w, fit, why);
        for (int i = 0; i < 40 && !carried(p, w); ++i) WAIT(0);
    }
    if (!carried(p, w)) {
        if (standIn) *why = "no room for it";
        return false;
    }
    if (const uint32_t ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, Hash(w))) {
        alignas(16) int most[4] = {};
        vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, p, &most[0], w);  // GET_MAX_AMMO
        WEAPON::SET_PED_AMMO_BY_TYPE(p, Hash(ammo), most[0] > 0 ? most[0] : 9999, 0);
    }
    if (!standIn) WEAPON::SET_CURRENT_PED_WEAPON(p, Hash(w), TRUE, 0, FALSE, FALSE, 0);
    return true;
}
#include "pills.h"

// ---- The mouse and the keys, through SandboxInput.dll ------------------------------------------------------------------------
struct Input {
    int (*mode)(int) = nullptr;
    int (*next)(InputEvent*) = nullptr;
    int (*mouse)(float*, float*, float*) = nullptr;
    int (*moved)(float*, float*) = nullptr;  // since 0.4: without it the guns can't work
    int (*let)(int) = nullptr;               // since 0.10: keys that stay the game's in a vehicle
    int (*letAim)(int) = nullptr;            // since 0.10: right mouse also to the game, for the flare gun's own aim (standin.h)
} g_input;
#include "police.h"
#include "bodies.h"
#include "guns.h"
extern const uint32_t &kText, &kDim, &kPanel, &kSand;  // style.h
bool g_open = false, g_keysShown = false;  // the menu, and the page with the keys over it (help.h)
#include "meshdraw.h"
#include "hl2props.h"
#include "tools.h"
void removeThis() {
    seeView();
    const Hit h = aim(60.f);
    if (!h.any || !h.e.valid()) return notify("Look at something first");
    if (!mayTouch(h.e)) return notify(notThat(h.e).c_str());
    if (removeAt(h.e)) notify("Removed");
}
// What was just made falls and can be pushed. The game sometimes leaves it asleep in the air, so it is looked at for some seconds.
struct Fresh { Entity e; Kind kind; bool water; ULONGLONG next, until; };
std::vector<Fresh> g_new;
void settle(ULONGLONG t) {
    for (size_t i = 0; i < g_new.size();) {
        Fresh& f = g_new[i];
        if (!exists(f.e) || t > f.until || has(g_frozen, f.e) || f.e == g_held.e || ENTITY::IS_ENTITY_ATTACHED(f.e) || restsOnMap(f.e)) {
            g_new.erase(g_new.begin() + i);
            continue;
        }
        ++i;
        if (t < f.next) continue;
        f.next = t + 300;
        const float above = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(f.e, FALSE), speed = ENTITY::GET_ENTITY_SPEED(f.e);
        if (speed > .2f || f.water) continue;
        const Sizes s = sizesOf(keyOf(f.e));
        if (std::isfinite(above) && above < std::max(.35f, .35f - s.lo.z)) continue;  // it stands
        wake(f.e);
        ENTITY::SET_ENTITY_HAS_GRAVITY(f.e, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(f.e, vec(0, 0, -1.5f));
    }
}
#include "suits.h"
#include "public_menu.h"
#include "zombies.h"
#include "items.h"
bool isDown();  // life.h
#include "laid.h"
void outfitCarry(const Order& o);  // outfit.h: the tabs Outfit and Player Model
void carryOut(Order o) {
    if (o.tab == OUTFIT || o.tab == MODEL) return outfitCarry(o);
    const unsigned since = g_putAways;
    char m[200];
    const char* why = "";
    if (o.tab == WEAPONS) {
        const bool ok = giveWeapon(me(), uint32_t(o.item.key), &why);
        if (!ok) logf("menu: weapon %08X: %s", uint32_t(o.item.key), why);
        if (o.item.name.empty()) return;
        snprintf(m, sizeof m, ok ? "%s" : "The game wouldn't give the %s", o.item.name.c_str());
        return notify(m);
    }
    if (o.tab == ITEMS) return useItem(o.item);
    if (o.tab == PILLS) {
        const bool back = o.item.key == kYourself;
        if (o.item.key == kBall) return ballMake();
        if (rolling()) {  // the ball first, and that ends in tick()
            ballStop();
            for (int i = 0; i < 100 && rolling(); ++i) WAIT(20);
            if (back || rolling()) return;
        }
        if (!back && counts::g_phase > counts::CHOOSING) return notify("Not while autosave is on: a save made as an animal might not load");
        const bool ok = back ? yourself(&why) : intoAnimal(o.item.key, &why);
        if (!ok && !*why) return;
        snprintf(m, sizeof m, "%s%s%s", !ok ? why : back ? "You're yourself again" : "You're now: ", ok && !back ? o.item.name.c_str() : "", ok && !back ? ". R attack, Space jump or fly, E call" : "");
        return notify(m);
    }
    const Kind kind = kindOf(o.tab);
    const bool car = kind == CAR;
    Entity e;
    const int suit = kind == PERSON ? suitFor(o.item.key) : -1;
    if (suit >= 0) o.item.key = suitModel(&why);
    else why = "the model didn't load";
    const bool loaded = o.item.key && loadModel(o.item.key) && !tooLate(since);
    MapSpot spot;
    if (loaded && o.onMap) {  // over all that lies there: found before it is made, so that it never is in the ground
        spot = mapOver(kind, o.item.key, o.at, o.heading);
        if (!spot.how) {
            vh::invoke<void>(0xD742B065B5269106ull, o.item.key);  // SET_MODEL_AS_NO_LONGER_NEEDED
            return tooLate(since) ? void() : notify("There's no room for it here. Look at open ground");
        }
        o.at = spot.at, o.heading = spot.heading;
    }
    const bool ok = loaded && !tooLate(since) && (kind == PROP ? (why = "ViceHook couldn't", makeThing(o.item.key, o.at, &e)) : make(car, o.item.key, o.at, o.heading, &e, &why)) && exists(e);
    vh::invoke<void>(0xD742B065B5269106ull, o.item.key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) {
        if (tooLate(since)) return drop(e, kind);
        logf("menu: %s (%016llX): %s", o.item.name.c_str(), static_cast<unsigned long long>(o.item.key), why);
        if (!roomFor()) return notify("The game has no room for more things: remove some first");
        snprintf(m, sizeof m, "The game wouldn't make the %s here", o.item.name.c_str());
        return notify(m);
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);  // stays until it is cleaned up
    ENTITY::SET_ENTITY_VISIBLE(e, TRUE);                  // the game makes them invisible
    const bool held = spot.how == 1;
    if ((held && !mapHold(e, kind, spot)) || (spot.how == 2 && !mapFloats(e, o.at))) return removeIt(e, kind), notify("There's no room for it here. Look at open ground");  // the map went meanwhile
    const bool dry = !o.water && !o.onMap;  // the game's own ground is under it
    if (car && dry) VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(e, FALSE, 0, FALSE);
    if (kind == PROP && !held) {
        ENTITY::SET_ENTITY_HEADING(e, o.heading);
        if (dry) OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY(e, TRUE, FALSE);
        const Fixed was = fixedBy(e);
        wake(e);  // it can be pushed and knocked over
        const Fixed is = fixedBy(e);
        logf("menu: how it stands: kind %d, marks %02X %02X %02X; now %d, %02X %02X %02X", was.kind, was.f31, was.f36, was.i18, is.kind, is.f31, is.f36, is.i18);
    }
    if (car) {
        cleanCar(e);
        if (!held) wake(e), VEHICLE::SET_VEHICLE_GRAVITY(e, TRUE);
        if (dry) ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, -1.f));
    }
    if (suit >= 0) {
        ENTITY::SET_ENTITY_VISIBLE(e, FALSE);  // until he is dressed
        why = dress(e, suit);
        if (why) {
            logf("menu: %s: %s", o.item.name.c_str(), why);
            removeIt(e, PERSON);
            snprintf(m, sizeof m, "%s couldn't be made: %s", o.item.name.c_str(), why);
            return notify(m);
        }
        WAIT(300);
        if (!exists(e)) return;
        ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    }
    if (tooLate(since)) return drop(e, kind);
    if (kind != PERSON && !held) g_new.push_back({e, kind, o.water, GetTickCount64() + 300, GetTickCount64() + 6000});
    if (kind == PERSON) TASK::TASK_WANDER_STANDARD(e, o.heading, 0);
    g_made.push_back({e, kind, o.item.name, 0, suit >= 0 ? kSuitKey + uint64_t(suit) : 0});
    if (kind == PROP && !o.look.empty()) hl2::adopt(e, o.look, o.lookScale, o.lookTurn);  // a mounted game's prop: Vodka draws it on this one
    if (kind == PROP) fall::watch(e);  // only now: wake() above asked before it was ours, and watch() takes nothing else
    sounds::play(sounds::DRIP);
    logf("menu: made %s (%016llX), %zu now", o.item.name.c_str(), static_cast<unsigned long long>(o.item.key), g_made.size());
}
namespace coop { bool jobs(); void work(); bool isOn(); void click(); }  // coop.h
void KEROSENE_CALL work(void*) {
    while (!g_orders.empty()) {
        const Order o = g_orders.front();
        g_orders.erase(g_orders.begin());
        g_jobUntil = GetTickCount64() + 30000;
        if (!counts::playing() && !((o.tab == PILLS || o.tab == MODEL) && o.item.key == kYourself)) continue;  // nothing is made in the story
        carryOut(o);
        WAIT(60);
    }
    while (!g_builds.empty()) {
        const std::function<void()> f = g_builds.front();
        g_builds.erase(g_builds.begin());
        g_jobUntil = GetTickCount64() + 30000;
        if (counts::playing()) f();
        WAIT(0);
    }
    coop::work();
    if (g_heatAsked) clearHeat();
    g_heatAsked = false;
    g_jobUntil = 0;
}
void runOrders(ULONGLONG t) {
    if ((g_orders.empty() && g_builds.empty() && !g_heatAsked && !coop::jobs()) || t < g_jobUntil) return;
    g_jobUntil = t + 30000;
    if (g_api->post_job(g_api->context, "Spawn Menu", work, nullptr) != KEROSENE_OK) g_jobUntil = t + 500;
}
void diagQueue(ULONGLONG t) {  // next to SixM: the log's start dump, on the worker fiber like a make, once sandbox is on (addon\diag.h)
#ifdef MAKING_DIAG
    if (mdiag::startOwed(t)) g_builds.push_back([] { diagStart(0); });
#else
    (void)t;
#endif
}
void spawn(int tab, const Item& i) {
    if (g_orders.size() >= 8) return notify("One moment, I'm still busy");
    Order o{tab, i, {}, 0, false};
    if (tab == ITEMS && GetAsyncKeyState(VK_SHIFT) < 0) return layDown(i);
    if (tab == WEAPONS || tab == ITEMS || tab == PILLS) return g_orders.push_back(o);
    prune();
    const Kind kind = kindOf(tab);
    const bool car = kind == CAR;
    if (count(kind) + coming(kind) + (kind == PROP ? hl2::waits() : 0) >= most(kind)) return notify(tooMany(kind).c_str());
    Entity what;
    const bool hit = look(&o.at, &what);
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const float least = car ? 6.f : 2.f, x = o.at.x - p.x, y = o.at.y - p.y;
    alignas(16) float z[4] = {}, n[4] = {}, sea[4] = {};
    Vector3 dry;
    const bool wet = mapHere() && WATER::GET_WATER_HEIGHT_NO_WAVES(vec(o.at.x, o.at.y, o.at.z + 1.f), reinterpret_cast<Any>(sea)) && std::isfinite(sea[0]) &&
                     o.at.z - sea[0] < 5 && (!mapUnder(o.at, &dry) || dry.z < sea[0]);  // from a map you look at the water beside or on it: a boat goes there
    o.onMap = !wet && ((car && mapWater(i.key, CAM::GET_GAMEPLAY_CAM_COORD(), p, g_yaw, least, &o.at)) || mapSpot(p, g_yaw, least, car ? 2.4f : .7f, &o.at));  // on a mounted map: its ground, not the bottom of the sea under it
    if (!o.onMap && std::sqrt(x * x + y * y) < least) o.at = vec(p.x - std::sin(g_yaw) * least, p.y + std::cos(g_yaw) * least, std::max(o.at.z, p.z));  // not on top of you
    if (!hit && !o.onMap && MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec(o.at.x, o.at.y, o.at.z + 2.f), reinterpret_cast<Any>(z), reinterpret_cast<Any>(n)) && std::isfinite(z[0]) &&
        std::fabs(z[0] - o.at.z) < 15.f)
        o.at.z = z[0];
    if (WATER::GET_WATER_HEIGHT_NO_WAVES(vec(o.at.x, o.at.y, o.at.z + 1.f), reinterpret_cast<Any>(sea)) && std::isfinite(sea[0]) && sea[0] > o.at.z) {
        o.onMap = false;  // the map's ground lies under water there
        o.water = true;
        o.at.z = sea[0];
    }
    if (placesOn(o.at)) o.water = true;  // places.h: the floor out there is ours, and the game's own ground lies under the sea
    if (mapHere() && !o.onMap && !o.water) return notify("There's no room for it here. Look at open ground");  // it would fall in the sea
    o.at.z += kind == PROP ? .25f : 1.f;
    o.heading = g_yaw + (car ? 1.5708f : kind == PROP ? 0.f : 3.1416f);  // a car shows its side, people face you; the front of a prop is its other side
    if (!i.look.empty()) return hl2::order(o);  // a mounted game's: its host is picked first, and it may have to be made
    g_orders.push_back(o);
}

// ---- Time and weather -----------------------------------------------------------------------------------------------------
constexpr uint64_t kSetWeather = 0x01F6A4A5A6E8B0E5ull, kFreezeWeather = 0x247EEB5028B53208ull;
bool g_clockStopped = false, g_weatherSet = false;
uint32_t g_ownWeather = 0;
void ownWeather() {
    if (!g_weatherSet) return;
    g_weatherSet = false;
    vh::invoke<void>(kFreezeWeather, 0);
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    if (g_ownWeather) vh::invoke<void>(kSetWeather, g_ownWeather, 1, 0, 0, 0.0f, 0, 0);
}
void setWeather(const Item& i) {
    const uint32_t before = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME(), h = uint32_t(i.key);
    if (!g_weatherSet) g_ownWeather = before;
    g_weatherSet = true;
    vh::invoke<void>(kSetWeather, h, 1, 1, 0, 0.0f, 2, 0);
    vh::invoke<void>(kFreezeWeather, 1);
    const uint32_t next = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    notify(next == before && next != h ? "The game doesn't have that weather loaded now" : i.name.c_str());
}
void clockTo(int h, int m) {
    h = (h % 24 + 24) % 24;
    CLOCK::SET_CLOCK_TIME(h, m, 0, FALSE);
    char s[40];
    snprintf(s, sizeof s, "It's %d:%02d", h, m);
    notify(s);
}
void stopClock(bool on) {
    if (on == g_clockStopped) return;
    g_clockStopped = on;
    CLOCK::PAUSE_CLOCK(on, 0);
}

// ---- The window -----------------------------------------------------------------------------------------------------------
bool findInput() {
    if (g_input.mouse) return true;
    const HMODULE m = GetModuleHandleW(L"SandboxInput.dll");
    if (!m) return false;
    Input i;
    i.mode = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "SandboxInputMode"));
    i.next = reinterpret_cast<int (*)(InputEvent*)>(GetProcAddress(m, "SandboxInputNext"));
    i.mouse = reinterpret_cast<int (*)(float*, float*, float*)>(GetProcAddress(m, "SandboxInputMouse"));
    i.moved = reinterpret_cast<int (*)(float*, float*)>(GetProcAddress(m, "SandboxInputMoved"));
    i.let = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "SandboxInputLetKeys"));
    i.letAim = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "SandboxInputLetAim"));
    if (!i.mode || !i.next || !i.mouse) return false;
    g_input = i;
    return true;
}
constexpr float X0 = .025f, X1 = .675f, Y0 = .1f, Y1 = .9f, kSide = .112f, kTabH = .045f, kRowH = .047f, kGap = .004f, kTop = Y0 + kTabH + .012f;
constexpr float kBottom = Y1 - .034f, kPic = .104f;  // how high a button with a picture is
#include "style.h"
const uint32_t& kSoonText = kQuiet;  // a tab that isn't open yet
bool g_typing = false, g_menuKey = true;
int g_tab = PROPS, g_cat[kTabs] = {}, g_scroll = 0;  // g_cat 0: all of them
std::string g_search;
ULONGLONG g_openedAt = 0;
#include "version.h"
#include "peers.h"
#include "resize.h"
#include "skin.h"
bool rolling();  // ball.h
#include "sizecam.h"

bool tabOn(int tab);  // addons.h: Addons, Workshop and Maps only when there is something in them
bool tabSoon(int tab);  // addons.h: there, but not open yet
// The tabs, in two short rows: above what you can put into the world, below the rest. The numbers in Tabs are another matter (favorites.txt keeps those).
constexpr int kTabOrder[] = {PROPS, VEHICLES, WEAPONS, ITEMS, PEOPLE, ANIMALS, PILLS, FAVORITES, DUPES,
                             MAPS,
                             WORLD, FRIENDS, EFFECTS, ADDONS, WORKSHOP, OUTFIT, MODEL, FEEDBACK, OPTIONS}, kUpper = 9;
static_assert(sizeof kTabOrder / sizeof *kTabOrder == kTabs, "every tab has its place");
constexpr float kBarTop = Y0 - .010f, kTabRow = .0275f, kEdge = kBarTop - .007f, kTabRoom = X1 - X0 - .112f;  // kEdge: where the menu's back begins; kTabRoom: beside the search
const char kSoon[] = "Coming soon";
int tabPlace(int i) { return int(std::find(kTabOrder, kTabOrder + kTabs, i) - kTabOrder); }
bool g_soonSaid = true;  // tabRow(): "Coming soon" stands behind the grey names. Not where the row has no room for it (a 4:3 picture): there the bottom line says it, with the mouse on the name
float tabWords(int i, float size) { return textWide(kTabNames[i], size) + (tabSoon(i) && g_soonSaid ? textWide(kSoon, size * .85f) + .006f : 0); }
struct TabRow { float size, gap, all; };
TabRow tabRow(bool upper) {  // many of them: closer together first, then smaller letters
    for (g_soonSaid = true;; g_soonSaid = false) {
        float words = 0;
        int n = 0;
        for (int k = upper ? 0 : kUpper; k < (upper ? kUpper : kTabs); ++k) if (tabOn(kTabOrder[k])) words += tabWords(kTabOrder[k], kText1), ++n;
        if (!n) return {kText1, 0, 0};
        const float gap = within((kTabRoom - words) / n, .013f / g_wide, .034f / g_wide), size = std::min(kText1, kText1 * (kTabRoom - gap * n) / words);
        if (size >= .0165f || !g_soonSaid) return {size, gap, words * size / kText1 + gap * n};
    }
}
Box tabBox(int i) {  // as wide as its name needs; none for one that doesn't show
    if (!tabOn(i)) return {0, 0, 0, 0};
    const int at = tabPlace(i);
    const bool upper = at < kUpper;
    const TabRow r = tabRow(upper);
    float x = X0 + .002f;
    for (int k = upper ? 0 : kUpper; k < at; ++k) if (tabOn(kTabOrder[k])) x += tabWords(kTabOrder[k], r.size) + r.gap;
    return {x, kBarTop + (upper ? 0 : kTabRow), tabWords(i, r.size) + r.gap, kTabRow};
}
Box searchBox() { return {X1 - .104f, kBarTop + .004f, .1f, .031f}; }
// The buttons: squares with a picture, or a list of words.
struct Grid { bool pics; int cols, rows; float w, h; };
bool mapsTab(); bool mapsAct(const Item& i); bool mapsClick(float x, float y); std::vector<const Item*> mapsShown(); void drawMaps(float mx, float my, bool empty); std::string mapsFoot(uint32_t* rgba); void drawMapTile(const Item& i, const Box& b, float mx, float my); float mapsStrip();  // maps.h
int effectsMost(); void drawEffects(float mx, float my); bool effectsClick(float x, float y); bool effectsNameClick(float x, float y); bool effectsTyped(int vk); bool effectsNaming(); void effectsOver(const char* why);  // effects.h
Grid grid() {
    const float room = X1 - X0 - kSide - .02f, high = kBottom - kTop;
    if (g_tab == DUPES) return {true, 5, 5, room / 5, (high - .026f) / 5};  // below them a line about the server
    if (g_tab == EFFECTS) return {true, 4, 4, room / 4, high / 4};  // only for the scroll bar: effects.h lays its cards out itself
    if (g_tab == MAPS) return {false, 4, 3, room / 4, (high - mapsStrip()) / 3};  // a picture and two lines each (maps.h)
    if (g_tab > PILLS && g_tab != FAVORITES && g_tab != ADDONS && g_tab != MODEL) return {false, 3, int(high / kRowH), room / 3, kRowH};  // Player Model: the people, with pictures
    const int cols = std::max(3, int(room / (kPic / g_wide))), rows = int(high / kPic);
    return {true, cols, rows, room / cols, high / rows};
}
Box tileBox(const Grid& g, int i) { return {X0 + kSide + .006f + g.w * (i % g.cols), kTop + (i / g.cols) * g.h, g.w - kGap * (g.pics ? .6f : 1), g.h - kGap}; }
#include "lookup.h"
bool hidden(const Item& i) { return g_noSpoilers && i.special && !g_seen.count(i.key); }
#include "finding.h"
#include "recent.h"
std::vector<int> sideCats();  // outfit.h: the tabs Outfit and Player Model
std::vector<int> cats() {  // 0: all; those with nothing to show stay out. Below 0, in Props: to the mounted games and back (hl2props.h)
    if (g_tab == OUTFIT || g_tab == MODEL) return sideCats();
    if (g_tab == FEEDBACK) return {1, 2, 3, 4};
    if (g_tab == MAPS || hl2::on()) return {};  // the games are down the side there: gamerows.h
    const Tab& t = g_tabs[g_tab];
    std::vector<char> any(t.cats.size());
    for (const Item& i : t.items)
        if (i.ok && !hidden(i)) any[size_t(i.cat)] = 1;
    std::vector<int> v;
    for (size_t i = 0; i < any.size(); ++i)
        if (any[i]) v.push_back(int(i) + 1);
    if (v.size() > 1 || (v.size() == 1 && g_tab == FAVORITES && v[0] == kRecentCat + 1)) v.insert(v.begin(), 0);  // Recent never stands for all
    else v.clear();
    if (g_tab == PROPS) v.insert(v.begin(), hl2::ROW_MOUNTED);
    return v;
}
Box catBox(size_t i, size_t n) {  // closer together when there are many
    const float h = std::min(kRowH, (kBottom - kTop) / float(n));
    return {X0 + .006f, kTop + i * h, kSide - .008f, h - kGap};
}
std::vector<const Item*> outfitShown();  // outfit.h
std::vector<const Item*> shown() {
    if (g_tab == OUTFIT || g_tab == MODEL) return outfitShown();
    if (g_tab == MAPS) return mapsShown();
    if (hl2::on()) return hl2::shown();
    std::vector<const Item*> v;
    const std::string s = searched();
    for (const Item& i : g_tabs[g_tab].items)
        if (i.ok && !hidden(i) && (s.empty() ? g_cat[g_tab] ? i.cat == g_cat[g_tab] - 1 : !lately(i) : !lately(i) && finds(i.low, s))) v.push_back(&i);
    findElsewhere(s, &v);
    return v;
}
int hiddenCount() {
    int n = 0;
    for (int tab : {VEHICLES, WEAPONS, PEOPLE, ANIMALS})
        for (const Item& i : g_tabs[tab].items) n += i.ok && hidden(i);
    return n;
}
int mostScroll(size_t n) {
    if (g_tab == EFFECTS) return effectsMost();
    const Grid g = grid();
    return std::max(0, int((n + g.cols - 1) / g.cols) - g.rows);
}

// The pictures: a file is opened when its button is first in view, a whole page at once (ViceHook only notes its name then and reads it in its own drawing
// thread: its public source, 0.3.2 and 0.4.0, which has no highest number either). It can't let go of one again, so there is an end to them. One of 128 x 128 takes 64 KB of video memory, and about 70 KB beside it: all 7000 are
// 437 MB, the pack's own 355 MB. 64 KB is the least the card gives: smaller files save nothing before 80 x 80, and those are blurred at 1440p (158 pixels
// high there). kMostPictures is the one number for it: with 7000 every picture of the pack has its place, whatever was looked at before, and 1130 of mounted
// games. Made smaller it still holds: the others keep their share then and Props has what is left.
// Without room a button has our symbol and its name.
constexpr int kMostPictures = 7000;
constexpr int MOUNTED = PILLS;  // the pills are the animals and need no share of their own: this one is for the props of the mounted games
struct Share { int kept, used; } g_shares[] = {{std::min(4100, kMostPictures - 1970), 0}, {310, 0}, {240, 0}, {100, 0}, {880, 0}, {240, 0}, {200, 0}};  // PROPS to PILLS
static_assert(kMostPictures >= 2500, "Props needs some too");
std::unordered_map<uint64_t, int> g_pictures;
int g_fresh = 0;
// What flies by opens none: more than a page went past in the last 300 ms, and it is still moving
bool g_flies = false;
void watchScroll(int page) {
    static std::vector<std::pair<ULONGLONG, int>> moved;  // when, and how many rows
    static int was = 0;
    const ULONGLONG t = GetTickCount64();
    if (!g_scroll) moved.clear();  // the top is where a tab opens
    else if (g_scroll != was) moved.push_back({t, std::abs(g_scroll - was)});
    was = g_scroll;
    while (!moved.empty() && t - moved.front().first >= 300) moved.erase(moved.begin());
    int rows = 0;
    for (const auto& m : moved) rows += m.second;
    g_flies = rows > page && t - moved.back().first < 100;
}
Share& shareOf(int tab, const Item& i) {
    if (!i.look.empty()) return g_shares[MOUNTED];
    if (tab == PROPS && g_tab > PILLS) return g_shares[ITEMS];  // the few you picked yourself: in Favorites, Dupes, Addons
    return g_shares[tab == PILLS ? ANIMALS : tab > PILLS ? PEOPLE : tab];  // above the pills: Player Model
}
bool mayOpen(const Share& mine) {
    int all = 0;  // those open, and the room kept for others
    for (const Share& s : g_shares) all += std::max(s.used, s.kept);
    return mine.used < mine.kept || all < kMostPictures;
}
std::string pictureFile(int tab, const Item& i) {
    if (!i.look.empty()) return hl2::icon(i);  // the player's own: mesh folder\icons\<game>\<name>.png
    char path[64];
    snprintf(path, sizeof path, tab == WEAPONS ? "Rykers\\icons\\w%08llX.png" : "Rykers\\icons\\%016llX.png", static_cast<unsigned long long>(i.key));
    return path;
}
int picture(int tab, const Item& i) {  // -1: none, -2: not yet
    const auto it = g_pictures.find(i.key);
    if (it != g_pictures.end()) return it->second;
    if (!i.look.empty() && !hl2::made(i)) return -1;  // its picture comes with it: its name till then
    Share& share = shareOf(tab, i);
    if (!mayOpen(share)) return -1;
    if (g_flies) return -2;
    const int p = createTexture(pictureFile(tab, i).c_str());
    share.used += p >= 0;
    return g_pictures[i.key] = p;
}
#include "favorites.h"
namespace news { void look(); std::string line(); }  // news.h
namespace workshop { bool mayLoad(const std::string& id, std::string* why); bool shown(); void look(ULONGLONG t); void tellKept(); bool click(float x, float y); bool wheel(int v); void draw(float mx, float my); }  // workshop.h
#include "addons.h"
void listBuilds();  // builds.h
void dupesShown();
void findOutfits();  // outfit.h
void open(ULONGLONG t) {
    hl2::refresh();  // the games' lists, when they changed
    listBuilds();
    findOutfits();
    publicSuits();
    readFavorites();
    showFavorites();
    addons::look(t);
    addons::show();
    workshop::look(t);
    g_longUntil = 0;  // what was said before would lie over the menu
    workshop::tellKept();
    news::look();
    if (((g_tab == ADDONS || g_tab == WORKSHOP) && !tabOn(g_tab)) || tabSoon(g_tab)) g_tab = PROPS;
    if (g_tab == DUPES) dupesShown();
    g_open = true;
    g_openedAt = GetTickCount64();  // after the reading above: a slow one (many addons) must not look like Q held down
}
void close() { g_open = g_typing = g_choosing = g_keysShown = false; }
void spoilerSwitch() {  // on at once, off only when asked twice
    static ULONGLONG until = 0;
    const ULONGLONG t = GetTickCount64();
    if (g_noSpoilers && t > until) {
        until = t + 10000;
        return notify("This would show people and things from further on in the story. Click No Spoilers once more to really turn it off");
    }
    until = 0;
    setNoSpoilers(!g_noSpoilers);
    notify(g_noSpoilers ? "No Spoilers is on: you only see what you've met in your story" : "No Spoilers is off: everything shows");
}
bool skyDo(uint64_t key) {  // the time and the weather: yours, or a friend's wish. Only what the Weather tab offers
    if (key & kIsWeather) {
        const Item* const w = itemOf(WORLD, key);
        if (w && w->ok) setWeather(*w);
        return w && w->ok;
    }
    switch (key) {
        case MORNING: return clockTo(7, 0), true;
        case NOON: return clockTo(12, 0), true;
        case SUNSET: return clockTo(19, 0), true;
        case MIDNIGHT: return clockTo(0, 0), true;
        case LATER: return clockTo(CLOCK::GET_CLOCK_HOURS() + 1, CLOCK::GET_CLOCK_MINUTES()), true;
        case EARLIER: return clockTo(CLOCK::GET_CLOCK_HOURS() - 1, CLOCK::GET_CLOCK_MINUTES()), true;
        case STOP_CLOCK: return stopClock(!g_clockStopped), notify(g_clockStopped ? "The clock stands still" : "The clock runs again"), true;
        case NO_THINK: return setNoThink(!g_noThink), notify(g_noThink ? "Everybody stands still now" : "They think for themselves again"), true;
        case OWN_WEATHER: return ownWeather(), notify("The weather is the game's again"), true;
    }
    return false;
}
bool isSky(uint64_t key) { return (key & kIsWeather) || (key >= NOON && key <= OWN_WEATHER); }
bool buildClick(uint64_t key);  // builds.h
void dupeAct(const Item& i);
void listBuilds();
void takeGun(Gun g);
bool emoteClick(uint64_t key);  // emotes.h
bool photoClick(uint64_t key);  // photo.h
bool stationClick(uint64_t key);  // gamesongs.h
bool bugClick(uint64_t key);      // bugmark.h
bool feedbackClick(float x, float y); void feedbackTyped(int vk); void drawFeedback(float mx, float my, ULONGLONG t);  // feedback.h
bool photoTickBox(const Item& i, const Box& b, bool hot);
bool raceAct(const Item& i);  // races.h
#include "askfirst.h"
void removeTies() {  // also those of a copy, of a saved build and of a balloon, which Z doesn't know one by one. Wheels and the parts of tools stay on
    prune();
    int n = 0;
    for (const Link& l : std::vector<Link>(g_links)) {
        const bool own = std::any_of(g_made.begin(), g_made.end(), [&](const Thing& t) { return t.kind == LINK && t.link == l.id; });
        if (own || (!l.wheel && l.kind != L_WELD)) n += unlink(l.id);
    }
    prune();
    notify(n ? ("Removed " + std::to_string(n)).c_str() : "There was nothing to remove");
}
bool placeAct(const Item& i);  // places.h
int raceBox(uint64_t key);
bool outfitAct(const Item& i);  // outfit.h
bool showsReal();  // pointed.h
void setShowsReal(bool on);
bool keepLitOn();  // keeplit.h
void setKeepLit(bool on);
bool mapLightsOn();  // maplights.h
void setMapLights(bool on);
bool mapFloorsOn();  // walk.h
void setMapFloors(bool on);  // maps.h
bool slabsShown();
void showSlabs(bool on);
void turnTo(int tab, int cat);
void ragdollAsk();  // ragdollkey.h
namespace firststeps { void again(); }
void act(const Item& i) {
    if (mapsAct(i)) return;  // maps.h: a map's page; Go Back from a map
    if (outfitAct(i)) return;
    if (placeAct(i) || raceAct(i)) return;
    if (hl2::on() && i.look.empty() && i.key >= hl2::kGameTile && i.key < hl2::kGameTile + hl2::g_games.size()) {  // a game: its props
        hl2::g_at = hl2::g_games[size_t(i.key - hl2::kGameTile)].id, bringRow(hl2::gameRow());
        return turnTo(PROPS, 0);
    }
    if (g_tab == OPTIONS && buildClick(i.key)) return;
    if (g_tab == DUPES) return dupeAct(i);
    const int tab = tabOf(i);
    if (tab == OPTIONS && (emoteClick(i.key) || photoClick(i.key) || stationClick(i.key) || bugClick(i.key))) return;
    if (tab == PEOPLE && zombieClick(i)) return;
    if (g_tab == WEAPONS && g_choosing) {
        g_toGive = uint32_t(i.key);
        g_choosing = false;
        return takeGun(TOOL_GUN), notify(("The tool gives: " + i.name).c_str());
    }
    if (tab < WORLD) return recentAdd(tab, i), spawn(tab, i);
    if (g_tab == FRIENDS) { friendsAct(int(i.key)); return; }
    if ((g_tab == WORLD && isSky(i.key)) || (g_tab == OPTIONS && i.key == NO_THINK)) {  // everybody's, whoever changes it
        if (g_net.role() == net::IN_GAME) askSky(i.key), notify(i.name.c_str());
        else skyDo(i.key);
        return;
    }
    if (i.key >= STARS && i.key <= STARS + 6) return setStars(int(i.key) - STARS);
    switch (int(i.key)) {
        case UNDO: return undo();
        case NO_PROPS: prune(); return askFirst(NO_PROPS, count(PROP)) ? void() : removeAll({PROP});
        case NO_CARS: return removeAll({CAR});
        case NO_PEOPLE:
            if (endZombies() && !count(PERSON)) return notify("The zombies are gone");
            return removeAll({PERSON});
        case NOTHING_LEFT:
            if (endZombies() && g_made.empty()) return notify("The zombies are gone");
            prune();
            return askFirst(NOTHING_LEFT, g_made.size()) ? void() : removeAll({LINK, PROP, CAR, PERSON});
        case NO_SPOILERS: return spoilerSwitch();
        case SOUNDS: setSounds(!sounds::g_on); return notify(sounds::g_on ? "Menu sounds are on" : "Menu sounds are off");
        case FIRST_STEPS: return firststeps::again(), close();
        case VOLUME: setLoud(sounds::g_loud >= 100 ? 25 : sounds::g_loud + 25); return notify(sounds::g_on ? ("Menu volume: " + std::to_string(sounds::g_loud) + "%").c_str() : "Menu sounds are off: click Menu Sounds to hear them");
        case COLOUR: return pickColour(paletteAt() + 1);
        case THIS_ONE: return removeThis();
        case NO_TIES: return removeTies();
        case LET_GO: thaw(0), thaw(1); return;
        case HEAT:
            g_heatAsked = true;
            return notify("Looking for the heat: this takes some seconds");
        case NEVER_WANTED:
            setNeverWanted(!neverWanted());
            return notify(neverWanted() ? "Never Wanted is on: no stars, whatever you do" : "Never Wanted is off");
        case TO_STORY: close(); return press();
        case KEYS: g_keysShown = true; return;
        case 870: return ragdollAsk();  // ragdollkey.h
        case AUTOSAVE: return counts::click(counts::BOX);
        case GO_ON_STORY: return counts::click(counts::FROM_STORY);
        case GO_ON_WORLD: return counts::click(counts::FROM_WORLD);
        case COOP_STORY: return coop::click();
        case OUR_SETS: setOurs(!ours()); return notify(ours() ? "Our own stations and channels are on the dial too" : "Only the game's own radio and TV, and Ryker's Station in cars");
        case SHOW_REAL: setShowsReal(!showsReal()); return notify(showsReal() ? "Show The Real Thing is on: rest the mouse on a prop and it shows beside the menu" : "Show The Real Thing is off");
        case START_IN: setStartIn(!g_startIn); return notify(g_startIn ? "From the next start on, the game goes into sandbox when you walk or look around" : "From the next start on, the game stays in your story until you press *");
        case QUICK_RESPAWN: setQuick(!g_quick); return notify(g_quick ? "Quick respawn is on: up again in 3 seconds" : "Quick respawn is off: when you die the game loads everything again, about 25 seconds");
        case KEEP_LIT: setKeepLit(!keepLitOn()); return notify(keepLitOn() ? "Keep Maps Visible is on: near the maps at sea a small prop of the game's stays in view, so the game draws the map" : "Keep Maps Visible is off: with only sea and sky in view a map may not show");
        case MAP_LIGHTS: setMapLights(!mapLightsOn()); return notify(mapLightsOn() ? "Map Lights are on: on a map its own lamps light it, the nearest ones" : "Map Lights are off: a map is lit by the sky only");
        case MAP_FLOORS: return setMapFloors(!mapFloorsOn());
        case SHOW_SLABS: showSlabs(!slabsShown()); return notify(slabsShown() ? "Map floor slabs show (to see how the floor works)" : "Map floor slabs are hidden");
    }
}
namespace firststeps { bool click(float x, float y); void again(); void tick(bool may, ULONGLONG t); }  // firststeps.h
void turnTo(int tab, int cat) {
    if (tabSoon(tab)) return;
    g_tab = tab;
    if (tab == FAVORITES) showFavorites();
    if (tab == ADDONS) addons::show();
    if (tab == DUPES) dupesShown();
    if (tab != WEAPONS) g_choosing = false;
    g_cat[tab] = cat;
    g_scroll = 0;
    g_search.clear();
}
bool listClick(float x, float y);  // serverlist.h
#include "cloud.h"
#include "builds.h"
#include "panel.h"
#include "gamerows.h"
#include "lacking.h"
#include "keybind.h"
#include "numlock.h"
#include "help.h"
#include "outfit.h"
#include "countsmenu.h"
#include "workshop.h"
#include "news.h"
void click(float x, float y) {
    if (firststeps::click(x, y)) return sounds::play(sounds::CLICK);
    if (keysClick(x, y)) return sounds::play(sounds::CLICK);
    if (effectsNameClick(x, y)) return sounds::play(sounds::CLICK);
    if (panelClick(x, y)) return sounds::play(sounds::CLICK);
    if (sheetClick(x, y)) return sounds::play(sounds::CLICK);
    const bool asked = g_typing && g_ask;
    g_typing = g_tab != FEEDBACK && searchBox().has(x, y);
    if (g_typing) { if (asked && g_ask == ASK_MINE) keepFriends(); g_ask = NOTHING_ASKED; return; }
    if (asked && g_ask == ASK_THEIRS) return;  // away with the question, and nothing else
    for (int i = 0; i < kTabs; ++i)
        if (tabBox(i).has(x, y)) { if (tabSoon(i)) return; return sounds::play(sounds::CLICK), turnTo(i, g_cat[i]); }
    if (listsGames() && gameRowClick(x, y)) return sounds::play(sounds::CLICK);
    const std::vector<int> c = cats();
    for (size_t i = 0; i < c.size(); ++i)
        if (catBox(i, c.size()).has(x, y)) return sounds::play(sounds::CLICK), c[i] < 0 ? hl2::rowClick(c[i]) : turnTo(g_tab, c[i]);
    if (listClick(x, y) || outfitClick(x, y) || mapsClick(x, y) || hl2::click(x, y) || effectsClick(x, y) || workshop::click(x, y) || feedbackClick(x, y)) return sounds::play(sounds::CLICK);
    const std::vector<const Item*> v = shown();
    const Grid g = grid();
    if (x >= X1 - .013f && x < X1 && y >= kTop && y < kBottom) {  // the scroll bar
        g_scroll = int(mostScroll(v.size()) * (y - kTop) / (kBottom - kTop) + .5f);
        return;
    }
    for (int i = 0; g_tab != EFFECTS && i < g.cols * g.rows; ++i) {
        const size_t k = size_t(g_scroll * g.cols + i);
        if (k >= v.size() || !tileBox(g, i).has(x, y)) continue;
        const Item it = *v[k];
        sounds::play(sounds::CLICK);
        if (g_tab == OPTIONS && it.key == COLOUR) return pickColour(swatchAt(tileBox(g, i), x));
        return act(it);
    }
}
void typed(int vk) {
    if (keyWaits()) return;  // the key comes in keybind.h
    if (vk == VK_NEXT || vk == VK_PRIOR) g_scroll = std::max(0, std::min(mostScroll(shown().size()), g_scroll + (vk == VK_NEXT ? 1 : -1) * grid().rows));
    if (!g_typing || renameTyped(vk) || effectsTyped(vk)) return;
    if (g_tab == FEEDBACK) return feedbackTyped(vk);
    if (g_tab == FRIENDS && g_ask) return typedHere(vk);
    if (g_tab == FRIENDS) {  // there it is your name
        const bool big = g_name.empty() || g_name.back() == ' ';
        if (((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk == VK_SPACE && !g_name.empty())) && g_name.size() < net::kName) g_name += char(big ? vk : tolower(vk));
        else if (vk == VK_BACK && !g_name.empty()) g_name.pop_back();
        else if (vk == VK_RETURN) g_typing = false;
        else return;
        return keepFriends();
    }
    const char c = vk == VK_SPACE && !g_search.empty() ? ' ' : typedChar(vk);
    if (c && g_search.size() < 24) g_search += c;
    else if (vk == VK_BACK && !g_search.empty()) g_search.pop_back();
    else if (vk == VK_RETURN) g_typing = false;
    else return;
    g_scroll = 0;
}
std::string spaced(std::string s) { std::replace(s.begin(), s.end(), '_', ' '); return s; }  // so a long name of another game wraps
std::vector<std::string> nameLines(const Box& b, const std::string& s) {
    constexpr float size = .0165f;
    const float room = b.w - .004f;
    std::vector<std::string> l(1);
    for (const std::string& w : split(s, ' ')) {
        if (!l.back().empty() && textWide(l.back() + " " + w, size) > room * 1.1f) l.emplace_back();  // a tenth too wide is still written, a little smaller
        l.back() += (l.back().empty() ? "" : " ") + w;
    }
    if (l.size() > 4) l.resize(4);
    return l;
}
void nameIn(const Box& b, const std::string& s) {  // the name of something without a picture, over a few lines
    constexpr float size = .0165f;
    const float room = b.w - .004f;
    const std::vector<std::string> l = nameLines(b, s);
    for (size_t i = 0; i < l.size(); ++i) text(l[i], b.x + b.w / 2, b.y + b.h / 2 + (float(i) - l.size() / 2.f) * size * 1.15f, fitting(l[i], size, room, .0138f), kText, 1, b.w);
}
#include "symbols.h"
namespace pointed { void over(const Item* i, int tab); bool shown(float mx); void draw(); }  // pointed.h
void pointedOff();
#include "serverlist.h"
#include "races_off.h"
void drawSoonTab(const Box& b, const char* name, float size) {  // a tab that isn't open yet: grey, "Coming soon" behind its name
    if (!g_soonSaid) return textMid(name, b.x + b.w / 2, b, size, kSoonText, 1, b.w);
    const float x = b.x + (b.w - textWide(name, size) - textWide(kSoon, size * .85f) - .006f) / 2;
    textMid(name, x, b, size, kSoonText, 0, b.w);
    textMid(kSoon, x + textWide(name, size) + .006f, b, size * .85f, kSoonText, 0, b.w);
}
void draw(float mx, float my) {
    if (g_keysShown) return drawKeys();
    g_fresh = 12;
    outfitRefresh(GetTickCount64());  // the clothes on the tab Outfit
    drawRect(X0 - .004f, kEdge, X1 - X0 + .008f, Y1 + .007f - kEdge, kBack);
    const float letters[2] = {tabRow(true).size, tabRow(false).size};
    for (int i = 0; i < kTabs; ++i) {  // only words; the open one has a line under it
        if (!tabOn(i)) continue;
        const Box b = tabBox(i);
        const float size = letters[tabPlace(i) >= kUpper];
        if (tabSoon(i)) { drawSoonTab(b, kTabNames[i], size); continue; }
        const bool on = i == g_tab, hot = b.has(mx, my);
        textMid(kTabNames[i], b.x + b.w / 2, b, size, on || hot ? kText : kDim, 1, b.w);
        if (on || hot) drawRect(b.x + .004f, b.y + b.h - .0025f, b.w - .008f, .0025f, on ? kSand : kRule);
    }
    const Box s = searchBox();
    const std::string& in = g_tab == FRIENDS ? g_name : g_search;
    const bool typing = g_typing && !g_ask && !g_renaming && !effectsNaming() && !keyWaits(), hint = in.empty() && !typing;
    if (g_tab != FEEDBACK) {
        rect(s, s.has(mx, my) || typing ? kHot : kPanel);
        if (typing) drawRect(s.x, s.y + s.h - .002f, s.w, .002f, kSand);
        textMid(hint ? g_tab == FRIENDS ? "Your name" : "Search" : in + (typing && GetTickCount64() / 500 % 2 ? "|" : ""), s.x + .006f, s, kText1, hint ? onHot(kDim, s.has(mx, my)) : kText, 0, s.w - .01f);
    }
    const Tab& t = g_tabs[g_tab];
    const std::vector<int> c = cats();
    if (listsGames()) drawGameRows(mx, my);
    else if (g_cat[g_tab] && std::find(c.begin(), c.end(), g_cat[g_tab]) == c.end()) g_cat[g_tab] = 0;
    for (size_t i = 0; i < c.size(); ++i) {
        const Box b = catBox(i, c.size());
        const bool on = c[i] >= 0 && g_search.empty() && g_cat[g_tab] == c[i];
        sideRow(b, c[i] < 0 ? "Mounted Games" : c[i] ? t.cats[size_t(c[i] - 1)] : "All", on, mx, my);
    }
    const std::vector<const Item*> v = shown();
    const Grid g = grid();
    const int most = mostScroll(v.size());
    g_scroll = std::min(g_scroll, most);
    watchScroll(g.rows);
    const Item* under = nullptr;
    Box where{};
    for (int i = 0; g_tab != EFFECTS && i < g.cols * g.rows; ++i) {
        const size_t k = size_t(g_scroll * g.cols + i);
        if (k >= v.size()) break;
        const Box b = tileBox(g, i);
        const bool hot = b.has(mx, my);
        rect(b, hot ? kHot : kTile);
        if (hot) under = v[k], where = b;
        if (g_tab == DUPES) { drawDupe(*v[k], b, hot); continue; }
        if (g_tab == MAPS) { drawMapTile(*v[k], b, mx, my); continue; }
        if (g.pics) {
            int p = v[k]->key < 0x100 ? -1 : picture(tabOf(*v[k]), *v[k]);
            if (p == -2) p = -1;  // its symbol and name till the picture is there
            const float h = b.h * .96f, w = h / g_wide;
            if (p >= 0) drawImage(p, b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, w, h, 1.f);
            else if (p == -1 && (v[k]->key < 0x100 && tabOf(*v[k]) != ITEMS || !v[k]->look.empty() || hl2::on())) nameIn(b, hl2::on() || !v[k]->look.empty() ? spaced(v[k]->name) : v[k]->name);
            else if (p == -1) symbols::draw(tabOf(*v[k]), *v[k], b);
            if (p < 0 && !v[k]->look.empty() && !hl2::made(*v[k])) {  // never made: greyed out, with a line while it is being made
                drawRect(b.x, b.y, b.w, b.h, (kBack & 0xFFFFFF00u) | 0x70);
                if (hl2::coming(*v[k])) drawRect(b.x, b.y + b.h - .004f, b.w * (GetTickCount64() % 1000) / 1000.f, .004f, kSand);
            }
            if (v[k]->from >= 0 && g_tab <= PILLS) text(kTabNames[v[k]->from], b.x + .003f, b.y + .002f, .0138f, onHot(kDim, hot), 0, b.w);  // found in another tab
            if (favorite(tabOf(*v[k]), v[k]->key)) drawRect(b.x + b.w - .012f / g_wide, b.y + .004f, .008f / g_wide, .008f, kSand);  // a favorite
            continue;
        }
        if (photoTickBox(*v[k], b, hot)) continue;
        const int worn = g_tab == OUTFIT ? pieceWorn(v[k]->key) : -1;  // a piece of clothing: -1 no box, 0 not on, 1 on
        const bool listed = g_tab == FRIENDS && v[k]->key == ON_LIST, theirs = g_tab == FRIENDS && v[k]->key == THEIR_CLOTHES, lifts = g_tab == FRIENDS && v[k]->key == MAY_CARRY, hurts = g_tab == FRIENDS && v[k]->key == MAY_HURT, pinned = g_tab == FRIENDS && v[k]->key == ON_MAP, starts = g_tab == FRIENDS && v[k]->key == AT_HOST, box = worn >= 0 || starts || theirs || listed || lifts || hurts || pinned || (g_tab == OPTIONS && raceBox(v[k]->key) >= 0) || (g_tab == OPTIONS && (v[k]->key == NO_SPOILERS || v[k]->key == SOUNDS || v[k]->key == NO_THINK || v[k]->key == NEVER_WANTED || v[k]->key == AUTOSAVE || v[k]->key == COOP_STORY || v[k]->key == QUICK_RESPAWN || v[k]->key == START_IN || v[k]->key == SHOW_REAL || v[k]->key == OUR_SETS || v[k]->key == KEEP_LIT || v[k]->key == MAP_LIGHTS || v[k]->key == MAP_FLOORS || v[k]->key == SHOW_SLABS));
        const bool isOn = worn >= 0 ? worn == 1 : g_tab == OPTIONS && raceBox(v[k]->key) >= 0 ? raceBox(v[k]->key) > 0 : listed ? g_onList : lifts ? g_mayCarry : hurts ? g_mayHurt : pinned ? g_onMap : starts ? g_atHost : theirs ? g_theirClothes : v[k]->key == NO_SPOILERS ? g_noSpoilers : v[k]->key == SOUNDS ? sounds::g_on : v[k]->key == NO_THINK ? g_noThink : v[k]->key == AUTOSAVE ? counts::on() : v[k]->key == COOP_STORY ? coop::isOn() : v[k]->key == QUICK_RESPAWN ? g_quick : v[k]->key == START_IN ? g_startIn : v[k]->key == SHOW_REAL ? showsReal() : v[k]->key == OUR_SETS ? ours() : v[k]->key == KEEP_LIT ? keepLitOn() : v[k]->key == MAP_LIGHTS ? mapLightsOn() : v[k]->key == MAP_FLOORS ? mapFloorsOn() : v[k]->key == SHOW_SLABS ? slabsShown() : neverWanted();
        const std::string label = box ? v[k]->name + (isOn ? ": On" : worn >= 0 ? "" : ": Off") : hl2::on() || !v[k]->look.empty() ? spaced(v[k]->name) : g_tab == OPTIONS && v[k]->key == COLOUR ? v[k]->name + ": " + colourName() : v[k]->name;
        const bool volume = g_tab == OPTIONS && v[k]->key == VOLUME, colour = g_tab == OPTIONS && v[k]->key == COLOUR;
        const float room = b.w - .014f - (box ? toggleWide() + .006f : volume ? .046f : colour ? kSwatchW * kPaletteN + .006f : 0), size = fitting(label, kText1, room, .0138f);  // a long one is written a little smaller, so that On and Off still show
        textMid(label, b.x + .008f, b, size, box && !isOn ? onHot(kDim, hot) : kText, 0, room + .002f);
        if (box) toggle(b.x + b.w - .006f, b, isOn);
        if (colour) drawSwatches(b);
        if (volume) for (int n = 0; n < 4; ++n) drawRect(b.x + b.w - .045f + n * .0102f, b.y + b.h / 2 - .003f, .0088f, .006f, sounds::g_on && n < sounds::g_loud / 25 ? kSand : kIdle);
    }
    if (outfitShows()) drawOutfits(mx, my, GetTickCount64());
    else if (g_tab == OUTFIT || g_tab == MODEL) outfitNote(v.empty());
    else if (g_tab == WORKSHOP) workshop::draw(mx, my);
    else if (g_tab == DUPES) v.empty() ? text("Nothing found", X0 + kSide + .02f, kTop + .02f, .022f, kDim, 0, .5f) : void();
    else if (g_tab == MAPS) drawMaps(mx, my, v.empty());
    else if (g_tab == FEEDBACK) drawFeedback(mx, my, GetTickCount64());
    else if (hl2::on() && hl2::g_none >= 0 && g_search.empty()) drawGamePage(hl2::g_none, hl2::stateOf(hl2::g_none), true, mx, my);
    else if (g_tab == EFFECTS) drawEffects(mx, my);
    else if (hl2::on() && v.empty() && g_search.empty()) {
        float y = kTop + .02f;
        for (const std::string& w : wrapped(hl2::note(), .019f, X1 - X0 - kSide - .04f)) text(w, X0 + kSide + .02f, y, .019f, kDim, 0, 1.f), y += .024f;
    }
    else if (v.empty() && g_tab == FAVORITES && g_search.empty()) {
        float y = kTop + .02f;
        for (const std::string& w : wrapped("Right click a thing in another tab, like Props or Vehicles, to keep it here", .019f, X1 - X0 - kSide - .04f)) text(w, X0 + kSide + .02f, y, .019f, kDim, 0, 1.f), y += .024f;
    }
    else if (v.empty()) drawEmpty();
    if (most > 0) {
        const float all = kBottom - kTop, h = std::max(.03f, all * g.rows / float(most + g.rows));
        const bool hot = mx >= X1 - .013f && mx < X1 && my >= kTop && my < kBottom;
        drawRect(X1 - .0075f, kTop, .0025f, all, kPanel);
        drawRect(X1 - .0075f, kTop + (all - h) * g_scroll / most, .0025f, h, hot ? kSand : kFrame);
    }
    if (under && g.pics) {  // its name, as you point at it
        const float w = textWide(under->name, kText1) + .014f, x = std::max(X0, std::min(X1 - w, where.x + where.w / 2 - w / 2)), y = where.y + where.h + .003f;
        const Box name{x, y, w, .029f};
        rect(name, kTip);
        textMid(under->name, x + w / 2, name, kText1, kText, 1, 1.f);
    }
    if (g_tab == OPTIONS) countsNote();
    if (g_tab == DUPES) drawDupes(mx, my, GetTickCount64());
    if (g_tab == OPTIONS && int(v.size()) <= (g.rows - 2) * g.cols) {  // where the buttons leave room for it
        char n[200];
        snprintf(n, sizeof n, g_noSpoilers ? "No Spoilers hides %d things you haven't come across in your story yet." : "No Spoilers is off: things from further on in the story show too.", hiddenCount());
        text(n, X0 + kSide + .008f, kBottom - .05f, .018f, kDim, 0, 1.f);
        if (g_noSpoilers) text("They turn up here once you've seen them in story mode.", X0 + kSide + .008f, kBottom - .028f, .018f, kDim, 0, 1.f);
        raceText();
    }
    if (g_tab == FRIENDS) {
        const float under = drawStatus(status(GetTickCount64()), choosing() ? kPart0 : kTop + float((int(v.size()) + g.cols - 1) / g.cols) * kRowH + .004f);
        if (!choosing()) friendsText(X0 + kSide + .008f, under + .004f);
        else if (drawParts(mx, my), g_guide) drawGuide();
        else drawList(mx, my, GetTickCount64());
    }
    char foot[240];
    const char* const does = under && (g_tab == FAVORITES || g_tab == ADDONS || under->from >= 0) ? nullptr : g_tab == WEAPONS ? g_choosing ? "the tool gives this one" : "take it" : g_tab == ITEMS ? "use it    Shift and click: put it down for anybody" : g_tab == PILLS ? "become it" : hl2::on() && hl2::g_at.empty() && g_search.empty() ? "open it" : g_tab < WORLD || g_tab == FAVORITES || g_tab == ADDONS ? "make it where you look" : g_tab == OUTFIT ? onLastTab() ? "put it on" : "put it on, or take it off" : g_tab == MODEL && !onLastTab() ? "play as this person" : g_tab == EFFECTS ? "a picture for its settings, its switch for on or off" : g_tab == DUPES ? "take it in the Tool Weapon" : "do it";
    const int from = under && (g_tab == FAVORITES || g_tab == ADDONS || under->from >= 0) ? tabOf(*under) : PROPS;
    snprintf(foot, sizeof foot, "Click: %s%s    Z: undo    Q: close",
             does ? does : from == WEAPONS ? "take it" : from == ITEMS ? "use it    Shift and click: put it down" : from == PILLS ? "become it" : "make it where you look",
             g_tab == FAVORITES ? "    Right click: out of here" : g_tab == DUPES ? kCoop ? "    Right click: name, share, throw away" : "    Right click: name, throw away" : (g_tab <= PILLS || g_tab == ADDONS) && !(hl2::on() && hl2::g_at.empty() && g_search.empty()) ? "    Right click: favorite" : "");
    if (effectsNaming()) snprintf(foot, sizeof foot, "Type a name    Enter: save    Esc: never mind");
    char made[80];
    snprintf(made, sizeof made, "Made: %zu props, %zu cars, %zu people", count(PROP), count(CAR), count(PERSON));
    text(made, X1 - .006f, Y1 - .024f, kText2, kDim, 2, .3f);
    uint32_t hue = kSand;
    std::string other = cutRow(mx, my);
    if (!other.empty()) hue = kDim;
    else other = g_tab == OPTIONS ? news::line() : g_tab == MAPS ? mapsFoot(&hue) : "";
    for (int i = 0; i < kTabs; ++i) if (tabSoon(i) && tabBox(i).has(mx, my)) other = std::string(kTabNames[i]) + ": coming soon", hue = kDim;
    text(other.empty() ? foot : other, X0 + .008f, Y1 - .024f, kText2, other.empty() ? kDim : hue, 0, X1 - X0 - .03f - textWide(made, kText2));
    pointed::over(g.pics && g_tab != DUPES && g_tab != MAPS ? under : nullptr, under ? tabOf(*under) : PROPS);
    pointed::shown(mx) ? pointed::draw() : drawPanel(mx, my);
}
void standUp();  // seats.h
void land();     // fly.h
void stopEmote();                // emotes.h
void endPhoto(const char* why);  // photo.h
void vestsOff();                 // vest.h
void keepLitOff(const char* why);  // keeplit.h
void mapLightsOff(const char* why);  // maplights.h
void mapLightsGone();
void mapsLeaving();    // maps.h
void mapsUnloading();
void leaving() {  // sandbox is ending: the story save that is loaded next throws away what was made
    mapsLeaving();  // first: back on land, and the map let go
    hl2::leaving();  // the hosts show, and Vodka draws nothing more of them
    g_clothesChanged = false;  // the story's save brings its own
    ballOver("sandbox ends");
    close();
    g_orders.clear();
    g_new.clear();
    g_clean.clear();
    g_heatAsked = false;
    endZombies();  // none of it goes along into the story
    itemsLeaving();
    vestsOff();
    pointedOff();
    keepLitOff("sandbox ends");
    mapLightsOff("sandbox ends");
    raceLeaving();
    if (coop::holds()) coop::toStory();  // the host goes on in their story, and the friends stay connected
    else leaveFriends(false);
    endPhoto("sandbox ends");
    effectsOver("sandbox ends");
    stopEmote();
    standUp();
    land();
    sizeCamLeaving();
    resizeLeaving();
    toolsLeaving();
    policeLeaving();
    ownWeather();
    stopClock(false);
}
// Insert, or the game closes: the add-on forgets what it switched on and what it made, and the game doesn't. So all of that ends here, as it would on the way
// back to the story: Never Wanted, the clock, the weather, a camera, noclip, a seat, people who stand still, and the things themselves, which nothing could
// take away afterwards. Who is an animal stays one, and is known again after the reload (the game's own variables outlive the add-on).
void placesUnloading();  // places.h
void lifeUnloading();    // life.h
void lifeReloaded();
void ballUnloading();    // ball.h
void ballReloaded();
void unloading() {
    effectsOver("the add-on goes");  // in the story too: nothing of it may stay
    sizeCamOver("the add-on goes");
    hl2::unloading();  // before the bridge goes: the hosts show
    mapsUnloading();  // first: back where you were, and the map let go while the bridge is still held
    SetEnvironmentVariableA("RYKERS_SANDBOX_CLOTHES", g_clothesChanged && counts::playing() ? "1" : nullptr);  // before leaving() forgets it: autosave from the world stays refused after Insert
    lateNow();        // letgo.h: from here on at once, after letting go
    pointedOff();
    keepLitOff("the add-on goes");
    mapLightsOff("the add-on goes"), mapLightsGone();
    ballUnloading();  // first of all: you are in the middle of it
    placesUnloading();
    lifeUnloading();
    leaveFriends(false);  // co-op in story too: its ghosts go first
    if (counts::playing() && exists(me())) {
        prune();
        for (size_t i = g_made.size(); i-- > 0;)
            if (g_made[i].kind != LINK && !removeIt(g_made[i].e, g_made[i].kind)) freeze(g_made[i].e, false);  // the vehicle you sit in: a dupe may still hold it
        removeIt(g_half.e, g_half.kind);
        g_made.clear();
        leaving();
    } else leaveFriends(false);
    racesUnloading();
    for (const Entity& e : g_guarded) {  // whatever the reason was, it goes with us; but an animal stays one over a reload
        if (e == g_hidden) continue;
        if (exists(e)) ENTITY::SET_ENTITY_CAN_BE_DAMAGED(e, TRUE);
        else SetEnvironmentVariableA("RYKERS_SANDBOX_LIFE", "1");
    }
    if (g_input.mode) g_input.mode(INPUT_OFF);
    char b[80] = "";
    if (isPill()) snprintf(b, sizeof b, "%llX %llX %llX %llX %d", static_cast<unsigned long long>(g_was.a), static_cast<unsigned long long>(g_was.b), static_cast<unsigned long long>(g_pill.a), static_cast<unsigned long long>(g_pill.b), int(g_human));  // the fifth: a person's body
    SetEnvironmentVariableA("RYKERS_SANDBOX_PILL", *b ? b : nullptr);
}
void reloaded() {
    ballReloaded();
    lifeReloaded();
    racesReloaded();
    char b[80] = "";
    if (GetEnvironmentVariableA("RYKERS_SANDBOX_CLOTHES", b, sizeof b) == 1 && *b == '1') g_clothesChanged = true, logf("menu: clothes were changed piece by piece before the reload");
    SetEnvironmentVariableA("RYKERS_SANDBOX_CLOTHES", nullptr);
    unsigned long long v[4] = {};
    int human = 0;
    const DWORD n = GetEnvironmentVariableA("RYKERS_SANDBOX_PILL", b, sizeof b);
    SetEnvironmentVariableA("RYKERS_SANDBOX_PILL", nullptr);
    if (!n || n >= sizeof b || sscanf(b, "%llX %llX %llX %llX %d", &v[0], &v[1], &v[2], &v[3], &human) < 4) return;  // an older one wrote four
    g_was.a = v[0], g_was.b = v[1], g_pill.a = v[2], g_pill.b = v[3], g_hidden = g_was;  // watchPill drops it if they are gone
    g_human = human == 1;
    logf(g_human ? "menu: still in another body from before the reload" : "menu: still an animal from before the reload");
}
#include "hands.h"
#include "coop.h"
#include "life.h"
#include "places.h"
#include "walk.h"
#include "maps.h"
#include "effects_off.h"
#include "firststeps.h"
bool ballKeeps(const Entity& body);  // ball.h
bool keptSafe(const Entity& body) {  // every reason there is (menu.h: guardMe)
    return body.valid() && ((g_life.shield && body == g_life.on) || body == g_kept.on || body == g_hidden || body == g_carried.soft || ballKeeps(body) || (body == me() && placeSafe()) || body == mfloor::g_rideSafe || mfloor::newSafe(body));
}
#include "vest.h"
#include "pointed.h"
#include "keeplit.h"
#include "maplights.h"
#include "mapents.h"  // a mounted map's own doors, triggers, sounds and weather
#include "mapmarks.h"  // bullet marks on it
#include "ball_off.h"
#include "bugmark.h"
#include "feedback.h"
// Autosave is on and a save was loaded: sandbox goes on, but what is gone may have its number at somebody else now. All that remembers a thing lets go of it here.
void afterLoad() {
    const size_t had = g_made.size();
    prune();
    if (had && had == g_made.size()) return;  // only a respawn or a fast trip: all of it is still there
    logf("menu: a load with autosave on: %zu of %zu things are still there", g_made.size(), had);
    cityForget();
    g_links.erase(std::remove_if(g_links.begin(), g_links.end(), [](const Link& l) { return !mine(l.a) || (l.b.valid() && !mine(l.b)); }), g_links.end());
    g_devices.erase(std::remove_if(g_devices.begin(), g_devices.end(), [](const Device& d) { return !mine(d.e); }), g_devices.end());
    g_frozen.erase(std::remove_if(g_frozen.begin(), g_frozen.end(), [](const Entity& e) { return !mine(e); }), g_frozen.end());
    g_posed.erase(std::remove_if(g_posed.begin(), g_posed.end(), [](const Posed& p) { return !mine(p.e); }), g_posed.end());
    g_fighters.erase(std::remove_if(g_fighters.begin(), g_fighters.end(), [](const Fighter& f) { return !mine(f.e); }), g_fighters.end());
    g_new.erase(std::remove_if(g_new.begin(), g_new.end(), [](const Fresh& f) { return !mine(f.e); }), g_new.end());
    fall::g_stones.remove_if([](const fall::Stone& s) { return !mine(s.e); });
    rocketsOver();
    dupesOver();       // a copy on its way stops, and so does what still waited: it would be stuck on who has that number now
    g_builds.clear();
    g_raceMade.clear();
    g_going.clear();
    g_held = Held{};
    g_pick = Pick{};
    prune();  // and the ties
}
bool aircraft(const Entity& car) {  // by Kerosene's own list
    static uint64_t last = 0;
    static bool is = false;
    const uint64_t key = exists(car) ? keyOf(car) : 0;
    if (!key || key == last) return key && is;
    last = key, is = false;
    const Tab& t = g_tabs[VEHICLES];
    for (const Item& i : t.items)
        if (i.key == key && size_t(i.cat) < t.cats.size()) is = is || t.cats[size_t(i.cat)] == "Planes" || t.cats[size_t(i.cat)] == "Helicopters";
    return is;
}
#include "speed.h"
void tick(bool on, bool kerosene, bool clean, ULONGLONG t, float step) {
    static Watch q, z, esc, x, v;
    static bool wasOn = false, qDown = false;
    static ULONGLONG heldAt = 0;  // when Q was last really seen down
    lateTick(DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE);  // letgo.h: what was let go of a frame ago goes now
    const bool front = gameInFront(), qHit = q.pressed('Q') && front, zHit = z.pressed('Z') && front, escHit = esc.pressed(VK_ESCAPE) && front, xHit = x.pressed('X') && front, vHit = v.pressed('V') && front;
    if (wasOn && !on && DLC::GET_IS_LOADING_SCREEN_ACTIVE()) ballOver("a load", false);  // its things are gone, and their numbers may be somebody else's
    if (wasOn && !on) leaving();
    keepOutfits(!on ? now().state == SANDBOX_WAITING ? 0 : 3 : !counts::on() ? 1 : counts::g_choice == counts::FROM_WORLD ? 2 : 3, t);  // with autosave on it is the story that goes on, and its clothes
    wasOn = on;
    countsTick(t);
    gamesongs::settle(t);
    const bool loading = DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE;
    static bool wasLoading = false;
#ifdef MAKING_DIAG
    if (on && !loading && mdiag::startWanted() && sixmIn() && exists(me())) diagQueue(t);  // once the start dump is done: no extra call each tick
#endif
    mfloor::selfCheckTick(t, on && !loading);
    waysTick(t, !loading);  // addon\builtin.h: nothing at all unless a way was tried next to SixM. Also after sandbox: what comes late goes
    if (wasLoading && !loading && counts::holds()) afterLoad();
    if (wasLoading && !loading && !counts::playing()) standInLoaded();  // a story save: the flare gun given for sandbox went with sandbox's bag
    wasLoading = loading;
    speedTick(on, !loading && front);
    effects::tick(on, loading, kerosene, clean, t, step);  // before everything that writes on the screen
    if (!on && (loading || now().state == SANDBOX_STORY)) g_made.clear();  // gone with the load; until then they can still be cleaned up, if the player stays after all
    if (loading || !on || !g_menuKey) gameSetsOver();  // nobody looks after them then
    friendsTick(on, loading, clean, t, step);
    sixm::tick(t);
    cloudTick(t);
    vestTick(on, loading, t);
    pointed::tick(on, loading, t);
    keeplit::tick(on, loading, t);  // keeplit.h: a brick in view near the maps at sea
    if (!loading) watchBack(t);
    lifeTick(on, loading, clean, t);
    placesTick(on, loading, t);
    maps::tick(on, loading, t);  // maps.h: a trip, and the map's item for Vodka
    maplights::tick(on, loading, t);  // maplights.h: the map's own lamps, the nearest ones
    hl2::tick(on, loading, t);  // hl2props.h: the props of mounted games
    meshdraw::tick(t);  // the one list to Vodka, once a tick, after everybody added to it
    exploreTick(t, loading);  // races.h: where you've been, in the story too
    racesTick(on, loading, kerosene, clean, t);
    if (on && !loading && neverWanted() && PLAYER::GET_MAX_WANTED_LEVEL() > 0) PLAYER::SET_MAX_WANTED_LEVEL(0);  // an outbreak that ended put it up again: that one knows nothing of ours
    if (isPill() && !loading && watchPill(on, t) && g_orders.empty() && t >= g_jobUntil) g_orders.push_back({PILLS, {"", "", kYourself}, {}, 0, false});
    ballWatch(on, loading, t);
    if (!on || !g_menuKey) {
        ballOver("menu key off");
        sizeCamOver("menu key off");
        if (on && together() && !loading && exists(me())) carriedTick(t);  // hands() doesn't run: that nothing hurts you has to end all the same
        if ((!g_orders.empty() || !g_builds.empty() || coop::jobs()) && !loading && exists(me())) runOrders(t);
        close();
        standInLeave();  // and what you held before comes back
        endPhoto("menu key off");
        stopEmote();
        standUp();
        land();
        lookAway();  // or a camera's view would stay, with no key left to end it
        if (g_input.mode) g_input.mode(INPUT_OFF);
        return;
    }
    check();
    sizeCamTick(on, loading, t, step);
    runOrders(t);
    if (!findInput()) {
        if (qHit) notify("The spawn menu needs one full restart: close the game and start it again");
        return;
    }
    const bool may = !kerosene && !clean && front && (photoOn() || rolling() || g_lens || gameCam()) && !DLC::GET_IS_LOADING_SCREEN_ACTIVE() && exists(me());
    const bool held = (GetAsyncKeyState('Q') & 0x8000) != 0;
    const bool inCar = !loading && exists(me()) && PED::IS_PED_IN_ANY_VEHICLE(me(), TRUE, TRUE, TRUE), flies = inCar && g_input.let && aircraft(drivenCar()), shift = GetAsyncKeyState(VK_SHIFT) < 0;
    if (g_input.let) g_input.let((inCar ? INPUT_LET_V : 0) | (flies && !shift ? INPUT_LET_Q : 0) | (playkeys::g_aq ? INPUT_SWAP_AQ : 0) | (playkeys::g_wz ? INPUT_SWAP_WZ : 0));
    if (g_open && !may) close();
    if (held) heldAt = GetTickCount64();
    if (g_open && !g_typing && qDown && !held && LONGLONG(heldAt - g_openedAt) > 450) close();  // it was held open. Not by the time gone by: a hang of the game right after a short press isn't holding
    else if (qHit && !g_typing && g_open) close();
    else if (qHit && !g_open && may && flies && !shift) {  // there it turns you left
        static bool told = false;
        if (!told) told = true, notify("Q turns you left while you fly. The spawn menu is on Shift + Q here");
    } else if (qHit && !g_open && may) {
        open(t);
        qDown = true;
    }
    if (!held) qDown = false;
    if (escHit && g_typing) g_typing = false;
    else if (escHit) close();
    float mx = -1, my = -1;
    g_input.mouse(&mx, &my, &g_wide);
    g_inputMode = !may ? INPUT_OFF : !g_open ? INPUT_SANDBOX : g_typing ? INPUT_TYPING : INPUT_MENU;
    if (!loading && exists(me())) {
        chew(t);
        soak();
        if (may && !photoOn() && !rolling()) armorBar();
    }
    const bool ball = !loading && ballTick(may && !g_open, clean, t, step);
    const bool able_ = may && !isDown() && !ball;  // down (life.h): no gun, seat, noclip, emote or photo until you're up
    const bool poses = emotesTick(able_, loading, t), ours = photoTick(able_, clean, loading, poses, t, step) || poses || ball;  // then the keys aren't the guns'
    if (!loading && exists(me())) hands(able_ && !ours, xHit && able_ && !g_typing && !ours, vHit && !(inCar && g_input.let) && able_ && !g_typing && !ours, t, step);
    const int works = g_input.mode(g_inputMode | ((g_flying || photoOn() || rolling() || onLadder()) && !g_typing && g_inputMode != INPUT_OFF ? INPUT_FLY : 0));
    if (g_input.letAim) g_input.letAim(standInAims() && g_inputMode >= INPUT_GUN && g_inputMode <= INPUT_TURN);
    if (zHit && may && !g_typing && !ours) undo();
    firststeps::tick(may && !photoOn() && !rolling() && !isDown(), t);
    if (!g_open) g_drag = -1;  // a slider let go of by closing the menu
    keyWaitTick();
    numTick(t);
    if (!g_open) return;
    if (works <= 0 && LONGLONG(t - g_openedAt) > 1500) {
        logf("menu: no mouse (%d)", works);
        close();
        return notify("The spawn menu can't get hold of the mouse here");
    }
    for (InputEvent e; g_open && g_input.next(&e);) {
        if (e.what == INPUT_CLICK) click(e.x, e.y);
        else if (e.what == INPUT_RIGHT) { if (dupeRight(e.x, e.y) || favorClick(e.x, e.y)) sounds::play(sounds::CLICK); }
        else if (e.what == INPUT_KEY) typed(e.value);
        else if (e.what == INPUT_WHEEL && !workshop::wheel(e.value) && !gameRowWheel(mx, my, e.value)) g_scroll = std::max(0, std::min(mostScroll(shown().size()), g_scroll + (e.value > 0 ? -1 : 1) * (grid().pics ? 1 : 2)));
    }
    if (!g_open) return;
    panelDrag(mx, my);
    effects::drag(mx);
    draw(mx, my);
}
}  // namespace menu
