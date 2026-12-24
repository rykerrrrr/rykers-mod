// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The Turret tool: a gun that is stuck on something and shoots while its key is held. Included by tools.h, inside menu.h's namespace.
//
// Bullets are the game's own (SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY): it draws them, sounds them and counts what they hit. Grenades and rockets
// fly by our own hand, seen by a glow and a trail of smoke, and go off with the blast of the dynamite: the game's own would need a weapon that is loaded.
// The weapon must be one that fires bullets: with one that launches something (the flare pistol, a grenade launcher) that command makes nothing at all.
// The first hashes are this build's own guns (read from its weapon table, 1.0.2.1), then the other game's. Whether they land is looked at once per kind.
// Friends: their game shows the bullets of a turret too, without harm; what is hurt, this game says (hurt.h). A rocket of theirs is only drawn here, and
// its blast comes from them (boom). Device: s 0 what it shoots, 1 how many a second, 2 how hard, 3 how wide, 4 follows the aim, 5 what it looks like.
Vector3 speedOf(const Entity& e);  // peers.h
struct GunKind { const char* name; uint32_t w[5]; float most; int pellets; float flies, falls; const char* cat; };  // most: shots a second. flies: m/s, 0: the game's bullet. cat: its group on the list
const GunKind kTurretGuns[] = {{"Pistol", {0x7F0243FE, 0x5875B5DC, 0xB6617F6E, 0x3053EF4E}, 12, 1, 0, 0, "Pistols"}, {"SMG", {0x9B877501, 0x78F78BAD, 0xBCD8E602, 0x34AF1DB6, 0x5C8D3FBB}, 20, 1, 0, 0, "SMGs"},
    {"Rifle", {0xA13BCF8E, 0xB371B958, 0xB935906B, 0xE9203A47}, 15, 1, 0, 0, "Assault Rifles"}, {"Machine gun", {0xF2FB85F4, 0xD1882243, 0xAA6E1BAB, 0xB2051B12, 0x331E81BD}, 20, 1, 0, 0, "Machine Guns"},
    {"Shotgun", {0xE33BF980, 0x8A47693C, 0x4ACFC529, 0xF802B279}, 4, 7, 0, 0, "Shotguns"}, {"Sniper", {0xF6F083A9, 0x2F824957, 0xC5377222, 0xBD56DB74, 0xDE4AFAD0}, 3, 1, 0, 0, "Sniper Rifles"},
    {"Grenades", {}, 4, 1, 32, 9.81f, ""}, {"Missiles", {}, 3, 1, 70, 0, ""}};
constexpr uint32_t kFlarePistol = 0xCECD88AB;  // a gun to the game, in with the pistols, but it launches a flare: no bullet
constexpr int kTurretGunCount = sizeof kTurretGuns / sizeof kTurretGuns[0];
struct GunLook { const char* model; Vector3 muzzle, way; float turn; bool flat; };  // way: where its barrel points, in its own directions. turn: from there to its front. flat: it stays upright
const GunLook kTurretLooks[] = {{"prop_am_leaf_blower_01a", vec(.86f, -.06f, -.05f), vec(1, 0, 0), 1.5708f, false}, {"prop_am_tool_heatgun_01a", vec(-.2f, 0, 0), vec(-1, 0, 0), -1.5708f, false},
    {"prop_am_tool_drill_01a", vec(0, -.26f, .27f), vec(0, -1, 0), 3.14159f, false}, {"prop_am_cannon_siege_01a", vec(0, -1.3f, 1.1f), vec(0, -1, 0), 3.14159f, true},
    {"prop_am_cannon_mortar_01a", vec(0, -.65f, 1), vec(0, -.77f, .64f), 3.14159f, true}};
constexpr int kTurretLookCount = sizeof kTurretLooks / sizeof kTurretLooks[0];
const GunKind& gunOf(const Device& d) { return kTurretGuns[int(within(d.s[0], 0, kTurretGunCount - 1))]; }
const GunLook& lookOf(const Device& d) { return kTurretLooks[int(within(d.s[5], 0, kTurretLookCount - 1))]; }
Axes turretLies(const GunLook& l, const Vector3& up, const Vector3& to) {  // standing on `up`, its barrel towards `to`
    const Axes a = standing(up, to);
    return {turned(a.r, a.u * l.turn), turned(a.f, a.u * l.turn), a.u};
}
void turretStands(const GunLook& l, const Sizes& s, const Vector3& at, const Vector3& u, const Vector3& front, Vector3* where, Axes* ax) {  // put where somebody clicked
    if (std::fabs(u.z) < .6f) {  // on a side: its back against it, shooting straight out
        *ax = turretLies(l, vec(0, 0, 1), u);
        const float back = l.way.x > .5f ? -s.lo.x : l.way.x < -.5f ? s.hi.x : s.hi.y;
        *where = at + unit(vec(u.x, u.y, 0)) * back - ax->u * ((s.lo.z + s.hi.z) * .5f);
    } else {
        *ax = turretLies(l, u, front);
        *where = at - ax->u * s.lo.z;
    }
}

