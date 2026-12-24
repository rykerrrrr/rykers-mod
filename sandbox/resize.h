// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The Resize tool: people and players get bigger and smaller. Included by menu.h after peers.h, inside its namespace. Build 1.0.2.1 only.
//
// How the game sizes a person (read from the program; nothing of it has run in the game yet): there is no command that takes a size, but
// every person has one. Their looks part (found from the number at person +0x9C by the function at 0x4E726B0, as the wetness commands do) keeps the
// size at +0x30, a second one at +0x34 that the game's own animations and seats put in its place for a while (bit 1 of +0x10 says it counts, +0x38 to
// +0x44 fade it in), and its owner at +8. The function at 0x29688F0 (looks, size) is the game's own setter: it writes +0x30 and, if that changed, goes on
// into 0x2968910, which puts size - 1 into the fourth number of the second and third row of the person's matrix (+0x5C, +0x6C) through the game's
// set-matrix call, rebuilds their capsule (0xDD2000), and queues the physics shape and the height for the animations. It skips all that while they are
// limp. Who calls the setter in the game: copying a person onto another (0x24A638C), and the two commands that give a height in centimetres
// (0x895DCFB4698674C9) or feet and inches (0xE87223F8BC3B8547) from a table of the game's data. The command _GET_PED_HEIGHT (0x8DEE048BE2B6E330) is the
// model's height times that size (0x7DF8D0), so it tells whether the game took it. 0x526E340 is what every ped command starts with: reference to person.
//
// So the mod calls the game's own three functions, as the two height commands do, on the script thread, after checking that the program is 1.0.2.1 and
// that the bytes at each of them are the ones read. Nothing is written into the game's memory by the mod itself. The first try of all is written to
// Rykers\resize.txt beforehand: if the game went down right after it, it is never tried again.
//
// Each game sizes only its own people and its own player; a click on a friend's goes to that friend's game (S_SIZE). The size goes along with the rest
// of them (describe() in things.h, State::size), so everybody shows it, also who joins later. Sizes go back when sandbox ends.
constexpr float kSizeLo = .2f, kSizeHi = 10.f, kSizeSteps = 30.f;  // steps a second while a button is held: twice as big in about 1.5 s
constexpr uint8_t kBodySlot = 255;                                  // S_SIZE: not one of their things, but they themselves
constexpr float kMySizes[] = {.3f, .6f, 1.f, 2.5f, 6.f};            // Tiny, Small, Normal, Big, Giant
float sizeOfStep(float b) { return b < 1 ? 1.f : kSizeLo * std::pow(kSizeHi / kSizeLo, (std::min(b, 255.f) - 1) / 254.f); }  // 0: normal
float stepOfSize(float f) { return within(1 + 254 * std::log(within(f, kSizeLo, kSizeHi) / kSizeLo) / std::log(kSizeHi / kSizeLo), 1, 255); }
uint8_t sizeByte(float f) { return std::fabs(f - 1) < .004f ? 0 : uint8_t(std::lround(stepOfSize(f))); }

