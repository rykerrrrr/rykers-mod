// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Where the copies of the saves go, for the three that make one: saves.cpp (SandboxSaves.dll), counts.h and coopsave.h. pack\files\common.ps1 does the same.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <string>
namespace copyplace {
using std::wstring;
constexpr ULONGLONG kSpare = 200ull << 20;  // stays free: with a full disk the game couldn't save any more

wstring folder() {  // Documents\GTA6 save backups; "": none
    PWSTR p = nullptr;
    wstring s;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p)) && p) s = p;
    CoTaskMemFree(p);
    if (s.empty()) {  // Windows gives nothing when its Documents folder is gone, as after taking OneDrive away: the user's own, made when it is needed
        wchar_t e[600];
        const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", e, 600);
        if (n > 2 && n < 580 && e[1] == L':') s = wstring(e, n) + L"\\Documents";
    }
    return s.empty() ? s : s + L"\\GTA6 save backups";
}
// The name a copy has until it is whole and compared, so that one cut off halfway never looks like a good one. The date and time are enough:
// the paths in it aren't longer than in the end.
wstring unfinished(const wstring& to) {
    const size_t k = to.find_last_of(L'\\') + 1;
    return to.substr(0, k + 17) + L", not finished";
}
bool finish(const wstring& from, const wstring& to, const std::atomic<bool>* stop = nullptr) {  // a few times: OneDrive or a virus scanner may be reading in it
    for (int i = 0; i < 20; ++i) {
        if (stop && stop->load()) return false;  // the add-on is going: no wait left for this name
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        for (int k = 0; k < 5; ++k) {  // 250 ms between tries, in short steps: a stopping add-on ends at once
            if (stop && stop->load()) return false;
            Sleep(50);
        }
    }
    return false;
}
bool roomFor(wstring dir, ULONGLONG bytes) {  // the folder needn't be there yet. Where Windows can't say how much is free, the writing itself will tell
    ULARGE_INTEGER free{};
    for (;;) {
        if (GetDiskFreeSpaceExW((dir + L"\\").c_str(), &free, nullptr, nullptr)) return free.QuadPart >= bytes + kSpare;
        const size_t k = dir.find_last_of(L'\\');
        if (k == wstring::npos || k < 2) return true;
        dir.resize(k);
    }
}
}  // namespace copyplace
