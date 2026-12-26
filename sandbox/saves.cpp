// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// SandboxSaves.dll: while sandbox mode is on, the game saves and loads in a throwaway copy of the save folder.
//
// Vodka loads every .dll of the mods folder before the game starts. It keeps each save as a folder of its own below
// <data>\7952987A\saves (dataDir(): %LOCALAPPDATA%\larp\data, or where a launcher says) and handles them with ordinary Windows calls, which all end in ntdll's NtCreateFile,
// NtOpenFile, NtSetInformationFile and NtQuery(Full)AttributesFile. Those calls are swapped in the tables of Vodka, kernelbase
// and kernel32 (no code is changed). With the lock off they only look; with the lock on, a path in the story's save folder
// becomes the same path in the copy. Nothing is ever written to the story's folder by this file. Two things make sure of that:
//   near_()   the copy's folder and the one in Documents are looked at for links before anything is made or wiped there: if one of them leads to the
//             story's folder (or holds it, or lies in it), nothing is touched and sandbox stays off
//   leads()   with the lock on, a file or folder of the story that was opened before it (and a folder above it) can't be used to change anything there,
//             and a save folder by any name this file doesn't know is refused as well
// And three for the moment of switching, when the game may be in the middle of a save (it writes v34, then throws v33 away):
//   gate      whatever the game changes in the save folder goes through it. The lock only turns with nobody inside and nothing changed since the copy was
//             compared; a save that wants to begin just then waits those few milliseconds, and then goes whole to one side
//   g_game    the lock only goes on where the game itself was seen to read or write a save: a folder somebody merely looked at may be the wrong one
//   lastOne() once the lock has opened, the game can't delete a version of a story save unless a newer whole one is there. That is Vodka's own rule
//
// The lock is in this process only: a crash, or closing the game, always leaves the story as it was.
// Sandbox.asi asks through SandboxGo / SandboxLoaded and reads SandboxNow. The state lives here because this file stays loaded
// when Insert reloads the add-ons.
#define NOMINMAX
#include <windows.h>
#include <winternl.h>
#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "copyplace.h"
#include "saves.h"

#ifndef STATUS_ACCESS_DENIED
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#endif

namespace {
using std::wstring;
typedef NTSTATUS(NTAPI* CreateFn)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, PLARGE_INTEGER, ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
typedef NTSTATUS(NTAPI* OpenFn)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, ULONG, ULONG);
typedef NTSTATUS(NTAPI* SetFn)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
typedef NTSTATUS(NTAPI* AttrFn)(POBJECT_ATTRIBUTES, PVOID);
typedef VOID(NTAPI* ApcFn)(PVOID, PIO_STATUS_BLOCK, ULONG);
typedef NTSTATUS(NTAPI* WriteFn)(HANDLE, HANDLE, ApcFn, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
typedef NTSTATUS(NTAPI* WriteGatherFn)(HANDLE, HANDLE, ApcFn, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
CreateFn g_create;
OpenFn g_open;
SetFn g_set;
AttrFn g_attr, g_full;
WriteFn g_write;
WriteGatherFn g_gather;

wstring g_dir;                      // the mods folder
wstring g_story, g_room;            // <data>\7952987A\saves and %LOCALAPPDATA%\larp\sandbox
struct Real { wstring story, room; };  // where the two really are, if a link or a short name is on the way; without the prefix of long paths
std::atomic<const Real*> g_real{nullptr};  // a new one for each change, the old one is left: any thread may be reading it
wchar_t g_to[2][600];               // where the story's folder leads to: two, so that a fresh copy is switched to at once
std::atomic<int> g_way{-1};         // which of them; -1: the lock is off
std::atomic<int> g_state{SANDBOX_STORY};
std::atomic<int> g_seen{0}, g_turned{0}, g_denied{0};  // calls on the story's folder; of those sent to the copy; refused
std::atomic<ULONGLONG> g_wrote{0};  // the last time the game changed something there
std::atomic<int> g_writes{0}, g_madeAt{0};  // how often; and how often when the copy was last made new
std::atomic<int> g_hooks{0}, g_writeHooks{0}, g_gatherHooks{0};
std::atomic<DWORD> g_storySerial{0};  // volume of the story's saves; handles on other volumes can't be in them
enum { GAME_NOWHERE, GAME_HERE, GAME_ELSEWHERE };
std::atomic<int> g_game{GAME_NOWHERE};  // where the game itself last read or wrote what is in a save: in g_story, or in another save folder
std::atomic<bool> g_watch{false};   // the lock was asked for at least once: from then on changes through open handles count too
std::atomic<bool> g_after{false};   // it has opened at least once: lastOne() looks at what is deleted
HANDLE g_mine = nullptr;            // larp\sandbox is this game's: a second game on the same PC keeps its hands off
// Our own file work goes where it says. Not a thread_local: Windows also uses its file calls on bare threads of its loader, which have
// no such storage, and reading one there crashed the game at the start (0.1). A slot from TlsAlloc is there on every thread.
DWORD g_slot = TLS_OUT_OF_INDEXES;
bool ours() {
    const DWORD e = GetLastError();  // TlsGetValue clears it
    const bool is = g_slot != TLS_OUT_OF_INDEXES && TlsGetValue(g_slot) != nullptr;
    SetLastError(e);
    return is;
}
struct Ours {
    void* const was;
    explicit Ours(bool on = true) : was(TlsGetValue(g_slot)) { TlsSetValue(g_slot, reinterpret_cast<void*>(intptr_t(on))); }
    ~Ours() { TlsSetValue(g_slot, was); }
};

// The gate: see the top. Inside is whoever is changing something in the save folder just now, from before it is told where to go until Windows has done it.
std::atomic<int> g_inside{0}, g_hold{0}, g_waiting{0};
std::atomic<DWORD> g_holder{0};     // the thread that turns the lock: it tries the lock out as the game would, and must not wait for itself
struct Pass {
    bool in = false;
    void enter() {
        if (in || g_holder == GetCurrentThreadId()) return;
        for (bool said = false;; Sleep(1)) {
            ++g_inside;
            if (!g_hold) { if (said) --g_waiting; in = true; return; }
            --g_inside;
            if (!said) ++g_waiting, said = true;
        }
    }
    ~Pass() { if (in) --g_inside; }
};
struct Hold {
    bool good = false;
    int was = 0;
    explicit Hold(DWORD most = 3000) {
        was = g_hold.exchange(1);
        for (const ULONGLONG end = GetTickCount64() + most; !(good = g_inside == 0) && GetTickCount64() < end;) Sleep(1);
        if (good) g_holder = GetCurrentThreadId();
        else g_hold = was;  // could not shut the gate: give it back as it was (openNow keeps 2)
    }
    ~Hold() { if (good) g_holder = 0, g_hold = was; }
    Hold(const Hold&) = delete;
};

SRWLOCK g_lock = SRWLOCK_INIT;      // g_said, g_tale, g_reads
char g_said[300] = "";
struct Read { wstring file; bool story; };
std::vector<Read> g_reads;          // save files whose content the game read since the copy was made new
typedef std::map<wstring, std::pair<ULONGLONG, ULONGLONG>> Tale;  // file -> size, hash
Tale g_tale;                        // the story's saves when the lock went on
wstring g_else;                     // the other save folder, if the game uses one

void say(const char* fmt, ...) {
    char b[600];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    AcquireSRWLockExclusive(&g_lock);
    snprintf(g_said, sizeof g_said, "%s", b);
    if (size_t n = strlen(g_said); n == sizeof g_said - 1) {  // cut: not in the middle of a letter
        while (n && (g_said[n - 1] & 0xC0) == 0x80) --n;
        if (n && (g_said[n - 1] & 0x80)) --n;
        g_said[n] = 0;
    }
    ReleaseSRWLockExclusive(&g_lock);
    const Ours o;
    if (FILE* f = _wfopen((g_dir + L"SandboxSaves.log").c_str(), L"a")) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        fprintf(f, "[%02d:%02d:%02d] %s\n", t.wHour, t.wMinute, t.wSecond, b);
        fclose(f);
    }
}

std::string shown(const wstring& p) {  // a folder in a message: its end, if it is long
    const wstring s = p.size() > 90 ? L"..." + p.substr(p.size() - 87) : p;
    char b[400];
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), int(s.size()), b, sizeof b, nullptr, nullptr);
    return std::string(b, size_t(std::max(n, 0)));
}

