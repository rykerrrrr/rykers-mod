// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Items that lie in the world. Included by menu.h after items.h, inside its namespace.
//
// Shift and a click in the Items tab puts the thing where you look instead of using it. It is a prop like any other (it falls, can be carried, frozen,
// saved in a build, undone with Z) with the job J_ITEM; s[0] says which item. Whoever stands beside it presses E and has it. A friend's: their game is
// asked (S_PRESS, kTake), takes it away and says yes to one asker only (kGiven), so two can't have the same one.
constexpr uint8_t kTake = 10, kGiven = 11;  // S_PRESS
struct Laid { uint64_t key, model; const char* name; uint32_t color; };
const Laid kAid[] = {  // the order is kept in saved builds and said to friends: new ones at the end
    {FULL_HEALTH, 0x5DFCAFD53FA95DB3ull, "Full Health", 0xFF5C6CFFu}, {FIRST_AID, 0x802392E397518C73ull, "First Aid Kit", 0xFF5C6CFFu}, {BANDAGE, 0x35A26A20F942B37Eull, "Bandage", 0xFF9AA5FFu},
    {ARMOR, 0x1253C31C1605636Aull, "Body Armor", 0x4FA8FFFFu}, {ENERGY, 0xCDA672045B6F5037ull, "Full Energy", 0xFFD84FFFu}, {WASH, 0xFC1FA2886F9EB236ull, "Wash Off Blood", 0x8FE6FFFFu},
    {NO_FIRE, 0xAFDA93A0A9930CBBull, "Put Out The Fire", 0xFF8A3CFFu}};
constexpr int kAids = int(std::size(kAid)), kLaidKinds = kAids + int(std::size(kFood));
Laid laidOf(int n) {
    if (n < 0 || n >= kLaidKinds) n = 0;
    if (n < kAids) return kAid[n];
    const Food& f = kFood[n - kAids];
    return {f.key, f.key, f.name, 0x9CF07AFFu};
}
int laidKind(uint64_t key) {
    for (int i = 0; i < kLaidKinds; ++i) if (laidOf(i).key == key) return i;
    return -1;
}
bool lifeFull();  // life.h: -> nothing is missing
bool needed(const Laid& l, const char** why) {  // what would be wasted stays where it is
    const bool heals = l.key == FULL_HEALTH || l.key == FIRST_AID || l.key == BANDAGE;
    *why = heals ? "You're in full health already" : "Your armor is as good as new";
    if (heals) return !lifeFull();
    return l.key != ARMOR || g_armor < .99f;
}
void layDown(const Item& i) {
    const int kind = laidKind(i.key);
    if (kind < 0) return;
    const Laid l = laidOf(kind);
    Hit h = aim(30.f);
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    if (!h.any || isPed(h.e)) h = Hit{true, vec(p.x - std::sin(g_yaw) * 1.5f, p.y + std::cos(g_yaw) * 1.5f, p.z - .6f), vec(0, 0, 1), Entity{}};  // into the sky: before your feet
    else if (h.normal.z < .6f) h.at = h.at + h.normal * .35f, h.normal = vec(0, 0, 1), h.e = Entity{};  // a wall: it falls down beside it
    place(l.name, l.model, h, .03f, true, [=](const Entity& e) {
        Device d;
        d.e = e;
        d.job = J_ITEM;
        d.s[0] = float(kind);
        d.on = true;
        g_devices.push_back(d);
        wake(e);
        fall::watch(e);
        sounds::play(sounds::DRIP);
        logf("items: %s lies there", l.name);
    });
}
void itemLook(const Device& d) {  // own and friends'
    const Laid l = laidOf(int(d.s[0]));
    const Sizes s = sizesOf(keyOf(d.e));
    const Vector3 at = outOf(d.e, (s.lo + s.hi) * .5f);
    const float far_ = size(at - g_view.eye);
    float x, y;
    if (far_ > 30) return;
    shineAt(at, .3f, .35f);
    if (far_ < 14 && !g_open && onScreen(at + vec(0, 0, .35f), &x, &y)) drawText(l.name, x, y, .018f, (l.color & ~0xFFu) | uint32_t(230 * within((14 - far_) / 5, 0, 1)), 1);
}
struct { uint32_t id = 0; int who = -1; ULONGLONG at = 0; } g_asked;  // a friend's game, for one of theirs
uint32_t askFar(const Entity& e, int* who);                           // things.h
void friendsItems(const std::function<void(const Entity&, const Device&)>& see);
void getItem(int kind) {
    const Laid l = laidOf(kind);
    Item i;
    i.name = l.name, i.key = l.key;
    g_orders.push_back(Order{ITEMS, i, {}, 0, false});  // however many wait: the thing itself is gone already
}
bool giveAway(const Entity& e) {  // your own thing goes, to whoever asked
    if (!exists(e) || g_held.e == e || !removeIt(e, PROP)) return false;
    g_devices.erase(std::remove_if(g_devices.begin(), g_devices.end(), [&](const Device& d) { return d.e == e; }), g_devices.end());
    prune();
    return true;
}
bool laidTick(bool may, bool eHit, ULONGLONG t) {  // true: E is the item's
    static Entity ahead;
    static int kind = 0;
    static ULONGLONG look = 0;
    if (g_asked.who >= 0 && t - g_asked.at > 2500) g_asked.who = -1, notify("It's gone");
    if (!may || g_open || notYourself() || g_paused || holding() || isDown() || ENTITY::IS_ENTITY_DEAD(me())) { ahead = Entity{}; return false; }
    if (t >= look) {
        look = t + 100;
        ahead = Entity{};
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        float best = 2.3f;
        auto see = [&](const Entity& e, const Device& d) {
            if (d.job != J_ITEM || !exists(e)) return;
            const Vector3 p = outOf(e, vec(0, 0, 0));
            const float far_ = size(p - at) + (dot(unit(p - g_view.eye), g_view.dir) > .85f ? -.8f : 0.f);  // the one you look at before the others
            if (size(p - at) < 2.3f * reach() && far_ < best) best = far_, ahead = e, kind = int(d.s[0]);
        };
        for (const Device& d : g_devices) see(d.e, d);
        friendsItems(see);
    }
    if (!ahead.valid() || !exists(ahead)) return false;
    besideE();
    const Laid l = laidOf(kind);
    char m[80];
    snprintf(m, sizeof m, "E: take the %s", l.key == ENERGY ? "energy drink" : l.key == WASH ? "cleaning spray" : l.key == NO_FIRE ? "extinguisher" : l.key == FULL_HEALTH ? "medicine (full health)" : l.name);
    drawText(m, .5f, .86f, .022f, kText, 1);
    if (!eHit || g_asked.who >= 0) return true;
    const char* why = "";
    if (!needed(l, &why)) { notify(why); return true; }
    if (g_orders.size() >= 8) { notify("One moment, I'm still busy"); return true; }
    if (theirs(ahead)) {
        int who = -1;
        const uint32_t id = askFar(ahead, &who);
        if (who >= 0) g_asked.id = id, g_asked.who = who, g_asked.at = t;
    } else if (giveAway(ahead)) getItem(kind);
    ahead = Entity{};
    look = t + 300;
    return true;
}
