// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Report a bug: marks the moment, in the log (bugmark:) and in Rykers\bug-marks.txt, so that 3 REPORT A BUG (pack\files\report.ps1) takes it along after
// the game. Included by menu.h after ball.h, inside its namespace. Three ways: the tab Feedback in the spawn menu (feedback.h; Options > Help > Report A Bug opens it), and in story
// mode too F4 > Sandbox > Mark A Bug Now, A Few Words About The Bug (a note, if this Kerosene can take text), or a key of the player's choice (off at first).
// Nothing is sent from here. Kerosene's callbacks only leave a wish; the marking is done in the tick, where the natives are asked anyway. The place is
// one of the mod's own maps by name, or the position rounded to 50 m: the game's own names of areas could give away places of the story not reached
// yet, so none are asked for. Unproven: that F9, Pause and Scroll Lock are free in the game and in Vodka; so the key is off until the player picks one.
// What sends a report: the friends' script sends it to the owner; the public one goes through the app (report\public), which makes a GitHub issue the player posts.
#define BUG_AFTER "After the game: press Report a bug in the Rykers Mod app"
#define BUG_KEPT "It goes along with your next report: after the game, press Report a bug in the Rykers Mod app"
#define BUG_ENOUGH "That's enough moments for one game: close it and press Report a bug in the Rykers Mod app"
#define BUG_PAGE "Writes down this moment for a bug report. After the game, press Report a bug in the Rykers Mod app: it shows you everything, and you post it yourself."
constexpr uint64_t kBugMark = 900;  // key in the tab OPTIONS
const char* const kBugKeyNames[] = {"Off", "F9", "Pause", "Scroll Lock"};
const int kBugKeys[] = {0, VK_F9, VK_PAUSE, VK_SCROLL};
constexpr int kMostBugs = 50;      // a game; the file keeps as many
int g_bugKey = 0, g_bugMarks = 0;
ULONGLONG g_bugAt = 0;
bool g_bugWish = false;
std::string g_bugWords;  // with the wish, from the F4 menu
void addBugMark() {
    put(OPTIONS, "Help", "Report A Bug", kBugMark);
    if (g_tabs[FEEDBACK].cats.empty()) g_tabs[FEEDBACK].cats = {"Report A Bug", "Ideas", "My Reports", "What Gets Sent"}, g_cat[FEEDBACK] = 1;  // feedback.h
}
// The player's words, 120 plain letters at most. Never in it: "=", and what looks like a key, a password, a join code, an address or a folder; the names
// of this PC, its player and the friends who are here. report.ps1 looks once more. A word that is hidden shows what it was.
std::string bugPlain(const char* s) {
    const auto low = [](std::string w) { for (char& c : w) c = char(tolower(uint8_t(c))); return w; };
    std::string r, w;
    int next = 0;  // "relaykey: ..." 2: the word after it goes too; "password" 1: if it goes on with "is"
    const auto word = [&] {
        if (w.empty()) return;
        const std::string l = low(w);
        std::string bare;
        for (const char c : l) if (isalnum(uint8_t(c))) bare += c;
        int letters = 0, digits = 0, dots = 0, colons = 0, other = 0;
        for (const char c : l) isalpha(uint8_t(c)) ? ++letters : isdigit(uint8_t(c)) ? ++digits : c == '.' ? ++dots : c == ':' ? ++colons : ++other;
        std::string is = w;
        bool key = false;
        for (const char* k : {"relaykey", "hostkey", "listkey", "password", "passwd", "secret", "token", "apikey"}) key = key || bare.find(k) != std::string::npos;
        if (key) is = "[key]", next = strchr("=:", l.back()) ? 2 : l.find_first_of("=:") == std::string::npos ? 1 : 0;
        else if (next && (bare == "is" || bare == "was" || bare.empty())) next = 2;
        else if (next == 2) is = "[key]", next = 0;
        else if (l.find("rykers-") != std::string::npos || l.find("ryk-") != std::string::npos) is = "[code]";
        else if (l.find('@') != std::string::npos && dots) is = "[email]";
        else if (l.find("://") != std::string::npos || !l.compare(0, 4, "www.")) is = "[link]";
        else if (l.find('\\') != std::string::npos || l.find(":/") != std::string::npos || !l.compare(0, 2, "//")) is = "[folder]";
        else if ((dots >= 3 && digits >= 4 && !letters) || (colons >= 3 && digits)) is = "[address]";
        else if (bare.size() >= 16 && letters && digits) is = "[code]";
        if (!key && next == 1) next = 0;
        r += (r.empty() ? "" : " ") + is;
        w.clear();
    };
    for (; s && *s && r.size() < 600; ++s)
        if (uint8_t(*s) <= ' ') word(); else w += *s;
    word();
    char b[256];
    std::vector<std::pair<std::string, const char*>> names;
    if (const DWORD n = GetEnvironmentVariableA("USERNAME", b, sizeof b); n && n < sizeof b) names.push_back({b, "[name]"});
    if (const DWORD n = GetEnvironmentVariableA("COMPUTERNAME", b, sizeof b); n && n < sizeof b) names.push_back({b, "[pc]"});
    names.push_back({g_name, "[name]"});
    for (const auto& p : g_net.peers) if (p.in) names.push_back({p.card.name, "[name]"});
    for (const auto& n : names) {
        if (n.first.size() < 2) continue;
        const std::string what = low(n.first);
        for (size_t at = 0; (at = low(r).find(what, at)) != std::string::npos;) {  // as a word of its own
            const bool whole = (!at || !isalnum(uint8_t(r[at - 1]))) && (at + what.size() >= r.size() || !isalnum(uint8_t(r[at + what.size()])));
            if (whole) r.replace(at, what.size(), n.second), at += strlen(n.second); else ++at;
        }
    }
    std::string out;
    for (const char c : r) if (out.size() < 120 && (isalnum(uint8_t(c)) || strchr(" .,!?'-:;()/&+#@[]", c))) out += c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
std::string bugPlace() {
    const Ped p = me();
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || !exists(p)) return "loading";
    const Vector3 v = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    char b[80];
    const int map = places::mapAt(v);
    if (map >= 0) snprintf(b, sizeof b, "at our place %s", places::kMaps[map]->name);
    else snprintf(b, sizeof b, "around %d, %d, %d", int(lroundf(v.x / 50) * 50), int(lroundf(v.y / 50) * 50), int(lroundf(v.z / 10) * 10));
    return b;
}
std::vector<std::string> bugLines() {  // Rykers\bug-marks.txt, the oldest first
    std::vector<std::string> v;
    if (FILE* f = file(L"Rykers\\bug-marks.txt", L"rb")) {
        char b[600];
        while (fgets(b, sizeof b, f)) v.push_back(b);
        fclose(f);
    }
    return v;
}
bool writeBugLines(const std::vector<std::string>& v) {
    FILE* const f = file(L"Rykers\\bug-marks.txt.new", L"wb");
    if (!f) return false;
    for (const std::string& s : v) fputs(s.c_str(), f);
    return fclose(f) == 0 && MoveFileExW((modsDir() + L"Rykers\\bug-marks.txt.new").c_str(), (modsDir() + L"Rykers\\bug-marks.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
}
bool keepMark(const std::string& what, const std::string& note) {  // the words only in the file, where they can be thrown away again (feedback.h), never in the log
    if (g_bugMarks >= kMostBugs) return notify(BUG_ENOUGH), false;
    ++g_bugMarks;
    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[500];
    snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d %s", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, what.c_str());
    logf("bugmark: %d, %s%s", g_bugMarks, line, note.empty() ? "" : ", with words");
    std::vector<std::string> keep = bugLines();  // the newest ones of before, then this one
    if (keep.size() >= size_t(kMostBugs)) keep.erase(keep.begin(), keep.end() - (kMostBugs - 1));
    keep.push_back(line + (note.empty() ? "" : ", note: " + note) + "\n");
    if (writeBugLines(keep)) return true;
    logf("bugmark: Rykers\\bug-marks.txt couldn't be written; that moment is in the log all the same");
    return notify("The moment is in the log, but your words couldn't be kept: Rykers\\bug-marks.txt can't be written"), false;
}
bool markBug(const char* how, const std::string& note, const char* kind = "") {
    const ULONGLONG t = GetTickCount64();
    if (g_bugAt && t - g_bugAt < 3000 && note.empty() && !*kind) return notify("That moment is marked already"), false;
    const SandboxInfo i = now();
    const char* mode = i.state == SANDBOX_STORY ? (coop::isOn() ? "story, co-op" : "story") : counts::holds() ? "sandbox, saving for real" : i.state == SANDBOX_ON ? "sandbox"
                     : i.state == SANDBOX_WAITING ? "waiting for the story save" : "switching";
    const int n = playing();
    const std::string who = n <= 1 ? "alone" : std::to_string(n) + (g_net.role() == net::HOSTING ? " playing, hosting" : " playing, joined"), v = vodkaVersion();
    char what[360];
    snprintf(what, sizeof what, "%s, %s, Rykers Mod %s, Vodka %s, %s, %zu things made, by %s%s%s", mode, bugPlace().c_str(), kModVersion, v.empty() ? "unknown" : v.c_str(), who.c_str(), g_made.size(), how,
             *kind ? ", kind: " : "", kind);
    if (!keepMark(what, note)) return false;
    g_bugAt = t;
    notify(("Moment " + std::to_string(g_bugMarks) + " marked" + (note.empty() ? "" : ", with your words") + ". " BUG_AFTER " and say what happened").c_str());
    return true;
}
bool bugClick(uint64_t key) {  // Options > Help > Report A Bug: the way to the tab Feedback. true: it was this one
    if (key != kBugMark) return false;
    turnTo(FEEDBACK, 1);
    return true;
}
void bugTick(uint32_t state) {  // sandbox.cpp, every frame, in story mode as well. The key: not while typing or with the F4 menu open
    static Watch w[4];
    const int k = g_bugKey > 0 && g_bugKey < 4 ? g_bugKey : 0;
    const bool hit = k && w[k].pressed(kBugKeys[k]);  // asked every frame, so that a press while it can't count isn't kept for later
    if (g_bugWish) g_bugWish = false, markBug("the F4 menu", bugPlain(g_bugWords.c_str())), g_bugWords.clear();
    else if (hit && gameInFront() && !(state & KEROSENE_STATE_MENU_OPEN) && !g_typing) markBug(kBugKeyNames[k], "");
}
const char* bugNot() { return vguard::g_why ? "Rykers Mod is off. F4 > Addons says why." : !online::open() ? online::say() : nullptr; }  // no frame of ours runs then: say so, instead of a mark that comes later or never
void KEROSENE_CALL bugPick(void*) {
    if (const char* no = bugNot()) return notify(no);
    g_bugWish = true;
}
void KEROSENE_CALL bugWords(void*, const char* s) {
    if (const char* no = bugNot()) return notify(no);
    g_bugWords = std::string(s ? s : "", s ? strnlen(s, 600) : 0), g_bugWish = true;  // cleaned in the tick, which knows the friends' names
}
void KEROSENE_CALL bugKeySet(void*, int32_t i) { if (i >= 0 && i < 4) g_bugKey = i; }
const KeroseneApiV1* g_bugApi = nullptr;
KeroItem g_bugItem{};
void setBugKey(int i) {  // from the tab Feedback: Kerosene keeps it, as it keeps what is picked on its own page
    g_bugKey = i;
    if (g_bugApi && KEROSENE_API_HAS(g_bugApi, item_set_list) && g_bugApi->item_set_list) g_bugApi->item_set_list(g_bugApi->context, g_bugItem, i);
}
void bugPage(const KeroseneApiV1* api, KeroMenu page) {  // in Kerosene's page of the mod (F4 > Sandbox), story mode too
    void* c = api->context;
    if (KEROSENE_API_HAS(api, add_header) && api->add_header) api->add_header(c, page, "Bug Report");
    api->add_action(c, page, "Mark A Bug Now", BUG_PAGE, bugPick, nullptr);
    if (KEROSENE_API_HAS(api, add_text_input) && api->add_text_input)
        api->add_text_input(c, page, "A Few Words About The Bug", "What went wrong, in a few words. It marks this moment with them.", "What went wrong?", "", bugWords, nullptr);
    g_bugApi = api;
    api->item_set_saved(c, g_bugItem = api->add_list(c, page, "Bug Mark Key", "With the menu closed, this key marks a moment for a bug report. Off at first.", kBugKeyNames, 4, 0, bugKeySet, nullptr), 1);
}