// ---- The game's calls ---------------------------------------------------------------------------------------------------
const wchar_t* under(const wchar_t* s, size_t n, const wstring& dir, size_t* rest) {
    const size_t k = dir.size();
    if (!k || n < k || (n > k && s[k] != L'\\')) return nullptr;
    if (CompareStringOrdinal(s, int(k), dir.c_str(), int(k), TRUE) != CSTR_EQUAL) return nullptr;  // no C runtime: any thread comes by here
    *rest = n - k;
    return s + k;
}
void bare(const wchar_t** s, size_t* n) {
    for (const wchar_t* p : {L"\\??\\", L"\\\\?\\"})
        if (*n >= 4 && !wmemcmp(*s, p, 4)) { *s += 4; *n -= 4; return; }
}
// \\?\Volume{GUID}\... -> the drive letter it is mounted at, if any.
bool volumeDrive(const wchar_t* s, size_t n, wstring* out) {
    if (n < 8 || CompareStringOrdinal(s, 7, L"Volume{", 7, TRUE) != CSTR_EQUAL) return false;
    size_t close = 7;
    while (close < n && s[close] != L'}') ++close;
    if (close >= n) return false;
    const size_t vlen = close + 1;
    if (vlen < n && s[vlen] != L'\\') return false;
    for (wchar_t d = L'A'; d <= L'Z'; ++d) {
        wchar_t vol[600];
        const wchar_t root[4] = {d, L':', L'\\', 0};
        if (!GetVolumeNameForVolumeMountPointW(root, vol, 600)) continue;
        size_t vl = wcslen(vol);
        while (vl && vol[vl - 1] == L'\\') --vl;
        if (vl < 4 || CompareStringOrdinal(vol, 4, L"\\\\?\\", 4, TRUE) != CSTR_EQUAL) continue;
        if (vl - 4 != vlen || CompareStringOrdinal(vol + 4, int(vlen), s, int(vlen), TRUE) != CSTR_EQUAL) continue;
        out->assign(1, d);
        out->push_back(L':');
        out->append(s + vlen, n - vlen);
        return true;
    }
    return false;
}
// A path as Windows means it: device prefixes off, "." and ".." worked out, doubled "\" dropped, volume devices turned into drive letters.
// False: a NUL inside, or ".." that climbs above the root.
bool canonical(const wchar_t* s, size_t n, wstring* out) {
    if (!s || !n || wmemchr(s, 0, n)) return false;
    bool prefixed = false;
    if (n >= 4 && (!wmemcmp(s, L"\\??\\", 4) || !wmemcmp(s, L"\\\\?\\", 4) || !wmemcmp(s, L"\\\\.\\", 4))) {
        s += 4;
        n -= 4;
        prefixed = true;
        if (!n) return false;
    }
    wstring uncTmp, volTmp;
    bool mapped = false;
    if (prefixed) {
        if (n >= 4 && CompareStringOrdinal(s, 4, L"UNC\\", 4, TRUE) == CSTR_EQUAL) {
            uncTmp = L"\\\\";
            uncTmp.append(s + 4, n - 4);
            s = uncTmp.c_str();
            n = uncTmp.size();
            mapped = true;
        } else if (volumeDrive(s, n, &volTmp)) {
            s = volTmp.c_str();
            n = volTmp.size();
            mapped = true;
        } else if (n >= 7 && CompareStringOrdinal(s, 7, L"Volume{", 7, TRUE) == CSTR_EQUAL) {
            *out = L"\\\\?\\" + wstring(s, n);  // a volume with no drive letter: keep it openable
            return true;
        }
    }
    if (prefixed && !mapped) {
        const bool drive = n >= 2 && s[1] == L':';
        const bool global = n >= 10 && CompareStringOrdinal(s, 10, L"GLOBALROOT", 10, TRUE) == CSTR_EQUAL;
        if (!drive && !global) {  // a pipe or another device, not a file path
            *out = L"\\\\.\\" + wstring(s, n);
            return true;
        }
    }
    const bool unc = n >= 2 && s[0] == L'\\' && s[1] == L'\\';
    bool rooted = !unc && s[0] == L'\\';
    std::vector<std::pair<const wchar_t*, size_t>> seg;
    seg.reserve(8);
    size_t i = unc ? 2 : rooted ? 1 : 0;
    while (i < n) {
        while (i < n && s[i] == L'\\') ++i;
        if (i >= n) break;
        const size_t a = i;
        while (i < n && s[i] != L'\\') ++i;
        const wchar_t* p = s + a;
        const size_t k = i - a;
        if (k == 1 && p[0] == L'.') continue;
        if (k == 2 && p[0] == L'.' && p[1] == L'.') {
            const size_t keep = unc ? 2 : rooted ? 1 : (!seg.empty() && seg[0].second == 2 && seg[0].first[1] == L':') ? 1 : 0;
            if (seg.size() <= keep) return false;
            seg.pop_back();
            continue;
        }
        seg.push_back({p, k});
    }
    if (!seg.empty() && seg[0].second == 10 && CompareStringOrdinal(seg[0].first, 10, L"GLOBALROOT", 10, TRUE) == CSTR_EQUAL) {
        seg.erase(seg.begin());
        rooted = true;
    }
    if (seg.empty()) {
        if (!rooted && !unc) return false;
        *out = unc ? L"\\\\" : L"\\";
        return true;
    }
    wstring r;
    if (unc) r = L"\\\\";
    else if (rooted) r = L"\\";
    for (size_t j = 0; j < seg.size(); ++j) {
        if (j) r += L'\\';
        r.append(seg[j].first, seg[j].second);
    }
    if (!unc && !rooted && seg.size() == 1 && seg[0].second == 2 && seg[0].first[1] == L':') r += L'\\';
    if (r.size() > 8 && CompareStringOrdinal(r.c_str(), 8, L"\\Device\\", 8, TRUE) == CSTR_EQUAL) {
        for (wchar_t d = L'A'; d <= L'Z'; ++d) {
            const wchar_t drive[3] = {d, L':', 0};
            wchar_t target[1024];
            if (!QueryDosDeviceW(drive, target, 1024)) continue;
            const size_t tl = wcslen(target);
            if (!tl || r.size() < tl || CompareStringOrdinal(r.c_str(), int(tl), target, int(tl), TRUE) != CSTR_EQUAL) continue;
            if (r.size() != tl && r[tl] != L'\\') continue;
            const wstring tail = r.size() == tl ? wstring(L"\\") : r.substr(tl);
            r = wstring(drive) + tail;
            break;
        }
    }
    *out = std::move(r);
    return true;
}
// The part of a path below the story's save folder ("" for the folder itself), by the name we know or the one it really has; null: it isn't there.
const wchar_t* belowBody(const wstring& body, size_t* rest) {
    if (const wchar_t* r = under(body.c_str(), body.size(), g_story, rest)) return r;
    const Real* real = g_real;
    return real ? under(body.c_str(), body.size(), real->story, rest) : nullptr;
}
// ...\7952987A\saves of any kind, and what is below it.
bool savesAnywhere(const wchar_t* s, size_t n) {
    constexpr wchar_t kName[] = L"\\7952987A\\saves";
    constexpr size_t k = 15;
    for (size_t i = 0; i + k <= n; ++i)
        if (s[i] == L'\\' && s[i + 1] == L'7' && (i + k == n || s[i + k] == L'\\') && CompareStringOrdinal(s + i, int(k), kName, int(k), TRUE) == CSTR_EQUAL) return true;
    return false;
}
wstring turned(int way, const wchar_t* rest, size_t n) { return wstring(L"\\??\\") + g_to[way] + wstring(rest, n); }
bool insideCopy(int way, const wstring& path) {
    wstring body;
    size_t rest;
    return canonical(path.c_str(), path.size(), &body) && under(body.c_str(), body.size(), g_to[way], &rest) != nullptr;
}
wstring finalOf(const wstring& p);  // below, under Our own file work
wstring longPath(const wstring& p); // below, an openable form that is not limited to MAX_PATH
// A path we did not know, followed by Windows: does it really lead into the story's saves (short name, link, subst, volume)?
bool leadsToStory(const wstring& body) {
    if (body.compare(0, 4, L"\\\\.\\") == 0) return false;  // a pipe or another device, not a file in the saves
    const DWORD e = GetLastError();
    const Ours o;
    wstring at = body;
    if (at.empty()) return true;
    if (!(at[0] == L'\\' || (at.size() >= 3 && at[1] == L':' && at[2] == L'\\'))) {
        std::vector<wchar_t> b(500);
        DWORD n = GetFullPathNameW(at.c_str(), DWORD(b.size()), b.data(), nullptr);
        if (n >= b.size()) {
            b.resize(n);
            n = GetFullPathNameW(at.c_str(), DWORD(b.size()), b.data(), nullptr);
        }
        if (n && n < b.size()) at.assign(b.data(), n);
    }
    wstring f = finalOf(at);
    if (f.empty() && at.find(L':') == wstring::npos && at.compare(0, 2, L"\\\\") != 0) f = finalOf(L"\\\\?\\" + at);
    SetLastError(e);
    if (f.empty()) return true;  // Windows can't say where it leads: refuse rather than guess
    wstring fb;
    if (!canonical(f.c_str(), f.size(), &fb)) return true;
    if (fb.compare(0, 4, L"\\\\?\\") == 0) fb.erase(0, 4);  // an unmounted volume path matches the bare real path
    size_t rest;
    return belowBody(fb, &rest) || savesAnywhere(fb.c_str(), fb.size());
}

// What an open handle means, or what has `name` below it (it may be a folder above the story's). UNSURE: a save folder we don't know, or Windows can't say.
enum Where { NOT, STORY, COPY, UNSURE };
Where leads(HANDLE h, const wchar_t* name = nullptr, size_t len = 0, wstring* full = nullptr) {
    if (!h) return NOT;
    const DWORD e = GetLastError();
    const Ours o;
    std::vector<wchar_t> p(1200);
    DWORD n = GetFinalPathNameByHandleW(h, p.data(), DWORD(p.size()), FILE_NAME_NORMALIZED);
    if (n >= p.size()) {
        p.resize(33000);
        n = GetFinalPathNameByHandleW(h, p.data(), DWORD(p.size()), FILE_NAME_NORMALIZED);
    }
    bool sure = n && n < p.size(), disk = true;
    if (!sure) {  // a drive without a name of its own, a file that is gone: its path on the drive still tells what it isn't
        disk = GetFileType(h) == FILE_TYPE_DISK;
        std::vector<char> b(sizeof(FILE_NAME_INFO) + 66000);
        n = 0;
        if (disk && GetFileInformationByHandleEx(h, FileNameInfo, b.data(), DWORD(b.size()))) {
            const auto* i = reinterpret_cast<const FILE_NAME_INFO*>(b.data());
            n = i->FileNameLength / 2;
            p.assign(i->FileName, i->FileName + n);
        }
    }
    SetLastError(e);
    if (!disk) return NOT;  // a pipe, a socket
    if (!n) return UNSURE;
    wstring raw(p.data(), n);
    bool composed = false;
    if (len && !sure) return UNSURE;  // only a volume-relative fallback name: with a relative part it can't be placed safely
    if (len) {
        if (name && name[0] == L'\\') raw.assign(name, len);  // the name is whole on its own; the handle isn't its root
        else {
            if (raw.empty() || raw.back() != L'\\') raw += L'\\';
            raw.append(name, len);
            composed = true;
        }
    }
    wstring body;
    if (composed) {  // the relative name may lead through a short name, a link or ".." of its own: where does Windows really put it?
        wstring plain;
        if (!canonical(raw.c_str(), raw.size(), &plain)) return UNSURE;
        wstring real = finalOf(raw);
        if (real.empty()) {  // e.g. "0:$DATA" or "C:sub.txt": resolve the folder it lands in and keep the relative name
            const size_t k = plain.find_last_of(L'\\');
            if (k != wstring::npos && k >= 2 && k + 1 < plain.size()) {
                wstring parent = finalOf(plain.substr(0, k));
                if (!parent.empty()) {
                    if (parent.back() == L'\\') parent.pop_back();
                    real = parent + plain.substr(k);
                }
            }
        }
        if (real.empty()) {
            const bool drive = plain.size() >= 2 && plain[1] == L':', unc = plain.compare(0, 2, L"\\\\") == 0;
            if (!drive && !unc) return UNSURE;
            real = finalOf(plain);
            if (real.empty() && drive) real = finalOf(L"\\\\?\\" + plain);
            if (real.empty() && unc) real = finalOf(L"\\\\?\\UNC\\" + plain.substr(2));
        }
        if (real.empty() || !canonical(real.c_str(), real.size(), &body)) return UNSURE;
        sure = true;
    } else if (!canonical(raw.c_str(), raw.size(), &body)) return UNSURE;
    if (full) *full = body;
    wstring cmp = body;
    if (cmp.compare(0, 4, L"\\\\?\\") == 0) cmp.erase(0, 4);  // an unmounted volume path matches the bare real path
    if (!sure) return UNSURE;  // Windows could not give a full path: refuse rather than guess (a fallback name alone is not enough)
    size_t rest;
    if (belowBody(cmp, &rest)) return STORY;
    const Real* real = g_real;
    if (under(cmp.c_str(), cmp.size(), g_room, &rest) || (real && under(cmp.c_str(), cmp.size(), real->room, &rest))) return COPY;
    return savesAnywhere(cmp.c_str(), cmp.size()) ? UNSURE : NOT;
}

constexpr ACCESS_MASK kWrites = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | FILE_DELETE_CHILD | DELETE | GENERIC_WRITE |
                                GENERIC_ALL | MAXIMUM_ALLOWED | WRITE_DAC | WRITE_OWNER;

