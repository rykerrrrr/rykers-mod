// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The keys the player walks with, when they aren't W A S D. Included by sandbox.cpp before the menu; from its last lines on GetAsyncKeyState and drawText are these.
//
// On a French keyboard people walk with Z Q S D: they set that in Vodka (F10, Key bindings). Then our Q (the menu) would open at every step to the left, our Z
// (take back) at every step forward, and SandboxInput.dll would keep both from the game: nobody could walk. So where Vodka walks left with Q, A and Q change places
// for all of the mod, and where it walks forward with Z, W and Z do: the menu, taking back, flying and driving lie under the same fingers as on any other keyboard,
// and every text says the letter that is on the key. Vodka's own file (bindings.ini) says it, read when it changed. What is typed is what is on the key, as ever.
// With Vodka's bindings switched off it reads these keys by their place, whatever is written on them: then the keyboard's own letters say it.
namespace playkeys {
bool g_aq = false, g_wz = false;
int key(int vk) {  // our key's name -> the key on this keyboard, and back
    if (g_aq && (vk == 'A' || vk == 'Q')) return vk ^ 'A' ^ 'Q';
    if (g_wz && (vk == 'W' || vk == 'Z')) return vk ^ 'W' ^ 'Z';
    return vk;
}
SHORT state(int vk) { return GetAsyncKeyState(key(vk)); }
std::wstring file() {  // as Vodka looks for it (its gameinput\mnk.rs)
    wchar_t b[1024];
    DWORD n = GetEnvironmentVariableW(L"LARP_MNK_BINDINGS", b, 1024);
    if (n && n < 1024) return b;
    const auto there = [](const std::wstring& f) { const DWORD a = GetFileAttributesW(f.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); };
    n = GetModuleFileNameW(nullptr, b, 1024);
    std::wstring dir(b, n < 1024 ? n : 0), at;
    const auto up = [&] { const size_t cut = dir.find_last_of(L"\\/"); dir.resize(cut == std::wstring::npos ? 0 : cut); };
    up();
    if (dir.size() > 4 && !_wcsicmp(dir.c_str() + dir.size() - 4, L"\\bin") && there(at = dir.substr(0, dir.size() - 4) + L"\\bindings.ini")) return at;
    if (there(at = dir + L"\\bindings.ini")) return at;
    for (const wchar_t* base : {L"LARP_DATA_DIR", L"LOCALAPPDATA"}) {
        n = GetEnvironmentVariableW(base, b, 1024);
        if (n && n < 1024) return std::wstring(b) + L"\\larp\\bindings.ini";
    }
    return {};
}
bool off(std::string v) {
    for (char& c : v) c = char(tolower(uint8_t(c)));
    return v == "0" || v == "off" || v == "false" || v == "no";
}
struct Said { bool aq = false, wz = false, unused = false; };
Said read(const std::string& text) {
    Said r;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string l = text.substr(at, end - at), w[2];
        at = end + 1;
        l.resize(std::min(l.find('#'), l.size()));
        const size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        for (const char c : l.substr(0, eq)) if (isalnum(uint8_t(c))) w[0] += char(tolower(uint8_t(c)));
        for (const char c : l.substr(eq + 1)) if (!isspace(uint8_t(c))) w[1] += char(toupper(uint8_t(c)));
        const std::string keys = "," + w[1] + ",";
        if (w[0] == "moveleft") r.aq = keys.find(",Q,") != std::string::npos;
        if (w[0] == "moveup") r.wz = keys.find(",Z,") != std::string::npos;
        if (w[0] == "enabled") r.unused = off(w[1]);
    }
    return r;
}
void look(ULONGLONG t) {  // each frame; every 2 seconds it looks whether the file changed
    static ULONGLONG at = 0;
    static uint64_t stamp = 1;
    static Said said;
    if (at && t - at < 2000) return;
    at = t ? t : 1;
    const std::wstring f = file();
    WIN32_FILE_ATTRIBUTE_DATA d{};
    const bool there = !f.empty() && GetFileAttributesExW(f.c_str(), GetFileExInfoStandard, &d);
    const uint64_t now = there ? (uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime) ^ d.nFileSizeLow : 0;
    if (now != stamp) {
        FILE* h = there ? _wfsopen(f.c_str(), L"rb", _SH_DENYNO) : nullptr;
        if (there && !h) return;  // Vodka writes it just now: the next time
        std::string text(h ? 32768 : 0, 0);
        if (h) text.resize(fread(&text[0], 1, text.size(), h)), fclose(h);
        said = read(text), stamp = now;
    }
    bool aq = said.aq, wz = said.wz;
    char off_[8] = "";
    const DWORD n = GetEnvironmentVariableA("LARP_MNK", off_, sizeof off_);
    if (said.unused || (n && n < sizeof off_ && off(off_))) {
        const HKL on = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
        aq = MapVirtualKeyExW(0x10, MAPVK_VSC_TO_VK, on) == 'A', wz = MapVirtualKeyExW(0x11, MAPVK_VSC_TO_VK, on) == 'Z';
    }
    if (aq != g_aq || wz != g_wz) logf("keys: the player walks with %s, so the menu is on %s and taking back on %s", aq && wz ? "Z Q S D" : aq ? "Q" : wz ? "Z" : "W A S D", aq ? "A" : "Q", wz ? "W" : "Z");
    g_aq = aq, g_wz = wz;
}
// A text of ours with the letters of this keyboard: Q and Z standing alone are always the keys; W and A only where they are said together (W is also the west of the map)
const char* said(const char* s) {  // never twice over the same text
    if (!s || (!g_aq && !g_wz)) return s;
    static std::string o;
    static const std::pair<const char*, const char*> both[] = {{"W A S D", "\2"}, {"W and S", "\1 and S"}, {"W   S", "\1   S"}, {"A   D", "\3   D"}, {"like W.", "like \1."}, {": W still", ": \1 still"}};
    o = s;
    for (const auto& b : both) for (size_t at; (at = o.find(b.first)) != std::string::npos;) o.replace(at, strlen(b.first), b.second);
    const auto word = [&](size_t i) { return (i == 0 || !(isalnum(uint8_t(o[i - 1])) || o[i - 1] == '\'' || o[i - 1] == '#' || uint8_t(o[i - 1]) > 127)) && (i + 1 == o.size() || !(isalnum(uint8_t(o[i + 1])) || o[i + 1] == '\'' || uint8_t(o[i + 1]) > 127)); };
    for (size_t i = 0; i < o.size(); ++i) if ((o[i] == 'Q' || o[i] == 'Z') && word(i)) o[i] = char(key(o[i]));
    for (size_t at; (at = o.find('\2')) != std::string::npos;) o.replace(at, 1, std::string(1, char(key('W'))) + " " + char(key('A')) + " S D");
    std::replace(o.begin(), o.end(), '\1', char(key('W')));
    std::replace(o.begin(), o.end(), '\3', char(key('A')));
    return o.c_str();
}
}  // namespace playkeys
#define GetAsyncKeyState(vk) playkeys::state(vk)
#define drawText(s, ...) drawText(playkeys::said(s), __VA_ARGS__)
