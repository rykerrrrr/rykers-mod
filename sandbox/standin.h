// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The game's flare gun stands for our three guns: the orange flare pistol in the hand, with the game's own hold, and its own aim on right
// mouse. It never fires: the mouse's left button never reaches the game (SandboxInput.dll), the attack controls and firing are switched off every
// frame it is in the hand, and a flare that went off all the same (less ammo) ends it for the session. Given only in sandbox, only where there is
// room (never in the place of one of yours), never while the story goes on (autosave). What you held before comes back when the gun is put away,
// in a vehicle, when you're down and when sandbox ends; one of your own flare guns is only taken out, its ammo never touched.
// No native in this build takes a weapon away by its name: the flare gun we gave stays in sandbox's bag, which the way back to the story throws
// away (it loads a story save). Autosave's "From The World As It Is Now" would keep that bag: it is refused while the one we gave is in it
// (countsFlareGun, counts.h). Included by hands.h, inside menu's namespace.
constexpr uint32_t kAttack = 0x07CE1E61u, kAttack2 = 0x0283C582u;  // joaat("INPUT_ATTACK"), joaat("INPUT_ATTACK2"): GTA V's names, a GUESS for this game
constexpr uint32_t kCarAttack = 0xF4330038u, kCarAttack2 = 0x27AD4433u;  // joaat("INPUT_VEH_ATTACK"), joaat("INPUT_VEH_PASSENGER_ATTACK"): from a seat. GUESS
constexpr int kMuzzleBone = int(0x614C6A44u);                       // joaat("gun_muzzle"): bones by name hash, as items.h asks for the hand. GUESS
struct StandIn {
    Ped who;
    uint32_t before = 0;  // what was in the hand
    bool asked = false, ours = false, giving = false, gave = false, parked = false;
    ULONGLONG since = 0, ammoAt = 0;
    int ammo = -1;  // the flare ammo when it came into the hand; -1: the game doesn't say
    unsigned gen = 0;
} g_standIn;
bool g_standInOff = false, g_flareGiven = false /* until a load outside sandbox, or a bag without it */, g_aimOn = true, g_gunTints = false;  // a flare went off: what you hold stands for the guns; given this session; options
bool g_shootSaid = false;
ULONGLONG g_blockUntil = 0;  // a moment after it was put away the flare gun may still be in the hand
int g_flares = 0, g_muzzleWay = 0, g_tintSet = -1;
int gunTint(Gun g) { return g == PHYSICS_GUN ? 1 : g == GRAVITY_GUN ? 2 : 0; }  // only with the test switch on: which colour the game has for these is a GUESS
int flareAmmo() {
    const Ped p = me();
    const uint32_t type = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, Hash(kFlarePistol));
    return type ? WEAPON::GET_PED_AMMO_BY_TYPE(p, Hash(type)) : -1;
}
void blockFire() {  // holds for this frame
    PAD::DISABLE_CONTROL_ACTION(0, Hash(kAttack), FALSE);
    PAD::DISABLE_CONTROL_ACTION(0, Hash(kAttack2), FALSE);
    PAD::DISABLE_CONTROL_ACTION(0, Hash(kCarAttack), FALSE);
    PAD::DISABLE_CONTROL_ACTION(0, Hash(kCarAttack2), FALSE);
    PLAYER::DISABLE_PLAYER_FIRING(PLAYER::GET_PLAYER_INDEX(), TRUE);
}
bool standInBusy() { return g_standIn.asked && !g_standIn.ours; }  // on its way into the hand: the weapon watch waits
bool standInOurs() { return g_standIn.ours; }
bool storyGoesOn() { return counts::g_phase > counts::CHOOSING; }  // autosave on or on its way: nothing given from here on
bool countsFlareGun() { return g_standIn.giving || (g_flareGiven && exists(me()) && carried(me(), kFlarePistol)); }  // counts.h: not into a kept world
void standInLoaded() { g_flareGiven = false; }  // menu.h: a load outside sandbox (a story save): sandbox's bag is gone
bool standInAims() { return g_aimOn && g_standIn.ours && !g_standIn.parked && !g_open; }  // right mouse also to the game, for its own aim
void standInGive(unsigned gen) {  // on the worker fiber
    StandIn& s = g_standIn;
    if (gen != s.gen) return;
    const char* why = "it isn't sandbox";
    bool ok = false;
    if (counts::playing() && !storyGoesOn() && exists(me()) && me() == s.who) ok = giveWeapon(me(), kFlarePistol, &why, true);
    if (ok) g_flareGiven = true;  // also when put away meanwhile: it is in the bag all the same
    if (gen != s.gen) return;  // put away meanwhile: it stays in sandbox's bag, never in the hand
    s.giving = false;
    s.since = GetTickCount64();
    if (!ok) {
        s.asked = false;
        logf("standin: no flare gun (%s): what you hold stands for the gun", why);
        if (!strcmp(why, "no room for it")) notify("No room for the flare gun: the tools use what you hold");
        return;
    }
    s.gave = true;
    WEAPON::SET_CURRENT_PED_WEAPON(me(), Hash(kFlarePistol), TRUE, 0, FALSE, FALSE, 0);
}
void standInTake(ULONGLONG t) {  // from no gun to one of ours (hands.h takeGun)
    StandIn& s = g_standIn;
    const unsigned gen = s.gen + 1;
    s = StandIn{};
    s.gen = gen;
    s.who = me();
    s.before = weaponNow();
    s.since = t;
    if (g_standInOff) return;
    if (g_flareGiven && !carried(s.who, kFlarePistol)) g_flareGiven = false;  // a bag without it: a load came between
    if (storyGoesOn() && g_flareGiven) return logf("standin: the story goes on (autosave): the flare gun given for sandbox stays in the bag");
    if (s.before == kFlarePistol || carried(s.who, kFlarePistol)) {  // yours, or given before: only taken out
        s.asked = true;
        s.gave = g_flareGiven;
        if (s.before != kFlarePistol) WEAPON::SET_CURRENT_PED_WEAPON(s.who, Hash(kFlarePistol), TRUE, 0, FALSE, FALSE, 0);
        return;
    }
    if (storyGoesOn()) return logf("standin: the story goes on (autosave): nothing is given, what you hold stands for the gun");
    s.asked = s.giving = true;
    g_builds.push_back([gen] { standInGive(gen); });
}
void standInBack() {  // the gun is put away, or sandbox ends: what was in the hand before comes back
    StandIn& s = g_standIn;
    const StandIn was = s;
    s = StandIn{};
    s.gen = was.gen + 1;
    if (!was.asked) return;
    g_blockUntil = GetTickCount64() + 1500;
    if (g_tintSet > 0 && exists(me()) && weaponNow() == kFlarePistol) {  // its own colour again; never another weapon's
        const Entity w = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(me(), 0);
        if (exists(w)) OBJECT::SET_OBJECT_TINT_INDEX(w, 0);
    }
    g_tintSet = -1;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || !exists(me()) || me() != was.who || PED::IS_PED_DEAD_OR_DYING(me(), TRUE)) return;  // a load or the game brings it back
    if (weaponNow() != kFlarePistol || was.before == kFlarePistol) return;  // another weapon was taken meanwhile, or it was yours in the hand: as it is
    const uint32_t to = was.before && was.before != kFist && carried(me(), was.before) ? was.before : kFist;
    WEAPON::SET_CURRENT_PED_WEAPON(me(), Hash(to), TRUE, 0, FALSE, FALSE, 0);
    logf("standin: back to %s", to == kFist ? "empty hands" : "the weapon held before");
}
void standInLeave() {  // sandbox ends, or the menu's key is off (menu.h, tools.h)
    g_gun = NO_GUN;
    standInBack();
}
void standInOver() {  // sandbox ends. g_flareGiven stays until the load that follows (standInLoaded): sandbox may stay on after all
    standInLeave();
}
void flareWent(const char* how) {
    ++g_flares;
    g_standInOff = true;
    logf("standin: a flare went off (%s, %d so far): what you hold stands for the guns from now on", how, g_flares);
    notify("The flare gun fired: the tools now use what you hold");
    standInBack();
    g_inHand = 0;
    g_takenAt = GetTickCount64();
}
void tintGun() {  // the test switch: another colour per gun, on this PC only. Whether the game has any for the flare gun is a GUESS
    static Entity was;
    static bool said = false;
    const Entity w = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(me(), 0);
    if (!exists(w)) return;
    const int want = gunTint(g_gun);
    if (w == was && want == g_tintSet) return;  // the object is made anew when the gun is drawn: then once more
    was = w;
    g_tintSet = want;
    OBJECT::SET_OBJECT_TINT_INDEX(w, want);
    const int is = WEAPON::GET_WEAPON_OBJECT_TINT_INDEX(w);
    if (!said || is != want) logf("standin: colour %d asked for the flare gun, it says %d", want, is);
    said = true;
}
void standInTick(ULONGLONG t) {  // every frame, from hands()
    StandIn& s = g_standIn;
    const uint32_t w = s.asked || t < g_blockUntil ? weaponNow() : 0;
    const bool flare = w == kFlarePistol;
    if (flare) blockFire();  // also with the menu open, in a vehicle or with another program in front: then the mouse is the game's
    if (!s.asked) return;
    if (g_gun == NO_GUN) return standInBack();
    if (me() != s.who) {  // an animal now (Pills): that body is somewhere else
        const unsigned gen = s.gen + 1;
        s = StandIn{};
        s.gen = gen;
        return logf("standin: you're another body now: the flare gun is left as it is");
    }
    if (isDown() || PED::IS_PED_DEAD_OR_DYING(me(), TRUE)) return takeGun(NO_GUN);
    if (s.gave && storyGoesOn()) {  // autosave was ticked: the story goes on, so not in the hand. It stays in the bag: nothing takes it away (the gap)
        logf("standin: the story goes on (autosave): the flare gun given for sandbox goes back in the bag");
        standInBack();
        g_inHand = 0;
        g_takenAt = t;
        return;
    }
    if (!s.ours) {
        if (flare && !s.giving) {
            s.ours = true;
            s.ammo = flareAmmo();
            s.ammoAt = t;
            g_inHand = kFlarePistol;
            g_takenAt = t;
            logf("standin: the flare gun is in the hand (%s, %d flares)", s.gave ? "given for sandbox" : "yours", s.ammo);
        } else if (t - s.since > (s.giving ? 8000u : 2500u)) {
            s.asked = s.giving = false;
            logf("standin: the flare gun didn't come into the hand: what you hold stands for the gun");
        }
        return;
    }
    const bool inCar = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) != FALSE;
    if (inCar != s.parked) {  // in a vehicle the weapon held before; out again the flare gun
        s.parked = inCar;
        if (inCar && flare && s.before != kFlarePistol) WEAPON::SET_CURRENT_PED_WEAPON(me(), Hash(s.before && s.before != kFist && carried(me(), s.before) ? s.before : kFist), TRUE, 0, FALSE, FALSE, 0);
        if (!inCar) {
            WEAPON::SET_CURRENT_PED_WEAPON(me(), Hash(kFlarePistol), TRUE, 0, FALSE, FALSE, 0);
            s.ours = false;
            s.since = t;
        }
        return;
    }
    if (inCar || !flare) return;
    if (t - s.ammoAt >= 250) {  // the watchdog: a flare went off after all
        s.ammoAt = t;
        const int n = flareAmmo();
        if (s.ammo > 0 && n >= 0 && n < s.ammo) return flareWent("fewer flares");
        if (s.ammo <= 0 && n > 0) s.ammo = n;
    }
    if (PED::IS_PED_SHOOTING(me())) {
        if (s.ammo < 0) return flareWent("the game says you shoot");
        if (!g_shootSaid) logf("standin: the game says you shoot, but no flare went");
        g_shootSaid = true;
    }
    if (g_gunTints && s.gave) tintGun();  // only the one we gave: never your own
    else if (g_tintSet > 0) {  // the test switch was turned off
        const Entity o = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(me(), 0);
        if (exists(o)) OBJECT::SET_OBJECT_TINT_INDEX(o, 0);
        g_tintSet = -1;
    }
}
// Where the beam leaves the gun (guns.h muzzle()). Each way is written to the log the first time it is used: that also says whether this game
// gives the weapon in the hand as a thing at all.
Vector3 standInMuzzle(bool* ok) {
    static int said = 0;
    auto way = [&](int k, const char* s) {
        g_muzzleWay = k;
        if (!(said & 1 << k)) logf("standin: the beam starts %s", s);
        said |= 1 << k;
    };
    const Ped p = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    *ok = true;
    const Entity w = WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(p, 0);
    if (exists(w)) {
        const Vector3 mid = ENTITY::GET_ENTITY_COORDS(w, FALSE);
        if (finite(mid) && size(mid - at) < 2.f) {
            const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(w, kMuzzleBone);
            if (bone > 0) {
                const Vector3 b = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(w, bone);
                if (finite(b) && size(b - mid) > .01f && size(b - mid) < .6f) return way(1, "at the muzzle"), b;
            }
            const Sizes z = sizesOf(keyOf(w));
            const Vector3 d = z.hi - z.lo;
            way(2, "at the weapon's front (its size, along the view)");
            return mid + g_view.dir * within(std::max(d.x, std::max(d.y, d.z)) * .5f, .05f, .3f);
        }
    }
    const int hand = PED::GET_PED_BONE_INDEX(p, int(0xB35ABA83));  // joaat("SKEL_R_Hand")
    if (hand > 0) {
        const Vector3 h = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(p, hand);
        if (finite(h) && size(h - at) < 1.5f) return way(3, "at the right hand"), h + g_view.dir * .15f;
    }
    way(4, "beside you (no weapon thing, no hand)");
    *ok = false;
    return at;
}
