// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What was picked for Jason and Lucia stays on until something else is picked: a suit, and the male body for Lucia with or without one. Included by
// outfits.cpp after looks.h and askFor.
//
// A suit picked in the sandbox's tab Outfit is kept there; keys pressed after that change what is kept. In the story suits are only kept with the row on the
// F4 page switched on, and what was picked in sandbox never counts there. When the game has changed somebody's clothes (a load, a new start,
// the hospital), the suit goes back on once things are quiet. It is tried three times a minute at most: if the game insists, it wins in the story, and that
// is said. In sandbox it is tried again a minute later, so that nobody stays half dressed for good. A single piece that is gone: patch.h.
// What was picked, and the clothes from before the suit, are also in its keep file, so that Insert or a crash loses nothing.
struct Keep { int style = kStay, suit = 0; };
struct Picked {
    Keep of[kLeads];
    int body = -1;  // Lucia's: 1 the male one, 0 her own, -1 never picked here
} g_sand, g_story;
std::vector<Worn> g_before[2];     // the clothes from before the suit: Jason's, and Lucia's in the male body (her own: malebody.h)
std::vector<Worn> g_storyBefore[2], g_sandRead[2];  // in sandbox g_before is the sandbox's, and the story's wait here: clothes changed there never come back on in the story
bool g_wasSand = false, g_sandWait = false;  // Wait: on the way back to the story, but the player may still stay
ULONGLONG g_sandUntil = 0;         // the sandbox says again and again that it is on
bool g_inStory = false, g_inMissions = false;  // the two rows on the F4 page
bool g_fromTab[kLeads] = {}, g_adopt = false;
struct Kept {                      // how it is going
    unsigned got = 0;              // the pieces that really went on
    bool bare = false;             // and whether no clothes were left
    uint32_t held = 0;             // the outfit the game held for them then
    int seen = 0;
    ULONGLONG at[3] = {};          // the last times it was put back
    bool again = false, gave = false, told = false;
    ULONGLONG rest = 0;            // in sandbox: not tried again before that
    bool said = false;             // and that was told
    ULONGLONG lostAt = 0, patchedAt = 0, patchedFrom = 0;  // patch.h
    int patches = 0, lostSeen = 0;
    bool patch = false;
} g_kept[kLeads];
bool g_keepBegun = false;          // it is known whether this is sandbox

bool inSand() { return GetTickCount64() < g_sandUntil; }
Picked& picked() { return inSand() ? g_sand : g_story; }
bool manStays() { return (inSand() && g_sand.body >= 0 ? g_sand.body : g_story.body) > 0; }
bool keeps(int lead) { return (RYKERS_SUITS || suitThere(picked().of[lead].suit)) && picked().of[lead].style != kStay && (inSand() || g_inStory) && !g_kept[lead].gave; }

