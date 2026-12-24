// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The map mounter (mounter\AUTOMOUNT.md beside automount.py). automount.py finds new maps of the player's OWN games on this PC (Half-Life 2, its
// episodes, Lost Coast, HL2 Workshop, Garry's Mod and its Workshop, Black Mesa and its Workshop), converts them into the mesh folder and adds them to
// maps.txt by itself; the tab Maps then reads maps.txt again because it changed (maps.h refresh). Nothing is downloaded or shared. Here only: start it
// in the background when Sandbox starts and when the tab Maps is opened (hidden, idle priority, never two at once, at most once a minute, never in story
// mode), and show its one status line, read from automount.status. Nothing here waits for it: CreateProcess returns at once, the status file is a few
// lines read every 2 s while the tab is open. The game closing doesn't stop a run: it finishes on its own (its lock file keeps a second one out).
// The small Python beside it (mounter\python, mounterpy.h) runs the scripts: players need no other program. It is compared with what we packed before it
// runs for the first time in a game; when it isn't whole nothing starts, and the tab Maps says what to press.
// It makes only the maps that were picked in the tab (mapcat.h): a click leaves a small request file and poke()s it; a plain run writes the
// catalogue. mapprops.py beside it does the same for props (hl2props.h). An older automount.py writes no catalogue: then the tab is as it was before.
// Rykers\mounter.txt, every line optional:  on=0 (off)  python=<python.exe>  script=<automount.py>  status=<automount.status>
// Defaults: python = <mods>\Rykers\mounter\python\python.exe (another one, python= here, is for people who work on the mounter, and isn't compared);
// script = <mods>\Rykers\mounter\automount.py, given --out <mesh folder> (Vodka's: mesh_dir in meshdraw.ini, else
// %LOCALAPPDATA%\larp\meshes), so maps.txt, the maps and automount.status all live in the mesh folder. With script= the old way: no --out, and the
// status in out\ beside that script.
// Included by maps.h, inside menu's namespace.
#pragma comment(lib, "advapi32.lib")
#include "mounterpy.h"
namespace mounter {
constexpr ULONGLONG kAgain = 60000;   // not started again within a minute
constexpr long long kShowRun = 900;   // s: a "looking" / "adding" line older than this is from a run that died: not shown
constexpr long long kShowDone = 600;  // s: how long "<n> new maps added" stays
constexpr char kBroken[] = "Maps can't be made right now. Open the Rykers Mod app and press Fix.";  // its Python or its scripts are missing or damaged. Why: only in the log
struct Status { bool busy = false, adds = false; std::string id, step; int pct = 0, stepno = 0, steps = 0; std::vector<std::string> queue; } g_status;  // what it is making, and what waits. adds: maps are being made, not only looked for
struct Cfg { bool on = true, packed = false, own = false; std::wstring python, script, status, out; } g_cfg;
HANDLE g_proc = nullptr;
ULONGLONG g_startAt = 0, g_readAt = 0, g_pokeAt = 0;
bool g_wasOn = false, g_wasTab = false, g_again = false, g_toldMissing = false, g_started = false, g_broken = false, g_show = false;
const char* g_waits = nullptr;  // a start that waits until our Python was looked through: why it was asked for
ULONGLONG g_lookedAt = 0;
bool g_looked = false;    // a run ended well: what there is to find is found
std::string g_line;  // what the tab shows under the maps; empty: nothing

std::wstring folderOf(const std::wstring& p) { const size_t s = p.find_last_of(L"\\/"); return s == std::wstring::npos ? std::wstring() : p.substr(0, s); }
bool isFile(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}
// ---- Steam's folders, for the games' own small files (gamestate.h) ----
std::wstring regText(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t b[1024];
    DWORD n = sizeof b;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return std::wstring();
    std::wstring s(b);
    for (wchar_t& c : s)
        if (c == L'/') c = L'\\';
    return s;
}
std::vector<std::wstring> steamLibraries() {  // Steam's folder, then every "path" in its libraryfolders.vdf
    std::vector<std::wstring> v;
    std::wstring steam = regText(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (steam.empty()) steam = regText(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath");
    if (steam.empty()) steam = L"C:\\Program Files (x86)\\Steam";
    v.push_back(steam);
    std::string text;
    if (!hl2core::readSmall(steam + L"\\steamapps\\libraryfolders.vdf", &text, 1 << 20)) return v;
    for (size_t at = 0; (at = text.find("\"path\"", at)) != std::string::npos;) {
        at += 6;
        const size_t a = text.find('"', at), b = a == std::string::npos ? a : text.find('"', a + 1);
        if (b == std::string::npos) break;
        std::string p;
        for (size_t i = a + 1; i < b; ++i) {
            if (text[i] == '\\' && i + 1 < b && text[i + 1] == '\\') ++i;
            p += text[i];
        }
        at = b + 1;
        if (!p.empty()) v.push_back(hl2core::widen(p));
    }
    return v;
}
void readCfg() {
    Cfg c;
    if (FILE* const f = file(L"Rykers\\mounter.txt", L"rb")) {
        char b[1024];
        while (fgets(b, sizeof b, f)) {
            const std::string l = trimmed(b);
            const size_t eq = l.find('=');
            if (l.empty() || l[0] == '#' || eq == std::string::npos) continue;
            const std::string k = trimmed(l.substr(0, eq)), v = trimmed(l.substr(eq + 1));
            if (k == "on") c.on = v != "0";
            else if (k == "python" && !v.empty()) c.python = hl2core::widen(v);
            else if (k == "script" && !v.empty()) c.script = hl2core::widen(v);
            else if (k == "status" && !v.empty()) c.status = hl2core::widen(v);
        }
        fclose(f);
    }
    if (c.python.empty() || !isFile(c.python)) c.python = modsDir() + L"Rykers\\mounter\\python\\python.exe", c.own = true;
    if (c.script.empty()) {  // ours, in the mods folder; it writes into the mesh folder Vodka draws from
        c.script = modsDir() + L"Rykers\\mounter\\automount.py", c.out = hl2core::meshDir(), c.packed = true;
        if (c.status.empty() && !c.out.empty()) c.status = c.out + L"\\automount.status";
    }
    if (c.status.empty() && !c.script.empty()) c.status = folderOf(c.script) + L"\\out\\automount.status";
    g_cfg = c;
}
bool running() {
    if (!g_proc) return false;
    if (WaitForSingleObject(g_proc, 0) == WAIT_TIMEOUT) return true;
    CloseHandle(g_proc), g_proc = nullptr;
    return false;
}
void known() { if (g_cfg.status.empty()) readCfg(); }
std::wstring stateDir() { return known(), folderOf(g_cfg.status); }  // automount.py's own files: catalog.txt, queue
const char* cant() {  // why nothing can be made here; null: it can
    known();
    if (!g_cfg.on) return "The map maker is switched off on this PC";
    if (!isFile(g_cfg.python) || (g_cfg.own && mounterpy::g_state == mounterpy::WRONG) || !isFile(g_cfg.script) || (g_cfg.packed && g_cfg.out.empty())) return kBroken;
    return nullptr;
}
std::wstring propScript() {  // mapprops.py: beside automount.py, or in mount\ under it (friends' packs). Empty: not there
    known();
    const std::wstring d = folderOf(g_cfg.script), in = d + L"\\mount\\mapprops.py", by = d + L"\\mapprops.py";
    return isFile(in) ? in : isFile(by) ? by : L"";
}
HANDLE launch(const std::wstring& script, const std::wstring& args, DWORD priority) {  // hidden; null: it couldn't be started (logged)
    std::wstring cmd = L"\"" + g_cfg.python + L"\" -I -B \"" + script + L"\" " + args;
    const std::wstring dir = folderOf(script);
    STARTUPINFOW si = {};
    si.cb = sizeof si, si.dwFlags = STARTF_USESHOWWINDOW, si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(g_cfg.python.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | priority, nullptr, dir.c_str(), &si, &pi)) {
        logf("mounter: %s couldn't be started (error %lu)", hl2core::narrow(script.substr(dir.empty() ? 0 : dir.size() + 1)).c_str(), GetLastError());
        if (g_cfg.own) mounterpy::g_state = mounterpy::UNLOOKED;  // whole before, and now it doesn't start: looked through again the next time
        return nullptr;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
bool ready(ULONGLONG t) {  // our Python may run. false: it is being looked through (well under a second mostly), or it isn't whole: cant() says so then
    using namespace mounterpy;
    if (!g_cfg.own || g_state == WHOLE) return true;
    if (g_state == WRONG && t - g_lookedAt > kAgain) g_state = UNLOOKED;  // a file may have come back (a virus scanner's quarantine)
    if (g_state == UNLOOKED) g_lookedAt = t, begin(folderOf(g_cfg.python));
    return false;
}
void start(const char* why, ULONGLONG t, bool now_ = false) {  // now_: a map was picked, so not once a minute only
    if (running() || (!now_ && g_started && t - g_startAt < kAgain)) return;
    readCfg();
    if (!g_cfg.on) return void(g_broken = false);
    const bool gone = !isFile(g_cfg.python) || !isFile(g_cfg.script) || (g_cfg.packed && g_cfg.out.empty());
    g_show = true;  // the tab Maps shows from now on, even with no maps yet: what the mounter does, or what to press
    g_waits = !gone && !ready(t) && mounterpy::g_state == mounterpy::LOOKING ? why : nullptr;  // tick() comes back to it
    if (g_waits) return;
    g_broken = gone || (g_cfg.own && mounterpy::g_state != mounterpy::WHOLE);
    if (g_broken) g_line = kBroken;
    if (g_broken && !g_toldMissing) {
        g_toldMissing = true;
        if (gone) logf("mounter: not started: %s isn't there", !isFile(g_cfg.python) ? hl2core::narrow(g_cfg.python).c_str() : !isFile(g_cfg.script) ? hl2core::narrow(g_cfg.script).c_str() : "the mesh folder");
        else logf("mounter: not started: Rykers\\mounter\\python isn't whole: %s", mounterpy::g_state == mounterpy::WRONG ? mounterpy::g_wrong.c_str() : "it couldn't be looked through");
    }
    if (g_broken) return;
    std::wstring args = L"--idle";
    if (g_cfg.packed) {
        CreateDirectoryW(g_cfg.out.c_str(), nullptr);  // %LOCALAPPDATA%\larp\meshes the first time
        args += L" --out \"" + g_cfg.out + L"\"";
    }
    const HANDLE p = launch(g_cfg.script, args, IDLE_PRIORITY_CLASS);
    if (!p) return void((g_broken = true, g_line = kBroken));  // Windows wouldn't start it
    g_proc = p, g_readAt = 0, g_started = true, g_startAt = t;
    logf("mounter: automount.py started in the background (%s)", why);
}
void poke(ULONGLONG t) {  // a request waits: a run that is going takes it by itself, else one is started. Not again and again: one of another program may hold the lock
    if (running() || (g_pokeAt && t - g_pokeAt < 8000)) return;
    g_pokeAt = t ? t : 1;
    start("a map was picked", t, true);
}
void readStatus() {  // automount.status: "state=", "time=" (unix seconds), "text=" lines
    std::string s, state, text;
    long long when = 0;
    Status n;
    if (g_broken) return g_status = n, void(g_line = kBroken);
    if (g_cfg.status.empty() || !hl2core::readSmall(g_cfg.status, &s, 1 << 17)) return g_status = n, void(g_line.clear());
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        const std::string l = trimmed(s.substr(i, e - i));
        if (!l.compare(0, 6, "state=")) state = l.substr(6);
        else if (!l.compare(0, 5, "time=")) when = atoll(l.c_str() + 5);
        else if (!l.compare(0, 5, "text=")) text = l.substr(5);
        else if (!l.compare(0, 3, "id=")) n.id = l.substr(3);
        else if (!l.compare(0, 5, "step=")) n.step = l.substr(5);
        else if (!l.compare(0, 4, "pct=")) n.pct = std::max(0, std::min(100, atoi(l.c_str() + 4)));
        else if (!l.compare(0, 7, "stepno=")) n.stepno = std::max(0, std::min(99, atoi(l.c_str() + 7)));
        else if (!l.compare(0, 6, "steps=")) n.steps = std::max(0, std::min(99, atoi(l.c_str() + 6)));
        else if (!l.compare(0, 6, "queue=")) { if (l.size() > 6) n.queue = split(l.substr(6), ','); }
        i = e + 1;
    }
    std::string clean;
    for (char c : text)
        if (c >= 32 && c < 127 && clean.size() < 100) clean += c;
    const long long age = static_cast<long long>(_time64(nullptr)) - when;
    const bool busy = state == "scan" || state == "adding";
    const bool works = running();  // a big map takes longer than kShowRun for one step
    n.busy = busy && age >= -60 && (age <= kShowRun || works);
    g_looked = state == "done" && !works;
    if (state != "adding" || !n.busy) n.id.clear(), n.queue.clear();
    const bool n_busy = n.busy;
    n.adds = n.busy && state == "adding";
    g_status = std::move(n);
    if (busy && !n_busy && age > kShowRun) g_line = "The map maker stopped before it was done. It goes on when you open this tab again";
    else if (clean.empty() || clean == "No new maps" || age < -60 || (age > (busy ? kShowRun : kShowDone) && !(busy && works))) g_line.clear();
    else g_line = clean;
}
std::string empty() {  // the tab with no map and nothing to get: why
    if (!g_cfg.on) return "The map maker is switched off on this PC";
    if (g_broken) return kBroken;
    if (g_looked) return "No game with maps was found on this PC. The games it works with are in the list on the left, installed from Steam.";
    if (g_started && !running() && !g_status.busy) return "No maps yet. They are made from your own games, like Half-Life 2.";  // it ended without a word
    return "Looking for maps in your own games...";
}
// allowed: Sandbox proper (maps.h tick); tab: the menu is open on the tab Maps
void look(ULONGLONG t) { if (t >= g_readAt) g_readAt = t + (g_status.busy ? 1000 : 2000), known(), readStatus(); }
// back: the player comes back from another window (Steam). came: a game is there now that the catalogue calls missing
void tick(bool allowed, bool tab, bool back, bool came, ULONGLONG t) {
    if (allowed && !g_wasOn) start("Sandbox starts", t);
    if (allowed && tab && !g_wasTab) start("the tab Maps is opened", t);
    if (back && !came) g_again = true;
    if (allowed && tab && came) g_again = false, start("a game was installed", t, true);
    else if (allowed && tab && g_again && !running() && (!g_started || t - g_startAt >= kAgain)) g_again = false, start("back from another window", t);
    if (allowed && g_waits && mounterpy::g_state != mounterpy::LOOKING) start(g_waits, t, true);
    g_wasOn = allowed, g_wasTab = allowed && tab;
    if (tab) look(t);
}
void unloading() { if (g_proc) CloseHandle(g_proc), g_proc = nullptr; }  // let go of the handle; the run itself goes on
}  // namespace mounter
