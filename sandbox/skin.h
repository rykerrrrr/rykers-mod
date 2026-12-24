// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tool Skin: another of the game's own looks for a vehicle, a person or a prop. Included by menu.h after resize.h, inside its namespace.
//
// What the game has for it (ag\skintool\FIND.md: each command, and how it was proven):
// - A vehicle has no livery number in this game. Its look (paint, trim, livery, a police car's department) is a preset of its mod kit, a list of parts.
//   0xC16C62D9131B10A7 gives the presets of its kit, 0x6641A3E95C5A9BCF puts one on, 0xA94B764BC661FD57 gives the parts on it: Kerosene uses all three
//   in game (vehpresets.cpp). Three presets take the body off with them (Kerosene, in game): never those. A preset can bring a tracker: police.h takes it off.
// - A person: the whole looks of their model, put on by RykersOutfits.asi (RykersSkins, RykersSkin; addon\skins.h). Never you, a friend, Jason, Lucia, a suit or
//   a zombie: those are RykersOutfits'.
// - A prop: its colour number (SET_OBJECT_TINT_INDEX), as with the tool Colour. How many a prop has, the game doesn't say: the number goes round at 32,
//   or as soon as the game doesn't keep one.
// Left: the next one, right: the one before, R: back to how it came. A prop's colour goes to friends with the rest of it (things.h); a vehicle's preset and
// a person's look are told (S_SKIN) and put on their copies. The Duplicator and the Dupe Saver keep a vehicle's preset (dupes.h, the line S in a file).
constexpr uint64_t kPresetsOf = 0xC16C62D9131B10A7ull, kPresetOn = 0x6641A3E95C5A9BCFull, kPartsOn = 0xA94B764BC661FD57ull;
constexpr uint32_t kNoBody[] = {0x526BC3A0u, 0x6459677Bu, 0x691E2C3Bu};
constexpr int kMostTints = 32, kMostPresets = 24;
constexpr const char* kOneSkin = "This one has only one skin";
struct Skin {
    Entity e;
    Kind kind = PROP;
    uint32_t now = 0;              // a vehicle: its preset; a person: look + 1; a prop: colour + 1. 0: as it came
    uint32_t was = 0;              // how it came, the same way; 0: not known
    std::vector<uint32_t> parts;   // a vehicle: the parts it came with
    uint32_t paint[4] = {};        // and its paint
};
std::vector<Skin> g_skins;
std::map<uint64_t, int> g_tints;   // a prop's model: how many colours it has, when seen
ULONGLONG g_skinBusy = 0;  // a change runs on the worker fiber until then
bool skinBusy() { return GetTickCount64() < g_skinBusy; }
Skin* skinOf(const Entity& e) {
    for (Skin& s : g_skins) if (s.e == e) return &s;
    return nullptr;
}
std::string skinSays(int at, int of) {
    char m[40];
    if (of > 0) snprintf(m, sizeof m, "Skin %d of %d", at, of);
    else snprintf(m, sizeof m, "Skin %d", at);
    return m;
}