std::wstring keepFile() {
    const std::wstring s = swapFile();
    return s.empty() ? s : s.substr(0, s.find_last_of(L"\\/") + 1) + W_WFILE L"-keep.txt";
}
void writeKeep() {
    const std::wstring at = keepFile();
    FILE* f = at.empty() ? nullptr : _wfopen((at + L".new").c_str(), L"w");
    if (!f) return logf("couldn't write " W_FILE "-keep.txt: what was picked is only remembered until the game closes");
    fprintf(f, "What was picked for Jason and Lucia, and the clothes from before. Written by " W_FILE ".asi.\n");
    for (const Picked* p : {&g_sand, &g_story}) {
        const char* const where = p == &g_sand ? "sandbox" : "story";
        fprintf(f, "body %s %d\n", where, p->body);
        for (int i = 0; i < kLeads; ++i) if (p->of[i].style != kStay) fprintf(f, "keep %s %d %d %d\n", where, i, p->of[i].style, p->of[i].suit);
    }
    for (int i = 0; i < 4; ++i)  // 0 and 1 the story's, 2 and 3 the sandbox's while it is on
        for (const Worn& w : i >= 2 ? g_wasSand ? g_before[i - 2] : std::vector<Worn>() : g_wasSand ? g_storyBefore[i] : g_before[i])
            fprintf(f, "own %d %08X %08X %016llX %08X\n", i, w.item, w.cat, (unsigned long long)w.key.lo, w.key.hi);
    const bool good = !ferror(f);
    if (fclose(f) == 0 && good) MoveFileExW((at + L".new").c_str(), at.c_str(), MOVEFILE_REPLACE_EXISTING);
}
void readKeep() {
    g_sand = g_story = {};
    std::vector<Worn> own[4];
    auto share = [&] { for (int i = 0; i < 2; ++i) (g_wasSand ? g_storyBefore : g_before)[i] = own[i], (g_wasSand ? g_before : g_sandRead)[i] = own[i + 2]; };
    share();
    const std::wstring at = keepFile();
    FILE* f = at.empty() ? nullptr : _wfopen(at.c_str(), L"r");
    if (!f) return;
    char line[160], where[12];
    while (fgets(line, sizeof line, f)) {
        int i = 0, style = 0, suit = 0;
        Worn w{};
        unsigned long long lo = 0;
        if (sscanf(line, "own %d %8X %8X %16llX %8X", &i, &w.item, &w.cat, &lo, &w.key.hi) == 5) {
            w.key.lo = lo;
            if (i >= 0 && i < 4 && own[i].size() < 64) own[i].push_back(w);
        } else if (sscanf(line, "keep %11s %d %d %d", where, &i, &style, &suit) == 4) {
            if (i >= 0 && i < kLeads && style >= 0 && style < kOff && suit >= g_leads[i].first && suit < g_leads[i].end) (strcmp(where, "story") ? g_sand : g_story).of[i] = {style, suit};
        } else if (sscanf(line, "body %11s %d", where, &i) == 2) (strcmp(where, "story") ? g_sand : g_story).body = i < 0 ? -1 : i != 0;
    }
    fclose(f);
    share();
}

// ---- The clothes from before ----
bool isClothing(const Worn& w) { return w.item && !isSuit(w.item) && coveredBy(w.cat); }
void noteBefore(int lead, const std::vector<Worn>& now, unsigned had, int man) {
    if (had || !ownClothes(now) || (lead == LUCIA && (man != 1 || !manStays()))) return;
    std::vector<Worn> v;
    for (const Worn& w : now) if (travels(w)) v.push_back(w);
    std::vector<Worn>& b = g_before[lead];
    const bool known = v.size() == b.size() && std::all_of(v.begin(), v.end(), [&b](const Worn& w) { return has(b, w.item); });
    b = v;
    if (!known) writeKeep();
}
// Clothes that weren't there before: then the game has dressed them since, and that counts.
bool dressedSince(int lead, const std::vector<Worn>& now) {
    return g_before[lead].empty() || std::any_of(now.begin(), now.end(), [lead](const Worn& w) { return isClothing(w) && !has(g_before[lead], w.item); });
}
bool asBefore(int lead, const std::vector<Worn>& now) {
    return !dressedSince(lead, now) && std::all_of(g_before[lead].begin(), g_before[lead].end(), [&now](const Worn& w) { return !isClothing(w) || has(now, w.item); });
}
void justAsBefore(int lead, const Ped& p, std::vector<Worn>* now) {  // the game's own record can be of other clothes than those that were on
    const std::vector<Worn>& b = g_before[lead];
    if (b.empty() || asBefore(lead, *now)) return;
    std::vector<uint8_t> keys(b.size() * 12);
    for (size_t i = 0; i < b.size(); ++i) {
        const Key k = b[i].key.lo ? b[i].key : Key{b[i].item, 0};
        memcpy(&keys[i * 12], &k.lo, 8);
        memcpy(&keys[i * 12 + 8], &k.hi, 4);
    }
    const char* const why = wearList(p, keys.data(), int(b.size()), 0);
    wornBy(p, now);
    logf("%s: other clothes than before came back; %s", g_leads[lead].name, why ? why : asBefore(lead, *now) ? "now it's the same ones" : "not all of them went on");
}
bool ownBack(const Lead& L, const Ped& p, std::vector<Worn>* now, bool exact) {
    if (!redress(L, p, now)) return false;
    if (exact && !g_faulted) justAsBefore(JASON, p, now);
    return true;
}
// Lucia in the male body without a suit.
bool manClothes(const Lead& L, const Ped& p, std::vector<Worn>* now) {
    const bool since = dressedSince(LUCIA, *now);
    if (!manOn(L, p, now)) return false;
    if (!since) justAsBefore(LUCIA, p, now);
    for (const Worn& w : *now) if (isSuit(w.item)) takeOff(p, w.item);
    WAIT(200);
    return guardOpen() && wornBy(p, now);
}

