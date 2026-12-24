// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Making next to SixM (r10-sixm). Included by making.h, only where MAKING_BUILTIN is set (Sandbox.asi and its pretend games; not RykersOutfits.asi).
//
// With SixM loaded our plugin mostly runs in SixM's stand-in script context, whose program has none of the types a create native wants (lend.h). Only
// then, and only while SixM is there, a make goes through here (waysWanted): several ways, one after the other, each with a time limit and a log line:
//   1 the lender: the type token of another running script's program (lend.h). At most 1 s of looking.
//   2 the built-in type 0x80000004 as the native's last slot. The game's builder (game+0x192D3C0) takes a token with the top bit from a table of its own
//     and never looks in the script's program. What comes back is a box; its byte +0x12 is the state (5 done, 7 refused: game+0x13A52C0 writes it, whatever
//     the box's type). A handle in the box is used only when the game knows it, with the right model, near the place.
//   3 the same request (never a second one): the thing itself, found by model and place.
//   4 our own moment: ViceHook now and then runs us inside the thread's own run, where the program has the types and all is as without SixM. Up to 1.5 s
//     of frames are looked at for one, then the thing is made exactly as ever.
// Never twice: ways 2 and 3 ask only at a place where nothing of that model is (else some metres higher, and it is moved after). When the game has not
// refused and nothing is found, nothing else is tried for that thing, and the place is watched for 30 s: what still comes is taken by the next make of that
// model there, or put away. The way that worked is the first one next time (for each kind); one that left it unclear goes last.
// The file Rykers\sixm-ways-off.txt turns all of this off: then a make is as before (the lender only).
//
// Credit: ways 2 and 3 are how SixM makes its own (GPL-3.0; mods\sixm\src\world.rs: ID_BOX, request_ped, request_vehicle, closest_ped, closest_vehicle;
// held.rs: at_spot, made_here, spot_available; crashfix.rs: the guard of the car search). No code of it is copied: the numbers and the order of the
// arguments are what was learned there.
bool waysOffByFile();                         // menu.h: Rykers\sixm-ways-off.txt is there
bool waysStop();                              // menu.h: sandbox (and co-op in story) is over meanwhile, or the game loads: nothing more is asked for
void putAwayLate(int kind, const Entity& e);  // menu.h: what came after we gave up
namespace ways {  // its names are short ones; what the others use is let out at the end
constexpr uint32_t kBuiltinBox = 0x80000004u;  // the game's built-in type 4: 16 bytes, as an entity reference. Tokens of programs never have the top bit
constexpr uint64_t kExistsN = 0xD1F0E9882BD42914ull, kModelOfN = 0x6DEF2C9A2589560Cull, kMeN = 0x6471F11FF69D8A77ull, kCarriesN = 0x2BD74AAD0D65E791ull;
constexpr uint64_t kClosestPedN = 0x58807E9B3CC54789ull, kClosestCarN = 0xC9BAE7E4AD0BA2FCull, kClosestThingN = 0xB6C9BC961EBC05DDull, kGiveN = 0xF6B90B9A3B4F8493ull;
constexpr uint64_t kCoordsN = 0x6C660BB25792A0F9ull, kPutN = 0x53E25C7ADC65CCAEull, kBelongsN = 0x341ECCCD9DD4E67Full;
ULONGLONG g_lendMs = 1000, g_boxMs = 3000, g_boxMoreMs = 1000, g_gunMs = 1500, g_ownMs = 1500, g_lateMs = 30000, g_restMs = 10000, g_countsMs = 30000;  // the limits (shorter in the tests)
enum WayNo { LENDER, BUILTIN, OWN, kWayNos };          // what can be tried; BUILTIN is ways 2 and 3 of the log: one request, two ways to find what it made
enum Came { MADE, NOTHING, UNCLEAR };                   // UNCLEAR: asked, not refused, not found
const char* const kKinds[4] = {"person", "vehicle", "prop", "weapon"};
const char* g_makingFor = nullptr;                      // what it is for, when that says more than the kind (the log)
struct MakingFor {
    const char* was = g_makingFor;
    explicit MakingFor(const char* what) { g_makingFor = what; }
    ~MakingFor() { g_makingFor = was; }
};

// ---- The log: a line for each way tried, the first few of each sort; the counts every 30 s --------------------------------------
int g_wayNo = 0, g_wayLines = 0, g_wayTried[5], g_wayMade[5], g_wayLate = 0, g_waySum = 0;  // [1] to [4]: the ways as numbered above
ULONGLONG g_wayCounted = 0;
const char* const kWayNames[5] = {"", "another script's type", "built-in type, handle", "built-in type, found by place", "our own moment"};
void wayTold(int way, int kind, uint64_t key, bool made, const char* fmt, ...) {
    ++g_wayTried[way], g_wayMade[way] += made;
    struct Seen { const char* what; int way; bool made; int n; };
    static Seen seen[96];
    static int count = 0;
    const char* const what = g_makingFor ? g_makingFor : kKinds[kind];
    int i = 0;
    while (i < count && !(seen[i].way == way && seen[i].made == made && !strcmp(seen[i].what, what))) ++i;
    if (i == count) {
        if (count == 96) return;
        seen[count++] = {what, way, made, 0};
    }
    if (++seen[i].n > 6 || g_wayLines >= 300) return;
    ++g_wayLines;
    char text[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(text, sizeof text, fmt, a);
    va_end(a);
    logf("ways: #%d %s %016llX: way %d (%s): %s, %s%s", g_wayNo, what, static_cast<unsigned long long>(key), way, kWayNames[way], made ? "MADE" : "no", text,
         seen[i].n == 6 ? " (no more lines like this one, only the counts)" : "");
}
void waysCount(ULONGLONG t) {
    const int sum = g_wayTried[1] + g_wayTried[2] + g_wayTried[3] + g_wayTried[4] + g_wayLate;
    if (sum == g_waySum || t - g_wayCounted < g_countsMs) return;
    g_waySum = sum, g_wayCounted = t;
    logf("ways: so far %d makes; made/tried: way 1 %d/%d, way 2 %d/%d, way 3 %d/%d, way 4 %d/%d; came late %d", g_wayNo, g_wayMade[1], g_wayTried[1], g_wayMade[2],
         g_wayTried[2], g_wayMade[3], g_wayTried[3], g_wayMade[4], g_wayTried[4], g_wayLate);
}

// ---- Asking the game (the same nativeInit/Push/Call every make uses) ------------------------------------------------------------
struct Cells { uint64_t c[4]; };
Cells nat(uint64_t id, std::initializer_list<uint64_t> cells) {
    nativeInit(id);
    for (uint64_t c : cells) nativePush64(c);
    Cells out;
    memcpy(&out, nativeCall(), sizeof out);
    return out;
}
uint64_t floatCell(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
Entity myself() { const Cells r = nat(kMeN, {}); return {r.c[0], r.c[1]}; }
// DOES_ENTITY_EXIST is the game's own check of a reference: it looks all 16 bytes up in a table and says no to what isn't there (read: game+0x3C07510,
// +0x4372D0). So nothing else is ever asked about a reference that didn't pass it.
bool isThere(const Entity& e, uint64_t key) { return e.valid() && uint32_t(nat(kExistsN, {e.a, e.b}).c[0]) && nat(kModelOfN, {e.a, e.b}).c[0] == key; }
float farFrom(const Entity& e, Vector3 at) {  // only for what isThere()
    const Cells r = nat(kCoordsN, {e.a, e.b, 0});
    Vector3 p;
    memcpy(&p, r.c, 16);
    const float d = std::sqrt((p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) + (p.z - at.z) * (p.z - at.z));
    return d == d ? d : 1e9f;
}
// GET_CLOSEST_VEHICLE looks at who sits in each car and faults on some; SixM jumps over that look at game+0x4AAD563 (its crashfix.rs, "vehicle search").
// Without that guard no car is looked for, so none is asked for with the built-in type either: it could not be found.
// Its jump is FF 25 00000000 and an address; there a second such jump goes to game+0x4AAD5FE. Both are read, never followed: anything else is no guard.
constexpr uint64_t kCarSeatLookRva = 0x4AAD563, kCarSeatDoneRva = 0x4AAD5FE;
bool jumpAt(uint64_t p, uint64_t* to) {
    static const uint8_t jmp[] = {0xFF, 0x25, 0, 0, 0, 0};
    if (!readable(p, 14) || memcmp(reinterpret_cast<const void*>(p), jmp, sizeof jmp)) return false;
    memcpy(to, reinterpret_cast<const void*>(p + 6), 8);
    return true;
}
bool canFind(int kind) {
    uint64_t stub = 0, to = 0;
    return kind != 1 || (jumpAt(g_base + kCarSeatLookRva, &stub) && jumpAt(stub, &to) && to == g_base + kCarSeatDoneRva);
}
struct Reach { float find, clear, step; };  // how far from the place it is looked for; how far nothing like it may be before; how much higher else
const Reach kReach[3] = {{2.5f, 3.f, 4.f}, {4.f, 5.f, 6.f}, {1.5f, 2.f, 3.f}};
Entity nearestOf(int kind, Vector3 at, uint64_t key, float r) {  // a person: of any model (the native has none to give)
    uint64_t v[2];
    memcpy(v, &at, 16);
    v[1] &= 0xFFFFFFFFull;
    if (kind == 0) {
        alignas(16) uint64_t got[4] = {};
        const bool any = uint32_t(nat(kClosestPedN, {v[0], v[1], floatCell(r), 1, 1, reinterpret_cast<uint64_t>(got), 0, 0, 0, 0}).c[0]) != 0;
        return any ? Entity{got[0], got[1]} : Entity{};
    }
    const Cells c = kind == 1 ? nat(kClosestCarN, {v[0], v[1], floatCell(r), key, 70}) : nat(kClosestThingN, {v[0], v[1], floatCell(r), key, 0, 0, 0});
    return {c.c[0], c.c[1]};
}

// ---- What was asked for and may still come --------------------------------------------------------------------------------------
struct Late { int kind; uint64_t key; Vector3 at; ULONGLONG until; };
std::vector<Late> g_late;
std::vector<Late> g_asking;    // being waited for this very moment: the floor's slabs are made on another fiber than the rest, and neither may take the other's
struct Asking {
    static uint64_t next() { static uint64_t n = 0; return ++n; }
    const uint64_t no = next();
    Asking(int kind, uint64_t key, Vector3 at) { g_asking.push_back({kind, key, at, no}); }  // until: its number here
    ~Asking() { g_asking.erase(std::remove_if(g_asking.begin(), g_asking.end(), [this](const Late& l) { return l.until == no; }), g_asking.end()); }
    Asking(const Asking&) = delete;
};
bool awaited(uint64_t key) {  // ours.h: one of that model may still come, so a new one isn't surely somebody of the city
    return std::any_of(g_late.begin(), g_late.end(), [key](const Late& l) { return l.key == key; });
}
std::vector<Entity> g_handed;  // all that was made next to SixM, whichever way: never taken for something new or late, wherever it is carried or driven
size_t g_handedNext = 0;
void handOut(const Entity& e) {
    if (!e.valid()) return;
    if (g_handed.size() < 4096) g_handed.push_back(e);
    else g_handed[g_handedNext++ % 4096] = e;
}
void forgetGone() {  // before something is asked for: should the game use the reference of a gone one again, it isn't mistaken for that one
    g_handed.erase(std::remove_if(g_handed.begin(), g_handed.end(), [](const Entity& e) { return !uint32_t(nat(kExistsN, {e.a, e.b}).c[0]); }), g_handed.end());
    g_handedNext = 0;
}
bool handedOut(const Entity& e) { return std::find(g_handed.begin(), g_handed.end(), e) != g_handed.end(); }
int g_inMake = 0;
struct InMake {  // in every make, the ordinary ones too: while one is on its way its thing is in the world before we know it, so nobody looks for late ones
    const Entity* out;
    explicit InMake(const Entity* e) : out(e) { ++g_inMake; }
    ~InMake() { if (--g_inMake, (g_wayNo || sixmIn()) && !handedOut(*out)) handOut(*out); }  // each, not only the last: two fibers make things
};
// The new one at `at`, where nothing like it was when it was asked for: that model, not you, nothing given out before; a script's own, or so near that it
// can't be a passer-by
Entity newAt(int kind, uint64_t key, Vector3 at, bool* own, float* off) {
    const Entity e = nearestOf(kind, at, key, kReach[kind].find);
    if (!isThere(e, key) || handedOut(e) || e == myself()) return Entity{};
    *off = farFrom(e, at);
    *own = uint32_t(nat(kBelongsN, {e.a, e.b, 0}).c[0]) != 0;
    return *off <= kReach[kind].find && (*own || *off <= .5f) ? e : Entity{};
}
bool nearLate(int kind, uint64_t key, Vector3 at) {
    for (const std::vector<Late>* list : {&g_late, &g_asking})
        for (const Late& l : *list)
            if (l.kind == kind && (kind == 0 || l.key == key) && std::fabs(l.at.x - at.x) + std::fabs(l.at.y - at.y) + std::fabs(l.at.z - at.z) < 2 * kReach[kind].clear) return true;
    return false;
}
bool clearPlace(int kind, uint64_t key, Vector3 at, Vector3* spot) {  // `at`, or some metres over it: where nothing like it is and nothing may still come
    for (int k = 0; k < 8; ++k) {
        *spot = at;
        spot->z += float(k) * kReach[kind].step;
        if (!nearLate(kind, key, *spot) && !nearestOf(kind, *spot, key, kReach[kind].clear).valid()) return true;
    }
    return false;
}
void putAt(const Entity& e, Vector3 at) {  // from the clear place to where it was wanted
    uint64_t v[2];
    memcpy(v, &at, 16);
    v[1] &= 0xFFFFFFFFull;
    nat(kPutN, {e.a, e.b, v[0], v[1], 0, 0, 0, 0});
}
bool lateNow(int kind, uint64_t key, Vector3 at, Entity* out) {  // something asked for before came meanwhile, and the same is wanted near there: that one it is
    for (size_t i = 0; i < g_late.size(); ++i) {
        const Late l = g_late[i];
        if (l.kind != kind || l.key != key || std::fabs(l.at.x - at.x) + std::fabs(l.at.y - at.y) + std::fabs(l.at.z - at.z) > 40.f) continue;
        bool own;
        float off;
        const Entity e = newAt(kind, key, l.at, &own, &off);
        if (!e.valid()) continue;
        g_late.erase(g_late.begin() + long(i));
        putAt(e, at);
        *out = e;
        return true;
    }
    return false;
}
void waysTick(ULONGLONG t, bool world) {  // menu.h, each frame. Without SixM there is never anything on the lists: nothing is asked
    if (g_waySum || g_wayNo) waysCount(t);
    if (!world) return g_late.clear();  // a load takes them along. Only that: when sandbox ends without one, what still comes must go all the same
    static ULONGLONG next = 0;
    if (g_late.empty() || t < next || g_inMake) return;
    next = t + 100;
    for (size_t i = 0; i < g_late.size();) {
        const Late l = g_late[i];
        if (t > l.until) {
            g_late.erase(g_late.begin() + long(i));
            continue;
        }
        bool own = false;
        float off;
        const Entity e = canFind(l.kind) ? newAt(l.kind, l.key, l.at, &own, &off) : Entity{};
        if (e.valid() && !own) {  // perhaps somebody's in the city: nothing that isn't surely ours is put away
            ++i;
            continue;
        }
        if (e.valid()) {
            ++g_wayLate;
            logf("ways: a %s %016llX asked for before came late: put away", kKinds[l.kind], static_cast<unsigned long long>(l.key));
            putAwayLate(l.kind, e);
        }
        if (e.valid()) g_late.erase(g_late.begin() + long(i));
        else ++i;
    }
}

// ---- The ways -------------------------------------------------------------------------------------------------------------------
uint64_t typeOf(int kind) { return kind == 0 ? kPedTask : kind == 2 ? kObjectTask : kVehicleTask; }  // a weapon: the vehicle's, as giveItem ever did
uint64_t nativeOf(int kind) { return kind == 0 ? kCreatePed : kind == 1 ? kCreateVehicle : kind == 2 ? kCreateObject : kGiveN; }
void ask(int kind, const uint64_t* cells, int n, uint32_t token) {  // all but the call
    nativeInit(nativeOf(kind));
    for (int i = 0; i < n; ++i) nativePush64(i == n - 1 ? token : cells[i]);
}
bool ownToken(int kind, uint32_t* token) {  // the script we run in has the type itself, this very frame
    const uint64_t prog = program();
    return (*token = prog ? tokenFor(prog, typeOf(kind)) : 0) != 0;
}
Came unclear(const char* why) {  // what a task of ours that failed says about the world: refused or never begun, or nobody knows
    return !strcmp(why, "no task came back") || !strcmp(why, "the game refused") ? NOTHING : UNCLEAR;
}
// Sends it as every make does and waits for the answer. Weapons: giveSend of menu.h
using Send = bool (*)(const uint64_t* cells, uint64_t lent, Entity* out, const char** why);
bool sendMake(const uint64_t*, uint64_t lent, Entity* out, const char** why) {
    return answered(out, why, lent);
}
Came byLender(int kind, uint64_t key, const uint64_t* cells, int n, Send send, Entity* out, const char** why) {
    const ULONGLONG t0 = GetTickCount64();
    *why = "no task type for it";
    if (!lendable()) return wayTold(1, kind, key, false, "the game's list of scripts isn't where it is known"), NOTHING;
    g_scanBy = t0 + g_lendMs;
    const Lent l = lender(typeOf(kind));
    const bool cut = scanOver();
    g_scanBy = 0;
    if (!l.token && !g_lookedAt) return wayTold(1, kind, key, false, "nobody had the type a moment ago"), NOTHING;
    if (!l.token)
        return wayTold(1, kind, key, false, "nobody has the type (scripts looked at: %d%s, %llu ms)", g_lookedAt, cut ? ", stopped at the time limit" : "", GetTickCount64() - t0), NOTHING;
    ask(kind, cells, n, l.token);
    const bool ok = send(cells, l.prog, out, why);
    wayTold(1, kind, key, ok, "with the type of script thread %u: %s (%llu ms)", rd32(l.thread + kThreadId), ok ? "done" : *why, GetTickCount64() - t0);
    return ok ? MADE : unclear(*why);
}
Came byOwnMoment(int kind, uint64_t key, const uint64_t* cells, int n, Send send, Entity* out, const char** why) {
    const ULONGLONG t0 = GetTickCount64();
    uint32_t token = 0;
    int frames = 0;
    *why = "no task type for it";
    while (!ownToken(kind, &token)) {
        if (GetTickCount64() - t0 > g_ownMs) return wayTold(4, kind, key, false, "none came in %d frames, %llu ms", frames, GetTickCount64() - t0), NOTHING;
        WAIT(0);
        ++frames;
        if (waysStop()) return *why = "sandbox is over", NOTHING;
    }
    ask(kind, cells, n, token);  // at once, before anything else runs
    const bool ok = send(cells, 0, out, why);
    wayTold(4, kind, key, ok, "after %d frames: %s (%llu ms)", frames, ok ? "done, as without SixM" : *why, GetTickCount64() - t0);
    return ok ? MADE : unclear(*why);
}
struct Box {  // what the native gave back: only ever read
    uint64_t at = 0, head = 0;
    explicit Box(uint64_t p) : at(p), head(rd64(p)) {}
    int state() const {  // -1: it isn't there (any more): its first 8 bytes changed, so it is something else by now
        return at && readable(at, 0x40) && rd64(at) == head ? *reinterpret_cast<const uint8_t*>(at + 0x12) : -1;
    }
    Entity ref(int off) const { return {rd64(at + off), rd64(at + off + 8)}; }
};
Came byBuiltin(int kind, uint64_t key, Vector3 at, uint64_t* cells, int n, Entity* out, const char** why) {
    const ULONGLONG t0 = GetTickCount64();
    const auto took = [t0] { return GetTickCount64() - t0; };
    *why = "the game wouldn't make it";
    if (!canFind(kind)) return wayTold(2, kind, key, false, "not tried: SixM's guard of the car search isn't in"), NOTHING;
    forgetGone();
    Vector3 spot;
    if (!clearPlace(kind, key, at, &spot)) return wayTold(2, kind, key, false, "not tried: no clear place for it"), NOTHING;
    const float up = spot.z - at.z;
    uint64_t mine[16];
    memcpy(mine, cells, size_t(n) * 8);
    memcpy(&mine[kind == 1 ? 4 : 1], &spot, 12);  // x y in one cell, z in the low half of the next
    const Entity you = myself();
    ask(kind, mine, n, kBuiltinBox);
    const Box box(nativeCall()[0]);
    const bool none = !box.at;  // no request then, as far as we know; the place is looked at all the same before another way is tried
    int state = box.state(), last = state;
    if (state == 7) return wayTold(2, kind, key, false, "refused at once"), NOTHING;
    const Asking asking(kind, key, spot);
    ULONGLONG doneAt = 0, noAt = 0;
    Entity e;
    int from = -1;
    bool own = false;
    float off = 0;
    for (int frame = 0;; ++frame) {
        state = box.state();
        if (state >= 0) last = state;
        if (state == 5) {  // 2: the handle. Where it lies in a box of this type isn't known: the three places it can be are looked at
            if (!doneAt) doneAt = GetTickCount64();
            for (const int o : {0x28, 0x20, 0x18}) {
                const Entity h = box.ref(o);
                if (from < 0 && h.a && h.valid() && h != you && !handedOut(h) && isThere(h, key) && farFrom(h, spot) < 10.f) e = h, from = o;
            }
        }
        if (from < 0 && (kind != 1 || frame % 3 == 0)) e = newAt(kind, key, spot, &own, &off);  // 3: the thing itself
        if (e.valid()) break;
        const ULONGLONG now_ = GetTickCount64();
        if (state == 7 && !noAt) noAt = now_;  // looked at a little longer before another way makes one: the box could be somebody else's by now
        if ((noAt && now_ - noAt > 250) || now_ - t0 > g_boxMs || (doneAt && now_ - doneAt > g_boxMoreMs) || (none && now_ - t0 > g_boxMoreMs)) break;
        WAIT(0);
        if (waysStop()) {
            g_late.push_back({kind, key, spot, GetTickCount64() + g_lateMs});
            return *why = "sandbox is over", UNCLEAR;
        }
    }
    char high[40] = "";
    if (up > 0) snprintf(high, sizeof high, ", made %.0f m higher and moved", up);
    if (from >= 0) wayTold(2, kind, key, true, "the box holds its handle at +0x%x (%llu ms%s)", from, took(), high);
    else wayTold(2, kind, key, false, "%s (state %d, %llu ms)", none ? "the game gave no box" : last == 7 ? "refused" : last == 5 ? "done, but no handle in the box that the game knows" : "the box never said done", last, took());
    if (from < 0 && e.valid()) wayTold(3, kind, key, true, "%.2f m from the place, a script's own: %s (%llu ms%s)", off, own ? "yes" : "no", took(), high);
    if (from < 0 && !e.valid()) wayTold(3, kind, key, false, "nothing of that model came to the place");
    if (e.valid()) {
        handOut(e);  // before any other fiber runs
        if (up > 0) putAt(e, at);
        *out = e;
        return MADE;
    }
    g_late.push_back({kind, key, spot, GetTickCount64() + g_lateMs});  // also after a refusal: it costs nothing to look
    return noAt || none ? NOTHING : UNCLEAR;
}

// ---- One after the other --------------------------------------------------------------------------------------------------------
int g_wayFirst[4] = {-1, -1, -1, -1}, g_wayLast[4] = {-1, -1, -1, -1}, g_wayFails[4];  // for each kind: what worked last; what left it unclear; how often nothing worked
ULONGLONG g_wayRest[4];
bool resting(int kind, const char** why) {
    if (g_wayFails[kind] < 3 || GetTickCount64() - g_wayRest[kind] > g_restMs) return false;
    *why = "no way worked a moment ago";  // a floor of 64 slabs must not try for minutes
    return true;
}
void allFailed(int kind) {
    if (++g_wayFails[kind] >= 3) g_wayRest[kind] = GetTickCount64();
    if (g_wayFails[kind] == 3) logf("ways: nothing worked for a %s three times in a row: tried again once every %llu s", kKinds[kind], g_restMs / 1000);
    MAKING_DIAG_DO(diagAfter(typeOf(kind), program(), 0, 0));  // what the scripts look like now, read only
}
template <class Try> bool inTurn(int kind, Try one) {  // one(way) -> Came
    int order[kWayNos], n = 0;
    if (g_wayFirst[kind] >= 0) order[n++] = g_wayFirst[kind];
    for (int w = 0; w < kWayNos; ++w)
        if (w != g_wayFirst[kind] && w != g_wayLast[kind]) order[n++] = w;
    if (g_wayLast[kind] >= 0 && g_wayLast[kind] != g_wayFirst[kind]) order[n++] = g_wayLast[kind];
    for (int i = 0; i < n; ++i) {
        if (waysStop()) return false;
        const Came c = one(order[i]);
        if (c == MADE) {
            g_wayFirst[kind] = order[i], g_wayFails[kind] = 0;
            if (g_wayLast[kind] == order[i]) g_wayLast[kind] = -1;
            return true;
        }
        if (g_wayFirst[kind] == order[i]) g_wayFirst[kind] = -1;
        if (c == UNCLEAR) {  // it may still come: nothing else for this one, or there could be two
            g_wayLast[kind] = order[i];
            break;
        }
    }
    allFailed(kind);
    return false;
}
bool waysWanted(uint64_t type) {  // only next to SixM, and only when the script we run in can't make it itself
    if (!sixmIn() || !usable() || !same(kPinRva, kPinSig, sizeof kPinSig) || !same(kUnpinRva, kUnpinSig, sizeof kUnpinSig)) return false;
    MAKING_DIAG_DO(diagStart(type));
    const uint64_t prog = program();
    if (!prog || tokenFor(prog, type)) return false;
    const bool off = waysOffByFile();
    static bool said = false;
    if (off && !said) logf("ways: off (Rykers\\sixm-ways-off.txt)");
    said = off;
    return !off;
}
bool waysMake(int kind, uint64_t key, Vector3 at, uint64_t* cells, int n, Entity* out, const char** why) {
    ++g_wayNo;
    *out = Entity{};
    if (canFind(kind) && lateNow(kind, key, at, out)) return logf("ways: #%d %s %016llX: one asked for before is there now: taken", g_wayNo, kKinds[kind], static_cast<unsigned long long>(key)), true;
    if (resting(kind, why)) return false;
    *why = "no task type for it";
    const bool ok = inTurn(kind, [&](int w) {
        if (w == BUILTIN) return byBuiltin(kind, key, at, cells, n, out, why);
        const bool clear = canFind(kind) && !nearLate(kind, key, at) && !nearestOf(kind, at, key, kReach[kind].clear).valid();
        const Came c = w == LENDER ? byLender(kind, key, cells, n, sendMake, out, why) : byOwnMoment(kind, key, cells, n, sendMake, out, why);
        if (c == UNCLEAR && clear) g_late.push_back({kind, key, at, GetTickCount64() + g_lateMs});  // "it never finished": what comes after all isn't left behind
        return c;
    });
    if (!ok) *out = Entity{};
    return ok;
}
// A weapon (VI_GIVE_ITEM_TO_PED_ASYNC, 10 cells). Given twice it is still one weapon, so what counts is whether it is carried
bool waysGive(const Ped& p, uint32_t item, const uint64_t* cells, int n, Send send, const char** why) {
    ++g_wayNo;
    if (resting(3, why)) return false;
    const auto carried_ = [&](ULONGLONG most) {
        for (const ULONGLONG t0 = GetTickCount64();; WAIT(0)) {
            if (uint32_t(nat(kCarriesN, {p.a, p.b, item}).c[0])) return true;
            if (GetTickCount64() - t0 > most) return false;
        }
    };
    Entity none;
    return inTurn(3, [&](int w) {
        if (w != BUILTIN) {
            const Came c = w == LENDER ? byLender(3, item, cells, n, send, &none, why) : byOwnMoment(3, item, cells, n, send, &none, why);
            if (c != MADE || carried_(g_gunMs / 2)) return c;
            return *why = "done, but it isn't carried", NOTHING;
        }
        const ULONGLONG t0 = GetTickCount64();
        ask(3, cells, n, kBuiltinBox);
        const Box box(nativeCall()[0]);
        *why = "the game wouldn't give it";
        if (!box.at) return wayTold(2, 3, item, false, "the game gave no box"), NOTHING;
        int state = box.state();
        bool has = false;
        while (state != 7 && !(has = uint32_t(nat(kCarriesN, {p.a, p.b, item}).c[0]) != 0) && GetTickCount64() - t0 <= g_gunMs) {
            WAIT(0);
            state = box.state();
        }
        wayTold(2, 3, item, has, "%s (state %d, %llu ms)", has ? "carried" : state == 7 ? "refused" : "not carried", state, GetTickCount64() - t0);
        return has ? MADE : NOTHING;
    });
}
}  // namespace ways
using ways::InMake;
using ways::MakingFor;
using ways::waysGive;
using ways::waysMake;
using ways::waysTick;
using ways::waysWanted;