// ---- Vehicles -------------------------------------------------------------------------------------------------------------
std::vector<uint32_t> hashList(uint64_t native, const Entity& e) {  // the game hands back its own list: in the first cell, the count at +0x10, hashes from +0x28
    std::vector<uint32_t> out;
    if (!exists(e) || !nativeExists(native)) return out;
    alignas(16) uint64_t buf[8] = {};
    vh::invoke<void>(native, e, reinterpret_cast<Any>(buf));
    const uint64_t list = buf[0];
    if (!readable(list, 0x28)) return out;
    const uint64_t n = *reinterpret_cast<const uint64_t*>(list + 0x10);
    if (!n || n > 1024 || !readable(list + 0x28, size_t(n) * 4)) return out;
    for (uint64_t i = 0; i < n; ++i)
        if (const uint32_t h = reinterpret_cast<const uint32_t*>(list + 0x28)[i]) out.push_back(h);
    return out;
}
std::vector<uint32_t> presetsOf(const Entity& car) {
    std::vector<uint32_t> v = hashList(kPresetsOf, car);
    v.erase(std::remove_if(v.begin(), v.end(), [](uint32_t p) { return std::find(std::begin(kNoBody), std::end(kNoBody), p) != std::end(kNoBody); }), v.end());
    if (v.size() > size_t(kMostPresets)) v.resize(kMostPresets);
    return v;
}
bool presetFits(const Entity& car, uint32_t preset) {  // a preset from a file or a friend: only one the game lists for this vehicle
    const std::vector<uint32_t> v = presetsOf(car);
    return preset && std::find(v.begin(), v.end(), preset) != v.end();
}
std::vector<uint32_t> partsOf(const Entity& car) {  // sorted, without trackers: police.h takes those off
    std::vector<uint32_t> v = hashList(kPartsOn, car);
    v.erase(std::remove_if(v.begin(), v.end(), [](uint32_t p) { return std::find(std::begin(kTrackers), std::end(kTrackers), p) != std::end(kTrackers); }), v.end());
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
int alike(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {  // both sorted: the more the same and the fewer not, the higher
    int both = 0;
    for (size_t i = 0, k = 0; i < a.size() && k < b.size();)
        if (a[i] == b[k]) ++both, ++i, ++k;
        else if (a[i] < b[k]) ++i;
        else ++k;
    return 2 * both - int(a.size()) - int(b.size());  // 0: the same
}
void presetOn(const Entity& car, uint32_t preset, bool own) {
    if (!exists(car) || !preset || !nativeExists(kPresetOn) || std::find(std::begin(kNoBody), std::end(kNoBody), preset) != std::end(kNoBody)) return;
    const bool wails = VEHICLE::IS_VEHICLE_SIREN_ON(car) != FALSE;
    vh::invoke<void>(kPresetOn, car, uint64_t(preset));
    if (wails) vh::invoke<void>(0xBF8DB1700AE93DC1ull, car, TRUE);  // SET_VEHICLE_SIREN: a new part turns it off
    if (own && std::none_of(g_clean.begin(), g_clean.end(), [&](const Clean& c) { return c.car == car; })) cleanCar(car);
}
void paintBack(const Entity& car, const uint32_t* paint) {
    for (int k = 0; k < 4; ++k) if (paint[k] && isPaint(paint[k], kPaints[k])) paintIt(car, kPaints[k], paint[k]);
}
Skin& skinNew(const Entity& e, Kind kind) {  // how it is before the tool's first change
    if (Skin* s = skinOf(e)) return *s;
    g_skins.erase(std::remove_if(g_skins.begin(), g_skins.end(), [](const Skin& s) { return !exists(s.e); }), g_skins.end());
    Skin s;
    s.e = e;
    s.kind = kind;
    if (kind == CAR) {
        s.parts = partsOf(e);
        for (int k = 0; k < 4; ++k) { const uint32_t p = paintIn(e, kPaints[k]); s.paint[k] = p == 1u ? 0 : p; }
    } else if (kind == PROP) s.was = uint32_t(OBJECT::GET_OBJECT_TINT_INDEX(e) & 255) + 1;
    g_skins.push_back(s);
    return g_skins.back();
}
void skinCar(const Entity& car, int dir) {
    const std::vector<uint32_t> list = presetsOf(car);
    const int n = int(list.size());
    if (n <= 1) return notify(kOneSkin);  // the one it has is on already: nothing to change
    Skin& s = skinNew(car, CAR);
    auto at = [&](uint32_t p) { return int(std::find(list.begin(), list.end(), p) - list.begin()); };
    int i = s.now ? at(s.now) : s.was ? at(s.was) : n;
    i = i >= n ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
    presetOn(car, list[size_t(i)], true);
    s.now = list[size_t(i)];
    logf("skin: vehicle %016llX preset %08X (%d of %d)", static_cast<unsigned long long>(keyOf(car)), s.now, i + 1, n);
    notify(skinSays(i + 1, n).c_str());
}
// The preset whose parts are these, or the nearest: each is put on in turn and looked at. Worker fiber. *exact: they are the same.
uint32_t presetLike(const Entity& car, const std::vector<uint32_t>& parts, bool* exact) {
    *exact = false;
    uint32_t best = 0;
    int most = -1000000;
    for (const uint32_t p : presetsOf(car)) {
        if (!exists(car)) return 0;
        presetOn(car, p, false);
        WAIT(0);
        if (!exists(car)) return 0;
        const int a = alike(partsOf(car), parts);
        if (a > most) most = a, best = p;
        if (a == 0) return *exact = true, p;
    }
    if (best && exists(car)) presetOn(car, best, false), WAIT(0);
    return best;
}
void carBack(const Entity& car) {  // R
    g_skinBusy = GetTickCount64() + 15000;
    g_builds.push_back([car] {
        g_skinBusy = GetTickCount64() + 15000;
        Skin* s = skinOf(car);
        if (!s || !exists(car)) return void(g_skinBusy = 0);
        const uint32_t was = s->was;  // s may move while this waits: a prop's Skin is added on the other side
        bool exact = was != 0;
        const std::vector<uint32_t> parts = s->parts;
        uint32_t paint[4];
        memcpy(paint, s->paint, sizeof paint);
        const uint32_t p = was ? (presetOn(car, was, false), WAIT(0), was) : presetLike(car, parts, &exact);
        g_skinBusy = 0;
        if (!exists(car) || !(s = skinOf(car))) return;
        if (!p) return notify("The game has no other looks for this vehicle");
        if (exact) s->was = p;
        s->now = p;
        presetOn(car, p, true);
        paintBack(car, paint);
        exact = exact || alike(partsOf(car), parts) == 0;  // the paint is parts too
        notify(exact ? "Skin: as it came" : "Skin: as near to how it came as the game allows");
    });
}

// ---- People -------------------------------------------------------------------------------------------------------------
using SkinsFn = int (*)(uint64_t, uint64_t, int);
using SkinFn = const char* (*)(uint64_t, uint64_t, int);
bool notThem(const Entity& e) {  // they keep their own looks
    return e == me() || PED::IS_PED_A_PLAYER(e) || friendAt(e) >= 0 || has(zombieList(GetTickCount64()), e);
}
void skinPerson(const Entity& p, int dir, bool back) {  // back: R
    if (skinBusy()) return notify("One moment, the last one is still changing");
    if (!fromOutfits<SkinsFn>("RykersSkins") || !fromOutfits<SkinFn>("RykersSkin")) return notify("People's looks need " RYKERS_OUTFITS_NEW " in the mods folder");
    if (!back && !adopt(p)) return;
    g_skinBusy = GetTickCount64() + 15000;
    g_builds.push_back([p, dir, back] {
        g_skinBusy = GetTickCount64() + 15000;
        struct Done { ~Done() { g_skinBusy = 0; } } done;
        const auto count = fromOutfits<SkinsFn>("RykersSkins");  // looked up each time: Insert loads it anew
        const auto put = fromOutfits<SkinFn>("RykersSkin");
        if (!count || !put || !exists(p) || fallen(p)) return;
        const int n = count(p.a, p.b, 0);
        if (n == -2) return notify("They keep their own looks");
        if (n == -3) return notify("This game version isn't supported");
        if (n <= 1) return notify(kOneSkin);
        const Skin* s = skinOf(p);
        const uint32_t now = s ? s->now : 0, was = s ? s->was : 0;  // count may wait, and g_skins move meanwhile
        int i;
        if (back) {
            i = count(p.a, p.b, 2);
            if (i < 0 && was) i = int(was) - 1;
            if (i < 0) return notify("Which look was theirs isn't known yet: go through all of theirs once, then R knows");
        } else {
            i = now ? int(now) - 1 : count(p.a, p.b, 1);
            i = i < 0 || i >= n ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
        }
        if (const char* why = put(p.a, p.b, i)) return logf("skin: a person's look %d of %d: %s", i + 1, n, why), notify((std::string("Their look: ") + why).c_str());
        if (!exists(p)) return;
        Skin& k = skinNew(p, PERSON);
        k.now = uint32_t(i + 1);
        if (back) k.was = k.now;
        notify(back ? "Skin: as they came" : skinSays(i + 1, n).c_str());
    });
}

// ---- Props ----------------------------------------------------------------------------------------------------------------
void skinProp(const Entity& e, int dir) {
    Skin& s = skinNew(e, PROP);
    const uint64_t key = keyOf(e);
    const auto known = g_tints.find(key);
    int most = known == g_tints.end() ? kMostTints : known->second;
    int i = int(OBJECT::GET_OBJECT_TINT_INDEX(e) & 255);
    for (int tries = 0; tries < kMostTints; ++tries) {
        i = i + dir >= most ? 0 : i + dir < 0 ? most - 1 : i + dir;
        OBJECT::SET_OBJECT_TINT_INDEX(e, i);
        if ((OBJECT::GET_OBJECT_TINT_INDEX(e) & 255) == i) break;
        most = g_tints[key] = std::max(1, i);  // the game didn't keep it: there are only so many
        if (dir > 0) i = -1;
    }
    s.now = uint32_t(i + 1);
    const int of = g_tints.count(key) ? g_tints[key] : 0;
    notify(of == 1 ? kOneSkin : skinSays(i + 1, of).c_str());
}

// ---- The tool -------------------------------------------------------------------------------------------------------------
bool skinMay(const Entity& e) {  // says why not
    if (counts::holds()) return notify("Not while Autosave is on: the game saves for real then"), false;
    if (!exists(e)) return notify("Click on a vehicle, a person or a thing"), false;
    if (isPed(e) && notThem(e)) return notify(friendAt(e) >= 0 ? "Friends pick their own looks" : "They keep their own looks"), false;
    if (!mayTouch(e)) return notify(notThat(e).c_str()), false;
    return true;
}
void skinClick(const Hit& h, bool left) {  // tools.h
    if (!h.any || !h.e.valid()) return notify("Click on a vehicle, a person or a thing");
    const Entity on = h.e;  // a thing stuck on a vehicle is a thing of its own
    if (!skinMay(on)) return;
    const int dir = left ? 1 : -1;
    if (isPed(on)) return skinPerson(on, dir, false);
    if (isCar(on)) return skinBusy() ? notify("One moment, the last one is still changing") : skinCar(on, dir);
    skinProp(on, dir);
}
bool skinR() {  // R: as it came. False: nothing of the tool there, so R does what it does with every tool
    if (g_tool != T_SKIN || counts::holds()) return false;
    const Hit h = aim(100.f);
    if (!h.any || !h.e.valid()) return false;
    const Entity e = h.e;
    Skin* s = skinOf(e);
    if (!s || !s->now || !mayTouch(e)) return false;
    if (skinBusy()) return notify("One moment, the last one is still changing"), true;
    if (s->kind == CAR) carBack(e);
    else if (s->kind == PERSON) skinPerson(e, 0, true);
    else {
        OBJECT::SET_OBJECT_TINT_INDEX(e, int(s->was ? s->was - 1 : 0));
        s->now = 0;
        notify("Skin: as it came");
    }
    return true;
}

// ---- Dupes (dupes.h) ------------------------------------------------------------------------------------------------------
void skinRead(const Entity& car, uint32_t* preset, uint32_t* paint, std::vector<uint32_t>* parts) {  // what a copy of it needs
    const Skin* s = skinOf(car);
    *preset = s ? s->now ? s->now : s->was : 0;
    for (int k = 0; k < 4; ++k) { const uint32_t p = paintIn(car, kPaints[k]); paint[k] = p == 1u ? 0 : p; }
    *parts = partsOf(car);
}
void skinPut(const Entity& car, uint32_t preset, const uint32_t* paint, const std::vector<uint32_t>& parts) {  // worker fiber, on a vehicle just made
    if (!exists(car)) return;
    if (preset && !presetFits(car, preset)) logf("skin: a dupe's preset %08X isn't one of this vehicle's", preset), preset = 0;
    if (!preset && (parts.empty() || alike(partsOf(car), parts) == 0)) return;  // the game made it so again
    bool exact = false;
    if (!preset) preset = presetLike(car, parts, &exact);
    if (!preset || !exists(car)) return;
    presetOn(car, preset, true);
    paintBack(car, paint);
    Skin& s = skinNew(car, CAR);
    s.now = s.was = preset;  // as it came, here: so R keeps it so
}

// ---- Friends --------------------------------------------------------------------------------------------------------------
struct SkinSaid { uint32_t is = 0; uint8_t life = 0; ULONGLONG again = 0; } g_skinSaid[kShared];
struct SkinHeard { uint32_t is = 0; uint8_t life = 0; Kind kind = PROP; bool has = false, done = false; int tries = 0; ULONGLONG next = 0; Entity on; } g_skinHeard[net::kSlots][kShared];
void tellSkins(ULONGLONG t) {
    net::Out o;
    int n = 0;
    for (const Skin& s : g_skins) {
        if (s.kind == PROP || !s.now || !exists(s.e) || n >= 40) continue;
        const Ref r = refOf(s.e);
        if (r.who != kOwn || r.slot >= kShared || !g_own[r.slot].in || !(g_own[r.slot].e == s.e)) continue;
        SkinSaid& p = g_skinSaid[r.slot];
        const uint8_t life = g_own[r.slot].life;
        const bool news = p.is != s.now || p.life != life;
        if (news) p.is = s.now, p.life = life, p.again = 0;
        if (t < p.again) continue;
        p.again = t + (news ? 1400 : 9000);
        o.put(uint8_t(r.slot)).put(life).put(uint8_t(s.kind)).put(s.now);
        ++n;
    }
    if (!o.b.empty()) say(S_SKIN, o);
}
bool hearSkins(int from, net::In in) {  // things.h
    while (in.n) {
        const uint8_t slot = in.get<uint8_t>(), life = in.get<uint8_t>(), kind = in.get<uint8_t>();
        const uint32_t is = in.get<uint32_t>();
        if (!in.ok || slot >= kShared || (kind != CAR && kind != PERSON) || (kind == PERSON && is > 255)) return false;
        SkinHeard& k = g_skinHeard[from][slot];
        if (k.has && k.life == life && k.is == is) continue;
        k = SkinHeard{is, life, Kind(kind), true, false, 0, 0, Entity{}};
    }
    return true;
}
void skinCopies(ULONGLONG t) {
    int done = 0;
    for (int w = 0; w < net::kSlots; ++w)
        for (int i = 0; i < kShared && done < 2; ++i) {
            SkinHeard& k = g_skinHeard[w][i];
            const Copy& c = g_copies[w][i];
            if (!k.has || !k.is || !c.in || c.kind != k.kind || c.life != k.life || c.busy || !exists(c.e)) continue;
            if (!(k.on == c.e)) k.on = c.e, k.tries = 0, k.done = false, k.next = t + 400;
            if (k.done || k.tries >= 3 || t < k.next) continue;
            ++k.tries, ++done;
            k.next = t + 2500;
            const Entity e = c.e;
            if (k.kind == CAR) {
                if (presetFits(e, k.is)) presetOn(e, k.is, false);
                else logf("skin: a friend's vehicle, preset %08X isn't one of this copy's", k.is);
                k.done = true;
            }
            else if (!skinBusy() && fromOutfits<SkinFn>("RykersSkin")) {
                const int look = int(k.is) - 1;
                g_skinBusy = GetTickCount64() + 15000;
                g_builds.push_back([e, look, w, i] {
                    g_skinBusy = GetTickCount64() + 15000;
                    struct Done { ~Done() { g_skinBusy = 0; } } done;
                    const auto put = fromOutfits<SkinFn>("RykersSkin");
                    const char* why = !put ? RYKERS_OUTFITS " isn't there" : exists(e) ? put(e.a, e.b, look) : "gone";
                    if (!why && g_skinHeard[w][i].on == e) g_skinHeard[w][i].done = true;
                    else if (why) logf("skin: a friend's person, look %d: %s", look + 1, why);
                });
            }
        }
}
void skinTick(ULONGLONG t) {  // each frame
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 250;
    if (together() && !g_double) tellSkins(t), skinCopies(t);
}
void forgetSkins(int who) { for (SkinHeard& k : g_skinHeard[who]) k = SkinHeard{}; }  // things.h: somebody new there
void skinsHeardOver() {  // hurt.h: alone again
    for (auto& s : g_skinSaid) s = SkinSaid{};
    for (int w = 0; w < net::kSlots; ++w) forgetSkins(w);
}
void skinsOver() {  // tools.h: the end of the sandbox
    g_skins.clear();
    g_tints.clear();
    skinsHeardOver();
    g_skinBusy = 0;
}
