// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tab Feedback: mark a moment with its kind and a few words, or leave an idea; see what will go along with the next report, throw one away, and
// read what a report holds. Included by menu.h after bugmark.h, inside its namespace. All of it lands in Rykers\bug-marks.txt as before (bugmark.h).
// Nothing is sent from here, ever: that is 3 REPORT A BUG, outside, after the game, and only after a YES. In the public edition it is the app's button Report a
// bug (report\public), which opens a filled-in GitHub issue; there "sent" is what the player said they posted. Either notes it in
// Rykers\reports-sent.txt ("2026-01-02 03:10:11", the time of a mark, one a line); here that file is only read.
namespace feedback {
enum Page { BUG = 1, IDEA, MINE, WHAT };  // the sub-tabs, as g_cat counts them
const char* const kBugKinds[] = {"Crash or freeze", "Spawning", "Tools",
                                 "Looks or graphics", "Saves", "Menu", "Other"};
constexpr int kBugs = int(sizeof kBugKinds / sizeof *kBugKinds);
const char* const kIdeaKinds[] = {"I wish...", "This was fun", "Too hard to find", "Something else"};
constexpr float L = X0 + kSide + .012f, R = X1 - .02f, W = R - L, kRow = .052f;
constexpr int kOnPage = 11, kGoesAlong = kPublic ? 10 : 30;  // the report takes the newest 30 of the last 7 days (report.ps1); the public one 10 (ReportMaker.cs, MostMarks)
int g_kind[2] = {-1, -1}, g_stars = 0, g_from = 0;
std::string g_words[2];
struct Mark { std::string line, stamp; bool sent, old; };
std::vector<Mark> g_marks;  // the newest first
ULONGLONG g_readAt = 0, g_sureUntil = 0;
std::string g_sureOf;
int page() { return std::max(int(BUG), std::min(int(WHAT), g_cat[FEEDBACK])); }
int side() { return page() == IDEA; }
Box kindBox(int i) { return {L + (i % 4) * W / 4, kTop + .062f + (i / 4) * .046f, W / 4 - kGap, .042f}; }
Box starBox(int i) { return {L + i * W / 8, kTop + .136f, W / 8 - kGap, .036f}; }
Box wordsBox() { return {L, kTop + .206f, W - kGap, .042f}; }
Box doBox() { return {L, kTop + .264f, W - kGap, .06f}; }
Box keyBox_(int i) { return {L + i * W / 4, kTop + .372f, W / 4 - kGap, .036f}; }
Box rowBox(int i) { return {L, kTop + .034f + i * kRow, W - kGap, kRow - kGap}; }
Box awayBox(int i) { const Box b = rowBox(i); return {b.x + b.w - .066f, b.y + .007f, .06f, b.h - .014f}; }
Box turnBox(int i) { return {R - kGap - (2 - i) * .075f, kTop - .002f, .071f, .03f}; }  // 0 newer, 1 older
std::string cut(const std::string& line, const char* from, const char* to) {
    const size_t a = line.find(from);
    if (a == std::string::npos) return "";
    const size_t at = a + strlen(from), end = *to ? line.find(to, at) : std::string::npos;
    return line.substr(at, end == std::string::npos ? end : end - at);
}
void read() {
    g_readAt = GetTickCount64();
    std::vector<std::string> sent;
    if (FILE* f = file(L"Rykers\\reports-sent.txt", L"rb")) {
        char b[64];
        while (fgets(b, sizeof b, f)) if (strlen(b) >= 19) sent.push_back(std::string(b, 19));
        fclose(f);
    }
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const uint64_t week = ((uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime) - 7ull * 24 * 3600 * 10000000;
    ft = {DWORD(week), DWORD(week >> 32)};
    SYSTEMTIME u, l;
    FileTimeToSystemTime(&ft, &u);
    SystemTimeToTzSpecificLocalTime(nullptr, &u, &l);
    char since[24];
    snprintf(since, sizeof since, "%04d-%02d-%02d %02d:%02d:%02d", l.wYear, l.wMonth, l.wDay, l.wHour, l.wMinute, l.wSecond);
    g_marks.clear();
    for (const std::string& s : bugLines()) {
        const std::string w = s.substr(0, s.find_last_not_of("\r\n") + 1);
        if (w.size() < 20 || w[4] != '-' || w[13] != ':') continue;
        const std::string at = w.substr(0, 19);
        g_marks.insert(g_marks.begin(), {w, at, std::find(sent.begin(), sent.end(), at) != sent.end(), at < since});
    }
}
void away(size_t i) {  // asked twice; that very line and no other
    const std::string line = g_marks[i].line;
    if (g_sureOf != line || GetTickCount64() >= g_sureUntil) { g_sureOf = line, g_sureUntil = GetTickCount64() + 5000; return; }
    g_sureOf.clear();
    std::vector<std::string> keep = bugLines();
    for (size_t k = keep.size(); k-- > 0;)
        if (keep[k].substr(0, keep[k].find_last_not_of("\r\n") + 1) == line) { keep.erase(keep.begin() + k); break; }
    const bool ok = writeBugLines(keep);
    read();
    notify(ok ? "Gone: it won't be in a report. The log only keeps that a moment was marked, without your words" : "That one couldn't be thrown away just now");
}
void mark() {
    const std::string words = bugPlain(g_words[0].c_str());
    if (markBug("the Feedback tab", words, g_kind[0] >= 0 ? kBugKinds[g_kind[0]] : "")) g_words[0].clear(), g_kind[0] = -1, g_readAt = 0;
}
void keepIdea() {
    const std::string words = bugPlain(g_words[1].c_str());
    if (words.empty() && !g_stars) return notify("Write a few words or pick some stars first");
    std::string s = std::string("idea, kind: ") + (g_kind[1] >= 0 ? kIdeaKinds[g_kind[1]] : "Something else");
    if (g_stars) s += ", " + std::to_string(g_stars) + " of 5 stars";
    if (!keepMark(s + ", Rykers Mod " + kModVersion, words)) return;
    notify("Kept, thank you! " BUG_KEPT);
    g_words[1].clear(), g_kind[1] = -1, g_stars = 0, g_readAt = 0;
}
bool click(float x, float y) {
    const int p = page();
    if (p == BUG || p == IDEA) {
        for (int i = 0; i < (p == BUG ? kBugs : 4); ++i) if (kindBox(i).has(x, y)) return g_kind[side()] = g_kind[side()] == i ? -1 : i, true;
        if (wordsBox().has(x, y)) return g_typing = true;
        if (doBox().has(x, y)) return p == BUG ? mark() : keepIdea(), true;
        if (p == IDEA) for (int i = 0; i < 5; ++i) if (starBox(i).has(x, y)) return g_stars = g_stars == i + 1 ? 0 : i + 1, true;
        if (p == BUG) for (int i = 0; i < 4; ++i) if (keyBox_(i).has(x, y)) return setBugKey(i), true;
    } else if (p == MINE) {
        for (int i = 0; i < kOnPage; ++i) if (size_t(g_from + i) < g_marks.size() && awayBox(i).has(x, y)) return away(size_t(g_from + i)), true;
        if (turnBox(0).has(x, y) && g_from > 0) return g_from -= kOnPage, true;
        if (turnBox(1).has(x, y) && size_t(g_from + kOnPage) < g_marks.size()) return g_from += kOnPage, true;
    }
    return false;
}
void typed(int vk) {
    std::string& s = g_words[side()];
    char c = 0;
    if (vk == VK_RETURN) { g_typing = false; return; }
    if (vk == VK_BACK) { if (!s.empty()) s.pop_back(); return; }
    if (vk >= 'A' && vk <= 'Z') c = char(s.empty() || (s.size() > 1 && s.back() == ' ' && strchr(".!?", s[s.size() - 2])) ? vk : tolower(vk));
    else if ((vk >= '0' && vk <= '9') || (vk == VK_SPACE && !s.empty())) c = char(vk);
    else if (vk == VK_OEM_PERIOD) c = '.';
    else if (vk == VK_OEM_COMMA) c = ',';
    else if (vk == VK_OEM_MINUS) c = '-';
    if (c && s.size() < 120) s += c;
}
void button(const Box& b, const std::string& s, bool on, float mx, float my, float size = .0185f) {
    listRow(b, on, mx, my);
    textMid(s, b.x + b.w / 2, b, std::min(size, kText1), kText, 1, b.w - .006f);
}
float lines(const std::string& s, float y, uint32_t c = kDim) {
    for (const std::string& w : wrapped(s, .0175f, W)) text(w, L, y, .0175f, c, 0, 1.f), y += .023f;
    return y;
}
void drawMine(float mx, float my, ULONGLONG t) {
    if (!g_readAt || t - g_readAt > 2000) read();
    if (size_t(g_from) >= g_marks.size()) g_from = 0;
    if (g_marks.empty()) return void(lines("Nothing marked yet. What you mark on Report A Bug, and your ideas, show up here until you throw them away.", kTop + .008f));
    text(std::to_string(g_marks.size()) + (g_marks.size() == 1 ? " mark or idea on this PC" : " marks and ideas on this PC, the newest first"), L, kTop + .006f, .0175f, kDim, 0, W - .16f);
    if (g_marks.size() > size_t(kOnPage)) button(turnBox(0), "Newer", false, mx, my, .0165f), button(turnBox(1), "Older", false, mx, my, .0165f);
    for (int i = 0; i < kOnPage && size_t(g_from + i) < g_marks.size(); ++i) {
        const Mark& m = g_marks[size_t(g_from + i)];
        const Box b = rowBox(i), a = awayBox(i);
        rect(b, kTile);
        const std::string kind = cut(m.line, "kind: ", ","), note = cut(m.line, ", note: ", "");
        const bool idea = m.line.compare(20, 5, "idea,") == 0;
        const std::string more = idea ? cut(m.line, " of 5 stars", "").empty() ? "" : "  " + m.line.substr(m.line.find(" of 5 stars") - 1, 1) + " of 5 stars" : "";
        text(m.stamp.substr(5, 11) + "   " + (idea ? "Idea: " : "Bug: ") + (kind.empty() ? "a moment" : kind) + more, b.x + .008f, b.y + .005f, .0175f, kText, 0, b.w - .19f);
        text(note.empty() ? "no words with it" : note, b.x + .008f, b.y + .026f, .0155f, kDim, 0, b.w - .08f);
        text(m.sent ? "sent" : m.old || g_from + i >= kGoesAlong ? "too old, not sent" : "goes along with your next report", a.x - .008f, b.y + .005f, .0155f, m.sent ? kYes : kDim, 2, .17f);
        button(a, g_sureOf == m.line && t < g_sureUntil ? "Sure?" : "Delete", false, mx, my, .0165f);
    }
}
void draw(float mx, float my, ULONGLONG t) {
    const int p = page();
    if (p == MINE) return drawMine(mx, my, t);
    if (p == WHAT) {
        float y = lines("Nothing is sent from inside the game, and nothing by itself. After the game, press Report a bug in the Rykers Mod app. It shows you the whole text first, and you post it yourself on GitHub.", kTop + .008f, kText) + .006f;
        y = lines("Reports are public: everyone can read them.", y, kText) + .012f;
        y = lines("What is in a report:", y, kText);
        for (const char* s : {"- what you marked and wrote here in the last 7 days", "- the versions of the mod, of what runs it and of Windows, and which addons are on", "- your graphics card with its driver, and how much memory your PC has",
                              "- the mod's last errors, and the last line of a crash"}) y = lines(s, y);
        y = lines("What is never in it:", y + .012f, kText);
        for (const char* s : {"- your saves", "- keys, passwords and codes", "- your name, your PC's name, folders, email and internet addresses", "- the whole log, unless you ask for it and attach it yourself"}) y = lines(s, y);
        lines("Please don't write names or codes in your words. If you do, the ones the mod knows are taken out, and you still see the text before you post it.", y + .012f);
        return;
    }
    const bool bug = p == BUG;
    lines(bug ? "Something wrong? Mark the moment. The kind and the words are up to you." : "An idea, or how it was for you? It goes along with your next report.", kTop + .004f, kText);
    text(bug ? "What kind of bug?" : "What is it?", L, kTop + .037f, .0175f, kDim, 0, W);
    for (int i = 0; i < (bug ? kBugs : 4); ++i) button(kindBox(i), bug ? kBugKinds[i] : kIdeaKinds[i], g_kind[side()] == i, mx, my);
    if (!bug) {
        text("How was this session? (only if you like)", L, kTop + .112f, .0175f, kDim, 0, W);
        for (int i = 0; i < 5; ++i) button(starBox(i), std::to_string(i + 1), i < g_stars, mx, my);
        text(g_stars ? std::to_string(g_stars) + " of 5 stars" : "5 is the best", L + 5 * W / 8 + .008f, kTop + .144f, .0175f, kDim, 0, W * .35f);
    }
    text("A few words (click, type, then Enter)", L, kTop + .181f, .0175f, kDim, 0, W);
    const Box w = wordsBox();
    rect(w, g_typing ? kOn : w.has(mx, my) ? kHot : kPanel);
    const std::string& s = g_words[side()];
    const size_t most = size_t(std::max(8.f, (w.w - .016f) * g_wide / (.0175f * .52f))) - 1;
    const bool hint = s.empty() && !g_typing;
    text(hint ? bug ? "What went wrong?" : "What's on your mind?" : (s.size() > most ? s.substr(s.size() - most) : s) + (g_typing && t / 500 % 2 ? "|" : ""), w.x + .008f, w.y + .012f, .0175f, hint ? onHot(kDim, w.has(mx, my)) : kText, 0, 1.f);
    menu::button(doBox(), bug ? "Mark This Moment" : "Keep This Idea", mx, my, MAIN);
    if (!bug) return;
    text("A key that marks a moment while you play, also in story mode:", L, kTop + .347f, .0175f, kDim, 0, W);
    for (int i = 0; i < 4; ++i) button(keyBox_(i), kBugKeyNames[i], g_bugKey == i, mx, my);
    lines(BUG_AFTER ". " + std::string(kPublic ? "It shows you everything, and you post it yourself." : "It shows you everything before it sends."), kTop + .424f);
}
}  // namespace feedback
bool feedbackClick(float x, float y) { return g_tab == FEEDBACK && feedback::click(x, y); }
void feedbackTyped(int vk) { feedback::typed(vk); }
void drawFeedback(float mx, float my, ULONGLONG t) { feedback::draw(mx, my, t); }
