// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Lucia in a man's body while she wears a suit: all suits are of men (1.20; in 1.21 no briefs, and the way back that works
// first). Before the suit goes on she gets a whole look of Jason's model, and when it comes off she is dressed as herself
// again and checked piece by piece against what she wore before. What she wore is kept in a file as well, because a save made meanwhile can
// hold the man's look: after a load or a restart the watch below sees that and puts her back by itself.
//
// Included by outfits.cpp. The game's side (bodyType, wearMan, heldOutfit, letHold, dressOnce) is there, the pretend one
// in test\dressup.h.
const char* const kPerson[] = {"basetops", "basebottoms", "bodyuppers", "bodylowers", "fullbody", "heads", "eyes", "teeth"};
static_assert(category("", "heads") == 0x378AD10Cu && category("", "basetops") == 0x34596CE1u, "the body's categories");
const char* const kUndiesCat[] = {"undies"};
bool undies(uint32_t cat) { return inList(kUndiesCat, cat); }
bool hasUndies(const std::vector<Worn>& v) { return std::any_of(v.begin(), v.end(), [](const Worn& w) { return w.item && undies(w.cat); }); }

constexpr uint32_t kShopPack = 0x44E21C90u;  // the pack most shop clothes are in
Key keyFor(uint32_t item, uint32_t pack, int gender);

struct Swap {
    bool on = false;                  // she may be in the man's body
    int type = -1;                    // the body type of her own look
    uint32_t held = 0;                // the outfit the game held for her before
    std::vector<Worn> before, mans;   // what she wore; what the man's look brought
} g_swap;

bool g_swapSand = false;  // sandbox is on (keep.h): her look from there has a file of its own, so the story's is never written over with it
std::wstring swapFile() {
    HMODULE m = nullptr;
    wchar_t at[MAX_PATH] = {};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&g_swap), &m);
    const DWORD n = GetModuleFileNameW(m, at, MAX_PATH);
    if (!n || n >= MAX_PATH) return L"";
    const std::wstring s = at;
    return s.substr(0, s.find_last_of(L"\\/") + 1) + (g_swapSand ? W_WFILE L"-lucia-sandbox.txt" : W_WFILE L"-lucia.txt");
}
void keepSwap() {
    const std::wstring at = swapFile();
    if (at.empty()) return;
    if (!g_swap.on) { DeleteFileW(at.c_str()); return; }
    FILE* f = _wfopen((at + L".new").c_str(), L"w");
    if (!f) return logf("couldn't write " W_FILE "-lucia.txt: Lucia's own look is only remembered until the game closes");
    fprintf(f, "Lucia's own look, kept while a " W_SUIT " is on. " W_FILE ".asi deletes this file when she is back.\n");
    fprintf(f, "type %d held %08X\n", g_swap.type, g_swap.held);
    for (const Worn& w : g_swap.before) fprintf(f, "own %08X %08X %016llX %08X\n", w.item, w.cat, (unsigned long long)w.key.lo, w.key.hi);
    for (const Worn& w : g_swap.mans) fprintf(f, "man %08X %08X %016llX %08X\n", w.item, w.cat, (unsigned long long)w.key.lo, w.key.hi);
    const bool good = !ferror(f);
    if (fclose(f) == 0 && good) MoveFileExW((at + L".new").c_str(), at.c_str(), MOVEFILE_REPLACE_EXISTING);
}
void readSwap() {
    g_swap = {};
    const std::wstring at = swapFile();
    FILE* f = at.empty() ? nullptr : _wfopen(at.c_str(), L"r");
    if (!f) return;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        Worn w{};
        unsigned long long lo = 0;
        char who[4] = {};
        if (sscanf(line, "%3s %8X %8X %16llX %8X", who, &w.item, &w.cat, &lo, &w.key.hi) == 5) {
            w.key.lo = lo;
            (strcmp(who, "man") ? g_swap.before : g_swap.mans).push_back(w);
        } else sscanf(line, "type %d held %8X", &g_swap.type, &g_swap.held);
    }
    fclose(f);
    g_swap.on = !g_swap.before.empty();
    if (g_swap.on) logf("Lucia may still be in the man's body: her own look is %zu pieces", g_swap.before.size());
}
void swapTurn(bool in, bool keep) {  // into sandbox, or out of it. keep: what is on now goes on in the story
    static Swap story;
    if (in) {
        story = g_swap;
        g_swapSand = true;
        if (GetFileAttributesW(swapFile().c_str()) != INVALID_FILE_ATTRIBUTES) readSwap();  // Insert in sandbox
        else keepSwap();
        return;
    }
    keepSwap();  // stays until the story is on for sure (swapForget)
    g_swapSand = false;
    if (!keep) g_swap = story;
    else keepSwap();
    story = {};
}
void swapForget() {  // the story goes on: what is left of a sandbox that ended with the game
    g_swapSand = true;
    const std::wstring at = swapFile();
    g_swapSand = false;
    DeleteFileW(at.c_str());
}
void swapOver() { g_swap = {}; keepSwap(); }