// ---- What flies ----
struct Rocket { Vector3 p, v; float falls, power; bool own; Entity from; ULONGLONG born; std::vector<Entity> past; std::vector<Vector3> smoke; };  // past: what it leaves from, until it is clear of it
std::vector<Rocket> g_rockets;
constexpr size_t kMostRockets = 30, kMostTheirs = 14;  // the friends' ones are only drawn: they never take the place of yours
void rocketsOver() { g_rockets.clear(); }
void rocketsTick(ULONGLONG t) {
    for (size_t i = 0; i < g_rockets.size();) {
        Rocket& r = g_rockets[i];
        r.v.z -= r.falls * g_step;
        const Vector3 to = r.p + r.v * g_step;
        const Hit h = fall::ray(r.p, to, r.from);
        bool self = false;  // out past what it is fixed to, and who sits there
        if (!r.past.empty()) {
            const Entity root = exists(r.from) ? rootOf(r.from) : Entity{};
            const Vector3 half = root.valid() ? (sizesOf(keyOf(root)).hi - sizesOf(keyOf(root)).lo) * .5f : vec(0, 0, 0);
            if (t - r.born > 400 && (!root.valid() || size(r.p - ENTITY::GET_ENTITY_COORDS(root, FALSE)) > size(half) + 2.f)) r.past.clear();
            else if (h.any && h.e.valid() && exists(h.e)) self = has(r.past, h.e) || has(r.past, rootOf(h.e)) || (root.valid() && (rootOf(h.e) == root || (isPed(h.e) && PED::IS_PED_IN_VEHICLE(h.e, root, TRUE, FALSE, FALSE))));
        }
        const bool over = t - r.born > 6000 || !finite(to);
        if ((h.any && !self) || over) {
            const Vector3 at = h.any ? h.at - unit(r.v) * .15f : r.p;
            const float power = r.power;
            const bool own = r.own && finite(at);
            g_rockets.erase(g_rockets.begin() + i);
            if (own) boom(1, at, power);  // also at the friends'
            continue;
        }
        r.p = to;
        if (r.smoke.empty() || size(r.p - r.smoke.back()) > .9f) r.smoke.push_back(r.p);
        if (r.smoke.size() > 22) r.smoke.erase(r.smoke.begin());
        const float far_ = std::max(1.f, size(r.p - g_view.eye));
        for (size_t k = 2; k < r.smoke.size() && far_ < 90; k += 2) {  // all strokes of a frame share one end
            const Vector3 bit[2] = {r.smoke[k - 2], r.smoke[k]};
            stroke(bit, 2, within(.16f / far_, .003f, .02f), 0xB8B8B800u | uint32_t(170 * k / r.smoke.size()));
        }
        const Vector3 body[2] = {r.p - unit(r.v) * (r.falls > 0 ? .12f : .55f), r.p};
        stroke(body, 2, within(.11f / far_, .0016f, .03f), r.falls > 0 ? 0x405030FFu : 0xE8E8E8FFu);
        if (r.falls <= 0) shineAt(body[0], .7f, 1.f), glowLight(body[0], 255, 150, 60, 9, 8);
        ++i;
    }
}