// ---- The game's side ------------------------------------------------------------------------------------------------------
constexpr uint64_t kPedOfRva = 0x526E340, kLooksRva = 0x4E726B0, kSizeSetRva = 0x29688F0, kSizeUseRva = 0x2968910;
const uint8_t kPedOfSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48, 0x89, 0xC6, 0x48, 0x8B, 0x00, 0xBA, 0x59, 0x16, 0x82, 0x94, 0x48, 0x89, 0xF1, 0xFF, 0x50, 0x08};
const uint8_t kLooksSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x01, 0xC8, 0xD4, 0x05, 0x48, 0x8B, 0x05, 0x06, 0xC8};
const uint8_t kSizeSetSig[] = {0xC5, 0xFA, 0x10, 0x41, 0x30, 0xC5, 0xF8, 0x2E, 0xC1, 0x75, 0x02, 0x7B, 0x0A, 0xC5, 0xFA, 0x11, 0x49, 0x30, 0xE9, 0x09, 0x00, 0x00, 0x00, 0xC3};
const uint8_t kSizeUseSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xF0, 0x00, 0x00, 0x00, 0xC5, 0xF8, 0x29, 0xB4, 0x24, 0xE0, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x71, 0x08, 0x48, 0x89, 0xCF, 0x48, 0x83, 0xE6, 0xF0, 0x8B, 0x8E};
struct SizeIs { float is = 0; bool shown = false, busy = false; };  // shown: it is in their matrix too; busy: the game has its own size on them right now
const char* g_sizeWhy = "";
bool sizeKnown() {
    static int known = 0;
    if (!known) known = usable() && same(kPedOfRva, kPedOfSig, sizeof kPedOfSig) && same(kLooksRva, kLooksSig, sizeof kLooksSig) && same(kSizeSetRva, kSizeSetSig, sizeof kSizeSetSig) && same(kSizeUseRva, kSizeUseSig, sizeof kSizeUseSig) ? 1 : -1;
    return known > 0;
}
uint64_t looksOf(const Entity& e, uint64_t* ped) {  // 0: not a person the program knows this way
    g_sizeWhy = "this game version isn't known";
    if (!sizeKnown()) return 0;
    alignas(16) Entity ref = e;
    *ped = reinterpret_cast<uint64_t (*)(const Entity*)>(g_base + kPedOfRva)(&ref);
    g_sizeWhy = "the game has no person for that";
    if (!*ped || (*ped & 15) || !readable(*ped, 0xA0)) return 0;
    const uint64_t looks = reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kLooksRva)(*reinterpret_cast<const uint32_t*>(*ped + 0x9C));
    g_sizeWhy = "they have no looks part";
    if (!looks || !readable(looks, 0x50)) return 0;
    g_sizeWhy = "the looks part isn't theirs";
    return (*reinterpret_cast<const uint64_t*>(looks + 8) & ~15ull) == *ped ? looks : 0;
}
bool sizeRead(const Entity& e, SizeIs* s) {
    uint64_t ped = 0;
    const uint64_t looks = looksOf(e, &ped);
    if (!looks) return false;
    s->is = *reinterpret_cast<const float*>(looks + 0x30);
    s->busy = (*reinterpret_cast<const uint8_t*>(looks + 0x10) & 1) != 0;
    s->shown = std::fabs(*reinterpret_cast<const float*>(ped + 0x5C) + 1 - s->is) < .003f * s->is && std::fabs(*reinterpret_cast<const float*>(ped + 0x6C) + 1 - s->is) < .003f * s->is;
    g_sizeWhy = "their size isn't a size";
    return std::isfinite(s->is) && s->is > .02f && s->is < 50;
}
bool sizeWrite(const Entity& e, float to) {
    uint64_t ped = 0;
    const uint64_t looks = looksOf(e, &ped);
    if (!looks) return false;
    reinterpret_cast<void (*)(uint64_t, float)>(g_base + kSizeSetRva)(looks, to);
    return true;
}

