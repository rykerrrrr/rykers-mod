// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// People in costumes that an addon brought (addon\suitseam.h), in the People tab under Others. Included by menu.h, inside its namespace.
//
// Somebody of Jason's model, whom RykersOutfits.asi (1.24 and later; RykersOutfits.asi in the public build) puts in the suit: it knows how. Its two functions are looked up each time, because
// Insert loads it anew.
constexpr uint64_t kSuitKey = 0x52594B4552530000ull;  // not a model: the picture's name and the number of the suit
const char* suitShown(const char* n) { return n; }
int suitFor(uint64_t key) { return key >= kSuitKey && key < kSuitKey + 4 ? int(key - kSuitKey) : -1; }
template <typename F> F fromOutfits(const char* name) {
    HMODULE m[1024];
    DWORD n = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n)) return nullptr;
    F f = nullptr, rests = nullptr;
    for (DWORD i = 0; i < std::min<DWORD>(n / sizeof *m, 1024); ++i) {
        const auto p = GetProcAddress(m[i], name);
        if (!p) continue;
        const auto aside = reinterpret_cast<int (*)()>(GetProcAddress(m[i], "RykersAside"));  // two are loaded, and this one gave way (addon\aside.h)
        (aside && aside() ? rests : f) = reinterpret_cast<F>(p);  // the one loaded last
    }
    return f ? f : rests;
}
bool suitsShown();  // public_menu.h
void addSuits() {  // in front of the rest
    if (!suitsShown()) return;
    Tab& t = g_tabs[PEOPLE];
    const auto suit = fromOutfits<const char* (*)(int, int, int*)>("RykersSuitOf");
    for (int i = 4; suit && i-- > 0;) {
        int id = -1;
        const char* const n = suit(i / 2, i % 2, &id);
        if (!n || !*n || id < 0 || id > 3) continue;
        put(PEOPLE, "Others", n, kSuitKey + id);
        std::rotate(t.items.begin(), t.items.end() - 1, t.items.end());
    }
}
uint64_t suitModel(const char** why) {  // worker fiber
    const auto f = fromOutfits<uint64_t (*)()>("RykersSuitModel");
    *why = RYKERS_OUTFITS " isn't there or is an older one";
    return f ? f() : 0;
}
const char* dress(const Entity& e, int suit) {  // worker fiber; null: done
    const auto f = fromOutfits<const char* (*)(uint64_t, uint64_t, int)>("RykersDress");
    return f ? f(e.a, e.b, suit) : RYKERS_OUTFITS " isn't there or is an older one";
}
