// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Data addons, the first slice of build 1.1: addon folders that hold spawn lists, shown in the tab Addons. Included by menu.h after favorites.h,
// inside its namespace. The plan is ADDON-API.md (sections 1 to 3 and 15) and DATA-FORMATS.md (sections 1 and 3.1); what this build really does of it
// is written down in ADDON-LOADER.md.
//
// Only text is read, and nothing in it runs. An addon names things by our own model names, never by numbers, and only what the menu itself already
// offers can be in its lists: each thing is a copy out of the tab Props, Vehicles, People, Animals or Weapons, made the same way the Favorites tab does
// it, so a click goes through the same spawn() as there, with No Spoilers, the limits, what the game doesn't have and co-op all the same.
// Anything odd in a file is skipped with a log line that says addon, file and line; an addon that breaks a rule of the folder is refused whole.
namespace addons {
constexpr int kApi = 0;                                       // the addon API this build has (ADDON-API.md section 13: 0 = experimental)
constexpr size_t kMostAddons = 64;                            // loaded at once
constexpr size_t kMostFiles = 64;                             // in one addon folder, all kinds together (GOAL.md section 3)
constexpr size_t kMostListFiles = 32;                         // lists\*.txt in one addon
constexpr size_t kMostFolders = 64;                           // [folder ...] blocks in one addon
constexpr size_t kMostItems = 256;                            // in one folder (DATA-FORMATS.md 3.1)
constexpr size_t kMostItemsAddon = 4096;                      // in all folders of one addon
constexpr size_t kFileBytes = 256 * 1024;                     // one text file (DATA-FORMATS.md section 1)
constexpr uint64_t kAddonBytes = 2 * 1024 * 1024;             // all files of one addon (GOAL.md section 3)
constexpr uint64_t kAllBytes = 8 * 1024 * 1024;               // the text read for all addons together, so a full folder can't stall the game
constexpr size_t kLine = 400;                                 // characters on one line (DATA-FORMATS.md section 1)
constexpr int kDepth = 3;                                     // folders inside an addon folder, at most
constexpr int kMostWarnings = 40;                             // log lines about one addon; the count goes on
constexpr int kMostNames = 300;                               // files and folders in one addon folder, all its folders together
constexpr size_t kMostShownFolders = 256;                     // in the tab Addons, all addons together, so the menu stays quick
constexpr size_t kMostShownItems = 16384;

struct Name { std::string name, file; int line; };
struct Folder {
    std::string id, title, parent, file;
    int tab = PROPS, order = 500, icon = -1, line = 0;
    std::vector<Name> names;   // as written, until the tab is known
    std::vector<uint64_t> keys;  // what is left of them: things the menu offers
};
struct Addon {
    std::string id, title, version, author, kind, description, licence;
    bool spoilers = false;
    std::vector<Folder> folders;
    int items = 0, skipped = 0, warned = 0;
    std::unordered_set<std::string> limits;  // the limits already said: each one once, however often it is hit
};
std::vector<Addon> g_all;
struct Left { std::string id, why; };
std::vector<Left> g_held, g_refused;  // not loaded: held back in the Workshop tab (workshop.h), or refused with the reason (for its Installed list)
uint64_t g_stamp = 0;            // what the folder looked like when it was read
ULONGLONG g_looked = 0;
bool g_shown = false;            // the tab Addons has something in it
uint64_t g_readBytes = 0;        // in this round of reading

// ---- Small helpers ----------------------------------------------------------------------------------------------------------
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}
bool idOk(const std::string& s) {  // 1 to 32 of a-z, 0-9, - and _
    if (s.empty() || s.size() > 32) return false;
    for (const char c : s) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    return true;
}
bool reserved(const std::string& id) {  // ours: they would need our addon signature, which no build checks yet (ADDON-API.md sections 2 and 14)
    static const char* const ours[] = {"sandbox", "admin", "rp-base", "rykers", "rykersmod", "rykers-mod", "ours", "base", "core", "rykersoutfits", "override", "chat", "voice", "kerosene", "vicehook", "vodka", "larp"};
    for (const char* o : ours) if (id == o) return true;
    return !id.compare(0, 7, "rykers-") || !id.compare(0, 7, "rykers_");
}
bool textOk(const std::string& s, size_t most) {  // shown in the menu: plain signs only, nothing the game could take for a sign of its own (as mappins.h)
    if (s.empty() || s.size() > most) return false;
    for (const char c : s) if (c < 32 || c > 126 || strchr("~<>%\\{}|", c)) return false;
    return true;
}
bool nameOk(const std::string& s) {  // a model or weapon name: a-z, 0-9 and _, at most 64
    if (s.empty() || s.size() > 64) return false;
    for (const char c : s) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}
