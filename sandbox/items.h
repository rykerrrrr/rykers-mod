// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The Items tab: food, drinks, first aid and body armor. Included by menu.h, inside its namespace.
//
// Food is a prop of the Props tab, held in the right hand for some seconds; it heals a little at each bite. The armor is ours: the game's own hangs on a
// vest, which RykersOutfits.asi would take off again (what is seen of ours: vest.h). It gives back most of what a hit takes, until it is used up, whoever or whatever you are.
enum Aid : uint64_t { FULL_HEALTH = 0x20, FIRST_AID, BANDAGE, ARMOR, ENERGY, WASH, NO_FIRE };
struct Food { const char *cat, *name; uint64_t key; int heals; };  // in hundredths of full health
const Food kFood[] = {
    {"Food", "Burger", 0xC589CAF3F7530589ull, 35}, {"Food", "Hotdog", 0xAAD514B067BF18E0ull, 30}, {"Food", "Fries", 0xF0C36097E5CAEA1Cull, 20},
    {"Food", "Sandwich", 0xADA6CC3A105671ABull, 30}, {"Food", "Waffle", 0xACC4EE18A3AF6160ull, 25}, {"Food", "Pizza", 0x533B1C615AD25006ull, 45},
    {"Food", "Bucket Of Chicken", 0xA88A781B395BDD2Eull, 50}, {"Food", "Cake", 0xA9A064B14966FE3Aull, 30}, {"Food", "Ice Cream", 0xD0EC6C9D45D74B07ull, 15},
    {"Food", "Caribbean Sun Chips", 0xDAC5D53EDC0CC1ECull, 15}, {"Food", "Flamingos Chips", 0xD6B8C65761EBAFA5ull, 15}, {"Food", "Raggamuffins", 0x21B7EE563639C05Bull, 15},
    {"Drinks", "eCola", 0xEC82D40A1A6FD6E5ull, 15}, {"Drinks", "Sprunk", 0x2EB3E4ACF88E2382ull, 15}, {"Drinks", "Fizzazz", 0xF9813B3216A9D619ull, 15},
    {"Drinks", "Raptorade", 0xA489BE9350B9559Eull, 20}, {"Drinks", "Bigchug Soda", 0x63DDF3453C19467Dull, 20}, {"Drinks", "Coffee", 0x5E0D05F1FA64E09Bull, 15},
    {"Drinks", "Espresso", 0x25471038DDC4D92Aull, 10}, {"Drinks", "Smoothie", 0x0051D56338443191ull, 25}, {"Drinks", "Milk", 0x1323B22D6456F5DDull, 20},
    {"Drinks", "Juice", 0x1C75B55220A905DFull, 20}, {"Drinks", "Coconut Cocktail", 0x7220D4CD36FCF6E4ull, 10}, {"Drinks", "Logger Beer", 0x22F236CBB274B9D0ull, 10},
    {"Drinks", "Patriot Beer", 0x04677B5A1258641Eull, 10}, {"Drinks", "Barracho Beer", 0x1450EA743A5583A9ull, 10}};
void addItems() {  // once the game was asked for its props
    Tab& t = g_tabs[ITEMS];
    t.items.clear(), t.cats.clear();
    put(ITEMS, "Health", "Full Health", FULL_HEALTH);
    put(ITEMS, "Health", "First Aid Kit", FIRST_AID);
    put(ITEMS, "Health", "Bandage", BANDAGE);
    put(ITEMS, "Health", "Body Armor", ARMOR);
    put(ITEMS, "Health", "Full Energy", ENERGY);
    put(ITEMS, "Health", "Wash Off Blood", WASH);
    put(ITEMS, "Health", "Put Out The Fire", NO_FIRE);
    const std::vector<Item>& p = g_tabs[PROPS].items;
    for (const Food& f : kFood)
        if (std::any_of(p.begin(), p.end(), [&](const Item& i) { return i.key == f.key && i.ok; })) put(ITEMS, f.cat, f.name, f.key);
    t.checked = t.items.size();
}
bool lifeHeal(int parts);  // life.h
bool lifeKept();
void heal(int parts) {  // hundredths of full health
    if (lifeHeal(parts)) return;
    const Ped p = me();
    const int now = ENTITY::GET_ENTITY_HEALTH(p), most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    if (now <= 0 || most <= 0 || now >= most) return;
    ENTITY::SET_ENTITY_HEALTH(p, std::min(most, now + std::max(1, most * parts / 100)), Entity{}, FALSE, FALSE);
}

