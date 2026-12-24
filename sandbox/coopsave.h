// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Co-op in story: a copy of the story's saves before a host starts, on the host's own computer. Included by sandbox.cpp, outside menu.h.
//
// SandboxSaves.dll copies the saves only on the way into sandbox, and saves.cpp isn't to be changed for this. So the copy is made here, the way
// lockNow() makes its own: every file read (never opened in a way that could be in the game's way), written to a new folder in
// Documents\GTA6 save backups, read back and compared, and the story's folder looked at again afterwards: if the game saved meanwhile, once more.
// Nothing in the story's folder is ever opened for writing, and nothing anywhere is deleted or written over: a copy that didn't work out keeps the
// words "not finished" in its name. The folders come from this computer's own LOCALAPPDATA and Documents, as the DLL's do.
// Better, some day: an export of the DLL ("copy only") that runs lockNow()'s first half, so there is one copy routine and not two.
#pragma once
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
namespace coopsave {
using std::wstring;
enum { IDLE, WORKING, DONE, FAILED };
std::atomic<int> g_is{IDLE};
std::atomic<int> g_files{0};
HANDLE g_thread = nullptr;
typedef std::vector<std::pair<wstring, std::pair<ULONGLONG, ULONGLONG>>> Tale;  // file, size, hash: sorted by the file's name

bool isDir(const wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
bool listAll(const wstring& root, const wstring& at, std::vector<wstring>* files, std::vector<wstring>* dirs) {
    WIN32_FIND_DATAW f;
    const HANDLE h = FindFirstFileW((root + at + L"\\*").c_str(), &f);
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
bool slurp(const wstring& f, std::vector<char>* out, FILETIME* when = nullptr) {  // shared with everybody: the game is never refused anything because of this
    const HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n{};
    bool good = GetFileSizeEx(h, &n) && n.QuadPart < (64ll << 20);
    if (good) {
        out->resize(size_t(n.QuadPart));
        DWORD got = 0;
        good = out->empty() || (ReadFile(h, out->data(), DWORD(out->size()), &got, nullptr) && got == out->size());
    }
    if (when) GetFileTime(h, nullptr, nullptr, when);
    CloseHandle(h);
    return good;
}
ULONGLONG hashOf(const std::vector<char>& d) {
    ULONGLONG h = 0xcbf29ce484222325ull;
    for (char c : d) h = (h ^ uint8_t(c)) * 0x100000001b3ull;
    return h;
}
bool makeDirs(const wstring& p) {
    if (isDir(p)) return true;
    const size_t k = p.find_last_of(L'\\');
    if (k == wstring::npos || k < 3 || !makeDirs(p.substr(0, k))) return false;
    return CreateDirectoryW(p.c_str(), nullptr) || isDir(p);
}
bool spill(const wstring& f, const std::vector<char>& d, const FILETIME& when) {  // only ever a new file
    const HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool good = (d.empty() || WriteFile(h, d.data(), DWORD(d.size()), &put, nullptr)) && put == d.size() && FlushFileBuffers(h);
    SetFileTime(h, nullptr, nullptr, &when);  // the game's list shows the time
    CloseHandle(h);
    return good;
}
bool halfMade(const std::vector<wstring>& dirs) {  // a save being written right now
    return std::any_of(dirs.begin(), dirs.end(), [](const wstring& d) { return d.size() > 4 && !d.compare(d.size() - 4, 4, L".new"); });
}
bool taleOf(const wstring& root, Tale* t) {
    std::vector<wstring> files, dirs;
    if (!listAll(root, L"", &files, &dirs) || halfMade(dirs)) return false;  // a save half made is never opened: the game couldn't give it its name then
    t->clear();
    std::sort(files.begin(), files.end());
    for (const wstring& f : files) {
        std::vector<char> d;
        if (!slurp(root + f, &d)) return false;
        t->push_back({f, {d.size(), hashOf(d)}});
    }
    return true;
}
bool places(wstring* story, wstring* docs) {
    *story = storyFolder();  // as the DLL has it
    *docs = copyplace::folder();
    return !story->empty() && !docs->empty();
}
bool once(const wstring& story, const wstring& to) {
    std::vector<wstring> files, dirs;
    Tale before, copy, after;
    if (!isDir(story) || !listAll(story, L"", &files, &dirs) || files.empty() || halfMade(dirs)) return false;
    if (!taleOf(story, &before) || isDir(to)) return false;
    ULONGLONG size = 0;
    for (const auto& f : before) size += f.second.first;
    if (!copyplace::roomFor(to, size) || !makeDirs(to)) return false;
    for (const wstring& d : dirs) if (!makeDirs(to + d)) return false;
    for (const wstring& f : files) {
        std::vector<char> d;
        FILETIME when{};
        if (!slurp(story + f, &d, &when) || !spill(to + f, d, when)) return false;
    }
    if (!taleOf(to, &copy) || !taleOf(story, &after)) return false;
    g_files = int(copy.size());
    return copy == before && after == before;  // whole, and the game didn't save meanwhile
}
DWORD WINAPI work(void*) {
    wstring story, docs;
    bool good = places(&story, &docs);
    for (int go = 0; go < 3 && good; ++go) {
        SYSTEMTIME n;
        GetLocalTime(&n);
        wchar_t stamp[90];
        swprintf(stamp, 90, L"\\%04d-%02d-%02d %02d%02d%02d before co-op (Vodka)", n.wYear, n.wMonth, n.wDay, n.wHour, n.wMinute, n.wSecond);
        const wstring to = docs + stamp, half = copyplace::unfinished(to);
        if (once(story, half) && copyplace::finish(half, to)) { g_is = DONE; return 0; }
        Sleep(2500);  // the game was saving: let it finish
    }
    g_is = FAILED;
    return 0;
}
bool start() {  // false: one is being made already
    int idle = IDLE;
    if (!g_is.compare_exchange_strong(idle, WORKING)) return false;
    if (g_thread) CloseHandle(g_thread);
    g_thread = CreateThread(nullptr, 0, work, nullptr, 0, nullptr);
    if (!g_thread) g_is = FAILED;
    return true;
}
void wait() {  // the add-on is being taken out (Insert): its code mustn't go while the copy runs
    if (g_thread) WaitForSingleObject(g_thread, 20000), CloseHandle(g_thread);
    g_thread = nullptr;
}
void forget() {  // the next start makes a new one
    int done = DONE, failed = FAILED;
    if (!g_is.compare_exchange_strong(done, IDLE)) g_is.compare_exchange_strong(failed, IDLE);
}
}  // namespace coopsave
