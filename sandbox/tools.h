// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tool gun: its tools, what they tie together and the things they put down. Included by menu.h, inside its namespace.
//
// Left and right do what the chosen tool says, R goes back to the physics gun. The list beside the spawn menu comes from g_tools; every setting is
// one number. Keys are the number pad's, or any other (keybind.h).
enum ToolId { T_AXIS, T_BALL, T_ELASTIC, T_HYDRAULIC, T_UPRIGHT, T_MOTOR, T_MUSCLE, T_PULLEY, T_ROPE, T_SLIDER, T_WELD, T_WINCH,
              T_BALLOON, T_BUTTON, T_CAMERA, T_COPY, T_DUPE, T_DYNAMITE, T_EMITTER, T_HOVER, T_IGNITE, T_LIGHT, T_MAGNET, T_NOCOLLIDE, T_PHYS, T_REMOVER, T_REPAIR, T_SEAT, T_THRUSTER, T_TURRET, T_WHEEL,
              T_GIVE, T_TEAM, T_RESIZE, T_EYES, T_POSER, T_STATUE, T_COLOUR, T_SPRAY, T_TRAIL, T_SKIN, kToolCount };
struct Setting {
    const char* name;
    char kind;  // 'c' check box, 's' slider, 'k' a key of the number pad or any other (keybind.h), 'p' one of the names in `unit`, parted by |, 'w' a weapon from the Weapons tab
    float v, lo, hi;
    const char* unit;
};
struct Tool {
    const char *group, *name, *about, *left, *right;
    std::vector<Setting> set;
};
Tool g_tools[kToolCount] = {
    {"Constraints", "Axis", "Lets one thing turn on another, like a door or a propeller.", "click the thing that turns, where its axle goes, then what carries it", "cancel", {{"They pass through each other", 'c', 1}}},
    {"Constraints", "Ball Socket", "Ties two spots together. Everything else can swing freely.", "click the first thing, then the second", "cancel", {{"They pass through each other", 'c', 1}}},
    {"Constraints", "Elastic", "A rubber band between two things.", "click the first thing, then the second", "cancel", {{"Strength", 's', 4, 1, 10, ""}, {"Length", 's', 70, 10, 150, "%"}, {"Show it", 'c', 1}}},
    {"Constraints", "Hydraulic", "A bar that gets longer and shorter with two keys.", "click the first thing, then the second", "cancel", {{"Longer", 'k', 7}, {"Shorter", 'k', 4}, {"Speed", 's', 2, .2f, 10, "m/s"}, {"Show it", 'c', 1}}},
    {"Constraints", "Keep Upright", "A thing that always stands straight again.", "click a thing", "take it off again", {}},
    {"Constraints", "Motor", "An axle that turns by itself while you hold its key.", "click the thing that turns, where its axle goes, then what carries it", "cancel", {{"Forward", 'k', 8}, {"Back", 'k', 5}, {"Speed", 's', 12, 1, 40, ""}, {"Strength", 's', 40, 1, 200, ""}, {"Stays on (press again to stop)", 'c', 0}}},
    {"Constraints", "Muscle", "A bar that gets longer and shorter by itself.", "click the first thing, then the second", "cancel", {{"On and off", 'k', 6}, {"How far", 's', 1, .1f, 5, "m"}, {"How fast", 's', 1, .1f, 5, "/s"}, {"Starts on", 'c', 1}, {"Show it", 'c', 1}}},
    {"Constraints", "Pulley", "A rope over two wheels: when one thing goes down, the other goes up.", "click a thing, then where the two wheels hang, then the other thing", "cancel", {}},
    {"Constraints", "Rope", "A rope between two things, or a thing and the world.", "click the first thing, then the second", "cancel", {{"Extra length", 's', 0, 0, 20, "m"}, {"Thickness", 's', 2, 1, 6, ""}, {"Colour", 'p', 0, 0, 0, "Brown|Black|White|Red|Blue|Pink"}}},
    {"Constraints", "Slider", "Lets a thing slide along one line, without turning.", "click the thing that slides, then what carries it: the line goes between them", "cancel", {{"Show it", 'c', 1}}},
    {"Constraints", "Weld", "Sticks two things together as one.", "click the thing to stick on, then what it sticks to", "cancel", {{"Soft: each still bumps into things", 'c', 0}}},
    {"Constraints", "Winch", "A rope you reel in and out with two keys.", "click the first thing, then the second", "cancel", {{"Reel in", 'k', 9}, {"Let out", 'k', 3}, {"Speed", 's', 3, .2f, 15, "m/s"}}},
    {"Construction", "Balloons", "A balloon that pulls things up.", "put a balloon on a string where you click", "a balloon without a string", {{"Lifts", 's', 60, 1, 2000, "kg"}, {"String", 's', 2, .5f, 15, "m"}, {"Kind", 'p', 0, 0, 0, "Blue|Two colours|With a ribbon|A bunch"}}},
    {"Construction", "Button", "E on it presses its key." COOP_TEXT(" Friends can press it too."), "put one where you click", "take the last one away", {{"Presses", 'k', 8}, {"Stays pressed until the next time", 'c', 0}, {"Kind", 'p', 0, 0, 0, "Round plate|Small box|Tin"}}},
    {"Construction", "Camera", "Its key shows what it sees. The key again takes you back.", "put one where you are, looking where you look", "take the last one away", {{"Look through it", 'k', 0}, {"Sees this wide", 's', 60, 15, 100, ""}}},
    {"Construction", "Duplicator", "Copies what you built, with everything tied to it.", "put the copy down where you click", "copy this thing and all that is tied to it", {{"Put it down frozen", 'c', 1}}},
    {"Construction", "Dupe Saver", "Keeps a whole build for next time: welds, vehicles, keys and all. They are in the tab Dupes.", "click a build of yours: all that hangs together is saved", "put it down where you look. The mouse wheel turns it", {{"Also what stands on it", 'c', 1}, {"Put it down frozen", 'c', 0}}},
    {"Construction", "Dynamite", "Goes off when you press its key.", "put one where you click", "set off all of them now", {{"Set off", 'k', 1}, {"Waits", 's', 0, 0, 20, "s"}, {"Power", 's', 2, .5f, 10, ""}, {"Comes back after the blast", 'c', 0}}},
    {"Construction", "Emitter", "Sparks, fire, confetti, water or lights fly out of it.", "put one where you click", "take the last one away", {{"On and off", 'k', 2}, {"Kind", 'p', 0, 0, 0, "Sparks|Fire|Confetti|Water|Lights"}, {"How much", 's', 20, 1, 60, "/s"}, {"How fast", 's', 5, 1, 20, "m/s"}, {"Starts on", 'c', 1}}},
    {"Construction", "Hoverball", "A ball that stays at its height and carries what it's on.", "put one where you click", "switch all of them off, or on again", {{"Up", 'k', 9}, {"Down", 'k', 3}, {"Speed", 's', 2, .2f, 15, "m/s"}, {"Strength", 's', 5, 1, 10, ""}, {"Holds its place sideways", 's', 2, 0, 10, ""}}},
    {"Construction", "Ignite", "Sets things on fire.", "set fire to what you click", "put it out", {}},
    {"Construction", "Light", "A coloured light, also by day. Aim the ones with a beam with the Physics Weapon.", "put one where you click. On a light of yours: give it these settings", "take the last one away", {{"Red", 's', 255, 0, 255, ""}, {"Green", 's', 170, 0, 255, ""}, {"Blue", 's', 90, 0, 255, ""}, {"Brightness", 's', 30, 1, 100, ""}, {"Reaches", 's', 20, 2, 60, "m"}, {"Changes colour by itself", 'c', 0}, {"On and off", 'k', 0}, {"Looks like", 'p', 0, 0, 0, "Beach ball|Disco ball|Candle|Bowling ball|Floor lamp|Lantern|Street lamp|Garden lamp|Ceiling lamp|Work light|Spotlight|Narrow beam|Stage light"}}},
    {"Construction", "Magnet", "Pulls the things you made towards it.", "put one where you click", "take the last one away", {{"On and off", 'k', 2}, {"Reaches", 's', 12, 2, 50, "m"}, {"Strength", 's', 20, 2, 80, ""}, {"Pushes away instead", 'c', 0}, {"Starts on", 'c', 1}}},
    {"Construction", "No Collide", "Lets two things pass through each other.", "click the first thing, then the second", "make it bump into things again", {}},
    {"Construction", "Physical Properties", "How heavy a thing is, and whether it falls.", "give it these", "give it back what it had", {{"Weight", 's', 50, 1, 5000, "kg"}, {"Falls down", 'c', 1}}},
    {"Construction", "Remover", "Takes things away. Never people or things of the story.", "remove what you click", "remove it and everything tied to it", {}},
    {"Construction", "Repair", "Makes a damaged vehicle as good as new: dents, windows, tyres, engine." COOP_TEXT(" Also a friend's."), "repair the vehicle you click", "only wash it", {}},
    {"Construction", "Seat", "A chair you can sit on, also on something that drives. E sits down.", "put one where you click, facing where you look", "take the last one away", {{"Kind", 'p', 0, 0, 4, "Office chair|Plastic chair|Armchair|Stool|Bench"}, {"A and D turn it", 's', 1.6f, 0, 6, ""}}},
    {"Construction", "Thruster", "A rocket that pushes what it's on while you hold its key. Away from the middle it turns it.", "put one where you click", "take the last one away", {{"Push", 'k', 8}, {"Pull back", 'k', 5}, {"Strength", 's', 15, 1, 80, ""}, {"Stays on (press again to stop)", 'c', 0}, {"Looks like", 'p', 0, 0, 0, "Bottle|Rocket|Gas cylinder"}}},
    {"Construction", "Turret", "A gun on what you click. It shoots while you hold its key. On top of a thing it points where you look, on a side straight out.", "put one where you click. On a turret of yours: give it these settings", "take the last one away", {{"Shoot", 'k', 7}, {"Shoots", 'p', 1, 0, 0, "Pistol|SMG|Rifle|Machine gun|Shotgun|Sniper|Grenades|Missiles"}, {"Shots", 's', 8, .5f, 20, "/s"}, {"Strength", 's', 30, 1, 200, ""}, {"Spread", 's', 1, 0, 12, ""}, {"Follows where I aim", 'c', 0}, {"Press once: it stays on", 'c', 0}, {"Looks like", 'p', 0, 0, 0, "Blower|Heat gun|Drill|Cannon|Mortar"}}},
    {"Construction", "Wheel", "A wheel that drives while you hold its key.", "put one where you click", "take the last one away", {{"Forward", 'k', 8}, {"Back", 'k', 5}, {"Speed", 's', 15, 1, 50, ""}, {"Strength", 's', 60, 1, 300, ""}, {"Kind", 'p', 0, 0, 0, "Wide|Motorbike|Tractor"}}},
    {"People", "Give Weapon", "Puts a weapon in somebody's hands. Any of those in the Weapons tab.", "give it to the person you click", "they put away what they hold", {{"Weapon", 'w', 0}}},
    {"People", "Team", "Friendly and hostile people fight each other. Followers are friendly too, and come with you.", "put the person you click in this team", "take them out of their team", {{"Team", 'p', 0, 0, 0, "Friendly|Hostile|Follower"}, {"Hostile ones attack players too", 'c', 1}}},
    {"People", "Resize", "Makes somebody bigger or smaller. Aim at nobody and it is you. R: normal size again.", "hold it: they grow", "hold it: they shrink", {{"My size", 'p', 2, 0, 0, "Tiny|Small|Normal|Big|Giant"}, {"Camera Follows Your Size", 'c', 1}, {"Camera Distance", 's', 100, 50, 200, "%"}}},
    {"Posing", "Eye Poser", "Where somebody looks.", "click somebody, then what they should look at", "they look where they like again", {{"They look at you (one click)", 'c', 0}}},
    {"Posing", "Ragdoll Poser", "Somebody goes limp and stays limp. The Physics Weapon pulls them about and holds the pose.", "make them limp", "let them get up", {}},
    {"Posing", "Statue", "Somebody stays as they are right now, like a statue.", "make a statue of them, or let them go again", "let all statues go", {}},
    {"Render", "Colour", "Another colour for things that have more than one, and see-through.", "give it this look", "give it back its own look", {{"Colour number", 's', 1, 0, 31, ""}, {"See-through", 's', 0, 0, 90, "%"}}},
    {"Render", "Paint", "A mark on a wall, the ground or a thing." COOP_TEXT(" Friends see it too."), "paint one where you click", "take the last one away", {{"Colour", 'p', 0, 0, 0, "Red|Orange|Yellow|Green|Blue|Purple|Pink|White|Black"}, {"Size", 's', .6f, .1f, 3, "m"}, {"Looks like", 'p', 0, 0, 0, "Spot|Splash|Ring|Heart|Star|Paw|Arrow|Smile"}}},
    {"Render", "Trail", "A coloured line behind a thing or a vehicle that moves.", "give it this trail", "take its trail away", {{"Red", 's', 60, 0, 255, ""}, {"Green", 's', 170, 0, 255, ""}, {"Blue", 's', 255, 0, 255, ""}, {"Lasts", 's', 3, .5f, 12, "s"}, {"Thickness", 's', 4, 1, 10, ""}}},
    {"Render", "Skin", "Another of the game's own looks for a vehicle, a person or a thing." COOP_TEXT(" Friends see it too."), "the next one", "the one before", {}},
};
const uint64_t kSeatKinds[] = {0xDB92490E41755F81ull, 0xD4683FF270FE3574ull, 0x1989C22E3874546Dull, 0x912DDD5B5C416A2Dull, 0x57BC924CA1B69041ull};
int g_tool = T_REMOVER;
float val(size_t i) { return i < g_tools[g_tool].set.size() ? g_tools[g_tool].set[i].v : 0; }
bool yes(size_t i) { return val(i) > .5f; }

