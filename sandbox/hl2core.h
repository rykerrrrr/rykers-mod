// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Props of other games the player has mounted (converted from their own install by the mount tools), shown in the spawn menu's
// Props tab, Mounted Games. mapprops.py (the mounter) lists them and makes one when it is first picked. This file is the part without the game: where the files are, which of them are props,
// which GTA prop carries each one (the "host"), where on the host the mesh is drawn, and the dupe line. No natives in here,
// so test\hl2props.cpp checks all of it outside the game. The rest is in hl2props.h (in the game) and meshdraw.h (Vodka).
//
// Nothing of another game is written in this code: the list is whatever the player's mesh folder holds, by file name. The files
// are the player's own conversions; they never ship with the mod and are never copied by it. Vodka reads them where they are.
#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace hl2core {

struct Game { const char* id; const char* name; };
constexpr Game kGames[] = {{"hl2", "Half-Life 2"}};  // whose maps.txt the tab Maps reads (maps.h). Props: any game the player has, by the short name mapprops.py gave it
constexpr size_t kMostProps = 20000, kMostGames = 60, kMostName = 60;  // of one game; of games; letters of a prop's name
bool gameOk(const std::string& id) {  // it is a folder's name: small letters and digits only
    return !id.empty() && id.size() <= 12 && std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}