bool isNumber(const std::string& s) {  // a key written as a number: never taken
    if (!s.compare(0, 2, "0x")) return true;
    return s.find_first_not_of("0123456789") == std::string::npos;
}
std::string shownAs(const std::string& s) {  // something from a file, safe to put in a log line
    std::string r;
    for (const char c : s) if (r.size() < 40) r += c >= 32 && c < 127 && c != '%' ? c : '?';
    return r;
}
bool numberIn(const std::string& s, int lo, int hi, int* out) {
    if (s.empty() || s.size() > 6 || s.find_first_not_of("0123456789") != std::string::npos) return false;
    const int v = atoi(s.c_str());
    if (v < lo || v > hi) return false;
    *out = v;
    return true;
}
bool narrow(const wchar_t* w, std::string* out) {  // file names: plain ASCII only
    out->clear();
    for (; *w; ++w) {
        if (*w < 32 || *w > 126) return false;
        *out += char(*w);
    }
    return true;
}
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

// A path inside an addon, as it is read (and as the addon checker will check them): no "..", no drive, no ":", no leading slash, no device names,
// plain characters only, not too deep. Every path the loader opens is made from what the folder listing gave, and checked here as well.
bool pathOk(const std::string& rel) {
    if (rel.empty() || rel.size() > 200 || rel[0] == '\\' || rel[0] == '/' || rel.find(':') != std::string::npos) return false;
    int depth = 0;
    for (const std::string& part : split(rel, '\\')) {
        if (part.empty() || part.size() > 64 || part == "." || part == ".." || part.back() == '.' || part.back() == ' ' || part.find('/') != std::string::npos) return false;
        for (const char c : part) if (!(isalnum(uint8_t(c)) || c == ' ' || c == '_' || c == '-' || c == '.')) return false;
        std::string base = lower(part.substr(0, part.find('.')));
        while (!base.empty() && base.back() == ' ') base.pop_back();
        for (const char* d : {"con", "prn", "aux", "nul", "conin$", "conout$"}) if (base == d) return false;
        if (base.size() == 4 && (!base.compare(0, 3, "com") || !base.compare(0, 3, "lpt")) && isdigit(uint8_t(base[3]))) return false;
        if (++depth > kDepth + 1) return false;
    }
    return true;
}

std::wstring root() {  // where the addons are
    // Outside the runner's mods folder on purpose (GOAL.md section 3): the runner can never be made to load a program from an addon.
    wchar_t e[600];
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", e, 600);
    return n && n < 400 ? std::wstring(e, n) + L"\\RykersMod\\addons\\" : std::wstring();
}
const char* const kWhere = "%LOCALAPPDATA%\\RykersMod\\addons";  // for the log: never the real path, it has the Windows user name in it
DWORD attributes(const std::wstring& p) { return GetFileAttributesW(p.c_str()); }
bool isFolder(DWORD a) { return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
bool isLink(DWORD a) { return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT); }
uint64_t stir(uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001B3ull + 0x9E3779B97F4A7C15ull; }
uint64_t stir(uint64_t h, const std::string& s) { for (const char c : s) h = stir(h, uint64_t(uint8_t(c))); return stir(h, 0xFFull); }