// ---- Shooting ----
const Item* itemOf(int tab, uint64_t key);  // things.h
bool hidden(const Item& i);  // menu.h
std::unordered_map<const GunKind*, uint32_t> g_turretWeapons;  // the one each kind shoots with
std::vector<uint32_t> g_turretDuds;  // their bullets didn't land: not again
bool firesBullets(uint32_t w) { return w && w != kFlarePistol && WEAPON::IS_WEAPON_VALID(w) && WEAPON::IS_WEAPON_A_GUN(w); }
uint32_t aPistol(bool listed) {  // to hold (hands.h) or to give (teams.h): the game's own pistol, as the turret's Pistol has it. The list's first pistol is the flare pistol
    for (const uint32_t w : kTurretGuns[0].w) {
        const Item* const i = w ? itemOf(WEAPONS, w) : nullptr;
        if (firesBullets(w) && (i ? i->ok && !hidden(*i) : !listed)) return w;  // listed: it must be on your menu
    }
    const Tab& t = g_tabs[WEAPONS];
    for (const Item& i : t.items)
        if (i.ok && !i.special && !hidden(i) && t.cats[size_t(i.cat)] == "Pistols" && firesBullets(uint32_t(i.key))) return uint32_t(i.key);
    return 0;
}
uint32_t turretWeapon(const GunKind& k) {  // one the running game knows, that fires bullets
    const auto it = g_turretWeapons.find(&k);
    if (it != g_turretWeapons.end()) return it->second;
    uint32_t is = 0;
    for (int dud = 1; dud >= 0 && !is; --dud) {  // the duds only if there is nothing else
        auto good = [&](uint32_t w) { return firesBullets(w) && (!dud || std::find(g_turretDuds.begin(), g_turretDuds.end(), w) == g_turretDuds.end()); };
        for (const uint32_t w : k.w) if (!is && good(w)) is = w;
        for (const char* want : {k.cat, "Pistols", "SMGs", "Assault Rifles", "Rifles", "Shotguns", "Sniper Rifles"})  // its own kind first
            for (const Item& i : g_tabs[WEAPONS].items) {
                if (is) break;
                if (i.ok && !i.special && g_tabs[WEAPONS].cats[size_t(i.cat)] == want && good(uint32_t(i.key))) is = uint32_t(i.key);
            }
    }
    const Item* const i = is ? itemOf(WEAPONS, is) : nullptr;
    logf("turret: %s shoots with %08X%s%s", k.name, is, i && !hidden(*i) ? ", " : "", i && !hidden(*i) ? i->name.c_str() : "");
    return g_turretWeapons[&k] = is;
}
struct Landing { uint32_t w = 0; int shots = 0, looks = 0, landed = 0, tries = 0; bool told = false; };  // for the log: do the bullets of a kind land?
Landing g_landing[kTurretGunCount];
int g_turretShots = 0;  // this frame: there is an end to it
bool g_turretAimed = false;  // looked up this frame
void turretShoots(const Device& d, const Vector3& from, const Vector3& way, bool own, ULONGLONG t) {
    const GunKind& k = gunOf(d);
    const Axes a = standing(way, vec(0, 0, 1));
    const float wide = within(d.s[3], 0, 15) / kDegrees;
    auto strays = [&](float most) { const float r = std::tan(most) * std::sqrt(dice()), h = dice() * 6.2832f; return unit(way + a.r * (r * std::cos(h)) + a.f * (r * std::sin(h))); };
    if (k.flies > 0) {
        const size_t theirs_ = size_t(std::count_if(g_rockets.begin(), g_rockets.end(), [](const Rocket& r) { return !r.own; }));
        if (own ? g_rockets.size() - theirs_ >= kMostRockets : theirs_ >= kMostTheirs) return;
        if (own) {  // all your turrets together: no more blasts than a friend's game lets in (hearBoom)
            static float left = 12;
            static ULONGLONG at = 0;
            left = std::min(12.f, left + float(t - std::min(t, at)) * .01f), at = t;
            if (left < 1) return;
            left -= 1;
        }
        const Entity root = rootOf(d.e);
        const Vector3 rides = exists(root) ? speedOf(root) : vec(0, 0, 0);  // it has the speed of what it leaves from
        std::vector<Entity> past = own ? tiedTo(d.e) : std::vector<Entity>{};
        for (const Entity& e : {Entity(d.e), root, Entity(me())}) if (e.valid() && !has(past, e)) past.push_back(e);
        g_rockets.push_back({from, strays(wide) * k.flies + (finite(rides) && size(rides) < 150 ? rides : vec(0, 0, 0)), k.falls, within(.5f + d.s[2] / 22.f, .5f, 10.f), own, d.e, t, past, {}});
        if (size(from - g_view.eye) < 40) sounds::play(sounds::WHOOSH);
        shineAt(from, .8f, 1.f);
        return;
    }
    const uint32_t w = turretWeapon(k);
    if (!w) return;
    for (int i = 0; i < k.pellets && g_turretShots < 40; ++i, ++g_turretShots) {
        const Vector3 to = from + strays(k.pellets > 1 ? std::max(wide, .05f) : wide) * 250.f;
        // after the weapon's owner: TRUE its trail, -1 its own reach, FALSE, the one it passes through, and last one the game may aim at (as in its _NEW): none
        MISC::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(from, to, own ? std::max(1, int(d.s[2] / float(k.pellets > 1 ? 3 : 1))) : 0, TRUE, w, own ? Entity(me()) : Entity{}, TRUE, -1.f, FALSE, d.e, Entity{});
    }
    Landing& l = g_landing[&k - kTurretGuns];
    if (l.w != w) l = Landing{w, 0, 0, 0, l.tries, l.told};
    ++l.shots;
    shineAt(from, .35f + .2f * dice(), 1.f);
    glowLight(from, 255, 200, 120, 6, 6);
}
Vector3 turretAim(const Device& d, const Vector3& from, const Vector3& way) {  // where you aim, if that isn't behind it or the thing it stands on
    static Hit h;
    if (!g_turretAimed) g_turretAimed = true, h = aim(250.f);
    const Vector3 to = h.any && h.e.valid() && rootOf(h.e) == rootOf(d.e) ? g_view.from + g_view.dir * 250.f : h.at;
    return size(to - from) > 1.5f ? unit(to - from) : way;
}
void turretTurns(Device& d, const Vector3& to, ULONGLONG t) {  // the gun itself, a few times a second: friends see that too
    if (t < d.seen || (isPed(rootOf(d.e)))) return;
    const GunLook& l = lookOf(d);
    const Axes is = axesOf(d.e);
    Link* on = nullptr;
    for (Link& w : g_links) if (w.kind == L_WELD && w.a == d.e) on = &w;
    if (on && (on->look || !exists(on->b))) return;
    if (!on && !has(g_frozen, d.e)) return;
    if (!d.stood) d.stood = true, d.up = on ? inside(is, axesOf(on->b)).u : is.u;  // as somebody put it there: on that side of what carries it
    const Vector3 up = on ? axesOf(on->b).out(d.up) : d.up;
    const Axes flat = turretLies(l, up, to);
    const Vector3 barrel = flat.out(l.way), tip = cross(barrel, to);
    const float s = size(tip);
    const Axes want = l.flat || s < 1e-4f ? flat : turned(flat, tip * (std::atan2(s, dot(barrel, to)) / s));  // up or down as well
    if (size(turnTo(is, want)) < .06f) return;
    d.seen = t + 150;
    if (on) on->way = inside(want, axesOf(on->b)), stick(*on);
    else ENTITY::SET_ENTITY_ROTATION(d.e, angles(want), 2, TRUE);
}
void turretLands(const Device& d, const GunKind& k, const Vector3& from, const Vector3& way) {  // for the log, while its key is held: do its bullets land?
    Landing& ld = g_landing[&k - kTurretGuns];  // the game keeps where bullets hit for this frame and the one before: look every frame
    if (ld.told || !ld.w || !ld.shots) return;
    const Hit h = fall::ray(from, from + way * 200.f, d.e);
    if (!h.any) return;  // into the sky: nothing to say yet
    ++ld.looks;
    const float off = std::tan(std::max(within(d.s[3], 0, 15) / kDegrees, k.pellets > 1 ? .05f : 0.f));
    if (MISC::HAS_BULLET_IMPACTED_IN_AREA(h.at, 3.f + size(h.at - from) * off, FALSE, FALSE)) ++ld.landed;
    if (ld.landed >= 2) { ld.told = true; logf("turret: %s: the bullets land (%08X)", k.name, ld.w); return; }
    if (ld.looks < 45 || ld.shots < 8) return;
    if (++ld.tries > 3) { ld.told = true; logf("turret: %s: still no bullets land; it keeps %08X", k.name, ld.w); return; }
    logf("turret: %s: no bullets land with %08X: trying another", k.name, ld.w);
    g_turretDuds.push_back(ld.w);
    g_turretWeapons.erase(&k);
    ld = Landing{0, 0, 0, 0, ld.tries, false};
}
void turret(Device& d, ULONGLONG t) {
    const GunKind& k = gunOf(d);
    const GunLook& l = lookOf(d);
    const bool own = !theirs(d.e);  // not who moves it: a friend's that you hold is still theirs
    const Vector3 from = outOf(d.e, l.muzzle);
    Vector3 way = axesOf(d.e).out(unit(l.way));
    if (own && !follows(d.e) && d.s[4] > .5f && size(from - g_view.eye) < 150.f) {
        const Vector3 to = turretAim(d, from, way);
        turretTurns(d, to, t);
        way = to;
    }
    if (!d.dir) return;
    if (own && k.flies <= 0) turretLands(d, k, from, way);
    const ULONGLONG gap = ULONGLONG(1000 / within(d.s[1], .2f, k.most));
    if (t < d.fuse) return;
    if (t - d.fuse > gap) d.fuse = t;  // just begun
    for (int i = 0; i < 4 && t >= d.fuse; ++i, d.fuse += gap) turretShoots(d, from, way, own, t);
}
