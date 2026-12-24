// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tabs Outfit and Player Model. Included by menu.h after panel.h, inside its namespace.
//
// Outfit opens on All: the clothes of the body you are in now, one piece at a time, with a sub-tab for each slot (Head, Tops, Feet...). Player Model
// opens on All: the people of the People tab whose bodies you can play as, spoilers left out as there (the story's own people never show). The last
// sub-tab of each, Suits, is what these tabs were before: the suits and their styles for Jason and Lucia, and Lucia's body.
// The public build (RYKERS_SUITS 0) has no suits: Outfit has no such sub-tab until an addon brings some (addon\suitseam.h), Player Model's has only
// her body and is called so.
//
// RykersOutfits.asi does the clothes (1.28 and later, addon\slots.h) and the suits (1.27 and later, addon\keep.h); here are only the buttons. Without it
// Outfit says so and Player Model still has the people. Into a body and back is the way of the Pills (pills.h): sandbox only, never with autosave on,
// and back to yourself when sandbox ends, when the body dies or when a save is loaded. Pieces of clothing are written in the menu only as their slot
// and a number ("Tops 3, colour 2"), never with the game's own words. Friends see what is worn as ever (peers.h), and a body as the person it is.
constexpr int kOutfitState = 6, kLeadsShown = 2;
const char* const kLeadNames[] = {"Jason", "Lucia"};
bool g_outfits = false, g_clothes = false;  // the suits (RykersOutfits 1.27); the clothes one at a time (RykersOutfits 1.28)
bool clothesThere();
const char* const kBodyTab = "Lucia's Body";
struct LeadShown {
    std::vector<std::pair<int, std::string>> suits, styles;
    int own = -1, now[kOutfitState] = {0, -1, 0, 0, 0, 0};  // own: the style that is their own clothes; now: as RykersOutfitNow says
} g_lead[kLeadsShown];
ULONGLONG g_leadsNext = 0;
bool hasSuits() { return !g_lead[0].suits.empty() || !g_lead[1].suits.empty(); }
bool suitsTab(int tab) { return g_outfits && (RYKERS_SUITS || tab == MODEL || hasSuits() || g_lead[0].now[1] >= 0 || g_lead[1].now[1] >= 0); }  // is there the last sub-tab: also for one that is on already, to take it off
void findOutfits() {  // when the menu opens
    const auto version = fromOutfits<int (*)()>("RykersOutfits");
    const auto suit = fromOutfits<const char* (*)(int, int, int*)>("RykersSuitOf");
    const auto style = fromOutfits<const char* (*)(int, int)>("RykersStyleOf");
    g_outfits = version && version() >= 1 && suit && style;
    g_clothes = clothesThere();
    static int told = -1;
    if (told != g_outfits + 2 * g_clothes) {
        told = g_outfits + 2 * g_clothes;
        logf("outfit: " RYKERS_OUTFITS_NAME " %s: %s %s, clothes one at a time %s", version ? "is there" : "isn't there", "Lucia's body", g_outfits ? "yes" : "no", g_clothes ? "yes" : "no (it needs a newer " RYKERS_OUTFITS ")");
    }
    if (g_tabs[OUTFIT].cats.empty()) for (const char* c : {"Head", "Hair", "Tops", "Whole Body", "Underwear", "Legs", "Feet", "Hands & Wrists", "Neck & Belt", "Armour", "Whole Outfits", "Other", RYKERS_SUITS ? kBodyTab : ""}) g_tabs[OUTFIT].cats.push_back(c);
    if (g_tabs[MODEL].cats.empty()) g_tabs[MODEL].cats.push_back(kBodyTab);  // the people come once People is known (addBodies)
    g_leadsNext = 0;
    for (int l = 0; l < kLeadsShown; ++l) {
        LeadShown& s = g_lead[l] = LeadShown{};
        int id = 0;
        for (int i = 0; g_outfits && i < 4; ++i) if (const char* const n = suit(l, i, &id)) s.suits.push_back({id, suitShown(n)}); else break;
        for (int i = 0; g_outfits && i < 8; ++i) {
            const char* const n = style(l, i);
            if (!n) break;
            s.own = i;  // the last one
            if (*n) s.styles.push_back({i, n});
        }
    }
    const char* const called = suitsTab(OUTFIT) ? style(0, -1) : nullptr;  // by the addon that brought them
    g_tabs[OUTFIT].cats.back() = called && *called ? called : "Costume";
    if (!suitsTab(OUTFIT) && g_cat[OUTFIT] == int(g_tabs[OUTFIT].cats.size())) g_cat[OUTFIT] = 0;
    if (!tabOn(g_tab)) g_tab = PROPS;
}
void lookAtLeads(ULONGLONG t) {
    if (t < g_leadsNext) return;
    g_leadsNext = t + 300;
    const auto f = fromOutfits<int (*)(int, int*, int)>("RykersOutfitNow");
    for (int l = 0; l < kLeadsShown; ++l) if (!f || f(l, g_lead[l].now, kOutfitState) < kOutfitState) g_lead[l].now[0] = 0;
}
void keepOutfits(int on, ULONGLONG t) {  // what was picked holds as long as 1 is said. 3: the story; 2: the story, in the clothes that are on now; 0: on the way there, the player may still stay
    static ULONGLONG next = 0;
    static int was = 0;
    if (on == was && (on != 1 || t < next)) return;
    next = t + 1000;
    was = on;
    if (const auto f = fromOutfits<void (*)(int)>("RykersOutfitKeep")) f(on);
}
void pick(int lead, int suit, int style) {
    const auto f = fromOutfits<const char* (*)(int, int, int)>("RykersOutfitPick");
    const char* const why = f ? f(lead, suit, style) : RYKERS_OUTFITS " isn't there or is an older one";
    if (why) notify((std::string("That can't be put on: ") + why).c_str());
    g_leadsNext = 0;
}
void pickModel(bool man) {
    const auto f = fromOutfits<const char* (*)(int)>("RykersBodyPick");
    const char* const why = f ? f(man) : RYKERS_OUTFITS " isn't there or is an older one";
    if (why) notify((std::string("That didn't work: ") + why).c_str());
    g_leadsNext = 0;
}