// ---- Who has which size ---------------------------------------------------------------------------------------------------
struct Sized {
    Entity e;
    float base = 1, want = 1, is = 1;  // base: what the game had for them. want and is: times that
    float head = 0, ground = 0;        // before: the head over their middle, their middle over the ground
    bool far_ = false;                 // a friend's: only shown here
    int lifts = 0, tries = 0;
    ULONGLONG next = 0, since = 0;
};
std::vector<Sized> g_sized;
struct { int works = 0; bool asked = false, bones = false; ULONGLONG sure = 0; } g_rs;  // works: -1 this game doesn't
Sized* sized(const Entity& e) {
    for (Sized& s : g_sized) if (s.e == e) return &s;
    return nullptr;
}
bool sizeFile(const char* put) {  // true: the last first try never came back
    if (put) {
        if (FILE* f = file(L"Rykers\\resize.txt", L"wb")) fputs(put, f), fclose(f);
        return false;
    }
    char b[16] = "";
    if (FILE* f = file(L"Rykers\\resize.txt", L"rb")) fgets(b, sizeof b, f), fclose(f);
    return !strncmp(b, "trying", 6);
}
void sizeNo(const char* why, bool tell = true) {  // tell: it was you who tried
    if (g_rs.works < 0) return;
    g_rs.works = -1;
    logf("resize: this game doesn't take sizes: %s", why);
    if (tell) notify("This game doesn't let me resize people");
}
bool onFoot(const Entity& e) { return !PED::IS_PED_IN_ANY_VEHICLE(e, FALSE, FALSE, FALSE) && !PED::IS_PED_RAGDOLL(e) && !ENTITY::IS_ENTITY_IN_AIR(e) && !PED::IS_PED_SWIMMING(e); }
bool sizeTo(Sized& s, float to, ULONGLONG t) {  // to: times their own. False: not this time
    SizeIs was, now;
    if (g_rs.works < 0 || !sizeRead(s.e, &was)) return false;
    if (was.busy) return g_sizeWhy = "the game is sizing them itself right now", false;
    if (!g_rs.works) {  // the first one of all
        if (sizeFile(nullptr)) return sizeNo("the game went down right after the first try last time. Delete Rykers\\resize.txt to try again", !s.far_), false;
        sizeFile("trying\n");
        g_rs.sure = t + 1500;
    }
    const float tall = PED::_GET_PED_HEIGHT(s.e), give = s.base * to * (s.is < 0 && (s.tries & 1) ? 1.0004f : 1.f);  // limp last time: the game only looks again when the number changes
    if (!sizeWrite(s.e, give) || !sizeRead(s.e, &now)) return false;
    const float tallNow = PED::_GET_PED_HEIGHT(s.e);
    const bool took = std::fabs(now.is - give) < .002f * give, tells = tall > .05f && std::isfinite(tallNow);
    if (!g_rs.works) {
        const float asked = give / was.is - 1;
        if (!took || (tells && std::fabs(tallNow / tall - 1 - asked) > .3f * std::fabs(asked) + .002f)) {
            sizeWrite(s.e, was.is);
            return sizeNo(took ? "its own height for them didn't follow" : "the number didn't stay", !s.far_), false;
        }
        g_rs.works = 1;
        logf("resize: the game takes sizes: %.3f -> %.3f, its own height for them %.2f m -> %.2f m%s", was.is, now.is, tall, tallNow, now.shown ? "" : ", not in their matrix yet");
    }
    if (!took) return g_sizeWhy = "the number didn't stay", false;
    s.is = now.shown ? to : -1;  // limp: the game puts it on when they get up, and is asked again until then
    ++s.tries;
    return true;
}
bool sizeWant(const Entity& e, float f, bool far_) {  // false: not them
    Sized* s = sized(e);
    f = within(f, kSizeLo, kSizeHi);
    if (!s) {
        SizeIs is;
        if (std::fabs(f - 1) < .004f) return true;
        if (g_rs.works < 0 || counts::holds()) return false;
        if (!sizeRead(e, &is)) {
            if (!far_ && !sizeKnown()) sizeNo(g_sizeWhy);
            else if (!far_) logf("resize: not this one: %s", g_sizeWhy);
            return false;
        }
        g_sized.push_back(Sized{});
        s = &g_sized.back();
        s->e = e;
        s->base = is.is;
        if (!far_ && onFoot(e)) {
            const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
            s->head = headOf(e).z - at.z;
            s->ground = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE);
            if (!(s->ground > .5f && s->ground < 1.5f)) s->ground = 0;
        }
    }
    s->far_ = far_;
    s->want = std::fabs(f - 1) < .004f ? 1.f : f;
    return true;
}
float sizeWanted(const Entity& e) {
    const Sized* const s = sized(e);
    return s ? s->want : 1.f;
}
float sizeShown(const Entity& e) {  // walk.h: how big the game has them right now, times their own
    const Sized* const s = sized(e);
    return s && s->is > 0 ? s->is : 1.f;
}
uint8_t sizeSaid(const Entity& e) {  // for friends: as it shows here right now
    const Sized* const s = sized(e);
    return s && !s->far_ && s->is > 0 ? sizeByte(s->is) : 0;
}
uint8_t mySize() { return sizeSaid(me()); }
void sizeBones(Sized& s) {  // once: what the body itself says. For the log only: the eyes decide
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(s.e, FALSE);
    const float head = headOf(s.e).z - at.z;
    g_rs.bones = true;
    logf("resize: on the body at %.2fx: the head is %.2f m over their middle (was %.2f), their middle %.2f m over the ground (was %.2f)", s.is, head, s.head, ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(s.e, FALSE), s.ground);
}
void sizeGround(Sized& s, bool growing) {  // grown into the ground: up to where their feet stand on it. The game may do that by itself; then this never runs
    if (s.far_ || !s.ground || s.is < 1.1f || s.lifts >= 12 || !onFoot(s.e)) return;
    const float is = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(s.e, FALSE), should = s.ground * s.is;
    if (!std::isfinite(is) || is > should * .88f || is < 0) return;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(s.e, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(s.e, vec(at.x, at.y, at.z + should - is + .02f), FALSE, FALSE, FALSE, 0);
    if (!growing && ++s.lifts == 12) logf("resize: somebody at %.2fx keeps sinking into the ground: left alone now", s.is);
}
void resizeBack() {  // everybody as the game had them
    for (Sized& s : g_sized)
        if (exists(s.e) && std::fabs(s.is - 1) > .001f) sizeTo(s, 1, 0);
    g_sized.clear();
}
void resizeLeaving() {
    resizeBack();
    if (g_rs.sure) g_rs.sure = 0, sizeFile("fine\n");  // the game is still there
    g_rs.works = 0;  // found out anew the next time in sandbox
    g_tools[T_RESIZE].set[0].v = 2;
}
void resizeTick(ULONGLONG t) {
    static ULONGLONG look = 0;
    static float mine = 2;
    if (g_rs.sure && t > g_rs.sure) g_rs.sure = 0, sizeFile("fine\n");
    Setting& pick = g_tools[T_RESIZE].set[0];
    if (counts::holds()) {  // Autosave: the game saves for real, so everybody is as the game had them
        if (!g_sized.empty()) resizeBack();
        mine = pick.v = 2;
        return;
    }
    if (pick.v != mine) {  // one of the set sizes for yourself
        mine = pick.v;
        sizeWant(me(), kMySizes[int(mine) % 5], false);
    }
    if (t >= look) {  // what friends say about theirs and themselves
        look = t + 200;
        if (together())
            for (int w = 0; w < net::kSlots; ++w) {
                const Puppet& p = g_puppets[w];
                if (p.e.valid() && exists(p.e) && (g_net.peers[w].state.size || sized(p.e))) sizeWant(p.e, sizeOfStep(g_net.peers[w].state.size), true);
                for (const Copy& c : g_copies[w])
                    if (c.kind == PERSON && c.e.valid() && exists(c.e) && (c.size || sized(c.e))) sizeWant(c.e, sizeOfStep(c.size), true);
            }
    }
    for (size_t i = g_sized.size(); i-- > 0;) {
        Sized& s = g_sized[i];
        if (!exists(s.e)) { g_sized.erase(g_sized.begin() + i); continue; }
        if (t < s.next) continue;
        const bool in = PED::IS_PED_IN_ANY_VEHICLE(s.e, FALSE, FALSE, FALSE) != FALSE;
        const float to = in && !s.far_ ? within(s.want, .8f, 1.25f) : s.want;  // nobody that doesn't fit a seat
        if (to == 1 ? s.is != 1 : std::fabs(to - s.is) > .003f * to) {  // back to normal: to the number itself
            if (!sizeTo(s, to, t) || s.is < 0) s.next = t + 300;
            else s.since = t, sizeGround(s, true);
            if (g_rs.works < 0) return resizeBack();
        } else if (to == 1 && s.want == 1) { g_sized.erase(g_sized.begin() + i); continue; }
        else if (s.since && t - s.since > 250) {
            sizeGround(s, false);
            if (!g_rs.bones && !s.far_ && s.head > .2f && t - s.since > 600 && (s.is > 1.3f || s.is < .75f) && onFoot(s.e)) sizeBones(s);
            if (t - s.since > 2000) s.since = 0;
        }
    }
}

// ---- The tool -------------------------------------------------------------------------------------------------------------
struct Sizing { bool on = false, self = false; Entity e; int who = -1; uint8_t slot = 0, life = 0; float step = 0; ULONGLONG said = 0, last = 0; bool end = false; } g_sizing;
void sizeFar(int who, uint8_t slot, uint8_t life, uint8_t b, int times) {
    net::Out o;
    o.put(uint8_t(who)).put(slot).put(life).put(b);
    for (int i = 0; i < times; ++i) say(S_SIZE, o);
}
bool hearSize(int from, net::In in) {  // a friend's tool on one of yours, or on you
    const uint8_t who = in.get<uint8_t>(), slot = in.get<uint8_t>(), life = in.get<uint8_t>(), b = in.get<uint8_t>();
    if (!in.ok || (slot >= kShared && slot != kBodySlot)) return false;
    if (who != g_net.slot() || g_double || from < 0) return true;
    if (slot == kBodySlot) {
        if (g_mayCarry && !PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) && !seated()) sizeWant(me(), sizeOfStep(b), false);
        return true;
    }
    const Own& o = g_own[slot];
    if (o.in && o.life == life && o.kind == PERSON && exists(o.e) && !fallen(o.e) && mayTouch(o.e)) sizeWant(o.e, sizeOfStep(b), false);
    return true;
}
bool sizeAim(Sizing* g) {  // whom the tool is on. False: nobody it may be on, and said why
    const Hit h = aim(100.f);
    *g = Sizing{};
    g->e = h.any && h.e.valid() && isPed(h.e) && h.e != me() ? h.e : me();
    g->self = g->e == me();
    const int friend_ = g->self ? -1 : friendAt(g->e);
    const Ref r = refOf(g->e);
    if (g->self) {
        if (PED::IS_PED_IN_ANY_VEHICLE(g->e, FALSE, FALSE, FALSE) || seated()) return notify("Get out first"), false;
        g->step = sizeWanted(g->e);
    } else if (friend_ >= 0) {
        if (g_double) return notify("Your double only copies you: resize yourself"), false;
        if (g_net.peers[friend_].state.flags & kNoCarry) return notify((nameOf(friend_) + " doesn't want to be picked up or resized").c_str()), false;
        g->who = friend_, g->slot = kBodySlot;
        g->step = sizeOfStep(g_net.peers[friend_].state.size);
    } else if (r.who < net::kSlots) {
        const Copy& c = g_copies[r.who][r.slot];
        if (c.kind != PERSON) return false;
        g->who = r.who, g->slot = r.slot, g->life = c.life;
        g->step = sizeOfStep(c.size);
    } else {
        if (!mayTouch(g->e)) return notify(notThat(g->e).c_str()), false;
        if (fallen(g->e)) return notify("Too late for that one"), false;
        if (PED::IS_PED_IN_ANY_VEHICLE(g->e, FALSE, FALSE, FALSE)) return notify("They have to get out first"), false;
        g->step = sizeWanted(g->e);
    }
    g->step = stepOfSize(g->step);
    return true;
}
void resizeHold(bool left, bool right, ULONGLONG t) {  // each frame with the tool gun out
    if (g_tool != T_RESIZE || left == right || t - g_sizing.last > 250) g_sizing.on = false;
    g_sizing.last = t;
    if (g_tool != T_RESIZE || left == right) return;
    if (counts::holds()) {
        if (!g_sizing.on) notify("Not while Autosave is on: the game saves for real then");
        g_sizing.on = true;
        return;
    }
    if (g_rs.works < 0) {
        if (!g_sizing.on) notify("This game doesn't let me resize people");
        g_sizing.on = true;
        return;
    }
    if (!g_sizing.on) {
        const bool ok = sizeAim(&g_sizing);
        g_sizing.on = true, g_sizing.last = t;  // until the button is let go: one word, and the same person however big they get
        g_sizing.end = !ok;
        if (ok && g_sizing.who < 0 && !g_sizing.self && !adopt(g_sizing.e)) g_sizing.end = true;
    }
    Sizing& g = g_sizing;
    if (g.end || (g.who < 0 && !exists(g.e))) return;
    const float was = g.step;
    g.step = within(g.step + (left ? 1 : -1) * kSizeSteps * g_step, 1, 255);
    if (g.step == was) {
        g.end = true;
        return notify(left ? "That's as big as it gets" : "That's as small as it gets");
    }
    if (g.who < 0) {
        if (!sizeWant(g.e, sizeOfStep(g.step), false) && g_rs.works >= 0) g.end = true, notify("I can't resize that one");
        return;
    }
    if (t < g.said) return;
    g.said = t + 70;
    sizeFar(g.who, g.slot, g.life, uint8_t(std::lround(g.step)), 1);
}
bool resizeR() {  // R: normal again. False: nobody there who was resized, so R does what it does with every tool
    Sizing g;
    if (g_tool != T_RESIZE || g_rs.works < 0 || counts::holds()) return false;
    const Hit h = aim(100.f);
    g.e = h.any && h.e.valid() && isPed(h.e) && h.e != me() ? h.e : me();
    const int friend_ = friendAt(g.e);
    const Ref r = refOf(g.e);
    if (friend_ >= 0) {
        if (!g_net.peers[friend_].state.size || (g_net.peers[friend_].state.flags & kNoCarry)) return false;
        sizeFar(friend_, kBodySlot, 0, 0, 3);
    } else if (r.who < net::kSlots) {
        const Copy& c = g_copies[r.who][r.slot];
        if (c.kind != PERSON || !c.size) return false;
        sizeFar(r.who, r.slot, c.life, 0, 3);
    } else {
        if (std::fabs(sizeWanted(g.e) - 1) < .004f) return false;
        sizeWant(g.e, 1, false);
        if (g.e == me()) g_tools[T_RESIZE].set[0].v = 2;
    }
    g_sizing.end = true;
    notify("Normal size again");
    return true;
}
