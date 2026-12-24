// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Show The Real Thing (Options > Sandbox, off unless turned on). Included by menu.h after vest.h, inside its namespace; draw() asks it through the names in menu.h.
//
// Rest the mouse on a prop in the menu and the thing itself hangs in the world beside the menu, where the tool panel was: small, see-through, slowly turning.
// So a tile without a picture still shows what it is, with nothing read from the game's files and nothing kept. The panel is back as soon as the mouse leaves.
//
// It is an ordinary prop of the menu's, made the way a click makes one (makeThing: the room rule, and a reserve on top), one at a time, no collision, frozen,
// and on no list: friends don't get it, no save or dupe holds it, Z and the guns don't know it. It goes when the menu shuts, sandbox ends, on death, a load, Insert.
// Only props: a vehicle takes more memory and a wider place. Never what No Spoilers hides (it isn't on a tile, and it is asked again here).
// Later the square beside the menu is also where a picture could be taken from: the second version.
namespace pointed {
constexpr ULONGLONG kRest = 300, kLeave = 350;  // ms on a tile before it is made; off the tiles before the panel is back
constexpr float kFill = .21f, kMostFar = 14;    // half of the pane's narrow side, as part of the picture's height at one metre and tan(fov/2) 1; further off a wall is nearly always between
constexpr int kReserve = 40;                    // places that stay free in the game's table on top of those every click leaves
bool g_on = false, g_read = false;
float g_near = 1.4f;  // Rykers\pointed.txt "near=": the game fades props close to the camera (keeplit.h: 2.5 m was too close for an opaque one; this one is see-through anyway)
int g_alpha = 210;    // "alpha="
struct State {
    Entity e; uint64_t key = 0;       // what hangs there
    uint64_t over = 0, asked = 0;     // under the mouse; last asked for
    std::string name, shown;          // their names: over's, and key's
    const char* why = nullptr;        // over isn't shown, because
    uint32_t no = 0;
    ULONGLONG since = 0, seen = 0, busy = 0, looked = 0;
} g;
void readOption() {
    g_read = true;
    if (FILE* const f = file(L"Rykers\\pointed.txt", L"rb")) {
        char b[128] = {};
        fread(b, 1, sizeof b - 1, f);
        fclose(f);
        if (const char* s = strstr(b, "on=")) g_on = atoi(s + 3) != 0;
        if (const char* s = strstr(b, "near=")) { const float v = float(atof(s + 5)); if (v >= .5f && v <= 10) g_near = v; }
        if (const char* s = strstr(b, "alpha=")) { const int v = atoi(s + 6); if (v >= 60 && v <= 255) g_alpha = v; }
    }
}
bool ours() { return g.e.valid() && exists(g.e) && keyOf(g.e) == g.key; }  // its number may be somebody else's by now
void takeAway() {
    if (ours()) removeIt(g.e, PROP);
    g.e = Entity{}, g.key = 0;
}
void off() {
    takeAway();
    ++g.no;  // what is still being made goes too
    g.over = g.asked = 0, g.why = nullptr, g.busy = 0;
}
bool place(uint64_t key, Vector3* at, Axes* ax) {  // false: no room, and g.why says so
    Vector3 c, r;
    shownEye(&c, &r);
    const Sizes s = sizesOf(key);
    float fov = CAM::GET_FINAL_RENDERED_CAM_FOV();
    if (!(std::isfinite(fov) && fov > 5 && fov < 130)) fov = CAM::GET_GAMEPLAY_CAM_FOV();
    if (!(std::isfinite(fov) && fov > 5 && fov < 130)) fov = 50;
    const float t = std::tan(fov * .00872665f), round = size(s.hi - s.lo) * .5f, far_ = std::max(g_near, round / (kFill * g_wide * t));
    if (far_ > kMostFar) return g.why = "Too big to show here", false;
    const Vector3 f = vec(-std::sin(r.z) * std::cos(r.x), std::cos(r.z) * std::cos(r.x), std::sin(r.x)), right = vec(std::cos(r.z), std::sin(r.z), 0), up = cross(right, f);
    const float x = (P0 + P1) - 1, y = 1 - (Y0 + Y1);  // the pane's middle, -1 to 1
    const Vector3 way = f + right * (x * t * g_wide) + up * (y * t), mid = c + way * far_;
    *ax = turned(kUpright, vec(0, 0, float(GetTickCount64() % 9000) / 9000 * 6.2831853f));
    *at = mid - ax->out((s.lo + s.hi) * .5f);
    const ULONGLONG now_ = GetTickCount64();
    if (now_ - g.looked < 300 && g.key == key) return true;
    g.looked = now_;
    const Vector3 end = mid + unit(way) * (round * .5f), you = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    Vector3 met;
    const Hit h = fall::ray(c, end, me());
    if ((!h.any || (g.e.valid() && h.e == g.e)) && !mapInView(c, you, end, nullptr, &met)) return true;
    return g.why = "No room to show it here: turn to a more open side", false;
}
void make(uint32_t no, uint64_t key) {  // worker fiber
    const auto still = [no] { return g.no == no && g_orders.empty(); };  // a click comes first
    bool there = false;
    for (int ms = 0; ms < 2000 && still() && !there; ms += 50) {
        vh::invoke<void>(0x9DB903CF05D701C5ull, key, FALSE);                       // REQUEST_MODEL
        there = (vh::invoke<uint64_t>(0x622A2E49ED7C4747ull, key) & 0xFF) != 0;  // HAS_MODEL_LOADED
        if (!there) WAIT(50);
    }
    Entity e;
    Vector3 at;
    Axes ax;
    const bool fits = there && still() && place(key, &at, &ax), made = fits && makeThing(key, at, &e, kRoomKeep + kReserve) && exists(e);
    vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (made) {
        g_weMade[e.a] = {e, key, 0};  // ours.h: the mod's, though on no list
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
        ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        ENTITY::SET_ENTITY_ALPHA(e, g_alpha, FALSE);
    }
    if (g.no != no) { if (made) removeIt(e, PROP); return; }
    g.busy = 0;
    if (made) {
        takeAway();  // the one before stayed until now: no gap
        g.e = e, g.key = key, g.shown = g.name, g.why = nullptr;
        put(e, at, ax);
        return;
    }
    if (!g_orders.empty()) g.asked = 0;  // again, once that is done
    else if (!g.why) g.why = there ? "No room for one more thing just now" : "The game didn't load it in time";
    if (g.why) takeAway();
}
bool may(bool on, bool loading) {
    if (!g_on || !g_open || !on || loading || now().state != SANDBOX_ON || counts::g_phase != counts::OFF || coop::isOn() || sixmIn() || !door::g_open) return false;
    const Ped p = me();
    return exists(p) && !ENTITY::IS_ENTITY_DEAD(p) && !PED::IS_PED_DEAD_OR_DYING(p, TRUE);
}
void tick(bool on, bool loading, ULONGLONG t) {  // every frame, in the story too
    if (!g_read) readOption();
    if (!g.over && !g.e.valid() && !g.busy) return;
    if (!may(on, loading) || t - g.seen > kLeave) return off();
    if (g.e.valid() && !ours()) g.e = Entity{}, g.key = 0;  // the game took it
    if (g.busy && t > g.busy) g.busy = 0, ++g.no;  // its job was thrown away
    if (g.e.valid()) {
        Vector3 at;
        Axes ax;
        if (place(g.key, &at, &ax)) put(g.e, at, ax);
        else takeAway();
    }
    if (g.busy || g.asked == g.over || t - g.since < kRest || !g_builds.empty() || !g_orders.empty() || !g_making.empty()) return;
    g.asked = g.over, g.why = nullptr;
    g.busy = t + 12000;
    g_builds.push_back([no = ++g.no, key = g.over] { make(no, key); });
}
void over(const Item* i, int tab) {  // draw(): what the mouse is on
    if (!g_on || !i || tab != PROPS || !i->look.empty() || i->key < 0x100 || hidden(*i)) return;
    if (const Item* const is = itemOf(PROPS, i->key); !is || hidden(*is)) return;  // a favorite, or out of an addon
    const ULONGLONG t = GetTickCount64();
    g.seen = t;
    if (g.over == i->key) return;
    g.over = i->key, g.name = i->name, g.since = t, g.why = nullptr;
    if (g.key == g.over) g.asked = g.over;
    else if (!g.busy) g.asked = 0;  // back on one that couldn't be shown before: it is tried again
}
bool shown(float mx) { return g_on && g_open && mx < P0 && (g.e.valid() || g.busy || g.why) && GetTickCount64() - g.seen <= kLeave; }
void draw() {  // a frame in the panel's place, with nothing in its middle
    const float x = P0 - .001f, w = P1 - P0 + .003f, y = kEdge, h = Y1 + .007f - kEdge, bar = .046f, side = .004f;
    drawRect(x, y, w, bar, kBack), drawRect(x, y + h - bar, w, bar, kBack);
    drawRect(x, y + bar, side, h - 2 * bar, kBack), drawRect(x + w - side, y + bar, side, h - 2 * bar, kBack);
    const bool there = g.e.valid() && g.key == g.over;
    textMid(g.name, x + w / 2, {x, y, w, bar}, fitting(g.name, .021f, w - .02f, .0138f), kText, 1, w);
    textMid(there ? "Click: make it where you look" : g.why ? g.why : "One moment...", x + w / 2, {x, y + h - bar, w, bar}, kText2, kDim, 1, w);
}
}  // namespace pointed
bool showsReal() {
    if (!pointed::g_read) pointed::readOption();
    return pointed::g_on;
}
void setShowsReal(bool on) {
    showsReal();
    pointed::g_on = on;
    if (!on) pointed::off();
    char b[80];
    snprintf(b, sizeof b, "on=%d\nnear=%.2f\nalpha=%d\n", on, pointed::g_near, pointed::g_alpha);
    keepText(L"Rykers\\pointed.txt", b);
}
bool pointedThing(const Entity& e) { return pointed::g.e.valid() && e == pointed::g.e; }  // guns.h mayTouch
void pointedOff() { pointed::off(); }
