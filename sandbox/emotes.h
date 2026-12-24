// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Emotes: N opens a wheel of dances and poses, also without a suit; friends see them. Included by hands.h, inside menu.h's namespace.
//
// The mouse points at one, letting N go or a click plays it, the wheel turns to the next page, walking off stops it. They are the game's own scenarios, from
// the list Kerosene made out of the game's data: single clips can't be played, so there is only what the game has whole (no wave, clap or hug).
// Friends get the number of the one you do with every word about where you are (net::State), so who joins later sees it too.
struct Emote { const char* name; int page; uint32_t pose; };
const char* const kEmotePages[] = {"Poses", "Dances", "More Dances", "Sit And Lie", "Sport", "Lean And Wait"};
constexpr int kPages = int(sizeof kEmotePages / sizeof kEmotePages[0]), kOnPage = 8;
const Emote kEmotes[] = {  // their places are what friends are told: new ones at the end
    {"Cheer", 0, 0x739EC644}, {"Arms Crossed", 0, 0x03F4C5C7}, {"Stand Guard", 0, 0xAD5C9085}, {"Stretch", 0, 0xD9FB3C93}, {"Selfie", 0, 0x966B6182}, {"Take A Picture", 0, 0xF7356024}, {"Read A Map", 0, 0xE7FE060B}, {"Out Of Breath", 0, 0xCFC20DF1},
    {"Techno", 1, 0x7785B0CE}, {"Wild Techno", 1, 0xFC243571}, {"Hands Up", 1, 0x456735B1}, {"Hip-Hop", 1, 0x2D4B22B4}, {"Wild Hip-Hop", 1, 0xA9227024}, {"Rock", 1, 0x6BDDE801}, {"Wild Rock", 1, 0x2FA1F412}, {"Latin", 1, 0x562CB17D},
    {"Easy Techno", 2, 0x431C74E2}, {"Easy Hands Up", 2, 0xBC467459}, {"Easy Hip-Hop", 2, 0x24B4D1A8}, {"Other Hip-Hop", 2, 0x4C47DFD6}, {"Easy Rock", 2, 0x34958448}, {"Easy Latin", 2, 0x77B9DB1C}, {"Silly Techno", 2, 0x554C8154}, {"Silly Hip-Hop", 2, 0xEC6DDEF7},
    {"Sit Down", 3, 0x889397D6}, {"Meditate", 3, 0x49A7A885}, {"Read A Book", 3, 0x407C522C}, {"Lie On Your Back", 3, 0xC244946D}, {"Lie On Your Side", 3, 0x6F797360}, {"Sunbathe", 3, 0xB8843E57}, {"Sleep", 3, 0xCCB80502}, {"Sleep On A Pillow", 3, 0xCFA764BC},
    {"Sit-Ups", 4, 0x30CF8238}, {"Crunches", 4, 0xCA0D442A}, {"Burpees", 4, 0x281E9F1E}, {"Yoga", 4, 0xEF7C9ECA}, {"Bicep Curls", 4, 0xF468EA13}, {"Side Raises", 4, 0x71B2E70E}, {"Basketball", 4, 0xF37E3366},
    {"Lean Back", 5, 0xC5B2C76A}, {"Lean Left", 5, 0x8B90CC21}, {"Lean Right", 5, 0xCFCF7AA5}, {"Wait", 5, 0x27800188}, {"Stand Cool", 5, 0xE6B77638}, {"Arms Crossed 2", 5, 0x240964F6}, {"Look At Your Phone", 5, 0x924F0761}, {"Binoculars", 5, 0x9DFF1839},
};
constexpr int kEmoteCount = int(sizeof kEmotes / sizeof kEmotes[0]);
constexpr uint64_t kEmote0 = 500;  // keys in the tab OPTIONS: 500 stops, 501 and on are the emotes
static_assert(kEmoteCount < 99, "600 and on are photo.h's");
struct Emoting {
    int which = 0;             // its place in the list and one more; 0: none
    Ped who;
    Vector3 at;
    int starts = 0;
    bool begun = false, known = false;  // the game does it; and calls it by its name
    ULONGLONG since = 0, next = 0, seen = 0;
} g_emote;
bool photoOn();                // photo.h
uint8_t emoteNow() { return uint8_t(g_emote.which); }
void addEmotes() {
    put(OPTIONS, "Emotes", "Stop (Or Walk Off)", kEmote0);
    for (const bool dance : {false, true})
        for (int i = 0; i < kEmoteCount; ++i) if ((kEmotes[i].page == 1 || kEmotes[i].page == 2) == dance) put(OPTIONS, dance ? "Dances" : "Emotes", kEmotes[i].name, kEmote0 + 1 + i);
}
const char* noEmote(const Ped& p) {  // why not now
    if (rolling()) return BALL_TEXT("A ball can't do emotes. Creature Puppet, Back To Yourself first");
    if (isPill()) return "Animals can't do emotes. Turn back into yourself first";
    if (seated()) return "Get up first, with E";
    if (g_flying) return "Land first, with V";
    if (PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE) || PED::IS_PED_GETTING_INTO_A_VEHICLE(p)) return "Get out of the vehicle first";
    if (PED::IS_PED_SWIMMING(p) || PED::IS_PED_SWIMMING_UNDER_WATER(p)) return "Not in the water";
    if (PED::IS_PED_DEAD_OR_DYING(p, TRUE) || PED::IS_PED_RAGDOLL(p) || TASK::IS_PED_GETTING_UP(p) || PED::IS_PED_FALLING(p) || PED::IS_PED_JUMPING(p) || PED::IS_PED_CLIMBING(p)) return "Not right now";
    if (PED::IS_PED_IN_MELEE_COMBAT(p) || PED::IS_PED_SHOOTING(p)) return "Not in a fight";
    return !g_emote.which && ENTITY::IS_ENTITY_IN_AIR(p) ? "Not in the air" : nullptr;
}
bool able(const Ped& p) {  // still somebody who can do it
    return exists(p) && p == me() && !PED::IS_PED_RAGDOLL(p) && !PED::IS_PED_DEAD_OR_DYING(p, TRUE) && !PED::IS_PED_SWIMMING(p) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE);
}
void stopEmote() {
    if (!g_emote.which) return;
    const Ped p = g_emote.who;
    g_emote = Emoting{};
    if (able(p) && !seated() && !g_flying) TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
}
void startEmote(int which, ULONGLONG t) {
    const Ped p = me();
    if (which < 1 || which > kEmoteCount) return stopEmote();
    if (const char* const why = noEmote(p)) return notify(why);
    takeGun(NO_GUN);
    if (const uint32_t w = weaponNow(); w && w != kFist) WEAPON::SET_CURRENT_PED_WEAPON(p, kFist, TRUE, 0, FALSE, FALSE, 0);
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    g_emote = Emoting{};
    g_emote.which = which;
    g_emote.who = p;
    g_emote.at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    g_emote.since = g_emote.next = t;
}
void emoting(bool may, ULONGLONG t) {
    Emoting& m = g_emote;
    if (!m.which) return;
    if (!able(m.who) || seated() || g_flying) { m = Emoting{}; return; }  // the game has other plans: left alone
    if (g_gun != NO_GUN) return stopEmote();
    if (may && !g_open && !photoOn() && t - m.since > 500)
        for (const int vk : {int('W'), int('A'), int('S'), int('D'), VK_SPACE}) if (GetAsyncKeyState(vk) < 0) return stopEmote();
    if (size(ENTITY::GET_ENTITY_COORDS(m.who, FALSE) - m.at) > 2.5f) return stopEmote();  // walked with a pad, or was pushed or carried away
    const bool named = PED::IS_PED_USING_SCENARIO_HASH(m.who, kEmotes[m.which - 1].pose) != FALSE;
    m.known |= named;
    if (named || (!m.known && m.starts && PED::IS_PED_USING_ANY_SCENARIO(m.who, TRUE))) {
        m.begun = true;
        m.seen = t;
        return;
    }
    if (m.begun) {
        if (t - m.seen > 900) m = Emoting{};  // the game ended it
        return;
    }
    if (t < m.next) return;
    if (m.starts == 3) {
        logf("emotes: the game doesn't start %08X", kEmotes[m.which - 1].pose);
        notify((std::string("The game doesn't want to do this one here: ") + kEmotes[m.which - 1].name).c_str());
        return stopEmote();
    }
    ++m.starts;
    m.next = t + 2000;
    TASK::TASK_START_SCENARIO_IN_PLACE_HASH(m.who, kEmotes[m.which - 1].pose, -1, TRUE, 0, -1.f, FALSE);
}

