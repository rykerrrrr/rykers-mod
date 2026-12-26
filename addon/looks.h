// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// For friends (sandbox\peers.h): what someone wears as a list of the game's own 12-byte keys, and such a list put on somebody else.
// Included by outfits.cpp after malebody.h and dressOther.
//
// A list comes from a friend's game. So a key has to look like one, a piece only counts when the game has really put it on, and the clothes the
// model came with only go once everything that replaces them is on: nobody is ever left without.
const char* const kTops[] = {"shirts", "tshirts", "tanktops", "sweatshirts", "hoodies", "jackets", "coats"};
const char* const kBottoms[] = {"pants", "shorts", "skirts"};
const char* const kWhole[] = {"dress", "costume", "cycling", "swimsuit"};
bool goodKey(const Key& k) {  // item; pack; a body (0 or 1) and a 1, 0, the detail levels, 0xFF
    const uint8_t b[4] = {uint8_t(k.hi), uint8_t(k.hi >> 8), uint8_t(k.hi >> 16), uint8_t(k.hi >> 24)};
    return uint32_t(k.lo) && (!k.hi || ((b[0] & 15) == 1 && (b[0] >> 4) <= 2 && !b[1] && b[3] == 0xFF));
}
bool travels(const Worn& w) { return w.item && (isSuit(w.item) || coveredBy(w.cat) || inList(kHair, w.cat)); }
Key suitKey(uint32_t item) {  // the game often forgets the pack of what it wears (the feet's always): without it a friend's game can't find the piece
    for (const auto& s : kSuits) for (const SuitPiece& p : s) if (p.item == item) return keyFor(p.item, p.pack, 0);
    return Key{item, 0};
}
// How many there are; -1: can't be told now, or it is neither Jason nor Lucia. *body: whose they are on, 0 Jason's, 1 Lucia's own.
int lookList(const Ped& p, uint8_t* out, int most, int* body) {
    if (!out || !body || most < 0) return -1;
    if (!guardOpen() || !usable()) return -1;
    int lead = -1;
    for (int i = 0; i < kLeads; ++i) if (const Ped q = pedOf(i); here(q) && q == p) lead = i;
    std::vector<Worn> now;
    if (lead < 0 || !wornBy(p, &now) || now.empty() || patching(lead, now)) return -1;
    const int man = lead == LUCIA ? inMan(p, now) : 1;
    if (man < 0) return -1;
    *body = man ? 0 : 1;
    int n = 0;
    for (const bool suit : {true, false})  // the suit first, should there be too many
        for (const Worn& w : now) {
            if (!travels(w) || isSuit(w.item) != suit || n >= most) continue;
            const Key k = isSuit(w.item) ? suitKey(w.item) : w.key.lo ? w.key : Key{w.item, 0};
            if (!goodKey(k)) continue;
            memcpy(out + n * 12, &k.lo, 8);
            memcpy(out + n * 12 + 8, &k.hi, 4);
            ++n;
        }
    return n;
}
// How many pieces of the suit in such a list somebody lacks who was dressed in it; any frame.
int lacksOf(const Ped& p, const uint8_t* keys, int n, int body) {
    if (!keys || n < 0 || !guardOpen()) return 0;
    std::vector<Worn> now;
    if (body == 1 || !usable() || !here(p) || !wornBy(p, &now) || now.empty()) return 0;
    int lacks = 0;
    for (int i = 0; i < n; ++i) {
        uint32_t item = 0;
        memcpy(&item, keys + i * 12, 4);
        const int s = suitOf(item);
        lacks += s >= 0 && suitThere(s) && (!s || g_tex.build) && !has(now, item);
    }
    return lacks;
}
// Worker fiber only; null: done.
const char* wearList(const Ped& p, const uint8_t* keys, int n, int body) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!keys || n < 0) return "nothing to wear";
    if (!usable()) return "this game version isn't supported";
    std::vector<Worn> now;
    for (int i = 0; i < 40 && guardOpen() && here(p) && (!wornBy(p, &now) || now.empty()); ++i) WAIT(100);
    if (!guardOpen()) return "Rykers Mod is off";
    if (now.empty()) return "the look didn't load";
    std::vector<Key> want, keyed;
    std::vector<uint32_t> refs;
    for (int i = 0; i < n; ++i) {
        Key k;
        memcpy(&k.lo, keys + i * 12, 8);
        memcpy(&k.hi, keys + i * 12 + 8, 4);
        const int s = suitOf(uint32_t(k.lo));
        if (s >= 0 && !k.hi) k = suitKey(uint32_t(k.lo));
        if (!goodKey(k) || (s > 0 && (!suitThere(s) || !g_tex.build)) || (s >= 0 && body == 1)) continue;  // suits are made for his body
        want.push_back(k);
        if (k.hi) keyed.push_back(k);
        else { refs.push_back(uint32_t(k.lo)); refs.push_back(0); }
    }
    if (want.empty()) return "nothing to wear";
    const std::vector<char> in = load(p, keyed, 8.0);
    if (!guardOpen()) return "Rykers Mod is off";
    if (g_faulted || !here(p)) return "the game objected";
    for (int round = 0; round < 3 && guardOpen() && here(p); ++round) {
        bool all = true;
        for (size_t i = 0; i < keyed.size(); ++i)
            if (in[i] && !has(now, uint32_t(keyed[i].lo))) { all = false; putOn(p, keyed[i]); }
        for (size_t i = 0; i < refs.size(); i += 2) if (!round && !has(now, refs[i])) { all = false; dressOnce(p, refs); break; }
        if (round == 2) {  // refused as a key: by its name, as the game's own outfits do
            std::vector<uint32_t> names;
            for (const Key& k : keyed) if (!has(now, uint32_t(k.lo)) && !isSuit(uint32_t(k.lo))) { names.push_back(uint32_t(k.lo)); names.push_back(0); }
            if (!names.empty()) dressOnce(p, names);
        }
        if (all) break;
        WAIT(500);
        if (!guardOpen()) return "Rykers Mod is off";
        if (!wornBy(p, &now)) return "the look couldn't be read";
    }
    if (!guardOpen()) return "Rykers Mod is off";
    unsigned suit = 0, on = 0;
    int missing = 0;
    bool hair = false, top = false, bottom = false;
    std::vector<uint32_t> cats;
    for (const Key& k : want) {
        const uint32_t item = uint32_t(k.lo);
        const auto w = std::find_if(now.begin(), now.end(), [item](const Worn& x) { return x.item == item; });
        if (w == now.end()) {
            ++missing;
            const auto at = std::find_if(keyed.begin(), keyed.end(), [item](const Key& x) { return uint32_t(x.lo) == item; });
            logf("a friend's look: %08X (%08X %08X) isn't on, %s", item, uint32_t(k.lo >> 32), k.hi, at == keyed.end() ? "it came by name only" : in[size_t(at - keyed.begin())] ? "loaded" : "NOT LOADED");
            continue;
        }
        for (int s = 0; s < kSuitCount; ++s) for (int i = 0; i < kPieces; ++i) if (kSuits[s][i].item == item) suit |= 1u << i;
        on |= coveredBy(w->cat);
        if (!isSuit(item)) {
            cats.push_back(w->cat);
            top |= inList(kTops, w->cat) || inList(kWhole, w->cat);
            bottom |= inList(kBottoms, w->cat) || inList(kWhole, w->cat);
        }
        hair |= inList(kHair, w->cat);
    }
    on |= suit & 15u;
    const bool bare = body == 0 && !missing && !top && !bottom && (suit & (HEAD | PAWS | FEET)) == (HEAD | PAWS | FEET);  // the partial suit without clothes
    const bool body_ = (suit & BODY) || (top && bottom) || bare;  // properly dressed without what the model came in
    int off = 0;
    for (const Worn& w : now) {
        if (!travels(w)) continue;
        if (std::any_of(want.begin(), want.end(), [&w](const Key& k) { return uint32_t(k.lo) == w.item; })) continue;
        const unsigned c = coveredBy(w.cat);
        bool away = isSuit(w.item) ? !missing || (suit & BODY) : inList(kHair, w.cat) ? hair || (on & HEAD) : c == BODY ? (body_ || std::find(cats.begin(), cats.end(), w.cat) != cats.end()) && (!undies(w.cat) || (suit & BODY)) : c && (!missing || (on & c));
        if (isSuit(w.item) && !(suit & BODY) && !(top && bottom)) away = false;
        if (away) takeOff(p, w.item), ++off;
    }
    logf("a friend's look: %d pieces, %d missing, " W_SUIT " %X, %d others off", int(want.size()), missing, suit, off);
    return missing == int(want.size()) ? "none of it went on" : nullptr;
}