// ---- The folder of one addon ------------------------------------------------------------------------------------------------
struct Walk {
    std::vector<std::string> files;  // relative, as listed
    std::vector<std::string> lows;   // the same in lower case: no two may differ only in case
    std::string why;                 // not empty: refused whole
    uint64_t bytes = 0, stamp = 0;
    int names = 0;                   // files and folders seen, in all its folders: empty folders cost time too
};
const char* const kKinds[] = {"txt", "luau", "wav", "ogg", "png"};  // GOAL.md section 3: nothing else may be in an addon folder
void walk(const std::wstring& dir, const std::string& rel, int depth, Walk& w) {
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW((dir + widen(rel) + L"*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
        if (++w.names > kMostNames) { w.why = "more than 300 files and folders"; break; }
        std::string name;
        if (!narrow(d.cFileName, &name)) { w.why = "a file name with letters other than a-z, 0-9 and plain signs"; break; }
        const std::string path = rel + name, low = lower(name);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { w.why = "a link or junction inside (" + shownAs(path) + "): links are never followed"; break; }
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (low == "thumbs.db" || low == "desktop.ini" || low == ".ds_store")) continue;  // Windows and macOS make those
        if (!pathOk(path)) { w.why = "a name that isn't allowed in an addon (" + shownAs(path) + ")"; break; }
        const std::string lowPath = lower(path);
        if (std::find(w.lows.begin(), w.lows.end(), lowPath) != w.lows.end()) { w.why = "two names that differ only in upper and lower case"; break; }
        w.lows.push_back(lowPath);
        w.stamp = stir(stir(w.stamp, lowPath), uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth >= kDepth) { w.why = "folders nested too deep"; break; }
            walk(dir, path + "\\", depth + 1, w);
            if (!w.why.empty()) break;
            continue;
        }
        const size_t dot = low.rfind('.');
        const std::string ext = dot == std::string::npos ? "" : low.substr(dot + 1);
        if (std::none_of(std::begin(kKinds), std::end(kKinds), [&](const char* k) { return ext == k; })) { w.why = "a file of a kind addons can't hold (" + shownAs(path) + "): only txt, luau, wav, ogg and png"; break; }
        const uint64_t size = uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow;
        w.bytes += size;
        w.stamp = stir(w.stamp, size);
        w.files.push_back(path);
        if (w.files.size() > kMostFiles) { w.why = "more than 64 files"; break; }
        if (w.bytes > kAddonBytes) { w.why = "more than 2 MiB of files"; break; }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
// One text file of an addon, whole. Never through a link; a file with more than one name (a hard link) isn't read either.
bool readText(const std::wstring& path, std::string* out, std::string* why) {
    out->clear();
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return *why = "it can't be opened", false;
    BY_HANDLE_FILE_INFORMATION i{};
    bool ok = GetFileInformationByHandle(h, &i) != FALSE;
    const uint64_t size = uint64_t(i.nFileSizeHigh) << 32 | i.nFileSizeLow;
    if (!ok) *why = "it can't be read";
    else if (i.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ok = false, *why = "it is a link";
    else if (i.nNumberOfLinks > 1) ok = false, *why = "it is a hard link to another file";
    else if (size > kFileBytes) ok = false, *why = "it is bigger than 256 KiB";
    else if (g_readBytes + size > kAllBytes) ok = false, *why = "all addons together have more than 8 MiB of text";
    if (ok && size) {
        out->resize(size_t(size));
        DWORD got = 0;
        ok = ReadFile(h, &(*out)[0], DWORD(size), &got, nullptr) && got == size;
        if (!ok) *why = "it can't be read";
    }
    CloseHandle(h);
    if (ok && out->find('\0') != std::string::npos) ok = false, *why = "it isn't a text file";
    if (ok) g_readBytes += size;
    else out->clear();
    return ok;
}
std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> v = split(text, '\n');
    for (std::string& l : v) if (!l.empty() && l.back() == '\r') l.pop_back();
    if (!v.empty() && !v[0].compare(0, 3, "\xEF\xBB\xBF")) v[0].erase(0, 3);  // UTF-8 mark
    return v;
}
void warn(Addon& a, const std::string& file, int line, const std::string& why, bool always = false) {  // always: a limit was hit, that is always said, once
    ++a.skipped;
    if (always) {  // once for each limit: a file with thousands of blocks over it must not write thousands of lines
        if (a.limits.size() < 256 && a.limits.insert(why).second) logf("addons: %s %s line %d: %s", a.id.c_str(), file.c_str(), line, why.c_str());
        return;
    }
    if (a.warned < kMostWarnings) logf("addons: %s %s line %d: %s", a.id.c_str(), file.c_str(), line, why.c_str());
    else if (a.warned == kMostWarnings) logf("addons: %s: more warnings, not shown", a.id.c_str());
    ++a.warned;
}

// ---- addon.txt (ADDON-API.md section 2) -------------------------------------------------------------------------------------
// key = value lines, # comments; a first line "RYKERS ADDON 1" may be there. Required: id, title (or name), version, author, kind, api, spoilers.
bool readManifest(const std::wstring& dir, Addon& a, std::string* why) {
    std::string text;
    if (attributes(dir + L"addon.txt") == INVALID_FILE_ATTRIBUTES) return *why = "there is no addon.txt", false;
    if (!readText(dir + L"addon.txt", &text, why)) return *why = "addon.txt: " + *why, false;
    bool has[7] = {};  // id title version author kind api spoilers
    int api = -1;
    const std::vector<std::string> lines = linesOf(text);
    for (size_t n = 0; n < lines.size(); ++n) {
        const int at = int(n) + 1;
        if (lines[n].size() > kLine) { warn(a, "addon.txt", at, "longer than 400 characters: ignored"); continue; }
        const std::string l = trim(lines[n]);
        if (l.empty() || l[0] == '#') continue;
        if (!l.compare(0, 7, "RYKERS ")) {
            if (l != "RYKERS ADDON 1") return *why = "addon.txt: the first line says another kind or version: " + shownAs(l), false;
            continue;
        }
        const size_t eq = l.find('=');
        if (eq == std::string::npos) { warn(a, "addon.txt", at, "not a key = value line: ignored"); continue; }
        const std::string key = lower(trim(l.substr(0, eq))), v = trim(l.substr(eq + 1));
        if (key == "id") {
            if (!idOk(v)) return *why = "the id must be 1 to 32 of a-z, 0-9, - and _", false;
            a.id = v, has[0] = true;
        } else if (key == "title" || key == "name") {
            if (textOk(v, 32)) a.title = v, has[1] = true;
            else warn(a, "addon.txt", at, "the title must be 1 to 32 plain characters: ignored");
        } else if (key == "version") {
            const std::vector<std::string> p = split(v, '.');
            int x;
            if (p.size() == 3 && std::all_of(p.begin(), p.end(), [&](const std::string& s) { return numberIn(s, 0, 9999, &x); })) a.version = v, has[2] = true;
            else warn(a, "addon.txt", at, "the version must look like 1.2.0: ignored");
        } else if (key == "author") {
            if (textOk(v, 32)) a.author = v, has[3] = true;
            else warn(a, "addon.txt", at, "the author must be 1 to 32 plain characters: ignored");
        } else if (key == "kind") {
            a.kind = lower(v), has[4] = true;
        } else if (key == "api") {
            if (numberIn(v, 0, 999, &api)) has[5] = true;
            else warn(a, "addon.txt", at, "api must be a whole number: ignored");
        } else if (key == "spoilers") {
            if (v == "yes" || v == "no") a.spoilers = v == "yes", has[6] = true;
            else warn(a, "addon.txt", at, "spoilers must be yes or no: ignored");
        } else if (key == "description") {
            if (textOk(v, 200)) a.description = v;
            else warn(a, "addon.txt", at, "the description must be at most 200 plain characters: ignored");
        } else if (key == "licence" || key == "license") {
            if (textOk(v, 32)) a.licence = v;
            else warn(a, "addon.txt", at, "the licence must be at most 32 plain characters: ignored");
        } else if (key == "rp_api" || key == "data" || key == "base" || key == "for" || key == "needs" || key == "depends" || key == "files") {
            // known (ADDON-API.md section 2), but nothing in this build uses them yet
        } else warn(a, "addon.txt", at, "unknown key '" + shownAs(key) + "': skipped");
    }
    static const char* const fields[] = {"id", "title", "version", "author", "kind", "api", "spoilers"};
    for (int i = 0; i < 7; ++i) if (!has[i]) return *why = std::string("addon.txt has no good ") + fields[i], false;
    if (api > kApi) return *why = "it needs a newer Rykers Mod (api " + std::to_string(api) + ", this one has " + std::to_string(kApi) + ")", false;
    if (a.kind != "list" && a.kind != "mixed") {
        static const char* const later[] = {"preset", "dupes", "track", "map", "config", "tool", "tab", "thing", "weapon", "plugin", "mode"};
        const bool known = std::any_of(std::begin(later), std::end(later), [&](const char* k) { return a.kind == k; });
        return *why = known ? "kind " + a.kind + " isn't read by this build yet (only list and mixed)" : "kind '" + shownAs(a.kind) + "' doesn't exist", false;
    }
    return true;
}

// ---- lists\*.txt (DATA-FORMATS.md 3.1) --------------------------------------------------------------------------------------
int tabNamed(const std::string& s) {
    if (s == "props") return PROPS;
    if (s == "vehicles") return VEHICLES;
    if (s == "people") return PEOPLE;
    if (s == "animals") return ANIMALS;
    if (s == "weapons") return WEAPONS;
    return -1;
}
void readList(const std::wstring& dir, const std::string& rel, Addon& a) {
    std::string text, why;
    if (!readText(dir + widen(rel), &text, &why)) return warn(a, rel, 0, "file skipped: " + why);
    const std::vector<std::string> lines = linesOf(text);
    size_t n = 0;
    for (; n < lines.size(); ++n) {
        const std::string l = trim(lines[n]);
        if (!l.empty() && l[0] != '#') break;
    }
    const std::vector<std::string> head = n < lines.size() ? split(trim(lines[n]), ' ') : std::vector<std::string>{};
    if (head.size() != 3 || head[0] != "RYKERS") return warn(a, rel, int(n) + 1, "no header line RYKERS SPAWNLIST 1: file skipped");
    if (head[1] != "SPAWNLIST") return warn(a, rel, int(n) + 1, "kind " + shownAs(head[1]) + " isn't read from lists\\ by this build: file skipped");
    if (head[2] != "1") return warn(a, rel, int(n) + 1, "SPAWNLIST version " + shownAs(head[2]) + " isn't known to this build: file skipped");
    int in = -1;            // the folder the lines are for
    bool outside = false;   // in a block this build doesn't know: its lines are skipped with it
    for (++n; n < lines.size(); ++n) {
        const int at = int(n) + 1;
        if (lines[n].size() > kLine) { warn(a, rel, at, "longer than 400 characters: ignored"); continue; }
        const std::string l = trim(lines[n]);
        if (l.empty() || l[0] == '#') continue;
        if (l[0] == '[') {
            in = -1, outside = true;
            const std::vector<std::string> w = l.back() == ']' ? split(trim(l.substr(1, l.size() - 2)), ' ') : std::vector<std::string>{};
            if (w.size() != 2 || w[0] != "folder") { warn(a, rel, at, "a block this build doesn't know: skipped with its lines"); continue; }
            if (!idOk(w[1])) { warn(a, rel, at, "a folder id must be 1 to 32 of a-z, 0-9, - and _: skipped with its lines"); continue; }
            auto same = std::find_if(a.folders.begin(), a.folders.end(), [&](const Folder& f) { return f.id == w[1]; });
            if (same != a.folders.end()) a.folders.erase(same);  // the same id again: the later one wins
            else if (a.folders.size() >= kMostFolders) { warn(a, rel, at, "more than 64 folders in this addon: skipped with its lines", true); continue; }
            Folder f;
            f.id = f.title = w[1];
            f.file = rel;
            f.line = at;
            a.folders.push_back(f);
            in = int(a.folders.size()) - 1, outside = false;
            continue;
        }
        if (!l.compare(0, 8, "disable ")) {
            const std::string id = trim(l.substr(8));
            auto same = std::find_if(a.folders.begin(), a.folders.end(), [&](const Folder& f) { return f.id == id; });
            if (same == a.folders.end()) { warn(a, rel, at, "there is no folder " + shownAs(id) + " to disable"); continue; }
            a.folders.erase(same);
            in = -1, outside = false;  // the folder its lines were for is gone: any more of them are said
            continue;
        }
        const size_t eq = l.find('=');
        if (eq == std::string::npos) { warn(a, rel, at, "not a key = value line: ignored"); continue; }
        if (in < 0) {
            if (!outside) warn(a, rel, at, "a line outside any [folder ...] block: ignored");
            continue;
        }
        Folder& f = a.folders[size_t(in)];
        const std::string key = lower(trim(l.substr(0, eq))), v = trim(l.substr(eq + 1));
        int x = 0;
        if (key == "tab") {
            const int t = tabNamed(lower(v));
            if (t >= 0) f.tab = t;
            else warn(a, rel, at, "tab must be props, vehicles, people, animals or weapons: ignored");
        } else if (key == "title") {
            if (textOk(v, 32)) f.title = v;
            else warn(a, rel, at, "the title must be 1 to 32 plain characters: ignored");
        } else if (key == "parent") {
            if (idOk(v) && v != f.id) f.parent = v;
            else warn(a, rel, at, "parent must be the id of another folder: ignored");
        } else if (key == "order") {
            if (numberIn(v, 0, 999, &x)) f.order = x;
            else warn(a, rel, at, "order must be 0 to 999: ignored");
        } else if (key == "icon") {
            if (numberIn(v, 0, 255, &x)) f.icon = x;
            else warn(a, rel, at, "icon must be 0 to 255: ignored");
        } else if (key == "items") {
            for (const std::string& piece : split(v, ',')) {
                const std::string name = lower(trim(piece));
                if (name.empty()) continue;
                if (f.names.size() >= kMostItems * 4) { warn(a, rel, at, "far more than 256 names in folder " + f.id + ": the rest skipped", true); break; }
                f.names.push_back({name, rel, at});
            }
        } else warn(a, rel, at, "unknown key '" + shownAs(key) + "': skipped");
    }
}
// The names into keys of the menu's own tabs. Only what a tab offers is taken: an addon can't put anything on the menu that isn't on it already.
std::unordered_set<uint64_t> g_offered[kTabs];  // what the tabs have, made once for each round of reading
void resolve(Addon& a) {
    const auto& offered = g_offered;
    for (Folder& f : a.folders) {
        if (!f.parent.empty() && std::none_of(a.folders.begin(), a.folders.end(), [&](const Folder& o) { return o.id == f.parent; }))
            warn(a, f.file, f.line, "parent " + f.parent + " isn't a folder of this addon: ignored"), f.parent.clear();
        bool full = false;
        for (const Name& n : f.names) {
            if (!nameOk(n.name)) { warn(a, n.file, n.line, "'" + shownAs(n.name) + "' isn't a name (a-z, 0-9 and _ only): skipped"); continue; }
            if (isNumber(n.name)) { warn(a, n.file, n.line, "'" + n.name + "' is a number: things are named by their model names, never by numbers: skipped"); continue; }
            const uint64_t key = f.tab == WEAPONS ? uint64_t(joaat(n.name)) : modelKey(n.name);
            if (!offered[f.tab].count(key)) { warn(a, n.file, n.line, "'" + n.name + "' isn't in the " + kTabNames[f.tab] + " tab: skipped"); continue; }
            if (std::find(f.keys.begin(), f.keys.end(), key) != f.keys.end()) continue;  // twice in one folder: once is enough
            if (f.keys.size() >= kMostItems || size_t(a.items) >= kMostItemsAddon) {
                if (!full) warn(a, n.file, n.line, f.keys.size() >= kMostItems ? "more than 256 things in folder " + f.id + ": the rest skipped" : "more than 4096 things in this addon: the rest skipped", true);
                else ++a.skipped;
                full = true;
                continue;
            }
            f.keys.push_back(key);
            ++a.items;
        }
        f.names.clear();
        f.names.shrink_to_fit();
        if (f.keys.empty()) warn(a, f.file, f.line, "folder " + f.id + " has nothing in it that the menu offers: not shown");
    }
}

// ---- All of them ------------------------------------------------------------------------------------------------------------
bool loadOne(const std::wstring& top, const std::string& folder, Addon& a, std::string* why) {
    const std::wstring dir = top + widen(folder) + L"\\";
    a.id = folder;  // for the warnings until addon.txt says it
    if (!idOk(folder)) return *why = "the folder name must be the addon's id: 1 to 32 of a-z, 0-9, - and _", false;
    if (reserved(folder)) return *why = "the id " + folder + " is reserved for Rykers Mod's own addons", false;
    Walk w;
    walk(dir, "", 0, w);
    if (!w.why.empty()) return *why = w.why, false;
    if (!readManifest(dir, a, why)) return false;
    if (a.id != folder) return *why = "the id in addon.txt (" + a.id + ") isn't the folder's name", false;
    std::vector<std::string> lists;
    for (const std::string& f : w.files) {
        const std::string low = lower(f);
        if (low.compare(0, 6, "lists\\") || low.find('\\', 6) != std::string::npos || low.size() < 10 || low.compare(low.size() - 4, 4, ".txt")) continue;
        lists.push_back(f);
    }
    std::sort(lists.begin(), lists.end(), [](const std::string& x, const std::string& y) { return lower(x) < lower(y); });
    for (size_t i = 0; i < lists.size(); ++i) {
        if (i >= kMostListFiles) { warn(a, lists[i], 0, "more than 32 list files: skipped", true); continue; }
        readList(dir, lists[i], a);
    }
    resolve(a);
    return true;
}
uint64_t stampNow() {  // cheap: names, sizes and times only, nothing is opened
    const std::wstring top = root();
    const DWORD at = top.empty() ? INVALID_FILE_ATTRIBUTES : attributes(top);
    if (!isFolder(at)) return 0;
    uint64_t s = 1;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW((top + L"*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
    if (h == INVALID_HANDLE_VALUE) return s;
    int n = 0;
    do {
        std::string name;
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..") || !narrow(d.cFileName, &name)) continue;
        s = stir(stir(s, lower(name)), uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime);
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && idOk(name) && ++n <= int(kMostAddons) * 2) {
            Walk w;
            walk(top + d.cFileName + L"\\", "", 0, w);
            s = stir(s, w.stamp);
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return s;
}
// Reads them all again: at the start, and when the menu opens and the folder has changed since.
void load() {
    g_all.clear();
    g_held.clear();
    g_refused.clear();
    g_readBytes = 0;
    for (auto& o : g_offered) o.clear();
    g_stamp = stampNow();
    const std::wstring top = root();
    const DWORD at = top.empty() ? INVALID_FILE_ATTRIBUTES : attributes(top);
    if (!isFolder(at)) return;  // no addons: nothing changes
    if (isLink(at)) return logf("addons: the addons folder is a link or junction: no addons are read (links are never followed)");
    std::vector<std::string> folders;
    int files = 0, odd = 0, refused = 0;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileExW((top + L"*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
            std::string name;
            if (!narrow(d.cFileName, &name)) { ++odd; continue; }
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { ++files; continue; }
            if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { logf("addons: refused %s: the addon folder is a link or junction (links are never followed)", shownAs(name).c_str()), ++refused; continue; }
            if (folders.size() < 1000) folders.push_back(name);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    if (files) logf("addons: %d file(s) beside the addon folders were left alone: an addon is a folder of its own", files);
    if (odd) logf("addons: %d name(s) with letters other than a-z, 0-9 and plain signs were left alone", odd);
    std::sort(folders.begin(), folders.end());
    for (const int tab : {PROPS, VEHICLES, PEOPLE, ANIMALS, WEAPONS})
        for (const Item& i : g_tabs[tab].items) g_offered[tab].insert(i.key);
    for (const std::string& f : folders) {
        if (g_all.size() >= kMostAddons) { logf("addons: refused %s: there are already 64 addons", shownAs(f).c_str()), ++refused; continue; }
        Addon a;
        std::string why;
        if (!workshop::mayLoad(f, &why)) { logf("addons: not loaded %s: %s", shownAs(f).c_str(), why.c_str()); g_held.push_back({f, why}); continue; }
        bool ok = false;
        try {
            ok = loadOne(top, f, a, &why);
        } catch (...) {
            ok = false, why = "it couldn't be read";
        }
        if (!ok) { logf("addons: refused %s: %s", shownAs(f).c_str(), why.c_str()), ++refused; g_refused.push_back({f, why}); continue; }
        int lists = 0;
        for (const Folder& x : a.folders) lists += !x.keys.empty();
        logf("addons: loaded %s %s (%d lists, %d items, %d skipped)", a.id.c_str(), a.version.c_str(), lists, a.items, a.skipped);
        g_all.push_back(std::move(a));
    }
    logf("addons: %zu loaded, %d refused, from %s", g_all.size(), refused, kWhere);
    size_t lists = 0, items = 0;
    for (const Addon& a : g_all)
        for (const Folder& x : a.folders) lists += !x.keys.empty(), items += x.keys.size();
    if (lists > kMostShownFolders || items > kMostShownItems)
        logf("addons: all addons together have %zu lists and %zu things; the tab Addons shows the first %zu lists and %zu things", lists, items, kMostShownFolders, kMostShownItems);
    for (auto& o : g_offered) o.clear();
}
void look(ULONGLONG t) {  // when the menu opens: read again if something there changed
    if (t - g_looked < 2000 && g_looked) return;
    g_looked = t;
    if (stampNow() != g_stamp) load();
}

// ---- The tab ----------------------------------------------------------------------------------------------------------------
// Like the Favorites tab: copies out of the other tabs, made whenever it is turned to, so what the game doesn't have and No Spoilers count here too.
void show() {
    Tab& t = g_tabs[ADDONS];
    t.items.clear();
    t.cats.clear();
    struct Shown { const Addon* a; const Folder* f; };
    std::vector<Shown> v;
    for (const Addon& a : g_all)
        if (!(a.spoilers && g_noSpoilers))  // its own word: it may give the story away. Shown only with No Spoilers off
            for (const Folder& f : a.folders)
                if (!f.keys.empty()) v.push_back({&a, &f});
    g_shown = false;
    t.checked = 0;
    if (v.empty()) return;  // no addons: nothing to do on each opening
    std::stable_sort(v.begin(), v.end(), [](const Shown& x, const Shown& y) { return x.f->order != y.f->order ? x.f->order < y.f->order : x.a->id != y.a->id ? x.a->id < y.a->id : x.f->id < y.f->id; });
    std::unordered_map<uint64_t, size_t> where[kTabs];
    for (const int tab : {PROPS, VEHICLES, PEOPLE, ANIMALS, WEAPONS})
        for (size_t i = g_tabs[tab].items.size(); i-- > 0;) where[tab][g_tabs[tab].items[i].key] = i;
    std::unordered_set<std::string> used;      // the names on the left so far: two folders with one title get #2, #3 ...
    std::unordered_map<std::string, int> next;  // ... counted on from the last one, so thousands of one title stay quick
    for (const Shown& s : v) {
        if (t.cats.size() >= kMostShownFolders || t.items.size() >= kMostShownItems) break;  // said once in load()
        std::string label = s.f->title;
        if (used.count(label)) {
            int& n = next[s.f->title];
            if (n < 2) n = 2;
            while (used.count(label = s.f->title + " #" + std::to_string(n))) ++n;
            ++n;
        }
        used.insert(label);
        t.cats.push_back(label);
        for (const uint64_t key : s.f->keys) {
            if (t.items.size() >= kMostShownItems) break;
            const auto it = where[s.f->tab].find(key);
            if (it == where[s.f->tab].end()) continue;
            const Item& i = g_tabs[s.f->tab].items[it->second];
            if (!i.ok) continue;
            Item c = i;
            c.cat = int(t.cats.size()) - 1;
            c.from = s.f->tab;
            t.items.push_back(c);
        }
    }
    t.checked = t.items.size();
    g_shown = !t.items.empty();
}
}  // namespace addons
bool tabSoon(int tab) { return tab == FRIENDS ? kCoopSoon : tab == EFFECTS && kEffectsSoon; }  // shown in its place, grey, "Coming soon" on it, and it can't be opened. Another tab that isn't ready: add it here
bool tabOn(int tab) { return tab == FRIENDS ? kCoop || kCoopSoon : tab == EFFECTS ? kEffects_ || kEffectsSoon : tab == ADDONS ? addons::g_shown : tab == MAPS ? mapsTab() : tab != WORKSHOP || workshop::shown(); }  // the tab Addons only when it has something in it, the Workshop always: it says why when nothing can be downloaded
