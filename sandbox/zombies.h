// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Zombies, a group of their own in the People tab. Included by menu.h after suits.h. RykersOutfits.asi (1.26 and later, addon\outbreak.h) makes and runs them;
// here are only the buttons, and the list of them for friends (things.h).
constexpr uint64_t kZombieMark = 0x52594B5A00000000ull;  // not a model: which button it is
enum { Z_MAN, Z_WOMAN, Z_GIANT, Z_STREET, Z_OUTBREAK, Z_SKIP, Z_END, Z_BUTTONS };
constexpr uint64_t kZombieModels[] = {0xFBC06C02C6060292ull, 0xCF33E8150110E5C8ull, 0x45AB7E764CE674A0ull};
bool g_outbreak = true;  // the next one starts the whole outbreak; off: only zombies
int zombieButton(uint64_t key) { return key >= kZombieMark && key < kZombieMark + Z_BUTTONS ? int(key - kZombieMark) : -1; }
bool isZombieModel(uint64_t key) { return std::find(std::begin(kZombieModels), std::end(kZombieModels), key) != std::end(kZombieModels); }
void nameOutbreak() {
    for (Item& i : g_tabs[PEOPLE].items) if (i.key == kZombieMark + Z_OUTBREAK) i.name = g_outbreak ? "Full Outbreak: On" : "Full Outbreak: Off";
}
void addZombies() {
    const char* const names[] = {"Zombie", "Zombie Woman", "Giant Zombie", "Zombie In Street Clothes", "Full Outbreak", "Outbreak: Skip Ahead", "End It: All Zombies Gone"};
    for (int i = 0; i < Z_BUTTONS; ++i) put(PEOPLE, "Zombies", names[i], kZombieMark + i);
    nameOutbreak();
}
int zombiesNow() {  // -1: there are none, and no outbreak
    const auto f = fromOutfits<int (*)(uint64_t*, int)>("RykersZombies");
    return f ? f(nullptr, 0) : -1;
}
bool endZombies() {
    const auto f = fromOutfits<int (*)()>("RykersZombiesEnd");
    return f && f() != 0;
}
const std::vector<Entity>& zombieList(ULONGLONG t) {  // looked up a few times a second
    static std::vector<Entity> v;
    static ULONGLONG next = 0;
    if (t < next) return v;
    next = t + 400;
    v.clear();
    uint64_t b[2 * 48];
    const auto f = fromOutfits<int (*)(uint64_t*, int)>("RykersZombies");
    const int n = f ? f(b, 48) : 0;
    for (int i = 0; i < std::min(n, 48); ++i) {
        Entity e;
        e.a = b[i * 2];
        e.b = b[i * 2 + 1];
        v.push_back(e);
    }
    return v;
}
bool look(Vector3* at, Entity* what);
bool zombieClick(const Item& i) {  // true: it was one of these
    const int k = zombieButton(i.key);
    if (k < 0) return false;
    if (k == Z_OUTBREAK) {
        g_outbreak = !g_outbreak;
        nameOutbreak();
        notify(g_outbreak ? "The next zombie starts an outbreak: it spreads, and the city goes downhill" : "Only zombies: they bite, but nobody turns and nothing else happens");
        return true;
    }
    if (k == Z_END) return notify(endZombies() ? "The zombies are gone, and the city is as it was" : "There are no zombies"), true;
    if (k == Z_SKIP) {
        const auto f = fromOutfits<int (*)()>("RykersZombiesSkip");
        if (!f || !f()) notify("There's no outbreak: switch Full Outbreak on and make a zombie");
        return true;
    }
    const auto f = fromOutfits<const char* (*)(int, float, float, float, float, int)>("RykersZombie");
    if (!f) return notify(RYKERS_OUTFITS " isn't there or is an older one"), true;
    if (g_noThink) return notify("Everybody stands still now, zombies too. Switch Stop People Thinking off first"), true;  // or an outbreak begins that nobody sees
    Vector3 at;
    Entity what;
    look(&at, &what);
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const float x = at.x - p.x, y = at.y - p.y, d = std::sqrt(x * x + y * y);
    if (d < 4.f) at = vec(p.x - std::sin(g_yaw) * 4, p.y + std::cos(g_yaw) * 4, p.z);  // not right in your face
    if (const char* const why = f(k, at.x, at.y, at.z, g_yaw + 3.1416f, g_outbreak)) notify(why);
    return true;
}