// Suits: two columns, one for each of them, right of the sub-tabs.
constexpr float kColW = (X1 - X0 - kSide - .024f) / 2, kHeadH = .036f, kSuitH = .2f, kStyleH = .044f;
float colX(int lead) { return X0 + kSide + .008f + lead * (kColW + .008f); }
Box suitBox(int lead, int i) { return {colX(lead) + i * kColW / 2, kTop + kHeadH, kColW / 2 - kGap, kSuitH - kGap}; }
Box styleBox(int lead, int i) { return {colX(lead), kTop + kHeadH + kSuitH + i * kStyleH, kColW - kGap, kStyleH - kGap}; }
Box modelBox(int lead, int i) { return {colX(lead), kTop + kHeadH + i * (kStyleH + .012f), kColW - kGap, kStyleH + .012f - kGap}; }
bool onLastTab() { return (g_tab == OUTFIT || g_tab == MODEL) && suitsTab(g_tab) && g_search.empty() && g_cat[g_tab] == int(g_tabs[g_tab].cats.size()); }  // the last sub-tab
bool outfitShows() { return onLastTab(); }
bool outfitClick(float x, float y) {
    if (!outfitShows()) return false;
    for (int l = 0; l < kLeadsShown; ++l) {
        const LeadShown& s = g_lead[l];
        if (g_tab == MODEL) {
            for (int i = 0; i < 1 + l; ++i) if (modelBox(l, i).has(x, y)) return l ? pickModel(i == 1) : notify("Jason is himself already. To be an animal: the tab Creature Puppet"), true;
            continue;
        }
        for (size_t i = 0; i < s.suits.size(); ++i) if (suitBox(l, int(i)).has(x, y)) return pick(l, s.suits[i].first, -1), true;
        for (size_t i = 0; i < s.styles.size(); ++i)
            if (styleBox(l, int(i)).has(x, y)) return pick(l, s.styles[i].first == s.own ? -1 : s.now[1], s.styles[i].first), true;
    }
    return false;
}
void choice(const Box& b, const std::string& name, bool on, float mx, float my) {  // one of several
    rect(b, b.has(mx, my) ? kHot : on ? kOn : kTile);
    pickMark(b, on);
    textMid(name, b.x + .02f, b, kText1, on ? kText : onHot(kDim, b.has(mx, my)), 0, b.w - .024f);
}
void drawOutfits(float mx, float my, ULONGLONG t) {
    lookAtLeads(t);
    for (int l = 0; l < kLeadsShown; ++l) {
        const LeadShown& s = g_lead[l];
        const int suit = s.now[1], style = s.now[2];
        std::string what = g_tab == MODEL ? "" : "own clothes";
        for (const auto& i : s.suits) if (g_tab == OUTFIT && i.first == suit) what = RYKERS_SUITS ? "in the suit of " + i.second : i.second;
        if (!RYKERS_SUITS && g_tab == OUTFIT && suit >= 0 && s.suits.empty()) what = "in a costume";
        text(kLeadNames[l], colX(l), kTop - .002f, kBig, kText, 0, .1f);
        text(!s.now[0] ? s.now[4] ? "not around, changes later" : "not around" : s.now[4] ? "changing..." : what, colX(l) + textWide(kLeadNames[l], kBig) + .008f, kTop + .0045f, kText2, kDim, 0, kColW * .7f);
        if (g_tab == MODEL) {
            choice(modelBox(l, 0), l ? "Herself" : "Himself", !l || !s.now[3], mx, my);
            if (l) choice(modelBox(l, 1), "Male Body", s.now[3] != 0, mx, my);
            continue;
        }
        for (size_t i = 0; i < s.suits.size(); ++i) {
            const Box b = suitBox(l, int(i));
            const auto& u = s.suits[i];
            const bool on = u.first == suit;
            rect(b, b.has(mx, my) ? kHot : on ? kOn : kTile);
            if (on) drawRect(b.x, b.y + b.h - .003f, b.w, .003f, kSand);
            const float h = b.h - .034f, w = h / g_wide;
            // The pictures are of these four; somebody else's suit file has only its name.
            const int p = -1;
            if (p >= 0) drawImage(p, b.x + (b.w - w) / 2, b.y + .004f, w, h, 1.f);
            text(u.second, b.x + b.w / 2, p == -1 ? b.y + b.h / 2 - .013f : b.y + b.h - .031f, kText1, on ? kText : onHot(kDim, b.has(mx, my)), 1, b.w);
        }
        for (size_t i = 0; i < s.styles.size(); ++i) choice(styleBox(l, int(i)), s.styles[i].second, s.now[0] && s.styles[i].first == (suit < 0 ? s.own : style), mx, my);
        if (s.suits.empty()) text(suit >= 0 ? "Take it off here to change single clothes" : "Nothing here", colX(l) + .008f, kTop + kHeadH + .02f, .019f, kDim, 0, kColW);
    }
    const char* const outfit[] = {"This stays on until you pick something else, also when the game changes the clothes.", "Own Clothes brings back what was on before." COOP_TEXT(" Friends see what you wear.")};
    const char* const model[] = {"With the male body Lucia stays that way until you pick Herself.", "To be an animal: the tab Creature Puppet. To play as somebody else: All, in this tab."};
    float y = g_tab == MODEL ? modelBox(0, 2).y + .02f : styleBox(0, 5).y + .016f;
    for (const char* const line : g_tab == MODEL ? model : outfit) {
        if (!RYKERS_SUITS && line == outfit[0] && !hasSuits()) continue;  // nothing to pick
        for (const std::string& w : wrapped(line, .018f, X1 - X0 - kSide - .03f)) text(w, X0 + kSide + .012f, y, .018f, kDim, 0, 1.f), y += .023f;
    }
}

