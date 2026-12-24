// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A newer Rykers Mod: only told, never fetched. Included by menu.h after workshop.h, inside its namespace.
// The game doesn't go online for this. The Workshop helper, outside the game, reads the signed update list the app Rykers.exe updates from as well, and
// once the owner's signature fit it writes %LOCALAPPDATA%\RykersMod\update.txt: "version 0.10.1", and "safe 0.10.1" when every version before that one has
// a serious problem. A copy that knows no update address writes nothing, and then nothing shows here.
namespace news {
std::string g_new;     // the newer version; empty: none known
bool g_safe = true;    // false: this very version has a problem that is fixed in the newer one
uint64_t g_stamp = 1;
bool g_said = false;
bool older(const std::string& a, const std::string& b) {  // 0.9.1 before 0.10.0
    const std::vector<std::string> x = split(a, '.'), y = split(b, '.');
    for (size_t i = 0; i < 3 && i < x.size() && i < y.size(); ++i) {
        const int m = atoi(x[i].c_str()), n = atoi(y[i].c_str());
        if (m != n) return m < n;
    }
    return false;
}
void look() {  // when the menu opens
    const std::wstring f = workshop::ownFile(L"update.txt");
    const uint64_t st = workshop::stampOf(f);
    if (st != g_stamp) {
        g_stamp = st, g_new.clear(), g_safe = true;
        workshop::Lines v;
        workshop::linesOf(f, "RYKERS UPDATE 1", &v);
        for (const auto& w : v) {
            if (w.size() != 2 || !workshop::versionOk(w[1]) || !older(kModVersion, w[1])) continue;
            if (w[0] == "version") g_new = w[1];
            if (w[0] == "safe") g_safe = false;
        }
        if (g_new.empty()) g_safe = true;
        else logf("update: version %s is out, this is %s%s", g_new.c_str(), kModVersion, g_safe ? "" : " (the owner says to update)");
    }
    if (g_new.empty() || g_said) return;
    g_said = true;
    notify(g_safe ? ("Rykers Mod " + g_new + " is out. To get it: close the game, open the Rykers Mod app and press Update").c_str()
                  : ("Please update: this version of Rykers Mod has a problem that " + g_new + " fixes. Close the game, open the Rykers Mod app and press Update").c_str());
}
std::string line() {  // for the foot of Options
    return g_new.empty() ? std::string() : "Rykers Mod " + g_new + " is out" + (g_safe ? "" : " and fixes a problem of this one") + ": press Update in the Rykers Mod app.";
}
}  // namespace news