int present(const std::vector<Worn>& of, const std::vector<Worn>& now, bool person) {
    int n = 0;
    for (const Worn& w : of) n += w.item && (!person || inList(kPerson, w.cat)) && has(now, w.item);
    return n;
}
// Whose body she is in: 1 the man's, 0 her own, -1 can't tell now (the game is building her look).
int inMan(const Ped& p, const std::vector<Worn>& now) {
    if (!g_swap.on) return 0;
    if (now.empty()) return -1;
    for (const bool person : {true, false}) {
        const int his = present(g_swap.mans, now, person), hers = present(g_swap.before, now, person);
        if (his != hers) return his > hers;
    }
    const int t = bodyType(p);
    return t < 0 || t == 2 ? -1 : t != g_swap.type;
}
// Until her look has stopped changing. false: she can't be read.
bool settled(const Ped& p, std::vector<Worn>* now, int least) {
    size_t last = 0;
    for (int i = 0, still = 0; i < 25 && guardOpen() && (still < 3 || i < least) && here(p); ++i) {
        WAIT(150);
        if (!guardOpen()) return false;
        if (!wornBy(p, now)) return false;
        still = now->size() == last && last ? still + 1 : 0;
        last = now->size();
    }
    return guardOpen() && here(p) && !now->empty();
}

bool loose(const Worn& w) { return coveredBy(w.cat) || inList(kHair, w.cat); }  // comes off and goes on by itself

// The man's whole look on her, over everything. Her own is written down first, unless she is in his body already.
bool manOn(const Lead& L, const Ped& p, std::vector<Worn>* now) {
    if (inMan(p, *now) != 1) {
        g_swap = {};
        for (const Worn& w : *now) if (!isSuit(w.item)) g_swap.before.push_back(w);
        g_swap.type = bodyType(p);
        g_swap.held = heldOutfit(L.id);
        if (isSuit(g_swap.held)) g_swap.held = 0;  // a suit piece the game counts as her outfit isn't hers
        g_swap.on = true;
        keepSwap();
        logf("Lucia's own look: %zu pieces, body type %d (Jason's: %d), held outfit %08X", now->size(), g_swap.type, bodyType(pedOf(JASON)), g_swap.held);
    }
    const int all = int(g_swap.before.size());
    for (int go = 0; go < 2 && guardOpen(); ++go) {
        if (!wearMan(p)) return false;
        int gone = 0;
        for (int i = 0; i < 20 && guardOpen() && here(p); ++i) {  // it lands some frames later: until hers and the suit are gone
            WAIT(150);
            if (!guardOpen()) return false;
            if (!wornBy(p, now)) return false;
            gone = all - present(g_swap.before, *now, false);
            if (!now->empty() && gone * 2 > all && !suitOnHim(*now)) break;
        }
        if (!settled(p, now, 4)) return false;
        // His look replaces everything, so a piece of the body that was there before as well is his, left from last time: then
        // all that stayed is his, and not to be noted as hers (seen in the game: 13 of them).
        auto stayed = [&](const Worn& w) { return has(*now, w.item); };
        if (!go && gone * 2 > all && std::any_of(g_swap.before.begin(), g_swap.before.end(), [&](const Worn& w) { return w.item && stayed(w) && !loose(w); }))
            g_swap.before.erase(std::remove_if(g_swap.before.begin(), g_swap.before.end(), stayed), g_swap.before.end());
        for (const Worn& w : *now)
            if (w.item && !isSuit(w.item) && !has(g_swap.before, w.item) && !has(g_swap.mans, w.item)) g_swap.mans.push_back(w);
        keepSwap();
        // The game keeps the outfit it made for her. Let go of it, so that a save doesn't hold his look.
        const uint32_t held = heldOutfit(L.id);
        logf("the man's look: %zu pieces, %d of her %d gone, body type %d, held outfit %08X", now->size(), gone, all, bodyType(p), held);
        if (inMan(p, *now) != 1) return false;
        if (go || held == g_swap.held) return true;
        letHold(L.id, g_swap.held);
        WAIT(400);
        if (!guardOpen()) return false;
        if (!settled(p, now, 3)) return false;
        if (inMan(p, *now) == 1) return true;
        logf("letting go of the held outfit undid his look: once more, and it stays held");
    }
    return false;
}