// ---- Player Model, All: the people whose bodies you can play as -------------------------------------------------------------------------------
// The People tab's people, with the same rule as everywhere else for what belongs to the story (guns.h: mayTouch): whatever People has as special (its
// story people, gangs and others) is left out for good, whether No Spoilers is on or off, and so are the suits and the zombies.
std::unordered_set<uint64_t> g_playable;
bool onBodiesList(uint64_t key) { return key > 0x100 && g_playable.count(key) != 0; }
void addBodies() {  // lists.h: once People is known
    Tab& m = g_tabs[MODEL];
    const bool fur = !m.cats.empty() && g_cat[MODEL] == int(m.cats.size());
    m.items.clear();
    m.cats.clear();
    g_playable.clear();
    const Tab& p = g_tabs[PEOPLE];
    std::unordered_set<uint64_t> story;
    for (const Item& i : p.items) if (i.special || !i.ok) story.insert(i.key);
    for (const Item& i : p.items) {
        if (!i.ok || i.special || story.count(i.key) || i.key <= 0x100 || suitFor(i.key) >= 0 || zombieButton(i.key) >= 0 || isZombieModel(i.key) || g_playable.count(i.key)) continue;
        put(MODEL, p.cats[size_t(i.cat)], i.name, i.key);
        g_playable.insert(i.key);
    }
    m.cats.push_back(kBodyTab);  // always the last one
    m.checked = m.items.size();
    if (fur) g_cat[MODEL] = int(m.cats.size());
    logf("outfit: %zu people's bodies for Player Model, %zu of People's left out (the story's and the special ones)", m.items.size(), p.items.size() - m.items.size());
}

