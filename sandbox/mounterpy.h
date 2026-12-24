// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The small Python of the map mounter, <mods>\Rykers\mounter\python (python.org's own files and numpy's, put there by our pack; mounter\runtime\make-runtime.py
// makes the folder). Before it runs for the first time in a game, every file in it is compared with what we packed, by SHA-256: a half copied pack, a file that a
// virus scanner took away or one that somebody swapped is told in one line, and nothing is started. files.txt in it lists them all; its own SHA-256 is kPythonList.
// Reads only, beside the game (43 MB, once). Nothing of the game in here, so test\mounterpy.cpp tests it alone. Included by mounter.h, inside
// menu's namespace; it needs windows.h, bcrypt.h, <atomic>, <map> and <string> before.
namespace mounterpy {
constexpr char kPythonList[] = "b1bb71b0acad836910506598bee6ce70cd48588ee1744aeeb5f148b32f315f22";  // make-runtime.py says it at its end
std::string shaOf(const std::wstring& path, long long* size = nullptr, std::string* text = nullptr) {  // hex; empty: it can't be read. text: what is in it too (a small file)
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return "";
    BCRYPT_ALG_HANDLE a = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = !BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0) && !BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0);
    std::string buf(1 << 18, 0), out;
    long long all = 0;
    for (DWORD n = 0; ok;) {
        ok = ReadFile(f, &buf[0], DWORD(buf.size()), &n, nullptr) != 0;
        if (!ok || !n) break;
        all += n, ok = !BCryptHashData(h, reinterpret_cast<PUCHAR>(&buf[0]), n, 0);
        if (text && all < 1 << 20) text->append(buf, 0, n);
    }
    uint8_t d[32];
    if (ok && !BCryptFinishHash(h, d, 32, 0)) for (const uint8_t b : d) out += "0123456789abcdef"[b >> 4], out += "0123456789abcdef"[b & 15];
    if (h) BCryptDestroyHash(h);
    if (a) BCryptCloseAlgorithmProvider(a, 0);
    CloseHandle(f);
    if (size) *size = all;
    return out;
}
std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}
struct One { std::string sha; long long size = 0; bool there = false; };
std::string look(const std::wstring& dir, const std::string& below, std::map<std::string, One>& all, int deep = 0) {  // what is in the folder but not in the list, if Python or Windows could load it
    std::string bad;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return below.empty() ? "the folder isn't there" : "";
    do {
        const std::wstring w = d.cFileName;
        if (w == L"." || w == L"..") continue;
        std::string n;
        for (const wchar_t c : w) n += c < 128 ? char(c) : '?';
        const std::string rel = lower(below + n);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT || deep > 8) bad = rel + " leads out of the folder";
            else bad = look(dir + L"\\" + w, rel + "\\", all, deep + 1);
        } else if (const auto i = all.find(rel); i != all.end()) {
            if ((static_cast<long long>(d.nFileSizeHigh) << 32 | d.nFileSizeLow) != i->second.size) bad = rel + " has another size";
            i->second.there = true;
        } else {
            const size_t p = rel.rfind('.');
            const std::string e = p == std::string::npos ? "" : rel.substr(p);
            if (e == ".py" || e == ".pyd" || e == ".dll" || e == ".exe" || e == ".pth" || e == "._pth") bad = rel + " isn't one of ours";
        }
    } while (bad.empty() && FindNextFileW(h, &d));
    FindClose(h);
    return bad;
}
std::string wrong(const std::wstring& dir, const char* list = kPythonList) {  // empty: whole, and only what we packed. Else the first thing that isn't right, for the log
    std::string text;
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) return "the folder isn't there";
    if (shaOf(dir + L"\\files.txt", nullptr, &text) != list) return "files.txt is missing or isn't the one of this version";
    std::map<std::string, One> all;
    for (size_t i = text.find('\n'); i != std::string::npos && i + 1 < text.size();) {  // "<sha> <size> <file>"; the first line says what it is
        const size_t e = text.find('\n', i + 1), b = text.find(' ', i + 66);
        if (e == std::string::npos || b == std::string::npos || b > e) return "files.txt can't be read";
        all[lower(text.substr(b + 1, e - b - 1))] = {text.substr(i + 1, 64), atoll(text.c_str() + i + 66), false};
        i = e;
    }
    all["files.txt"] = {list, static_cast<long long>(text.size()), true};
    if (const std::string s = look(dir, "", all); !s.empty()) return s;  // quick, before anything big is read
    for (const auto& f : all) if (!f.second.there) return f.first + " is missing";
    for (const auto& f : all) {
        std::wstring w(f.first.begin(), f.first.end());
        if (f.first != "files.txt" && shaOf(dir + L"\\" + w) != f.second.sha) return f.first + " isn't as we packed it";
    }
    return "";
}
// ---- Beside the game ----
enum { UNLOOKED, LOOKING, WHOLE, WRONG };
std::atomic<int> g_state{UNLOOKED};
std::wstring g_dir;   // the thread's own while it is LOOKING
std::string g_wrong;
DWORD WINAPI thread(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    g_wrong = wrong(g_dir);
    g_state = g_wrong.empty() ? WHOLE : WRONG;
    HMODULE self = nullptr;  // held since begin(), so the file can't go while this runs
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&thread), &self);
    FreeLibraryAndExitThread(self, 0);
}
void begin(const std::wstring& dir) {
    HMODULE self = nullptr;
    g_dir = dir, g_state = LOOKING;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&thread), &self)) {
        if (const HANDLE h = CreateThread(nullptr, 0, thread, nullptr, 0, nullptr)) return void(CloseHandle(h));
        FreeLibrary(self);
    }
    g_state = UNLOOKED;  // no thread to be had: the next click tries again
}
}  // namespace mounterpy
