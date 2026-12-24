// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Photo mode: O lets the camera fly off while you stay where you are, for pictures of the suits. Included by hands.h after emotes.h, inside menu.h's namespace.
//
// A camera of the game's own, as the tool Camera uses: W A S D, Space and Ctrl fly it up to 60 m away, the mouse turns it, the wheel zooms, Z and C tilt it.
// N still opens the emotes and Q the spawn menu (time, weather, things to put down). Only keys the DLL already keeps from the game are used (INPUT_TURN and
// INPUT_FLY), so SandboxInput.dll stays as it is. The picture itself is the player's own screenshot key. The game's own signs can't be hidden: no known
// native does it. Whatever ends it (O, a load, a cutscene, falling over, being hurt, leaving sandbox) goes through endPhoto, which puts everything back.
constexpr uint64_t kPhoto0 = 600, kPhotoAsk = 601;  // keys in the tab OPTIONS
constexpr float kPhotoFar = 60, kPhotoFov = 50;
enum Frame { NO_FRAME, THIRDS, CINEMA, TALL, SQUARE, kFrames };
struct Photo {
    int cam = 0;
    Ped who;
    Vector3 at, speed;
    float yaw = 0, pitch = 0, roll = 0, fov = kPhotoFov, want = kPhotoFov;
    bool bare = false, slow = false, ready = false;
    int frame = NO_FRAME, emote = 0, health = 0;  // emote: what you did before
    ULONGLONG since = 0, seen = 0;
} g_photo;
bool g_photoAsk = false;                           // tell friends to pose, too
uint32_t g_poseHeard[net::kSlots] = {};
bool photoOn() { return g_photo.cam > 0; }
bool photoBare() { return photoOn() && g_photo.bare; }
bool photoSlow() { return photoOn() && g_photo.slow; }
bool photoEye(Vector3* at, Vector3* turn) {        // what counts as where you look meanwhile
    if (photoOn()) *at = g_photo.at, *turn = vec(g_photo.pitch, g_photo.roll, g_photo.yaw);
    return photoOn();
}
void addPhoto() {
    put(OPTIONS, "Photo Mode", "Photo Mode (O)", kPhoto0);
    if constexpr (kCoop) put(OPTIONS, "Photo Mode", "Ask Friends To Pose", kPhotoAsk);  // edition.h
}
void slowTime(bool on) {
    if (on == g_photo.slow) return;
    g_photo.slow = on;
    if (!on) MISC::SET_TIME_SCALE(1.f);
}
void endPhoto(const char* why) {
    if (!photoOn()) return;
    slowTime(false);
    const Photo was = g_photo;
    g_photo = Photo{};
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(was.cam, TRUE);
    if (g_emote.which != was.emote) stopEmote();
    logf("photo: over (%s)", why);
}
void askToPose() {  // three times: a packet may get lost
    static uint32_t id = uint32_t(GetTickCount64());
    if (!together()) return;
    net::Out o;
    o.put(++id);
    for (int i = 0; i < 3; ++i) say(S_POSE, o);
}
bool hearPose(int from, net::In in) {
    const uint32_t id = in.get<uint32_t>();
    if (!in.ok) return false;
    if (id == g_poseHeard[from]) return true;
    g_poseHeard[from] = id;
    static ULONGLONG next = 0;
    if (const ULONGLONG t = GetTickCount64(); t >= next) {
        next = t + 10000;
        const std::string& n = g_net.peers[from].card.name;
        notify(((n.empty() ? "Player " + std::to_string(from + 1) : n) + " is taking a picture: strike a pose! N opens the emotes").c_str());
    }
    return true;
}
void applyPhoto() {
    const Photo& p = g_photo;
    CAM::SET_CAM_COORD(p.cam, p.at, TRUE);
    CAM::SET_CAM_ROT(p.cam, vec(p.pitch, p.roll, p.yaw), 2, TRUE);
    CAM::SET_CAM_FOV(p.cam, p.fov);
}
const char* noPhoto(const Ped& p) {
    if (g_flying) return "Land first, with V";
    if (PED::IS_PED_DEAD_OR_DYING(p, TRUE) || PED::IS_PED_RAGDOLL(p) || PED::IS_PED_FALLING(p)) return "Not right now";
    return PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) && size(speedOf(PED::GET_VEHICLE_PED_IS_USING(p, FALSE))) > 1.5f ? "Stop first, then take the picture" : nullptr;
}
void startPhoto(ULONGLONG t) {
    const Ped p = me();
    if (photoOn()) return;
    if (!g_input.moved) return notify("Photo Mode needs one full restart: close the game and start it again");
    if (const char* const why = noPhoto(p)) return notify(why);
    takeGun(NO_GUN);
    lookAway();  // gadgets.h: the camera somebody put down
    Vector3 c, r;
    shownEye(&c, &r);
    const float fov = CAM::GET_FINAL_RENDERED_CAM_FOV();
    if (!finite(c) || !finite(r)) return;
    const int cam = CAM::CREATE_CAMERA(Hash(joaat("DEFAULT_SCRIPTED_CAMERA")), FALSE);
    if (cam <= 0) return notify("The game wouldn't make that camera");
    sizeCamOver("photo mode");
    g_photo = Photo{};
    Photo& n = g_photo;
    n.cam = cam;
    n.who = p;
    n.at = c;
    n.speed = vec(0, 0, 0);
    n.pitch = within(r.x, -1.5f, 1.5f);
    n.yaw = r.z;
    if (std::isfinite(fov) && fov > 15 && fov < 90) n.fov = n.want = fov;
    n.emote = g_emote.which;
    n.health = ENTITY::GET_ENTITY_HEALTH(p);
    n.since = n.seen = t;
    CAM::SET_CAM_ACTIVE(cam, TRUE);
    applyPhoto();
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    float x, y;
    g_input.moved(&x, &y);
    logf("photo: on, fov %.0f", fov);
    if (g_photoAsk) askToPose();
}
bool photoClick(uint64_t key) {  // in the spawn menu. true: it was one of these
    if (key == kPhotoAsk) {
        g_photoAsk = !g_photoAsk;
        if (g_photoAsk && photoOn()) askToPose();
        return true;
    }
    if (key != kPhoto0) return false;
    close();
    photoOn() ? endPhoto("menu") : startPhoto(GetTickCount64());
    return true;
}
bool photoTickBox(const Item& i, const Box& b, bool hot) {  // draws its own line with a check box
    if (g_tab != OPTIONS || i.key != kPhotoAsk) return false;
    textMid(i.name + (g_photoAsk ? ": On" : ": Off"), b.x + .008f, b, kText1, g_photoAsk ? kText : onHot(kDim, hot), 0, b.w - .018f - toggleWide());
    toggle(b.x + b.w - .006f, b, g_photoAsk);
    return true;
}
void flyPhoto(bool live, float step) {  // live: the keys are the camera's
    Photo& p = g_photo;
    float x = 0, y = 0;
    if (live) g_input.moved(&x, &y);
    const float fine = .0022f * p.fov / kPhotoFov;
    p.yaw = std::remainder(p.yaw - x * fine, 6.2831853f);
    p.pitch = within(p.pitch - y * fine, -1.5f, 1.5f);
    auto down = [&](int vk) { return float(live && GetAsyncKeyState(vk) < 0); };
    p.roll = within(p.roll + (down('C') - down('Z')) * .8f * step, -1.5708f, 1.5708f);
    p.fov += (p.want - p.fov) * std::min(1.f, step * 10);
    const Vector3 ahead = vec(-std::sin(p.yaw) * std::cos(p.pitch), std::cos(p.yaw) * std::cos(p.pitch), std::sin(p.pitch)), right = vec(std::cos(p.yaw), std::sin(p.yaw), 0);
    Vector3 way = ahead * (down('W') - down('S')) + right * (down('D') - down('A')) + vec(0, 0, down(VK_SPACE) - down(VK_CONTROL));
    if (size(way) > 1) way = unit(way);
    const float fast = down(VK_SHIFT) ? 18.f : down(VK_MENU) ? 1.f : 5.f;
    p.speed = p.speed + (way * fast - p.speed) * std::min(1.f, step * 8);
    if (size(p.speed) < .01f) p.speed = vec(0, 0, 0);
    p.at = p.at + p.speed * step;
    const Vector3 you = ENTITY::GET_ENTITY_COORDS(p.who, FALSE), off = p.at - you;
    if (finite(you) && size(off) > kPhotoFar) p.at = you + unit(off) * kPhotoFar;
    alignas(16) float z[4] = {}, n[4] = {};  // not into the ground
    if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(p.at + vec(0, 0, 1), reinterpret_cast<Any>(z), reinterpret_cast<Any>(n)) && std::isfinite(z[0]) && z[0] > p.at.z - .2f && z[0] < p.at.z + 1.2f) p.at.z = z[0] + .2f;
}
void drawFrame() {
    constexpr uint32_t black = 0x000000FFu, line = 0xFFFFFF70u;
    auto sides = [&](float wide) {  // black but for a middle this wide for its height
        const float w = (1 - wide / g_wide) / 2, h = (1 - g_wide / wide) / 2;
        if (w > 0) drawRect(0, 0, w, 1, black), drawRect(1 - w, 0, w, 1, black);
        if (h > 0) drawRect(0, 0, 1, h, black), drawRect(0, 1 - h, 1, h, black);
    };
    switch (g_photo.frame) {
        case THIRDS:
            if (g_photo.bare) return;  // only for lining things up
            for (const float f : {1 / 3.f, 2 / 3.f}) drawRect(f - .0005f, 0, .001f, 1, line), drawRect(0, f - .0005f * g_wide, 1, .001f * g_wide, line);
            return;
        case CINEMA: return sides(2.39f);
        case TALL: return sides(.8f);
        case SQUARE: return sides(1);
    }
}
bool photoTick(bool may, bool clean, bool loading, bool wheel, ULONGLONG t, float step) {  // true: the mouse and the keys are the camera's
    static Watch o, x, v, r, e, k;
    const bool front = gameInFront(), oHit = o.pressed('O') && front, xHit = x.pressed('X'), vHit = v.pressed('V'), rHit = r.pressed('R'), eHit = e.pressed('E'), tHit = k.pressed('T');
    if (!photoOn()) {
        if (oHit && may && !g_open && !wheel) startPhoto(t);
        return photoOn();
    }
    Photo& p = g_photo;
    const Ped who = me();
    if (loading || !exists(who) || !(who == p.who) || CAM::IS_SCREEN_FADED_OUT()) return endPhoto("load"), false;
    if (PED::IS_PED_DEAD_OR_DYING(who, TRUE) || PED::IS_PED_RAGDOLL(who)) return endPhoto("down"), false;
    const int health = ENTITY::GET_ENTITY_HEALTH(who);
    if (health < p.health) return endPhoto("hurt"), notify("Somebody is hurting you: Photo Mode is off"), false;
    p.health = health;
    if (CAM::IS_CAM_RENDERING(p.cam) || size(CAM::GET_FINAL_RENDERED_CAM_COORD() - p.at) < 2) p.seen = t, p.ready = true;
    if (t - p.seen > 800) {
        if (!p.ready) notify("The game doesn't show this camera here");
        return endPhoto(p.ready ? "another camera" : "not shown"), false;
    }
    if (oHit && (may || clean) && !g_open && !wheel) return endPhoto("key"), true;  // also in clean mode, where the other keys are off: or you could never leave
    const bool live = may && !g_open && !wheel;
    if (live) {
        for (InputEvent i; g_input.next(&i);)
            if (i.what == INPUT_WHEEL) p.want = within(p.want * (i.value > 0 ? .88f : 1 / .88f), 8, 90);
        if (xHit) p.bare = !p.bare;
        if (rHit) p.roll = 0, p.want = kPhotoFov;
        if (eHit) p.frame = (p.frame + 1) % kFrames;
        if (tHit && together()) notify("Not with friends: time is everybody's");
        else if (tHit) slowTime(!p.slow);
        if (vHit && !seated() && !PED::IS_PED_IN_ANY_VEHICLE(who, TRUE, TRUE, TRUE)) {  // turn to the camera
            const Vector3 d = p.at - ENTITY::GET_ENTITY_COORDS(who, FALSE);
            if (d.x * d.x + d.y * d.y > .01f) ENTITY::SET_ENTITY_HEADING(who, std::atan2(-d.x, d.y));
        }
        g_inputMode = INPUT_TURN;
    }
    if (p.slow && together()) slowTime(false);
    if (p.slow) MISC::SET_TIME_SCALE(.1f);
    flyPhoto(live, within(std::isfinite(step) && step > 0 ? step : 1.f / 60, .004f, .05f));
    applyPhoto();
    if (clean) return true;
    drawFrame();
    if (!p.bare && live)
        help("Photo Mode", {"W A S D, Space, Ctrl: fly     Shift: faster     Alt: slower", "Mouse: look     Wheel: zoom     Z and C: tilt     R: straight again", "N: poses and dances     V: face the camera     E: frame and lines",
                            std::string(together() ? "" : p.slow ? "T: time runs again     " : "T: time nearly stands still     ") + "Q: time, weather and more", "X: hide or show this     O: done. Take the picture with your screenshot key"});
    return true;
}
