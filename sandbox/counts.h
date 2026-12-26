// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The checkbox "Autosave: Story Goes On" (docs\SANDBOX.md, 1). Included by sandbox.cpp, before the switch.
//
// Sandbox with the story's real save folder in use: the game saves for real, with everything that is done. Off whenever sandbox starts, never kept.
// SandboxSaves.dll isn't changed for it and knows nothing of it: to the DLL this is "back in the story". That the menu, the keys and the guns stay is
// kept here only (g_phase), so a reload of the add-ons, a crash or closing the game all end in the plain story, with the saves the game itself wrote.
//
// Before the lock opens, each step proven or it stays shut:
//   1. A copy of the whole real save folder in Documents\GTA6 save backups: every file read back and compared, then the folder read once more.
//   2. The save from the way in (the newest autosave) once more in the real folder, in the slot SARC0014 ("the bottom slot" in this file and in saves.cpp),
//      if that slot is free. It isn't at the bottom of what the player sees: the game's list is by date, newest on top, so it stands beside the autosave.
//      Made beside the slot under a name the runner
//      doesn't look at, compared, then put in place with one rename that can't replace anything. A slot in use is left alone.
//   3. "My story save": the DLL's own way back. The player loads a story save, and the DLL opens only for one that is the story's byte for byte.
//      "The world as it is now": only with the way-in save proven in the bottom slot. The DLL's way back is asked for and one of the story's saves is
//      opened for reading, which is what the DLL waits for; nothing is loaded.
// While the lock is on, the DLL sends this process's file calls on the story's folder to the throwaway copy. So the real folder is read and written here
// through ntdll's own calls (raw...), which the DLL doesn't swap. Nothing in the real folder is ever changed or deleted by this file: one folder is added.
namespace menu { extern const uint32_t &kText, &kSand, kSign; uint32_t thin(uint32_t c, uint32_t alpha); }  // style.h
namespace menu {  // countsmenu.h
void countsPutAway(const char* say);
bool countsGuest();
bool countsTogether();
bool countsCoop();
bool countsAnimal();
bool countsClothes();  // outfit.h: Jason's or Lucia's clothes were changed piece by piece in this sandbox
bool countsFlareGun();  // standin.h: the flare gun the tools gave is in the bag
bool countsAtSea();  // places.h
bool countsRacing();
}
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
namespace counts {
using std::wstring;
enum Phase { OFF, ASKED, CHOOSING, PREPARING, TO_STORY, TO_WORLD, ON, LOCKING };
enum { BOX, FROM_STORY, FROM_WORLD };
Phase g_phase = OFF;
unsigned g_tries = 0;  // how often it set out to save for real: ball.h ends with each, even one that fails in the same frame
ULONGLONG g_until = 0;
std::atomic<ULONGLONG> g_wroteAt{0};
bool g_worldSafe = true;   // false: the way-in save can't be put in the bottom slot, so only "my story save" is offered
bool g_slotProven = false; // the real bottom slot holds the way-in save, as long as the lock has not opened since
bool g_reloaded = false;
std::atomic<bool> g_cancel{false};  // the add-on is being taken out: the copy thread stops and is waited for
const wchar_t* const kMark = L"RYKERS_SANDBOX_COUNTS";  // in this process only: so that a reload of the add-ons can say what happened

bool on() { return g_phase == ON || g_phase == LOCKING; }           // the game saves for real
bool holds() { return on() || g_phase == TO_WORLD; }                // the menu and the guns stay though the DLL isn't at "sandbox"
bool playing() { return now().state == SANDBOX_ON || holds(); }     // things may be made
bool choosing() { return g_phase == CHOOSING; }
bool ownWrite(ULONGLONG t) { const ULONGLONG w = g_wroteAt; return w && t - w < 20000; }  // the DLL sees our bottom slot as "another program"

// ---- The real folder, past the lock ----------------------------------------------------------------------------------------
struct UStr { USHORT len, max; wchar_t* buf; };
struct ObjAttr { ULONG size; HANDLE root; UStr* name; ULONG attrs; void* sd; void* qos; };
struct Iosb { void* status; ULONG_PTR info; };
typedef LONG(NTAPI* NtCreate)(HANDLE*, ACCESS_MASK, ObjAttr*, Iosb*, LARGE_INTEGER*, ULONG, ULONG, ULONG, ULONG, void*, ULONG);
typedef LONG(NTAPI* NtSet)(HANDLE, Iosb*, void*, ULONG, int);
constexpr ULONG kOpen = 1, kCreate = 2, kDir = 0x1, kFile = 0x40, kSync = 0x20, kDeleteOnClose = 0x1000;
constexpr ULONG kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
HANDLE rawOpen(const wstring& path, ACCESS_MASK want, ULONG how, ULONG opts, ULONG share = kShareAll) {
    static const NtCreate create = reinterpret_cast<NtCreate>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateFile"));
    wstring p = L"\\??\\" + path;
    if (!create || path.size() < 4 || path[1] != L':' || p.size() > 30000 || path.find(L'/') != wstring::npos || path.find(L"\\..") != wstring::npos) return INVALID_HANDLE_VALUE;
    UStr u{USHORT(p.size() * 2), USHORT(p.size() * 2 + 2), &p[0]};
    ObjAttr o{sizeof o, nullptr, &u, 0x40 /* any case */, nullptr, nullptr};
    Iosb io{};
    HANDLE h = INVALID_HANDLE_VALUE;
    return create(&h, want | SYNCHRONIZE, &o, &io, nullptr, FILE_ATTRIBUTE_NORMAL, share, how, opts | kSync, nullptr, 0) >= 0 ? h : INVALID_HANDLE_VALUE;
}
// Every file below `root` as \folder\file. False: something can't be listed, leads elsewhere (a link), or is too deep or too many.
constexpr int kMaxDepth = 16;
constexpr size_t kMaxEntries = 20000;  // as coopsave.h: a broken or hostile tree never holds this thread without bound
constexpr ULONGLONG kMostBytes = 2ull << 30;  // of all saves together, as coopsave.h
bool rawList(const wstring& root, const wstring& at, std::vector<wstring>* files, std::vector<wstring>* dirs, int depth = 0) {
    if (g_cancel || depth > kMaxDepth) return false;
    const HANDLE h = rawOpen(root + at, FILE_LIST_DIRECTORY, kOpen, kDir);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::vector<char> buf(64 << 10);
    std::vector<wstring> below;
    bool good = true, first = true;
    for (;; first = false) {
        if (g_cancel) { CloseHandle(h); return false; }
        if (!GetFileInformationByHandleEx(h, first ? FileIdBothDirectoryRestartInfo : FileIdBothDirectoryInfo, buf.data(), DWORD(buf.size()))) {
            good = good && GetLastError() == ERROR_NO_MORE_FILES;
            break;
        }
        for (const FILE_ID_BOTH_DIR_INFO* e = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(buf.data());; e = reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(reinterpret_cast<const char*>(e) + e->NextEntryOffset)) {
            if (g_cancel) { CloseHandle(h); return false; }
            const wstring name(e->FileName, e->FileNameLength / 2);
            if (name != L"." && name != L"..") {
                if (e->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) good = false;
                else {
                    if (files->size() + dirs->size() + below.size() >= kMaxEntries) { CloseHandle(h); return false; }
                    if (e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) below.push_back(at + L"\\" + name);
                    else files->push_back(at + L"\\" + name);
                }
            }
            if (!e->NextEntryOffset) break;
        }
    }
    CloseHandle(h);
    if (!good || below.empty()) return good;
    if (depth >= kMaxDepth) return false;
    const size_t from = dirs->size();
    dirs->insert(dirs->end(), below.begin(), below.end());  // all counted before any child is read, as coopsave.h does
    const size_t to = dirs->size();
    for (size_t i = from; i < to; ++i) {
        if (g_cancel) return false;
        const wstring d = (*dirs)[i];
        if (!rawList(root, d, files, dirs, depth + 1)) return false;
    }
    return true;
}
struct Times { FILETIME made, used, written; };
bool readAll(HANDLE h, std::vector<char>* out, Times* when) {  // closes it
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{};
    bool good = GetFileSizeEx(h, &n) && n.QuadPart < (64ll << 20);
    if (good) {
        out->resize(size_t(n.QuadPart));
        DWORD got = 0;
        good = out->empty() || (ReadFile(h, out->data(), DWORD(out->size()), &got, nullptr) && got == out->size());
    }
    if (good && when) good = GetFileTime(h, &when->made, &when->used, &when->written) != 0;
    CloseHandle(h);
    return good;
}
bool writeAll(HANDLE h, const std::vector<char>& d, const Times* when) {  // closes it
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool good = (d.empty() || WriteFile(h, d.data(), DWORD(d.size()), &put, nullptr)) && put == d.size();
    if (good && when) good = SetFileTime(h, &when->made, &when->used, &when->written) != 0;
    good = good && FlushFileBuffers(h);
    CloseHandle(h);
    return good;
}
bool rawRead(const wstring& f, std::vector<char>* out, Times* when = nullptr) { return readAll(rawOpen(f, GENERIC_READ, kOpen, kFile), out, when); }
bool rawWriteNew(const wstring& f, const std::vector<char>& d, const Times* when) { return writeAll(rawOpen(f, GENERIC_WRITE, kCreate, kFile, 0), d, when); }
bool rawMakeDir(const wstring& p) {
    const HANDLE h = rawOpen(p, FILE_LIST_DIRECTORY, kCreate, kDir);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}
bool rawThere(const wstring& p) {
    const HANDLE h = rawOpen(p, FILE_READ_ATTRIBUTES, kOpen, 0);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    return h != INVALID_HANDLE_VALUE;
}
// A folder to a name that isn't there yet. One step for Windows: it is there whole, or not at all.
bool rawRename(const wstring& from, const wstring& to) {
    static const NtSet set = reinterpret_cast<NtSet>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSetInformationFile"));
    const HANDLE h = rawOpen(from, DELETE, kOpen, kDir);
    if (h == INVALID_HANDLE_VALUE || !set) return false;
    const wstring name = L"\\??\\" + to;
    struct NewName { ULONG replace; HANDLE root; ULONG bytes; WCHAR name[1]; };
    std::vector<char> b(offsetof(NewName, name) + name.size() * 2 + 2);
    NewName* n = reinterpret_cast<NewName*>(b.data());
    n->replace = 0;  // never over something
    n->root = nullptr;
    n->bytes = ULONG(name.size() * 2);
    memcpy(n->name, name.data(), n->bytes);
    Iosb io{};
    const bool good = set(h, &io, n, ULONG(b.size()), 10 /* FileRenameInformation */) >= 0;
    CloseHandle(h);
    return good;
}
void rawRemoveOwn(const wstring& p, bool dir) {  // only ever what was made a moment ago, by its full name
    const HANDLE h = rawOpen(p, DELETE, kOpen, (dir ? kDir : kFile) | kDeleteOnClose);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

typedef std::map<wstring, std::pair<ULONGLONG, ULONGLONG>> Tale;  // file -> size, hash: as the DLL tells them
ULONGLONG hashOf(const char* d, size_t n, ULONGLONG h = 0xcbf29ce484222325ull) {
    for (size_t i = 0; i < n; ++i) h = (h ^ uint8_t(d[i])) * 0x100000001b3ull;
    return h;
}
std::pair<ULONGLONG, ULONGLONG> told(const std::vector<char>& d) { return {d.size(), hashOf(d.data(), d.size())}; }
bool rawTale(const wstring& root, Tale* t, std::vector<wstring>* dirs) {
    std::vector<wstring> files;
    dirs->clear();
    t->clear();
    if (g_cancel || !rawList(root, L"", &files, dirs)) return false;
    ULONGLONG total = 0;
    for (const wstring& f : files) {
        if (g_cancel) return false;
        std::vector<char> d;
        if (!rawRead(root + f, &d)) return false;
        if (d.size() > kMostBytes - total) return false;
        total += d.size();
        (*t)[f] = told(d);
    }
    return true;
}

// ---- Where ------------------------------------------------------------------------------------------------------------------
wstring env(const wchar_t* name) {
    wchar_t e[600];
    const DWORD n = GetEnvironmentVariableW(name, e, 600);
    return n && n < 600 ? wstring(e, n) : wstring();
}
wstring storyDir() {  // as the DLL has it
    return storyFolder();
}
wstring backupsDir() {
    const wstring test = env(L"SANDBOX_TEST_BACKUPS");  // for the test, as in the DLL
    if (!test.empty()) return test;
    return copyplace::folder();
}
bool isDir(const wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
bool makeDirs(const wstring& p) {
    if (isDir(p)) return true;
    const size_t k = p.find_last_of(L'\\');
    if (k == wstring::npos || k < 3 || !makeDirs(p.substr(0, k))) return false;
    return CreateDirectoryW(p.c_str(), nullptr) || isDir(p);
}

void stall(const wchar_t*) {}
// ---- Step 1: the copy in Documents -----------------------------------------------------------------------------------------
// Documents isn't the story's folder, so the ordinary calls write there. False: `why` says what couldn't be proven.
bool keepCopy(const wstring& story, const Tale& t, const std::vector<wstring>& dirs, const wstring& end, const char** why) {
    *why = "the disk is nearly full";
    ULONGLONG size = 0;
    for (const auto& f : t) size += f.second.first;
    if (g_cancel) return false;
    if (!copyplace::roomFor(end, size)) return false;
    *why = "the copy in Documents couldn't be made";
    const wstring to = copyplace::unfinished(end);  // this name until it is whole
    if (GetFileAttributesW(end.c_str()) != INVALID_FILE_ATTRIBUTES || GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES || !makeDirs(to)) return false;
    for (const wstring& d : dirs)
        if (g_cancel || !makeDirs(to + d)) return false;
    for (const auto& f : t) {
        if (g_cancel) return false;
        std::vector<char> d, back;
        Times when;
        *why = "a save couldn't be read";
        if (!rawRead(story + f.first, &d, &when) || told(d) != f.second) return false;
        if (g_cancel) return false;
        *why = "the copy in Documents couldn't be written (is the disk full?)";
        if (!writeAll(CreateFileW((to + f.first).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr), d, &when)) return false;
        stall(L"copying");
        if (g_cancel) return false;
        *why = "the copy in Documents isn't the same as your saves";
        if (!readAll(CreateFileW((to + f.first).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr), &back, nullptr) || back != d) return false;
    }
    *why = "the copy in Documents couldn't get its name: another program is using it";
    if (g_cancel) return false;
    return copyplace::finish(to, end, &g_cancel);
}

// ---- Step 2: the way-in save in the real bottom slot -------------------------------------------------------------------------
// The newest whole version of a save, e.g. \0009...\0000...\SARC0015~hash\v12: as the DLL picks it.
wstring newest(const Tale& t, const wchar_t* name) {
    wstring best;
    unsigned long top = 0;
    for (const auto& f : t) {
        const size_t at = f.first.find(wstring(L"\\") + name + L"~"), v = f.first.find(L"\\v", at == wstring::npos ? 0 : at);
        if (at == wstring::npos || v == wstring::npos) continue;
        const size_t end = f.first.find(L'\\', v + 1);
        wchar_t* stop = nullptr;
        const unsigned long n = wcstoul(f.first.c_str() + v + 2, &stop, 10);
        if (end == wstring::npos || stop != f.first.c_str() + end || f.first.compare(end, wstring::npos, L"\\manifest") || n <= top) continue;
        if (!t.count(f.first.substr(0, end) + L"\\0") || !t.count(f.first.substr(0, end) + L"\\1")) continue;
        top = n;
        best = f.first.substr(0, end);
    }
    return best;
}
bool sameStart(const wstring& s, const wstring& start) { return s.size() >= start.size() && CompareStringOrdinal(s.c_str(), int(start.size()), start.c_str(), int(start.size()), TRUE) == CSTR_EQUAL; }
// The autosave's own list of what is in it, under the bottom slot's name. Empty: it isn't as expected.
std::vector<char> slotManifest(const std::vector<char>& m) {
    std::vector<std::string> s;
    for (size_t at = 0; at < m.size();) {
        uint32_t n = 0;
        if (m.size() - at < 4) return {};
        memcpy(&n, m.data() + at, 4);
        if (n > 300 || m.size() - at - 4 < n) return {};
        s.emplace_back(m.data() + at + 4, n);
        at += 4 + n;
    }
    if (s.size() != 4 || s[0] != "SARC0015") return {};  // the name, the name shown, and the two parts: files 0 and 1
    s[0] = s[1] = "SARC0014";
    std::vector<char> out;
    for (const std::string& x : s) {
        const uint32_t n = uint32_t(x.size());
        out.insert(out.end(), reinterpret_cast<const char*>(&n), reinterpret_cast<const char*>(&n) + 4);
        out.insert(out.end(), x.begin(), x.end());
    }
    return out;
}
enum Slot { SLOT_NONE = -1, SLOT_USED = 0, SLOT_MADE = 1, SLOT_WAS = 2, SLOT_FAILED = -2 };  // NONE: no autosave to put there. WAS: it holds the way-in save already
Slot bottomSlot(const wstring& story, const Tale& t, const std::vector<wstring>& dirs, Tale* added) {
    if (g_cancel) return SLOT_FAILED;
    const wstring a = newest(t, L"SARC0015");
    if (a.empty()) return SLOT_NONE;
    const wstring parent = a.substr(0, a.find(L"\\SARC0015~")), slot = parent + L"\\SARC0014~";
    bool used = false;
    for (const wstring& d : dirs) used |= sameStart(d, slot);
    for (const auto& f : t) used |= sameStart(f.first, slot);
    if (used) {
        const wstring b = newest(t, L"SARC0014");
        return !b.empty() && t.at(b + L"\\0") == t.at(a + L"\\0") && t.at(b + L"\\1") == t.at(a + L"\\1") ? SLOT_WAS : SLOT_USED;
    }
    std::vector<char> d0, d1, m;
    Times w0, w1;
    if (!rawRead(story + a + L"\\0", &d0, &w0) || !rawRead(story + a + L"\\1", &d1, &w1) || !rawRead(story + a + L"\\manifest", &m)) return SLOT_FAILED;
    if (told(d0) != t.at(a + L"\\0") || told(d1) != t.at(a + L"\\1") || told(m) != t.at(a + L"\\manifest")) return SLOT_FAILED;  // what is in the copy in Documents
    const std::vector<char> sm = slotManifest(m);
    if (sm.empty()) return SLOT_FAILED;
    wchar_t name[40], temp[80];
    swprintf(name, 40, L"\\SARC0014~%016llx", hashOf("SARC0014", 8));  // the runner's folder name: the save's name and a hash of it
    swprintf(temp, 80, L"\\sandbox-bottom-%lu-%llu.tmp", GetCurrentProcessId(), GetTickCount64());  // a dot and no ~: the runner passes it by
    const wstring stage = story + parent + temp, to = story + parent + name;
    if (g_cancel || rawThere(to) || !rawMakeDir(stage)) return SLOT_FAILED;
    std::vector<char> b0, b1, bm;
    bool good = !g_cancel && rawMakeDir(stage + L"\\v1") && rawWriteNew(stage + L"\\v1\\0", d0, &w0) && rawWriteNew(stage + L"\\v1\\1", d1, &w1) && rawWriteNew(stage + L"\\v1\\manifest", sm, nullptr);
    good = good && !g_cancel && rawRead(stage + L"\\v1\\0", &b0) && rawRead(stage + L"\\v1\\1", &b1) && rawRead(stage + L"\\v1\\manifest", &bm) && b0 == d0 && b1 == d1 && bm == sm;
    stall(L"staged");
    good = good && !g_cancel && rawRename(stage, to);
    stall(L"renamed");
    if (!good) {  // our own half-made folder goes again, by the names just given
        for (const wchar_t* f : {L"\\v1\\0", L"\\v1\\1", L"\\v1\\manifest"}) rawRemoveOwn(stage + f, false);
        rawRemoveOwn(stage + L"\\v1", true);
        rawRemoveOwn(stage, true);
        return SLOT_FAILED;
    }
    (*added)[parent + name + L"\\v1\\0"] = told(d0);
    (*added)[parent + name + L"\\v1\\1"] = told(d1);
    (*added)[parent + name + L"\\v1\\manifest"] = told(sm);
    return SLOT_MADE;
}

// ---- Getting ready, on a thread of its own -----------------------------------------------------------------------------------
struct Ready {
    bool ok = false, went = false;  // went: the DLL was asked for its way back
    Slot slot = SLOT_NONE;
    int files = 0;
    const char* why = "";
    wstring content;  // one of the story's saves, for the world as it is now
};
Ready g_ready;
std::atomic<bool> g_working{false}, g_done{false}, g_abandoned{false};
int g_choice = FROM_STORY;
HANDLE g_thread = nullptr;

Ready getReady(int choice) {
    Ready r;
    if (g_cancel) return r.why = "cancelled", r;
    const wstring story = storyDir(), docs = backupsDir();
    r.why = "the save folder or Documents wasn't found";
    if (story.empty() || docs.empty()) return r;
    Tale t, after;
    std::vector<wstring> dirs, dirs2;
    r.why = "your save folder couldn't be read";
    if (g_cancel || !rawTale(story, &t, &dirs) || t.empty()) return r;
    r.why = "a save was half written: try again in a moment";
    for (const wstring& d : dirs)
        if (d.size() > 4 && !d.compare(d.size() - 4, 4, L".new")) return r;
    if (g_cancel) return r.why = "cancelled", r;
    r.files = int(t.size());
    SYSTEMTIME n;
    GetLocalTime(&n);
    wchar_t stamp[80];
    swprintf(stamp, 80, L"\\%04d-%02d-%02d %02d%02d%02d before autosave on (Vodka)", n.wYear, n.wMonth, n.wDay, n.wHour, n.wMinute, n.wSecond);
    wstring to = docs + stamp;
    for (wchar_t more = L'b'; more <= L'f' && GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES; ++more) to = docs + stamp + L" " + more;  // a second one in the same second
    if (!keepCopy(story, t, dirs, to, &r.why)) return r;
    if (g_cancel) return r.why = "cancelled", r;
    r.why = "your saves changed while they were copied: try again";
    if (!rawTale(story, &after, &dirs2) || after != t) return r;
    if (g_cancel) return r.why = "cancelled", r;
    Tale added;
    r.slot = bottomSlot(story, t, dirs, &added);
    r.why = "a second copy of your last autosave couldn't be made";
    if (r.slot == SLOT_FAILED) return r;
    if (g_cancel) return r.why = "cancelled", r;
    if (r.slot == SLOT_MADE) g_wroteAt = GetTickCount64();
    Tale now = t;
    now.insert(added.begin(), added.end());
    r.why = "your save folder isn't as expected after your last autosave was copied";
    if (!rawTale(story, &after, &dirs2) || after != now) return r;
    if (g_cancel) return r.why = "cancelled", r;
    r.ok = true;
    r.why = "";
    const wstring a = newest(t, L"SARC0015");
    if (!a.empty()) r.content = story + a + L"\\0";
    if (choice == FROM_WORLD && r.slot != SLOT_MADE && r.slot != SLOT_WAS) return r;  // not safe: asked again, for the story save only
    r.went = g_saves.go(SANDBOX_GO_BACK) != 0;
    return r;
}
DWORD WINAPI readyThread(void*) {
    g_ready = getReady(g_choice);
    g_done = true;
    return 0;
}

// ---- The box and the two choices ---------------------------------------------------------------------------------------------
void mark(bool is) { SetEnvironmentVariableW(kMark, is ? L"1" : nullptr); }
void to(Phase p, ULONGLONG until = 0) {
    if (p != g_phase) logf("autosave box: %d -> %d", g_phase, p);
    mark(p == ON || p == LOCKING);
    if (p > CHOOSING) ++g_tries;
    g_phase = p;
    g_until = until;
}
const char* notOffered(const SandboxInfo& i) {  // null: it can be turned on now
    if (i.state != SANDBOX_ON || i.busy) return "Autosave: only in sandbox, and not while it is switching";
    if (menu::countsCoop()) return "Turn Co-op In Story off first: the two don't go together";
    if (menu::countsGuest()) return "Autosave isn't for guests: this is your friend's world, so your own story can't go on in it";
    if (menu::countsTogether()) return "Autosave isn't for playing together: what friends make would stand in your story. Stop hosting first, or use Co-op In Story";
    if (menu::countsRacing()) return RACE_TEXT("Finish the race first, or stop it: Options > Races");
    if (const char* why = notNow()) return why;
    if ((kMaps_ || kPlaces_) && menu::countsAtSea()) return kPlaces_ ? "Go back to land first (Options > Places > Go Back): your story must never be saved out at sea" : "Leave the map first (Maps > Leave Map): your story must never be saved out at sea";
    return nullptr;
}
void turnOff(const char* say) {
    if (!g_saves.go || !g_saves.go(SANDBOX_GO_IN)) return notify("Autosave is still ON, the game is busy: click it again in a moment");
    to(LOCKING);
    notify(say);
}
void click(int what) {
    if (g_abandoned) return notify("Autosave is off until the game is restarted: its last copy thread didn't stop in time");
    const ULONGLONG t = GetTickCount64();
    const SandboxInfo i = now();
    if (g_phase == PREPARING || g_phase == TO_WORLD || g_phase == LOCKING) return notify("Autosave: one moment");
    if (g_phase == TO_STORY) return notify("Autosave comes on once you've loaded your story save. To stay locked instead: F4 > Addons > Sandbox > Stay In Sandbox");
    if (g_phase == ON) {
        if (what != BOX) return notify("Autosave is on already");
        return turnOff("Autosave off: locking your story saves again...");
    }
    if (const char* why = notOffered(i)) { to(OFF); return notify(why); }
    if (what == BOX) {
        if (g_phase == ASKED && t < g_until) {
            g_worldSafe = true;
            to(CHOOSING, t + 60000);
            return notify("Where should your story go on from? Click one: From My Story Save (best: what you did in sandbox is dropped) or From The World As It Is Now");
        }
        to(ASKED, t + kAskMs);
        return notify("From now on the game saves for real, with everything you do. Click once more to turn it on");
    }
    if (g_phase != CHOOSING || t >= g_until) { to(OFF); return notify("Click Autosave first: it asks before anything is turned on"); }
    if (what == FROM_WORLD && !g_worldSafe) return notify("The world as it is now can't be kept safely. Click From My Story Save instead");
    if (what == FROM_WORLD && menu::countsAnimal()) return notify("Be yourself first: Creature Puppet > Back To Yourself. A save as an animal might not load");
    if (what == FROM_WORLD && menu::countsClothes()) return notify("Clothes were changed one piece at a time in this sandbox: only From My Story Save. A save with them might not load");
    if (what == FROM_WORLD && menu::countsFlareGun()) return notify("The flare gun the tools gave you would stay in your story. Click From My Story Save instead");
    if (g_working.exchange(true)) return notify("Autosave: one moment");
    g_choice = what;
    g_done = false;
    g_cancel = false;
    if (g_thread) CloseHandle(g_thread);
    g_thread = CreateThread(nullptr, 0, readyThread, nullptr, 0, nullptr);
    if (!g_thread) { g_working = false; to(OFF); return notify("Autosave stays off: the game is out of threads"); }
    to(PREPARING);
    notify("Autosave: copying your saves to Documents first...");
}
void stayOff(const char* why) {
    char m[300];
    snprintf(m, sizeof m, "Autosave stays OFF: %s. Your story saves are locked away as before", why);
    to(OFF);
    notify(m);
}
// The * key and "Back To Story Mode". True: it was ours.
bool press() {
    static ULONGLONG asked = 0;
    const ULONGLONG t = GetTickCount64();
    if (g_phase == PREPARING || g_phase == TO_WORLD || g_phase == LOCKING) return notify("Sandbox: one moment"), true;
    if (g_phase != ON) return false;
    if (t >= asked) {
        asked = t + kAskMs;
        return notify("Leave sandbox and play on? Your story goes on from here and keeps saving; what you made is removed. Press * again for yes. (To lock your saves instead: untick Autosave)"), true;
    }
    asked = 0;
    menu::countsPutAway(nullptr);
    to(OFF);
    return notify("You're in story mode, from where you are. Saving is on as ever"), true;
}
// What sandbox.cpp would say about the DLL's new state, when it is ours to say.
bool quiet(int state, int was) {
    if (g_phase == TO_WORLD) return state == SANDBOX_WAITING || state == SANDBOX_STORY;
    if (g_phase == TO_STORY) return state == SANDBOX_STORY && was == SANDBOX_WAITING;
    if (g_phase == LOCKING) return state == SANDBOX_ON || state == SANDBOX_STORY;
    return false;
}
void nowOn(const char* from) {
    char m[300];
    snprintf(m, sizeof m, "Autosave is ON: this counts. Your story goes on from %s and is saved for real, with everything you do. Untick it to lock your saves again", from);
    g_slotProven = false;
    to(ON);
    notify(m);
}
void tick(const SandboxInfo& i, ULONGLONG t) {
    static ULONGLONG deadline = 0, retry = 0;
    static bool waited = false;
    if (g_reloaded) {
        g_reloaded = false;
        if (i.state == SANDBOX_STORY) notify("The add-ons were reloaded: sandbox is off and your story goes on, saving as ever. What you made was put away");
    }
    if (i.state == SANDBOX_STORY && !holds() && g_phase != TO_STORY) g_slotProven = false;  // the game saves in the real folder again
    switch (g_phase) {
        case OFF: break;
        case ASKED:
        case CHOOSING:
            if (t >= g_until || i.state != SANDBOX_ON) to(OFF);
            break;
        case PREPARING: {
            if (!g_done) break;
            g_working = false;
            const Ready r = g_ready;
            logf("autosave box: ready %d, %d files copied, slot 14 %d, asked %d: %s", r.ok, r.files, r.slot, r.went, r.why);
            if (!r.ok) return stayOff(r.why);
            g_slotProven = r.slot == SLOT_MADE || r.slot == SLOT_WAS;
            if (g_choice == FROM_WORLD && !g_slotProven) {
                g_worldSafe = false;
                to(CHOOSING, t + 60000);
                return notify(r.slot == SLOT_USED ? "The world as it is now can't be kept safely: the save slot for a copy of your last autosave is in use, so there would be no save from before. From My Story Save still works: click it"
                                                  : "The world as it is now can't be kept safely: there is no autosave from before. From My Story Save still works: click it");
            }
            if (!r.went) return stayOff("the game was busy, try again");
            waited = false;
            deadline = t + 45000;
            if (g_choice == FROM_WORLD && menu::countsAtSea()) {  // never the world as it is now with you out at sea
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff("you are out at sea: go back to land first");
            }
            if (g_choice == FROM_WORLD) {
                to(TO_WORLD);
                return notify("Autosave: your saves are copied. Opening your story for the world as it is now...");
            }
            to(TO_STORY);
            if (!g_slotProven) notify(r.slot == SLOT_USED ? "The save slot for a copy of your last autosave is in use and was left alone. A copy of all your saves is in Documents > GTA6 save backups"
                                                          : "There was no autosave to copy. A copy of all your saves is in Documents > GTA6 save backups");
            break;
        }
        case TO_STORY:  // sandbox.cpp shows what to do; the DLL opens for a story save only
            if (i.busy) break;
            if (i.state == SANDBOX_WAITING) waited = true;
            else if (i.state == SANDBOX_STORY && waited) nowOn("the save you loaded");
            else if (i.state == SANDBOX_ON) waited ? to(OFF) : stayOff(i.said);  // stayed after all, or the DLL couldn't get ready
            else to(OFF);
            break;
        case TO_WORLD: {
            if (i.state == SANDBOX_STORY && waited) return nowOn("the world as it is now");
            if (i.busy) break;
            if (i.state == SANDBOX_ON && !waited) return stayOff(i.said);  // the DLL couldn't get ready
            if (i.state != SANDBOX_WAITING) { to(OFF); break; }
            if (t >= deadline) {
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff("the lock didn't open in time");
            }
            if (waited) break;
            if (menu::countsAnimal() || menu::countsClothes()) {  // asked again at the last moment: this world is what gets saved
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff(menu::countsAnimal() ? "you're an animal just now" : "clothes were changed one piece at a time");
            }
            if (menu::countsFlareGun()) {  // the tools' flare gun came into the bag meanwhile
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff("the flare gun the tools gave you would stay in your story");
            }
            // Through the DLL, as the game would: it leads to the fresh copy of the story, and the DLL sees one of the story's saves read.
            std::vector<char> d;
            if (!readAll(CreateFileW(g_ready.content.c_str(), GENERIC_READ, kShareAll, nullptr, OPEN_EXISTING, 0, nullptr), &d, nullptr)) {
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff("the save from before couldn't be read");
            }
            const int r = g_saves.loaded();
            logf("autosave box: asked the lock to open: %d", r);
            if (r == 1) waited = true;
            else if (r < 0) {
                g_saves.go(SANDBOX_GO_STAY);
                return stayOff("the lock wouldn't open, to be safe");
            }
            break;
        }
        case ON:
            if (i.state != SANDBOX_STORY) { to(OFF); break; }  // locked by another way: plain sandbox
            if (menu::countsGuest() && t >= retry) {  // not offered to a guest, so not kept by one either
                retry = t + 5000;
                turnOff("You joined a friend: autosave is off again, locking your story saves...");
            }
            break;
        case LOCKING:
            if (i.busy || i.state == SANDBOX_LOCKING) break;
            if (i.state == SANDBOX_ON) {
                to(OFF);
                notify("Autosave is OFF: from here on nothing counts again. Your story stays at its last save, locked away");
            } else {
                char m[300];
                snprintf(m, sizeof m, "Autosave is still ON: your saves couldn't be locked (%s). Click it again", i.said);
                to(ON);
                notify(m);
            }
            break;
    }
}
// The sign at the top. True: it was ours to show.
bool sign(const SandboxInfo& i, bool clean) {
    if (!holds()) return false;
    if (clean) return true;
    if (g_phase == TO_WORLD) return drawText("SANDBOX...", .5f, .012f, .022f, menu::kSign, 1), true;
    drawRect(.36f, .008f, .28f, .058f, 0x3A0A0AD8u);
    drawRect(.36f, .008f, .28f, .003f, 0xFF5050FFu);
    drawText(g_phase == LOCKING ? "SANDBOX  locking your saves..." : "SANDBOX  SAVING FOR REAL", .5f, .014f, .024f, 0xFF6060FFu, 1);
    drawText(g_phase == LOCKING ? "Until it is locked, this still counts" : "Everything you do counts and is saved in your story", .5f, .042f, .017f, menu::kText, 1);
    return true;
}
void keepCode() {  // a file call still running after the wait: keep our code mapped, so it never returns into unloaded code
    HMODULE m = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&g_cancel), &m)) return;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&g_cancel), &m) && m) {
        wchar_t path[600];
        const DWORD n = GetModuleFileNameW(m, path, 600);
        if (n && n < 600) LoadLibraryW(path);
    }
}
constexpr DWORD kStopWait = 2000, kStopAfterCancel = 6000;  // ms: 8 s in all, over copyplace::finish's whole 5 s retry (which also stops on g_cancel at once)
void stop() {  // the add-on is taken out (Insert): not while its thread still runs in it
    if (g_abandoned) return;
    g_cancel = true;
    bool joined = true;
    if (g_thread) {
        DWORD w = WaitForSingleObject(g_thread, kStopWait);
        if (w == WAIT_TIMEOUT) {
            CancelSynchronousIo(g_thread);  // a file call that is holding the thread: let it come back early
            w = WaitForSingleObject(g_thread, kStopAfterCancel);
        }
        if (w != WAIT_OBJECT_0) {  // still in a file call: never free its code or hand the module to an unloader
            g_abandoned = true;
            g_cancel = true;  // stays set: the old thread must never see it cleared
            to(OFF);          // and this state stays settled across a reload of the pinned module
            g_working = false;
            g_done = false;
            keepCode();
            joined = false;
        }
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
    if (joined) {
        g_working = false;
        g_done = false;
    }
}
void start() {  // the add-on begins: off, whatever was
    g_reloaded = !env(kMark).empty();
    if (g_abandoned) {  // a pinned module keeps its state: never leave the box in a working phase, and never start over the old thread
        to(OFF);
        g_working = false;
        g_done = false;
        return;
    }
    g_cancel = false;
    g_working = false;
    g_done = false;
    mark(false);
}
}  // namespace counts
