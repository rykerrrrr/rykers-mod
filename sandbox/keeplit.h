// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Keep Maps Visible (Options > Sandbox, on unless turned off). Included by menu.h after vest.h, inside its namespace.
//
// Vodka draws a mounted map into the game's G-buffer, in the game's own opaque pass. With nothing of the game's own in view (only sea and sky) the game
// skips that pass and the map is gone. Seen in game: any prop of the game's kept in view brings it back, lit by the game, whichever way you look.
// So near the maps at sea one small brick of the game's own hangs in front of the camera, low in the view, moved there each frame. Opaque: no alpha, which
// could take it out of that pass.
// Only in sandbox proper (lock on, autosave off, no co-op in story): never in the story, so never in a mission, and never in a real save. Made through
// makeThing (the room rule) on the worker fiber, and on no list: nothing sends it to friends, saves it, copies it, counts it, or lets Z, Remove or a gun take
// it (mayTouch says no; and with no collision no aim finds it). It goes when you leave the spot, sandbox ends, on death, a load, the online guard, Insert.
namespace keeplit {
uint64_t kModel = 0x7408483292C6C6AAull;  // the prop that worked in game (was the Brick, 4059F20AD2CB4DB3); Rykers\keeplit.txt "model=<hex>" picks another
constexpr float kLoX = -300, kHiX = 1200, kLoY = 7300, kHiY = 8600;    // the maps' sea spot: the plaza test mesh at 400 8024, the Maps tab's maps about 450 7760
float kAhead = 60.f, kLow = 6.f;  // in game: 60 ahead, 6 low is good. // 2.5 m was too close (the game fades props near the camera). keeplit.txt "ahead=" "low=" (metres)
ULONGLONG g_readAt = 0;
float kSink = 999.f;  // keeplit.txt "sink=<z>": never higher than this GTA height (below the sea the water hides it; 999 = off)
int kCollide = 1, kEvery = 100;  // every 100 ms. // v3: like a Q-menu prop: with collision, moved once a second (keeplit.txt "collide=0/1", "every=<ms>", 0 = every frame)
ULONGLONG g_movedAt = 0;
bool g_on = true, g_read = false;
struct State { Entity e; bool want = false, shown = false; uint32_t no = 0; ULONGLONG busy = 0, again = 0; } g;

void off(const char* why);
void readOption() {
    g_read = true;
    if (FILE* f = file(L"Rykers\\keeplit.txt", L"rb")) {
        char buf[256] = {};
        const size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[n] = 0;
        int on = 1;
        float a = 0, l = 0;
        unsigned long long m = 0;
        if (const char* s = strstr(buf, "on=")) on = atoi(s + 3), g_on = on != 0;
        if (const char* s = strstr(buf, "ahead=")) a = (float)atof(s + 6);
        if (const char* s = strstr(buf, "low=")) l = (float)atof(s + 4);
        if (const char* s = strstr(buf, "model=")) m = _strtoui64(s + 6, nullptr, 16);
        if (const char* s = strstr(buf, "collide=")) kCollide = atoi(s + 8) != 0;
        if (const char* s = strstr(buf, "sink=")) { const float v = (float)atof(s + 5); if (v >= -200.f && v <= 999.f) kSink = v; }
        if (const char* s = strstr(buf, "every=")) { const int v = atoi(s + 6); if (v >= 0 && v <= 60000) kEvery = v; }
        if (a >= 1.f && a <= 60.f) kAhead = a;
        if (l >= 0.f && l <= 20.f) kLow = l;
        if (m && m != kModel) {
            if (g.e.valid() || g.busy) off("another model picked");
            kModel = m;
        }
    }
}
void eye(Vector3* c, Vector3* r) {  // where the picture is seen from, as look() takes it
    shownEye(c, r);
}
Vector3 spot() {
    Vector3 c, r;
    eye(&c, &r);
    const Vector3 f = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x)),  // radians
                  u = vec(std::sin(r.z) * std::sin(r.x), -std::cos(r.z) * std::sin(r.x), std::cos(r.x));  // the camera's own up
    Vector3 at = c + f * kAhead - u * kLow;
    if (at.z > kSink) at.z = kSink;
    return at;
}
bool inSpot(const Vector3& p) { return p.x >= kLoX && p.x <= kHiX && p.y >= kLoY && p.y <= kHiY; }
const char* notNow(bool on, bool loading) {  // why there is none now; null: there is one
    if (!g_on) return "turned off";
    if (!on || now().state != SANDBOX_ON) return "sandbox ends";
    if (loading) return "a load";
    if (counts::g_phase != counts::OFF) return "autosave";
    if (coop::isOn()) return "co-op in story";
    if (maps::g_guard) return "the online guard";
    const Ped p = me();
    if (!exists(p) || ENTITY::IS_ENTITY_DEAD(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return "death";
    if (maps::g_here.on || (maps::g_trip.held && maps::g_trip.step == maps::DRAWING)) return nullptr;  // a map of the tab is there, or is just being drawn
    Vector3 c, r;
    eye(&c, &r);
    return inSpot(ENTITY::GET_ENTITY_COORDS(p, FALSE)) || inSpot(c) ? nullptr : "away from the maps";
}
bool ours(const Entity& e) { return e.valid() && exists(e) && keyOf(e) == kModel; }  // its number may be somebody else's by now
void off(const char* why) {
    if (ours(g.e)) removeIt(g.e, PROP);
    if (g.shown) logf("keeplit: helper prop off (%s)", why);
    g.e = Entity{};
    ++g.no;  // what is still being made for it goes too
    g.busy = 0, g.shown = false;
}
void make(uint32_t no) {  // worker fiber
    const auto still = [no] { return g.no == no && g.want; };
    Entity e;
    const char* why = !still() ? "" : !loadModel(kModel) ? "the model didn't load" : !still() ? "" : !makeThing(kModel, spot(), &e) || !exists(e) ? "the game wouldn't make it" : nullptr;
    vh::invoke<void>(0xD742B065B5269106ull, kModel);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (g.no == no) g.busy = 0;
    if (why) {
        if (*why) logf("keeplit: no helper prop: %s", why), g.again = GetTickCount64() + 10000;
        return;
    }
    g_weMade[e.a] = {e, kModel, 0};  // ours.h: the mod's, though on no list (no "city" line in the log when it goes)
    if (!still()) return void(removeIt(e, PROP));
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::SET_ENTITY_COLLISION(e, kCollide ? TRUE : FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    g.e = e;
}
void tick(bool on, bool loading, ULONGLONG t) {  // every frame, in the story too
    if (!g_read || t - g_readAt > 3000) g_readAt = t, readOption();  // keeplit.txt is read again every 3 s: change it while playing
    const char* why = notNow(on, loading);
    g.want = !why;
    if (why) {
        if (g.e.valid() || g.busy) off(why);
        return;
    }
    if (g.e.valid() && !ours(g.e)) g.e = Entity{}, g.shown = false;  // the game took it: another
    if (!g.e.valid()) {
        if (g.busy && t > g.busy) g.busy = 0, ++g.no;  // its job was thrown away (a load clears them)
        if (!g.busy && t >= g.again && g_builds.size() < 8) {
            g.busy = t + 15000;
            const uint32_t no = ++g.no;
            g_builds.push_back([no] { make(no); });
        }
        return;
    }
    if (!kEvery || t - g_movedAt >= (ULONGLONG)kEvery || !g.shown) g_movedAt = t, ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g.e, spot(), FALSE, FALSE, FALSE, -1.f), ENTITY::SET_ENTITY_COLLISION(g.e, kCollide ? TRUE : FALSE, FALSE, FALSE);
    vh::invoke<void>(0x9B1E824FFBB7027Aull, g.e);  // RESET_ENTITY_ALPHA: stay opaque (a faded prop leaves the opaque pass)
    if (!g.shown) g.shown = true, logf("keeplit: helper prop on (%016llX, %.1f m in front of the camera, %.1f m low, collision %d, moved every %d ms)", kModel, kAhead, kLow, kCollide, kEvery);
}
}  // namespace keeplit
bool keepLitOn() {
    if (!keeplit::g_read) keeplit::readOption();
    return keeplit::g_on;
}
void setKeepLit(bool on) {
    keeplit::g_on = on, keeplit::g_read = true;
    if (FILE* f = file(L"Rykers\\keeplit.txt", L"wb")) {
        fprintf(f, "on=%d\nahead=%.2f\nlow=%.2f\nmodel=%016llX\ncollide=%d\nevery=%d\nsink=%.1f\n", on, keeplit::kAhead, keeplit::kLow, keeplit::kModel, keeplit::kCollide, keeplit::kEvery, keeplit::kSink);
        fclose(f);
    }
}
bool keptLit(const Entity& e) { return keeplit::g.e.valid() && e == keeplit::g.e; }  // guns.h mayTouch: never to be touched
void keepLitOff(const char* why) { keeplit::g.want = false, keeplit::off(why); }