// ---- Outfit, All and the slots: the clothes of the body you are in, one piece at a time -------------------------------------------------------
// Every piece met is written down as keys only, in Rykers\seen-clothes.txt: what Jason and Lucia wear in the story (read only, every 10 seconds) and what
// is worn in sandbox. A piece is named by its slot and the order it was first met in: "Tops 3, colour 2".
namespace coop { extern bool g_story; }
constexpr int kLooksCat = 10, kOtherCat = 11;  // sub-tabs: RykersOutfits' slot s (1 Head to 10 Armour) is s - 1; then Whole Outfits, Other, Suits
constexpr uint64_t kPieceKey = 0x0C10000000000000ull, kLookKey = 0x0C20000000000000ull;  // the items' keys: these and a number
const char* const kSlotNames[] = {"Head", "Hair", "Tops", "Whole Body", "Underwear", "Legs", "Feet", "Hands & Wrists", "Neck & Belt", "Armour", "Whole Outfit", "Other"};
struct Piece { uint64_t model, lo; uint32_t hi, cat; int slot, no, colour; };
std::vector<Piece> g_pieces;  // in the order met
std::map<std::tuple<uint64_t, uint64_t, uint32_t>, size_t> g_pieceAt;
std::map<std::pair<uint64_t, int>, std::vector<uint64_t>> g_numbers;       // a model's slot: its pieces, in the order met
std::map<std::pair<uint64_t, uint64_t>, std::vector<uint32_t>> g_colours;  // a model's piece: its colours, in the order met
std::set<size_t> g_wornNow;                                                 // of g_pieces, on the body you are in
int g_wornSays = -3;  // what RykersWornNow said last: -1 can't be read now, -2 Lucia has the male body, -3 not asked
uint64_t g_looksModel = 0;
int g_looksN = 0;  // the whole outfits of the body you went into
bool g_piecesRead = false;
bool g_clothesChanged = false;  // on Jason or Lucia, in this sandbox: the world as it is now isn't saved then (counts.h)
bool countsClothes() { return g_clothesChanged; }
int catOfSlot(int slot) { return slot >= 1 && slot <= 10 ? slot - 1 : kOtherCat; }
bool clothesThere() {  // RykersOutfits 1.28's calls
    const auto version = fromOutfits<int (*)()>("RykersOutfits");
    return version && version() >= 2 && fromOutfits<void*>("RykersWornNow") && fromOutfits<void*>("RykersSlotOf") && fromOutfits<void*>("RykersSlotWear") && fromOutfits<void*>("RykersSlotOff") &&
           fromOutfits<void*>("RykersLooksOf") && fromOutfits<void*>("RykersLookWear");
}
size_t notePiece(uint64_t model, uint64_t lo, uint32_t hi, uint32_t cat, int slot, bool write) {
    const auto k = std::make_tuple(model, lo, hi);
    const auto at = g_pieceAt.find(k);
    if (at != g_pieceAt.end()) return at->second;
    std::vector<uint64_t>& n = g_numbers[{model, slot}];
    size_t no = size_t(std::find(n.begin(), n.end(), lo) - n.begin());
    if (no == n.size()) n.push_back(lo);
    std::vector<uint32_t>& c = g_colours[{model, lo}];
    size_t colour = size_t(std::find(c.begin(), c.end(), hi) - c.begin());
    if (colour == c.size()) c.push_back(hi);
    g_pieces.push_back({model, lo, hi, cat, slot, int(no) + 1, int(colour) + 1});
    g_pieceAt[k] = g_pieces.size() - 1;
    if (write && g_pieces.size() < 20000)
        if (FILE* f = file(L"Rykers\\seen-clothes.txt", L"ab")) {
            fprintf(f, "%016llX %016llX %08X %08X\n", static_cast<unsigned long long>(model), static_cast<unsigned long long>(lo), hi, cat);
            fclose(f);
        }
    return g_pieces.size() - 1;
}
std::string pieceName(const Piece& p) { return std::string(kSlotNames[catOfSlot(p.slot)]) + " " + std::to_string(p.no) + ", colour " + std::to_string(p.colour); }
void readPieces() {
    if (g_piecesRead) return;
    const auto slotOf = fromOutfits<int (*)(uint32_t)>("RykersSlotOf");
    if (!slotOf) return;
    g_piecesRead = true;
    int n = 0;
    char b[96];
    if (FILE* f = file(L"Rykers\\seen-clothes.txt", L"rb")) {
        while (fgets(b, sizeof b, f)) {
            unsigned long long model = 0, lo = 0;
            unsigned hi = 0, cat = 0;
            if (sscanf(b, "%llX %llX %X %X", &model, &lo, &hi, &cat) != 4 || !model || !lo) continue;
            const int slot = slotOf(cat);
            if (slot >= 0) notePiece(model, lo, hi, cat, slot, false), ++n;
        }
        fclose(f);
    }
    logf("outfit: %d pieces of clothing known from before", n);
}
int readWorn(const Ped& p, uint64_t model, std::set<size_t>* on) {  // what p wears, written down; RykersWornNow's answer
    const auto worn = fromOutfits<int (*)(uint64_t, uint64_t, uint8_t*, int)>("RykersWornNow");
    const auto slotOf = fromOutfits<int (*)(uint32_t)>("RykersSlotOf");
    if (!worn || !slotOf || !model) return -1;
    readPieces();
    uint8_t b[48 * 16];
    const int n = worn(p.a, p.b, b, 48);
    for (int i = 0; i < n && i < 48; ++i) {
        uint64_t lo;
        uint32_t hi, cat;
        memcpy(&lo, b + i * 16, 8);
        memcpy(&hi, b + i * 16 + 8, 4);
        memcpy(&cat, b + i * 16 + 12, 4);
        const int slot = slotOf(cat);
        if (slot < 0 || !lo) continue;
        const size_t k = notePiece(model, lo, hi, cat, slot, true);
        if (on) on->insert(k);
    }
    return n;
}
void watchClothes(const Ped& p, ULONGLONG t) {  // story mode (sandbox.cpp): only reads, and only Jason and Lucia
    static ULONGLONG next = 0;
    if (t < next) return;
    next = t + 10000;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || CAM::IS_SCREEN_FADED_OUT() || !p.valid() || !ENTITY::DOES_ENTITY_EXIST(p) || !clothesThere()) return;
    const auto lead = fromOutfits<uint64_t (*)(int)>("RykersLeadModel");
    const uint64_t model = keyOf(p);
    if (!lead || !model || (model != lead(0) && model != lead(1))) return;
    const size_t had = g_pieces.size();
    readWorn(p, model, nullptr);
    if (g_pieces.size() != had) logf("outfit: %zu more pieces of clothing seen in the story", g_pieces.size() - had);
}
void outfitRefresh(ULONGLONG t) {  // every frame of the menu; on the tab Outfit, twice a second
    static ULONGLONG next = 0;
    if (g_tab != OUTFIT || t < next) return;
    next = t + 500;
    lookAtLeads(t);
    Tab& tab = g_tabs[OUTFIT];
    if (!suitsTab(OUTFIT) && g_cat[OUTFIT] == int(tab.cats.size())) g_cat[OUTFIT] = 0;  // it is off: that sub-tab is gone
    tab.items.clear();
    g_wornNow.clear();
    g_wornSays = -3;
    if (!g_clothes || rolling() || (isPill() && !g_human) || !exists(me())) return;
    const uint64_t model = keyOf(me());
    g_wornSays = readWorn(me(), model, &g_wornNow);
    if (g_wornSays < 0) return;  // can't be read now, or Lucia in the male body: no list, outfitNote says why
    std::vector<size_t> mine;
    for (size_t i = 0; i < g_pieces.size(); ++i) if (g_pieces[i].model == model) mine.push_back(i);
    std::stable_sort(mine.begin(), mine.end(), [](size_t a, size_t b) {
        const Piece &p = g_pieces[a], &q = g_pieces[b];
        return catOfSlot(p.slot) != catOfSlot(q.slot) ? catOfSlot(p.slot) < catOfSlot(q.slot) : p.no != q.no ? p.no < q.no : p.colour < q.colour;
    });
    for (const size_t i : mine) {
        const std::string n = pieceName(g_pieces[i]);
        tab.items.push_back({n, lower(n), kPieceKey + i, catOfSlot(g_pieces[i].slot), true, false});
    }
    if (inBody() && g_looksModel == model)  // never Jason's or Lucia's: those are the story's
        for (int i = 0; i < g_looksN; ++i) {
            const std::string n = "Whole Outfit " + std::to_string(i + 1);
            tab.items.push_back({n, lower(n), kLookKey + uint64_t(i), kLooksCat, true, false});
        }
}
int pieceWorn(uint64_t key) {  // -1: not a piece; 0, 1: on or not
    if (key < kPieceKey || key >= kPieceKey + g_pieces.size()) return -1;
    return g_wornNow.count(size_t(key - kPieceKey)) ? 1 : 0;
}

