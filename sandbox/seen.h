// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// No Spoilers: what the player has come across in the story. Included by menu.h, inside its namespace.
//
// While you play the story, every two seconds, the models of the people and vehicles near by and in view and the weapons carried are written
// down in Rykers\seen.txt, as keys without names. Nothing is changed in the game. The spawn menu leaves out every "special" item (lists.h)
// that isn't in it while No Spoilers is on, and it is on unless the player turned it off.
std::unordered_set<uint64_t> g_seen;
bool g_noSpoilers = true;
bool g_quick = true;  // Quick Respawn (life.h)
void readQuick() {
    if (FILE* f = file(L"Rykers\\respawn.txt", L"rb")) {
        int on = 1;
        if (fscanf_s(f, "quick=%d", &on) == 1) g_quick = on != 0;
        fclose(f);
    }
}
bool g_startIn = true;  // Start In Sandbox (startmenu.h)
void readStartIn() {
    if (FILE* f = file(L"Rykers\\start.txt", L"rb")) {
        int on = 1;
        if (fscanf_s(f, "sandbox=%d", &on) == 1) g_startIn = on != 0;
        fclose(f);
    }
}
void setStartIn(bool on) {
    g_startIn = on;
    if (FILE* f = file(L"Rykers\\start.txt", L"wb")) {
        fprintf(f, "sandbox=%d\n", on);
        fclose(f);
    }
}
bool g_quickFails = false;  // life.h: the game doesn't keep the health it is given
void setQuick(bool on) {
    g_quick = on;
    g_quickFails = false;  // asked for again: tried again
    keepText(L"Rykers\\respawn.txt", on ? "quick=1\n" : "quick=0\n");
}
void readSounds() {
    readQuick();
    if (FILE* f = file(L"Rykers\\sounds.txt", L"rb")) {
        int on = 1;
        int loud = 0;
        if (fscanf_s(f, "sounds=%d", &on) == 1) sounds::g_on = on != 0;
        if (fscanf_s(f, " volume=%d", &loud) == 1) sounds::g_loud = std::max(25, std::min(100, loud / 25 * 25));
        fclose(f);
    }
    sounds::start();
    stations::start();
}
void keepSounds() {
    char b[40];
    snprintf(b, sizeof b, "sounds=%d\nvolume=%d\n", sounds::g_on ? 1 : 0, int(sounds::g_loud));
    keepText(L"Rykers\\sounds.txt", b);
}
void setSounds(bool on) { sounds::g_on = on, keepSounds(); }
void setLoud(int percent) { sounds::g_loud = percent, keepSounds(); }  // 25, 50, 75 or 100
void readSeen() {
    g_seen.clear();
    char b[64];
    if (FILE* f = file(L"Rykers\\seen.txt", L"rb")) {
        while (fgets(b, sizeof b, f))
            if (const uint64_t k = strtoull(b, nullptr, 16)) g_seen.insert(k);
        fclose(f);
    }
    g_noSpoilers = true;
    readSounds();
    if (FILE* f = file(L"Rykers\\sandbox.txt", L"rb")) {
        while (fgets(b, sizeof b, f))
            if (!strncmp(b, "nospoilers=0", 12)) g_noSpoilers = false;
        fclose(f);
    }
    logf("menu: No Spoilers is %s, %zu things seen in the story so far", g_noSpoilers ? "on" : "off", g_seen.size());
}
const char* colourName();  // style.h: the menu's colour, kept beside it
void keepSandbox() { keepText(L"Rykers\\sandbox.txt", std::string(g_noSpoilers ? "nospoilers=1\n" : "nospoilers=0\n") + "colour=" + colourName() + "\n"); }
void setNoSpoilers(bool on) { g_noSpoilers = on, keepSandbox(); }

// The game's nearby lists write only the first cell: a pointer to a new array in the game's script memory (build 1.0.2.1, read
// in its code at 0x4BEAD50 / 0x4BEAA60): +8 how many (32 bits), +0xC room, +0x10 size of one (16), 16-byte references from +0x28.
// Nothing else holds that array, so the game may take it back once other script work runs: copy it out before using anyone.
template <typename Fill, typename Each> void scanNear(Fill fill, Each each) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    if (!buf[0] || !readable(buf[0], 0x28)) return;
    const uint32_t* h = reinterpret_cast<const uint32_t*>(buf[0]);
    const uint32_t room = h[3], one = h[4], n = std::min<uint32_t>(h[2], 512);  // more than 512: the first 512 are plenty
    static bool told = false;
    if (one != 16 || h[2] > room) {
        if (!told) told = true, logf("nearby: the game's list isn't as expected (%u of %u, %u each): nobody found that way", h[2], room, one);
        return;
    }
    if (!n || !readable(buf[0] + 0x28, size_t(n) * 16)) return;
    std::vector<Entity> all(n);
    memcpy(all.data(), reinterpret_cast<const void*>(buf[0] + 0x28), size_t(n) * 16);
    for (const Entity& e : all) if (e.valid()) each(e);
}
void remember(uint64_t key) {
    if (!key || !g_seen.insert(key).second) return;
    if (FILE* f = file(L"Rykers\\seen.txt", L"ab")) {
        fprintf(f, "%016llX\n", static_cast<unsigned long long>(key));
        fclose(f);
    }
}
void watchStory(const Ped& me, ULONGLONG t) {
    static ULONGLONG next = 0;
    static size_t weapon = 0;
    if (t < next) return;
    next = t + 2000;
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || CAM::IS_SCREEN_FADED_OUT() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || !me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) return;
    auto note = [&](const Entity& e) {
        if (e == me || coop::isGhost(e) || !ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_ON_SCREEN(e)) return;
        const Vector3 a = ENTITY::GET_ENTITY_COORDS(me, FALSE), b = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        if (std::fabs(a.x - b.x) + std::fabs(a.y - b.y) > 90.f) return;
        remember(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e));  // GET_ENTITY_MODEL
    };
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_PEDS(me, buf, -1); }, note);
    scanNear([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(me, buf); }, note);
    const Entity mine = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (mine.valid()) note(mine);
    const std::vector<Item>& w = g_tabs[WEAPONS].items;
    for (int i = 0; i < 12 && !w.empty(); ++i, ++weapon) {
        const uint64_t k = w[weapon % w.size()].key;
        if (!g_seen.count(k) && WEAPON::IS_WEAPON_VALID(Hash(k)) && WEAPON::IS_PED_CARRYING_WEAPON(me, Hash(k))) remember(k);
    }
}