// ---- The wheel ----
struct EmoteWheel { bool open = false, held = false; int page = 0; float x = 0, y = 0; ULONGLONG since = 0; } g_wheel;
int onPage(int page, int k) {  // the place in the list and one more of the k-th of this page; 0: there is none
    for (int i = 0; i < kEmoteCount; ++i) if (kEmotes[i].page == page && !k--) return i + 1;
    return 0;
}
int pointedAt() {  // 0 to 7, from the top to the right; -1: the middle
    if (g_wheel.x * g_wheel.x + g_wheel.y * g_wheel.y < .16f) return -1;
    return int(std::lround(std::atan2(g_wheel.x, -g_wheel.y) / 6.2831853f * kOnPage) + kOnPage) % kOnPage;
}
void drawWheel() {
    constexpr float r = .27f;
    const float w = std::min(.16f, .25f / g_wide), h = .046f;
    const int at = pointedAt();
    for (int k = 0; k < kOnPage; ++k) {
        const int i = onPage(g_wheel.page, k);
        if (!i) continue;
        const float a = k * 6.2831853f / kOnPage, x = .5f + std::sin(a) * r * 1.25f / g_wide, y = .5f - std::cos(a) * r;
        drawRect(x - w / 2, y - h / 2, w, h, k == at ? kOn : kBack);
        drawRect(x - w / 2, y - h / 2, w, .002f, i == g_emote.which ? kBlue : kPink);
        drawText(kEmotes[i - 1].name, x, y - .0115f, .021f, kText, 1);
    }
    const float m = .27f / g_wide;
    drawRect(.5f - m / 2, .452f, m, .096f, at < 0 ? kOn : kBack);
    drawText(kEmotePages[g_wheel.page], .5f, .46f, .025f, kText, 1);
    drawText(g_emote.which ? "Here: stop it" : "Point with the mouse", .5f, .4895f, .018f, kDim, 1);
    drawText(("Wheel: more (" + std::to_string(g_wheel.page + 1) + " of " + std::to_string(kPages) + ")").c_str(), .5f, .515f, .018f, kDim, 1);
    const float dx = g_wheel.x * r * .55f * 1.25f / g_wide, dy = g_wheel.y * r * .55f;
    if (at >= 0) drawRect(.5f + dx - .004f / g_wide, .5f + dy - .004f, .008f / g_wide, .008f, kPink);
}
bool wheelTick(bool may, ULONGLONG t) {  // true: the mouse is the wheel's
    static Watch n, l, r;
    const bool nHit = n.pressed('N') && gameInFront(), lHit = l.pressed(VK_LBUTTON), rHit = r.pressed(VK_RBUTTON), down = GetAsyncKeyState('N') < 0;
    EmoteWheel& w = g_wheel;
    if (w.open && (!may || g_open || rHit || nHit)) return w.open = false;
    if (!w.open) {
        if (!nHit || !may || g_open || g_typing) return false;
        if (!g_input.moved) return notify("Emotes need one full restart: close the game and start it again"), false;
        if (PED::IS_PED_IN_ANY_VEHICLE(me(), TRUE, TRUE, TRUE)) return false;  // there N is the horn
        if (const char* const why = noEmote(me())) return notify(why), false;
        w.open = w.held = true;
        w.x = w.y = 0;
        w.since = t;
        float x, y;
        g_input.moved(&x, &y);
        for (InputEvent e; g_input.next(&e);) {}  // clicks of before
    }
    float x = 0, y = 0;
    g_input.moved(&x, &y);
    w.x += x / 110;
    w.y += y / 110;
    if (const float far_ = std::sqrt(w.x * w.x + w.y * w.y); far_ > 1) w.x /= far_, w.y /= far_;
    for (InputEvent e; g_input.next(&e);)
        if (e.what == INPUT_WHEEL) w.page = (w.page + (e.value > 0 ? kPages - 1 : 1)) % kPages;
    g_inputMode = INPUT_TURN;
    const bool letGo = w.held && !down;
    if (!down) w.held = false;
    const int at = pointedAt(), which = at < 0 ? 0 : onPage(w.page, at);
    if ((lHit && t - w.since > 100) || (letGo && t - w.since > 350 && at >= 0)) {
        if (which || at < 0) w.open = false, which ? startEmote(which, t) : stopEmote();
        return true;
    }
    drawWheel();
    return true;
}
bool emoteClick(uint64_t key) {  // in the spawn menu. true: it was one of these
    if (key < kEmote0 || key > kEmote0 + kEmoteCount) return false;
    close();
    startEmote(int(key - kEmote0), GetTickCount64());
    return true;
}