// ...\SARC0003~hash\v14\0 is a save's content.
bool isContent(const wchar_t* s, size_t n) {
    return n > 10 && s[n - 2] == L'\\' && s[n - 1] == L'0' && wstring(s, n).find(L"\\SARC") != wstring::npos;
}
bool isNumber(const wchar_t* s, size_t n) {
    for (size_t i = 0; i < n; ++i) if (s[i] < L'0' || s[i] > L'9') return false;
    return n > 0 && n < 18;
}
// ...\<name>~hash\v14\0, or v14.new\1 while it is written: a part of any save, also of the game's own notes ("Player", its settings).
bool isPart(const wchar_t* s, size_t n) {
    const wstring p(s, n);
    const size_t a = p.find_last_of(L'\\'), b = a == wstring::npos || !a ? a : p.find_last_of(L'\\', a - 1), c = b == wstring::npos || !b ? b : p.find_last_of(L'\\', b - 1);
    if (a == wstring::npos || b == wstring::npos || c == wstring::npos || a < b + 2 || !isNumber(s + a + 1, n - a - 1) || p[b + 1] != L'v') return false;
    size_t v = a - b - 2;
    if (v > 4 && !p.compare(a - 4, 4, L".new")) v -= 4;
    return isNumber(s + b + 2, v) && p.find(L'~', c) < b;
}
// Is it the game that calls? Its saves are Vodka's own work, so the program itself is among the callers; an add-on of the mods folder (also started by Vodka) is not.
bool gameCalls() {
    const Ours o;
    void* at[40];
    const USHORT n = CaptureStackBackTrace(1, 40, at, nullptr);
    static const HMODULE program = GetModuleHandleW(nullptr);
    static const HMODULE known[] = {GetModuleHandleW(L"kernelbase.dll"), GetModuleHandleW(L"kernel32.dll"), GetModuleHandleW(L"ntdll.dll")};
    static HMODULE self = nullptr;
    if (!self) GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&gameCalls), &self);
    bool by = false;
    for (USHORT i = 0; i < n; ++i) {
        void* base = nullptr;
        const HMODULE m = static_cast<HMODULE>(RtlPcToFileHeader(at[i], &base));
        if (m == program) { by = true; continue; }
        if (!m || m == self || m == known[0] || m == known[1] || m == known[2]) continue;
        wchar_t f[1024];
        const DWORD k = GetModuleFileNameW(m, f, 1024);
        size_t rest;
        if (k && k < 1024 && under(f, k, g_dir.substr(0, g_dir.size() - 1), &rest)) return false;
    }
    return by;
}
void count() { g_wrote = GetTickCount64(); ++g_writes; }
bool lastOne(const wchar_t* s, size_t n);

// One path the game uses. 0: leave it. 1: `o` and `u` now say where to go instead. -1: refuse.
struct Way { OBJECT_ATTRIBUTES o; UNICODE_STRING u; wstring path, content; Pass pass; };
int refuse() { ++g_denied; return -1; }
int turnInto(const OBJECT_ATTRIBUTES* in, const wchar_t* r, size_t n, int way, Way* w) {
    w->path = turned(way, r, n);
    if (w->path.size() * 2 + 2 > 0xFFFF || !insideCopy(way, w->path)) return refuse();
    w->u.Buffer = &w->path[0];
    w->u.Length = USHORT(w->path.size() * 2);
    w->u.MaximumLength = USHORT(w->u.Length + 2);
    w->o = *in;
    w->o.ObjectName = &w->u;
    w->o.RootDirectory = nullptr;  // w->path is whole on its own
    ++g_turned;
    return 1;
}
int where(const OBJECT_ATTRIBUTES* in, ACCESS_MASK want, bool makes, Way* w, bool drops = false) {
    if (!in || !in->ObjectName || !in->ObjectName->Buffer) return 0;
    if (ours()) return 0;
    const wchar_t* s = in->ObjectName->Buffer;
    const size_t n = in->ObjectName->Length / 2;
    const bool writes = makes || (want & kWrites);
    drops |= (want & DELETE) != 0;
    // With a RootDirectory NT treats any name not starting with '\' as relative to that handle, also "0:$DATA" and "C:sub.txt".
    if (in->RootDirectory && !(n && s[0] == L'\\')) {
        if (!writes) {  // a read through a directory handle: with the lock on it must not read the story directly either
            w->pass.enter();  // the gate covers the decision and the call itself: a switch waits for it, and the copy can't be renewed under it
            const int wayNow = g_way.load();
            if (wayNow < 0) return 0;
            wstring full;
            const Where is = leads(in->RootDirectory, s, n, &full);
            if (is == UNSURE) return refuse();  // Windows can't say where it lands: refuse rather than read the story
            if (is != STORY) return 0;
            if (full.compare(0, 4, L"\\\\?\\") == 0) full.erase(0, 4);
            size_t rest = 0;
            const wchar_t* r = belowBody(full, &rest);
            if (!r) return refuse();
            if ((want & (FILE_READ_DATA | GENERIC_READ)) && isContent(r, rest)) w->content.assign(r, rest);
            ++g_seen;
            return turnInto(in, r, rest, wayNow, w);
        }
        w->pass.enter();  // the gate covers the decision and the call itself: a switch waits for it
        if (!g_watch) return 0;
        wstring full;
        const Where is = leads(in->RootDirectory, s, n, &full);
        const int wayNow = g_way.load();
        if (is == NOT) {
            if (wayNow < 0) return 0;
            wstring rootFull;
            const Where root = leads(in->RootDirectory, nullptr, 0, &rootFull);
            if (root == NOT) return 0;
            return refuse();
        }
        if (wayNow >= 0 && is != COPY) return refuse();
        if (wayNow >= 0) {
            wstring rootFull;
            const Where root = leads(in->RootDirectory, nullptr, 0, &rootFull);
            if (root != COPY) return refuse();
        }
        if (wayNow < 0 && drops && g_after && is == UNSURE) return refuse();  // cannot tell where a delete would land
        count();
        return is == STORY && drops && lastOne(full.c_str(), full.size()) ? refuse() : 0;
    }
    wstring body;
    const DWORD lastError = GetLastError();
    const bool good = canonical(s, n, &body);
    SetLastError(lastError);
    if (!good) {
        if (writes) {
            w->pass.enter();
            if (g_way.load() >= 0) return refuse();
        }
        return 0;
    }
    wstring cmp = body;
    if (cmp.compare(0, 4, L"\\\\?\\") == 0) cmp.erase(0, 4);  // an unmounted volume path matches the bare real path
    size_t rest = 0;
    const wchar_t* r = belowBody(cmp, &rest);
    if (!r && !savesAnywhere(cmp.c_str(), cmp.size())) {
        if (!writes) return 0;
        w->pass.enter();  // an alias outside the story's name pattern can still lead there: a switch must wait for it
        const int wayNow = g_way.load();
        if ((wayNow >= 0 || (drops && g_after)) && leadsToStory(body)) return refuse();
        return 0;
    }
    const bool data = writes || (want & (FILE_READ_DATA | GENERIC_READ));
    if (!r) {  // a save folder, and not the one that is watched
        if (data && isPart(cmp.c_str(), cmp.size()) && gameCalls()) {
            AcquireSRWLockExclusive(&g_lock);
            if (g_else.empty()) g_else.assign(cmp);
            ReleaseSRWLockExclusive(&g_lock);
            g_game = GAME_ELSEWHERE;
        }
        if (!writes) return 0;
        w->pass.enter();
        return g_way.load() >= 0 ? refuse() : 0;
    }
    ++g_seen;
    if (data && g_game != GAME_HERE && isPart(r, rest) && gameCalls()) g_game = GAME_HERE;
    w->pass.enter();  // reads too: renew() waits, so a read never goes to an old copy that is about to be wiped
    const int way = g_way.load();
    if (way < 0) {
        if (writes) count();
        return drops && lastOne(r, rest) ? refuse() : 0;
    }
    if (!makes && (want & (FILE_READ_DATA | GENERIC_READ)) && isContent(r, rest)) w->content.assign(r, rest);
    if (writes) count();
    return turnInto(in, r, rest, way, w);
}