// Lucia as herself again: 1 exactly, 0 herself but some clothes or hair differ, -1 not herself.
int herself(const Lead& L, const Ped& p, std::vector<Worn>* now) {
    if (!guardOpen()) return -1;
    if (heldOutfit(L.id) != g_swap.held) letHold(L.id, g_swap.held);
    std::vector<uint32_t> all;
    for (const Worn& w : g_swap.before) {
        if (!w.item || isSuit(w.item)) continue;
        all.push_back(w.item);
        all.push_back(0);
    }
    const std::vector<uint32_t> none;
    // In the game only "every piece" brought her back (the others leave his look under her clothes), so that comes first.
    const std::vector<uint32_t>* const ways[] = {&all, &all, &none, &all};
    const char* const names[] = {"by every piece she wore", "by every piece again", "from the game's record", "by every piece once more"};
    int best = -1;
    for (int way = 0; way < 4 && best < 1 && guardOpen() && !g_faulted && here(p); ++way) {
        if (way && ways[way] != &none && ways[way]->empty()) continue;
        if (best == 0 && way > 1) break;  // herself, and dressing her once more didn't change the rest
        if (!dressOnce(p, *ways[way])) { logf("Lucia back %s: refused", names[way]); continue; }
        for (int i = 0; i < 20 && guardOpen() && here(p); ++i) {
            WAIT(150);
            if (!guardOpen()) return best;
            if (!wornBy(p, now)) return best;
            if (inMan(p, *now) == 0) break;
        }
        if (!settled(p, now, 7)) return best;
        const bool hersNow = inMan(p, *now) == 0;
        // The suit off, and what is left of his once she is in her own body. A piece of his body only where hers is on, or has none.
        auto hersIn = [&](const Worn& w) {
            for (const Worn& h : g_swap.before) if (h.cat == w.cat) return has(*now, h.item);
            return true;
        };
        for (const Worn& w : *now)
            if (w.item && (isSuit(w.item) || (hersNow && has(g_swap.mans, w.item) && (loose(w) || hersIn(w))))) takeOff(p, w.item);
        std::vector<Key> keys;      // and hers on that the game's dressing didn't bring
        for (const Worn& w : g_swap.before)
            if (w.item && !isSuit(w.item) && loose(w) && !has(*now, w.item)) {
                logf("  not back yet: %08X, category %08X%s", w.item, w.cat, w.key.lo ? "" : ", no key: tried as a shop's");
                keys.push_back(w.key.lo ? w.key : keyFor(w.item, kShopPack, 0));
            }
        if (hersNow && !keys.empty()) {
            const std::vector<char> got = load(p, keys, 6.0);
            for (size_t k = 0; k < keys.size(); ++k) if (got[k]) putOn(p, keys[k]);
        }
        WAIT(500);
        if (!guardOpen()) return best;
        if (!wornBy(p, now)) return best;
        int missing = 0, other = 0, his = 0;
        for (const Worn& w : g_swap.before)
            if (w.item && !isSuit(w.item) && !has(*now, w.item)) ++(loose(w) ? missing : other);
        for (const Worn& w : *now) his += has(g_swap.mans, w.item);
        const bool hers = inMan(p, *now) == 0 && !suitOnHim(*now);
        logf("Lucia back %s: %s, body type %d (hers: %d); clothes and hair missing %d, other pieces %d, his still on %d; %zu pieces", names[way],
             hers ? "herself" : "NOT herself", bodyType(p), g_swap.type, missing, other, his, now->size());
        best = !hers ? -1 : missing || his || ownClothes(*now) <= int(hasUndies(*now)) ? 0 : 1;
    }
    if (best >= 0 && guardOpen()) swapOver();
    return best;
}
std::string backSaid(int r) {
    return r > 0 ? "Lucia: back in normal clothes"
         : !r    ? "Lucia is herself again, but some of her clothes may differ. Player > Wardrobe > Put Clothes Back gives them back"
                 : W_NAME ": the game didn't give Lucia her own body back yet. " W_AGAIN " again, or load your last save";
}
// The suit gone (a mission, a load, a restart) and only the man's body left: she gets her own back without a key.
void swapWatch(ULONGLONG now) {
    static ULONGLONG next = 0;
    static int seen = 0, tries = 0;
    if (!g_swap.on || manStays() || keeps(LUCIA)) { tries = 0; return; }  // picked, or the suit comes back on (keep.h)
    if (now < next || now < g_busyUntil || g_leads[LUCIA].want != kStay) return;
    next = now + 3000;
    const Ped p = pedOf(LUCIA);
    std::vector<Worn> v;
    if (!here(p) || !wornBy(p, &v) || suitOnHim(v)) { seen = 0; return; }
    const int man = inMan(p, v);
    if (man < 0 || ++seen < 2) return;
    seen = 0;
    if (!man) { logf("Lucia is herself already (the game dressed her)"); swapOver(); return; }
    if (tries >= 3 || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return;
    ++tries;
    logf("the man's body without a " W_SUIT ": putting Lucia back, try %d", tries);
    g_leads[LUCIA].want = kBody;
    start();
}