// ---- The sub-tabs, the list, and the buttons --------------------------------------------------------------------------------------------------
std::vector<int> sideCats() {
    const Tab& t = g_tabs[g_tab];
    const int fur = int(t.cats.size());  // Suits, the last one
    std::vector<int> v{0};
    if (g_tab == OUTFIT) {
        if (g_clothes) for (int c = 1; c < fur; ++c) v.push_back(c);
    } else {
        std::vector<char> any(t.cats.size());
        for (const Item& i : t.items) if (i.ok && !hidden(i)) any[size_t(i.cat)] = 1;
        for (int c = 1; c < fur; ++c) if (any[size_t(c - 1)]) v.push_back(c);
    }
    if (suitsTab(g_tab) && fur > 0) v.push_back(fur);
    return v;
}
std::vector<const Item*> outfitShown() {
    std::vector<const Item*> v;
    if (onLastTab()) return v;
    static const Item back{"Back To Yourself", "back to yourself", kYourself, 0, true, false};
    const std::string s = searched();
    if (g_tab == MODEL && notYourself() && (s.empty() || finds(back.low, s))) v.push_back(&back);  // the first, whenever you aren't yourself
    for (const Item& i : g_tabs[g_tab].items)
        if (i.ok && !hidden(i) && (s.empty() ? !g_cat[g_tab] || i.cat == g_cat[g_tab] - 1 : finds(i.low, s))) v.push_back(&i);
    return v;
}
int myLead() {  // 0 Jason, 1 Lucia; -1 another body
    if (notYourself()) return -1;
    const auto model = fromOutfits<uint64_t (*)(int)>("RykersLeadModel");
    const uint64_t k = keyOf(me());
    return model && k && k == model(1) ? 1 : 0;
}
// Why not, or null. At the click, and once more on the worker fiber.
const char* outfitNo(int tab, uint64_t key) {
    if (tab == MODEL && key == kYourself) return notYourself() ? nullptr : "You're yourself already";
    if (!counts::playing()) return "Only in sandbox";
    if (counts::g_phase > counts::CHOOSING) return tab == MODEL ? "Not while autosave is on: a save made in another body might not load" : "Not while autosave is on: the story's clothes stay as they are";
    if (coop::g_story) return "Not while you play the story together";
    const Ped p = me();
    if (PED::IS_PED_IN_ANY_VEHICLE(p, TRUE, TRUE, TRUE)) return "Get out of the vehicle first";
    if (ENTITY::IS_ENTITY_DEAD(p) || isDown()) return "Not while you're down";
    if (tab == OUTFIT && (rolling() || (isPill() && !g_human))) return "Animals have no clothes: Player Model, Back To Yourself first";
    if (tab == OUTFIT && !g_clothes) return "Clothes one at a time need " RYKERS_OUTFITS_NEW;
    const int lead = myLead();
    if (lead >= 0 && g_lead[lead].now[1] >= 0) return "Pick Own Clothes first: the last sub-tab of Outfit";
    if (lead == 1 && g_lead[1].now[3]) return "Pick Herself first: Player Model, Lucia's Body";
    if (tab == MODEL && !onBodiesList(key)) return "That one can't be played as";
    return nullptr;
}
bool outfitAct(const Item& i) {
    if (g_tab != OUTFIT && g_tab != MODEL) return false;
    if (onLastTab()) return true;  // its buttons are outfitClick's
    if (g_tab == MODEL && i.key == kYourself) {  // out of the ball (ball.h) as well: that ends in tick()
        const bool was = rolling();
        ballStop();
        if (was) return true;
    }
    g_leadsNext = 0;
    lookAtLeads(GetTickCount64());
    if (const char* const why = outfitNo(g_tab, i.key)) return notify(why), true;
    if (g_orders.size() >= 8) return notify("One moment, I'm still busy"), true;
    g_orders.push_back({g_tab, i, {}, 0, false});
    return true;
}
void outfitCarry(const Order& o) {  // worker fiber
    char m[240];
    if (o.tab == MODEL && o.item.key != kYourself && rolling()) {  // the ball first, as for the Pills
        ballStop();
        for (int i = 0; i < 100 && rolling(); ++i) WAIT(20);
        if (rolling()) return;
    }
    if (const char* const why = outfitNo(o.tab, o.item.key)) {
        logf("outfit: not done: %s", why);
        return notify(why);
    }
    const char* why = "";
    if (o.tab == MODEL) {
        if (o.item.key == kYourself) return notify(yourself(&why) ? "You're yourself again" : why);
        if (!intoBody(o.item.key, true, &why)) return *why ? notify(why) : void();
        const auto looks = fromOutfits<int (*)(uint64_t, int)>("RykersLooksOf");
        g_looksModel = o.item.key;
        g_looksN = g_clothes && looks ? std::max(0, looks(o.item.key, 32)) : 0;
        snprintf(m, sizeof m, "You're now: %s. To be yourself again: Player Model, Back To Yourself", o.item.name.c_str());
        return notify(m);
    }
    const Ped p = me();
    const uint64_t model = keyOf(p);
    if (o.item.key >= kLookKey && o.item.key < kLookKey + 32) {  // a whole outfit of the body you are in
        const int i = int(o.item.key - kLookKey);
        if (!inBody() || model != g_looksModel || i >= g_looksN) return notify("That outfit is another body's");
        const auto wear = fromOutfits<const char* (*)(uint64_t, uint64_t, uint64_t, int)>("RykersLookWear");
        why = wear ? wear(p.a, p.b, model, i) : RYKERS_OUTFITS " isn't there or is an older one";
        logf("outfit: whole outfit %d of %016llX: %s", i + 1, static_cast<unsigned long long>(model), why ? why : "on");
        snprintf(m, sizeof m, why ? "That can't be put on: %s" : "On: %s", why ? why : o.item.name.c_str());
        return notify(m);
    }
    const size_t k = size_t(o.item.key - kPieceKey);
    if (o.item.key < kPieceKey || k >= g_pieces.size()) return;
    const Piece pc = g_pieces[k];
    if (pc.model != model) return notify("That piece is another body's");
    std::set<size_t> on;
    if (readWorn(p, model, &on) < 0) return notify("The clothes can't be read just now: try again");
    const bool off = on.count(k) != 0;
    if (off) {
        const auto f = fromOutfits<const char* (*)(uint64_t, uint64_t, uint32_t)>("RykersSlotOff");
        why = f ? f(p.a, p.b, uint32_t(pc.lo)) : RYKERS_OUTFITS " isn't there or is an older one";
    } else {
        uint8_t key12[12];
        memcpy(key12, &pc.lo, 8);
        memcpy(key12 + 8, &pc.hi, 4);
        const auto f = fromOutfits<const char* (*)(uint64_t, uint64_t, const uint8_t*)>("RykersSlotWear");
        why = f ? f(p.a, p.b, key12) : RYKERS_OUTFITS " isn't there or is an older one";
    }
    if (!why && myLead() >= 0) g_clothesChanged = true;  // or a whole outfit wasn't Jason's or Lucia's anyway
    logf("outfit: %s %016llX %08X: %s", off ? "off" : "on", static_cast<unsigned long long>(pc.lo), pc.hi, why ? why : "done");
    snprintf(m, sizeof m, why ? off ? "That can't be taken off: %s" : "That can't be put on: %s" : off ? "Off: %s" : "On: %s", why ? why : o.item.name.c_str());
    notify(m);
    g_wornNow.clear();
}
void outfitNote(bool empty) {  // the words on All and the sub-tabs, where there is nothing else
    if (onLastTab()) return;
    const char* say = nullptr;
    if (g_tab == MODEL) say = empty ? "Nothing found" : nullptr;
    else if (!g_clothes) say = !RYKERS_SUITS ? "The tab Outfit needs " RYKERS_OUTFITS " in the mods folder." : g_outfits ? "Clothes one at a time need RykersOutfits.asi 1.28 or newer. The suits work as ever: the last sub-tab, Suits." : "The tab Outfit needs RykersOutfits.asi, 1.28 or newer.";
    else if (rolling() || (isPill() && !g_human)) say = "Animals have no clothes. To be yourself again: Player Model, Back To Yourself.";
    else if (g_wornSays == -2) say = "Lucia has the male body now. To change her clothes, pick Herself first: Player Model, Lucia's Body.";
    else if (g_wornSays == -1) say = "The clothes can't be read just now.";
    else if (empty) say = g_search.empty() && g_cat[OUTFIT] ? "Nothing here yet. What you wear turns up here, also what you wear in the story." : "Nothing found";
    if (!say) return;
    const float x = X0 + kSide + .02f;
    float y = kTop + .02f;
    for (const std::string& w : wrapped(say, .019f, X1 - x - .02f)) text(w, x, y, .019f, kDim, 0, 1.f), y += .024f;
}