// ---- What is picked ----
void chosen(int lead, int style) {  // by a key, the F4 page or the tab; called when it is done
    Kept& g = g_kept[lead];
    Keep& k = picked().of[lead];
    const Keep was = k;
    const int suit = std::max(suitFor(g_leads[lead]), 0);
    if (g.again && style == k.style && suit == k.suit) return;  // only put back
    g = {};
    if (style == kOff || !(inSand() ? g_fromTab[lead] || k.style != kStay || g_inStory : g_inStory)) k.style = kStay;
    else k = {style, suit};
    if (g_leads[lead].next == kStay) g_fromTab[lead] = false;  // else it is for what comes next
    if (k.style != was.style || k.suit != was.suit) writeKeep();
}
void keptNow(int lead, const Ped& p, int style) {  // what came of it
    Kept& g = g_kept[lead];
    const bool again = g.again;
    g.again = false;
    std::vector<Worn> v;
    if (style == kOff || !here(p) || !wornBy(p, &v)) return;
    g.got = suitOnHim(v, std::max(suitFor(g_leads[lead]), 0)) | (again && inSand() ? g.got : 0u);  // in sandbox what the game took off once more meanwhile is still wanted; in the story that piece is let go
    g.bare = !ownClothes(v);
    g.gave |= !again && !g.got;  // it never went on: said already, and not tried on and on
    g.held = heldOutfit(g_leads[lead].id);
}
const char* pickOutfit(int lead, int suit, int style) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (lead < 0 || lead >= kLeads || style >= kStyleCount) return "there is no such outfit";
    Lead& L = g_leads[lead];
    if (!usable()) return "this game version isn't supported";
    if (suit >= 0 && (suit >= kSuitCount || leadOf(suit) != lead || !suitThere(suit))) return "that " W_SUIT " isn't there";
    if (style != kOff && suitFor(L) < 0) return "there is none here";
    if (suit >= 0) {
        L.suit = suit;
    }
    g_fromTab[lead] = true;
    logf("%s, picked in the menu: " W_SUIT " %d, %s", L.name, L.suit + 1, style < 0 ? "the same style" : kStyles[style].name);
    askFor(style < 0 ? kSameStyle : style, lead);
    return nullptr;
}
const char* pickBody(bool man) {
    if (!guardOpen()) return "Rykers Mod is off";
    if (!usable()) return "this game version isn't supported";
    if (GetTickCount64() < g_busyUntil) return "one moment, still changing";
    Lead& L = g_leads[LUCIA];
    if (man != manStays()) g_before[LUCIA].clear();
    (inSand() ? g_sand : g_story).body = man;
    if (!inSand()) g_sand.body = -1;
    writeKeep();
    g_kept[LUCIA].gave = false;
    for (ULONGLONG& t : g_kept[LUCIA].at) t = 0;
    logf("Lucia's body: %s", man ? "the male one, until it is changed back" : "her own");
    if (L.pending && L.want != kStay) return notify("Lucia isn't around, and changes on showing up"), nullptr;
    const Ped p = pedOf(LUCIA);
    std::vector<Worn> v;
    if (here(p) && wornBy(p, &v)) {
        if (suitOnHim(v)) return notify(man ? "Lucia keeps the male body when the " W_SUIT " comes off" : "Lucia has her own body back when the " W_SUIT " comes off"), nullptr;
        if (inMan(p, v) == (man ? 1 : 0)) return notify(man ? "Lucia has the male body already" : "Lucia is herself"), nullptr;
    }
    L.want = kBody;
    start();
    return nullptr;
}
void sandTurn(bool keep = false) {  // into sandbox, or out of it. keep: the story goes on in what is on now
    const bool in = inSand();
    if (in == g_wasSand) return;
    if (in) for (int i = 0; i < 2; ++i) {
        g_storyBefore[i] = g_before[i];
        if (!g_sandRead[i].empty()) g_before[i] = g_sandRead[i];  // Insert in sandbox
        g_sandRead[i].clear();
    } else {
        for (int i = 0; i < 2; ++i) {
            g_sandRead[i] = g_before[i];  // for staying after all
            if (!keep) g_before[i] = g_storyBefore[i];
            g_storyBefore[i].clear();
        }
        for (Lead& L : g_leads) { L.pending = false; L.want = L.next = kStay; }  // picked there for somebody who was away: that stays there
    }
    swapTurn(in, keep);
    g_wasSand = in;
    writeKeep();
}
void sandOver() {
    swapForget();
    for (auto& b : g_sandRead) b.clear();
}
void keepOn(int on) {  // 1: sandbox is on. 3: the story is. 2: the story is, and goes on in what is on now. 0: on the way there, the player may still stay
    g_sandUntil = on == 1 ? GetTickCount64() + 20000 : 0;
    g_sandWait = !on;
    sandTurn(on == 2);
    if (on >= 2) sandOver();
}

