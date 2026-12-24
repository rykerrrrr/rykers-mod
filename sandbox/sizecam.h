// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The camera follows your size: bigger than normal it moves out and up, smaller it comes closer, so you fill the same part of the picture. Included by menu.h
// after resize.h, inside its namespace.
//
// The game's own camera is read each frame and one of ours is put further out on the line from you through it, looking the same way. The game's keeps running
// underneath and goes on doing the mouse, the stick, its zoom when you aim, its walls and which way you walk. Read from the program:
// GET_GAMEPLAY_CAM_COORD and _FOV give what the game's own camera has right now, also under a script camera (0x5073C10, +0x1B0, +0x1D0), and the function that
// says whose view steers you (0x53AAF60, used in 84 places) takes the game's own camera, or a script's only if that one carries a mark. Both look the same way
// here, so it makes no difference. Whether the game keeps turning and moving its camera while ours is shown is not read but watched: if it stands still, ours goes.
//
// At normal size there is no camera of ours at all: it starts and ends exactly where the game's is, so nobody sees it come or go.
constexpr float kPicture = .6f;       // over your middle at normal size: what the picture keeps at its place
constexpr float kCamSmooth = .16f;  // seconds
struct SizeCam {
    int cam = 0;
    float out = 1, up = 1, free = 1;  // times the game's distance, times the height, how much of the way is free of walls
    float room = 1;                   // how much of the way up from your middle to where it starts is under the ceiling
    float usual = 0, len = 0;         // tiny beside a wall: how far away the game's camera is when nothing is in its way
    float met = 0, meets = 0;         // a game's gun up: one over how far away what it points at is, and how much we turn there
    Vector3 off, put[6], turn;        // off: the game's camera from your middle. put: where it was put, the last frames: the game shows it later
    float fov = 50;
    bool matched = false, turned = false;  // shown at all, and the game's own has turned under it
    int not_ = 0;
    ULONGLONG since = 0, seen = 0;
    Vector3 you, his;                 // where you and the game's camera were when that one last moved
    float yaw = 0, pushed = 0, lost = 0;
} g_sc;
ULONGLONG g_scWait = 0;  // another camera had the picture: not before this
int g_scFails = 0;       // 3: not in this game
bool sizeCamOn() { return g_sc.cam > 0; }
bool gameCam() { return sizeCamOn() || viewOurs() || CAM::IS_GAMEPLAY_CAM_RENDERING(); }  // you see the game as you play it, so no cutscene
bool sizeEye(Vector3* at, Vector3* turn) {
    if (sizeCamOn()) *at = g_sc.put[0], *turn = g_sc.turn;
    return sizeCamOn();
}
void shownEye(Vector3* at, Vector3* turn) {  // what you look through, whoever's camera it is. Everything that aims or draws asks here
    if (photoEye(at, turn) || ballEye(at, turn) || sizeEye(at, turn)) return;
    *at = CAM::GET_GAMEPLAY_CAM_COORD(), *turn = CAM::GET_GAMEPLAY_CAM_ROT(2);
}
float sizeShown() {  // yours, as the game shows it
    static float last = 1;
    const Sized* const s = sized(me());
    if (!s) return last = 1;
    if (s->is > 0) last = s->is;  // limp: the one before
    return last;
}
float reach() { return std::max(1.f, sizeShown()); }  // times what the hands and tools reach at normal size
void sizeCamOver(const char* why) {
    if (!sizeCamOn()) return;
    const int cam = g_sc.cam;
    g_sc = SizeCam{};
    SetEnvironmentVariableA("RYKERS_SANDBOX_CAMERA", nullptr);
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, TRUE);
    logf("size camera: over (%s)", why);
}
void sizeCamLeaving() {  // found out anew the next time in sandbox
    sizeCamOver("sandbox ends");
    g_scFails = 0, g_scWait = 0;
}
bool onMe(const Entity& e) { return e == me() || (ENTITY::IS_ENTITY_ATTACHED(e) && ENTITY::GET_ENTITY_ATTACHED_TO(e) == Entity(me())); }  // the ray leaves only one thing out: it can meet you and your gun again
float camFree(const Vector3& from, const Vector3& to, bool camera) {  // how much of the way is free, 0 to 1. camera: people, vehicles and small things don't stop it
    const float whole = size(to - from);
    if (!(whole > .01f)) return 1;
    const Vector3 way = (to - from) * (1 / whole);
    Vector3 a = from, wall, up;
    Entity skip = me();
    const bool map = mapHere();  // a mounted map's own walls: the game's ray doesn't know them, only the hidden floor round your feet
    const float most = map && mapAim(from, to, &wall, &up) ? within(size(wall - from) / whole, 0, 1) : 1;
    float at = most;
    for (int tries = 0; tries < (map ? 16 : 8); ++tries) {
        alignas(16) uint64_t hit[2] = {}, ent[2] = {};
        alignas(16) float end[4] = {}, normal[4] = {};
        const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(a, to, -1, skip, 7);
        const int st = vh::invoke<int>(0xAEF704E212175383ull, test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);  // GET_SHAPE_TEST_RESULT
        if (st != 2 || !(hit[0] & 0xFF) || !std::isfinite(end[0] + end[1] + end[2])) return most;
        const Vector3 p = vec(end[0], end[1], end[2]);
        at = std::min(most, within(size(p - from) / whole, 0, 1));
        if (at >= most) return most;
        Entity e; memcpy(&e, ent, sizeof ent);
        if (!exists(e)) return at;
        if (!onMe(e) && !(map && aimThrough(e))) {
            if (!camera || floorSlab(e) || placePiece(e)) return at;
            if (!isPed(e) && !(e == g_held.e)) {  // small: next to you, as big as you are
                const Sizes s = sizesOf(keyOf(e));
                if (isCar(e) ? g_sc.up < .7f : size(s.hi - s.lo) > 3 * g_sc.up) return at;
            }
        }
        skip = e;
        a = p + way * .03f;
        if (size(a - from) >= whole) return most;
    }
    return map ? most : at;  // many slabs of the hidden floor behind each other: the map itself has the last word
}
float eyeFree(const Vector3& from, const Vector3& to) {  // the same for the eye: a trunk or a post in between doesn't pull it in, only what is wider than that
    const float at = camFree(from, to, true);
    if (at > .9f || g_sc.out < 1.15f) return at;
    const Vector3 side = vec(std::cos(g_sc.turn.z), std::sin(g_sc.turn.z), 0) * .6f;
    const float left = camFree(from - side, to - side, true);
    return left > at ? std::max(at, std::min(left, camFree(from + side, to + side, true))) : at;
}
const char* noSizeCam(bool on, bool loading) {  // why the picture is the game's own now; null: ours may have it
    const Ped p = me();
    if (!on) return "sandbox ends";
    if (loading || !exists(p) || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return "a load";
    if (counts::holds()) return "autosave";
    if (g_scFails > 2) return "it doesn't work in this game";
    if (g_tools[T_RESIZE].set[1].v < .5f) return "switched off";
    if (photoOn() || rolling() || g_lens) return "another camera of ours";
    if (ENTITY::IS_ENTITY_DEAD(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) return "dead";
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) return "a vehicle";
    if (CAM::IS_FIRST_PERSON_CAMERA_ACTIVE(TRUE, FALSE, FALSE) || CAM::IS_FIRST_PERSON_AIM_CAM_ACTIVE()) return "first person";
    return CAM::IS_CINEMATIC_CAM_RENDERING() ? "the cinematic camera" : nullptr;
}
bool sizeCamHas() { return sizeCamOn() || (std::fabs(sizeShown() - 1) >= .01f && !noSizeCam(true, false)); }  // the picture is its own, or will be: the effects' camera makes way
bool sizeCamStuck(const Vector3& you, const Vector3& his, float yaw, float step) {  // the game's camera stands still though you went away: ours would, too
    static bool told = false;
    SizeCam& c = g_sc;
    if (size(his - c.his) > .02f) c.his = his, c.you = you, c.lost = 0;
    else if (size(you - c.you) > 2) c.lost += step;  // not at once: you may have been put somewhere else
    if (std::fabs(std::remainder(yaw - c.yaw, 6.2831853f)) > .002f) c.yaw = yaw, c.pushed = 0, c.turned = true;
    else if ((!told || !c.turned) && !g_open && g_inputMode != INPUT_TURN && gameInFront() && std::fabs(PAD::GET_CONTROL_NORMAL(0, Hash(joaat("INPUT_LOOK_LR")))) > .3f) c.pushed += step;
    if (c.pushed > 3 && !c.turned) return true;  // never once since ours came: you couldn't look round at all
    if (c.pushed > 3) told = true, c.pushed = 0, logf("size camera: the view doesn't turn though the mouse or stick does (a wheel or a phone open?)");  // it did before: only written down
    return c.lost > 1;
}
void sizeCamTick(bool on, bool loading, ULONGLONG t, float step) {  // each frame, before anything asks where you look
    SizeCam& c = g_sc;
    if (const char* const why = noSizeCam(on, loading)) return sizeCamOver(why);
    const float big = sizeShown(), far_ = within(g_tools[T_RESIZE].set[2].v / 100, .5f, 2), out = big > 1 ? 1 + (big - 1) * far_ : 1 / (1 + (1 / big - 1) * far_);
    step = within(std::isfinite(step) && step > 0 ? step : 1.f / 60, .001f, .05f);
    const Vector3 you = ENTITY::GET_ENTITY_COORDS(me(), FALSE), his = CAM::GET_GAMEPLAY_CAM_COORD(), r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    if (!sizeCamOn()) {
        const bool his_ = CAM::IS_GAMEPLAY_CAM_RENDERING() != FALSE;
        if (!his_) g_scWait = t + 300;  // a cutscene, or somebody else's
        if (std::fabs(big - 1) < .01f || !his_ || t < g_scWait || !finite(you) || !finite(his) || !finite(r) || size(his - you) > 25) return;
        const int cam = CAM::CREATE_CAMERA(Hash(joaat("DEFAULT_SCRIPTED_CAMERA")), FALSE);
        if (cam <= 0) { g_scWait = t + 5000, ++g_scFails; return; }
        c = SizeCam{};
        c.cam = cam;
        c.off = his - you;
        c.turn = r;
        for (Vector3& p : c.put) p = his;
        if (const float f = CAM::GET_FINAL_RENDERED_CAM_FOV(); std::isfinite(f) && f > 5 && f < 130) c.fov = f;
        c.since = c.seen = t;
        c.you = you, c.his = his, c.yaw = r.z;
        logf("size camera: on at %.2fx, the game's is %.2f m from you", big, size(c.off));
    } else {
        const Vector3 seen = CAM::GET_FINAL_RENDERED_CAM_COORD();
        bool ours = false;
        for (const Vector3& p : c.put) ours = ours || size(seen - p) < .3f;
        if (ours) c.matched = true, c.not_ = 0, c.seen = t;
        else if (c.matched ? ++c.not_ > 1 : t - c.seen > 800) {  // a cutscene or the game's own: it has it at once
            if (!c.matched) ++g_scFails;
            g_scWait = t + (c.matched ? 400 : 5000);
            return sizeCamOver(c.matched ? "another camera has the picture" : "it isn't shown");
        }
        if (finite(you) && finite(his) && finite(r)) {
            if (sizeCamStuck(you, his, r.z, step)) return g_scFails = 3, sizeCamOver("the game's camera stands still under it");
            if (size(his - you) < 25) c.off = his - you;  // you were just put somewhere else: as it was until the game's camera is there
            c.turn = r;
        }
    }
    const float soft = 1 - std::exp(-step / kCamSmooth);
    c.out *= std::pow(out / c.out, soft);
    c.up *= std::pow(big / c.up, soft);
    const float same_ = big == 1 ? .003f : .011f;  // .011: one that is next to normal wouldn't get a camera either
    if (std::fabs(big - 1) < .01f && std::fabs(c.out - 1) < same_ && std::fabs(c.up - 1) < same_) return sizeCamOver("normal size");
    if (finite(you)) {
        const Vector3 chest = vec(0, 0, kPicture);
        const float lift = kPicture * c.up, head = .25f * c.up;
        float room = 1;
        if (c.up > 1) {  // a ceiling lower than that: it starts under it, or the picture would be from inside the floor above
            const float is = within((camFree(you, you + vec(0, 0, lift + head), true) * (lift + head) - head) / lift, 0, 1);
            room = 1 - (1 - is) * within((c.up - 1) / .15f, 0, 1);
        }
        c.room += (room - c.room) * (1 - std::exp(-step / (room < c.room ? .05f : .25f)));
        const Vector3 from = you + chest * (c.up * c.room);
        Vector3 to = c.off - chest;
        if (const float len = size(to); out < 1 && len > .01f) {  // a wall that holds the game's camera back is far away for somebody tiny
            const bool held = camFree(you + chest, you + chest + to * (1 + .35f / len), true) < 1;
            if (!held) c.usual = len;
            const float want = held ? std::max(len, c.usual) : len;
            c.len = c.len > 0 ? c.len + (want - c.len) * soft : want;
            to = to * (1 + (c.len / len - 1) * within((1 - c.out) / .15f, 0, 1));
        } else c.len = 0;
        to = to * c.out;
        const float whole = size(to), gap = .2f * within(c.out, .3f, 3);  // so the wall isn't cut open
        const float met = whole > .01f ? eyeFree(from, from + to * (1 + gap / whole)) * (whole + gap) : 0;  // metres
        const float most = whole > .01f ? within(std::max(met - gap, met * .5f) / whole, .01f, 1) : 1;            // right beside a wall: half way to it, never through it
        const float wall = 1 - (1 - most) * within(std::fabs(c.out - 1) / .15f, 0, 1);  // next to normal the game's own camera has seen to walls already
        c.free = wall < c.free ? wall : c.free + (wall - c.free) * (1 - std::exp(-step / .25f));
        for (int i = 5; i > 0; --i) c.put[i] = c.put[i - 1];
        c.put[0] = from + to * c.free;
        // A game's gun shoots along the game's camera, and ours is beside that line: ours looks at the spot that one meets, so the middle of the picture is where it hits
        const bool aims = g_gun == NO_GUN && CAM::IS_AIM_CAM_ACTIVE();
        c.meets += ((aims ? 1.f : 0.f) - c.meets) * (1 - std::exp(-step / .1f));
        if (c.meets > .01f) {
            const Vector3 f = vec(-std::sin(c.turn.z) * std::cos(c.turn.x), std::cos(c.turn.z) * std::cos(c.turn.x), std::sin(c.turn.x)), start = you + c.off + f * std::max(0.f, dot(c.off * -1, f));
            const float m = 1 / std::max(1.f, 300 * camFree(start, start + f * 300, false));
            c.met = c.met > 0 ? c.met + (m - c.met) * (1 - std::exp(-step / .08f)) : m;
            const Vector3 way = start + f * (1 / c.met) - c.put[0];
            if (dot(way, f) > 1.5f * reach()) {
                const Vector3 d = unit(f + (unit(way) - f) * c.meets);
                c.turn.x = std::asin(within(d.z, -1, 1)), c.turn.z = std::atan2(-d.x, d.y);
            }
        } else c.met = 0;
        if (aims) drawRect(.5f - .0012f / g_wide, .5f - .0012f, .0024f / g_wide, .0024f, 0xFFFFFFE0u);
    }
    if (const float f = CAM::GET_GAMEPLAY_CAM_FOV(); std::isfinite(f) && f > 5 && f < 130) c.fov = f;
    CAM::SET_CAM_COORD(c.cam, c.put[0], TRUE);
    CAM::SET_CAM_ROT(c.cam, c.turn, 2, TRUE);
    CAM::SET_CAM_FOV(c.cam, c.fov);
    if (c.since == t) {
        CAM::SET_CAM_ACTIVE(c.cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        SetEnvironmentVariableA("RYKERS_SANDBOX_CAMERA", "1");  // for RykersOutfits.asi: this is no cutscene
    }
}