ULONGLONG hashOf(const std::vector<char>& d) {
    ULONGLONG h = 0xcbf29ce484222325ull;
    for (char c : d) h = (h ^ uint8_t(c)) * 0x100000001b3ull;
    return h;
}
bool slurp(const wstring& f, std::vector<char>* out) {
    const HANDLE h = CreateFileW(longPath(f).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{};
    bool good = GetFileSizeEx(h, &n) && n.QuadPart < (64ll << 20);
    if (good) {
        out->resize(size_t(n.QuadPart));
        DWORD got = 0;
        good = out->empty() || (ReadFile(h, out->data(), DWORD(out->size()), &got, nullptr) && got == out->size());
    }
    CloseHandle(h);
    return good;
}
// Is a version folder of a save whole, as Vodka sees it (layout.rs): the list of what is in it can be read, and every part is there.
bool whole(const wstring& dir) {
    std::vector<char> m, c;
    if (!slurp(dir + L"\\manifest", &m)) return false;
    uint32_t parts = 0;
    for (size_t at = 0; at < m.size(); ++parts) {
        uint32_t k = 0;
        if (m.size() - at < 4) return false;
        memcpy(&k, m.data() + at, 4);
        if (m.size() - at - 4 < k) return false;
        at += 4 + size_t(k);
    }
    if (parts < 2) return false;
    parts -= 2;
    if (slurp(dir + L"\\blobs", &c) ? c.size() != 4 || memcmp(c.data(), &parts, 4) : GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    for (uint32_t i = 0; i < parts; ++i) {
        const DWORD a = GetFileAttributesW(longPath(dir + L"\\" + std::to_wstring(i)).c_str());
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return false;
    }
    return true;
}
// The same search without regard to case: Windows finds \V33 as well as \v33.
size_t findVersion(const wstring& p, size_t from) {
    for (size_t i = from; i + 1 < p.size(); ++i)
        if (p[i] == L'\\' && (p[i + 1] == L'v' || p[i + 1] == L'V')) return i;
    return wstring::npos;
}
// The lock has opened, and the game wants to delete (something in) a version of a story save: is it the newest whole one there is? Vodka only ever throws away
// what has a newer whole one beside it. If it believes so of one that is in the sandbox's copy, the story's last one would go.
bool lastOne(const wchar_t* s, size_t n) {
    if (!g_after) return false;
    const DWORD e = GetLastError();
    wstring body;
    if (!canonical(s, n, &body)) return false;
    if (body.compare(0, 4, L"\\\\?\\") == 0) body.erase(0, 4);
    size_t rest;
    if (const wchar_t* r = belowBody(body, &rest)) body = wstring(r, rest);
    const Ours o;
    const wstring p = body;
    const wchar_t* sp = p.c_str();
    const size_t pn = p.size();
    bool last = false;
    for (size_t a = findVersion(p, 0); a != wstring::npos && !last; a = findVersion(p, a + 1)) {
        const size_t b = std::min(p.find(L'\\', a + 1), pn), c = a ? p.find_last_of(L'\\', a - 1) : wstring::npos;
        if (c == wstring::npos || !isNumber(sp + a + 2, b - a - 2)) continue;
        const wstring save = p.substr(c, a - c), at = g_story + p.substr(0, a);
        if (save.find(L'~') == wstring::npos || save.find(L'.') != wstring::npos) continue;  // ...~hash.gone: the player deleted that save
        if (GetFileAttributesW(longPath(at + p.substr(a, b - a)).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        const ULONGLONG is = wcstoull(p.substr(a + 2, b - a - 2).c_str(), nullptr, 10);
        last = true;
        WIN32_FIND_DATAW f;
        const HANDLE h = FindFirstFileW(longPath(at + L"\\v*").c_str(), &f);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            const size_t k = wcslen(f.cFileName);
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && k > 1 && (f.cFileName[0] == L'v' || f.cFileName[0] == L'V') && isNumber(f.cFileName + 1, k - 1) &&
                wcstoull(f.cFileName + 1, nullptr, 10) > is && whole(longPath(at + L"\\" + f.cFileName))) last = false;
        } while (last && FindNextFileW(h, &f));
        FindClose(h);
    }
    SetLastError(e);
    return last;
}
// The game opens a save's content: is it, byte for byte, one of the story's?
void noteRead(const Way& w) {
    if (w.content.empty() || (g_state != SANDBOX_WAITING)) return;
    const Ours o;
    std::vector<char> d;
    bool story = false;
    if (slurp(L"\\\\?\\" + w.path.substr(4), &d)) {
        const std::pair<ULONGLONG, ULONGLONG> is{d.size(), hashOf(d)};
        AcquireSRWLockShared(&g_lock);
        for (const auto& t : g_tale) story |= t.second == is && isContent(t.first.c_str(), t.first.size());
        ReleaseSRWLockShared(&g_lock);
    }
    AcquireSRWLockExclusive(&g_lock);
    if (g_reads.size() < 200) g_reads.push_back({w.content, story});
    else g_reads.back() = {w.content, story};
    ReleaseSRWLockExclusive(&g_lock);
}

// The handle itself is asked where the call really landed. A handle on the story's saves or one Windows can't place is undone as far as the open itself allows.
typedef NTSTATUS(NTAPI* QueryFn)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
bool fileIndex(HANDLE h, ULONGLONG* id) {
    static QueryFn q = reinterpret_cast<QueryFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile"));
    if (!q) return false;
    struct { LARGE_INTEGER index; } info{};
    IO_STATUS_BLOCK ios{};
    if (q(h, &ios, &info, sizeof info, 6) < 0) return false;  // FileInternalInformation
    *id = ULONGLONG(info.index.QuadPart);
    return true;
}
struct FileId { bool fileId = false; ULONGLONG vol = 0; UCHAR fid[16]{}; bool info = false; DWORD serial = 0, hi = 0, lo = 0; bool index = false; ULONGLONG idx = 0; };
void noteId(HANDLE h, FileId* id) {
    FILE_ID_INFO fi{};
    if (GetFileInformationByHandleEx(h, FileIdInfo, &fi, sizeof fi)) {
        id->fileId = true;
        id->vol = fi.VolumeSerialNumber;
        memcpy(id->fid, fi.FileId.Identifier, sizeof id->fid);
    }
    BY_HANDLE_FILE_INFORMATION i{};
    if (GetFileInformationByHandle(h, &i)) {
        id->info = true;
        id->serial = i.dwVolumeSerialNumber;
        id->hi = i.nFileIndexHigh;
        id->lo = i.nFileIndexLow;
    }
    ULONGLONG ix = 0;
    if (fileIndex(h, &ix)) id->index = true, id->idx = ix;
}
bool sameId(const FileId& id, HANDLE h) {
    if (id.fileId) {  // volume serial + 128-bit file id: strongest, also works on write-only handles
        FILE_ID_INFO fi{};
        if (GetFileInformationByHandleEx(h, FileIdInfo, &fi, sizeof fi))
            return fi.VolumeSerialNumber == id.vol && !memcmp(fi.FileId.Identifier, id.fid, sizeof id.fid);
        return false;
    }
    if (id.info) {
        BY_HANDLE_FILE_INFORMATION i{};
        if (GetFileInformationByHandle(h, &i)) return i.dwVolumeSerialNumber == id.serial && i.nFileIndexHigh == id.hi && i.nFileIndexLow == id.lo;
    }
    if (id.index) {
        ULONGLONG ix = 0;
        if (fileIndex(h, &ix)) return ix == id.idx;
    }
    return false;
}
bool clearReadonly(HANDLE h);
bool markDelete(HANDLE h) {
    FILE_DISPOSITION_INFO d{TRUE};
    return SetFileInformationByHandle(h, FileDispositionInfo, &d, sizeof d) != FALSE;
}
bool absolutePath(const wstring& p) {
    return (p.size() >= 3 && p[1] == L':' && p[2] == L'\\') || (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\');
}
// Undo the file or folder this very open made. The original handle can forbid sharing (ShareAccess 0 or only FILE_SHARE_READ), so its file id is taken,
// the handle is closed first to drop the sharing, and only then is the path reopened with DELETE and checked against that id before it is marked for deletion.
bool undoCreated(HANDLE* h, const wstring& full) {
    if (!h || !*h || *h == INVALID_HANDLE_VALUE) return false;
    const DWORD e = GetLastError();
    const Ours o;
    FileId id;
    noteId(*h, &id);
    wstring path = full;
    if (!absolutePath(path)) {  // e.g. FileNameInfo's \Users\... without a drive: ask the handle for its NT device path before closing it
        path.clear();
        for (const DWORD cap : {1200u, 33000u}) {
            std::vector<wchar_t> b(cap);
            const DWORD n = GetFinalPathNameByHandleW(*h, b.data(), cap, FILE_NAME_NORMALIZED | VOLUME_NAME_NT);
            if (!n) break;
            if (n >= cap) continue;
            const wstring nt(b.data(), n);
            wstring canon;
            if (!canonical(nt.c_str(), nt.size(), &canon)) break;
            if (absolutePath(canon)) path = canon;
            else if (canon.compare(0, 8, L"\\Device\\") == 0) path = L"\\\\.\\GLOBALROOT" + canon;
            break;
        }
    }
    HANDLE orig = *h;
    *h = nullptr;
    bool gone = markDelete(orig);  // same handle: no sharing conflict if it has DELETE access
    CloseHandle(orig);
    if (!gone && absolutePath(path) && (id.fileId || id.info || id.index)) {
        for (int i = 0; i < 3 && !gone; ++i) {
            if (i) Sleep(10);
            const HANDLE c = CreateFileW(longPath(path).c_str(), DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (c == INVALID_HANDLE_VALUE) continue;
            if (sameId(id, c)) {
                clearReadonly(c);
                gone = markDelete(c);
            }
            CloseHandle(c);
        }
    }
    SetLastError(e);
    return gone;
}
bool settledWrite(HANDLE* h, bool created) {
    if (!h || !*h || *h == INVALID_HANDLE_VALUE) return true;
    const DWORD e = GetLastError();
    wstring full;
    const Where is = leads(*h, nullptr, 0, &full);
    if (is != STORY && is != UNSURE) { SetLastError(e); return true; }
    if (created) {
        undoCreated(h, full);  // undo a file or folder this open made in the story (or somewhere Windows can't place)
    } else {
        const Ours o;
        CloseHandle(*h);  // an old story file opened for writing is just closed: delete-on-close was not passed to the open, so it stays
        *h = nullptr;
    }
    SetLastError(e);
    return false;
}

NTSTATUS NTAPI onCreate(PHANDLE h, ACCESS_MASK a, POBJECT_ATTRIBUTES o, PIO_STATUS_BLOCK s, PLARGE_INTEGER z, ULONG f, ULONG sh, ULONG how, ULONG opt, PVOID ea, ULONG en) {
    const bool own = ours();
    Way w;
    const bool del = (opt & FILE_DELETE_ON_CLOSE) != 0;
    const bool makes = how != FILE_OPEN || del;
    const int go = where(o, a, makes, &w, del);
    if (go < 0) return STATUS_ACCESS_DENIED;
    // With the lock on, a write that was let through is checked by its handle after the open. Delete-on-close is put on only after that check, so a
    // handle that raced into the story is closed without taking the story's file with it.
    const bool check = !own && (makes || (a & kWrites)) && (go > 0 || g_way.load() >= 0);
    const ULONG use = check && del ? (opt & ~FILE_DELETE_ON_CLOSE) : opt;
    const NTSTATUS r = g_create(h, a, go ? &w.o : o, s, z, f, sh, how, use, ea, en);
    if (r >= 0 && check && h && *h) {
        const bool created = s && s->Information == FILE_CREATED;
        if (!settledWrite(h, created)) return STATUS_ACCESS_DENIED;
        if (use != opt) {
            const Ours o;
            if (!markDelete(*h)) {
                CloseHandle(*h);
                *h = nullptr;
                return STATUS_ACCESS_DENIED;
            }
        }
    }
    if (go && r >= 0) noteRead(w);
    return r;
}
NTSTATUS NTAPI onOpen(PHANDLE h, ACCESS_MASK a, POBJECT_ATTRIBUTES o, PIO_STATUS_BLOCK s, ULONG sh, ULONG opt) {
    const bool own = ours();
    Way w;
    const bool del = (opt & FILE_DELETE_ON_CLOSE) != 0;
    const int go = where(o, a, del, &w, del);
    if (go < 0) return STATUS_ACCESS_DENIED;
    const bool check = !own && (del || (a & kWrites)) && (go > 0 || g_way.load() >= 0);
    const ULONG use = check && del ? (opt & ~FILE_DELETE_ON_CLOSE) : opt;
    const NTSTATUS r = g_open(h, a, go ? &w.o : o, s, sh, use);
    if (r >= 0 && check && h && *h) {
        if (!settledWrite(h, false)) return STATUS_ACCESS_DENIED;
        if (use != opt) {
            const Ours o;
            if (!markDelete(*h)) {
                CloseHandle(*h);
                *h = nullptr;
                return STATUS_ACCESS_DENIED;
            }
        }
    }
    if (go && r >= 0) noteRead(w);
    return r;
}
NTSTATUS NTAPI onAttr(POBJECT_ATTRIBUTES o, PVOID out) {
    Way w;
    const int go = where(o, 0, false, &w);
    if (go < 0) return STATUS_ACCESS_DENIED;
    return g_attr(go > 0 ? &w.o : o, out);
}
NTSTATUS NTAPI onFull(POBJECT_ATTRIBUTES o, PVOID out) {
    Way w;
    const int go = where(o, 0, false, &w);
    if (go < 0) return STATUS_ACCESS_DENIED;
    return g_full(go > 0 ? &w.o : o, out);
}
// Renames and hard links carry the new name with them.
struct NewName { ULONG flags; HANDLE root; ULONG bytes; WCHAR name[1]; };
wstring ntFull(const wstring& p) {
    if (!p.compare(0, 4, L"\\\\?\\")) return L"\\??\\" + p.substr(4);
    if (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\') return L"\\??\\UNC\\" + p.substr(2);
    return L"\\??\\" + p;
}
// A rename rewritten into the copy can still have gone through a folder link swapped in after the check. If the handle says it landed in the story (or nowhere certain),
// try to put it back where it came from and refuse the call.
NTSTATUS checkRename(HANDLE h, PIO_STATUS_BLOCK s, int kind, NTSTATUS done, const wstring& full, int way) {
    if (done < 0 || way < 0 || (kind != 10 && kind != 56 && kind != 65 && kind != 66) || full.empty()) return done;
    const Where now = leads(h);
    if (now != STORY && now != UNSURE) return done;
    const wstring back = ntFull(full);
    if (back.size() * 2 + 2 <= 0xFFFF) {
        const Ours o;
        std::vector<char> b(offsetof(NewName, name) + back.size() * 2 + 2);
        auto* out = reinterpret_cast<NewName*>(b.data());
        out->flags = 0;
        out->root = nullptr;
        out->bytes = ULONG(back.size() * 2);
        memcpy(out->name, back.data(), out->bytes);
        IO_STATUS_BLOCK tmp{};
        g_set(h, s ? s : &tmp, b.data(), ULONG(b.size()), kind);
    }
    return refuse(), STATUS_ACCESS_DENIED;
}
NTSTATUS NTAPI onSet(HANDLE h, PIO_STATUS_BLOCK s, PVOID d, ULONG n, int kind) {
    const bool names = kind == 10 || kind == 11 || kind == 56 || kind == 57 || kind == 65 || kind == 66 || kind == 72 || kind == 73;  // FileRename/LinkInformation, Ex and BypassAccessCheck
    const bool links = kind == 11 || kind == 57 || kind == 72 || kind == 73;
    const bool drops = kind == 13 || kind == 64, cuts = kind == 19 || kind == 20 || kind == 39;
    const bool meta = kind == 4 || kind == 15 || kind == 16 || kind == 29 || kind == 40 || kind == 67 || kind == 71 || kind == 74 || kind == 75;  // writable attributes/EAs/mode/object id/short name/case/storage
    if ((!names && !drops && !cuts && !meta) || ours()) return g_set(h, s, d, n, kind);
    Pass pass;
    pass.enter();  // in the gate before the lock is looked at: a switch waits for a rename/delete already begun
    const int way = g_way.load();
    wstring full;
    Where is = NOT;
    if (way >= 0 || (g_watch && ((!meta && !cuts) || g_after))) is = leads(h, nullptr, 0, &full);
    if (is != NOT) {
        if (is != COPY && way >= 0) return refuse(), STATUS_ACCESS_DENIED;  // only an old handle can still mean a file of the story
        if (way < 0 && g_after && is == UNSURE) return refuse(), STATUS_ACCESS_DENIED;  // an unplaced handle could be the story's last save
        count();
        if (is == STORY && !cuts && !meta && !links && lastOne(full.c_str(), full.size())) return refuse(), STATUS_ACCESS_DENIED;
    }
    if (!names || !d || n < offsetof(NewName, name)) return g_set(h, s, d, n, kind);
    const auto* in = static_cast<const NewName*>(d);
    if (in->bytes > n - offsetof(NewName, name)) return g_set(h, s, d, n, kind);
    const size_t nlen = in->bytes / 2;
    // As in where(): with a RootDirectory every name not starting with '\' is relative to that handle.
    if (in->root && !(nlen && in->name[0] == L'\\')) {
        if (!g_watch) return g_set(h, s, d, n, kind);
        const Where to = leads(in->root, in->name, nlen);
        Where rootIs = NOT;
        if (to == COPY || to == NOT) {
            wstring rf;
            rootIs = leads(in->root, nullptr, 0, &rf);
        }
        const bool badRoot = (to == COPY && rootIs != COPY) || (to == NOT && rootIs != NOT);
        if (to == STORY || to == UNSURE || badRoot) {
            if (way >= 0) return refuse(), STATUS_ACCESS_DENIED;
            if (badRoot || ((is == COPY || is == UNSURE) && g_after)) return refuse(), STATUS_ACCESS_DENIED;  // nothing of the sandbox (or an unplaced handle) moves into the story
            count();
        }
        const NTSTATUS done = g_set(h, s, d, n, kind);
        return checkRename(h, s, kind, done, full, way);
    }
    wstring body;
    const DWORD lastError = GetLastError();
    const bool good = canonical(in->name, nlen, &body);
    SetLastError(lastError);
    size_t rest = 0;
    const wchar_t* r = nullptr;
    if (!good) {
        if (way >= 0) return refuse(), STATUS_ACCESS_DENIED;
        return g_set(h, s, d, n, kind);
    }
    wstring cmp = body;
    if (cmp.compare(0, 4, L"\\\\?\\") == 0) cmp.erase(0, 4);
    r = belowBody(cmp, &rest);
    if (!r && !savesAnywhere(cmp.c_str(), cmp.size())) {
        if ((way >= 0 || ((is == COPY || is == UNSURE) && g_after)) && leadsToStory(body)) return refuse(), STATUS_ACCESS_DENIED;
        const NTSTATUS done = g_set(h, s, d, n, kind);
        return checkRename(h, s, kind, done, full, way);
    }
    if (!r) {
        return way >= 0 || ((is == COPY || is == UNSURE) && g_after) ? (refuse(), STATUS_ACCESS_DENIED) : g_set(h, s, d, n, kind);
    }
    ++g_seen;
    count();
    if (way < 0) {
        if ((is == COPY || is == UNSURE) && g_after) return refuse(), STATUS_ACCESS_DENIED;  // nothing of the sandbox moves into the story
        NTSTATUS done = g_set(h, s, d, n, kind);
        // A folder can't be renamed while somebody reads a file in it, and while the saves are copied that is us: the game's save must not fail for it
        for (int i = 0; done == STATUS_ACCESS_DENIED && g_state == SANDBOX_LOCKING && i < 100; ++i) {
            Sleep(10);
            done = g_set(h, s, d, n, kind);
            count();
        }
        return done;
    }
    const wstring to = turned(way, r, rest);
    if (!insideCopy(way, to)) return refuse(), STATUS_ACCESS_DENIED;
    ++g_turned;
    std::vector<char> b(offsetof(NewName, name) + to.size() * 2 + 2);
    auto* out = reinterpret_cast<NewName*>(b.data());
    out->flags = in->flags;
    out->root = nullptr;
    out->bytes = ULONG(to.size() * 2);
    memcpy(out->name, to.data(), out->bytes);
    const NTSTATUS done = g_set(h, s, out, ULONG(b.size()), kind);
    return checkRename(h, s, kind, done, full, way);
}
// A file on another volume (or not a disk file at all) can't be one of the story's saves: skip the path lookup for most writes.
bool offStoryVolume(HANDLE h) {
    if (GetFileType(h) != FILE_TYPE_DISK) return true;
    const DWORD want = g_storySerial.load(std::memory_order_relaxed);
    if (!want) return false;
    BY_HANDLE_FILE_INFORMATION i;
    if (!GetFileInformationByHandle(h, &i)) return false;
    return i.dwVolumeSerialNumber != want;
}
// A handle opened before the lock can still write into the story's saves: NtWriteFile/Gather go through here too.
NTSTATUS NTAPI onWrite(HANDLE h, HANDLE ev, ApcFn apc, PVOID ctx, PIO_STATUS_BLOCK iosb, PVOID buf, ULONG len, PLARGE_INTEGER off, PULONG key) {
    if (ours()) return g_write(h, ev, apc, ctx, iosb, buf, len, off, key);
    Pass pass;  // in the gate before the lock is looked at: a switch waits for a write already begun, and it sees the lock it has got
    pass.enter();
    if (g_way >= 0 && !offStoryVolume(h)) {
        const Where is = leads(h);
        if (is != NOT && is != COPY) return refuse(), STATUS_ACCESS_DENIED;
    }
    return g_write(h, ev, apc, ctx, iosb, buf, len, off, key);
}
NTSTATUS NTAPI onGather(HANDLE h, HANDLE ev, ApcFn apc, PVOID ctx, PIO_STATUS_BLOCK iosb, PVOID buf, ULONG len, PLARGE_INTEGER off, PULONG key) {
    if (ours()) return g_gather(h, ev, apc, ctx, iosb, buf, len, off, key);
    Pass pass;
    pass.enter();
    if (g_way >= 0 && !offStoryVolume(h)) {
        const Where is = leads(h);
        if (is != NOT && is != COPY) return refuse(), STATUS_ACCESS_DENIED;
    }
    return g_gather(h, ev, apc, ctx, iosb, buf, len, off, key);
}

int swapCall(HMODULE m, const void* real, void* ours) {
    if (!m || !real) return 0;
    auto* b = reinterpret_cast<uint8_t*>(m);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew);
    const auto& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    int n = 0;
    for (DWORD o = 0; iat.VirtualAddress && o + 8 <= iat.Size; o += 8) {
        void** slot = reinterpret_cast<void**>(b + iat.VirtualAddress + o);
        if (*slot != real) continue;
        DWORD was = 0;
        if (!VirtualProtect(slot, 8, PAGE_READWRITE, &was)) continue;
        InterlockedExchangePointer(slot, ours);
        VirtualProtect(slot, 8, was, &was);
        ++n;
    }
    return n;
}

// ---- Our own file work (always with Ours) --------------------------------------------------------------------------------
bool isDir(const wstring& p) {
    const DWORD a = GetFileAttributesW(longPath(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
// Where a path really leads, links and short names followed; the part that isn't there yet stays as it is. "": it can't be told.
wstring longPath(const wstring& p) {  // an openable form that is not limited to MAX_PATH
    if (p.size() >= 4 && (!p.compare(0, 4, L"\\\\?\\") || !p.compare(0, 4, L"\\\\.\\"))) return p;
    if (p.size() >= 4 && !p.compare(0, 4, L"\\??\\")) return L"\\\\?\\" + p.substr(4);
    if (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\') return L"\\\\?\\UNC\\" + p.substr(2);
    if (p.size() >= 3 && p[1] == L':' && p[2] == L'\\') return L"\\\\?\\" + p;
    return p;
}
wstring finalOf(const wstring& p) {
    if (p.empty()) return L"";
    wstring at = p, rest;
    for (;;) {
        const wstring w = longPath(at);
        const HANDLE h = CreateFileW(w.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            wstring got;
            DWORD cap = 512;
            for (;;) {
                std::vector<wchar_t> b(cap);
                const DWORD n = GetFinalPathNameByHandleW(h, b.data(), cap, FILE_NAME_NORMALIZED);
                if (!n) break;
                if (n < cap) { got.assign(b.data(), n); break; }
                if (n > 0x8000) break;
                cap = n + 1;
            }
            CloseHandle(h);
            if (got.empty()) return L"";
            if (!rest.empty() && got.back() == L'\\' && rest[0] == L'\\') rest.erase(0, 1);
            return got + rest;
        }
        const DWORD e = GetLastError();
        if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) return L"";
        if (GetFileAttributesW(w.c_str()) != INVALID_FILE_ATTRIBUTES) return L"";  // there, but it leads nowhere: a broken link
        const size_t cut = at.find_last_of(L'\\');
        if (cut == wstring::npos) return L"";
        size_t parentLen = cut;
        if (cut >= 2 && at[cut - 1] == L':') {  // a drive root already ends with '\': "C:\name" -> "C:\" + "\name"
            if (cut + 1 >= at.size()) return L"";
            parentLen = cut + 1;
        }
        if (parentLen < 2 || (parentLen == 2 && at[0] == L'\\' && at[1] == L'\\')) return L"";
        rest = at.substr(cut) + rest;
        at.resize(parentLen);
    }
}
// Is a folder of ours a real one of its own, nowhere near the story's? Asked before anything is made or wiped there.
const char kLink[] = "a folder link leads from the sandbox copy or the backups to your story saves: sandbox stays off, nothing was touched";
const char* near_(const wstring& p) {  // null: it is; else what is wrong
    size_t rest;
    const wstring a = finalOf(p), s = finalOf(g_story);
    if (a.empty() || s.empty()) return "Windows can't say where the folder of your saves, of the sandbox copy or of the backups really is: sandbox stays off, nothing was touched";
    return under(a.c_str(), a.size(), s, &rest) || under(s.c_str(), s.size(), a, &rest) ? kLink : nullptr;
}
bool isLink(const wstring& p) {
    const DWORD a = GetFileAttributesW(longPath(p).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}
const char* roomNear() {
    if (isLink(g_room) || isLink(g_to[0]) || isLink(g_to[1])) return kLink;
    for (const wstring& p : {g_room, wstring(g_to[0]), wstring(g_to[1])}) if (const char* why = near_(p)) return why;
    return nullptr;
}
bool roomApart() { return !roomNear(); }
// Every file below `root` as \folder\file; false if something can't be listed.
bool listAll(const wstring& root, const wstring& at, std::vector<wstring>* files, std::vector<wstring>* dirs) {
    WIN32_FIND_DATAW f;
    const HANDLE h = FindFirstFileW(longPath(root + at + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool good = true;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        const wstring p = at + L"\\" + f.cFileName;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { good = false; continue; }  // a link leads elsewhere: not safe
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { dirs->push_back(p); good &= listAll(root, p, files, dirs); }
        else files->push_back(p);
    } while (FindNextFileW(h, &f));
    good &= GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    return good;
}
bool taleOf(const wstring& root, Tale* t) {
    std::vector<wstring> files, dirs;
    if (!listAll(root, L"", &files, &dirs)) return false;
    t->clear();
    for (const wstring& f : files) {
        std::vector<char> d;
        if (!slurp(root + f, &d)) return false;
        (*t)[f] = {d.size(), hashOf(d)};
    }
    return true;
}
bool makeDirs(const wstring& p) {
    if (isLink(p)) return false;
    if (isDir(p)) return true;
    const size_t k = p.find_last_of(L'\\');
    if (k == wstring::npos || k < 3 || !makeDirs(p.substr(0, k))) return false;
    return CreateDirectoryW(longPath(p).c_str(), nullptr) || isDir(p);
}
bool spill(const wstring& f, const std::vector<char>& d) {
    const HANDLE h = CreateFileW(longPath(f).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool good = (d.empty() || WriteFile(h, d.data(), DWORD(d.size()), &put, nullptr)) && put == d.size() && FlushFileBuffers(h);
    CloseHandle(h);
    return good;
}
void flush(const wstring& f) {  // on the disk, not only on its way there. As well as it goes: what is in the file is compared anyway
    const wstring w = longPath(f);
    const DWORD a = GetFileAttributesW(w.c_str());
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(w.c_str(), a & ~FILE_ATTRIBUTE_READONLY);
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 5 && h == INVALID_HANDLE_VALUE; ++i) {
        if (i) Sleep(50);  // a virus scanner has it
        h = CreateFileW(w.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    if (h != INVALID_HANDLE_VALUE) FlushFileBuffers(h), CloseHandle(h);
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(w.c_str(), a);
}
// A real copy with the files' times kept (the game's list shows them), read back and compared. `keep`: the one in Documents, which has to outlive a power cut
bool copyAll(const wstring& from, const wstring& to, Tale* t, bool keep = false) {
    if (isLink(to)) return false;
    std::vector<wstring> files, dirs;
    if (!listAll(from, L"", &files, &dirs) || !makeDirs(to)) return false;
    for (const wstring& d : dirs) if (!makeDirs(to + d)) return false;
    for (const wstring& f : files) {
        if (!CopyFileW(longPath(from + f).c_str(), longPath(to + f).c_str(), TRUE)) return false;
        if (keep) flush(to + f);
    }
    Tale a, b;
    if (!taleOf(from, &a) || !taleOf(to, &b) || a != b) return false;
    if (t) *t = a;
    return true;
}
// A file or folder is removed through its own handle, after that handle says it is really below the sandbox copy. A link swapped in between
// the check and the delete therefore lands on the story and is refused instead of being followed.
bool clearReadonly(HANDLE h) {
    FILE_BASIC_INFO bi{};
    if (!GetFileInformationByHandleEx(h, FileBasicInfo, &bi, sizeof bi)) return false;
    if (!(bi.FileAttributes & FILE_ATTRIBUTE_READONLY)) return true;
    FILE_BASIC_INFO set{};
    set.FileAttributes = bi.FileAttributes & ~FILE_ATTRIBUTE_READONLY;
    if (!set.FileAttributes) set.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    return SetFileInformationByHandle(h, FileBasicInfo, &set, sizeof set) != FALSE;
}
bool removeEntry(const wstring& path) {
    const DWORD e = GetLastError();
    const Ours o;
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    const DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
    const DWORD access = DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES;
    HANDLE h = CreateFileW(longPath(path).c_str(), access, share, nullptr, OPEN_EXISTING, flags, nullptr);
    if (h == INVALID_HANDLE_VALUE) {  // a read-only file may refuse DELETE at open: clear it through a handle first
        HANDLE w = CreateFileW(longPath(path).c_str(), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, share, nullptr, OPEN_EXISTING, flags, nullptr);
        if (w != INVALID_HANDLE_VALUE) {
            if (leads(w) == COPY) {
                clearReadonly(w);
                CloseHandle(w);
                h = CreateFileW(longPath(path).c_str(), access, share, nullptr, OPEN_EXISTING, flags, nullptr);
            } else {
                CloseHandle(w);
            }
        }
    }
    bool ok = false;
    if (h != INVALID_HANDLE_VALUE) {
        if (leads(h) == COPY) {
            clearReadonly(h);
            FILE_DISPOSITION_INFO d{TRUE};
            ok = SetFileInformationByHandle(h, FileDispositionInfo, &d, sizeof d) != FALSE;
        }
        CloseHandle(h);
    }
    SetLastError(e);
    return ok;
}
// Only ever used on folders this file made, below ...\larp\sandbox.
void wipe(const wstring& p) {
    if (g_room.empty() || p.compare(0, g_room.size(), g_room) || p.size() <= g_room.size() + 1) return;
    std::vector<wstring> files, dirs;
    if (!isDir(p) || !roomApart()) return;
    listAll(p, L"", &files, &dirs);
    for (const wstring& f : files) removeEntry(p + f);
    for (auto d = dirs.rbegin(); d != dirs.rend(); ++d) removeEntry(p + *d);
    removeEntry(p);
}
bool halfMade(const wstring& root) {  // a save being written right now
    std::vector<wstring> files, dirs;
    if (!listAll(root, L"", &files, &dirs)) return true;
    return std::any_of(dirs.begin(), dirs.end(), [](const wstring& d) { return d.size() > 4 && !d.compare(d.size() - 4, 4, L".new"); });
}
bool quiet(const wstring& root, DWORD ms, DWORD most) {
    for (const ULONGLONG end = GetTickCount64() + most; GetTickCount64() < end; Sleep(100))
        if (GetTickCount64() - g_wrote >= ms && !halfMade(root)) return true;
    return false;
}

// The newest version folder of a save below `root`, e.g. \0009...\0000...\SARC0015~hash\v12.
wstring newest(const Tale& t, const wchar_t* name) {
    wstring best;
    unsigned long top = 0;
    for (const auto& f : t) {
        const size_t at = f.first.find(wstring(L"\\") + name + L"~"), v = findVersion(f.first, at == wstring::npos ? 0 : at);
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
void put32(std::vector<char>* m, uint32_t n) { for (int i = 0; i < 4; ++i) m->push_back(char(n >> (8 * i))); }
void putText(std::vector<char>* m, const char* s) { put32(m, uint32_t(strlen(s))); m->insert(m->end(), s, s + strlen(s)); }
// The last autosave once more, in the bottom slot, if that one is free. Only ever in the copy. 1 made, 0 the slot is used, -1 couldn't.
int bottomSlot(const wstring& root, const Tale& t) {
    for (const auto& f : t) if (f.first.find(L"\\SARC0014~") != wstring::npos) return 0;
    const wstring a = newest(t, L"SARC0015");
    if (a.empty()) return -1;
    ULONGLONG h = 0xcbf29ce484222325ull;  // Vodka's folder name: the save's name and a hash of it
    for (const char* c = "SARC0014"; *c; ++c) h = (h ^ uint8_t(*c)) * 0x100000001b3ull;
    wchar_t name[40];
    swprintf(name, 40, L"\\SARC0014~%016llx", h);
    const wstring d = root + a.substr(0, a.find(L"\\SARC0015~")) + name + L"\\v1";
    std::vector<char> m;
    putText(&m, "SARC0014");
    putText(&m, "SARC0014");
    putText(&m, "Save Game Data");
    putText(&m, "Save Game Header");
    const bool good = makeDirs(d) && CopyFileW(longPath(root + a + L"\\0").c_str(), longPath(d + L"\\0").c_str(), TRUE) &&
                      CopyFileW(longPath(root + a + L"\\1").c_str(), longPath(d + L"\\1").c_str(), TRUE) && spill(d + L"\\manifest", m);
    if (!good) wipe(d.substr(0, d.size() - 3));
    return good ? 1 : -1;
}

// ---- The switch ---------------------------------------------------------------------------------------------------------
wstring g_backup;                   // the copy of the saves in Documents made when the lock went on
std::atomic<bool> g_busy{false}, g_changed{false};
std::atomic<int> g_bottom{0};

wstring documents() {
    wchar_t e[600];
    const DWORD n = GetEnvironmentVariableW(L"SANDBOX_TEST_BACKUPS", e, 600);  // for the test
    if (n && n < 600) return e;
    return copyplace::folder();
}
ULONGLONG bytesOf(const wstring& root) {
    std::vector<wstring> files, dirs;
    listAll(root, L"", &files, &dirs);
    ULONGLONG n = 0;
    WIN32_FILE_ATTRIBUTE_DATA a;
    for (const wstring& f : files) if (GetFileAttributesExW(longPath(root + f).c_str(), GetFileExInfoStandard, &a)) n += (ULONGLONG(a.nFileSizeHigh) << 32) + a.nFileSizeLow;
    return n;
}
// The way the game does it, through the swapped calls. First only looking: a file we put in the copy has to be there under the story's name, or nothing is
// tried. Then an empty file made in the story's folder has to land in the copy only.
bool probeBy(int way, const wstring& as) {
    const wstring name = L"\\sandbox-check-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    {
        bool put;
        { const Ours o; put = spill(g_to[way] + name + L"a", {'o', 'k'}); }
        std::vector<char> is;
        const bool there = put && GetFileAttributesW((as + name + L"a").c_str()) != INVALID_FILE_ATTRIBUTES && slurp(as + name + L"a", &is) && is.size() == 2 && is[0] == 'o';
        { const Ours o; DeleteFileW((g_to[way] + name + L"a").c_str()); }
        if (!there) return false;
    }
    const HANDLE h = CreateFileW((as + name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    const bool moved = h != INVALID_HANDLE_VALUE && MoveFileExW((as + name).c_str(), (as + name + L"b").c_str(), 0);
    const bool seen = GetFileAttributesW((as + name + L"b").c_str()) != INVALID_FILE_ATTRIBUTES;
    bool copy, story;
    {
        const Ours o;
        copy = GetFileAttributesW((g_to[way] + name + L"b").c_str()) != INVALID_FILE_ATTRIBUTES;
        story = GetFileAttributesW((g_story + name).c_str()) != INVALID_FILE_ATTRIBUTES || GetFileAttributesW((g_story + name + L"b").c_str()) != INVALID_FILE_ATTRIBUTES;
        if (story) { DeleteFileW((g_story + name).c_str()); DeleteFileW((g_story + name + L"b").c_str()); }  // our own empty file
    }
    const bool gone = DeleteFileW((as + name + L"b").c_str()) != 0;
    return moved && seen && copy && !story && gone;
}
bool probe(int way) {  // and by the name the folder really has, if that is another
    const Real* real = g_real;
    if (!probeBy(way, g_story)) return false;
    if (!real || real->story.empty() || CompareStringOrdinal(real->story.c_str(), -1, g_story.c_str(), -1, TRUE) == CSTR_EQUAL) return true;
    return probeBy(way, L"\\\\?\\" + real->story);
}
// A fresh copy of the story beside the one in use, and over to it. Returns its number, or -1.
int freshCopy(Tale* t) {
    const int way = g_way == 0 ? 1 : 0;
    wipe(g_to[way]);
    if (isDir(g_to[way]) || !roomApart() || !copyAll(g_story, g_to[way], t) || !roomApart()) return -1;
    g_bottom = bottomSlot(g_to[way], *t);
    return way;
}
void updateStorySerial();
// Where the two folders really are. For every thread at once, and the old answer stays readable.
void findReal() {
    const auto name = [](const wstring& p) { const wchar_t* s = p.c_str(); size_t n = p.size(); bare(&s, &n); return wstring(s, n); };
    const Real is{name(finalOf(g_story)), name(finalOf(g_room))}, *was = g_real;
    if (!was || was->story != is.story || was->room != is.room) g_real = new Real(is);
    updateStorySerial();
}
// larp\sandbox belongs to one game at a time. The mark goes by itself when that game ends, however it ends.
bool roomMine() {
    if (g_mine) return true;
    ULONGLONG h = 0xcbf29ce484222325ull;
    for (wchar_t c : g_room) h = (h ^ ULONGLONG(towlower(c))) * 0x100000001b3ull;
    wchar_t name[80];
    swprintf(name, 80, L"Global\\RykersSandboxCopy-%016llx", h);
    const HANDLE m = CreateMutexW(nullptr, FALSE, name);
    if (m && GetLastError() == ERROR_ALREADY_EXISTS) CloseHandle(m);
    else g_mine = m;
    return g_mine != nullptr;
}

bool lockNow() {
    const Ours o;
    if (g_hooks < 3 || g_writeHooks < 1 || g_gatherHooks < 1) return say("not all of Windows' file calls could be watched: sandbox stays off"), false;
    if (g_game != GAME_HERE) {
        AcquireSRWLockShared(&g_lock);
        wstring other = g_else;
        ReleaseSRWLockShared(&g_lock);
        const wchar_t* p = other.c_str();
        size_t n = other.size(), k = other.find(L"\\7952987A\\");
        bare(&p, &n);
        if (g_game == GAME_ELSEWHERE) return say("the game keeps its saves in a folder this lock doesn't watch (%s): sandbox stays off, your story saves as ever", shown(wstring(p, k == wstring::npos ? n : k - (other.size() - n))).c_str()), false;
        return say("the game hasn't used your saves yet, so they can't be locked: load your story, then try again (looked in %s)", shown(g_story).c_str()), false;
    }
    if (!roomMine()) return say("another game with sandbox is running on this PC: close it first. Sandbox stays off here"), false;
    g_watch = true;
    const wstring docs = documents();
    const char* why = roomNear();
    if (!why && !docs.empty()) why = near_(docs);
    if (why) return say("%s", why), false;
    findReal();
    {
        std::vector<wstring> files, dirs;
        if (!listAll(g_story, L"", &files, &dirs) && (Sleep(1000), files.clear(), dirs.clear(), !listAll(g_story, L"", &files, &dirs)))
            return say("the save folder can't be read to its end (a folder link in it, or a path that is too long): sandbox stays off (%s)", shown(g_story).c_str()), false;
    }
    if (!quiet(g_story, 2000, 20000)) return say("the game keeps saving: try again in a moment"), false;
    SYSTEMTIME n;
    GetLocalTime(&n);
    wchar_t stamp[80];
    swprintf(stamp, 80, L"\\%04d-%02d-%02d %02d%02d%02d before sandbox (Vodka)", n.wYear, n.wMonth, n.wDay, n.wHour, n.wMinute, n.wSecond);
    g_backup = docs + stamp;
    const wstring half = copyplace::unfinished(g_backup);
    const ULONGLONG size = bytesOf(g_story);
    if (!docs.empty() && (!copyplace::roomFor(docs, size) || !copyplace::roomFor(g_room, size * 2))) return say("the disk is nearly full, so the saves can't be copied: sandbox stays off"), false;
    if (docs.empty() || isDir(g_backup) || isDir(half) || !copyAll(g_story, half, nullptr, true) || !copyplace::finish(half, g_backup)) return say("the saves couldn't be copied to Documents: sandbox stays off"), false;
    for (int go = 0; go < 6; ++go) {
        Tale t, after;
        const int writes = g_writes, way = freshCopy(&t);
        if (way < 0) { if (go > 2) break; Sleep(1500); continue; }
        enum { AGAIN, HOLDS, FAILS } is = AGAIN;
        {
            // Nobody is in the middle of a change now. A save that waits to begin, or that has begun (however long its last step takes), goes to the story first,
            // whole; then once more. Also one that came while the lock was tried out: the game was told it's saved, and the player never hears that it's in the copy
            const Hold h;
            if (h.good && !g_waiting && g_writes == writes && GetTickCount64() - g_wrote >= 1000 && !halfMade(g_story) && taleOf(g_story, &after) && after == t && !g_waiting) {
                AcquireSRWLockExclusive(&g_lock);
                g_tale = t;
                g_reads.clear();
                ReleaseSRWLockExclusive(&g_lock);
                g_way = way;
                {
                    const Ours asTheGame(false);
                    is = probe(way) ? HOLDS : FAILS;
                }
                if (is == HOLDS && g_waiting) is = AGAIN;
                if (is != HOLDS) g_way = -1;
            }
        }
        if (is == HOLDS) {
            g_changed = false;
            say("sandbox: the game now saves in a copy; the story's %d files are out of reach. Copy in Documents as well. Bottom slot: %s", int(t.size()),
                g_bottom > 0 ? "the last autosave, in the copy" : g_bottom ? "nothing to put there" : "in use, left alone");
            return true;
        }
        if (is == FAILS) return say("the lock was tried and doesn't hold: sandbox stays off"), false;
        if (!quiet(g_story, 2000, 10000)) return say("the game keeps saving: try again in a moment"), false;  // it saved meanwhile
    }
    return say("the saves couldn't be copied in a quiet moment: sandbox stays off, try again"), false;
}
// The throwaway copy made new from the story, for the load that leads back.
// `ask`: the player asked just now. If not, what was read stays noted: the save after a load comes before the load is reported.
bool renew(const char* why, bool ask) {
    const Ours o;
    updateStorySerial();
    const int was = g_way;
    if (was < 0) return false;
    for (int go = 0;; ++go) {
        const bool still = quiet(g_to[was], 1000, 8000);
        if (!still && !ask) {  // in the middle of a save: a new copy now would only break it
            if (go < 2) continue;
            return say("the game keeps saving, so the lock stays on for now and your story stays as it is"), false;
        }
        const int writes = g_writes;
        Tale t;
        const int way = freshCopy(&t);
        if (way < 0) return say("the story's saves couldn't be copied: the lock stays on. Closing the game always leads back to the story"), false;
        const Hold h;
        if (!h.good || g_writes != writes) {  // a save began meanwhile: it would be half in one copy and half in the other
            if (go < (still ? 4 : 1)) continue;
            return say("the saves changed while the copy was made: the lock stays on for now and your story stays as it is"), false;
        }
        AcquireSRWLockExclusive(&g_lock);
        const bool same = t == g_tale;
        g_tale = t;
        if (ask) g_reads.clear();
        ReleaseSRWLockExclusive(&g_lock);
        g_madeAt = writes;
        g_way = way;
        say("%s: the copy is the story again%s", why, same ? "" : " (the story's folder was changed from outside)");
        return true;
    }
}
bool storyRead() {  // the last save the game read is one of the story's
    AcquireSRWLockShared(&g_lock);
    const bool is = !g_reads.empty() && g_reads.back().story;
    ReleaseSRWLockShared(&g_lock);
    return is;
}
bool clean() { return g_writes == g_madeAt && GetTickCount64() - g_wrote >= 1000; }  // the copy is as it was made, and nobody is at it
// The lock opens only with the gate shut and the copy the same as the story, file for file: whatever the game has read in the one is true in the other, and a save
// that waits at the gate goes whole into the story. If the moment doesn't come, the lock stays on.
bool openNow() {
    const Ours o;
    updateStorySerial();
    bool same = true, open = false;
    for (const ULONGLONG end = GetTickCount64() + 60000; !open && GetTickCount64() < end;) {
        if (g_hold != 2 && !clean()) {
            if (g_writes == g_madeAt) { Sleep(50); continue; }
            if (!renew("the game saved", false)) return false;
        }
        bool good = false;
        {
            const Hold h;
            if (h.good && g_writes == g_madeAt) {
                Tale story, copy;
                AcquireSRWLockShared(&g_lock);
                const Tale told = g_tale;
                ReleaseSRWLockShared(&g_lock);
                const bool still = taleOf(g_story, &story) && story == told;
                same &= still;
                good = still && taleOf(g_to[g_way], &copy);
                if (good && g_bottom == 1)
                    for (auto f = copy.begin(); f != copy.end();) f = f->first.find(L"\\SARC0014~") != wstring::npos ? copy.erase(f) : std::next(f);  // ours: the story has none
                good = good && copy == told;
                if (good) {
                    if (!storyRead()) return say("another save was loaded meanwhile: the lock stays on"), false;
                    g_after = true;
                    g_way = -1;
                    open = true;
                }
            }
        }
        if (open) g_hold = 0;  // a save that waited while the lock opened goes straight to the story from here
        if (!good && !renew("not the same as the story", false)) return false;
    }
    if (!open) return say("the game keeps saving, so the lock stays on and your story stays as it is. Press the key once more, or close the game: that leads back too"), false;
    say("back in the story: the game saves in the real folder again%s", same ? "; not one byte of it changed meanwhile" : "; it was changed from outside meanwhile");
    Sleep(1000);
    for (auto& t : g_to) wipe(t);
    return true;
}

DWORD WINAPI work(void* what) {
    const int op = int(reinterpret_cast<intptr_t>(what));
    if (op == SANDBOX_GO_IN) {
        g_state = SANDBOX_LOCKING;
        g_state = lockNow() ? SANDBOX_ON : SANDBOX_STORY;
    } else if (op == SANDBOX_GO_BACK) {
        if (renew("way back", true)) g_state = SANDBOX_WAITING;
    } else if (op == SANDBOX_GO_STAY) {
        g_state = SANDBOX_ON;
        say("stays in sandbox");
    } else if (op == 100) {
        const bool open = openNow();
        g_hold = 0;
        if (open) g_state = SANDBOX_STORY;
    }
    g_busy = false;
    return 0;
}
bool start(int op) {
    if (g_busy.exchange(true)) return false;
    if (op == 100 && clean()) g_hold = 2;  // from this very moment on, a save that begins waits for the story
    const HANDLE h = CreateThread(nullptr, 0, work, reinterpret_cast<void*>(intptr_t(op)), 0, nullptr);
    if (!h) return g_hold = 0, g_busy = false;
    CloseHandle(h);
    return true;
}
// While waiting for the load that leads back, a sandbox autosave must not lie there to be loaded: the copy is made new again. And
// whatever state: has anybody else changed the story's folder?
DWORD WINAPI guard(void*) {
    ULONGLONG look = 0;
    for (;; Sleep(250)) {
        const int st = g_state;
        const ULONGLONG now = GetTickCount64(), w = g_wrote;
        if (st == SANDBOX_WAITING) {
            if (g_writes != g_madeAt && now - w > 1200 && !g_busy.exchange(true)) {
                if (g_state == SANDBOX_WAITING) renew("the game saved", false);
                g_busy = false;
            }
        }
        if ((st == SANDBOX_ON || st == SANDBOX_WAITING) && now >= look) {
            look = now + 10000;
            const Ours o;
            updateStorySerial();  // even after g_changed: a remounted volume must not make offStoryVolume() skip old handles
            if (!g_changed) {
                Tale t;
                AcquireSRWLockShared(&g_lock);
                const Tale told = g_tale;
                ReleaseSRWLockShared(&g_lock);
                if (taleOf(g_story, &t) && t != told && g_state == st && !g_busy) {
                    g_changed = true;
                    say("WARNING: the story's folder changed while the lock is on (another program?). The saves from before are in Documents");
                }
            }
        }
    }
}

// Where this Vodka keeps what the game saves, found as Vodka finds it (larp-core, config.rs): LARP_DATA_DIR, which its own launcher always sets; else a folder
// "data" beside the program, unless that is a copy of Vodka's source; else larp\data. Were it wrong, the game's saves would never be seen there, and sandbox stays off.
wstring dataDir(const wstring& local) {
    wchar_t e[1024], f[1024];
    DWORD n = GetEnvironmentVariableW(L"LARP_DATA_DIR", e, 1024);
    if (n >= 1024) return L"";
    if (n) {
        n = GetFullPathNameW(wcsncmp(e, L"\\\\?\\", 4) ? e : e + 4, 1024, f, nullptr);
        if (!n || n >= 400) return L"";
        while (n > 2 && f[n - 1] == L'\\') --n;
        return wstring(f, n);
    }
    n = GetModuleFileNameW(nullptr, f, 1024);
    if (n && n < 400) {
        wstring at(f, n);
        at.resize(at.find_last_of(L'\\'));
        const wstring beside = at + L"\\data";
        bool source = false;
        for (wstring d = beside; !source; d.resize(d.find_last_of(L'\\'))) {
            source = GetFileAttributesW((d + L"\\.larp-root").c_str()) != INVALID_FILE_ATTRIBUTES;
            if (d.find_last_of(L'\\') == wstring::npos) break;
        }
        if (isDir(beside) && !source) return beside;
    }
    return local + L"\\larp\\data";
}

DWORD volumeSerialOf(const wstring& p) {
    wchar_t root[600];
    size_t k = 0;
    if (p.size() >= 3 && p[1] == L':' && p[2] == L'\\') {
        root[0] = p[0], root[1] = L':', root[2] = L'\\', k = 3;
    } else if (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\') {
        const size_t a = p.find(L'\\', 2);
        const size_t b = a == wstring::npos ? a : p.find(L'\\', a + 1);
        if (a == wstring::npos || b == wstring::npos || b + 1 >= 600) return 0;
        wmemcpy(root, p.c_str(), b + 1);
        k = b + 1;
    } else {
        return 0;
    }
    root[k] = 0;
    DWORD serial = 0;
    return GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0) ? serial : 0;
}
// The volume serial of the story's folder as Windows sees it through its handle, so a junction or short name to another volume still matches.
void updateStorySerial() {
    const Ours o;
    HANDLE h = CreateFileW(longPath(g_story).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const wstring real = finalOf(g_story);
        if (!real.empty()) h = CreateFileW(longPath(real).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                           FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    }
    DWORD serial = 0;
    if (h != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION i;
        if (GetFileInformationByHandle(h, &i)) serial = i.dwVolumeSerialNumber;
        CloseHandle(h);
    }
    if (!serial) serial = volumeSerialOf(g_story);
    g_storySerial = serial;
}

void begin(HMODULE self) {
    g_slot = TlsAlloc();
    wchar_t p[1024];
    DWORD n = GetModuleFileNameW(self, p, 1024);
    if (!n || n >= 1024) return;
    g_dir.assign(p, n);
    g_dir.resize(g_dir.find_last_of(L'\\') + 1);
    DeleteFileW((g_dir + L"SandboxSaves.log").c_str());
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", p, 1024);  // as Vodka does
    if (!n || n >= 400) return say("no LOCALAPPDATA: sandbox stays off");
    const wstring data = dataDir(wstring(p, n));
    if (data.empty()) return say("the folder of the saves couldn't be told: sandbox stays off");
    g_story = data + L"\\7952987A\\saves";
    g_room = wstring(p, n) + L"\\larp\\sandbox";
    if (g_room.size() + 16 >= 600) return say("the folder of the sandbox copy is too long: sandbox stays off");
    for (int i = 0; i < 2; ++i) swprintf(g_to[i], 600, L"%s\\saves-%d", g_room.c_str(), i + 1);
    if (g_slot != TLS_OUT_OF_INDEXES) findReal();
    updateStorySerial();
    const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    g_create = reinterpret_cast<CreateFn>(GetProcAddress(nt, "NtCreateFile"));
    g_open = reinterpret_cast<OpenFn>(GetProcAddress(nt, "NtOpenFile"));
    g_set = reinterpret_cast<SetFn>(GetProcAddress(nt, "NtSetInformationFile"));
    g_attr = reinterpret_cast<AttrFn>(GetProcAddress(nt, "NtQueryAttributesFile"));
    g_full = reinterpret_cast<AttrFn>(GetProcAddress(nt, "NtQueryFullAttributesFile"));
    g_write = reinterpret_cast<WriteFn>(GetProcAddress(nt, "NtWriteFile"));
    g_gather = reinterpret_cast<WriteGatherFn>(GetProcAddress(nt, "NtWriteFileGather"));
    if (!g_create || !g_open || !g_set || !g_attr || !g_full || !g_write || !g_gather) return say("Windows' file calls weren't found: sandbox stays off");
    {
        const Ours o;  // left from a crash: thrown away, the story is what counts. Not if a link is there (wipe looks)
        if (roomMine()) for (auto& t : g_to) wipe(t);
    }
    if (g_slot == TLS_OUT_OF_INDEXES) return say("no room for a mark on the threads: sandbox stays off");
    const HMODULE base = GetModuleHandleW(L"kernelbase.dll");
    int c = 0, wr = 0, gr = 0;
    for (HMODULE m : {base, GetModuleHandleW(L"kernel32.dll"), GetModuleHandleW(nullptr)}) {
        const int a = swapCall(m, g_create, onCreate), b = swapCall(m, g_open, onOpen), d = swapCall(m, g_set, onSet);
        swapCall(m, g_attr, onAttr);
        swapCall(m, g_full, onFull);
        wr += swapCall(m, g_write, onWrite);
        gr += swapCall(m, g_gather, onGather);
        if (m == base) c = (a > 0) + (b > 0) + (d > 0);
    }
    g_hooks = c;
    g_writeHooks = wr;
    g_gatherHooks = gr;
    say("ready: watching the save folder (%d of 3)", c);
    CloseHandle(CreateThread(nullptr, 0, guard, nullptr, 0, nullptr));
}
}  // namespace

extern "C" __declspec(dllexport) int SandboxGo(int op) {
    const int st = g_state;
    if (op == SANDBOX_GO_IN ? st != SANDBOX_STORY : op == SANDBOX_GO_BACK ? st != SANDBOX_ON && st != SANDBOX_WAITING : op == SANDBOX_GO_STAY ? st != SANDBOX_WAITING : true) return 0;
    return start(op);
}
// A save was loaded, says Sandbox.asi. 1: it was the story's and the lock opens; 0: not now; -1 no save was read; -2 it was made in sandbox.
extern "C" __declspec(dllexport) int SandboxLoaded() {
    if (g_state != SANDBOX_WAITING || g_busy) return 0;
    AcquireSRWLockShared(&g_lock);
    const std::vector<Read> r = g_reads;
    ReleaseSRWLockShared(&g_lock);
    for (const Read& x : r) say("read since: %ls, %s", x.file.c_str() + std::min(x.file.size(), x.file.find(L"\\SARC")), x.story ? "the story's" : "made in sandbox");
    if (r.empty()) return say("a load was seen, but no save was read: the lock stays on"), -1;
    if (!r.back().story) return say("the loaded save was made in sandbox: the lock stays on"), -2;
    return start(100) ? 1 : 0;
}
// The story's save folder, for Sandbox.asi: there is one place that knows it. How long it is; 0: not known. Nothing is written if it doesn't fit.
extern "C" __declspec(dllexport) int SandboxStory(wchar_t* out, int most) {
    if (int(g_story.size()) < most) wmemcpy(out, g_story.c_str(), g_story.size() + 1);
    return int(g_story.size());
}
extern "C" __declspec(dllexport) void SandboxNow(SandboxInfo* o) {
    o->state = g_state;
    o->busy = g_busy;
    o->seen = g_seen;
    o->turned = g_turned;
    o->denied = g_denied;
    o->changed = g_changed;
    o->bottom = g_bottom;
    AcquireSRWLockShared(&g_lock);
    snprintf(o->said, sizeof o->said, "%s", g_said);
    o->reads = int(g_reads.size());
    ReleaseSRWLockShared(&g_lock);
    const ULONGLONG w = g_wrote;
    o->sinceSave = w ? int((GetTickCount64() - w) / 1000) : -1;
}

BOOL APIENTRY DllMain(HMODULE self, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&SandboxGo), &self);
        begin(self);
    }
    return TRUE;
}