// ---- Putting it back ----
void keepWatch(ULONGLONG now) {
    static ULONGLONG next = 0;
    sandTurn();
    if (!next) next = now + 3000;  // after Insert the sandbox has to say first that it is on, or its suit would be taken for the story's
    if (now < next || now < g_busyUntil) return;
    next = now + 2000;
    if (!g_keepBegun && !inSand() && !g_sandWait) sandOver();  // a new start, and nobody speaks of sandbox: what it left is over
    g_keepBegun = true;
    for (const Lead& L : g_leads) if (!L.pending && (L.want != kStay || L.next != kStay)) return;  // who is away may wait for an hour: the other one is kept dressed meanwhile
    if (!CAM::IS_GAMEPLAY_CAM_RENDERING() || DLC::GET_IS_LOADING_SCREEN_ACTIVE()) {
        for (Kept& g : g_kept) g.seen = 0;
        return;
    }
    bool go = false;
    for (int i = 0; i < kLeads; ++i) {
        if (!guardOpen()) break;
        if (g_leads[i].pending) continue;  // changes on showing up anyway
        Kept& g = g_kept[i];
        Keep& k = picked().of[i];
        const bool body = i == LUCIA && manStays();
        const Ped p = pedOf(i);
        std::vector<Worn> v;
        if ((!body && !keeps(i) && !(g_adopt && g_inStory)) || g.gave || !here(p) || !wornBy(p, &v) || v.empty()) { g.seen = 0; continue; }
        const unsigned on = suitOnHim(v);
        if (g_adopt && g_inStory && k.style == kStay && on) {  // the row was switched on with a suit on already
            for (int s = g_leads[i].first; s < g_leads[i].end; ++s) if (suitOnHim(v, s) == on) g_leads[i].suit = s, k = {styleNow(on, dressed(i, v)), s}, g.got = on;
            writeKeep();
        }
        const int man = i == LUCIA ? inMan(p, v) : 1;
        if (man < 0) continue;
        const bool suit = keeps(i) && suitThere(k.suit) && (i == JASON || g_tex.build);
        if (!suit && !body) { g.seen = 0; continue; }
        const unsigned want = !suit ? 0 : g.got ? g.got : kStyles[k.style].mask | (i == LUCIA ? unsigned(HEAD) : 0u);
        if (man == 1 && (suitOnHim(v, k.suit) & want) == want && !(suit && g.bare && ownClothes(v))) { g.seen = 0; g.told = false; continue; }
        if (now < g.rest) { g.seen = 0; continue; }
        if (++g.seen < 2) continue;  // twice in a row: the game may still be dressing them
        g.seen = 0;
        // An outfit the game has begun to hold for them since: a mission that wants certain clothes. In sandbox there are none.
        const uint32_t held = heldOutfit(g_leads[i].id);
        if (!inSand() && !g_inMissions && g.got && held && held != g.held && !isSuit(held)) {
            if (!g.told) logf("%s: the game holds outfit %08X, so the " W_SUIT " waits", g_leads[i].name, held);
            g.told = true;
            continue;
        }
        if (g.at[2] && now - g.at[2] < 60000) {
            if (inSand() && suit) {
                g.rest = now + 60000;
                for (ULONGLONG& t : g.at) t = 0;
                logf("%s: undone three times in a minute, tried again in a minute", g_leads[i].name);
                if (!g.said) notify((std::string("The game keeps changing ") + g_leads[i].name + " back. I'll try again in a minute").c_str());
                g.said = true;
                continue;
            }
            g.gave = true;
            logf("%s: undone three times in a minute, given up", g_leads[i].name);
            char t[160];
            snprintf(t, sizeof t, "The game keeps changing %s back, so I've stopped. Pick it again to try once more", g_leads[i].name);
            notify(t);
            continue;
        }
        g.at[2] = g.at[1];
        g.at[1] = g.at[0];
        g.at[0] = now;
        logf("%s: %s (%X of %X on), putting it back", g_leads[i].name, suit ? "the " W_SUIT " is gone" : "the male body is gone", suitOnHim(v, k.suit), want);
        if (suit) g_leads[i].suit = k.suit;
        g_leads[i].want = suit ? k.style : kBody;
        g.again = go = true;
    }
    g_adopt = false;
    if (go) start();
}

