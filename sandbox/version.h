// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What this copy of the mod is called, and which Vodka runs the game. make-pack.ps1 reads the number from here. Included by menu.h in front of peers.h.
constexpr char kModVersion[] = "0.10.1";
#define RYKERS_NAMED "0.10 Early Access Alpha"  // what players read: F4, All Keys, the start screen; the number above is for files, updates and friends
constexpr char kModShown[] = RYKERS_NAMED;
std::string plainVersion(const std::string& s) {  // "v0.6.3 " -> "0.6.3"; only letters, numbers, dots and dashes, 12 of them
    std::string r;
    for (const char c : s) {
        if (r.empty() && (c == 'v' || c == 'V' || c == ' ')) continue;
        if (!(isalnum(uint8_t(c)) || c == '.' || c == '-') || uint8_t(c) > 127 || r.size() >= 12) break;
        r += c;
    }
    return r;
}
std::string versionIn(const std::wstring& dir) {  // the launcher's note beside Vodka's source, else the first heading of its change log. The program itself doesn't say
    const auto read = [](const std::wstring& path) {
        std::string s;
        const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return s;
        char b[4096];
        DWORD n = 0;
        if (ReadFile(f, b, sizeof b, &n, nullptr)) s.assign(b, n);
        CloseHandle(f);
        return s;
    };
    const auto after = [](const std::string& s, const char* what) {  // a line that begins so
        const size_t at = ("\n" + s).find(std::string("\n") + what);
        return at == std::string::npos ? std::string() : plainVersion(s.substr(at + strlen(what), 40));
    };
    const std::string note = read(dir + L"\\.launcher-source"), v = after(note, "tag="), head = after(note, "built=");
    if (!v.empty()) return v;
    if (!head.empty()) return head.substr(0, 7);
    const std::string log = after(read(dir + L"\\CHANGELOG.md"), "## ");
    return !log.empty() && isdigit(uint8_t(log[0])) ? log : std::string();
}
std::string& vodkaVersion() {  // looked up once; empty if nothing says it
    static std::string v = [] {
        wchar_t p[1024];
        const DWORD n = GetModuleFileNameW(nullptr, p, 1024);
        std::wstring dir(p, n < 1024 ? n : 0);
        std::string r;
        for (int i = 0; i < 5 && r.empty(); ++i) {  // ...\vodka\target\release\vodka.exe, or a folder of its own
            const size_t cut = dir.find_last_of(L"\\/");
            if (cut == std::wstring::npos) break;
            dir.resize(cut);
            r = versionIn(dir);
        }
        logf("Rykers Mod %s (" RYKERS_NAMED "), Vodka %s", kModVersion, r.empty() ? "of an unknown version" : r.c_str());
        return r;
    }();
    return v;
}
