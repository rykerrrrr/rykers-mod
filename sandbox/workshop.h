// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The Workshop tab: find addons, subscribe to them, load and unload them. Included by menu.h after panel.h, inside its namespace.
// The plan is menu-games-SPEC.md ("Workshop tab in the Q menu") and ADDON-API.md section 17; how to try it is in WORKSHOP-TAB.md.
//
// The game itself never goes online for this, and never signs in to anything. It only reads and writes small files in mods\Rykers\workshop\:
//   catalogue.json  the Workshop list, written by the helper (workshop-sync.ps1, outside the game) once the owner's signature fit
//   status.txt      the helper's progress. It writes it every 2 seconds while it runs, so an old one means it isn't running
//   installed.txt   what the helper put into the addons folder: id, version, fingerprint, and whether it has scripts
//   kept.txt        an addon was updated or taken out, and files of the player's own were in it: the helper put them into another folder. Or it couldn't be taken out. Told once, then the note goes
//   pics\<id>.png   pictures the helper fetched for the list
//   (installed.txt is a copy: the one that counts is %LOCALAPPDATA%\RykersMod\workshop-installed.txt, beside the addons, so it outlives a new mods folder)
//   wanted.txt      written here: what the player subscribed to, each with the version they said yes to, so nothing is ever updated silently
//   loaded.txt      written here: "on <id> <version>" for a Workshop addon the player loaded, "off <id>" for any addon they unloaded
// All of it is read as if a stranger wrote it: sizes, ids, numbers, plain characters only. A Workshop addon loads only after Load now; one with
// scripts only after a second yes. addons.h asks mayLoad() for every addon folder. The tab is always there and says why when nothing can be downloaded.
// "official" (by the maker of Rykers Mod) and "soon" (not out yet) come from the signed list only: the helper takes them over after it checked the
// signature. What an addon folder says about itself is never asked, so one put in by hand never wears the badge.
namespace workshop {
constexpr size_t kListBytes = 1024 * 1024, kSmallBytes = 64 * 1024, kMostEntries = 2000, kMostPics = 64, kMostWanted = 200;
constexpr ULONGLONG kQuiet = 10;  // seconds: status.txt older than that, and the helper isn't running
struct Comment { std::string who, date, text; };
struct Entry {
    std::string id, title, author, type, summary, version, created, updated, works, needs, licence, sha;
    std::vector<std::string> about;  // the description, a paragraph a line
    std::vector<Comment> comments;   // the newest first, read only
    long long size = 0, stars = 0, up = 0, down = 0, api = 0;
    bool spoilers = false, pic = false, rated = false, official = false, soon = false;
};
std::vector<Entry> g_list;
bool g_listOk = false;
std::string g_listWhy = "There is no Workshop list yet.";
uint64_t g_listStamp = 1, g_haveStamp = 1, g_choiceStamp = 1;
struct Off { std::string sha, why; };  // sha empty: every version
std::map<std::string, std::vector<Off>> g_revoked;  // what the owner took off the Workshop, from the signed list
struct Have { std::string version, sha; bool code = false; };
std::map<std::string, Have> g_have;  // installed.txt
enum Got { NONE, HELD, BAD, GOOD };  // a small file: not there, busy just now, damaged, read. Only NONE means that nothing is written down
Got g_haveGot = NONE;
bool g_wantedOk = false, g_recheck = false;  // g_recheck: a note changed, so perhaps another addon may load, or not any more
struct Now { std::string state, text; int pct = -1; };
std::map<std::string, Now> g_now;  // status.txt
std::string g_helperIs, g_helperSays;  // the helper's word about the list: "ok", "old", "failed", "off" or "none", and the rest of the line
std::map<std::string, std::string> g_wanted, g_on;  // wanted.txt, and the "on" lines of loaded.txt
std::unordered_set<std::string> g_off;
bool g_helper = false;
ULONGLONG g_lookedAt = 0, g_readAt = 0;
int g_cat = 0, g_scroll = 0;
std::string g_page, g_confirm, g_searchWas;  // the addon open, and the one with scripts that waits for a yes
std::map<std::string, int> g_pics;

// ---- Files ------------------------------------------------------------------------------------------------------------------
std::wstring path(const wchar_t* name) { return modsDir() + L"Rykers\\workshop\\" + name; }
std::wstring ownFile(const wchar_t* name) {  // beside the addons folder
    std::wstring r = addons::root();
    if (r.empty()) return r;
    r.pop_back();
    return r.substr(0, r.find_last_of(L'\\') + 1) + name;
}
uint64_t stampOf(const std::wstring& p, ULONGLONG* age = nullptr) {  // 0: not there. Size and time, nothing is opened
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    const uint64_t w = uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
    if (age) {
        FILETIME n;
        GetSystemTimeAsFileTime(&n);
        const uint64_t now = uint64_t(n.dwHighDateTime) << 32 | n.dwLowDateTime;
        *age = now >= w ? (now - w) / 10000000 : (w - now) / 10000000 < 60 ? 0 : ~0ull;  // a clock a little ahead counts as now
    }
    return (w ^ (uint64_t(d.nFileSizeLow) << 20) ^ d.nFileSizeHigh) | 1;
}
bool readAll(const std::wstring& p, size_t most, std::string* out) {
    out->clear();
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), L"rb") || !f) return false;
    char b[8192];
    size_t n;
    bool ok = true;
    while ((n = fread(b, 1, sizeof b, f)) > 0)
        if (out->size() + n > most) { ok = false; break; } else out->append(b, n);
    fclose(f);
    return ok;
}
bool writeAll(const wchar_t* name, const std::string& text) {  // whole or not at all: the helper may read it at any moment
    CreateDirectoryW((modsDir() + L"Rykers\\workshop").c_str(), nullptr);
    const std::wstring to = path(name), part = to + L".part";
    FILE* f = nullptr;
    if (_wfopen_s(&f, part.c_str(), L"wb") || !f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = !fclose(f) && ok;
    for (int i = 0; ok && i < 4 && !MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); ++i) ok = i < 3, Sleep(15);  // the helper reads it just now
    if (!ok) {
        DeleteFileW(part.c_str());
        logf("workshop: couldn't write %ls", name);
        return false;
    }
    return true;
}
using Lines = std::vector<std::vector<std::string>>;
Got linesOf(const std::wstring& p, const char* head, Lines* v) {  // the lines after the head line, in words
    v->clear();
    std::string t;
    for (int i = 0; !readAll(p, kSmallBytes, &t); ++i) {
        if (!stampOf(p)) return NONE;
        if (!t.empty()) return BAD;  // too big
        if (i == 3) return HELD;
        Sleep(10);
    }
    bool first = true;
    for (std::string l : split(t, '\n')) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (first) { if (l != head) return BAD; first = false; continue; }
        if (l.empty() || l[0] == '#' || l.size() > 400) continue;
        std::vector<std::string> w;
        for (const std::string& x : split(l, ' ')) if (!x.empty()) w.push_back(x);
        if (!w.empty()) v->push_back(w);
    }
    return first ? BAD : GOOD;
}
bool versionOk(const std::string& v) {
    const std::vector<std::string> p = split(v, '.');
    int x;
    return v.size() <= 14 && p.size() == 3 && std::all_of(p.begin(), p.end(), [&](const std::string& s) { return addons::numberIn(s, 0, 9999, &x); });
}
std::string plain(const std::string& s, size_t most) {  // safe to draw: printable ASCII without the signs the game takes for codes of its own
    std::string o;
    for (const char c : s) {
        if (o.size() >= most) { o += ".."; break; }
        const bool odd = c < 32 || c > 126 || strchr("~<>%\\{}|^", c);
        if (!(odd && (o.empty() || o.back() == ' '))) o += odd ? ' ' : c;
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

// ---- The list: a small strict JSON reader -------------------------------------------------------------------------------------
// catalogue.json is written by our helper, but read as if anybody wrote it: 1 MiB, 8 levels and 200000 values at most, any doubt and the whole file is refused.
struct J {
    char k = 'z';  // o object, a array, s string, n number, t true, f false, z null
    std::string s;
    std::vector<std::string> keys;
    std::vector<J> vals;
    const J* at(const char* key) const {
        for (size_t i = 0; i < keys.size(); ++i) if (keys[i] == key) return &vals[i];
        return nullptr;
    }
};
struct Parse {
    const char *p, *e;
    int nodes = 0;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    static int hex(char h) { return h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1; }
    bool str(std::string* out) {
        if (p >= e || *p != '"') return false;
        for (++p; p < e;) {
            const uint8_t c = uint8_t(*p++);
            if (c == '"') return true;
            if (c < 0x20 || out->size() > 20000) return false;
            if (c == '\\') {
                if (p >= e) return false;
                const char x = *p++;
                if (x == 'u') {
                    if (e - p < 4) return false;
                    int v = 0;
                    for (int i = 0; i < 4; ++i) { const int h = hex(*p++); if (h < 0) return false; v = v * 16 + h; }
                    *out += v >= 0x20 && v < 0x7F ? char(v) : v == 10 ? '\n' : '?';
                } else if (x == 'n') *out += '\n';
                else if (x == '"' || x == '\\' || x == '/') *out += x;
                else if (x == 'b' || x == 'f' || x == 'r' || x == 't') *out += ' ';
                else return false;
            } else if (c >= 0x80) {  // a letter of another alphabet: one ? for all its bytes
                *out += '?';
                while (p < e && (uint8_t(*p) & 0xC0) == 0x80) ++p;
            } else *out += char(c);
        }
        return false;
    }
    bool word(const char* w, char k, J& v) {
        const size_t n = strlen(w);
        if (size_t(e - p) < n || memcmp(p, w, n)) return false;
        p += n, v.k = k;
        return true;
    }
    bool value(J& v, int depth) {
        if (depth > 8 || ++nodes > 200000) return false;
        ws();
        if (p >= e) return false;
        if (*p == '{' || *p == '[') {
            const bool obj = *p++ == '{';
            v.k = obj ? 'o' : 'a';
            ws();
            if (p < e && *p == (obj ? '}' : ']')) return ++p, true;
            for (;;) {
                if (obj) {
                    std::string key;
                    ws();
                    if (!str(&key)) return false;
                    ws();
                    if (p >= e || *p++ != ':') return false;
                    v.keys.push_back(key);
                }
                v.vals.emplace_back();
                if (!value(v.vals.back(), depth + 1)) return false;
                ws();
                if (p < e && *p == ',') { ++p; continue; }
                return p < e && *p++ == (obj ? '}' : ']');
            }
        }
        if (*p == '"') return v.k = 's', str(&v.s);
        if (word("true", 't', v) || word("false", 'f', v) || word("null", 'z', v)) return true;
        const char* b = p;
        while (p < e && (isdigit(uint8_t(*p)) || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) ++p;
        v.k = 'n', v.s.assign(b, p);
        return p > b && v.s.size() < 24;
    }
};
std::string field(const J& o, const char* k, size_t most) {
    const J* v = o.at(k);
    return v && v->k == 's' ? plain(v->s, most) : std::string();
}
long long number(const J& o, const char* k) {
    const J* v = o.at(k);
    if (!v || v->k != 'n') return 0;
    const long long n = strtoll(v->s.c_str(), nullptr, 10);
    return std::max(0ll, std::min(n, 1000000000000ll));
}
// The description as the site writes it (workshop-site README): **bold**, `code`, ## heading, - list, ||spoiler||. Here: plain text, and a spoiler stays hidden.
std::string unspoiled(std::string l) {
    for (size_t a; (a = l.find("||")) != std::string::npos;) {
        const size_t b = l.find("||", a + 2);
        l = l.substr(0, a) + "(hidden)" + (b == std::string::npos ? "" : l.substr(b + 2));
    }
    return l;
}
std::vector<std::string> paragraphs(const std::string& s) {
    std::vector<std::string> v;
    for (std::string l : split(s, '\n')) {
        l = unspoiled(l);
        std::string o;
        for (size_t i = 0; i < l.size(); ++i) {
            if (l[i] == '`' || (l[i] == '*' && i + 1 < l.size() && l[i + 1] == '*')) { i += l[i] == '*'; continue; }
            o += l[i];
        }
        while (!o.empty() && (o[0] == '#' || o[0] == ' ')) o.erase(0, 1);
        o = plain(o, 400);
        if (!o.empty() && v.size() < 40) v.push_back(o);
    }
    return v;
}
void readList() {
    const uint64_t st = stampOf(path(L"catalogue.json"));
    if (st == g_listStamp) return;
    g_listStamp = st;
    g_recheck = true;
    g_list.clear();
    g_listOk = false;
    if (!st) return void(g_listWhy = "There is no Workshop list yet.");
    std::string t;
    if (!readAll(path(L"catalogue.json"), kListBytes, &t)) return logf("workshop: catalogue.json is bigger than 1 MiB or can't be read"), void(g_listWhy = "The Workshop list can't be read.");
    J root;
    Parse ps{t.data(), t.data() + t.size()};
    const bool ok = ps.value(root, 0) && (ps.ws(), ps.p == ps.e) && root.k == 'o';
    const J* const f = ok ? root.at("format") : nullptr;
    const J* const all = ok ? root.at("addons") : nullptr;
    if (!ok || !all || all->k != 'a') return logf("workshop: catalogue.json isn't a Workshop list"), void(g_listWhy = "The Workshop list can't be read.");
    if (!f || f->k != 'n' || f->s != "1") return logf("workshop: catalogue.json is of another kind"), void(g_listWhy = "The Workshop list is of a newer kind: this needs a newer Rykers Mod.");
    g_revoked.clear();  // only a list that could be read may clear it
    if (const J* off = root.at("revoked"))
        if (off->k == 'a')
            for (const J& o : off->vals) {
                const std::string id = o.k == 'o' ? field(o, "id", 40) : "", why = o.k == 'o' ? field(o, "reason", 140) : "";
                if (addons::idOk(id) && g_revoked.size() < kMostEntries) g_revoked[id].push_back({field(o, "sha256", 64), why.empty() ? "it broke the rules" : why});
            }
    int skipped = 0;
    std::unordered_set<std::string> seen;
    for (const J& o : all->vals) {
        Entry x;
        x.id = o.k == 'o' ? field(o, "id", 40) : "";
        x.title = o.k == 'o' ? field(o, "title", 60) : "";
        x.version = o.k == 'o' ? field(o, "version", 20) : "";
        const J *const of = o.k == 'o' ? o.at("official") : nullptr, *const so = o.k == 'o' ? o.at("soon") : nullptr;
        x.official = of && of->k == 't', x.soon = so && so->k == 't';
        if (x.soon && !x.official) { ++skipped; continue; }  // only official addons are announced
        if (x.soon) x.version.clear();
        if (!addons::idOk(x.id) || x.title.empty() || (!x.soon && !versionOk(x.version)) || seen.count(x.id) || g_list.size() >= kMostEntries) { ++skipped; continue; }
        seen.insert(x.id);
        x.author = field(o, "author", 40);
        x.type = field(o, "type", 16);
        x.summary = field(o, "summary", 140);
        if (!x.soon) x.created = field(o, "created", 10), x.updated = field(o, "updated", 10);  // no date for one that isn't out
        x.works = field(o, "worksWith", 14);
        x.licence = field(o, "license", 32);
        if (x.official) x.sha = field(o, "sha256", 64);
        const J* d = o.at("description");
        if (d && d->k == 's') x.about = paragraphs(d->s.substr(0, 4000));
        if (const J* r = o.at("requires"))
            if (r->k == 'a')
                for (const J& q : r->vals) if (q.k == 's' && addons::idOk(q.s) && x.needs.size() < 200) x.needs += (x.needs.empty() ? "" : ", ") + q.s;
        x.size = number(o, "size"), x.stars = number(o, "stars"), x.api = number(o, "api");
        const J* s = o.at("spoilers");
        x.spoilers = s && s->k == 't';
        const J* p = o.at("picture");
        x.pic = p && p->k == 't';
        if (const J* r = o.at("rating"))
            if (r->k == 'o') x.rated = true, x.up = number(*r, "up"), x.down = number(*r, "down");
        if (const J* c = o.at("comments"))
            if (c->k == 'a')
                for (const J& q : c->vals)
                    if (q.k == 'o' && x.comments.size() < 3) {
                        const J* tx = q.at("text");  // ||spoiler|| hidden before plain() takes the | out
                        Comment m{field(q, "who", 40), field(q, "date", 10), tx && tx->k == 's' ? plain(unspoiled(tx->s.substr(0, 2000)), 280) : ""};
                        if (!m.who.empty() && !m.text.empty()) x.comments.push_back(m);
                    }
        g_list.push_back(std::move(x));
    }
    g_listOk = true;
    logf("workshop: the list has %zu addons%s", g_list.size(), skipped ? (" (" + std::to_string(skipped) + " skipped)").c_str() : "");
}
const Entry* find(const std::string& id) {
    for (const Entry& e : g_list) if (e.id == id) return &e;
    return nullptr;
}

// ---- What the helper did, and what the player chose ---------------------------------------------------------------------------
void readChoices() {  // installed.txt and loaded.txt: cheap when nothing changed
    const std::wstring own = ownFile(L"workshop-installed.txt");
    const uint64_t h = stampOf(own) * 31 + stampOf(path(L"installed.txt")), c = stampOf(path(L"loaded.txt"));
    Lines v;
    if (h != g_haveStamp) {
        const char* const head = "RYKERS WORKSHOP INSTALLED 1";
        g_haveGot = linesOf(own, head, &v);
        if (g_haveGot == NONE || g_haveGot == BAD) {
            const Got copy = linesOf(path(L"installed.txt"), head, &v);
            if (g_haveGot == NONE || copy == GOOD) g_haveGot = copy;
        }
        g_haveStamp = g_haveGot == HELD ? 1 : h;  // busy: read again next time, and what was known before counts until then
        g_recheck = true;
        if (g_haveGot == GOOD || g_haveGot == NONE) {
            g_have.clear();
            for (const auto& w : v)
                if (w.size() >= 4 && addons::idOk(w[0]) && versionOk(w[1]) && (w[3] == "yes" || w[3] == "no") && g_have.size() < 1000) g_have[w[0]] = {w[1], w[2], w[3] == "yes"};
        }
    }
    if (c != g_choiceStamp) {
        const Got got = linesOf(path(L"loaded.txt"), "RYKERS WORKSHOP LOADED 1", &v);
        if (got == HELD) return;
        g_choiceStamp = c;
        g_on.clear(), g_off.clear();
        for (const auto& w : v) {
            if (w.size() >= 3 && w[0] == "on" && addons::idOk(w[1]) && versionOk(w[2]) && g_on.size() < 1000) g_on[w[1]] = w[2];
            if (w.size() >= 2 && w[0] == "off" && addons::idOk(w[1]) && g_off.size() < 1000) g_off.insert(w[1]);
        }
    }
}
void readNow() {
    ULONGLONG age = ~0ull;
    const uint64_t st = stampOf(path(L"status.txt"), &age);
    g_helper = st && age <= kQuiet;
    Lines v;
    if (linesOf(path(L"status.txt"), "RYKERS WORKSHOP STATUS 1", &v) == HELD) return;
    g_now.clear();
    g_helperIs.clear(), g_helperSays.clear();
    for (const auto& w : v) {
        std::string rest;
        for (size_t i = 3; i < w.size(); ++i) rest += (rest.empty() ? "" : " ") + w[i];
        if (w[0] == "list" && w.size() >= 2) g_helperIs = w[1], g_helperSays = plain((w.size() > 2 ? w[2] : "") + (rest.empty() ? "" : " " + rest), 100);
        if (w.size() < 3 || !addons::idOk(w[0]) || g_now.size() >= 1000) continue;
        static const char* const states[] = {"waiting", "downloading", "checking", "installed", "removed", "failed", "update", "gone"};
        if (std::none_of(std::begin(states), std::end(states), [&](const char* s) { return w[1] == s; })) continue;
        int pct = -1;
        addons::numberIn(w[2], 0, 100, &pct);
        g_now[w[0]] = {w[1], plain(rest, 120), pct};
    }
}
void readWanted() {
    Lines v;
    const Got got = linesOf(path(L"wanted.txt"), "RYKERS WORKSHOP WANTED 1", &v);
    g_wantedOk = got == GOOD || (got != HELD && (g_haveGot == GOOD || g_haveGot == NONE));
    if (!g_wantedOk) return;  // never written over with less than what was in it
    g_wanted.clear();
    if (got != GOOD) for (const auto& h : g_have) if (g_wanted.size() < kMostWanted) g_wanted[h.first] = h.second.version;  // a new mods folder, or a damaged file: what is installed is what was wanted
    for (const auto& w : v)
        if (w.size() >= 2 && addons::idOk(w[0]) && versionOk(w[1]) && g_wanted.size() < kMostWanted) g_wanted[w[0]] = w[1];
}
bool saveWanted() {
    std::string t = "RYKERS WORKSHOP WANTED 1\n";
    for (const auto& w : g_wanted) t += w.first + " " + w.second + "\n";
    return writeAll(L"wanted.txt", t);
}
bool saveLoaded() {
    std::string t = "RYKERS WORKSHOP LOADED 1\n";
    for (const auto& w : g_on) t += "on " + w.first + " " + w.second + "\n";
    std::vector<std::string> off(g_off.begin(), g_off.end());
    std::sort(off.begin(), off.end());
    for (const std::string& id : off) t += "off " + id + "\n";
    g_choiceStamp = 1;  // read again next time, as written
    return writeAll(L"loaded.txt", t);
}
// Asked by addons.h for every addon folder, each time it reads them. A folder put in by hand loads as before, unless it was unloaded here.
bool mayLoad(const std::string& id, std::string* why) {
    readChoices();
    readList();
    const auto h = g_have.find(id);
    const auto gone = g_revoked.find(id);  // one put in by hand too, when every version of it was taken off
    if (gone != g_revoked.end())
        for (const Off& o : gone->second)
            if (o.sha.empty() || (h != g_have.end() && h->second.sha == o.sha)) return *why = "taken off the Workshop: " + o.why, false;
    if (g_off.count(id)) return *why = "unloaded in the Workshop tab", false;
    if (h == g_have.end() && g_haveGot == HELD) return *why = "the note about your Workshop addons can't be read just now", false;
    if (h == g_have.end() && g_haveGot == BAD) return *why = "the note about your Workshop addons is damaged: start the game with the Rykers Mod app or PLAY", false;
    if (h == g_have.end()) return true;
    if (g_listOk && !find(id)) return *why = "taken off the Workshop list", false;
    const auto o = g_on.find(id);
    if (o == g_on.end() || o->second != h->second.version) return *why = "waits for Load now in the Workshop tab", false;
    return true;
}
bool shown() { return true; }  // always: without the helper it says how to get addons
void reloadAddons() {
    addons::load();
    addons::show();
}
std::string titleOf(const std::string& id);
void tellKept() {  // one plain sentence, once
    Lines v;
    if (linesOf(path(L"kept.txt"), "RYKERS WORKSHOP KEPT 1", &v) != GOOD || v.empty()) return;
    std::set<std::string> kept, here;  // here: its folder couldn't be taken out, and stays where it is
    bool sure = true;  // "all": an addon from before there was a note of what is ours, so perhaps nothing in it was changed
    for (const auto& w : v) { const std::string how = w.size() > 1 ? w[1] : ""; (how == "here" ? here : kept).insert(w[0]); sure &= how == "mine" || how == "here"; }
    if (!DeleteFileW(path(L"kept.txt").c_str())) return;  // the helper writes it just now: next time
    const auto of = [](const std::set<std::string>& ids) { const std::string& id = *ids.begin(); return ids.size() > 1 ? std::to_string(ids.size()) + " Workshop addons" : find(id) && !(find(id)->spoilers && g_noSpoilers) ? titleOf(id) : std::string("a Workshop addon"); };
    std::string s;
    if (!kept.empty()) s = (sure ? "Your own files from " + of(kept) + " are kept" : "The old files of " + of(kept) + " are kept, in case some are yours") + ": see AppData\\Local\\RykersMod\\Your files from Workshop addons";
    if (!here.empty()) s += (s.empty() ? "Couldn't take out " : ". Couldn't take out ") + of(here) + ": its folder is open in another program or locked. All of it is still there";
    notify(s.c_str());
}
void refresh() {
    readList();
    readChoices();
    readNow();
    readWanted();
    if (!g_recheck) return;
    g_recheck = false;  // taken off the Workshop while the game runs, or a note can be read again
    std::string why;
    const bool other = std::any_of(addons::g_all.begin(), addons::g_all.end(), [&](const addons::Addon& a) { return !mayLoad(a.id, &why); }) ||
                       std::any_of(addons::g_held.begin(), addons::g_held.end(), [&](const addons::Left& l) { return mayLoad(l.id, &why) || why != l.why; });
    g_recheck = false;
    if (other) reloadAddons();
}
void look(ULONGLONG t) {  // when the menu opens
    if (g_lookedAt && t - g_lookedAt < 1000) return;
    g_lookedAt = g_readAt = t;
    refresh();
}

// ---- Doing -------------------------------------------------------------------------------------------------------------------
bool isLoaded(const std::string& id) { return std::any_of(addons::g_all.begin(), addons::g_all.end(), [&](const addons::Addon& a) { return a.id == id; }); }
const addons::Left* leftOut(const std::vector<addons::Left>& v, const std::string& id) {
    for (const addons::Left& l : v) if (l.id == id) return &l;
    return nullptr;
}
std::string titleOf(const std::string& id) {
    const Entry* e = find(id);
    return e ? e->title : id;
}
const char* const kBusy = "The Workshop's files are busy just now. Try again in a moment";
void subscribe(const Entry& e) {
    if (e.soon) return notify("Coming soon: there is nothing to download yet");
    if (e.api > addons::kApi) return notify("This addon needs a newer Rykers Mod");
    readWanted();
    if (!g_wantedOk) return notify(kBusy);
    if (g_wanted.size() >= kMostWanted && !g_wanted.count(e.id)) return notify("That's 200 subscriptions: unsubscribe from some first");
    const bool again = g_wanted.count(e.id) != 0;
    g_wanted[e.id] = e.version;
    if (!saveWanted()) return notify("The Workshop folder can't be written to");
    logf("workshop: %s %s %s", again ? "update asked for" : "subscribed to", e.id.c_str(), e.version.c_str());
    notify(g_helper ? again ? "The helper is getting the new version" : "Subscribed: the helper is getting it"
                    : "Subscribed. The helper isn't running: it gets the addon the next time you start the game with the Rykers Mod app or PLAY");
}
void unload(const std::string id, bool quiet = false);  // ids by value here: a reload may read the list again, and the id may live in it
void unsubscribe(const std::string id) {
    readWanted();
    if (!g_wantedOk) return notify(kBusy);
    g_wanted.erase(id);
    if (!saveWanted()) return notify("The Workshop folder can't be written to");
    logf("workshop: unsubscribed from %s", id.c_str());
    if (g_have.count(id) && (isLoaded(id) || g_on.count(id))) unload(id, true);  // no "on" line stays: subscribed again later, it waits for Load now again
    notify(("Unsubscribed: " + titleOf(id) + (g_have.count(id) ? ". The helper takes it out of the addons folder" : "")).c_str());
}
bool hasScripts(const std::string& id) {  // the folder itself is asked too, not only what the helper wrote down
    if (!addons::idOk(id)) return false;
    addons::Walk w;
    addons::walk(addons::root() + addons::widen(id) + L"\\", "", 0, w);
    return std::any_of(w.lows.begin(), w.lows.end(), [](const std::string& f) { return f.size() > 5 && !f.compare(f.size() - 5, 5, ".luau"); });
}
void loadNow(const std::string id, bool yes) {  // a copy: it may be g_confirm, which is cleared here
    readChoices();
    const auto h = g_have.find(id);
    if (!yes && ((h != g_have.end() && h->second.code) || hasScripts(id))) { g_confirm = id; return; }  // scripts: never without a second yes
    g_confirm.clear();
    g_off.erase(id);
    if (h != g_have.end()) g_on[id] = h->second.version;
    if (!saveLoaded()) return notify("The Workshop folder can't be written to");
    reloadAddons();
    const addons::Left* r = leftOut(addons::g_refused, id);
    const addons::Left* w = leftOut(addons::g_held, id);
    logf("workshop: load now %s: %s", id.c_str(), isLoaded(id) ? "loaded" : r ? r->why.c_str() : w ? w->why.c_str() : "not in the addons folder");
    if (isLoaded(id)) return notify(("Loaded: " + titleOf(id) + ". Its things are in the tab Addons").c_str());
    notify(("Couldn't load " + titleOf(id) + ": " + (r ? r->why : w ? w->why : "it isn't in the addons folder")).c_str());
}
void unload(const std::string id, bool quiet) {
    g_on.erase(id);
    if (!g_have.count(id)) g_off.insert(id);  // put in by hand: it stays in the folder, and off
    if (!saveLoaded()) return notify("The Workshop folder can't be written to");
    reloadAddons();
    logf("workshop: unloaded %s", id.c_str());
    if (!quiet) notify(("Unloaded: " + titleOf(id) + ". What you made with it stays").c_str());
}

// ---- What it looks like ------------------------------------------------------------------------------------------------------
constexpr bool kMapCat = kMaps_ || kPlaces_;  // edition.h: without maps no such category, and no map in the list
const char* const kCats[] = {"Popular", "New",
    "Maps",
    "Tools", "Game modes", "Models", "Subscribed", "Installed"};
constexpr int kCatCount = kMapCat ? 8 : 7, kInstalled = kCatCount - 1;
int catIs() { return !kMapCat && g_cat >= 2 ? g_cat + 1 : g_cat; }  // as numbered with Maps
constexpr float kL = X0 + kSide + .006f, kR = X1 - .016f, kRowH2 = .05f, kListTop = kTop + .034f;
constexpr int kOfficial = -1;  // the folder Official: first, and only there when the list has an official addon
bool anyOfficial() { return std::any_of(g_list.begin(), g_list.end(), [](const Entry& e) { return e.official && !(e.spoilers && g_noSpoilers); }); }
Box catAt(int i) { const int first = anyOfficial(); return catBox(size_t(i + first), size_t(kCatCount + first)); }  // i: kOfficial, or as in kCats
Box rowAt(int i) { return {kL, kListTop + i * kRowH2, kR - kL, kRowH2 - kGap}; }
Box rowButton(const Box& r) { return {r.x + r.w - .074f, r.y + .007f, .07f, r.h - .014f}; }
int rowsFit() { return int((kBottom - kListTop) / kRowH2); }
bool hiddenNow(const Entry& e) { return e.spoilers && g_noSpoilers; }
bool fits(const Entry& e, const std::string& s) {
    if (s.empty()) return true;
    if (e.official && finds("official", s)) return true;
    for (const std::string* t : {&e.title, &e.summary, &e.author, &e.type}) if (finds(lower(*t), s)) return true;
    return false;
}
std::vector<const Entry*> listed(int* hiddenOut = nullptr) {
    std::vector<const Entry*> v;
    const std::string s = searched();
    int hid = 0;
    for (const Entry& e : g_list) {
        if (hiddenNow(e)) { ++hid; continue; }
        if (!kMapCat && e.type == "map") continue;
        if (!s.empty() ? !fits(e, s) : catIs() == 2 ? e.type != "map" : catIs() == 3 ? e.type != "tool" : catIs() == 4 ? e.type != "gamemode" : catIs() == 5 ? e.type != "spawnlist" && e.type != "model" : catIs() == 6 ? !g_wanted.count(e.id) : false) continue;
        v.push_back(&e);
    }
    if (s.empty() && g_cat == 1) std::stable_sort(v.begin(), v.end(), [](const Entry* a, const Entry* b) { return std::max(a->created, a->updated) > std::max(b->created, b->updated); });
    else if (s.empty() && g_cat == 0) std::stable_sort(v.begin(), v.end(), [](const Entry* a, const Entry* b) { return a->stars + a->up - a->down > b->stars + b->up - b->down; });
    if (s.empty() && g_cat == kOfficial) v.erase(std::remove_if(v.begin(), v.end(), [](const Entry* e) { return !e->official; }), v.end());
    std::stable_partition(v.begin(), v.end(), [](const Entry* e) { return !e->soon; });  // what isn't out yet comes last
    if (hiddenOut) *hiddenOut = hid;
    return v;
}
// The installed one is the official file itself: the helper's copy with the fingerprint of the list. Not a folder of that name put in by hand, nor
// an addon of somebody else that had the id before.
bool isOurs(const Entry& e) { const auto h = g_have.find(e.id); return e.official && !e.soon && h != g_have.end() && !e.sha.empty() && h->second.sha == e.sha; }
struct Row { std::string id, title, state; int button = 0; bool official = false; };  // button: 0 none, 1 Load now, 2 Unload
const char* const kHiddenTitle = "An addon that may show the story (hidden while No Spoilers is on)";
bool hiddenId(const std::string& id) { const Entry* e = find(id); return e && hiddenNow(*e); }
std::vector<Row> installedRows() {  // everything in the addons folder: loaded, held back, refused
    std::vector<Row> v;
    for (const addons::Addon& a : addons::g_all) v.push_back({a.id, (a.spoilers && g_noSpoilers) || hiddenId(a.id) ? kHiddenTitle : a.title + " " + a.version, g_have.count(a.id) ? "Loaded (from the Workshop)" : "Loaded (put in by hand)", 2});
    for (const addons::Left& l : addons::g_held) v.push_back({l.id, hiddenId(l.id) ? kHiddenTitle : titleOf(l.id), "Off: " + l.why, !l.why.compare(0, 22, "taken off the Workshop") || !l.why.compare(0, 8, "the note") ? 0 : 1});
    for (const addons::Left& l : addons::g_refused) v.push_back({l.id, hiddenId(l.id) ? kHiddenTitle : titleOf(l.id), "Can't load: " + l.why, 0});
    for (Row& r : v) { const Entry* e = find(r.id); r.official = e && isOurs(*e) && r.title != kHiddenTitle; }
    std::sort(v.begin(), v.end(), [](const Row& a, const Row& b) { return a.id < b.id; });
    return v;
}
std::string stateOf(const std::string& id, int* button) {  // for a row and the page; button: 0 none, 1 Load now, 2 Unload, 3 Update
    *button = 0;
    const auto n = g_now.find(id);
    const Entry* e = find(id);
    const auto h = g_have.find(id);
    if (e && e->soon) return "Coming soon";
    if (n != g_now.end() && (n->second.state == "downloading" || n->second.state == "checking" || n->second.state == "waiting"))
        return n->second.state == "downloading" ? n->second.pct > 0 ? "Downloading " + std::to_string(n->second.pct) + "%" : std::string("Downloading") : n->second.state == "checking" ? "Checking" : "Waiting for the helper";
    if (n != g_now.end() && n->second.state == "failed" && g_wanted.count(id) && (h == g_have.end() || g_wanted[id] != h->second.version)) return (h == g_have.end() ? "Failed: " : "Update failed: ") + n->second.text;
    if (h != g_have.end() && e && g_wanted.count(id) && e->version != h->second.version && g_wanted[id] != e->version) return *button = 3, "New version " + e->version;  // only when asked
    if (isLoaded(id)) return *button = 2, e && e->official && !isOurs(*e) ? h == g_have.end() ? "Loaded (put in by hand)" : "Loaded (not the official file)" : "Loaded";
    if (h != g_have.end()) {
        const addons::Left* r = leftOut(addons::g_refused, id);
        if (r) return "Can't load: " + r->why;
        const addons::Left* o = leftOut(addons::g_held, id);
        if (o && !o->why.compare(0, 22, "taken off the Workshop")) return "Off: " + o->why;
        return *button = 1, h->second.code ? "Installed, has scripts" : "Installed";
    }
    if (g_wanted.count(id)) return g_helper ? "Waiting for the helper" : "Subscribed: the helper isn't running";
    return "";
}
// Names in the list are anybody's: sixty W's are far wider than sixty i's. So here text is cut and wrapped by about how wide its letters are, and a word without an end is broken.
float letterW(unsigned char c) {  // of the size; for every byte of a letter after the first one: 0
    if (c >= 0x80) return c < 0xC0 ? 0.f : c < 0xE0 ? .68f : 1.05f;
    if (strchr("mwMW@%", c)) return .93f;
    if (strchr(" ijltfrI.,:;'!|()[]-", c)) return .36f;
    return c >= 'A' && c <= 'Z' ? .68f : .54f;
}
size_t fitting(const std::string& s, size_t from, float ems) {  // where the letters from there on no longer fit
    for (size_t i = from; i < s.size(); ++i) if ((ems -= letterW((unsigned char)s[i])) < 0) return i;
    return s.size();
}
void text(const std::string& s, float x, float y, float size, uint32_t c, int align, float room) {
    const float ems = std::max(2.f, room * g_wide / size);
    drawText((fitting(s, 0, ems) < s.size() ? s.substr(0, fitting(s, 0, ems - .6f)) + ".." : s).c_str(), x, y, size, c, align);
}
std::vector<std::string> wrapped(const std::string& s, float size, float room) {
    const float ems = std::max(4.f, room * g_wide / size);
    std::vector<std::string> l;
    for (size_t at = 0; at < s.size();) {
        size_t to = fitting(s, at, ems), next = to;
        if (to < s.size()) {
            const size_t gap = s.rfind(' ', to);
            if (gap != std::string::npos && gap > at) to = gap, next = gap + 1;
        }
        l.push_back(s.substr(at, to - at));
        at = std::max(next, at + 1);
    }
    if (l.empty()) l.emplace_back();
    return l;
}
constexpr float kBadgeW = .046f;
void officialBadge(float x, float y, bool grey) {  // beside the author's name, never on the picture: anybody can draw one into a picture
    rect({x, y, kBadgeW - .004f, .018f}, grey ? kDim : kSand);
    text("Official", x + (kBadgeW - .004f) / 2, y + .0005f, .015f, kInk, 1, kBadgeW);
}
int pictureOf(const std::string& id) {  // the helper's picture for it; ViceHook can't let go of one, so there is an end to them
    const auto it = g_pics.find(id);
    if (it != g_pics.end()) return it->second;
    if (g_pics.size() >= kMostPics || !addons::idOk(id)) return -1;
    const std::string p = "Rykers\\workshop\\pics\\" + id + ".png";
    if (!stampOf(modsDir() + addons::widen(p))) return -1;  // not fetched yet: asked again later
    return g_pics[id] = createTexture(p.c_str());
}
const char* const kButtons[] = {"", "Load now", "Unload", "Update"};
// The page of one addon
Box backBox() { return {kL, kTop, .06f, .03f}; }
Box pageButton(int i) { return {kL + i * .104f, kTop + .205f, .1f, .034f}; }
Box yesBox() { return {kL + .1f, kTop + .27f, .12f, .036f}; }
Box noBox() { return {kL + .24f, kTop + .27f, .08f, .036f}; }
void drawPage(const Entry& e, float mx, float my) {
    menu::button(backBox(), "Back", mx, my);
    const float pic = .15f, pw = pic / g_wide;
    const int p = e.pic ? pictureOf(e.id) : -1;
    rect({kL, kTop + .04f, pw, pic}, kTile);
    if (p >= 0) drawImage(p, kL, kTop + .04f, pw, pic, 1.f);
    else text(e.type.empty() ? "addon" : e.type, kL + pw / 2, kTop + .04f + pic / 2 - .01f, .018f, kDim, 1, pw);
    const float x = kL + pw + .012f, room = kR - x;
    text(e.title, x, kTop + .042f, .026f, kText, 0, room);
    char b[300];
    if (e.official) officialBadge(x, kTop + .0775f, e.soon);
    if (e.soon) {  // no button, no version, no date
        text("by " + e.author + "    " + e.type, x + kBadgeW, kTop + .076f, .017f, kDim, 0, room - kBadgeW);
        text("Coming soon", x, kTop + .1f, .02f, kDim, 0, room);
        float y = kTop + .13f;
        for (const std::string& l : wrapped(e.summary, .018f, room)) if (y < kTop + .19f) text(l, x, y, .018f, kDim, 0, room), y += .022f;
        y = kTop + .21f;
        for (const std::string& para : e.about)
            for (const std::string& l : wrapped(para, .017f, kR - kL))
                if (y < kBottom - .03f) text(l, kL, y, .017f, kDim, 0, kR - kL), y += .021f;
        return;
    }
    const float by = e.official ? kBadgeW : 0;
    snprintf(b, sizeof b, "by %s    %s    version %s%s%s", e.author.empty() ? "?" : e.author.c_str(), e.type.c_str(), e.version.c_str(), e.size ? ("    " + std::to_string(std::max(1ll, e.size / 1024)) + " KB").c_str() : "", e.licence.empty() ? "" : ("    " + e.licence).c_str());
    text(b, x + by, kTop + .076f, .017f, kDim, 0, room - by);
    text(e.rated ? "Rating: " + std::to_string(e.up) + " up, " + std::to_string(e.down) + " down" : "No ratings yet", x, kTop + .1f, .018f, kText, 0, room);
    const std::string needs = e.api > addons::kApi ? "Needs a newer Rykers Mod" : "Needs: Rykers Mod " + (e.works.empty() ? std::string("0.10.0") : e.works) + (e.needs.empty() ? "" : ", and the addons " + e.needs);
    text(needs, x, kTop + .124f, .017f, e.api > addons::kApi ? kCare : kDim, 0, room);
    float y = kTop + .15f;
    for (const std::string& l : wrapped(e.summary, .018f, room * .94f)) if (y < kTop + .19f) text(l, x, y, .018f, kText, 0, 1.f), y += .022f;
    int button = 0;
    const std::string st = stateOf(e.id, &button);
    const bool sub = g_wanted.count(e.id) != 0;
    menu::button(pageButton(0), sub ? "Unsubscribe" : "Subscribe", mx, my, sub ? PLAIN : e.api <= addons::kApi ? MAIN : RESTS);
    if (button) menu::button(pageButton(1), kButtons[button], mx, my);
    if (!st.empty()) text(st, kL + (button ? 2 : 1) * .104f + .004f, kTop + .214f, .017f, kDim, 0, kR - kL - .22f);
    if (g_confirm == e.id) return;  // the question stands where the description was
    y = kTop + .255f;
    for (const std::string& para : e.about)
        for (const std::string& l : wrapped(para, .017f, kR - kL))
            if (y < kBottom - .16f) text(l, kL, y, .017f, kText, 0, kR - kL), y += .021f;
    y = std::max(y + .008f, kBottom - .155f);
    text(e.comments.empty() ? "No comments yet" : "Newest comments", kL, y, .018f, kText, 0, kR - kL), y += .024f;
    if (!e.comments.empty() && g_noSpoilers)  // anybody can write them and nobody checked them for the story: only counted
        text(std::to_string(e.comments.size()) + (e.comments.size() == 1 ? " comment is" : " comments are") + " hidden while No Spoilers is on: anybody can write them.", kL, y, .016f, kDim, 0, kR - kL);
    else for (const Comment& c : e.comments)
        for (const std::string& l : wrapped(c.who + (c.date.empty() ? "" : ", " + c.date) + ": " + c.text, .016f, kR - kL))
            if (y < kBottom - .03f) text(l, kL, y, .016f, kDim, 0, kR - kL), y += .019f;
    text("Comments and ratings: coming soon.", kL, kBottom - .024f, .016f, kDim, 0, kR - kL);
}
void drawConfirm(float mx, float my) {  // an addon with scripts: a second yes, on the page or in the Installed list
    rect({kL, kTop + .245f, kR - kL, .072f}, kBack);
    rule(kL, kTop + .245f, kR - kL);
    text(titleOf(g_confirm) + " has scripts. This build doesn't run scripts: only its lists load. Load it?", kL + .006f, kTop + .25f, .018f, kText, 0, kR - kL - .01f);
    menu::button(yesBox(), "Yes, load it", mx, my);
    menu::button(noBox(), "No", mx, my);
}
std::string helperLine(bool* fine) {  // is the Workshop online, and if not, why and what to do. Two lines at most
    *fine = false;
    if (g_helperIs == "off") return "No downloads: the Workshop helper can't run.\nWhy: " + g_helperSays + ".";
    if (!g_helper) return "Offline: the Workshop helper isn't running. Start the game with the Rykers Mod app or PLAY." + std::string(g_listOk ? "\nYour addons still load." : g_listStamp ? "\n" + g_listWhy : "");
    if (g_helperIs == "failed") return "Offline: " + g_helperSays + "." + (g_listOk ? "\nThis is the list from last time." : "");
    if (g_helperIs == "old") return "Offline: " + g_helperSays + ".";
    if (g_helperIs != "ok") return *fine = true, "Asking the Workshop website for the list...";
    if (!g_listOk) return g_listWhy;
    return *fine = true, "Online: " + g_helperSays + ".";
}
void drawAll(float mx, float my);
void draw(float mx, float my) {
    drawAll(mx, my);
    if (!g_confirm.empty()) drawConfirm(mx, my);
}
void drawAll(float mx, float my) {
    const ULONGLONG t = GetTickCount64();
    if (t - g_readAt > 500) refresh(), tellKept(), g_readAt = t;  // the helper's progress
    if (g_search != g_searchWas) g_searchWas = g_search, g_scroll = 0, g_page.clear();
    for (int i = 0; i < kCatCount; ++i) {
        const Box b = catAt(i);
        sideRow(b, kCats[i], g_search.empty() && g_cat == i, mx, my);
    }
    if (anyOfficial()) {
        sideRow(catAt(kOfficial), "Official", g_search.empty() && g_cat == kOfficial, mx, my);
    } else if (g_cat == kOfficial) g_cat = 0;  // a new list without any
    if (!g_page.empty()) {
        const Entry* e = find(g_page);
        if (e && !hiddenNow(*e)) return drawPage(*e, mx, my);
        g_page.clear();
    }
    bool fine = false;
    const std::string say = helperLine(&fine);
    std::vector<std::string> l;
    for (const std::string& part : split(say, '\n')) for (const std::string& x : wrapped(part, .016f, kR - kL)) if (l.size() < 2) l.push_back(x);
    for (size_t i = 0; i < l.size(); ++i) text(l[i], kL, kTop + (l.size() > 1 ? -.001f : .006f) + i * .0165f, .016f, fine ? kDim : kCare, 0, kR - kL);
    if (g_search.empty() && g_cat == kInstalled) {
        const std::vector<Row> v = installedRows();
        g_scroll = std::max(0, std::min(g_scroll, int(v.size()) - rowsFit()));
        for (int i = 0; i < rowsFit() && g_scroll + i < int(v.size()); ++i) {
            const Row& r = v[size_t(g_scroll + i)];
            const Box b = rowAt(i);
            const bool hot = b.has(mx, my);
            rect(b, hot ? kHot : kTile);
            text(r.title, b.x + .008f, b.y + .001f, .019f, kText, 0, b.w - .09f);
            if (r.official) officialBadge(b.x + .008f, b.y + .0255f, false);
            text(r.state, b.x + .008f + (r.official ? kBadgeW : 0), b.y + .0245f, .016f, onHot(kDim, hot), 0, b.w - .09f - (r.official ? kBadgeW : 0));
            if (r.button) menu::button(rowButton(b), kButtons[r.button], mx, my);
        }
        if (v.empty()) text("Nothing is in the addons folder yet.", kL, kListTop + .01f, .019f, kDim, 0, kR - kL);
        return;
    }
    int hid = 0;
    const std::vector<const Entry*> v = listed(&hid);
    g_scroll = std::max(0, std::min(g_scroll, int(v.size()) - rowsFit()));
    for (int i = 0; i < rowsFit() && g_scroll + i < int(v.size()); ++i) {
        const Entry& e = *v[size_t(g_scroll + i)];
        const Box b = rowAt(i);
        const bool hot = !e.soon && b.has(mx, my);
        rect(b, e.soon ? kPanel : hot ? kHot : kTile);
        const float pw = (b.h - .006f) / g_wide;
        const int p = e.pic ? pictureOf(e.id) : -1;
        if (p >= 0) drawImage(p, b.x + .003f, b.y + .003f, pw, b.h - .006f, 1.f);
        const float x = b.x + pw + .01f;
        const float by = e.official ? kBadgeW : 0;
        text(e.title, x, b.y + .001f, .019f, e.soon ? kDim : kText, 0, b.w - pw - .12f);
        if (e.official) officialBadge(x, b.y + .0255f, e.soon);
        char l[260];
        snprintf(l, sizeof l, "%s    by %s    %s", e.type.c_str(), e.author.c_str(), e.rated ? (std::to_string(e.up) + " up, " + std::to_string(e.down) + " down").c_str() : e.summary.c_str());
        text(l, x + by, b.y + .0245f, .016f, onHot(kDim, hot), 0, b.w - pw - .12f - by);
        int button = 0;
        const std::string st = stateOf(e.id, &button);
        if (!st.empty()) text(st, b.x + b.w - .006f, b.y + .016f, .016f, onHot(isLoaded(e.id) ? kSand : kDim, hot), 2, .11f);
    }
    float y = kListTop + std::min(int(v.size()), rowsFit()) * kRowH2 + .01f;
    if (v.empty() && g_listOk) text(g_search.empty() && catIs() == 6 ? "You haven't subscribed to anything yet." : g_search.empty() ? "Nothing here yet" : "Nothing found", kL, y, .019f, kDim, 0, kR - kL), y += .026f;
    if (hid && y < kBottom - .02f) text(std::to_string(hid) + (hid == 1 ? " addon is" : " addons are") + " hidden while No Spoilers is on: their makers say they may show the story.", kL, y, .016f, kDim, 0, kR - kL);
}
bool click(float x, float y) {
    if (g_tab != WORKSHOP) return false;
    for (int i = 0; i < kCatCount; ++i)
        if (catAt(i).has(x, y)) return g_cat = i, g_scroll = 0, g_page.clear(), g_confirm.clear(), g_search.clear(), g_searchWas.clear(), true;
    if (anyOfficial() && catAt(kOfficial).has(x, y)) return g_cat = kOfficial, g_scroll = 0, g_page.clear(), g_confirm.clear(), g_search.clear(), g_searchWas.clear(), true;
    if (!g_confirm.empty()) {  // the question first: nothing else until it is answered
        if (yesBox().has(x, y)) return loadNow(g_confirm, true), true;
        if (noBox().has(x, y) || backBox().has(x, y)) return g_confirm.clear(), notify("Not loaded"), true;
        return x >= kL && x < kR && y >= kTop && y < kBottom;
    }
    if (!g_page.empty()) {
        const Entry* e = find(g_page);
        if (!e || backBox().has(x, y)) return g_page.clear(), true;
        if (e->soon) return false;  // nothing to press
        if (pageButton(0).has(x, y)) return g_wanted.count(e->id) ? unsubscribe(e->id) : subscribe(*e), true;
        int button = 0;
        stateOf(e->id, &button);
        if (button && pageButton(1).has(x, y)) return button == 1 ? loadNow(e->id, false) : button == 2 ? unload(e->id) : subscribe(*e), true;
        return false;
    }
    if (g_search.empty() && g_cat == kInstalled) {
        const std::vector<Row> v = installedRows();
        for (int i = 0; i < rowsFit() && g_scroll + i < int(v.size()); ++i) {
            const Row& r = v[size_t(g_scroll + i)];
            const Box b = rowAt(i);
            if (r.button && rowButton(b).has(x, y)) return r.button == 1 ? loadNow(r.id, false) : unload(r.id), true;
            if (b.has(x, y) && find(r.id)) return g_page = r.id, true;
            if (b.has(x, y)) return true;
        }
        return false;
    }
    const std::vector<const Entry*> v = listed();
    for (int i = 0; i < rowsFit() && g_scroll + i < int(v.size()); ++i)
        if (rowAt(i).has(x, y)) return g_page = v[size_t(g_scroll + i)]->id, g_confirm.clear(), true;
    return false;
}
bool wheel(int v) {
    if (g_tab != WORKSHOP) return false;
    if (g_page.empty()) g_scroll = std::max(0, g_scroll + (v > 0 ? -1 : 1));
    return true;
}
}  // namespace workshop