// ---- Links ------------------------------------------------------------------------------------------------------------------
enum LinkKind { L_AXIS, L_BALL, L_ELASTIC, L_BAR, L_MUSCLE, L_ROPE, L_WINCH, L_SLIDER, L_WELD, L_SOFT, L_NOHIT, L_UPRIGHT, L_PULLEY };
struct Link {
    uint32_t id = 0;
    LinkKind kind = L_ROPE;
    Entity a, b;          // b not valid: the world
    Vector3 la, lb;       // where, in their own directions (the world's, without b)
    Vector3 line, lineB;  // the axle, in a's directions and in b's; L_SLIDER: the line, in b's
    Axes way = kUpright;  // how a lies, as seen from b
    float len = 0, base = 0, reach = 0, speed = 0, power = 0, thick = 2, phase = 0;
    uint32_t color = 0;
    int plus = -1, minus = -1;  // keys
    bool stays = false, on = false, nohit = false, was = false, wheel = false;
    float flip = 1;  // wheels: -1 turns the other way, so that all of them drive the same way
    int dir = 0, tries = 0;
    ULONGLONG look = 0;  // L_WELD: when it is checked
    Vector3 more = {};   // L_WELD: what the game has to be told on top of la to get la
};
std::vector<Link> g_links;
uint32_t g_linkIds = 0;
bool seatKey(int n);  // seats.h
void seatDrive();
extern Entity g_keyOf;  // what the key works on: a friend on one of your seats works only what that hangs together with
int driverKeys(const Entity& e, int* from);
uint16_t g_buttonKeys = 0;  // held down by a button: gadgets.h
bool boundKey(int n);  // keybind.h
void buttonDown(int n);
void buttonsUp();
std::string keyCalled(int n);
bool padKey(int n) {
    if (n < 0) return false;
    if (n > 9) return boundKey(n);
    if (g_buttonKeys >> n & 1) return true;
    if (gameInFront() && ((GetAsyncKeyState(VK_NUMPAD0 + n) & 0x8000) || seatKey(n))) return true;
    return (n == 8 || n == 5) && (driverKeys(g_keyOf, nullptr) & (n == 8 ? 1 : 2));
}
// Stuck on: the game carries it. How the game wants the turn isn't known, so it is looked at a moment later, and tried another way if it is wrong.
int g_weldWay = 0;  // 0: radians, 1: degrees, 2: radians, by its first bone (which lies beside the middle: 0.6 m on some cars) instead of the thing itself
constexpr float kDegrees = 57.29578f;
constexpr uint64_t kStopFires = 0x42BDE8F724C70DB8ull;  // STOP_FIRE_IN_RANGE
void stick(const Link& l) {
    const Vector3 r = angles(l.way) * (g_weldWay == 1 ? kDegrees : 1.f);
    ENTITY::ATTACH_ENTITY_TO_ENTITY(l.a, l.b, g_weldWay == 2 ? 0 : -1, l.la + l.more, r, FALSE, FALSE, TRUE, FALSE, 2);
}
void unstick(const Entity& e) {
    if (!exists(e)) return;
    ENTITY::DETACH_ENTITY(e, TRUE, TRUE);
    wake(e);
}
bool linked(uint32_t id) {
    return std::any_of(g_links.begin(), g_links.end(), [&](const Link& l) { return l.id == id; });
}
bool unlink(uint32_t id) {
    for (size_t i = 0; i < g_links.size(); ++i)
        if (g_links[i].id == id) {
            const Link l = g_links[i];
            g_links.erase(g_links.begin() + i);
            if (l.kind == L_WELD) unstick(l.a);
            return true;
        }
    return false;
}
void tieLost(const Link& l);  // keepcity.h: for the log
void pruneLinks() {
    for (size_t i = 0; i < g_links.size();) {
        const Link l = g_links[i];
        if (exists(l.a) && (!l.b.valid() || exists(l.b))) ++i;
        else tieLost(l), unlink(l.id);
    }
}
#include "keepcity.h"
constexpr size_t kMostTies = 400;
void letPass(const Entity& a, const Entity& b);  // nohit.h
uint32_t tie(Link l, const char* name, bool undoable = true) {
    if (g_links.size() >= kMostTies) {
        notify("That's 400 ties: take some away first, with Z or the Options tab");
        return 0;
    }
    keepCity(l.a), keepCity(l.b);  // before it is stuck on: the game mustn't take a car of the city away from under it
    l.id = ++g_linkIds;
    l.look = 0;
    if (l.kind == L_WELD) {
        stick(l);
        l.look = GetTickCount64() + 150;
    }
    g_links.push_back(l);
    if (l.nohit && l.b.valid()) letPass(l.a, l.b);  // now, and not a frame late: it may be loose already
    if (undoable) g_made.push_back({l.a, LINK, name, l.id});
    if (undoable) logf("tools: %s, %zu ties now", name, g_links.size());
    return l.id;
}
std::vector<Entity> tiedTo(const Entity& e) {  // it, and everything that hangs together with it
    std::vector<Entity> v{e};
    for (size_t i = 0; i < v.size() && v.size() < 260; ++i)
        for (const Link& l : g_links) {
            if (!l.b.valid()) continue;
            if (l.a == v[i] && !has(v, l.b)) v.push_back(l.b);
            if (l.b == v[i] && !has(v, l.a)) v.push_back(l.a);
        }
    return v;
}
Link weld(const Entity& a, const Entity& b, bool soft = false) {  // a sticks to b
    Link l;
    l.kind = soft ? L_SOFT : L_WELD;
    l.a = a;
    l.b = b;
    l.way = inside(axesOf(a), axesOf(b));
    l.la = into(b, outOf(a, vec(0, 0, 0)));  // here: where a's own middle lies, in b's directions
    return l;
}
void checkWeld(Link& l, ULONGLONG t) {
    if (!l.look || t < l.look) return;
    l.look = 0;
    const float off = size(into(l.b, outOf(l.a, vec(0, 0, 0))) - l.la), turn = size(turnTo(inside(axesOf(l.a), axesOf(l.b)), l.way));
    const bool on = ENTITY::IS_ENTITY_ATTACHED(l.a) != FALSE;
    const float fast = size(vh::invoke<Vector3>(0x95BE623A0D24F67Eull, l.b, FALSE));  // GET_ENTITY_SPEED_VECTOR
    if (on && off < .12f + fast * .05f && turn < .25f) return;                          // what drives is read a frame later than what it carries
    logf("tools: a weld lies wrong (attached %d, off by %.2f m and %.2f, at %.1f m/s), way %d, try %d", on, off, turn, fast, g_weldWay, l.tries + 1);
    if (++l.tries < 6) {
        if (on && turn < .25f) {  // only the place: told by how much
            if (fast < 2) l.more = atMost(l.more + l.la - into(l.b, outOf(l.a, vec(0, 0, 0))), 4.f);
        } else {
            g_weldWay = (g_weldWay + 1) % 3;
            l.more = {};
        }
        stick(l);
        l.look = t + 150;
        return;
    }
    if (on) return;  // a little off, but it holds
    if (isCar(l.b)) {  // never our own joint on a vehicle: the two push each other out, and the vehicle flies off
        l.kind = L_NOHIT;
        ENTITY::SET_ENTITY_VELOCITY(l.a, vec(0, 0, 0));
        return notify("It doesn't hold on this vehicle");
    }
    const Axes b = axesOf(l.b);  // none of them: our own joint holds it
    unstick(l.a);
    l.kind = L_SOFT;
    if (limpNow(l.a)) return;  // our joint pulls them there (bodies.h)
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(l.a, outOf(l.b, l.la), TRUE, TRUE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(l.a, angles(outside(l.way, b)), 2, TRUE);
}
#include "wheels.h"
#include "nohit.h"
Vector3 beside(const Vector3& u) { return unit(std::fabs(u.x) < .8f ? cross(u, vec(1, 0, 0)) : cross(u, vec(0, 1, 0))); }
float liftOf(const Entity& e);  // below: the kilos a balloon pulls up
float liftAll(const Entity& e);  // below: with the balloons that are tied to it
struct String { Body *a, *b; Vector3 pa, pb, n; float want; };
std::vector<String> g_strings;  // of balloons, this frame
void holdStrings() {  // after the joints: a balloon that couldn't lift its load stays on its string, and the load feels nothing of it
    for (const String& s : g_strings) {
        const float k = sway(s.a, s.pa, s.n), v = dot(s.b->speedAt(s.pb) - s.a->speedAt(s.pa), s.n);
        if (k > 0 && v > s.want) s.a->push(s.pa, s.n * ((v - s.want) / k));
    }
    g_strings.clear();
}
void wantOf(Link& l, ULONGLONG t) {  // what it asks of its things this frame
    g_keyOf = l.a;
    const bool up = padKey(l.plus), down = padKey(l.minus);
    if (l.stays) {
        if ((up || down) && !l.was) l.dir = l.dir == (up ? 1 : -1) ? 0 : up ? 1 : -1;
    } else l.dir = up ? 1 : down ? -1 : 0;
    if (l.kind == L_MUSCLE && up && !l.was) l.on = !l.on;
    l.was = up || down;
    if (l.kind == L_NOHIT) return;  // nohit.h
    if (l.kind == L_WELD) return checkWeld(l, t);

    const Entity ra = rootOf(l.a), rb = l.b.valid() ? rootOf(l.b) : Entity{};
    if (ra == rb) return;
    Body *a = body(ra), *b = rb.valid() ? body(rb) : nullptr;
    if (l.kind == L_UPRIGHT) {
        const Vector3 top = axesOf(l.a).u, side = cross(top, vec(0, 0, 1));
        const Vector3 turn = top.z < -.98f ? a->ax.r * 3.f : unit(side) * std::atan2(size(side), top.z);
        if (size(side) > .01f || top.z < 0)
            for (const Vector3& n : {vec(1, 0, 0), vec(0, 1, 0)}) row(nullptr, a, n, n, n, dot(turn, n) * 6.f, -kAny, kAny, true, .4f);
        return;
    }
    if (l.kind == L_SOFT) {
        together(b, a, outOf(l.b, l.la), outOf(l.a, vec(0, 0, 0)));
        return sameWay(b, a, axesOf(l.a), outside(l.way, axesOf(l.b)));
    }
    const Vector3 pa = outOf(l.a, l.la), pb = l.b.valid() ? outOf(l.b, l.lb) : l.lb, d = pb - pa;
    const float far_ = size(d);
    const Vector3 n = far_ > .02f ? d * (1 / far_) : vec(0, 0, 1);
    switch (l.kind) {
        case L_BALL: return together(a, b, pa, pb);
        case L_PULLEY: {  // the two ends together never get longer
            const Vector3 wa = pa - l.line, wb = pb - l.lineB;
            const float over = size(wa) + size(wb) - l.len;
            if (over > -.5f) row(a, b, pa, pb, unit(wa), over > 0 ? back(over) : -over / g_step, -kAny, 0).pull(unit(wb));
            return;
        }
        case L_AXIS: {
            const Vector3 ub = l.b.valid() ? axesOf(l.b).out(l.lineB) : l.lineB;
            Vector3 ua = axesOf(l.a).out(l.line), at = pa;
            if (l.wheel) ua = straightWheel(l, a, b, ua, ub, pb, &at);  // wheels.h
            together(a, b, at, pb);
            const Vector3 tilt = cross(ub, ua);  // the two axles lie along each other
            const Vector3 s1 = beside(ub), s2 = cross(ub, s1);
            const float hold = l.wheel ? wheelHold() : 10.f, fast = l.wheel ? 20.f : 8.f;
            row(a, b, at, pb, s1, within(dot(tilt, s1) * hold, -fast, fast), -kAny, kAny, true);
            row(a, b, at, pb, s2, within(dot(tilt, s2) * hold, -fast, fast), -kAny, kAny, true);
            if (l.power > 0 && l.dir) {
                const float most = l.power * g_step * weightOf(ra) * .5f;
                row(b, a, pb, pa, ub, l.speed * l.dir * l.flip, -most, most, true);
            }
            return;
        }
        case L_ELASTIC: {
            const float over = far_ - l.len, k = sway(a, pa, n) + sway(b, pb, n);
            if (over <= 0 || k <= 0) return;
            const float w = 1.5f + l.power, vn = dot((b ? b->speedAt(pb) : vec(0, 0, 0)) - a->speedAt(pa), n);
            const float j = within((over * w * w + vn * w * .35f) * g_step, -4, 4) / k;
            a->push(pa, n * j);
            if (b) b->push(pb, n * -j);
            return;
        }
        case L_ROPE: case L_WINCH: {
            if (l.kind == L_WINCH) l.len = within(l.len - l.speed * l.dir * g_step, .3f, 200.f);
            const float over = far_ - l.len;
            if (over <= -.5f) return;
            const bool turned_ = b && liftOf(l.a) <= 0 && liftOf(l.b) > 0;  // tied with the Rope tool, the load first: the balloon is the other end
            const float want = over > 0 ? back(over) : -over / g_step, lifts = b ? liftAll(turned_ ? l.b : l.a) : 0;
            if (lifts <= 0) { row(a, b, pa, pb, n, want, -kAny, 0); return; }
            if (turned_) {
                row(b, a, pb, pa, n * -1.f, want, -lifts * 9.81f * g_step * 1.5f, 0);
                g_strings.push_back({b, a, pb, pa, n * -1.f, want});
                return;
            }
            // A balloon's string never pulls harder than the balloon does, or its rebound would jerk a bus off the ground. What is left over is the balloon's own (holdStrings)
            row(a, b, pa, pb, n, want, -lifts * 9.81f * g_step * 1.5f, 0);
            g_strings.push_back({a, b, pa, pb, n, want});
            return;
        }
        case L_BAR: case L_MUSCLE: {
            if (l.kind == L_BAR) l.len = within(l.len + l.speed * l.dir * g_step, .2f, 60.f);
            else if (l.on) {
                l.phase += g_step;
                l.len = std::max(.2f, l.base + l.reach * .5f * (1 - std::cos(l.phase * l.speed * 6.2832f)));
            }
            row(a, b, pa, pb, n, back(far_ - l.len));
            return;
        }
        case L_SLIDER: {
            const Vector3 u = l.b.valid() ? axesOf(l.b).out(l.line) : l.line, s1 = beside(u), s2 = cross(u, s1);
            row(a, b, pa, pb, s1, back(dot(d, s1)));
            row(a, b, pa, pb, s2, back(dot(d, s2)));
            return sameWay(b, a, axesOf(l.a), l.b.valid() ? outside(l.way, axesOf(l.b)) : l.way);
        }
        default: return;
    }
}
void drawLink(const Link& l) {
    if (!l.color) return;
    if (l.kind == L_PULLEY) {
        Link end = l;
        end.kind = L_BAR, end.b = Entity{}, end.lb = l.line;
        drawLink(end);
        end.a = l.b, end.la = l.lb, end.lb = l.lineB;
        drawLink(end);
        const Vector3 top[2] = {l.line, l.lineB};
        if (size(l.line - g_view.eye) < 90) stroke(top, 2, within(.03f / std::max(1.f, size(l.line - g_view.eye)), .0012f, .012f), l.color);
        return;
    }
    const Vector3 a = outOf(l.a, l.la), b = l.b.valid() ? outOf(l.b, l.lb) : l.lb;
    if (std::min(size(a - g_view.eye), size(b - g_view.eye)) > 90.f) return;
    const float far_ = size(b - a), slack = l.kind == L_ROPE || l.kind == L_WINCH ? std::max(0.f, l.len - far_) : 0;
    const float sag = std::sqrt(slack * std::max(.1f, far_)) * .6f;
    Vector3 p[14];
    for (int i = 0; i < 14; ++i) {
        const float f = i / 13.f;
        p[i] = a + (b - a) * f - vec(0, 0, sag * 4 * f * (1 - f));
    }
    stroke(p, 14, within(.015f * l.thick / std::max(1.f, size((a + b) * .5f - g_view.eye)), .0012f, .012f), l.color);
}

// ---- Things with a job --------------------------------------------------------------------------------------------------------
enum JobKind { J_BALLOON, J_DYNAMITE, J_HOVER, J_LIGHT, J_MAGNET, J_THRUSTER, J_BUTTON, J_EMITTER, J_TRAIL, J_CAMERA, J_SET, J_ITEM, J_TURRET };  // kept in saved builds: new ones at the end
constexpr JobKind kLastJob = J_TURRET;
struct Device {
    Entity e;
    JobKind job = J_LIGHT;
    float s[6] = {};
    int plus = -1, minus = -1;
    bool stays = false, on = false, was = false, flag = false;
    int dir = 0;
    float height = 0;
    ULONGLONG fuse = 0, seen = 0;  // J_TURRET: when the next shot is due, and when it may turn again
    bool stood = false;
    Vector3 up{};  // and the way up it was put, in the directions of what carries it
};
std::vector<Device> g_devices;
Device* device(const Entity& e) {
    for (Device& d : g_devices)
        if (d.e == e) return &d;
    return nullptr;
}
std::unordered_map<uint64_t, float> g_balloonLifts;  // this frame's, by the balloon
float liftAll(const Entity& e) {  // each balloon once, however the ropes go: they may go round in a ring, or twice to the same one
    const auto known = g_balloonLifts.find(e.a);
    if (known != g_balloonLifts.end()) return known->second;
    float n = 0;
    std::vector<Entity> all{e};
    for (size_t i = 0; i < all.size(); ++i) {
        const float its = liftOf(all[i]);
        if (its <= 0) continue;
        n += its;
        const Entity on = all[i];
        for (const Link& l : g_links) if (l.kind == L_ROPE && l.b == on && !has(all, l.a)) all.push_back(l.a);
    }
    return g_balloonLifts[e.a] = n;
}
float liftOf(const Entity& e) {  // the kilos a balloon pulls up. 0: it isn't one
    const Device* const d = device(e);
    return d && d->job == J_BALLOON ? d->s[0] : 0;
}
void rainbow(float h, int* r, int* g, int* b) {
    auto c = [&](float at) { return int(within(std::fabs(std::fmod(h + at, 1.f) * 6 - 3) - 1, 0, 1) * 255); };
    *r = c(0);
    *g = c(2 / 3.f);
    *b = c(1 / 3.f);
}
#include "lights.h"
void boom(int kind, const Vector3& at, float power);  // things.h: a blast (1), a fire (2) an end to fires (3) or a repair (4; power 0: a wash), for everybody
void hullWhole(const Entity& car);  // hurt.h: body health full, on the game's own scale
void repair(const Entity& car, bool all) {
    if (ENTITY::IS_ENTITY_DEAD(car)) return;
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(car, 0.f);
    if (!all) return;
    FIRE::STOP_ENTITY_FIRE(car, TRUE, TRUE);
    VEHICLE::SET_VEHICLE_FIXED(car);
    for (int i = 0; i < 8; ++i)
        if (VEHICLE::IS_VEHICLE_TYRE_BURST(car, i, FALSE)) VEHICLE::SET_VEHICLE_TYRE_FIXED(car, i);
    hullWhole(car);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(car, 1000.f);
    VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(car, 1000.f);
    VEHICLE::SET_VEHICLE_UNDRIVEABLE(car, FALSE);
}
void mapScorch(const Vector3& at, float power);  // mapmarks.h: soot on a mounted map
void blast(const Vector3& at, float power) {
    mapScorch(at, power);
    FIRE::ADD_EXPLOSION(at, 5, power, TRUE, FALSE, std::min(2.f, power * .3f));
    if (power >= 4) FIRE::ADD_EXPLOSION(at + vec(0, 0, .5f), 39, power * .5f, TRUE, FALSE, 1.2f);
}
void emit(Device& d);  // gadgets.h
void turret(Device& d, ULONGLONG t);  // turret.h
void trail(Device& d, ULONGLONG t);
void buttonLook(const Device& d);
void itemLook(const Device& d);  // laid.h
void lookThrough(const Entity& e);
void lookAway();
extern Entity g_through;
void doJob(Device& d, ULONGLONG t) {
    if (d.job == J_SET) return;  // tv.h
    if (d.job == J_BUTTON) return buttonLook(d);
    if (d.job == J_ITEM) return itemLook(d);
    if (d.job == J_TRAIL) return trail(d, t);
    g_keyOf = d.e;
    const bool up = padKey(d.plus), down = padKey(d.minus), hit = (up || down) && !d.was;
    d.was = up || down;
    if (d.stays) {
        if (hit) d.dir = d.dir == (up ? 1 : -1) ? 0 : up ? 1 : -1;
    } else d.dir = up ? 1 : down ? -1 : 0;
    if (hit && (d.job == J_LIGHT || d.job == J_MAGNET || d.job == J_EMITTER)) d.on = !d.on;
    if (d.job == J_EMITTER) { if (d.on) emit(d); return; }
    if (d.job == J_TURRET) return turret(d, t);
    if (d.job == J_CAMERA) {
        if (hit) g_through == d.e ? lookAway() : lookThrough(d.e);
        return;
    }
    const Entity root = rootOf(d.e);
    switch (d.job) {
        case J_BALLOON: {
            Body& b = *body(root);
            if (!b.light) return;
            const float game = b.leftFine && !fall::speed(root) ? within(b.v0.z - b.left.z, -.3f, 0) : -9.81f * g_step;  // what the game's gravity took since the last frame: some props have none
            b.push(b.mid, vec(0, 0, d.s[0] * 9.81f * g_step - weightOf(d.e) * game));
            b.v = b.v * (1 - 1.1f * g_step);  // the air slows it
            b.w = b.w * .96f + cross(b.ax.u, vec(0, 0, 1)) * .25f;
            return;
        }
        case J_HOVER: {
            if (d.dir) d.height += d.s[0] * d.dir * g_step;
            if (!d.flag) return;
            Body& b = *body(root);
            const Vector3 at = outOf(d.e, vec(0, 0, 0));
            row(nullptr, &b, at, at, vec(0, 0, 1), within((d.height - at.z) * (1 + d.s[1]), -8, 8) + d.s[0] * d.dir, -kAny, kAny, false, .2f + .08f * d.s[1]);
            if (d.s[2] > b.air) {  // once for the thing, however many balls it has: they would hold a deck so fast that no thruster turns it
                const float k = std::exp(-(d.s[2] - b.air) * g_step);
                b.air = d.s[2];
                b.v.x *= k, b.v.y *= k;
                if (std::fabs(b.w.z) > .0006f) b.w.z *= std::sqrt(k), b.driven = true;
                if (std::hypot(b.w.x, b.w.y) > .01f) b.w.x *= k, b.w.y *= k, b.driven = true;  // or it would rock under its ball for ever
            }
            return;
        }
        case J_THRUSTER: {
            if (!d.dir) return;
            Body& b = *body(root);
            const Vector3 at = outOf(d.e, vec(0, 0, 0)), away = axesOf(d.e).u;
            if (b.light) {  // along its line, at its place: off the middle it turns the thing as well
                const Vector3 had = b.w;
                b.push(at, away * (-d.s[0] * d.dir * g_step / b.light));
                b.driven = true;
                if (t - b.drivenAt > 400) b.told = t + 1000, b.axAt = b.ax, b.asked = vec(0, 0, 0);
                b.drivenAt = t;
                b.asked = b.asked + (b.w - had);
                static int said = 0;
                if (b.told && t >= b.told && said < 30) {  // for the log: does the game turn it?
                    ++said;
                    const Vector3 arm = cross(at - b.mid, away);
                    logf("thrusters: %016llX, %.0f kg, %.1f m off its middle: after a second it goes %.2f m/s and has turned %.4f (free in the air it would be %.4f), spin way %d%s", static_cast<unsigned long long>(keyOf(root)), weightOf(root), size(arm), size(b.v0), size(turnTo(b.axAt, b.ax)), size(b.asked) * .5f, g_spinWay, fall::speed(root) ? ", falls our way" : "");
                    b.told = 0;
                }
            }
            const float flick = .8f + .4f * float(t / 30 % 7) / 7;
            shineAt(at + away * .35f, .9f * flick, .9f);
            glowLight(at + away * .35f, 255, 150, 50, 8.f, 8.f * flick);
            return;
        }
        case J_LIGHT: return lampWants(d.e, d.s, d.on, d.flag, t);
        case J_MAGNET: {
            if (!d.on) return;
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(d.e, FALSE);
            for (const Thing& x : g_made) {
                if (x.kind == LINK || x.e == d.e || x.e == g_held.e || !exists(x.e) || rootOf(x.e) != x.e || x.e == root || device(x.e)) continue;
                const Vector3 way = at - ENTITY::GET_ENTITY_COORDS(x.e, FALSE);
                const float far_ = size(way);
                if (far_ > d.s[0] || far_ < .4f) continue;
                Body& b = *body(x.e);
                if (!b.light) continue;
                b.v = atMost(b.v + way * (d.s[1] * (1 - far_ / d.s[0] * .7f) * (d.flag ? -1 : 1) * g_step / far_), 25.f);
                if (!d.flag && far_ < 2) b.v = b.v * .9f;
            }
            if (t / 400 % 2) shineAt(at, .5f, .3f);
            return;
        }
        case J_DYNAMITE: {
            if (hit && !d.fuse) d.fuse = t + ULONGLONG(within(d.s[0], 0, 20) * 1000);  // a build from a file may say anything
            if (!d.fuse) return;
            if (t < d.fuse) {
                glowLight(outOf(d.e, vec(0, 0, .5f)), 255, 60, 30, 5, 4);
                if (t / 120 % 2) shineAt(outOf(d.e, vec(0, 0, .3f)), .5f, 1.f);
                return;
            }
            d.fuse = 0;
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(d.e, FALSE) + vec(0, 0, .2f);
            if (!d.flag) removeIt(d.e, PROP);
            boom(1, at, within(d.s[1], .5f, 10));
            return;
        }
    }
}

// ---- Putting things down exactly ----------------------------------------------------------------------------------------------
bool g_turnDegrees = false;
void put(const Entity& e, const Vector3& at, const Axes& ax) {
    if (limpNow(e)) return;  // not while limp (bodies.h); who puts things each frame tries again
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, TRUE, TRUE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(e, angles(ax) * (g_turnDegrees ? kDegrees : 1.f), 2, TRUE);
}
bool build(Kind kind, uint64_t key, Vector3 at, const Axes& ax, bool onIt, Entity* e, const char** why) {  // worker fiber. onIt: at is what it stands on
    *why = "sandbox is over";
    if (!counts::playing()) return false;  // a long paste goes on over many frames: nothing more once the story is on its way
    const unsigned since = g_putAways;
    auto late = [&] { return tooLate(since) && (drop(*e, kind), *e = Entity{}, *why = "all was put away meanwhile", true); };
    *why = "the model didn't load";
    if (!loadModel(key)) return false;
    if (late()) return vh::invoke<void>(0xD742B065B5269106ull, key), false;
    *why = "the game wouldn't make it";
    if (onIt) at = at - ax.u * sizesOf(key).lo.z;
    const bool ok = (kind == CAR ? make(true, key, at, std::atan2(-ax.f.x, ax.f.y), e, why) : (*why = roomFor() ? *why : kNoRoom, makeThing(key, at, e))) && exists(*e);
    vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok || late()) return false;
    struct Half { Half(const Entity& e, Kind k) { g_half.e = e, g_half.kind = k; } ~Half() { g_half.e = Entity{}; } } half(*e, kind);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(*e, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(*e, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(*e, TRUE);
    for (int i = 0; i < 3; ++i) {
        put(*e, at, ax);
        WAIT(0);
        if (!exists(*e) || late()) return false;
        if (size(turnTo(axesOf(*e), ax)) < .3f) break;
        g_turnDegrees = !g_turnDegrees;  // the other unit, then
        if (i == 2) logf("tools: the game doesn't turn it as asked");
    }
    if (kind == CAR) cleanCar(*e);
    return true;
}
bool room(Kind k) {
    prune();
    if (count(k) + coming(k) < most(k)) return true;
    notify(tooMany(k).c_str());
    return false;
}
// A thing of a tool's: placed on what was clicked, stuck to it, and given its job by `then`.
void place(const char* name, uint64_t key, const Hit& h, float gap, bool loose, std::function<void(const Entity&)> then, bool seat = false, bool hangs = false, bool away = false, std::function<void(const Vector3&, const Vector3&, Vector3*, Axes*)> lies = nullptr) {  // seat: its back to you, and always upright: on the side of a thing it stands with its back against it. hangs: its top is what it is fixed by. away: the beam of a lamp goes where you look
    if (!h.any) return notify("Click on something first");
    if (h.e.valid() && !mayTie(h.e)) return notify(notThat(h.e).c_str());
    if (g_builds.size() >= 8) return notify("One moment, I'm still busy");
    if (!room(PROP)) return;
    const std::string n = name;
    const Entity on = h.e;
    const Vector3 spot = on.valid() ? into(on, h.at) : h.at, up = on.valid() ? axesOf(on).in(h.normal) : h.normal, front = g_view.dir * (seat || away ? -1.f : 1.f);
    g_builds.push_back([=] {
        const unsigned since = g_putAways;
        if (on.valid() && !exists(on)) return;
        auto where = [&](Vector3* at, Vector3* u) {
            *u = on.valid() ? axesOf(on).out(up) : up;
            *at = (on.valid() ? outOf(on, spot) : spot) + *u * gap;
        };
        Vector3 at, u;
        where(&at, &u);
        if (hangs) at = at + u * sizesOf(key).hi.z, u = u * -1.f;
        Entity e;
        const char* why = "";
        const bool side = seat && std::fabs(u.z) < .6f;
        Vector3 its = at;
        Axes way = standing(u, front);
        if (lies) lies(at, u, &its, &way);  // it says itself how it stands there
        if (!build(PROP, key, its, way, !hangs && !lies, &e, &why)) {
            logf("tools: %s: %s", n.c_str(), why);
            if (tooLate(since)) return;  // not a word about it in a cutscene or the story
            return notify(("The game wouldn't make the " + lower(n) + " here").c_str());
        }
        g_made.push_back({e, PROP, n, 0});
        if (lies && !on.valid()) lies(at, u, &its, &way), put(e, its, way);  // its size is sure now
        if (on.valid() && exists(on)) {  // it may have moved on meanwhile
            where(&at, &u);
            const Sizes s = sizesOf(key);
            const Axes ax = side ? standing(vec(0, 0, 1), u * -1.f) : standing(u, front);
            if (lies) lies(at, u, &its, &way), put(e, its, way);
            else if (hangs) put(e, at + u * s.hi.z, standing(u * -1.f, front));
            else put(e, side ? at - ax.f * (s.hi.y + .02f) - ax.u * ((s.lo.z + s.hi.z) * .5f) : at - ax.u * s.lo.z, ax);
        }
        if (loose) freeze(e, false);
        else if (on.valid() && exists(on)) {
            ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
            tie(weld(e, on), n.c_str(), false);
        } else freeze(e, true);
        then(e);
    });
}
template <typename Which> void removeLast(Which which, const char* none) {
    for (size_t i = g_made.size(); i-- > 0;)
        if (g_made[i].kind == PROP && exists(g_made[i].e) && which(g_made[i])) {
            removeIt(g_made[i].e, PROP);
            g_made.erase(g_made.begin() + i);
            return;
        }
    notify(none);
}
void removeLast(JobKind job, const char* none) {
    removeLast([&](const Thing& t) { const Device* d = device(t.e); return d && d->job == job; }, none);
}

// ---- Clicks ---------------------------------------------------------------------------------------------------------------------
struct Pick { bool any = false; Entity e; Vector3 spot, normal; } g_pick;
void chooseTool(int t) {
    g_tool = t;
    g_pick = Pick{};
}
void friendsButtons(const std::function<void(const Entity&)>& see);  // things.h
#include "gadgets.h"
#include "turret.h"
#include "tv.h"
#include "posing.h"
#include "spray.h"
#include "dupes.h"
constexpr uint32_t kRopeColors[] = {0x8A6A45FFu, 0x1C1C1CFFu, 0xEDEDEDFFu, 0xD03A30FFu, 0x3C86E0FFu, 0xE87CC0FFu};
void pair(const Hit& h) {  // the tools that want two clicks
    if (!h.any) return notify("Click on something first");
    if (h.e.valid() && !mayTie(h.e)) return notify(notThat(h.e).c_str());
    if (!g_pick.any) {
        const bool worldToo = g_tool == T_ROPE || g_tool == T_ELASTIC || g_tool == T_WINCH || g_tool == T_HYDRAULIC || g_tool == T_MUSCLE;
        if (!h.e.valid() && !worldToo) return notify("Start with a thing, not with the ground or a wall");
        g_pick = Pick{true, h.e, h.e.valid() ? into(h.e, h.at) : h.at, h.e.valid() ? axesOf(h.e).in(h.normal) : h.normal};
        return;
    }
    const Pick p = g_pick;
    g_pick = Pick{};
    if (p.e.valid() && !exists(p.e)) return notify("The first one is gone");
    if (p.e == h.e) return notify(h.e.valid() ? "That's the same thing twice" : "One of the two has to be a thing");
    if (g_tool == T_NOCOLLIDE && !h.e.valid()) return notify("That needs two things");
    Link l;
    l.a = p.e;
    l.la = p.spot;
    l.b = h.e;
    l.lb = h.e.valid() ? into(h.e, h.at) : h.at;
    Vector3 at1 = p.e.valid() ? outOf(p.e, p.spot) : p.spot, at2 = h.at;
    if (!l.a.valid()) {  // the world comes second
        std::swap(l.a, l.b);
        std::swap(l.la, l.lb);
        std::swap(at1, at2);
    }
    if (theirs(l.a)) {  // whose thing comes first has the work with it: that has to be you
        if (!l.b.valid() || theirs(l.b)) return notify("That's a friend's: tie it to a thing of your own");
        if (g_tool == T_AXIS || g_tool == T_MOTOR || g_tool == T_SLIDER) return notify("Click your own thing first, then your friend's");
        std::swap(l.a, l.b);
        std::swap(l.la, l.lb);
        std::swap(at1, at2);
    }
    const float far_ = size(at2 - at1);
    switch (g_tool) {
        case T_AXIS: case T_MOTOR: {
            const Vector3 n = unit(axesOf(l.a).out(p.normal));
            l.kind = L_AXIS;
            l.line = p.normal;
            l.lineB = l.b.valid() ? axesOf(l.b).in(n) : n;
            l.lb = l.b.valid() ? into(l.b, at1) : at1;  // it turns where it is now
            l.nohit = g_tool == T_MOTOR || yes(0);
            if (g_tool == T_MOTOR) l.plus = int(val(0)), l.minus = int(val(1)), l.speed = val(2), l.power = val(3), l.stays = yes(4);
            break;
        }
        case T_BALL:
            l.kind = L_BALL;
            l.nohit = yes(0);
            break;
        case T_ELASTIC:
            l.kind = L_ELASTIC;
            l.power = val(0);
            l.len = far_ * val(1) / 100;
            l.color = yes(2) ? 0xE0B040FFu : 0;
            break;
        case T_HYDRAULIC:
            l.kind = L_BAR;
            l.plus = int(val(0)), l.minus = int(val(1)), l.speed = val(2);
            l.len = far_;
            l.thick = 4;
            l.color = yes(3) ? 0xB8BEC6FFu : 0;
            break;
        case T_MUSCLE:
            l.kind = L_MUSCLE;
            l.plus = int(val(0)), l.reach = val(1), l.speed = val(2), l.on = yes(3);
            l.len = l.base = far_;
            l.thick = 4;
            l.color = yes(4) ? 0xC86464FFu : 0;
            break;
        case T_ROPE:
            l.kind = L_ROPE;
            l.len = far_ + val(0) + .05f;
            l.thick = val(1);
            l.color = kRopeColors[int(val(2)) % 6];
            break;
        case T_WINCH:
            l.kind = L_WINCH;
            l.plus = int(val(0)), l.minus = int(val(1)), l.speed = val(2);
            l.len = far_ + .05f;
            l.color = 0x55585EFFu;
            break;
        case T_SLIDER: {
            const Vector3 n = far_ > .05f ? (at2 - at1) * (1 / far_) : vec(0, 0, 1);
            l.kind = L_SLIDER;
            l.line = l.b.valid() ? axesOf(l.b).in(n) : n;
            l.way = l.b.valid() ? inside(axesOf(l.a), axesOf(l.b)) : axesOf(l.a);
            l.color = yes(0) ? 0x90949AFFu : 0;
            break;
        }
        case T_WELD: {
            if (!l.b.valid()) {
                freeze(rootOf(l.a), true);
                return notify("Stuck to the world: frozen. R with the Physics Weapon lets it go");
            }
            if (isPed(l.a) || isPed(l.b)) return notify("People can't be welded: try a rope or a ball socket");
            Entity a = l.a, b = l.b;
            if (yes(0)) l = weld(a, b, true);
            else {
                if (rootOf(a) == rootOf(b)) return notify("They're one already");
                const bool far__ = theirs(b);  // a friend's thing carries yours, never the other way round
                if (rootOf(a) != a && !far__) std::swap(a, b);  // what is stuck to something already carries the other one
                a = rootOf(a);
                if (theirs(a)) return notify("That hangs on a friend's thing already");
                if (!far__ && isCar(a) && !isCar(b) && rootOf(b) == b) std::swap(a, b);  // a car carries, it isn't carried
                freeze(a, false);
                l = weld(a, b);
            }
            break;
        }
        default:
            l.kind = L_NOHIT;
    }
    if (l.kind != L_NOHIT && l.kind != L_WELD)
        for (const Entity& e : {l.a, l.b})
            if (e.valid() && !has(g_frozen, e) && !isPed(e)) PHYSICS::ACTIVATE_PHYSICS(e);
    if (tie(l, g_tools[g_tool].name)) notify(g_tool == T_NOCOLLIDE ? "They pass through each other now" : "Tied");
}
void looseRemoved(const Entity& e);  // maploose.h
bool removeAt(const Entity& e) {
    looseRemoved(e);
    if (!removeIt(e, isCar(e) ? CAR : isPed(e) ? PERSON : PROP)) {
        notify("That one can't be removed now");
        return false;
    }
    g_made.erase(std::remove_if(g_made.begin(), g_made.end(), [&](const Thing& t) { return t.e == e; }), g_made.end());
    return true;
}
#include "teams.h"
ULONGLONG g_flashAt = 0;
Vector3 g_flash;
void skinClick(const Hit& h, bool left);  // skin.h
void skinsOver();
void toolGun(bool left, bool right) {
    if (!left && !right) return;
    const Hit h = aim(100.f);
    g_flash = h.at;
    g_flashAt = GetTickCount64();
    sounds::play(sounds::ZAP);
    if (g_tool == T_PULLEY) {
        if (left) return pulley(h);
        g_pick = Pick{};
        return;
    }
    const float v0 = val(0), v1 = val(1), v2 = val(2), v3 = val(3), v4 = val(4);
    const Entity on = h.e, root = on.valid() ? rootOf(on) : Entity{};
    auto thing = [&] {
        if (!h.any || !on.valid()) notify("Click on a thing first");
        else if (!mayTouch(on) || !mayTouch(root)) notify(notThat(theirs(root) ? root : on).c_str());
        else return true;
        return false;
    };
    switch (g_tool) {
        case T_AXIS: case T_BALL: case T_ELASTIC: case T_HYDRAULIC: case T_MOTOR: case T_MUSCLE: case T_ROPE: case T_SLIDER: case T_WELD: case T_WINCH:
            if (left) return pair(h);
            g_pick = Pick{};
            return;
        case T_NOCOLLIDE: {
            if (left) return pair(h);
            g_pick = Pick{};
            if (!thing()) return;
            int n = 0;
            for (size_t i = g_links.size(); i-- > 0;)
                if (g_links[i].kind == L_NOHIT && (g_links[i].a == on || g_links[i].b == on)) n += unlink(g_links[i].id);
            return notify(n ? "It bumps into things again" : "It bumps into everything already");
        }
        case T_UPRIGHT: {
            if (!thing()) return;
            for (size_t i = g_links.size(); i-- > 0;)
                if (g_links[i].kind == L_UPRIGHT && g_links[i].a == on) unlink(g_links[i].id);
            if (!left) return;
            Link l;
            l.kind = L_UPRIGHT;
            l.a = on;
            tie(l, "Keep Upright");
            return;
        }
        case T_BALLOON: {
            const char* const kinds[] = {"prop_am_balloon_display_01f", "prop_am_balloon_display_01c", "prop_am_balloon_display_01e", "prop_am_balloon_bunch_01a"};
            const Vector3 spot = on.valid() ? into(on, h.at) : h.at;
            return place("Balloon", modelKey(kinds[int(v2) % 4]), h, left ? .35f : .1f, true, [=](const Entity& e) {
                g_weights[e.a] = std::max(3.f, v0 * .1f);  // light, so that the string and not the weight decides
                Device d;
                d.e = e;
                d.job = J_BALLOON;
                d.s[0] = v0;
                g_devices.push_back(d);
                if (!left || (on.valid() && !exists(on))) return;
                Link l;
                l.kind = L_ROPE;
                l.a = e;
                l.la = vec(0, 0, sizesOf(keyOf(e)).lo.z + .02f);
                l.b = on;
                l.lb = spot;
                l.len = v1;
                l.thick = 1;
                l.color = 0xEDEDEDFFu;
                tie(l, "String", false);
            });
        }
        case T_COPY: return left ? pasteAt(h, yes(0)) : copyThis(h);
        case T_DUPE: return dupeTool(h, left);
        case T_DYNAMITE: {
            if (!left) {
                int n = 0;
                for (Device& d : g_devices)
                    if (d.job == J_DYNAMITE && !d.fuse) d.fuse = GetTickCount64() + ULONGLONG(d.s[0] * 1000) + ULONGLONG(120 * n++);
                if (!n) notify("There's no dynamite yet");
                return;
            }
            const bool again = yes(3);
            return place("Dynamite", modelKey("prop_am_tank_gas_03c"), h, 0, !on.valid(), [=](const Entity& e) {
                Device d;
                d.e = e;
                d.job = J_DYNAMITE;
                d.s[0] = v1;
                d.s[1] = v2;
                d.plus = int(v0);
                d.flag = again;
                g_devices.push_back(d);
            });
        }
        case T_HOVER: {
            if (!left) {
                for (Device& d : g_devices)
                    if (d.job == J_HOVER) d.flag = !d.flag;
                return notify("Hoverballs switched");
            }
            return place("Hoverball", modelKey("prop_am_beachball_01b"), h, on.valid() ? 0 : .8f, !on.valid(), [=](const Entity& e) {
                if (!on.valid()) g_weights[e.a] = 60;
                Device d;
                d.e = e;
                d.job = J_HOVER;
                d.s[0] = v2;
                d.s[1] = v3;
                d.s[2] = v4;
                d.plus = int(v0);
                d.minus = int(v1);
                d.flag = true;
                d.height = outOf(e, vec(0, 0, 0)).z;
                g_devices.push_back(d);
            });
        }
        case T_IGNITE:
            if (!h.any) return notify("Click on something first");
            if (!left) {
                if (on.valid()) FIRE::STOP_ENTITY_FIRE(on, TRUE, TRUE);
                return boom(3, h.at, 0);
            }
            if (on.valid() && !mayTouch(on)) return notify(notThat(on).c_str());
            return boom(2, h.at, 0);
        case T_LIGHT: {
            if (!left) return removeLast(J_LIGHT, "There's no light yet");
            const bool changes = yes(5);
            const int key = int(val(6));
            auto give = [=](Device& d) {
                d.job = J_LIGHT;
                d.s[0] = v0;
                d.s[1] = v1;
                d.s[2] = v2;
                d.s[3] = v3;
                d.s[4] = v4;
                d.s[5] = 1;  // the scale of s[3]
                d.plus = key;
                d.flag = changes;
            };
            if (Device* const is = device(on); is && is->job == J_LIGHT) return give(*is), notify("This light has these settings now");
            const LampLook& look = kLampLooks[int(val(7)) % kLampCount];
            return place("Light", modelKey(look.model), h, 0, false, [=](const Entity& e) {
                Device d;
                give(d);
                d.e = e;
                d.on = true;
                g_devices.push_back(d);
            }, false, look.hangs, size(look.to) > 0);
        }
        case T_MAGNET: {
            if (!left) return removeLast(J_MAGNET, "There's no magnet yet");
            return place("Magnet", modelKey("prop_am_clamp_wheel_01a"), h, 0, false, [=](const Entity& e) {
                Device d;
                d.e = e;
                d.job = J_MAGNET;
                d.s[0] = v1;
                d.s[1] = v2;
                d.plus = int(v0);
                d.flag = v3 > .5f;
                d.on = v4 > .5f;
                g_devices.push_back(d);
            });
        }
        case T_PHYS: {
            if (!thing()) return;
            const bool falls = !left || yes(1);
            if (left) g_weights[on.a] = v0;
            else g_weights.erase(on.a);
            ENTITY::SET_ENTITY_HAS_GRAVITY(on, falls);
            fall::floats(on, !falls);
            if (isCar(on)) VEHICLE::SET_VEHICLE_GRAVITY(on, falls);
            else if (isPed(on)) PED::SET_PED_GRAVITY(on, falls);
            else if (left) OBJECT::SET_OBJECT_PHYSICS_PARAMS(on, v0, -1, vec(-1, -1, -1), vec(-1, -1, -1), -1, -1, -1);
            if (!has(g_frozen, root) && !isPed(on)) PHYSICS::ACTIVATE_PHYSICS(on);
            return notify(!left ? "As it was" : falls ? "Its weight is set" : "It doesn't fall any more");
        }
        case T_REMOVER: {
            if (!thing()) return;
            if (left) return void(removeAt(on));
            int n = 0;
            for (const Entity& e : tiedTo(on))
                if (exists(e) && mayTouch(e)) n += removeAt(e);  // never a friend's
            char m[60];
            snprintf(m, sizeof m, "Removed %d thing%s", n, n == 1 ? "" : "s");
            return notify(m);
        }
        case T_REPAIR: {
            const Entity car = isCar(on) ? on : root;  // a thing stuck to it counts too
            if (!h.any || !car.valid() || !isCar(car)) return notify("Click on a vehicle first");
            if (!mayTouch(car) && !theirs(car)) return notify(notThat(car).c_str());
            if (ENTITY::IS_ENTITY_DEAD(car)) return notify("It's burnt out: too far gone to repair");
            repair(car, left);
            boom(4, ENTITY::GET_ENTITY_COORDS(car, FALSE), left ? 1.f : 0.f);
            return notify(left ? "Good as new" : "All clean");
        }
        case T_GIVE: return giveClick(h, left);
        case T_TEAM: return teamClick(h, left, FRIENDLY + int(v0) % 3, yes(1));
        case T_RESIZE: return;  // held, not clicked: resize.h
        case T_SEAT: {
            if (!left) return removeLast([](const Thing& t) { return t.name == "Seat"; }, "There's no seat yet");
            return place("Seat", kSeatKinds[int(v0) % 5], h, 0, !on.valid(), [](const Entity&) {}, true);
        }
        case T_BUTTON: {
            if (!left) return removeLast(J_BUTTON, "There's no button yet");
            return place("Button", kButtons[int(v2) % 3], h, 0, false, [=](const Entity& e) {
                Device d;
                d.e = e;
                d.job = J_BUTTON;
                d.plus = int(v0);
                d.flag = v1 > .5f;
                g_devices.push_back(d);
            });
        }
        case T_EMITTER: {
            if (!left) return removeLast(J_EMITTER, "There's no emitter yet");
            return place("Emitter", kEmitter, h, 0, false, [=](const Entity& e) {
                Device d;
                d.e = e;
                d.job = J_EMITTER;
                d.s[0] = v1;
                d.s[1] = v2;
                d.s[2] = v3;
                d.plus = int(v0);
                d.on = v4 > .5f;
                g_devices.push_back(d);
            });
        }
        case T_TRAIL: {
            if (!thing()) return;
            Device* const had = device(on);
            if (!left) {
                if (!had || had->job != J_TRAIL) return notify("It has no trail");
                g_devices.erase(g_devices.begin() + (had - g_devices.data()));
                return;
            }
            if (isPed(on)) return notify("Only things and vehicles can have a trail");
            if (had && had->job != J_TRAIL) return notify("That one has a job already: click another part of it");
            Device d;
            d.e = on;
            d.job = J_TRAIL;
            d.s[0] = v0, d.s[1] = v1, d.s[2] = v2, d.s[3] = v3, d.s[4] = v4;
            if (had) *had = d;
            else g_devices.push_back(d);
            return notify("It leaves a trail when it moves");
        }
        case T_CAMERA: {
            if (!left) return removeLast(J_CAMERA, "There's no camera yet");
            if (g_builds.size() >= 8) return notify("One moment, I'm still busy");
            if (!room(PROP)) return;
            const Vector3 at = g_view.from + g_view.dir * .4f, side = unit(g_view.right);
            const Axes ax = {side, g_view.dir, cross(side, g_view.dir)};
            return g_builds.push_back([=] {
                const unsigned since = g_putAways;
                Entity e;
                const char* why = "";
                if (!build(PROP, kCamera, at, ax, false, &e, &why)) return logf("tools: Camera: %s", why), tooLate(since) ? void() : notify("The game wouldn't make the camera here");
                g_made.push_back({e, PROP, "Camera", 0});
                freeze(e, true);
                Device d;
                d.e = e;
                d.job = J_CAMERA;
                d.plus = int(v0);
                d.s[0] = v1;
                d.was = true;
                g_devices.push_back(d);
                notify(("It sees what you saw. " + keyCalled(int(v0)) + " looks through it").c_str());
            });
        }
        case T_THRUSTER: {
            if (!left) return removeLast(J_THRUSTER, "There's no thruster yet");
            const char* const looks[] = {"prop_am_extinguisher_04a", "prop_am_ld_firework_rocket_01a", "prop_am_tank_gas_03d"};
            return place("Thruster", modelKey(looks[int(v4) % 3]), h, 0, !on.valid(), [=](const Entity& e) {
                Device d;
                d.e = e;
                d.job = J_THRUSTER;
                d.s[0] = v2;
                d.plus = int(v0);
                d.minus = int(v1);
                d.stays = v3 > .5f;
                g_devices.push_back(d);
            });
        }
        case T_TURRET: {
            if (!left) return removeLast(J_TURRET, "There's no turret yet");
            Device d;
            d.job = J_TURRET;
            d.plus = int(v0);
            d.s[0] = v1, d.s[1] = v2, d.s[2] = v3, d.s[3] = val(4), d.s[4] = yes(5), d.s[5] = val(7);
            d.stays = yes(6);
            if (Device* const had = on.valid() ? device(on) : nullptr) if (had->job == J_TURRET && mine(on)) {
                const float looks = had->s[5];  // the one that stands there stays the one it is
                d.e = on, *had = d, had->s[5] = looks;
                return notify("It has these settings now");
            }
            const GunLook& look = lookOf(d);
            const uint64_t key = modelKey(look.model);
            const Vector3 front = g_view.dir;
            return place("Turret", key, h, 0, false, [=](const Entity& e) {
                Device its = d;
                its.e = e;
                its.was = true;
                g_devices.push_back(its);
            }, false, false, false, [=, &look](const Vector3& at, const Vector3& u, Vector3* where, Axes* ax) { turretStands(look, sizesOf(key), at, u, front, where, ax); });
        }
        case T_WHEEL: {
            if (!left) return removeLast([](const Thing& t) { return t.name == "Wheel"; }, "There's no wheel yet");
            if (!thing()) return;
            const char* const kinds[] = {"prop_am_donk_tyre_01a", "prop_am_motorbike_tyre_front_01a", "prop_am_gym_tyre_01a"};
            const uint64_t key = modelKey(kinds[int(v4) % 3]);
            const Vector3 front = g_view.dir;
            return place("Wheel", key, h, .04f, true, [=](const Entity& e) {
                if (!exists(on)) return;
                const Sizes s = sizesOf(keyOf(e));
                Link l;
                l.kind = L_AXIS;
                l.a = e;
                l.la = (s.lo + s.hi) * .5f;
                l.b = on;
                l.lb = into(on, outOf(e, l.la));
                l.line = axleOf(s);  // wheels.h
                l.lineB = axesOf(on).in(axesOf(e).out(l.line));
                l.nohit = l.wheel = true;
                l.plus = int(v0), l.minus = int(v1), l.speed = v2, l.power = v3;
                const Vector3 axle = axesOf(e).out(l.line);
                const std::vector<Entity> all = tiedTo(on);
                for (const Link& o : g_links) {  // the same way round as the wheel that is on it already
                    if (!o.wheel || !has(all, o.b) || !exists(o.b)) continue;
                    const float d = dot(axesOf(o.b).out(o.lineB), axle) * o.flip;
                    if (std::fabs(d) < .5f) continue;
                    l.flip = d < 0 ? -1.f : 1.f;
                    break;
                }
                tie(l, "Wheel", false);
            }, false, false, false, [=](const Vector3& at, const Vector3& u, Vector3* where, Axes* ax) { wheelStands(sizesOf(key), at, u, front, where, ax); });
        }
        case T_STATUE: return statue(h, left);
        case T_POSER: return poser(h, left);
        case T_EYES: return eyes(h, left);
        case T_SPRAY: return spray(h, left);
        case T_SKIN: return skinClick(h, left);
        case T_COLOUR: {
            if (!thing()) return;
            if (!isCar(on) && !isPed(on)) OBJECT::SET_OBJECT_TINT_INDEX(on, left ? int(v0) : 0);
            const int seen = left ? int(255 * (1 - v1 / 100)) : 255;
            if (seen >= 255) ENTITY::RESET_ENTITY_ALPHA(on);
            else ENTITY::SET_ENTITY_ALPHA(on, seen, FALSE);
            return;
        }
    }
}

// ---- Every frame ----------------------------------------------------------------------------------------------------------------
void toolsTick(ULONGLONG t) {
    g_devices.erase(std::remove_if(g_devices.begin(), g_devices.end(), [](const Device& d) { return !exists(d.e); }), g_devices.end());
    pruneLinks();
    throughTick(t);
    cityTick(t);
    g_balloonLifts.clear();
    buttonKeys(t);
    posingTick(t);
    g_turretShots = 0, g_turretAimed = false;
    for (Device& d : g_devices) doJob(d, t);
    lampsTick(t);
    bitsTick(t);
    cameraTick();
    for (auto i = g_trails.begin(); i != g_trails.end();) i = t - i->second.seen > 3000 ? g_trails.erase(i) : std::next(i);
    for (Link& l : g_links) {
        if (!exists(l.a) || (l.b.valid() && !exists(l.b))) continue;  // just gone off
        wantOf(l, t);
        drawLink(l);
    }
    rocketsTick(t);  // ropes and bars first: they share one end of strokes
    seatDrive();
    joints();
    holdStrings();
    moveBodies();
    teamsTick(t);
    thinkTick(t);
    teamMarks();
    dupesTick(t);
    if (g_flashAt && t - g_flashAt < 180) {
        shineAt(g_flash, .8f, 1 - float(t - g_flashAt) / 180);
        const Vector3 p[2] = {muzzle(), g_flash};
        stroke(p, 2, .0025f, gunColour(TOOL_GUN));
    }
    if (!g_pick.any || g_gun != TOOL_GUN) return;
    if (g_pick.e.valid() && !exists(g_pick.e)) g_pick = Pick{};
    else {
        const Vector3 p[2] = {g_pick.e.valid() ? outOf(g_pick.e, g_pick.spot) : g_pick.spot, aim(100.f).at};
        stroke(p, 2, .002f, 0x7FC0FFFFu);
        shineAt(p[0], .35f, .8f);
    }
}
void standInOver();  // standin.h
void toolsLeaving() {
    lampsOver();
    skinsOver();
    dupesOver();
    gadgetsOver();
    setsOver();
    teamsLeaving();
    cityOver();
    g_links.clear();
    g_devices.clear();
    g_frozen.clear();
    g_posed.clear();
    g_marks.clear();
    g_weights.clear();
    g_builds.clear();
    g_bodies.clear();
    g_pick = Pick{};
    g_held = Held{};
    standInOver();
}
