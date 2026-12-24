// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The map manager: which maps the player could have, and which ones they want. Included by maps.h, inside its namespace, before the tab is filled.
//
// automount.py (mapman.py; mounter\MAPMAN.md) writes catalog.txt: every map of the player's own games, made or not, with the size on disk. The tab shows
// them all: the ones that aren't made yet greyed out with a button Get, the ones that are there with a small x in the corner that takes them away again
// (asked once; only the converted files go, and the place of the map is remembered). Here only: read that file, draw the buttons, and leave a request file
// for the mounter. Nothing here converts or deletes anything, and nothing waits. No catalogue: the tab is as it was, only maps.txt.
bool hereIs(const Map& m);
bool busy();
namespace pick {
enum St { READY, GET, FAILED_, WAITING, MAKING, REMOVING };
enum What { NONE, W_GET, W_FIRST, W_CANCEL, W_REMOVE, W_YES, W_NO, S_ALL, S_YES, S_NO, S_STOP };  // the buttons on a tile, and in the strip under them (S_)
constexpr uint64_t kRow = kKey + 0x10000;  // a tile's key: this + the row in the catalogue (a map that isn't in maps.txt)
constexpr size_t kMostRows = 4000;
constexpr float kStrip = .036f;
struct Row { std::string id, name, state, pic, note, title, chap, key; float src = 0, disk = 0; };  // MB
struct Cat { std::vector<Row> rows; float total = 0; uint64_t stamp = 0; std::unordered_map<std::string, size_t> at; } g;  // at: by name
struct Ask { char what = 0; std::wstring file; ULONGLONG t = 0; };  // 'g' get, 'f' get it first, 'r' remove, 'c' cancel: shown at once, until the mounter's own words say so
std::unordered_map<std::string, Ask> g_asks;                  // by id
std::unordered_map<std::string, std::string> g_wanted;        // id -> name: said when it is there
std::string g_sure;                                           // the id whose x was clicked: it asks
bool g_sureAll = false;
unsigned g_files = 0;
ULONGLONG g_tidyAt = 0;
struct Size { int w = 0, h = 0; };
std::unordered_map<std::string, Size> g_sizes;  // of the catalogue's pictures

bool there() { return !g.rows.empty(); }
bool idOk(const std::string& s) {
    const size_t c = s.find(':');
    return c != std::string::npos && c > 0 && c <= 24 && word(s.substr(0, c), false) && word(s.substr(c + 1));
}
std::wstring path() { return mounter::stateDir() + L"\\catalog.txt"; }
std::string flat(std::string s) {  // for the search: "gm_test 2" is found by "gm test"
    for (char& c : s) c = c == '_' || c == '-' || c == '.' ? ' ' : char(tolower(uint8_t(c)));
    return s;
}
std::string shorten(const std::string& s, size_t most) { std::string o; for (char c : s) if (c >= 32 && c < 127 && o.size() < most) o += c; return o; }
bool read() {  // true: it changed
    const uint64_t stamp = hl2core::stampOf(path());
    if (stamp == g.stamp) return false;
    Cat n;
    n.stamp = stamp;
    std::string text;
    games::g_maps = games::Look{};
    if (stamp && hl2core::readSmall(path(), &text, 1 << 22) && !text.compare(0, 16, "RYKERS CATALOG 1")) {
        std::string chap, key;
        int bad = 0;
        games::g_maps = games::read(text);  // the lines about the games themselves (gamelist.h)
        for (const std::string& raw : split(text, '\n')) {
            const std::string l = mounter::trimmed(raw);
            if (!l.compare(0, 6, "total ")) n.total = std::max(0.f, float(atof(l.c_str() + 6)));
            if (!l.compare(0, 8, "chapter ")) {
                const size_t q = l.find(' ', 8);
                key = l.substr(8, q == std::string::npos ? q : q - 8);
                const std::string title = q == std::string::npos ? "" : l.substr(q + 1);
                chap = word(key, false) && plain(title) ? isdigit(uint8_t(key[0])) ? key + " " + title : title : "";  // as maps.txt's
            }
            if (l.compare(0, 4, "map ")) continue;
            const std::vector<std::string> f = split(l.substr(4), '|');
            Row r;
            if (f.size() != 8 || chap.empty() || !idOk(f[0]) || !word(f[1]) || n.at.count(f[1]) || n.rows.size() >= kMostRows) { ++bad; continue; }
            r.id = f[0], r.name = f[1], r.state = f[2], r.src = float(atof(f[3].c_str())), r.disk = float(atof(f[4].c_str()));
            r.pic = fileOk(f[5], ".png") ? f[5] : "", r.note = shorten(f[6], 90), r.title = shorten(f[7], 60), r.chap = chap, r.key = key;
            if (!(r.src >= 0 && r.src < 1e6f)) r.src = 0;
            if (!(r.disk >= 0 && r.disk < 1e7f)) r.disk = 0;
            n.at[r.name] = n.rows.size();
            n.rows.push_back(std::move(r));
        }
        logf("maps: the catalogue: %zu maps can be here%s", n.rows.size(), bad ? (", " + std::to_string(bad) + " lines left out").c_str() : "");
    }
    g = std::move(n);
    return true;
}
const Row* rowOf(const std::string& name) { const auto it = g.at.find(name); return it == g.at.end() ? nullptr : &g.rows[it->second]; }
const Row* rowOf(const Item& i) {
    if (i.key >= kRow && i.key < kRow + g.rows.size()) return &g.rows[size_t(i.key - kRow)];
    return i.key >= kKey && i.key < kKey + g_list.maps.size() ? rowOf(g_list.maps[size_t(i.key - kKey)].name) : nullptr;
}
bool listed(const Row& r) { return r.state != "again" && indexOf(g_list.maps, r.name) >= 0; }  // again: it is in maps.txt, but its files are gone
int place(const std::string& id) {  // in the mounter's queue; -1: not
    const std::vector<std::string>& q = mounter::g_status.queue;
    const auto it = std::find(q.begin(), q.end(), id);
    return it == q.end() ? -1 : int(it - q.begin());
}
St of(const Row& r) {
    const auto a = g_asks.find(r.id);
    const char what = a == g_asks.end() ? 0 : a->second.what;
    if (what == 'r') return REMOVING;
    if (what != 'c' && mounter::g_status.id == r.id) return MAKING;
    if (what == 'g' || what == 'f' || (what != 'c' && place(r.id) >= 0)) return WAITING;
    if (listed(r)) return READY;
    return r.state == "failed" ? FAILED_ : GET;
}
// The requests. One small file each (queue\<ms>_<pid>_<n>.req), written beside and then renamed, so the mounter never reads half of one.
bool send(const char* what, const std::vector<std::string>& ids, ULONGLONG t) {
    const std::wstring dir = mounter::stateDir() + L"\\queue";
    CreateDirectoryW(mounter::stateDir().c_str(), nullptr), CreateDirectoryW(dir.c_str(), nullptr);
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const unsigned long long ms = ((ULONGLONG(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) - 116444736000000000ull) / 10000;
    wchar_t b[80];
    swprintf_s(b, L"\\%015llu_%lu_%u", ms, GetCurrentProcessId(), ++g_files);
    const std::wstring tmp = dir + b + L".tmp", to = dir + b + L".req";
    FILE* f = nullptr;
    bool ok = !_wfopen_s(&f, tmp.c_str(), L"wb") && f;
    if (ok) {
        ok = fputs("RYKERS QUEUE 1\n", f) >= 0;
        for (const std::string& i : ids) ok = fprintf(f, "%s %s\n", what, i.c_str()) > 0 && ok;
        ok = !fclose(f) && ok;
        ok = ok && MoveFileExW(tmp.c_str(), to.c_str(), 0);
        if (!ok) DeleteFileW(tmp.c_str());
    }
    if (!ok) return logf("maps: the request couldn't be written in %s", hl2core::narrow(dir).c_str()), notify("That couldn't be saved. Is the disk full?"), false;
    for (const std::string& i : ids) g_asks[i] = {what[0], to, t};
    mounter::g_pokeAt = 0;
    mounter::poke(t);
    return true;
}
void get(const std::vector<const Row*>& rows) {
    if (const char* why = mounter::cant()) return notify(why);
    std::vector<std::string> ids;
    std::string name;
    for (const Row* r : rows) {
        const St s = of(*r);
        if (s != GET && s != FAILED_ && !(s == READY && r->state == "newer")) continue;
        ids.push_back(r->id), g_wanted[r->id] = name = r->name;
    }
    if (ids.empty() || !send("get", ids, GetTickCount64())) return;
    notify(ids.size() == 1 ? ("Getting " + name + ". You can close the menu and play on").c_str() : ("Getting " + std::to_string(ids.size()) + " maps, one after the other. You can close the menu and play on").c_str());
}
bool canFirst(const Row& r) { const auto a = g_asks.find(r.id); return of(r) == WAITING && place(r.id) != 0 && (a == g_asks.end() || a->second.what != 'f'); }
void first(const Row& r) {  // to the front of the queue; the one that is being made is finished first
    if (const char* why = mounter::cant()) return notify(why);
    g_wanted[r.id] = r.name;
    if (send("first", {r.id}, GetTickCount64())) notify((r.name + " is next").c_str());
}
void cancel(const Row* r) {  // null: all
    if (r) { g_wanted.erase(r->id); send("cancel", {r->id}, GetTickCount64()); return; }
    const ULONGLONG t = GetTickCount64();
    if (!send("cancel", {"*"}, t)) return;
    const Ask a = g_asks["*"];
    g_asks.erase("*"), g_wanted.clear();
    for (const Row& x : g.rows)
        if (const St s = of(x); s == WAITING || s == MAKING) g_asks[x.id] = {'c', a.file, t};
}
void remove(const Row& r) {
    if (const char* why = mounter::cant()) return notify(why);
    const int i = indexOf(g_list.maps, r.name);
    if (i >= 0 && (hereIs(g_list.maps[size_t(i)]) || (busy() && g_trip.to.name == r.name))) return notify("You're on that map: leave it first");
    send("remove", {r.id}, GetTickCount64());
}
void tick(ULONGLONG t) {  // what was clicked and is done, or never came; and a request nobody took yet
    if (t < g_tidyAt) return;
    g_tidyAt = t + 1000;
    if (!g_asks.empty()) mounter::look(t);
    bool waits = false;
    for (auto it = g_asks.begin(); it != g_asks.end();) {
        const Ask& a = it->second;
        const bool file_ = mounter::isFile(a.file), held = mounter::g_status.id == it->first || place(it->first) >= 0;
        const Row* r = nullptr;
        for (const Row& x : g.rows) if (x.id == it->first) { r = &x; break; }
        bool over = !r;
        if (a.what == 'g') over = over || held || (listed(*r) && r->state != "newer");
        if (a.what == 'f') over = over || mounter::g_status.id == it->first || place(it->first) == 0 || (listed(*r) && r->state != "newer");
        if (a.what == 'r') over = over || indexOf(g_list.maps, r->name) < 0;
        if (a.what == 'c') over = over || (!file_ && !held);
        if (!file_ && !mounter::g_status.busy && !mounter::running() && t - a.t > 20000) over = true;  // it was taken, and nothing came of it: the catalogue says why
        waits |= file_;
        it = over && !(a.what != 'c' && file_ && r) ? g_asks.erase(it) : std::next(it);
    }
    if (waits) mounter::poke(t);
}
void arrived() {  // the lists were read again: say what is new there, once
    std::vector<std::string> v;
    for (auto it = g_wanted.begin(); it != g_wanted.end();) {
        const Row* r = rowOf(it->second);
        const bool in = r ? listed(*r) && r->state != "newer" : indexOf(g_list.maps, it->second) >= 0;
        if (in) v.push_back(it->second);
        it = in ? g_wanted.erase(it) : std::next(it);
    }
    if (v.size() == 1) notify((v[0] + " is ready: Q > Maps").c_str());
    else if (v.size() > 1) notify((std::to_string(v.size()) + " maps are ready: Q > Maps").c_str());
}
void fill(Tab& t) {  // the catalogue's order; a map of maps.txt it doesn't know (yet) at the end of its chapter
    std::unordered_map<std::string, size_t> in;
    for (size_t i = 0; i < g_list.maps.size(); ++i) in[g_list.maps[i].name] = i;
    auto add = [&](const std::string& chapKey, const std::string& chap, const std::string& name, uint64_t key, const std::string& title) {
        side::add(chapKey, chap, name, key);
        t.items.back().low = flat(name + " " + title);
    };
    for (size_t k = 0; k < g.rows.size(); ++k) {
        const Row& r = g.rows[k];
        const auto i = in.find(r.name);
        if (i == in.end()) { add(r.key, r.chap, r.name, kRow + k, r.title); continue; }
        add(g_list.keys[g_list.maps[i->second].chap], g_list.chapters[g_list.maps[i->second].chap], r.name, listed(r) ? kKey + i->second : kRow + k, r.title);
        in.erase(i);
    }
    for (size_t i = 0; i < g_list.maps.size(); ++i)
        if (in.count(g_list.maps[i].name)) add(g_list.keys[g_list.maps[i].chap], g_list.chapters[g_list.maps[i].chap], g_list.maps[i].name, kKey + i, "");
}

// ---- On a tile ----
struct Btn { Box b; int what; std::string label; };
constexpr float kBtn = .03f;
Box picBox(const Box& b) { return {b.x + .004f, b.y + .005f, b.w - .008f, b.h - .056f}; }
std::vector<Btn> buttons(const Item& i, const Box& b) {
    std::vector<Btn> v;
    const Row* const r = rowOf(i);
    if (!r) return v;
    const Box p = picBox(b);
    const float mid = p.x + p.w / 2, y = p.y + p.h / 2 - kBtn / 2, w = std::min(p.w, .15f / g_wide);
    switch (of(*r)) {
        case GET: v.push_back({{mid - w / 2, y, w, kBtn}, W_GET, "Get"}); break;
        case FAILED_: v.push_back({{mid - w / 2, y, w, kBtn}, W_GET, "Try Again"}); break;
        case WAITING:
            if (canFirst(*r)) {  // both beside each other, within the picture
                const float half = std::min(w, p.w / 2 - .003f), at = p.y + p.h - kBtn - .016f;
                v.push_back({{mid - half - .001f, at, half, kBtn}, W_FIRST, "Do This Next"});
                v.push_back({{mid + .001f, at, half, kBtn}, W_CANCEL, "Cancel"});
                break;
            }
            [[fallthrough]];
        case MAKING: v.push_back({{mid - w / 2, p.y + p.h - kBtn - .016f, w, kBtn}, W_CANCEL, "Cancel"}); break;
        case REMOVING: break;
        case READY: {
            if (g_sure == r->id) {
                const float half = std::min(w, p.w / 2 - .003f);  // both within the picture
                v.push_back({{mid - half - .001f, p.y + p.h - kBtn - .008f, half, kBtn}, W_YES, "Remove"});
                v.push_back({{mid + .001f, p.y + p.h - kBtn - .008f, half, kBtn}, W_NO, "Keep"});
                break;
            }
            const float h = .026f, bw = h / g_wide;
            v.push_back({{b.x + b.w - bw - .002f, b.y + .003f, bw, h}, W_REMOVE, "x"});
            if (r->state == "newer") v.push_back({{mid - w / 2, p.y + p.h - kBtn - .004f, w, kBtn}, W_GET, "Update"});
        }
    }
    return v;
}
void drawButtons(const std::vector<Btn>& v, float mx, float my) {  // Download is the one to press, but only while the mouse is on it: a page of bright buttons would shout
    for (const Btn& b : v) {
        const bool quiet = b.what == W_REMOVE || b.what == W_CANCEL || b.what == W_NO || b.what == S_NO || b.what == S_STOP, hot = b.b.has(mx, my);
        rect(b.b, quiet ? hot ? kHot : kPanel : hot ? kSand : kOn);
        textMid(b.label, b.b.x + b.b.w / 2, b.b, fitting(b.label, kText1, b.b.w - .004f, .0125f), hot && !quiet ? kInk : kText, 1, b.b.w + .02f);
    }
}
std::string mb(float v) {
    char s[40];
    snprintf(s, sizeof s, v >= 1000 ? "%.1f GB" : v >= 10 || v <= 0 ? "%.0f MB" : "%.1f MB", v >= 1000 ? v / 1000 : v);
    return s;
}
int picOf(const std::string& rel, Size* s) {  // -1: none, or not yet
    if (rel.empty()) return -1;
    const std::wstring p = pathOf(rel);
    auto z = g_sizes.find(rel);
    if (z == g_sizes.end()) {
        if (g_fresh <= 0) return -1;
        Size n;
        if (!pngSize(p, &n.w, &n.h)) n = Size{};
        z = g_sizes.emplace(rel, n).first;
    }
    *s = z->second;
    const auto it = g_pics.find(p);
    if (it != g_pics.end()) return it->second;
    if (!s->w || g_fresh <= 0 || g_pics.size() >= kMostPics) return -1;
    --g_fresh;
    return g_pics[p] = createTexture(hl2core::narrow(p).c_str());
}
void drawRow(const Row& r, const Box& b, bool hot) {  // a map that isn't here yet: its own picture, faint
    const Box p = picBox(b);
    const St s = of(r);
    Size z;
    const int t = picOf(r.pic, &z);
    if (t >= 0 && z.w) {
        float w = p.h * z.w / z.h / g_wide, h = p.h;
        if (w > p.w) w = p.w, h = p.w * g_wide * z.h / z.w;
        drawImage(t, p.x + (p.w - w) / 2, p.y + (p.h - h) / 2, w, h, s == MAKING || s == WAITING ? .5f : .35f);
    } else drawRect(p.x, p.y, p.w, p.h, kPanel);
    text(r.name, b.x + b.w / 2, b.y + b.h - .048f, .017f, onHot(kDim, hot), 1, b.w - .006f);
    std::string say = !r.note.empty() && s != MAKING && s != WAITING ? r.note : !r.title.empty() ? r.title : r.src > 0 ? "Its file is " + mb(r.src) : "";
    text(say, b.x + b.w / 2, b.y + b.h - .026f, .0145f, onHot(s == FAILED_ ? kNo : kDim, hot), 1, b.w - .006f);
}
void drawState(const Row& r, const Box& b) {  // waiting, being made, being removed, the question: over the picture
    const Box p = picBox(b);
    const St s = of(r);
    if (s == WAITING || s == MAKING) {
        const mounter::Status& m = mounter::g_status;
        const int before = place(r.id);
        char c[60];
        if (s == MAKING) snprintf(c, sizeof c, "Making it: %d%%", m.pct);
        else if (const auto a = g_asks.find(r.id); before == 0 || (a != g_asks.end() && a->second.what == 'f')) snprintf(c, sizeof c, "Next");
        else if (before < 0) snprintf(c, sizeof c, "Waiting");
        else snprintf(c, sizeof c, "Waiting, %d before it", before + int(!m.id.empty()));
        drawRect(p.x, p.y + p.h * .5f - .034f, p.w, .03f, kBack);
        text(c, p.x + p.w / 2, p.y + p.h * .5f - .029f, .018f, kText, 1, p.w);
        if (s == MAKING) drawRect(p.x, p.y + p.h - .007f, p.w, .007f, kPanel), drawRect(p.x, p.y + p.h - .007f, p.w * std::max(2, m.pct) / 100.f, .007f, kSand);
    }
    if (s == REMOVING) drawRect(p.x, p.y, p.w, p.h, (kBack & 0xFFFFFF00u) | 0xC0), text("Removing it...", p.x + p.w / 2, p.y + p.h / 2 - .01f, .018f, kText, 1, p.w);
    if (s == READY && g_sure == r.id) {
        drawRect(p.x, p.y, p.w, p.h, (kBack & 0xFFFFFF00u) | 0xE0);
        text("Remove this map?", p.x + p.w / 2, p.y + .012f, .018f, kText, 1, p.w);
        text(r.disk > 0 ? "Frees " + mb(r.disk) : "Its files go", p.x + p.w / 2, p.y + .036f, .016f, kDim, 1, p.w);
        text("You can get it again", p.x + p.w / 2, p.y + .056f, .016f, kDim, 1, p.w);
    }
}

// ---- The strip under the tiles: what the mounter does, how much is here, and the chapter's button ----
std::vector<const Row*> toGet() {  // of the chapter or the game that is open
    std::vector<const Row*> v;
    const Tab& t = g_tabs[MAPS];
    if (!g_cat[MAPS] || !g_search.empty()) return v;
    for (const Item& i : t.items)
        if (side::open(i))
            if (const Row* r = rowOf(i); r && of(*r) == GET) v.push_back(r);
    return v;
}
int waiting() { int n = 0; for (const Row& r : g.rows) { const St s = of(r); n += s == WAITING || s == MAKING; } return n; }
std::vector<Btn> stripButtons() {
    std::vector<Btn> v;
    const float y = kBottom - kStrip + .005f, h = kStrip - .008f;
    float x = X1 - .016f;
    auto add = [&](int what, const std::string& l) {
        const float w = (l.size() * .0175f * .5f + .02f) / g_wide;
        x -= w, v.push_back({{x, y, w, h}, what, l}), x -= .004f;
    };
    const size_t n = toGet().size();
    if (!n) g_sureAll = false;
    if (g_sureAll) return add(S_NO, "No"), add(S_YES, "Yes, Get Them"), v;
    if (n) add(S_ALL, (side::whole() ? "Get All Of These (" : "Get All In This Chapter (") + std::to_string(n) + ")");
    if (const int w = waiting(); w > 1) add(S_STOP, "Cancel All (" + std::to_string(w) + ")");
    return v;
}
float ratio() {  // MB on disk for each MB of a map's own file, of the maps that are here (2 when there is none yet)
    float a = 0, b = 0;
    for (const Row& r : g.rows) if (r.disk > 0 && r.src > 0) a += r.disk, b += r.src;
    return b > 0 ? std::max(.2f, std::min(20.f, a / b)) : 2.f;
}
double freeGb() {  // of the disk with the mesh folder, asked now and then
    static ULONGLONG at = 0;
    static double gb = 0;
    if (const ULONGLONG t = GetTickCount64(); !at || t - at > 5000) {
        ULARGE_INTEGER f = {};
        at = t, gb = GetDiskFreeSpaceExW(g_list.dir.c_str(), &f, nullptr, nullptr) ? f.QuadPart / 1e9 : 0;
    }
    return gb;
}
void drawStrip(float mx, float my, float x0) {
    const std::vector<Btn> v = stripButtons();
    drawButtons(v, mx, my);
    const float room = (v.empty() ? X1 - .016f : v.back().b.x) - x0 - .008f, y = kBottom - kStrip + .011f;
    char s[220];
    if (g_sureAll) {
        float src = 0;
        const std::vector<const Row*> n = toGet();
        for (const Row* r : n) src += r->src;
        snprintf(s, sizeof s, "Get %zu maps? About %s on the disk; %.0f GB are free", n.size(), mb(src * ratio()).c_str(), freeGb());
    } else if (!g_list.problem.empty()) snprintf(s, sizeof s, "%s", cantRead());  // never over the tiles
    else if (!mounter::g_line.empty()) snprintf(s, sizeof s, "%s", mounter::g_line.c_str());
    else {
        int in = 0, all = 0;
        float disk = 0;
        const bool every = !g_cat[MAPS] || side::nothingYet() >= 0;
        for (const Item& i : g_tabs[MAPS].items)
            if (every || side::open(i)) {
                const Row* const r = rowOf(i);
                ++all;
                if (i.key < kRow) ++in, disk += r ? r->disk : 0;
            }
        if (every && !in && !waiting()) snprintf(s, sizeof s, "No maps yet: click one of the %d and it is made for you. %.0f GB are free", all, freeGb());
        else if (every) snprintf(s, sizeof s, "%d of %d maps are here: %s. %.0f GB are free", in, all, mb(disk).c_str(), freeGb());
        else snprintf(s, sizeof s, "%d of %d of %s are here: %s. All maps: %s", in, all, side::whole() ? "these" : "this chapter", mb(disk).c_str(), mb(g.total).c_str());
    }
    text(s, x0, y, .0165f, g_sureAll || !g_list.problem.empty() ? kText : kDim, 0, room);
}
bool stripClick(float x, float y) {
    for (const Btn& b : stripButtons()) {
        if (!b.b.has(x, y)) continue;
        if (b.what == S_ALL) g_sureAll = true;
        if (b.what == S_NO) g_sureAll = false;
        if (b.what == S_YES) get(toGet()), g_sureAll = false;
        if (b.what == S_STOP) cancel(nullptr);
        return true;
    }
    return false;
}
bool tileClick(const Item& i, const Box& b, float x, float y) {
    const Row* const r = rowOf(i);
    if (!r) return false;
    for (const Btn& k : buttons(i, b)) {
        if (!k.b.has(x, y)) continue;
        g_sure.clear();
        if (k.what == W_GET) get({r});
        if (k.what == W_FIRST) first(*r);
        if (k.what == W_CANCEL) cancel(r);
        if (k.what == W_REMOVE) g_sure = r->id;
        if (k.what == W_YES) remove(*r);
        return true;
    }
    const St s = of(*r);
    if (g_sure == r->id) return g_sure.clear(), true;  // beside the question: no
    if (s == GET || s == FAILED_) return get({r}), true;  // anywhere on a grey one
    return s != READY;  // one that waits or goes has no page to open
}
}  // namespace pick
