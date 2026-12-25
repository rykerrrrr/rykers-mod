// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Dupes kept as files in Rykers\builds, and the tab Dupes. Included by menu.h after its clicks; what a dupe holds is in dupes.h, the giving in dupegive.h.
//
// A file may come from a friend, so nothing in it counts for more than the menu would allow: every number is checked, and what isn't on your own lists
// (or not yet, with No Spoilers) is only counted. It stays in the file without its name, so it turns up once you've met it.
//
// The file: "RYKERS BUILD 1", then a line for each thing. The letter in front says what it is; whoever doesn't know a letter leaves the line out, so older and newer
// versions read each other's files. Things and ties are told by their place in the file, never by a number of the game's.
//   V things ties            how many there must be: without the E at the end the file is only half there. Files from before 0.10 have neither
//   B name, R id when        whose it was, and which one of the server's
//   T kind key frozen job place(3) turn(9) settings(6) key key stays flag name
//   P thing on weight floats tint alpha station locked
//   L, O kind thing thing colour key key stays nohit wheel ...    O: kinds that versions before 0.10 would have refused the whole file for
//   U tie                    this one runs (muscles)
//   K thing key key, J tie key key   keys that aren't the number pad's (keybind.h); in T and L those say -1
//   M thing place(3) turn(9) size colour kind                     paint on it
//   G thing game:name scale turn                                  a mounted game's prop drawn on this thing (hl2props.h): "G 3 hl2:props_x.crate01 1.14 90".
//                                                                 Older versions put down the GTA prop under it as it is; without the game mounted it is left out
//   S thing preset paint(4) n part(n)                              a vehicle's look (skin.h): its preset (0 not known), its paint, its parts
void rect(const Box& b, uint32_t c);  // panel.h
namespace symbols { int ofProp(uint64_t key); }  // symbols.h
void text(const std::string& s, float x, float y, float size, uint32_t c, int align, float room);
int oldKey(int k);  // keybind.h
void keysLine(std::string& s, char what, size_t i, int plus, int minus);
constexpr uint64_t kBuild0 = 1000;  // keys in the tab OPTIONS from here on are this file's
constexpr size_t kMostParts = 230, kMostFiles = 5000, kMostBytes = 300000;  // kMostFiles: from there on none is added. All that are there are shown
std::wstring buildsDir() { return modsDir() + L"Rykers\\builds\\"; }
bool plainName(const std::string& s) {
    return !s.empty() && s.size() < 60 && s.back() != '.' && s.back() != ' ' && std::all_of(s.begin(), s.end(), [](char c) { return isalnum(uint8_t(c)) || c == ' ' || c == '-' || c == '_' || c == ',' || c == '\''; });
}
std::string plain(const std::string& s, size_t most, const char* other) {  // a name from elsewhere: only what plainName lets through, and nothing Windows keeps for itself
    std::string r;
    for (const char c : s) if ((isalnum(uint8_t(c)) || c == ' ' || c == '-' || c == '_' || c == ',' || c == '\'') && r.size() < most && !(c == ' ' && (r.empty() || r.back() == ' '))) r += c;
    while (!r.empty() && r.back() == ' ') r.pop_back();
    const std::string l = lower(r);
    for (const char* n : {"con", "prn", "aux", "nul"}) if (l == n) r.clear();
    if (l.size() == 4 && (!l.compare(0, 3, "com") || !l.compare(0, 3, "lpt"))) r.clear();
    return plainName(r) ? r : other;
}
// A file may be called anything Windows allows ("Dupe (1)", a name with umlauts or dots), and has to be found again by its name here: each of its letters as one to three bytes, both ways
std::string named(const wchar_t* s, size_t n) {
    std::string r;
    for (size_t i = 0; i < n; ++i) {
        const unsigned c = uint16_t(s[i]);
        if (c < 0x80) r += char(c);
        else if (c < 0x800) r += char(0xC0 | c >> 6), r += char(0x80 | (c & 63));
        else r += char(0xE0 | c >> 12), r += char(0x80 | (c >> 6 & 63)), r += char(0x80 | (c & 63));
    }
    return r;
}
std::wstring wide(const std::string& s) {
    std::wstring r;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto next = [&] { return i + 1 < s.size() ? unsigned(uint8_t(s[++i]) & 63) : 0u; };
        const unsigned c = uint8_t(s[i]);
        if (c < 0x80) r += wchar_t(c);
        else if (c < 0xE0) r += wchar_t((c & 31) << 6 | next());
        else { const unsigned a = next(), b = next(); r += wchar_t((c & 15) << 12 | a << 6 | b); }
    }
    return r;
}
std::string onScreen(const std::string& name) {  // plain signs only, as an addon's title: nothing the game could take for a sign of its own
    std::string r;
    for (const char c : name) if ((c & 0xC0) != 0x80) r += c < 32 || c > 126 || strchr("~<>%\\{}|", c) ? '?' : c;
    return r.empty() ? "(No Name)" : r;
}
std::wstring longPath(const std::wstring& p) { return p.size() < 240 || !p.compare(0, 2, L"\\\\") ? p : L"\\\\?\\" + p; }  // Windows refuses a path of more than 259 letters without this
std::wstring pathOf(const std::string& name) { return longPath(buildsDir() + wide(name) + L".txt"); }
bool isThere(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// ---- Writing ----
const Item* onMenu(const Copied& c) {
    for (const int tab : {PROPS, VEHICLES}) if (kindOf(tab) == c.kind) if (const Item* const i = itemOf(tab, c.key)) return i;
    return nullptr;
}
std::string dupeText(const Dupe& d) {
    std::string s = "RYKERS BUILD 1\n";
    char b[900];
    auto add = [&](const char* how, auto... v) { snprintf(b, sizeof b, how, v...), s += b; };
    auto f = [&](std::initializer_list<float> v) { for (const float x : v) add(" %.7g", std::isfinite(x) ? x : 0.f); };
    auto p = [&](const Vector3& v) { f({v.x, v.y, v.z}); };
    auto a = [&](const Axes& x) { p(x.r), p(x.f), p(x.u); };
    add("V %zu %zu\n", d.things.size(), d.links.size());
    if (!d.by.empty()) add("B %s\n", d.by.c_str());
    if (d.id) add("R %u %lld\n", d.id, static_cast<long long>(d.when));
    for (size_t i = 0; i < d.things.size(); ++i) {
        const Copied& c = d.things[i];
        add("T %d %016llX %d %d", int(c.kind), static_cast<unsigned long long>(c.key), int(c.frozen), c.job ? int(c.d.job) : -1);
        p(c.off), a(c.ax);
        for (const float x : c.d.s) f({x});
        add(" %d %d %d %d ", oldKey(c.d.plus), oldKey(c.d.minus), int(c.d.stays), int(c.d.flag));
        const Item* const is = onMenu(c);
        if (!c.ok || (is && is->special)) s += "Copy";  // a friend may read this who hasn't met it
        else for (const char ch : c.name) if (isalnum(uint8_t(ch)) || strchr(" -#'()", ch)) s += ch;
        s += "\n";
        const bool on = c.job && c.d.on, lamp = c.job && c.d.job == J_LIGHT;  // a lamp always says it: without this line it comes up lit
        if (on || lamp || c.weight > 0 || c.floats || c.tint || c.alpha < 255 || c.station || c.locked) add("P %zu %d %.6g %d %d %d %d %d\n", i, int(on), c.weight, int(c.floats), c.tint, c.alpha, c.station, c.locked);
        if (c.job) keysLine(s, 'K', i, c.d.plus, c.d.minus);
        if (!c.look.empty()) s += hl2core::lookLine(i, c.look, c.lookScale, c.lookTurn);
        if (c.kind == CAR && (c.skin || !c.parts.empty())) {
            const size_t n = std::min<size_t>(c.parts.size(), 100);
            add("S %zu %08X %08X %08X %08X %08X %zu", i, c.skin, c.paint[0], c.paint[1], c.paint[2], c.paint[3], n);
            for (size_t k = 0; k < n; ++k) add(" %08X", c.parts[k]);
            s += "\n";
        }
    }
    for (size_t i = 0; i < d.links.size(); ++i) {
        const CopiedLink& c = d.links[i];
        const Link& l = c.l;
        add("%c %d %d %d %08X %d %d %d %d %d", l.kind > L_UPRIGHT ? 'O' : 'L', int(l.kind), c.a, c.b, l.color, oldKey(l.plus), oldKey(l.minus), int(l.stays), int(l.nohit), int(l.wheel));
        p(l.la), p(l.lb), p(l.line), p(l.lineB), a(l.way);
        f({l.len, l.base, l.reach, l.speed, l.power, l.thick, l.phase, l.flip});
        s += "\n";
        if (l.on) add("U %zu\n", i);
        keysLine(s, 'J', i, l.plus, l.minus);
    }
    for (const CopiedMark& m : d.marks) {
        add("M %d", m.on);
        p(m.m.at), a(m.m.ax);
        add(" %.6g %d %d\n", m.m.size, int(m.m.color), int(m.m.kind));
    }
    add("E %zu %zu\n", d.things.size(), d.links.size());
    return s;
}
std::string fileName(const std::string& wish) {  // one that isn't taken yet
    std::string n = wish;
    for (int i = 2; i < 1000 && isThere(pathOf(n)); ++i) n = wish.substr(0, 50) + " " + std::to_string(i);
    return n;
}
// To the disk first, and only then under its name: whatever happens, no half file has it. Never over one that is there, whoever made it: false then as well, and isThere() tells.
// Two games at once each have a file of their own meanwhile
bool keepFile(const std::string& name, const std::string& text) {
    CreateDirectoryW((modsDir() + L"Rykers").c_str(), nullptr);
    CreateDirectoryW(buildsDir().c_str(), nullptr);
    const std::wstring to = pathOf(name), now = to + L"." + std::to_wstring(GetCurrentProcessId()) + L".new";
    const HANDLE h = CreateFileW(now.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return logf("dupes: a file can't be made (%lu)", GetLastError()), false;
    DWORD n = 0;
    const bool whole = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (whole && MoveFileExW(now.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    logf("dupes: a file couldn't be written whole (%lu)", GetLastError());
    DeleteFileW(now.c_str());
    return false;
}

// ---- Reading ----
// Reads numbers off a line; anything odd spoils the line.
struct Words_ {
    const char* at;
    bool ok = true;
    float num(float lo, float hi) {
        char* e = nullptr;
        const float v = strtof(at, &e);
        if (e == at || !std::isfinite(v) || v < lo || v > hi) return ok = false, 0.f;
        at = e;
        return v;
    }
    int whole(int lo, int hi) {
        char* e = nullptr;
        const long v = strtol(at, &e, 10);
        if (e == at || v < lo || v > hi) return ok = false, 0;
        at = e;
        return int(v);
    }
    uint64_t hex() {
        char* e = nullptr;
        const uint64_t v = strtoull(at, &e, 16);
        if (e == at) ok = false;
        at = e;
        return v;
    }
    Vector3 vec3_(float most) { const float x = num(-most, most), y = num(-most, most), z = num(-most, most); return vec(x, y, z); }
    Axes axes() {
        Axes a;
        a.r = vec3_(1.01f), a.f = vec3_(1.01f), a.u = vec3_(1.01f);
        if (std::fabs(size(a.r) - 1) > .02f || std::fabs(size(a.f) - 1) > .02f || std::fabs(size(a.u) - 1) > .02f || std::fabs(dot(a.r, a.f)) > .02f || std::fabs(dot(a.r, a.u)) > .02f || std::fabs(dot(a.f, a.u)) > .02f) ok = false;
        return ok ? square(a) : kUpright;
    }
};
void keysRead(char what, Words_& w, Dupe& d, const std::vector<int>& links);  // keybind.h
void tame(Copied& c) {  // no setting beyond what the tool's own slider allows
    Device& d = c.d;
    auto to = [&](int i, int tool, size_t k) { const std::vector<Setting>& s = g_tools[tool].set; if (k < s.size() && s[k].kind == 's') d.s[i] = within(d.s[i], s[k].lo, s[k].hi); };
    switch (d.job) {
        case J_BALLOON: return to(0, T_BALLOON, 0);
        case J_DYNAMITE: to(0, T_DYNAMITE, 1); return to(1, T_DYNAMITE, 2);
        case J_LIGHT: for (int i = 0; i < 3; ++i) to(i, T_LIGHT, size_t(i)); d.s[5] = d.s[5] >= 1 ? 1.f : 0.f; return;  // strength and reach: lights.h
        case J_HOVER: to(0, T_HOVER, 2), to(1, T_HOVER, 3); return to(2, T_HOVER, 4);
        case J_MAGNET: to(0, T_MAGNET, 1); return to(1, T_MAGNET, 2);
        case J_THRUSTER: return to(0, T_THRUSTER, 2);
        case J_TURRET: to(1, T_TURRET, 2), to(2, T_TURRET, 3), to(3, T_TURRET, 4); d.s[0] = std::floor(within(d.s[0], 0, kTurretGunCount - 1)), d.s[4] = d.s[4] >= 1 ? 1.f : 0.f, d.s[5] = std::floor(within(d.s[5], 0, kTurretLookCount - 1)); return;
        case J_EMITTER: to(1, T_EMITTER, 2); return to(2, T_EMITTER, 3);
        case J_TRAIL: for (int i = 0; i < 5; ++i) to(i, T_TRAIL, size_t(i)); return;
        case J_CAMERA: return to(0, T_CAMERA, 1);
        case J_SET: d.s[0] = float(setNumber(c.key, d.s[0])); return;
        case J_ITEM: d.s[0] = std::floor(within(d.s[0], 0, float(kLaidKinds - 1))); return;
        default: return;
    }
}
bool readDupe(const std::string& text, Dupe* out) {  // false: not one, only half of one, or odd. All its things are in it, with ok false for those your menu hasn't got
    if (text.size() > kMostBytes || text.compare(0, 13, "RYKERS BUILD ")) return false;
    Dupe d;
    std::vector<int> links;  // where each tie of the file ended up, -1: left out
    int things = -1, ties = -1;
    bool end = false;
    size_t at = text.find('\n');
    while (at != std::string::npos && ++at < text.size()) {
        const size_t to = text.find('\n', at), n = (to == std::string::npos ? text.size() : to) - at;
        const std::string line = text.substr(at, n);
        at = to;
        if (line.size() < 3 || line.size() > 1200 || line[1] != ' ') continue;
        Words_ w{line.c_str() + 1};
        switch (line[0]) {
            case 'V': things = w.whole(0, int(kMostParts)), ties = w.whole(0, int(kMostTies)); if (!w.ok) return false; break;
            case 'E': { const int a = w.whole(0, 9999), b = w.whole(0, 9999); end = w.ok && a == int(d.things.size()) && b == int(links.size()); break; }
            case 'B': d.by = plain(line.substr(2), 24, "a friend"); break;
            case 'R': {
                char* e = nullptr;
                d.id = uint32_t(strtoul(line.c_str() + 2, &e, 10));
                d.when = strtoll(e, nullptr, 10);
                break;
            }
            case 'T': {
                if (d.things.size() >= kMostParts) return false;
                Copied c;
                const int kind = w.whole(0, 9);
                c.kind = kind == int(CAR) ? CAR : PROP;
                c.key = w.hex();
                c.frozen = w.whole(0, 1) != 0;
                const int job = w.whole(-1, 999);
                c.job = job >= 0 && job <= int(kLastJob) && (c.kind == PROP || job == J_TRAIL);  // a later version's: the thing comes without it
                if (c.job) c.d.job = JobKind(job), c.d.on = c.d.job == J_LIGHT;  // an older file doesn't say it: a lamp that comes up dark looks broken. Newer ones do (P)
                c.off = w.vec3_(300), c.ax = w.axes();
                for (float& x : c.d.s) x = w.num(-5000, 5000);
                c.d.plus = w.whole(-1, 9), c.d.minus = w.whole(-1, 9), c.d.stays = w.whole(0, 1) != 0, c.d.flag = w.whole(0, 1) != 0;
                if (!w.ok || (kind != int(CAR) && kind != int(PROP))) return false;
                while (*w.at == ' ') ++w.at;
                for (const char* p = w.at; *p && c.name.size() < 40; ++p) if (isalnum(uint8_t(*p)) || strchr(" -#'()", *p)) c.name += *p;
                c.ok = offered(c.kind, c.key) || (c.job && c.d.job == J_ITEM && laidOf(int(within(c.d.s[0], 0, float(kLaidKinds - 1)))).model == c.key);
                const Item* const is = c.ok ? onMenu(c) : nullptr;
                if (is && !c.job) c.name = is->name;
                else if (!c.ok || c.name.empty()) c.name = "Copy";
                if (c.job) tame(c);
                d.out += !c.ok;
                d.things.push_back(c);
                break;
            }
            case 'P': {
                const int i = w.whole(0, int(d.things.size()) - 1);
                const bool on = w.whole(0, 1) != 0;
                const float weight = w.num(0, 8000);
                const bool floats = w.whole(0, 1) != 0;
                const int tint = w.whole(0, 255), alpha = w.whole(25, 255), station = w.whole(0, 99), locked = w.whole(0, 10);
                if (!w.ok) return false;
                Copied& c = d.things[size_t(i)];
                c.d.on = on, c.weight = weight, c.floats = floats, c.tint = tint, c.alpha = alpha, c.station = station <= int(stations::kStations) ? station : 0, c.locked = locked;
                break;
            }
            case 'L': case 'O': {
                if (links.size() >= kMostTies) return false;
                CopiedLink c;
                Link& l = c.l;
                const int kind = w.whole(0, 999);
                if (w.ok && kind > int(L_PULLEY)) { links.push_back(-1); break; }  // a later version's
                l.kind = LinkKind(kind);
                c.a = w.whole(0, int(d.things.size()) - 1), c.b = w.whole(-1, int(d.things.size()) - 1);
                l.color = uint32_t(w.hex());
                l.plus = w.whole(-1, 9), l.minus = w.whole(-1, 9), l.stays = w.whole(0, 1) != 0, l.nohit = w.whole(0, 1) != 0, l.wheel = w.whole(0, 1) != 0;
                l.la = w.vec3_(300), l.lb = w.vec3_(300), l.line = w.vec3_(300), l.lineB = w.vec3_(300), l.way = w.axes();
                l.len = w.num(0, 500), l.base = w.num(-500, 500), l.reach = w.num(-500, 500), l.speed = w.num(-200, 200), l.power = w.num(-5000, 5000), l.thick = w.num(0, 20), l.phase = w.num(-1e6f, 1e6f), l.flip = w.num(-1, 1) < 0 ? -1.f : 1.f;
                if (!w.ok || c.a == c.b || (c.b < 0 && l.kind != L_UPRIGHT)) return false;
                links.push_back(int(d.links.size()));
                d.links.push_back(c);
                break;
            }
            case 'K': case 'J': keysRead(line[0], w, d, links); break;
            case 'G': {  // only a name of our own list: a friend's file can't make us load anything else. Anything odd: that thing is left out
                char* e = nullptr;
                const long k = strtol(line.c_str() + 2, &e, 10);
                if (e == line.c_str() + 2 || k < 0 || k >= long(d.things.size())) break;  // which one it is can't be told: the line is left out
                int i = -1;
                std::string look;
                float scale = 1;
                int turn = 0;
                const bool good = hl2core::readLook(line.c_str() + 2, int(d.things.size()), &i, &look, &scale, &turn) && hl2::mounted(look);
                Copied& c = d.things[size_t(k)];
                if (good) {
                    c.look = look, c.lookScale = scale, c.lookTurn = turn;
                    if (c.ok) c.name = hl2core::ownPart(look.substr(look.find(':') + 1));
                } else if (c.ok) c.ok = false, ++d.out, ++d.lookOut;
                break;
            }
            case 'S': {  // an odd one is only left out: the vehicle comes as the game makes it
                const int i = w.whole(0, int(d.things.size()) - 1);
                uint32_t skin = uint32_t(w.hex()), paint[4];
                for (uint32_t& p : paint) p = uint32_t(w.hex());
                const int n = w.whole(0, 100);
                std::vector<uint32_t> parts;
                for (int k = 0; k < n && w.ok; ++k) parts.push_back(uint32_t(w.hex()));
                if (!w.ok || d.things[size_t(i)].kind != CAR) break;
                Copied& c = d.things[size_t(i)];
                c.skin = skin, memcpy(c.paint, paint, sizeof paint);
                std::sort(parts.begin(), parts.end());
                c.parts = parts;
                break;
            }
            case 'U': { const int i = w.whole(0, int(links.size()) - 1); if (!w.ok) return false; if (links[size_t(i)] >= 0) d.links[size_t(links[size_t(i)])].l.on = true; break; }
            case 'M': {
                CopiedMark m;
                m.on = w.whole(0, int(d.things.size()) - 1);
                m.m.at = w.vec3_(300), m.m.ax = w.axes(), m.m.size = w.num(.05f, 3.1f);
                const int color = w.whole(0, 255), kind = w.whole(0, 255);
                if (!w.ok) return false;
                m.m.color = uint8_t(color % kPaintCount), m.m.kind = uint8_t(kind % kMarkKinds);
                if (d.marks.size() < kMostMarks) d.marks.push_back(m);
                break;
            }
        }
    }
    if (things >= 0 && (!end || things != int(d.things.size()) || ties != int(links.size()))) return false;
    if (d.things.empty()) return false;
    *out = d;
    return true;
}
Dupe makeable(const Dupe& all) {  // without what can't be made here, and the ties to it
    Dupe d = all;
    d.things.clear(), d.links.clear(), d.marks.clear();
    std::vector<int> place;
    for (const Copied& c : all.things) {
        place.push_back(c.ok ? int(d.things.size()) : -1);
        if (c.ok) d.things.push_back(c);
    }
    for (CopiedLink c : all.links) {
        c.a = place[size_t(c.a)];
        const bool upright = c.b < 0;
        if (!upright) c.b = place[size_t(c.b)];
        if (c.a >= 0 && (upright || c.b >= 0)) d.links.push_back(c);
    }
    for (CopiedMark m : all.marks) if ((m.on = place[size_t(m.on)]) >= 0) d.marks.push_back(m);
    return d;
}
bool loadText(const std::string& name, std::string* s) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, pathOf(name).c_str(), L"rb") || !f) return false;
    char b[8192];
    for (size_t n; s->size() <= kMostBytes && (n = fread(b, 1, sizeof b, f)) > 0;) s->append(b, n);
    fclose(f);
    return true;
}

#include "starters.h"
// ---- The files there are ----
struct Saved {
    std::string name, by, up;  // up: its name on the server; empty: it would be another one there, so it never goes up
    uint64_t time = 0, bytes = 0;
    bool head = false, read = false, good = false;  // head: by, id and when are known
    int parts = 0, out = 0;
    uint32_t id = 0;
    int64_t when = 0;
    uint64_t pic[3] = {};
};
std::vector<Saved> g_saved;  // the newest first
bool g_share = true;         // what is saved goes to the friends' server too
int g_sent = 0;              // the highest "Dupe N" that ever went there: it may be there still, whatever became of the file
void readShare() {
    static bool done = false;
    if (done) return;
    done = true;
    if (FILE* const f = file(L"Rykers\\dupes.txt", L"rb")) {
        int on = 1;
        if (fscanf_s(f, "share=%d sent=%d", &on, &g_sent) >= 1) g_share = on != 0;
        if (g_sent < 0 || g_sent > 99999) g_sent = 0;
        fclose(f);
    }
}
void keepShare() { keepText(L"Rykers\\dupes.txt", "share=" + std::to_string(int(g_share)) + "\nsent=" + std::to_string(g_sent) + "\n"); }  // lost, sharing would be on again
void setShare(bool on) {
    g_share = on;
    keepShare();
}
void sentAs(const std::string& name) {
    int n = 0;
    char more = 0;
    if (sscanf_s(lower(name).c_str(), "dupe %d%c", &n, &more, 1u) == 1 && n > g_sent && n <= 99999) g_sent = n, keepShare();
}
bool mineShared(const std::string& name, uint32_t* id = nullptr) {
    if (plainName(name)) for (const CloudDupe& c : cloudList()) if (c.mine && !_stricmp(c.name.c_str(), cloudPlain(name, kCloudName, "Dupe").c_str())) { if (id) *id = c.id; return true; }
    return false;
}
enum : uint64_t { D_NEW = 1, D_REFRESH, D_SHARE, D_FILE = 0x1000, D_CLOUD = 0x100000000ull };  // keys in the tab DUPES; for D_FILE and D_CLOUD the rest says which one
const char *const kMineGroup = "Mine", *const kTheirGroup = "Friends (Server)";
void listDupes() {  // the tab, from what is known
    Tab& t = g_tabs[DUPES];
    t.items.clear();
    t.cats.clear();
    put(DUPES, kMineGroup, "Save A New One", D_NEW);
    for (size_t i = 0; i < g_saved.size(); ++i) put(DUPES, kMineGroup, onScreen(g_saved[i].name), D_FILE + i);
    if (!kCoop || cloudState() == CLOUD_NONE) return;
    put(DUPES, kTheirGroup, "Refresh", D_REFRESH);
    put(DUPES, kTheirGroup, "Share What I Save", D_SHARE);
    for (const CloudDupe& c : cloudList()) put(DUPES, kTheirGroup, plain(c.name, 50, "Dupe"), D_CLOUD + c.id);
}
void readHead(Saved& s) {  // from its first lines, for those that aren't in view too: whose it was, and which one of the server's
    if (s.head) return;
    s.head = true;
    FILE* f = nullptr;
    if (_wfopen_s(&f, pathOf(s.name).c_str(), L"rb") || !f) return;
    char b[200];
    const std::string head(b, fread(b, 1, sizeof b, f));
    fclose(f);
    if (head.compare(0, 13, "RYKERS BUILD ")) return;
    for (size_t at = head.find('\n'), to; at != std::string::npos && (to = head.find('\n', ++at)) != std::string::npos && head[at] != 'T'; at = to) {
        if (!head.compare(at, 2, "B ")) s.by = plain(head.substr(at + 2, to - at - 2), 24, "a friend");
        if (head.compare(at, 2, "R ")) continue;
        char* e = nullptr;
        s.id = uint32_t(strtoul(head.c_str() + at + 2, &e, 10));
        s.when = strtoll(e, nullptr, 10);
    }
}
void listBuilds() {  // when the menu opens, and after every change
    readShare();
    starters::once();
    std::vector<Saved> now;
    std::unordered_map<std::string, const Saved*> had;
    for (const Saved& o : g_saved) had[o.name] = &o;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW((buildsDir() + L"*.txt").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            Saved s;
            const size_t n = wcslen(d.cFileName);
            if (n < 4 || _wcsicmp(d.cFileName + n - 4, L".txt") || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;  // Windows' own short names let .txt2 through
            s.name = named(d.cFileName, n - 4);
            s.time = uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
            s.bytes = uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow;
            const auto o = had.find(s.name);
            if (o != had.end() && o->second->time == s.time && o->second->bytes == s.bytes) s = *o->second;
            else if (plainName(s.name)) s.up = cloudPlain(s.name, kCloudName, "Dupe");
            now.push_back(s);  // nothing is opened here: with a thousand of them the menu would wait for it (headsTick)
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    static size_t met = 0;
    const size_t is = g_seen.size() * 2 + g_noSpoilers;  // then some of them have more to show, or less
    if (is != met) for (Saved& s : now) s.read = false;
    met = is;
    std::sort(now.begin(), now.end(), [](const Saved& a, const Saved& b) { return a.time != b.time ? a.time > b.time : a.name < b.name; });
    g_saved = now;
    listDupes();
    const std::vector<Item>& o = g_tabs[OPTIONS].items;
    if (std::none_of(o.begin(), o.end(), [](const Item& i) { return i.key == kBuild0; })) put(OPTIONS, "Saved Builds", "Open The Tab Dupes", kBuild0);
}
void headsTick() {  // the tab is in view and there is a server: a few files in each frame
    size_t n = 0;
    for (Saved& s : g_saved) if (!s.head) { readHead(s); if (++n >= 8) return; }
}
bool loadDupe(const std::string& name, Dupe* d) {
    std::string s;
    if (!loadText(name, &s) || !readDupe(s, d)) return false;
    d->name = name;
    return true;
}
void lookInto(Saved& s) {  // its icons: the largest of its things
    s.read = s.head = true;
    Dupe d;
    s.good = s.bytes <= kMostBytes && loadDupe(s.name, &d);
    if (!s.good) return logf("dupes: a file of %llu bytes in Rykers\\builds can't be read and stays as it is", static_cast<unsigned long long>(s.bytes));
    s.by = d.by, s.parts = int(d.things.size()), s.out = d.out, s.id = d.id, s.when = d.when;
    std::vector<std::pair<float, uint64_t>> all;
    for (const Copied& c : d.things) {
        if (!c.ok || std::any_of(all.begin(), all.end(), [&](const auto& a) { return a.second == c.key; })) continue;
        const Vector3 k = sizesOf(c.key).hi - sizesOf(c.key).lo;
        all.push_back({-k.x * k.y * k.z * (c.kind == CAR ? 1.5f : 1), c.key});
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (size_t i = 0; i < 3; ++i) s.pic[i] = i < all.size() ? all[i].second : 0;
}
Saved* savedOf(const Item& i) { return i.key >= D_FILE && i.key < D_CLOUD && i.key - D_FILE < g_saved.size() ? &g_saved[size_t(i.key - D_FILE)] : nullptr; }
const CloudDupe* cloudOf(const Item& i) {
    if (i.key >= D_CLOUD) for (const CloudDupe& c : cloudList()) if (c.id == uint32_t(i.key - D_CLOUD)) return &c;
    return nullptr;
}
Saved* keptOf(const CloudDupe& c) {  // the same one among your files
    for (Saved& s : g_saved) if (s.head && !(s.read && !s.good) && (c.mine ? s.by.empty() && !s.up.empty() && !_stricmp(s.up.c_str(), c.name.c_str()) : s.id == c.id && s.when == c.when)) return &s;
    return nullptr;
}

// ---- Taking one, saving one ----
void takeGun(Gun g);
void tellSaved(const std::string& name, bool up);  // dupegive.h
void takeDupe(const Dupe& all, const std::string& how) {
    const Dupe d = makeable(all);
    if (d.things.empty()) return notify("None of its parts can be made here");
    g_dupe = d;
    g_dupe.name = onScreen(d.name);
    g_dupeTurn = 0;
    chooseTool(T_DUPE);
    close();
    takeGun(TOOL_GUN);
    const int notHere = d.out - d.lookOut;
    notify((how + onScreen(d.name) + (d.by.empty() ? "" : " by " + d.by) + ": right click puts it down, the wheel turns it" + (notHere ? ". " + std::to_string(notHere) + (notHere == 1 ? " of its parts isn't" : " of its parts aren't") + " in your menu yet" : "") +
            (d.lookOut ? ". " + std::to_string(d.lookOut) + (d.lookOut == 1 ? " prop of another game was" : " props of another game were") + " left out: that game isn't on this PC" : "")).c_str());
}
void takeFile(const std::string& name) {
    Dupe d;
    if (!loadDupe(name, &d)) return notify("That file isn't a build I can read. It stays where it is, in Rykers\\builds");
    takeDupe(d, "");
}
bool lastDupe() {
    listBuilds();
    for (Saved& s : g_saved) {
        Dupe d;
        readHead(s);
        if (starters::example(s.name, s.by) || !loadDupe(s.name, &d)) continue;  // an example only when it is picked
        d = makeable(d);
        if (d.things.empty()) continue;
        g_dupe = d;
        g_dupe.name = onScreen(d.name);
        return true;
    }
    return false;
}
bool share(const std::string& name, const std::string& text) {  // cloud.h says how it went when it's up there, or why not
    if (!plainName(name)) return false;  // the server would leave signs out of it, and it could take the place of another one of yours
    if (!cloudSave(name, text)) return false;
    sentAs(name);
    tellSaved(name, true);
    return true;
}
bool saveDupe(Dupe d, const LeftOut& left) {  // what the tool gun just copied
    listBuilds();
    if (d.things.size() > kMostParts || d.links.size() > kMostTies) return notify(("That's more than fits in one dupe: at most " + std::to_string(kMostParts) + " things and " + std::to_string(kMostTies) + " ties").c_str()), false;
    if (g_saved.size() >= kMostFiles) return notify("That's a lot of dupes: throw one away first, in the tab Dupes"), false;
    const bool named = !d.name.empty();
    if (named) d.name = fileName(d.name);
    const auto number = [&] { for (int i = g_sent + 1; d.name.empty(); ++i) {  // never a number that may be on the server: the new one would take that one's place there
        const std::string n = "Dupe " + std::to_string(i);
        if (!isThere(pathOf(n)) && !isThere(pathOf(n) + L".old") && !mineShared(n)) d.name = n;
    } };
    number();
    const std::string text = dupeText(d);
    Dupe back;
    if (!readDupe(text, &back) || back.things.size() != d.things.size() || back.links.size() != d.links.size()) {  // never a file that can't be read again
        logf("dupes: what was written can't be read: %zu things, %zu ties", d.things.size(), d.links.size());
        return notify("It couldn't be saved: something in it isn't as it should be"), false;
    }
    if (back.out == int(d.things.size())) return notify("None of that is in your menu, so it wouldn't come back from a file: nothing was saved"), false;
    for (int i = 0; !keepFile(d.name, text); ++i) {
        if (named || i >= 20 || !isThere(pathOf(d.name))) return notify("It couldn't be saved: the folder Rykers\\builds can't be written to"), false;
        d.name.clear(), number();  // another game that runs beside this one took that number in between
    }
    g_dupe = d;
    g_dupeTurn = 0;
    const bool shares = g_share && cloudState() != CLOUD_NONE && share(d.name, text);
    if (g_share && !shares) tellSaved(d.name, false);
    listBuilds();
    std::string out;
    auto add = [&](int n, const char* one, const char* many) { if (n) out += (out.empty() ? "" : ", ") + std::to_string(n) + (n == 1 ? one : many); };
    add(left.people, " person or animal", " people and animals"), add(left.others, " thing that isn't yours", " things that aren't yours"), add(left.ground, " tie to the ground", " ties to the ground");
    logf("dupes: saved %zu things, %zu ties, %zu bytes", d.things.size(), d.links.size(), text.size());
    notify(((shares ? "Saved, and sent to the server so your friends can get it too: " : "Saved: ") + d.name + ", " + dupeSize(d) +
            (back.out ? ". " + std::to_string(back.out) + (back.out == 1 ? " of its parts isn't" : " of its parts aren't") + " in your menu and won't come back from the file" : "") +  // first: the end of a long text may be cut off
            (out.empty() ? "" : ". Not in it: " + out)).c_str());
    return true;
}
bool buildClick(uint64_t key) {  // in the Options
    if (key < kBuild0) return false;
    turnTo(DUPES, 0);
    return true;
}

// ---- The friends' server ----
struct { uint32_t id = 0; std::string name, by; int64_t when = 0; ULONGLONG until = 0; bool told = false; } g_fetch;  // what was clicked
void shutSheet();
void dupesShown() {  // the tab is turned to
    static ULONGLONG next = 0;
    const ULONGLONG t = GetTickCount64();
    shutSheet();
    if (t >= next && cloudState() != CLOUD_NONE) next = t + 3000, cloudRefresh();
    listBuilds();
}
void cloudsTick(ULONGLONG t) {
    static CloudState was = CLOUD_NONE;
    static uint64_t sum = 0;
    static ULONGLONG again = 0;
    uint64_t now = cloudList().size();
    for (const CloudDupe& c : cloudList()) now = now * 1000003 + c.id * 2 + c.mine;
    if (cloudState() != was || now != sum) was = cloudState(), sum = now, listDupes();
    if (!g_open || g_tab != DUPES) again = t + 30000;
    else if (t >= again) {  // by itself while you look at it
        again = t + 30000;
        if (cloudState() != CLOUD_NONE) cloudRefresh();
    }
    std::string what, name, text;
    for (int i = 0; i < 4 && cloudSaid(&what); ++i) {
        notify(what.c_str());
        if (g_fetch.id && cloudProgress() < 0) g_fetch.until = std::min(g_fetch.until, t + 1500), g_fetch.told = true;  // it won't come
    }
    static int far_ = -1;
    if (cloudProgress() != far_) far_ = cloudProgress(), g_fetch.until = far_ >= 0 ? t + 20000 : g_fetch.until;
    uint32_t id = 0;
    if (cloudGot(&id, &name, &text) && id && id == g_fetch.id) {  // as a stranger's: what is kept is what was read, written anew
        g_fetch.id = 0;
        Dupe d;
        if (!readDupe(text, &d)) return logf("dupes: the server's %u can't be read, %zu bytes", id, text.size()), notify("That dupe can't be read here: perhaps it's from a newer version");
        d.by = g_fetch.by, d.id = id, d.when = g_fetch.when;
        listBuilds();
        d.name = fileName(g_fetch.name);  // always a file of its own: the one you have may be of another server that has the same number, or a version you want to keep
        const bool kept = g_saved.size() < kMostFiles && keepFile(d.name, dupeText(d));
        listBuilds();
        takeDupe(d, kept ? "Yours now too: " : "It couldn't be kept in Rykers\\builds, but here it is: ");
    }
    if (g_fetch.id && t > g_fetch.until) if (g_fetch.id = 0; !g_fetch.told) notify("The server didn't send it. Try again later: your own dupes are all here");
}

// ---- The tab ----
bool g_renaming = false;
std::string g_newName, g_sheet;  // the file whose small page is open
uint32_t g_sheetCloud = 0;       // or one of yours on the server
ULONGLONG g_sureUntil = 0;       // throwing away is asked twice
void dupeAct(const Item& i) {
    if (i.key == D_NEW) {
        chooseTool(T_DUPE);
        close();
        takeGun(TOOL_GUN);
        return notify("Left click on what you built: all that hangs together is saved");
    }
    if (i.key == D_REFRESH) return cloudRefresh(), notify("Asking the friends' server...");
    if (i.key == D_SHARE) return setShare(!g_share), notify(g_share ? "What you save goes to the friends' server too: your friends can get it" : "What you save stays with you. A right click on a dupe still shares it");
    if (const Saved* const s = savedOf(i)) return takeFile(std::string(s->name));
    const CloudDupe* const c = cloudOf(i);
    if (!c) return;
    for (Saved& s : g_saved) readHead(s);
    while (Saved* const s = keptOf(*c)) {
        if (!s->read) lookInto(*s);
        if (s->good) return takeFile(std::string(s->name));
    }
    g_fetch.id = c->id, g_fetch.name = plain(c->name, 50, "Dupe"), g_fetch.by = c->mine ? "" : plain(c->by, 24, "a friend"), g_fetch.when = c->when, g_fetch.until = GetTickCount64() + 20000, g_fetch.told = false;
    cloudFetch(c->id);
    notify(("Getting " + g_fetch.name + "...").c_str());
}
const Item* dupeAt(float x, float y) {
    const std::vector<const Item*> v = shown();
    const Grid g = grid();
    for (int i = 0; i < g.cols * g.rows; ++i) {
        const size_t k = size_t(g_scroll * g.cols + i);
        if (k < v.size() && tileBox(g, i).has(x, y)) return v[k];
    }
    return nullptr;
}
void shutSheet() {
    if (g_renaming) g_typing = false;
    g_sheet.clear(), g_sheetCloud = 0, g_renaming = false, g_sureUntil = 0;
}
bool sheetOpen() {
    if (g_tab != DUPES && (!g_sheet.empty() || g_sheetCloud)) shutSheet();
    return !g_sheet.empty() || g_sheetCloud;
}
bool dupeRight(float x, float y) {  // the right mouse button on one of yours: its small page
    if (g_tab != DUPES) return false;
    shutSheet();
    const Item* const i = dupeAt(x, y);
    if (!i) return true;
    if (const Saved* const s = savedOf(*i)) g_sheet = s->name;
    else if (const CloudDupe* const c = cloudOf(*i)) {
        if (cloudMayRemove(*c)) g_sheetCloud = c->id;
        else notify("That's a friend's: click it to have it too");
    }
    return true;
}
struct SheetLine { int what; std::string name; };
enum { B_TAKE, B_RENAME, B_SHARE, B_OFF, B_GIVE, B_AWAY, B_CLOSE };
bool canGive();  // dupegive.h
void giveDupe(const std::string& name);
std::vector<SheetLine> sheetLines() {
    std::vector<SheetLine> v;
    if (g_sheetCloud) return {{B_OFF, "Take It Off The Server"}, {B_CLOSE, "Back"}};
    const auto s = std::find_if(g_saved.begin(), g_saved.end(), [](const Saved& x) { return x.name == g_sheet; });
    const bool good = s != g_saved.end() && s->good, own = good && s->by.empty();
    if (good) v.push_back({B_TAKE, "Take It In The Tool Weapon"});
    v.push_back({B_RENAME, "Another Name"});
    if (kCoop && own && cloudState() != CLOUD_NONE) v.push_back(mineShared(g_sheet) ? SheetLine{B_OFF, "Take It Off The Server"} : SheetLine{B_SHARE, "Share It With Friends"});
    if (kCoop && good && canGive()) v.push_back({B_GIVE, "Give To Friends In This Game"});
    v.push_back({B_AWAY, GetTickCount64() < g_sureUntil ? "Really? Click Once More" : "Throw It Away"});
    v.push_back({B_CLOSE, "Back"});
    return v;
}
Box sheetBox() { return {X0 + (X1 - X0) * .31f, kTop + .13f, (X1 - X0) * .46f, .085f + kRowH * float(sheetLines().size())}; }
Box sheetLine(int i) { const Box b = sheetBox(); return {b.x + .012f, b.y + .072f + kRowH * float(i), b.w - .024f, kRowH - kGap}; }
void throwAway(const std::string& name) {  // not for good: it only gets another ending
    const std::wstring from = longPath(buildsDir() + wide(name).substr(0, 240) + L".txt");  // a name of 255 letters has no room for the ending
    std::wstring to = from + L".old";
    for (int i = 2; i < 10000 && isThere(to); ++i) to = from + L".old" + std::to_wstring(i);
    const bool done = MoveFileExW(pathOf(name).c_str(), to.c_str(), 0) != 0;  // never over one that was thrown away before
    listBuilds();
    notify(done ? ("Thrown away: " + onScreen(name)).c_str() : "That didn't work");
}
void renamed() {  // Enter, after typing
    const std::string from = g_sheet, to = plain(g_newName, 50, "");
    g_renaming = g_typing = false;
    if (to.empty() || to == from) return;
    if (lower(to) != lower(from) && isThere(pathOf(to))) return notify("There's one with that name already");
    Dupe d;
    std::string text;
    uint32_t id = 0, other = 0;
    const bool own = loadText(from, &text) && readDupe(text, &d) && d.by.empty(), shared = own && mineShared(from, &id);  // a friend's may have the name of one of yours
    if (own && mineShared(to, &other) && other != id) {  // another one of yours, or this one under its old name, if the server didn't take the new one
        const std::vector<CloudDupe>& l = cloudList();
        if (shared || std::none_of(l.begin(), l.end(), [&](const CloudDupe& c) { return c.id == other && c.bytes == text.size(); })) return notify("Another one of yours is on the server with that name. Take that off first, or choose another name");
    }
    if (!MoveFileExW(pathOf(from).c_str(), pathOf(to).c_str(), MOVEFILE_WRITE_THROUGH)) return notify("That name didn't work");
    if (shared && cloudSave(to, text, id)) sentAs(to);  // there as well: the old one goes once this one has arrived
    if (g_dupe.name == onScreen(from)) g_dupe.name = to;
    g_sheet = to;
    listBuilds();
}
bool sheetClick(float x, float y) {  // true: it was for the small page
    if (!sheetOpen()) return false;
    const std::vector<SheetLine> l = sheetLines();
    int what = B_CLOSE;
    if (sheetBox().has(x, y)) {
        what = -1;
        for (size_t i = 0; i < l.size(); ++i) if (sheetLine(int(i)).has(x, y)) what = l[i].what;
    }
    if (what < 0) return true;
    if (g_renaming && what != B_CLOSE) return renamed(), true;
    const std::string name = g_sheet;
    switch (what) {
        case B_TAKE: shutSheet(); takeFile(name); break;
        case B_RENAME: g_renaming = g_typing = true, g_newName = plainName(name) ? name : plain(name, 40, ""); break;
        case B_SHARE: {
            Dupe d;
            if (!loadDupe(name, &d)) { notify("That file isn't a build I can read"); break; }
            if (!plainName(name)) { notify("Give it another name first, with only letters and numbers: then it can go to the server"); break; }
            if (share(name, dupeText(d))) notify("On its way to the server...");
            break;
        }
        case B_OFF: {
            uint32_t id = g_sheetCloud;
            if (id || mineShared(name, &id)) cloudRemove(id), notify("Taking it off the server. Who has it already keeps it");
            if (g_sheetCloud) shutSheet();
            break;
        }
        case B_GIVE: giveDupe(name); break;
        case B_AWAY:
            if (GetTickCount64() >= g_sureUntil) g_sureUntil = GetTickCount64() + 5000;
            else shutSheet(), throwAway(name);
            break;
        default: shutSheet();
    }
    return true;
}
bool renameTyped(int vk) {  // true: the key was for the new name
    if (g_tab != DUPES || !g_renaming) return false;
    const bool big = g_newName.empty() || g_newName.back() == ' ';
    if (((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk == VK_SPACE && !big)) && g_newName.size() < 40) g_newName += char(big || vk <= '9' ? vk : tolower(vk));
    else if (vk == VK_OEM_MINUS && g_newName.size() < 40) g_newName += '-';
    else if (vk == VK_BACK && !g_newName.empty()) g_newName.pop_back();
    else if (vk == VK_RETURN) renamed();
    return true;
}
void drawDupe(const Item& i, const Box& b, bool hot) {  // a tile
    std::string under;
    Saved* s = savedOf(i);
    const CloudDupe* const c = s ? nullptr : cloudOf(i);
    if (c) {
        under = std::to_string(std::max(0, std::min(9999, c->parts))) + " parts, " + (c->mine ? "yours" : "by " + plain(c->by, 24, "a friend"));
        s = keptOf(*c);
    }
    if (s && !s->read && g_fresh > 0) g_fresh -= 6, lookInto(*s);  // g_fresh: so many pictures are opened in one frame; a file counts for six
    if (s && !c) under = !s->read ? "" : !s->good ? "can't be read" : std::to_string(s->parts) + (s->parts == 1 ? " part" : " parts") + (s->out ? " (" + std::to_string(s->out) + " hidden)" : "") + (s->by.empty() ? mineShared(s->name) ? ", shared" : "" : ", by " + s->by);
    const float high = b.h - .044f, mid = b.x + b.w / 2;
    if (s && s->good) {
        for (int k = 0; k < 3; ++k) {  // the largest, and two more beside it
            if (!s->pic[k]) continue;
            const float h = k ? high * .46f : high, w = h / g_wide, x = k ? mid + high / g_wide * .32f : mid - w / 2 - (s->pic[1] ? w * .24f : 0), y = k == 2 ? b.y + .004f + high * .52f : b.y + .004f;
            const int p = picture(PROPS, {"", "", s->pic[k]}), sign = p < 0 ? symbols::ofProp(s->pic[k]) : -1;
            if (p >= 0) drawImage(p, x, y, w, h, 1.f);
            else if (sign >= 0) drawImage(sign, x + w * .14f, y + h * .14f, w * .72f, h * .72f, .62f);
        }
    } else if (i.key == D_NEW) text("+", mid, b.y + .018f, .05f, onHot(kPink, hot), 1, 1);
    else if (i.key == D_REFRESH) text("New ones?", mid, b.y + high / 2 - .004f, .019f, onHot(kPink, hot), 1, b.w);
    else if (i.key == D_SHARE) {
        toggle(mid + toggleWide() / 2, {b.x, b.y + .006f, b.w, high}, g_share);
        under = g_share ? "On" : "Off";
    } else if (c) text("click to get it", mid, b.y + high / 2 - .004f, .0165f, onHot(kDim, hot), 1, b.w);
    text(i.name, mid, b.y + b.h - .04f, .0175f, kText, 1, b.w - .004f);
    if (!under.empty()) text(under, mid, b.y + b.h - .0205f, .0145f, onHot(s && !c && s->read && !s->good ? kNo : kDim, hot), 1, b.w - .004f);
}
void drawSheet(float mx, float my, ULONGLONG t) {
    if (g_renaming && !g_typing) g_renaming = false;  // Esc
    if (!sheetOpen()) return;
    const std::vector<SheetLine> l = sheetLines();
    const Box b = sheetBox();
    drawRect(b.x - .001f, b.y - .0018f, b.w + .002f, b.h + .0036f, kFrame);
    rect(b, kBack);
    std::string title = onScreen(g_sheet), under;
    for (const Saved& s : g_saved) if (s.name == g_sheet && s.good) under = std::to_string(s.parts) + " parts" + (s.by.empty() ? "" : ", by " + s.by) + (s.out ? ". " + std::to_string(s.out) + " of them aren't in your menu yet" : "");
    for (const CloudDupe& c : cloudList()) if (g_sheetCloud && c.id == g_sheetCloud) title = plain(c.name, 50, "Dupe"), under = c.mine ? "Yours, on the friends' server" : "By " + plain(c.by, 24, "a friend") + ", on your server";
    if (g_renaming) {
        drawRect(b.x + .012f, b.y + .009f, b.w - .024f, .031f, kOn);
        text(g_newName + (t / 500 % 2 ? "|" : ""), b.x + .017f, b.y + .014f, .022f, kText, 0, b.w - .03f);
        under = "Type the new name. Enter: keep it    Esc: cancel";
    } else text(title, b.x + .014f, b.y + .013f, .023f, kText, 0, b.w - .028f);
    text(under, b.x + .014f, b.y + .045f, .0165f, kDim, 0, b.w - .02f);
    for (size_t i = 0; i < l.size(); ++i) {
        const Box r = sheetLine(int(i));
        listRow(r, false, mx, my);
        textMid(l[i].name, r.x + .01f, r, kText1, kText, 0, r.w - .012f);
    }
}
void drawDupes(float mx, float my, ULONGLONG t) {  // over the tiles
    const CloudState is = cloudState();
    const int far_ = cloudProgress();
    const std::string what = !kCoop ? "" : far_ >= 0 ? "On its way: " + std::to_string(far_) + "%" : is == CLOUD_NONE ? "This copy of the mod doesn't know a friends' server, so these are only yours."
                           : is == CLOUD_ASKING ? "Asking the friends' server..."
                           : is == CLOUD_SILENT ? "The friends' server doesn't answer just now. Your own dupes are all here."
                           : is == CLOUD_OLD ? "The friends' server doesn't know dupes yet. Your own dupes are all here."
                           : cloudList().empty() ? "Nobody has shared a dupe yet." : g_share ? "What you save is shared with your friends." : "What you save stays with you: Share What I Save is off.";
    text(what, X0 + kSide + .008f, kBottom - .022f, .0165f, kDim, 0, X1 - X0 - kSide - .03f);
    if (is != CLOUD_NONE) headsTick();
    if (g_search.empty() && std::all_of(g_saved.begin(), g_saved.end(), [](Saved& s) { return !s.name.compare(0, 8, "Example ") && (readHead(s), starters::example(s.name, s.by)); }))
        text("Make your own: build something, click Save A New One, then left click what you built.", X0 + kSide + .008f, kBottom - (what.empty() ? .022f : .044f), .0165f, kText, 0, X1 - X0 - kSide - .03f);
    drawSheet(mx, my, t);
}
#include "dupegive.h"
