// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// aside.h: never two of these at once. The public RykersOutfits.asi steps aside when another file that does the same is loaded and running: the friends'
// RykersOutfits.asi, of any version (older ones know nothing of this, so it is always this one that gives way), or a second copy of itself. The other one is
// known by what it exports, not by its name. Included by outfits.cpp before tick(); not in the friends' build.
bool g_aside = false;
namespace aside {
KeroMenu g_page = 0;
char g_who[80], g_about[300];
ULONGLONG g_say = 0;
HMODULE mine() {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&g_aside), &m);
    return m;
}
HMODULE other() {
    HMODULE m[1024];
    DWORD n = 0;
    const HMODULE me = mine();
    if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n)) return nullptr;
    for (DWORD i = 0; i < std::min<DWORD>(n / sizeof *m, 1024); ++i) {
        if (m[i] == me || !GetProcAddress(m[i], "RykersOutfits") || !GetProcAddress(m[i], "kerosene_addon_init")) continue;
        const auto rests = reinterpret_cast<int (*)()>(GetProcAddress(m[i], "RykersAside"));
        if (!rests || !rests()) return m[i];  // one that can't say is an older one, and those always run
    }
    return nullptr;
}
void KEROSENE_CALL row(void*, char* out, uint32_t n) { snprintf(out, n, "%s runs instead", g_who); }
void away(HMODULE m) {
    wchar_t at[MAX_PATH] = {};
    GetModuleFileNameW(m, at, MAX_PATH - 1);
    std::string s;
    const wchar_t* const slash = wcsrchr(at, L'\\');
    for (const wchar_t* c = slash ? slash + 1 : at; *c && s.size() < 60; ++c) s += *c > 31 && *c < 127 ? char(*c) : '?';
    snprintf(g_who, sizeof g_who, "%s", s.c_str());
    snprintf(g_about, sizeof g_about, "Two files in the mods folder do the same work: " W_FILE ".asi and %s. Only %s runs. Close the game and take one of them out.", g_who, g_who);
    logf("%s", g_about);
    g_aside = true;
    g_say = GetTickCount64() + 20000;  // the game may still be loading
}
void KEROSENE_CALL rest(void*, double) {  // no natives
    if (!g_runs || !g_say || GetTickCount64() < g_say) return;
    g_say = 0;
    g_api->notify(g_api->context, "Two outfit files are in the mods folder. Keep one: F4 says which");
}
bool start() {  // in init. true: aside, one row in the F4 menu says so and nothing else of this runs
    const HMODULE m = other();
    if (!m) return false;
    away(m);
    void* const c = g_api->context;
    g_api->add_info(c, g_api->menu_create(c, W_PAGE), "Stepped Aside", g_about, row, nullptr);
    g_api->register_tick(c, rest, nullptr);
    return true;
}
bool tick() {  // true: aside. Another one may have started after this one
    static ULONGLONG next = 0;
    const ULONGLONG t = GetTickCount64();
    if (g_aside) return rest(nullptr, 0), true;
    if (t < next) return false;
    next = t + 2000;
    const HMODULE m = other();
    if (!m) return false;
    for (Lead& L : g_leads) L.pending = false, L.want = L.next = kStay;
    limpOver("another file runs"), outbreak::stop("another file runs", false), outbreak::letGoKarma();
    away(m);
    void* const c = g_api->context;
    if (KEROSENE_API_HAS(g_api, menu_clear) && g_api->menu_clear) g_api->menu_clear(c, g_page), g_api->add_info(c, g_page, "Stepped Aside", g_about, row, nullptr);
    return true;
}
}  // namespace aside