// ---- Eating ---------------------------------------------------------------------------------------------------------------
struct Snack { Entity e; int heals = 0, bites = 0; ULONGLONG next = 0; uint64_t key = 0; } g_snack;
constexpr int kBites = 3;
void putAway() {
    if (exists(g_snack.e) && keyOf(g_snack.e) == g_snack.key) removeIt(g_snack.e, PROP);  // after a load its number may be somebody else's
    g_snack = Snack{};
}
bool eat(const Food& f, const char** why) {  // worker fiber
    putAway();
    const Ped p = me();
    Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    at.z += 1.5f;
    Entity e;
    *why = "the model didn't load";
    if (!loadModel(f.key)) return false;
    if (!counts::playing()) return vh::invoke<void>(0xD742B065B5269106ull, f.key), false;  // it would stay in your hand in the story
    *why = "the game wouldn't make it";
    const bool ok = makeThing(f.key, at, &e) && exists(e);
    vh::invoke<void>(0xD742B065B5269106ull, f.key);  // SET_MODEL_AS_NO_LONGER_NEEDED
    if (!ok) return false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
    ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
    const int hand = PED::GET_PED_BONE_INDEX(p, int(0xB35ABA83));  // the right hand: joaat("SKEL_R_Hand"), this game asks for bones that way
    const Sizes s = sizesOf(f.key);
    // Its middle lies in the palm. Without such a bone (an animal): in front of the mouth, more or less
    const Vector3 mid = (s.lo + s.hi) * .5f;
    ENTITY::ATTACH_ENTITY_TO_ENTITY(e, p, hand > 0 ? hand : -1, (hand > 0 ? vec(.1f, .03f, -.03f) : vec(0, .45f, .35f)) - mid, vec(0, 0, 0), FALSE, FALSE, FALSE, TRUE, 2);
    ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    logf("items: %s in the hand (bone %d)", f.name, hand);
    g_snack = {e, f.heals, 0, GetTickCount64() + 1100, keyOf(e)};
    return true;
}
void chew(ULONGLONG t) {
    if (!g_snack.e.valid() || t < g_snack.next) return;
    if (g_snack.bites >= kBites || !exists(g_snack.e) || ENTITY::IS_ENTITY_DEAD(me())) return putAway();
    heal((g_snack.heals + kBites - 1) / kBites);
    g_snack.next = t + (++g_snack.bites < kBites ? 1100 : 700);
}

// ---- Armor ----------------------------------------------------------------------------------------------------------------
float g_armor = 0;  // 1: full, as much as full health
float armorTakes(float blow, float most) {  // what it keeps off you
    if (g_armor <= 0) return 0;
    const float back = std::min(blow * .8f, g_armor * most);
    g_armor -= back / most;
    if (g_armor < .01f) g_armor = 0, notify("Your armor is used up");
    return back;
}
void soak() {  // every frame
    static Ped who;
    static int had = 0;
    if (lifeKept()) { who = Ped{}; return; }  // life.h asks armorTakes
    const Ped p = me();
    int now = ENTITY::GET_ENTITY_HEALTH(p);
    const int most = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    if (now <= 0 || ENTITY::IS_ENTITY_DEAD(p)) g_armor = 0;
    if (p == who && g_armor > 0 && most > 0 && now < had) {
        const int back = int(std::min((had - now) * .8f, g_armor * most));
        g_armor = back > 0 ? std::max(0.f, g_armor - float(back) / most) : g_armor;
        if (g_armor < .01f) g_armor = 0;
        if (back > 0) ENTITY::SET_ENTITY_HEALTH(p, now += back, Entity{}, FALSE, FALSE);
        if (!g_armor) notify("Your armor is used up");
    }
    who = p;
    had = now;
}
void armorBar() {
    if (g_armor <= 0) return;
    char m[30];
    snprintf(m, sizeof m, "Armor %d", int(g_armor * 100 + .5f));
    drawRect(.45f, .958f, .1f, .012f, 0x0B0B12C0u);
    drawRect(.451f, .96f, .098f * g_armor, .008f, 0x4FA8FFFFu);
    drawText(m, .5f, .936f, .018f, 0xFFFFFFE0u, 1);
}
void useItem(const Item& i) {  // worker fiber
    const Ped p = me();
    if (ENTITY::IS_ENTITY_DEAD(p)) return;
    char m[120];
    switch (i.key) {
        case FULL_HEALTH: heal(100); return notify("Full health");
        case FIRST_AID: heal(60); return notify("First aid: that's better");
        case BANDAGE: heal(25); return notify("Bandaged");
        case ARMOR: g_armor = 1; return notify("Body armor on");
        case ENERGY:
            for (int k = 0; k < 6; ++k) {
                const float most = PED::VI_GET_PED_VITAL_MAX(p, k);
                if (most > 0 && finite(vec(most, 0, 0))) PED::VI_SET_PED_VITAL(p, most, k);
            }
            return notify("Full of energy");
        case WASH: PED::CLEAR_PED_BLOOD_DAMAGE(p); return notify("All clean");
        case NO_FIRE: FIRE::STOP_ENTITY_FIRE(p, TRUE, TRUE); return notify("The fire is out");
    }
    for (const Food& f : kFood) {
        if (f.key != i.key) continue;
        const char* why = "";
        const bool ok = eat(f, &why);
        if (!ok) logf("items: %s: %s", f.name, why);
        if (!ok && !counts::playing()) return;
        snprintf(m, sizeof m, ok ? "%s: enjoy" : "The game wouldn't make the %s", f.name);
        return notify(m);
    }
}
void itemsLeaving() { putAway(), g_armor = 0; }