// ---- A friend's ----
bool emotePuppet(const Entity& e, Puppet& q, const net::State& s, ULONGLONG t) {  // true: it does one, and isn't walked
    constexpr uint16_t kNot = net::LIMP | net::DEAD | net::DRIVING | net::SITTING | net::FLYING | net::SWIMMING | net::ANIMAL | net::AWAY;
    const int which = s.emote <= kEmoteCount && !(s.flags & kNot) ? s.emote : 0;
    if (!which) {
        if (q.emote) TASK::CLEAR_PED_TASKS(e, TRUE, FALSE), q.emote = 0, q.gait = -1;
        q.posedAt = 0;
        return false;
    }
    const Vector3 at = vec3(s.at), off = at - ENTITY::GET_ENTITY_COORDS(e, FALSE);
    const float flat = std::sqrt(off.x * off.x + off.y * off.y);
    if (q.emote != which) {
        if (PED::IS_PED_RAGDOLL(e) || TASK::IS_PED_GETTING_UP(e) || q.limp) return false;
        if (!q.posedAt) q.posedAt = t;
        if (!q.emote && flat > .4f && t - q.posedAt < 2500) return false;  // first it walks there
        q.emote = which;
        q.posedAt = q.tries = 0;
        TASK::CLEAR_PED_TASKS(e, TRUE, FALSE);
        ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
        ENTITY::SET_ENTITY_HEADING(e, s.heading);
    }
    if (!finite(off) || flat > 1.2f || std::fabs(off.z) > 1.2f) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, TRUE, 0);
        q.posedAt = q.tries = 0;
    }
    if (std::fabs(around(s.heading - ENTITY::GET_ENTITY_HEADING(e))) > .12f) ENTITY::SET_ENTITY_HEADING(e, s.heading);
    const uint32_t pose = kEmotes[which - 1].pose;
    if (t >= q.posedAt && q.tries < 4 && !PED::IS_PED_USING_SCENARIO_HASH(e, pose)) {
        ++q.tries;
        q.posedAt = t + 2000;
        TASK::TASK_START_SCENARIO_IN_PLACE_HASH(e, pose, -1, TRUE, 0, -1.f, FALSE);
    }
    return true;
}
bool emotesTick(bool may, bool loading, ULONGLONG t) {  // each frame, before the guns. true: the mouse is the wheel's
    if (loading || !exists(me())) { g_wheel.open = false; g_emote = Emoting{}; return false; }
    const bool wheel = wheelTick(may, t);
    emoting(may, t);
    return wheel;
}
