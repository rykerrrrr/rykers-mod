// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Normal clothes one piece at a time, and whole looks of other people's models, for the sandbox's tab Outfit (sandbox\outfit.h). Included by
// outfits.cpp after keep.h.
//
// Only the natives and routines the suits already use: the pieces are loaded (load), put on (putOn) and taken off (takeOff), and a whole look goes on
// as Lucia's male body does (wearMan). Nothing goes to a wardrobe or the game's inventory, no outfit is held for anybody, and a whole look never goes
// on Jason or Lucia. The sandbox asks for all of it only while sandbox is on, with autosave off.
//
// Slots are the sandbox's sub-tabs: 0 Other, 1 Head, 2 Hair, 3 Tops, 4 Whole Body, 5 Underwear, 6 Legs, 7 Feet, 8 Hands & Wrists, 9 Neck & Belt,
// 10 Armour, 11 Whole Outfits (never a category's); -1 a part of the body, which is never listed and never taken off.
enum { S_OTHER, S_HEAD, S_HAIR, S_TOPS, S_WHOLE, S_UNDER, S_LEGS, S_FEET, S_HANDS, S_NECK, S_ARMOUR, S_LOOKS };
const char* const kSlotWords[] = {"Other", "Head", "Hair", "Tops", "Whole Body", "Underwear", "Legs", "Feet", "Hands & Wrists", "Neck & Belt", "Armour", "Whole Outfits"};
const char* const kSlotHead[] = {"hats", "helmets", "masks", "shades", "goggles", "headphones", "bandanas"};
const char* const kSlotHair[] = {"hair", "beard", "haircaps", "hairaccessories"};
const char* const kSlotTops[] = {"shirts", "tshirts", "tanktops", "sweatshirts", "hoodies", "jackets", "coats", "vests", "gilets"};
const char* const kSlotUnder[] = {"undies", "bras", "lingerie"};
const char* const kSlotNeck[] = {"neckwear", "necklaces", "beltbuckles", "suspenders"};
const char* const kSlotArmour[] = {"armortorso", "armorarm", "armorleg"};
const char* const kSlotBody[] = {"eyebrows"};  // a part of the body as well, beside kPerson
std::vector<uint32_t> g_slotTold;  // categories with no slot that were written in the log
int slotOf(uint32_t cat) {
    if (inList(kPerson, cat) || inList(kSlotBody, cat)) return -1;
    if (inList(kSlotHead, cat)) return S_HEAD;
    if (inList(kSlotHair, cat)) return S_HAIR;
    if (inList(kSlotTops, cat)) return S_TOPS;
    if (inList(kWhole, cat)) return S_WHOLE;
    if (inList(kSlotUnder, cat)) return S_UNDER;
    if (inList(kBottoms, cat)) return S_LEGS;
    if (inList(kOnFeet, cat)) return S_FEET;
    if (inList(kOnHands, cat)) return S_HANDS;
    if (inList(kSlotNeck, cat)) return S_NECK;
    if (inList(kSlotArmour, cat)) return S_ARMOUR;
    if (g_slotTold.size() < 256 && std::find(g_slotTold.begin(), g_slotTold.end(), cat) == g_slotTold.end()) {
        g_slotTold.push_back(cat);
        logf("slots: category %08X has no slot yet: Other", cat);
    }
    return S_OTHER;
}
int leadOfPed(const Ped& p) {
    for (int i = 0; i < kLeads; ++i) if (p.valid() && pedOf(i) == p) return i;
    return -1;
}
// What somebody wears now, as 16-byte records {key.lo 8, key.hi 4, category 4}: no suit, no part of the body, only keys that look like one.
// -1: can't be read now; -2: Lucia in the male body (her clothes there aren't hers). Any frame.
int wornNow(const Ped& p, uint8_t* out, int most) {
    if (!out || most < 0) return -1;
    if (!guardOpen()) return -1;
    std::vector<Worn> now;
    if (!usable() || !here(p) || !wornBy(p, &now)) return -1;
    const int lead = leadOfPed(p);
    if (lead == LUCIA && (g_swap.on || manStays())) {
        const int man = inMan(p, now);
        if (man == 1 || manStays()) return -2;
        if (man < 0) return -1;
    }
    int n = 0, parts = 0;
    for (const Worn& w : now) {
        if (!w.item || isSuit(w.item)) continue;
        if (slotOf(w.cat) < 0) { ++parts; continue; }
        const Key k = w.key.lo ? w.key : Key{w.item, 0};
        if (!goodKey(k) || n >= most) continue;
        memcpy(out + n * 16, &k.lo, 8);
        memcpy(out + n * 16 + 8, &k.hi, 4);
        memcpy(out + n * 16 + 12, &w.cat, 4);
        ++n;
    }
    static Ped told;
    if (!(told == p)) {
        told = p;
        logf("slots: worn now on %s: %d pieces, %d body parts left out", lead < 0 ? "another person" : g_leads[lead].name, n, parts);
    }
    return n;
}
const Worn* wornItem(const std::vector<Worn>& v, uint32_t item) {
    for (const Worn& w : v) if (w.item == item) return &w;
    return nullptr;
}
// Why not on Jason or Lucia now; null: go ahead. Somebody else may always.
const char* slotsBlocked(int lead, const Ped& p, const std::vector<Worn>& now) {
    if (lead < 0) return nullptr;
    if (suitOnHim(now)) return "take the " W_SUIT " off first: Outfit, " W_TAB_SUITS ", Own Clothes";
    if (lead == LUCIA && (manStays() || inMan(p, now) != 0)) return "pick Herself first: Player Model, " W_TAB_BODY;
    return nullptr;
}
// After a piece went on or came off Jason or Lucia (no suit on): these are the clothes from before now, so Own Clothes and the suits' way back bring
// them, and keepWatch finds nothing to undo. Only the list of this side (sandbox or story, keep.h) changes; the story's waits in g_storyBefore.
void slotsBefore(int lead, const Ped& p) {
    std::vector<Worn> now;
    if (!guardOpen() || lead < 0 || !wornBy(p, &now) || suitOnHim(now)) return;
    std::vector<Worn> v;
    for (const Worn& w : now) if (travels(w)) v.push_back(w);
    g_before[lead] = v;
    writeKeep();
    logf("slots: %s's clothes from before are now these (%zu pieces)", g_leads[lead].name, v.size());
}
// The busy time of the suits: no suit job starts in the middle of this, and this doesn't start in the middle of one.
struct SlotsBusy {
    bool mine = false;
    bool take() { if (!guardOpen() || GetTickCount64() < g_busyUntil) return false; g_busyUntil = GetTickCount64() + 20000; return mine = true; }
    ~SlotsBusy() { if (mine && guardOpen()) g_busyUntil = 0; }
};
// One piece on, by its 12-byte key; only then the others of the very same category off. Worker fiber only. Null: it's on.
const char* slotWear(const Ped& p, const uint8_t* key12) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!usable()) return "this game version isn't supported";
    if (!key12) return "that isn't clothing";
    Key k;
    memcpy(&k.lo, key12, 8);
    memcpy(&k.hi, key12 + 8, 4);
    const uint32_t item = uint32_t(k.lo);
    if (!goodKey(k) || isSuit(item)) return "that isn't clothing";
    std::vector<Worn> now;
    if (!here(p) || !wornBy(p, &now)) return "the look can't be read just now";
    const int lead = leadOfPed(p);
    if (const char* const why = slotsBlocked(lead, p, now)) return why;
    if (const Worn* const w = wornItem(now, item)) return slotOf(w->cat) < 0 ? "that isn't clothing" : nullptr;  // on already
    SlotsBusy busy;
    if (!busy.take()) return "one moment, still changing";
    const bool in = load(p, {k}, 8.0)[0] != 0;
    if (!guardOpen()) return "Rykers Mod is off";
    if (g_faulted) return "the game objected";
    const bool took = in && putOn(p, k);
    const Worn* w = nullptr;
    for (int i = 0; in && i < 10 && guardOpen() && here(p); ++i) {
        WAIT(200);
        if (!guardOpen()) return "Rykers Mod is off";
        if (!wornBy(p, &now)) break;
        if ((w = wornItem(now, item)) != nullptr) break;
    }
    const uint32_t cat = w ? w->cat : 0;
    int off = 0;
    if (w && slotOf(cat) >= 0) {
        for (const Worn& o : now) if (o.item && o.item != item && o.cat == cat && !isSuit(o.item)) takeOff(p, o.item), ++off;
        if (off) WAIT(300);
    } else if (w) takeOff(p, item);  // a part of the body after all: back as it was
    if (!guardOpen()) return "Rykers Mod is off";
    logf("slots: on %08X (category %08X): %s, %s; %d of the same category taken off", item, cat, in ? "loaded" : "NOT LOADED", w ? "on" : took ? "taken, but not on" : "refused", off);
    if (!in) return "the game didn't load that piece";
    if (!w) return "the game didn't put it on";
    if (slotOf(cat) < 0) return "that isn't clothing";
    slotsBefore(lead, p);
    return nullptr;
}
template <size_t A, size_t B>
int countIn(const std::vector<Worn>& v, const char* const (&a)[A], const char* const (&b)[B]) {  // pieces worn of these categories
    int n = 0;
    for (const Worn& o : v) n += o.item && !isSuit(o.item) && (inList(a, o.cat) || inList(b, o.cat));
    return n;
}
// One piece off. Worker fiber only. Null: it's off.
const char* slotOff(const Ped& p, uint32_t item) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!usable()) return "this game version isn't supported";
    std::vector<Worn> now;
    if (!here(p) || !wornBy(p, &now)) return "the look can't be read just now";
    const Worn* const w = wornItem(now, item);
    const char* why = nullptr;
    const int slot = w && !isSuit(item) ? slotOf(w->cat) : -1, lead = leadOfPed(p);
    if (!w || slot < 0) why = "that isn't clothing";
    else if ((why = slotsBlocked(lead, p, now)) != nullptr) {
    } else if (slot == S_HAIR || slot == S_UNDER) why = slot == S_HAIR ? "Hair can only be changed, not taken off" : "Underwear can only be changed, not taken off";
    else if ((inList(kTops, w->cat) || inList(kWhole, w->cat)) && countIn(now, kTops, kWhole) <= 1) why = "nobody is left without a top";
    else if ((inList(kBottoms, w->cat) || inList(kWhole, w->cat)) && countIn(now, kBottoms, kWhole) <= 1) why = "nobody is left without trousers or a skirt";
    if (why) {
        logf("slots: off %08X: refused (%s)", item, why);
        return why;
    }
    SlotsBusy busy;
    if (!busy.take()) return "one moment, still changing";
    takeOff(p, item);
    bool gone = false;
    for (int i = 0; i < 10 && guardOpen() && here(p) && !gone; ++i) {
        WAIT(200);
        if (!guardOpen()) return "Rykers Mod is off";
        gone = wornBy(p, &now) && !wornItem(now, item);
    }
    logf("slots: off %08X: %s", item, gone ? "done" : "refused (the game kept it on)");
    if (!gone) return "the game kept it on";
    slotsBefore(lead, p);
    return nullptr;
}
// A model's whole looks, by reading them one after the other: where the reading fails, the id is 0, or it is look 0's again, there are no more. Never
// Jason's or Lucia's model. Only reads. Worker fiber only.
int looksOf(uint64_t model, int most) {
    if (!guardOpen() || !usable()) return 0;
    if (!model || model == leadModel(JASON) || model == leadModel(LUCIA)) return 0;
    most = std::max(0, std::min(most, 32));
    int n = 0;
    uint32_t first = 0;
    const char* stop = "limit";
    for (int i = 0; i < most; ++i) {
        uint32_t id = 0;
        if (!lookId(model, i, &id)) { stop = "read failed"; break; }
        if (!id) { stop = "id 0"; break; }
        if (i && id == first) { stop = "same as look 0"; break; }
        if (!i) first = id;
        ++n;
    }
    logf("looks: model %016llX: %d whole looks (stopped at %d: %s)", (unsigned long long)model, n, n, stop);
    return n;
}
// A whole look of the model somebody else has. Never on Jason or Lucia. Worker fiber only. Null: taken.
const char* lookWear(const Ped& p, uint64_t model, int index) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!usable()) return "this game version isn't supported";
    if (leadOfPed(p) >= 0) return "not on Jason or Lucia";  // the player may be in somebody else's body (the sandbox's Player Model): that one may
    if (!model || model == leadModel(JASON) || model == leadModel(LUCIA)) return "not Jason's or Lucia's look";
    if (index < 0 || index >= 32) return "there is no such outfit";
    if (!here(p)) return "nobody is there";
    SlotsBusy busy;
    if (!busy.take()) return "one moment, still changing";
    const int r = lookOn(p, model, index);
    return r > 0 ? nullptr : r == -1 ? "the game objected: " W_NAME " is off until the game is started again" : r == -2 ? "that outfit couldn't be read" : "the game wouldn't put it on";
}