// ---- The mesh folder: found the way Vodka finds it (larp-gpu meshdraw.rs config(): same process, same environment) ----------
std::string trimmed(const std::string& s, const char* also = "") {
    size_t a = 0, b = s.size();
    auto cut = [&](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f' || (c && strchr(also, c)); };
    while (a < b && cut(s[a])) ++a;
    while (b > a && cut(s[b - 1])) --b;
    return s.substr(a, b - a);
}
// The text of a meshdraw.ini: the last "mesh_dir = ..." line, as Vodka's parse_config reads it (";" or "#" start a comment anywhere,
// "[...]" lines are skipped, keys in any case, quotes around the value taken off). False: no such line.
bool iniMeshDir(const std::string& text, std::string* dir) {
    bool found = false;
    size_t at = 0;
    while (at <= text.size()) {
        size_t to = text.find('\n', at);
        if (to == std::string::npos) to = text.size();
        std::string line = text.substr(at, to - at);
        at = to + 1;
        line = trimmed(line.substr(0, line.find_first_of(";#")));
        if (line.empty() || line[0] == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trimmed(line.substr(0, eq));
        for (char& c : k) c = char(tolower(uint8_t(c)));
        if (k != "mesh_dir") continue;
        std::string v = trimmed(line.substr(eq + 1));
        size_t q0 = 0, q1 = v.size();  // Rust's trim_matches('"'): all of them at both ends
        while (q0 < q1 && v[q0] == '"') ++q0;
        while (q1 > q0 && v[q1 - 1] == '"') --q1;
        *dir = v.substr(q0, q1 - q0);
        found = true;
    }
    return found;
}
std::wstring widen(const std::string& utf8) {
    if (utf8.empty()) return L"";
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring w(size_t(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {  // UTF-8
    if (w.empty()) return "";
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}
bool envOf(const wchar_t* name, std::wstring* out) {  // also when it is set to nothing, as Rust's var_os
    SetLastError(0);
    wchar_t b[2048];
    const DWORD n = GetEnvironmentVariableW(name, b, 2048);
    if (n == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) return false;
    if (n >= 2048) return false;
    out->assign(b, n);
    return true;
}
bool readSmall(const std::wstring& path, std::string* s, size_t most = 1 << 16) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    char b[4096];
    for (size_t n; s->size() < most && (n = fread(b, 1, sizeof b, f)) > 0;) s->append(b, n);
    fclose(f);
    return true;
}
// LARP_DRAW_MESHES, else mesh_dir in the file LARP_MESHDRAW_CONFIG names or %LOCALAPPDATA%\larp\meshdraw.ini, else %LOCALAPPDATA%\larp\meshes.
// Without a slash at the end. Empty: none.
std::wstring meshDir() {
    std::wstring d, cfg, local;
    const bool hasLocal = envOf(L"LOCALAPPDATA", &local);
    bool set = false;
    if (envOf(L"LARP_MESHDRAW_CONFIG", &cfg) || (hasLocal && (cfg = local + L"\\larp\\meshdraw.ini", true))) {
        std::string text, v;
        if (readSmall(cfg, &text) && iniMeshDir(text, &v)) d = widen(v), set = true;
    }
    if (envOf(L"LARP_DRAW_MESHES", &d)) set = true;
    if (!set && hasLocal) d = local + L"\\larp\\meshes";
    while (d.size() > 3 && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
    return d;
}

// ---- A game's props: the .glb files of its folder ---------------------------------------------------------------------------
struct Prop {
    std::string name;            // the file name without .glb
    bool sized = false;          // the converter's sidecar <name>.json said how big it is
    float w = 0, d = 0, h = 0;   // metres, GTA's axes (x right, y front, z up)
};
bool nameOk(const std::string& n) {  // what goes into Vodka's names, the menu and a dupe's line: plain, short, no way out of the folder
    if (n.empty() || n.size() > kMostName || n.find("..") != std::string::npos || n[0] == '.' || n[0] == '-') return false;
    return std::all_of(n.begin(), n.end(), [](char c) { return isalnum(uint8_t(c)) || c == '_' || c == '-' || c == '.'; });
}
const char* jsonValue(const std::string& j, const char* key) {  // the text after "key": (no full JSON reader: the converter writes this file)
    const std::string k = std::string("\"") + key + "\"";
    const size_t at = j.find(k);
    if (at == std::string::npos) return nullptr;
    const char* p = j.c_str() + at + k.size();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (*p != ':') return nullptr;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}
// From the sidecar: false when the file is to stay out (a body with joints: people come later).
bool readSidecar(const std::string& j, Prop* p) {
    if (const char* v = jsonValue(j, "joints"))
        if (strtol(v, nullptr, 10) > 0) return false;
    const char* v = jsonValue(j, "size_m");
    if (!v || *v != '[') return true;
    float s[3] = {};
    const char* q = v + 1;
    for (int i = 0; i < 3; ++i) {
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n' || (i && *q == ',')) ++q;
        char* e = nullptr;
        s[i] = strtof(q, &e);
        if (e == q || !std::isfinite(s[i]) || s[i] <= 0.001f || s[i] > 100.f) return true;
        q = e;
    }
    p->w = s[0], p->d = s[2], p->h = s[1];  // glTF is y up: GTA's (x, y, z) are glTF's (x, z, y), as Vodka's loader and Blender turn them
    p->sized = true;
    return true;
}
std::wstring propsDir(const std::wstring& meshes, const std::string& game) { return meshes + L"\\" + widen(game) + L"\\props"; }
bool isFile(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
uint64_t stampOf(const std::wstring& path) {  // of a file; 0: it isn't there
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    return ((uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ uint64_t(a.nFileSizeLow) << 20) | 1;
}
// mounted\\games.txt (mapprops.py): "RYKERS PROPGAMES 1", then "game <id> <how many> <title>". A bad line is left out.
struct Mounted { std::string id, title; int count = 0; };
std::vector<Mounted> readGames(const std::string& text) {
    std::vector<Mounted> v;
    size_t at = text.find('\n');
    if (at == std::string::npos || trimmed(text.substr(0, at)) != "RYKERS PROPGAMES 1") return v;
    while (at != std::string::npos && v.size() < kMostGames) {
        const size_t to = text.find('\n', ++at);
        const std::string l = trimmed(text.substr(at, to == std::string::npos ? to : to - at));
        at = to;
        const size_t a = l.find(' ', 5), b = a == std::string::npos ? a : l.find(' ', a + 1);
        if (l.compare(0, 5, "game ") || b == std::string::npos) continue;
        Mounted m;
        m.id = l.substr(5, a - 5), m.count = atoi(l.c_str() + a + 1);
        for (char c : l.substr(b + 1))
            if (c >= 32 && c < 127 && c != '|' && m.title.size() < 40) m.title += c;
        if (gameOk(m.id) && !m.title.empty() && m.count > 0 && std::none_of(v.begin(), v.end(), [&](const Mounted& x) { return x.id == m.id; })) v.push_back(m);
    }
    return v;
}
// mounted\\<id>.txt: "RYKERS PROPS 1", then "p <name>|<the game's own path>". Only the name is used here.
std::vector<std::string> readNames(const std::string& text) {
    std::vector<std::string> v;
    if (text.compare(0, 14, "RYKERS PROPS 1")) return v;
    for (size_t at = text.find('\n'); at != std::string::npos && v.size() < kMostProps;) {
        const size_t a = at + 1, to = text.find('\n', a), bar = text.find('|', a);
        at = to;
        if (text.compare(a, 2, "p ") || bar == std::string::npos || (to != std::string::npos && bar > to)) continue;
        std::string n = text.substr(a + 2, bar - a - 2);
        if (nameOk(n)) v.push_back(std::move(n));
    }
    return v;
}
// Its folder and its own name: "props_c17.oildrum001" -> "props_c17", "oildrum001"
std::string folderPart(const std::string& name) {
    for (size_t a = 0; a < name.size();) {  // the first one that begins with props: "gm.props_x.y" is of props_x
        const size_t b = name.find('.', a);
        if (b == std::string::npos) break;
        if (!name.compare(a, 5, "props")) return name.substr(a, b - a);
        a = b + 1;
    }
    const size_t b = name.find('.');
    return b == std::string::npos ? "" : name.substr(0, b);
}
std::string ownPart(const std::string& name) { const size_t b = name.rfind('.'); return b == std::string::npos || b + 1 >= name.size() ? name : name.substr(b + 1); }
std::string meshName(const std::string& game, const std::string& name) { return game + "/props/" + name + ".glb"; }  // as Vodka is asked for it
std::wstring iconPath(const std::wstring& meshes, const std::string& game, const std::string& name) { return meshes + L"\\icons\\" + widen(game) + L"\\" + widen(name) + L".png"; }

// ---- Hosts: the GTA prop under each one -------------------------------------------------------------------------------------
// Solid things of the spawn menu's own lists that don't burn, blow up, light up, play, sit or sell (hl2props\DESIGN.md section 2; physprops:
// the ones that fit the props of the mounted games best). Their sizes are asked of the game when one is used (GET_MODEL_DIMENSIONS).
struct Host { uint64_t key; const char* name; float lo[3], hi[3]; };
constexpr Host kHosts[] = {
#include "physhosts.inc"
};
constexpr int kHostCount = int(sizeof kHosts / sizeof kHosts[0]);
constexpr int fallbackHost() {  // Wood Crate #3, about a 1 m box: when the size of the mesh isn't known
    for (int i = 0; i < kHostCount; ++i)
        if (kHosts[i].key == 0x0BFC532783B89628ull) return i;
    return 0;
}
constexpr int kFallbackHost = fallbackHost();
constexpr double kLeast = .85, kMost = 1.15;  // how much bigger or smaller the mesh may be drawn to fill its host
struct Pick { int host = kFallbackHost; int turn = 0; float scale = 1; double score = -1; };  // score -1: not chosen by size
// mesh: w, d, h (0: not known). hosts: kHostCount sizes w, d, h (0: the game doesn't say: left out).
// The best fit: sum over the axes of |log(host / (mesh * scale))|, the height counted twice (the mesh stands on the host's floor, so
// all of a height error is at its top); the mesh may be turned 90 degrees; scale the best one for that, kept to kLeast..kMost.
double fitOf(const float mesh[3], const float host[3], int turn, double* scale) {  // the score of one host, turned or not; *scale: the best scale for it
    const double W[3] = {1, 1, 2};
    const double d[3] = {turn ? host[1] : host[0], turn ? host[0] : host[1], host[2]};
    double lf = 0;
    for (int i = 0; i < 3; ++i) lf += W[i] * std::log(d[i] / double(mesh[i]));
    const double f = std::min(kMost, std::max(kLeast, std::exp(lf / 4)));
    double s = 0;
    for (int i = 0; i < 3; ++i) s += W[i] * std::fabs(std::log(d[i] / (double(mesh[i]) * f)));
    *scale = f;
    return s;
}
Pick choose(const float mesh[3], const float hosts[][3]) {
    Pick best;
    if (!(mesh[0] > 0 && mesh[1] > 0 && mesh[2] > 0)) return best;
    for (int k = 0; k < kHostCount; ++k) {
        if (!(hosts[k][0] > 0 && hosts[k][1] > 0 && hosts[k][2] > 0)) continue;
        for (int turn : {0, 90}) {
            double f = 1;
            const double s = fitOf(mesh, hosts[k], turn, &f);
            if (best.score < 0 || s < best.score - 1e-9) best = {k, turn, float(f), s};  // a tie (a square host, a scale at its limit): the first, unturned
        }
    }
    return best;
}

// ---- Where the mesh is drawn on its host ------------------------------------------------------------------------------------
// The mesh's bottom middle on the host's bottom middle, in the host's own axes, the mesh turned 0 or 90 degrees about the host's up and
// scaled. r, f, u: the host's right, front and up in the world (unit); o: its origin. hlo/hhi: the host model's box; mlo/mhi: the mesh's
// (Vodka's bbox, GTA axes). out: Vodka's item rows: the mesh's X, Y and Z axes in the world, then where its origin is.
void place(const float r[3], const float f[3], const float u[3], const float o[3], const float hlo[3], const float hhi[3], const float mlo[3], const float mhi[3], int turn,
           float scale, float out[4][3]) {
    const int q = ((turn / 90) % 4 + 4) % 4;
    const float c = q == 0 ? 1.f : q == 2 ? -1.f : 0.f, s = q == 1 ? 1.f : q == 3 ? -1.f : 0.f;
    const float mb[3] = {(mlo[0] + mhi[0]) * .5f, (mlo[1] + mhi[1]) * .5f, mlo[2]}, hb[3] = {(hlo[0] + hhi[0]) * .5f, (hlo[1] + hhi[1]) * .5f, hlo[2]};
    const float rm[3] = {(c * mb[0] - s * mb[1]) * scale, (s * mb[0] + c * mb[1]) * scale, mb[2] * scale};  // the mesh's bottom middle, turned and scaled, in the host's axes
    const float off[3] = {hb[0] - rm[0], hb[1] - rm[1], hb[2] - rm[2]};                                      // where the mesh's origin goes, in the host's axes
    for (int i = 0; i < 3; ++i) {
        out[0][i] = (r[i] * c + f[i] * s) * scale;
        out[1][i] = (-r[i] * s + f[i] * c) * scale;
        out[2][i] = u[i] * scale;
        out[3][i] = o[i] + r[i] * off[0] + f[i] * off[1] + u[i] * off[2];
    }
}

// ---- A dupe's line: "G <thing> <game>:<name> <scale> <turn>" (builds.h) -----------------------------------------------------
std::string lookOf(const std::string& game, const std::string& name) { return game + ":" + name; }
bool splitLook(const std::string& look, std::string* game, std::string* name) {  // "hl2:wood_crate001a"
    const size_t c = look.find(':');
    if (c == std::string::npos) return false;
    *game = look.substr(0, c), *name = look.substr(c + 1);
    return gameOk(*game) && nameOk(*name);
}
std::string lookLine(size_t thing, const std::string& look, float scale, int turn) {
    char b[120];
    snprintf(b, sizeof b, "G %zu %s %.4g %d\n", thing, look.c_str(), scale, turn);
    return b;
}
// The part after "G ": false when anything in it is odd. A name is only checked for its form here; whether it is mounted, the caller asks.
bool readLook(const char* s, int things, int* thing, std::string* look, float* scale, int* turn) {
    char* e = nullptr;
    const long t = strtol(s, &e, 10);
    if (e == s || t < 0 || t >= things) return false;
    s = e;
    while (*s == ' ') ++s;
    const char* a = s;
    while (*s && *s != ' ') ++s;
    const std::string l(a, size_t(s - a));
    std::string g, n;
    if (!splitLook(l, &g, &n)) return false;
    const float k = strtof(s, &e);
    if (e == s || !std::isfinite(k) || k < .5f || k > 2.f) return false;
    s = e;
    const long q = strtol(s, &e, 10);
    if (e == s || (q != 0 && q != 90 && q != 180 && q != 270)) return false;
    *thing = int(t), *look = l, *scale = k, *turn = int(q);
    return true;
}

}  // namespace hl2core