// ---- For the sandbox's tabs (sandbox\outfit.h) ----
// The nth suit there is for somebody; null: no more.
const char* suitNamed(int lead, int nth, int* suit) {
    if (!guardOpen() || !suit || lead < 0 || lead >= kLeads || nth < 0) return nullptr;
    for (int s = g_leads[lead].first; s < g_leads[lead].end; ++s) {
        if (!suitThere(s) || nth-- > 0) continue;
        *suit = s;
        const char* const n = g_tex.suits && ((g_tex.suits() >> s) & 1) ? g_tex.name(s) : "";
        return n && *n ? suitTitle(n) : "";
    }
    return nullptr;
}
const char* styleNamed(int lead, int style) {
    if (style < 0) return g_pack ? g_pack->title : nullptr;  // what the sub-tab is called
    if (!g_pack && style < kOff) return lead >= 0 && lead < kLeads ? "" : nullptr;  // none here. One can still be on (the game has one of its own, or a save from before): Own Clothes takes it off
    if (g_pack && g_pack->styles && lead >= 0 && lead < kLeads && style < kStyleCount) return lead == LUCIA && style != kOff && !(kStyles[style].mask & HEAD) ? "" : g_pack->styles[style];
    if (lead < 0 || lead >= kLeads || style < 0 || style >= kStyleCount) return nullptr;
    return style == kOff ? "Own Clothes" : lead == LUCIA && !(kStyles[style].mask & HEAD) ? "" : kStyles[style].name;  // "": not for her
}
// 0 whether they are around, 1 the suit on them or -1, 2 the style, 3 the male body picked, 4 being changed, 5 it is kept. How many were written.
int outfitNow(int lead, int* out, int n) {
    if (!out || !guardOpen() || lead < 0 || lead >= kLeads || n < 6 || !usable()) return 0;
    const Lead& L = g_leads[lead];
    const Ped p = pedOf(lead);
    std::vector<Worn> v;
    out[0] = here(p) && wornBy(p, &v);
    out[1] = -1;
    out[2] = kOff;
    out[3] = lead == LUCIA && manStays();
    out[4] = GetTickCount64() < g_busyUntil || L.pending || L.want != kStay || L.next != kStay;
    out[5] = keeps(lead);
    const unsigned on = suitOnHim(v);
    for (int s = L.first; s < L.end && on; ++s) if (suitOnHim(v, s)) out[1] = s;
    if (on) out[2] = styleNow(on, dressed(lead, v));
    return 6;
}
