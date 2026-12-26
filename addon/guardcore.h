// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// guardcore.h: the online guard's checks that need nothing but Windows (docs\GOAL.md section 0: never a tool for Rockstar's online).
// guard.h uses them in Sandbox.asi and RykersOutfits.asi; room.h uses them in SandboxInput.dll, which acts before the game starts. The includer has
// <windows.h> and <string>. Unknown means off. Design: launchprep\guard\GUARD-V1.md.
#pragma once
#include "../sandbox/public.h"  // the one switch RYKERS_PUBLIC (0 in the friends' build): the same in all three programs
namespace vguard {
constexpr uint32_t kStamp = 1794606036u, kSize = 0x0B06D000u;  // 1.0.2.1: the exe's PE time stamp and image size
constexpr int kMinVodka[3] = {0, 6, 3};                        // the oldest Vodka on today's line with its network cut (net.rs)
constexpr bool kPublic = RYKERS_PUBLIC != 0;  // the public build: Old LarpCity is refused

inline std::string readSmall(const std::wstring& path) {  // the first 4 KB of a file; empty if it isn't there
    std::string s;
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return s;
    char b[4096];
    DWORD n = 0;
    if (ReadFile(f, b, sizeof b, &n, nullptr)) s.assign(b, n);
    CloseHandle(f);
    return s;
}
inline std::string firstAfter(const std::string& s, const char* what) {  // the rest of the first line that begins so
    const size_t at = ("\n" + s).find(std::string("\n") + what);
    if (at == std::string::npos) return std::string();
    const size_t from = at + strlen(what), end = s.find('\n', from);
    return s.substr(from, end == std::string::npos ? std::string::npos : end - from);
}
// "0.7.6", "v0.7.6", "0.7.6-beta.1", "0.7.6 - text": three numbers. "0.7", "0f331e0" (a commit), "0.7.6x", "": no version
inline bool number(const std::string& s, int out[3]) {
    const char* p = s.c_str() + (!s.empty() && (s[0] == 'v' || s[0] == 'V'));
    int v[3];
    for (int i = 0; i < 3; ++i) {
        if (i && *p++ != '.') return false;
        if (*p < '0' || *p > '9') return false;
        v[i] = 0;
        for (int d = 0; *p >= '0' && *p <= '9'; ++p)
            if (++d > 4) return false;
            else v[i] = v[i] * 10 + (*p - '0');
    }
    if (*p && *p != '-' && *p != '+' && *p != ' ' && *p != '\r' && *p != '\n') return false;
    return out[0] = v[0], out[1] = v[1], out[2] = v[2], true;
}
inline bool atLeast(const int v[3], const int w[3]) {  // as numbers: 0.10.0 is newer than 0.9.9
    for (int i = 0; i < 3; ++i)
        if (v[i] != w[i]) return v[i] > w[i];
    return true;
}
// The version of the Vodka at exe, from the runner's own files; false: unknown. A release zip: CHANGELOG.md beside vodka.exe, its first "## 0.7.6"
// heading (the release script refuses a build where that and the launcher's version disagree). A launcher build: <src>\.launcher-source
// "tag=v0.7.6", <src> up to 4 folders above vodka.exe; built from a branch (no tag): the newest heading of <src>\CHANGELOG.md.
inline bool vodkaNumberAt(std::wstring dir, int v[3], std::string* from) {
    size_t cut = dir.find_last_of(L"\\/");
    if (cut == std::wstring::npos) return false;
    dir.resize(cut);
    if (number(firstAfter(readSmall(dir + L"\\CHANGELOG.md"), "## "), v)) return *from = "CHANGELOG.md beside vodka.exe", true;
    for (int i = 0; i < 4; ++i) {  // ...\sources\vodka\target\release\vodka.exe
        if ((cut = dir.find_last_of(L"\\/")) == std::wstring::npos) break;
        dir.resize(cut);
        const std::string note = readSmall(dir + L"\\.launcher-source");
        if (note.empty()) continue;
        if (number(firstAfter(note, "tag="), v)) return *from = "the launcher's note", true;
        return number(firstAfter(readSmall(dir + L"\\CHANGELOG.md"), "## "), v) && (*from = "the source's CHANGELOG.md", true);
    }
    return false;
}
inline std::wstring exePath() {  // the program that runs the game: vodka.exe
    wchar_t p[1024];
    const DWORD n = GetModuleFileNameW(nullptr, p, 1024);
    return n && n < 1024 ? std::wstring(p, n) : std::wstring();
}
inline std::wstring fileOf(const std::wstring& path) {
    const size_t cut = path.find_last_of(L"\\/");
    return cut == std::wstring::npos ? path : path.substr(cut + 1);
}
inline bool earlierOff() {  // a running check switched the mod off in this game (process value: both .asi see it, and it outlives Insert)
    wchar_t b[4];
    return GetEnvironmentVariableW(L"RYKERS_GUARD_OFF", b, 4) == 1 && b[0] == L'1';
}
// SandboxInput.dll, before the game starts: what can be known that early (the build is checked by room.h itself, the network cut later by
// Sandbox.asi). Null: go on; otherwise why not.
inline const char* runnerRefused(const std::wstring& exe, bool publicBuild) {
    const std::wstring name = fileOf(exe);
    if (!_wcsicmp(name.c_str(), L"larp.exe")) return publicBuild ? "the Old LarpCity runner isn't supported in this build" : nullptr;
    if (_wcsicmp(name.c_str(), L"vodka.exe")) return "the game isn't run by Vodka";
    int v[3];
    std::string from;
    if (!vodkaNumberAt(exe, v, &from)) return "Vodka's version is unknown";
    if (!atLeast(v, kMinVodka)) return "this Vodka is too old (0.6.3 or newer)";
    return earlierOff() ? "it was switched off earlier in this game" : nullptr;
}
}  // namespace vguard
