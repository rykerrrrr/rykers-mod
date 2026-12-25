// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// What the spawn menu offers. Included by menu.h, inside its namespace.
//
// The names come from Kerosene's own vehicles.txt, peds.txt and weapons.txt, read at the start, and from Rykers\props.txt (texture-kit\icons\build.py).
// What may give the story away is marked special (seen.h decides whether it shows); what is naked is left out. Then the game is asked which of it it has.
//
// The model key and the weapon groups follow util.cpp and weapons.cpp of the MIT-licensed Kerosene (addon\kit\KEROSENE-LICENSE).
enum Tabs { PROPS, VEHICLES, WEAPONS, ITEMS, PEOPLE, ANIMALS, PILLS, WORLD, FRIENDS, OPTIONS, FAVORITES, DUPES, ADDONS, WORKSHOP, OUTFIT, MODEL, FEEDBACK, EFFECTS,
            MAPS, kTabs };  // up to PILLS with pictures; ADDONS is in addons.h, WORKSHOP in workshop.h, OUTFIT and MODEL are in outfit.h, FEEDBACK in feedback.h, MAPS in maps.h (last: favorites.txt keeps tab numbers)
const char* const kTabNames[] = {"Props", "Vehicles", "Weapons", "Items", "People", "Animals", "Creature Puppet", "Weather", "Friends", "Options", "Favorites", "Dupes", "Addons", "Workshop", "Outfit", "Player Model", "Feedback", "Effects",
    "Maps"
};
enum Do { NOON = 1, MORNING, SUNSET, MIDNIGHT, LATER, EARLIER, STOP_CLOCK, OWN_WEATHER, UNDO, NO_CARS, NO_PEOPLE, NO_PROPS, NOTHING_LEFT, THIS_ONE, TO_STORY, NO_SPOILERS, SOUNDS, NO_THINK,
          NO_TIES, LET_GO, HEAT, NEVER_WANTED, KEYS, AUTOSAVE, GO_ON_STORY, GO_ON_WORLD, COOP_STORY = 60, QUICK_RESPAWN, OUR_SETS, KEEP_LIT, MAP_LIGHTS, MAP_FLOORS, SHOW_SLABS, START_IN, SHOW_REAL, VOLUME = 90, FIRST_STEPS, COLOUR, STARS = 100 };  // STARS and up to six more
constexpr uint64_t kYourself = 1, kBall = 2;  // in the tab PILLS: no animal, and the ball (ball.h)
constexpr uint64_t kIsWeather = 0x100000000ull;  // in a key of the tab WORLD: the rest is a weather's hash
struct Item {
    std::string name, low;
    uint64_t key = 0;
    int cat = 0;
    bool ok = true, special = false;  // special: only once it was seen in the story, with No Spoilers on
    std::string look;                 // a prop of a mounted game: "<game>:<name>" (hl2props.h); empty: GTA VI's own
    int from = -1;  // a copy out of that tab: in the tab Addons (addons.h), of a search in every tab (finding.h), in Recent (recent.h)
};
struct Tab {
    std::vector<std::string> cats;
    std::vector<Item> items;
    size_t checked = 0;
} g_tabs[kTabs];
size_t g_listed[kTabs] = {};  // how many its file had (lacking.h)

std::string lower(std::string s) {
    for (char& c : s) c = char(tolower(uint8_t(c)));
    return s;
}
uint32_t joaat(const std::string& name) {
    uint32_t h = 0;
    for (char c : name) {
        h += uint8_t(tolower(uint8_t(c)));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}
uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
uint64_t mix(uint64_t k) {
    k = (k ^ (k >> 33)) * 0xff51afd7ed558ccdull;
    k = (k ^ (k >> 33)) * 0xc4ceb9fe1a85ec53ull;
    return k ^ (k >> 33);
}
uint64_t modelKey(const std::string& name) {  // the low half of MurmurHash3_x64_128 of the lower-case name
    const std::string s = lower(name);
    const size_t len = s.size(), whole = len / 16 * 16;
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    uint64_t h1 = 0, h2 = 0;
    for (size_t i = 0; i < len; i += 16) {
        uint8_t b[16] = {};
        memcpy(b, s.data() + i, std::min<size_t>(16, len - i));
        uint64_t k1, k2;
        memcpy(&k1, b, 8);
        memcpy(&k2, b + 8, 8);
        h1 ^= rotl(k1 * c1, 31) * c2;
        if (i < whole) h1 = (rotl(h1, 27) + h2) * 5 + 0x52dce729;
        h2 ^= rotl(k2 * c2, 33) * c1;
        if (i < whole) h2 = (rotl(h2, 31) + h1) * 5 + 0x38495ab5;
    }
    h1 ^= len;
    h2 ^= len;
    h1 += h2;
    h2 += h1;
    return mix(h1) + mix(h2);
}
void put(int tab, const std::string& cat, const std::string& name, uint64_t key, bool special = false) {
    Tab& t = g_tabs[tab];
    size_t c = 0;
    while (c < t.cats.size() && t.cats[c] != cat) ++c;
    if (c == t.cats.size()) t.cats.push_back(cat);
    t.items.push_back({name, lower(name), key, int(c), true, special});
}
std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> v(1);
    for (char c : s)
        if (c == by) v.emplace_back();
        else v.back() += c;
    return v;
}
bool holds(const std::string& s, std::initializer_list<const char*> any) {
    for (const char* a : any)
        if (s.find(a) != std::string::npos) return true;
    return false;
}

// ---- Names ----------------------------------------------------------------------------------------------------------------
// The model names are written in one piece: "touristeuro" -> "Tourist Euro".
std::string words(std::string run) {
    if (!run.compare(0, 11, "attractions") && run.compare(0, 15, "attractionstaff")) run.erase(10, 1);
    static const char* const known[] = {
        "active", "airboat", "airfield", "airline", "airplane", "airport", "ambient", "armored", "artist", "athletic", "attendant", "attraction", "barista",
        "bartender", "beach", "bike", "boat", "bohemian", "bouncer", "captain", "casual", "cattle", "city", "class", "cleaner", "clothing", "club", "coach", "coastguard",
        "concession", "concierge", "construction", "convenience", "corporate", "country", "crew", "criminal", "crowd", "dairy", "delivery", "desk", "dispatch", "diving", "dock",
        "dress", "driver", "eccentric", "electronics", "elegant", "elite", "entrepreneur", "equestrian", "euro", "events", "factory", "farm", "fashion", "fast", "ferry",
        "firefighter", "fishing", "fitness", "flea", "food", "formal", "franchise", "front", "funeral", "general", "glam", "golfer", "guard", "gymstaff", "heavy", "helicopter",
        "high", "hiphop", "hippie", "hipster", "home", "homeless", "hospital", "hotel", "house", "housekeeper", "industrial", "international", "jewelry", "keeper", "kitchen",
        "landscaper", "light", "local", "lodge", "maintenance", "mall", "mansion", "marina", "market", "medical", "migrant", "money", "motocross", "motorcycle", "mountain",
        "mudpark", "municipal", "museum", "music", "navy", "nightclub", "nightlife", "oceanarium", "office", "operator", "owner", "park", "parking", "party", "patients", "pilot",
        "police", "postal", "premium", "prison", "private", "promoter", "raceway", "ranger", "reception", "recreational", "redneck", "refined", "rental", "restaurant", "retiree",
        "rural", "salon", "sanitation", "scuba", "security", "shoe", "shooting", "shop", "shopping", "skate", "snowbird", "speedway", "sport", "sports", "staff", "station",
        "store", "street", "supervisor", "tactical", "taxi", "teller", "thrift", "tourist", "trailer", "train", "truck", "uniform", "unstable", "urban", "utilities", "vacation",
        "vagrant", "valet", "vendor", "vicecity", "waiting", "warehouse", "watersports", "wealthy", "wear", "wetsuit", "wilderness", "worker", "yacht", "zookeeper"};
    std::string out;
    for (size_t i = 0; i < run.size();) {
        size_t best = 0;
        for (const char* k : known) {
            const size_t n = strlen(k);
            if (n > best && !run.compare(i, n, k)) best = n;
        }
        if (best && !out.empty() && out.back() != ' ') out += ' ';
        const bool up = out.empty() || out.back() == ' ';
        out += up ? char(toupper(uint8_t(run[i]))) : run[i];
        if (best) out.append(run, i + 1, best - 1);
        i += best ? best : 1;
        if (best && i < run.size()) out += ' ';
    }
    return out;
}
// "a_m_y_aa_touristeuro_nightlife_mixed_mid_00" -> "Tourist Euro Nightlife, Young"
std::string person(const std::string& model) {
    const std::vector<std::string> p = split(model, '_');
    std::string n;
    for (size_t i = 4; i < p.size(); ++i) {
        if (p[i].empty() || p[i] == "mixed" || p[i] == "mid" || p[i] == "low" || p[i] == "high" || p[i].find_first_not_of("0123456789") == std::string::npos) continue;
        if (!n.empty()) n += ' ';
        n += p[i] == "xxl" ? "Big" : !p[i].compare(0, 6, "genpop") ? p[i].size() > 6 ? "Local " + words(p[i].substr(6)) : "Local" : words(p[i]);
    }
    if (n == "Emt") n = "Paramedic";
    if (n.empty()) n = "Somebody";
    if (p[2] == "y") n += ", Young";
    if (p[2] == "o") n += ", Older";
    if (p[0] == "s") n += p[1] == "f" ? " (F)" : " (M)";
    return n;
}
std::string title(std::string s) {
    bool up = true;
    for (char& c : s) {
        if (c == '_') c = ' ';
        if (up) c = char(toupper(uint8_t(c)));
        up = c == ' ';
    }
    return s;
}

// What somebody at work does: a group of its own for those people look for. m: the model's name.
const char* jobOf(const std::string& m) {
    if (holds(m, {"firefighter"})) return "Firefighters";
    if (holds(m, {"_emt_", "medicalstaff"})) return "Medics";
    if (holds(m, {"coastguard"})) return "Coast Guard";
    if (holds(m, {"navy"})) return "Soldiers";
    if (holds(m, {"swat", "tactical"})) return "SWAT";
    if (holds(m, {"_police", "ranger", "dirtycop"})) return "Police";
    if (holds(m, {"security", "bouncer", "prison_guard", "guard_prison"})) return "Security";
    if (holds(m, {"pilot", "driver", "airline", "airfield", "helipad", "flightschool", "ferry", "yacht"})) return "Drivers & Pilots";
    if (holds(m, {"restaurant", "barstaff", "bartender", "barista", "kitchen", "fastfood", "burgershot", "deli", "waffles", "waiting", "waitstaff", "foodtruck", "tacobomb", "pollo", "concession"}) && !holds(m, {"delivery"})) return "Food & Bars";
    if (holds(m, {"shop", "store", "ammunation", "barber", "salon", "clothing", "gasstation"})) return "Shops";
    return "Workers";
}

// ---- Reading --------------------------------------------------------------------------------------------------------------
// weapons.txt is the game's own table of texts, so it also holds rounds, ways of firing and makers' names. The real game leaves them out by itself some seconds after the
// start (check(): 113 of 289 stay); until then, and where the game can't be asked, they aren't offered either.
bool notAWeapon(const std::string& n) {
    const auto ends = [&](const char* e) { const size_t k = strlen(e); return n.size() >= k && !n.compare(n.size() - k, k, e); };
    if (n[0] == '.' || isdigit(uint8_t(n[0]))) for (const char* e : {" LR", "Magnum", "Special", " Cal", "BFG", "mm", "Gauge", "Burst", "mm Grenade", "mm Rocket"}) if (ends(e)) return true;
    for (const char* w : {"Bolt Action", "Break Action", "Pump Action", "Full Auto", "Semi-Auto", "Single Shot", "Unarmed", "Armurerie de Belgique", "Arras", "Deever Tech", "Duke", "Fairview Firearms", "Fortune & Son", "Girardi",
                          "Goodwin", "Hauners Industries", "Hawk & Little", "Hillinger", "Klose", "Kozlov", "Mason & Keen", "Schlamm", "Scorpio", "Shrewsbury", "Vom Feuer", "Wortham", "Zhang Wu"}) if (n == w) return true;
    return !n.compare(0, 12, "Bohemia Zbra");  // its last letter isn't a plain one
}
// One line of vehicles.txt (0), peds.txt (1) or weapons.txt (2) into its tab. False: left out.
bool take(int which, const std::string& line) {
    const std::vector<std::string> f = split(line, '|');
    if (f.size() < 2 || f[1].empty()) return true;
    if (which == 2) {
        if (f[0] == "variant" || f.size() > 2 && f[2] == "Hidden & Unused" || notAWeapon(f[1])) return false;  // Kerosene 0.13 and newer: parts of a weapon, and what the game never uses
        const bool own = f[1].find("'s ") != std::string::npos && f[1].compare(0, 4, "Chef");  // somebody's own
        put(WEAPONS, "Weapons", f[1], strtoull(f[0].c_str(), nullptr, 16), own || holds(lower(f[1]), {"launcher", "rocket", "sticky", "easter", "boomer", "h-at", "glr"}));
        return true;
    }
    const std::string m = lower(f[1]), &cat = f[0];
    const uint64_t key = f.size() > 2 && !f[2].empty() ? strtoull(f[2].c_str(), nullptr, 16) : modelKey(m);
    std::string shown;
    if (f.size() > 3)
        for (const std::string& o : split(f[3], ';'))
            if (!o.compare(0, 5, "name=")) shown = o.substr(5);
    if (which == 0) {
        if (line.find("presets=") != std::string::npos) return false;  // the plain model with other parts on it: later
        const bool behind = cat == "Trailers & Trains";
        if (behind && m != "freighttrailer" && holds(m, {"train", "metro", "freight"})) return false;  // they need rails
        put(VEHICLES, behind ? "Trailers" : cat, shown.empty() ? title(m) : shown, key,
            (cat == "Emergency & Military" && !holds(m, {"ambulance", "firetruk", "coastguard", "polmav", "riot", "stockade"})) ||
                holds(m, {"buzzard", "seasparrow", "marshall", "outlaw", "dibnah", "cretacean", "muckspreader", "_dmg", "_frag", "uniquelooks"}));
        return true;
    }
    if (!cat.compare(0, 8, "Animals/")) {
        if (shown.empty()) return false;
        // Ordinary wildlife and pets only. Anything with a remark behind its name (a mission's, a person's), a second look of the same kind, the rare
        // and the odd: special. When in doubt it is special: it turns up once it was seen.
        bool odd = false;
        for (size_t at = shown.find('('); at != std::string::npos; at = shown.find('(', at + 1)) odd |= shown.compare(at, 8, "(Female)") && shown.compare(at, 6, "(Male)");
        const std::string end = m.size() > 3 ? m.substr(m.size() - 3) : "";
        odd |= m.compare(0, 4, "a_c_") && end != "_00";
        odd |= holds(m, {"legendary", "mutated", "prototype", "chart", "chase", "party", "dodo", "chimp", "monkey", "macaque", "tiger_", "dtchdt", "bullcss", "rare", "runaway", "ufo", "twohead", "bedazzled",
                         "formaldehyde", "mermaid", "franken", "influencer", "polar", "whale", "panther_black", "fish_salt", "fish_sugar", "secrearo", "agh", "boar_wild_m_01"}) && m != "crf_shark_tiger_m_00" && m != "crf_grouper_tiger_m_00";
        put(ANIMALS, split(cat, '/')[1], shown, key, odd);
        return true;
    }
    static const char* const naked[] = {"wexler", "nud", "nake", "strip", "sex", "swing", "twerk", "sugar", "revealing", "oomph", "bikini", "porn", "topless", "escort", "hooker", "prost"};
    for (const char* w : naked)
        if (m.find(w) != std::string::npos) return false;
    // Passers-by and people at work; everybody else is special.
    const char *to = nullptr, *begins = "a_";
    if (cat == "Ambient Female") to = "Women";
    if (cat == "Ambient Male") to = "Men";
    if (cat == "Service & Workers") to = "Workers", begins = "s_";
    if (cat == "Police & Law") to = "Police", begins = "s_";
    // Kerosene 0.13 and newer has groups of its own for the same passers-by and workers (all 536 were under Ambient, Service and Police before)
    for (const char* c : {"Beach & Water", "Food & Drink", "Shops & Retail", "Tattoo & Salons", "Sports & Fitness", "Nightlife & Entertainment", "Trades & Labor", "Security & Guards", "Drivers & Transport", "SWAT & Tactical", "Fire & Medical", "Military & Coast Guard", "Criminals & Prisoners"})
        if (cat == c) { if (!m.compare(0, 2, "s_")) to = "Workers", begins = "s_"; else to = holds(m, {"_f_"}) ? "Women" : "Men"; }
    if (!to || m.compare(0, 2, begins) || split(m, '_').size() < 5) {
        if (!cat.compare(0, 6, "Player")) return false;
        const size_t cut = m.find('_');
        put(PEOPLE, cat == "Gangs" ? "Gangs" : cat == "Story Characters" ? "Story People" : "Others", title(cut < 4 ? m.substr(cut + 1) : m), key, true);
        return true;
    }
    if (*begins == 's') to = jobOf(m);
    put(PEOPLE, to, person(m), key, holds(m, {"dirtycop", "labresearch", "mutandis", "cellerica", "milkking", "prisoner", "navycombat", "psychic"}));
    return true;
}
void number(std::vector<Item>& v) {  // sorted: several that go by one name
    std::string last;
    int same = 1;
    for (Item& i : v) {
        same = i.low == last ? same + 1 : 1;
        last = i.low;
        if (same > 1) i.name += " #" + std::to_string(same);
    }
}
struct Type { const char* id; const char* label; int group; };
#include "weather_types.inc"
void readProps() {  // made by build.py from a white list of everyday words: nothing special in it
    char b[512];
    FILE* f = file(L"Rykers\\props.txt", L"rb");
    if (!f) return logf("menu: there is no Rykers\\props.txt, so no props");
    while (fgets(b, sizeof b, f)) {
        std::string s(b);
        while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
        const std::vector<std::string> p = split(s, '|');
        if (p.size() == 3 && s[0] != '#') put(PROPS, p[0], p[1], strtoull(p[2].c_str(), nullptr, 16));
    }
    fclose(f);
}
void addEmotes();  // emotes.h
void addPhoto();   // photo.h
void addStation(); // gamesongs.h
void addBugMark(); // bugmark.h
void addEffects(); // effects.h
void readLists() {
    for (Tab& t : g_tabs) t = Tab{};
    int out = 0;
    const wchar_t* const files[] = {L"Kerosene\\vehicles.txt", L"Kerosene\\peds.txt", L"Kerosene\\weapons.txt"};
    for (int i = 0; i < 3; ++i) {
        FILE* f = file(files[i], L"rb");
        if (!f) {
            logf("menu: there is no %ls", files[i]);
            continue;
        }
        char b[1024];
        while (fgets(b, sizeof b, f)) {
            std::string s(b);
            while (!s.empty() && uint8_t(s.back()) <= 32) s.pop_back();
            if (!s.empty() && s[0] != '#' && !take(i, s)) ++out;
        }
        fclose(f);
    }
    readProps();
    for (int i = 0; i < kTabs; ++i) g_listed[i] = g_tabs[i].items.size();
    for (Tab& t : g_tabs) std::stable_sort(t.items.begin(), t.items.end(), [](const Item& a, const Item& b) { return a.low < b.low; });
    for (int tab : {VEHICLES, PEOPLE, ANIMALS}) number(g_tabs[tab].items);
    const struct { const char* name; Do act; } time[] = {{"Morning, 7:00", MORNING}, {"Noon", NOON}, {"Sunset, 19:00", SUNSET}, {"Midnight", MIDNIGHT}, {"One Hour Later", LATER}, {"One Hour Earlier", EARLIER}, {"Stop Or Start The Clock", STOP_CLOCK}};
    for (const auto& t : time) put(WORLD, "Time", t.name, uint64_t(t.act));
    put(WORLD, "Weather", "The Game's Own Weather", OWN_WEATHER);
    const char* const groups[] = {"Weather", "Classic Weather", "Winter", "Spring", "Summer", "Autumn"};
    for (const Type& t : kTypes)
        if (t.group >= 0 && t.group < 6) put(WORLD, groups[t.group], t.label, kIsWeather | joaat(t.id));  // group 6 belongs to missions
    put(OPTIONS, "Sandbox", "Back To Story Mode (*)", TO_STORY);  // the first of all: whoever came here by itself has to find the way back
    put(OPTIONS, "Sandbox", "Start In Sandbox", START_IN);        // startmenu.h
    const struct { const char* name; Do act; } clean[] = {{"Undo The Last One (Z)", UNDO}, {"Remove My Props", NO_PROPS}, {"Remove My Vehicles", NO_CARS}, {"Remove My People And Animals", NO_PEOPLE}, {"Remove Everything I Made", NOTHING_LEFT}, {"Remove What I'm Looking At", THIS_ONE}};
    for (const auto& c : clean) put(OPTIONS, "Clean Up", c.name, uint64_t(c.act));
    put(OPTIONS, "Clean Up", "Remove My Ropes And Ties", NO_TIES);
    put(OPTIONS, "Clean Up", "Let Go Of All Frozen Things", LET_GO);
    put(OPTIONS, "Sandbox", "No Spoilers", NO_SPOILERS);
    put(OPTIONS, "Sandbox", "Stop People Thinking", NO_THINK);
    put(OPTIONS, "Sandbox", "Quick Respawn", QUICK_RESPAWN);
    put(OPTIONS, "Sandbox", "Show The Real Thing", SHOW_REAL);  // pointed.h
    put(OPTIONS, "Sandbox", "Menu Sounds", SOUNDS);
    put(OPTIONS, "Sandbox", "Menu Volume", VOLUME);  // seen.h
    put(OPTIONS, "Sandbox", "Menu Colour", COLOUR);  // style.h
    put(OPTIONS, "Help", "Show The First Steps", FIRST_STEPS);  // firststeps.h
    put(OPTIONS, "Sandbox", "Rykers Mod Radio And TV", OUR_SETS);  // gameradio.h
    put(OPTIONS, "Sandbox", "Keep Maps Visible", KEEP_LIT);  // keeplit.h
    put(OPTIONS, "Sandbox", "Map Lights", MAP_LIGHTS);  // maplights.h
    put(OPTIONS, "Sandbox", "Map Floors", MAP_FLOORS);  // walk.h
    put(OPTIONS, "Help", "Help: All Keys", KEYS);  // help.h
    put(OPTIONS, "Help", "Ragdoll Key", 870);  // ragdollkey.h
    put(OPTIONS, "Sandbox", "Autosave: Story Goes On", AUTOSAVE);  // counts.h; the two below show only while it asks
    put(OPTIONS, "Sandbox", "From My Story Save (Best)", GO_ON_STORY);
    put(OPTIONS, "Sandbox", "From The World As It Is Now", GO_ON_WORLD);
    if constexpr (kCoop) put(OPTIONS, "Sandbox", "Co-op In Story (Experimental)", COOP_STORY);
    put(OPTIONS, "Police", "Remove The Heat", HEAT);
    put(OPTIONS, "Police", "Never Wanted", NEVER_WANTED);
    put(OPTIONS, "Police", "No Stars", STARS);
    for (int i = 1; i <= 6; ++i) put(OPTIONS, "Police", std::to_string(i) + (i == 1 ? " Star" : " Stars"), uint64_t(STARS) + i);
    addEmotes();
    addPhoto();
    addStation();
    addBugMark();
    addEffects();
    put(PILLS, "Yourself", "Back To Yourself", kYourself);
    g_tabs[PILLS].checked = kBall_ ? 2 : 1;
    logf("menu: %zu props, %zu vehicles, %zu people, %zu animals, %zu weapons on the lists, %d left out", g_tabs[PROPS].items.size(), g_tabs[VEHICLES].items.size(), g_tabs[PEOPLE].items.size(),
         g_tabs[ANIMALS].items.size(), g_tabs[WEAPONS].items.size(), out);
}

// ---- Asking the game ------------------------------------------------------------------------------------------------------
const char* const kGroups[][2] = {{"GROUP_PISTOL", "Pistols"}, {"GROUP_REVOLVER", "Revolvers"}, {"GROUP_SMG", "SMGs"}, {"GROUP_RIFLE", "Assault Rifles"},
                                  {"GROUP_REPEATER", "Rifles"}, {"GROUP_MG", "Machine Guns"}, {"GROUP_SHOTGUN", "Shotguns"}, {"GROUP_SNIPER", "Sniper Rifles"},
                                  {"GROUP_HEAVY", "Heavy Weapons"}, {"GROUP_THROWN", "Throwables"}, {"GROUP_MELEE", "Melee"}, {"", "Tools & Other"}};
constexpr int kGroupCount = sizeof kGroups / sizeof kGroups[0];
void groupWeapons() {
    Tab& t = g_tabs[WEAPONS];
    std::vector<std::pair<int, Item>> all;
    number(t.items);
    for (const Item& i : t.items) {
        const uint32_t g = WEAPON::GET_WEAPONTYPE_GROUP(Hash(i.key));
        int k = 0;
        while (k < kGroupCount - 1 && joaat(kGroups[k][0]) != g) ++k;
        all.push_back({k, i});
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    t.items.clear();
    t.cats.clear();
    for (const auto& a : all) put(WEAPONS, kGroups[a.first][1], a.second.name, a.second.key, a.second.special || !strcmp(kGroups[a.first][1], "Heavy Weapons"));
}
void addSuits();  // suits.h
void addZombies();  // zombies.h
void addBodies();   // outfit.h: the tab Player Model
void addItems();  // items.h
void check() {  // a few each tick
    for (int tab : {PROPS, WEAPONS, VEHICLES, PEOPLE, ANIMALS}) {
        Tab& t = g_tabs[tab];
        if (t.checked >= t.items.size()) continue;
        for (int n = 0; n < 60 && t.checked < t.items.size(); ++n, ++t.checked) {
            Item& i = t.items[t.checked];
            if (tab == WEAPONS) i.ok = uint32_t(i.key) != 0x5595784Fu && WEAPON::IS_WEAPON_VALID(Hash(i.key)) != FALSE;  // that one is empty hands
            else i.ok = (vh::invoke<uint64_t>(tab == PROPS ? 0xF848F103C6D37271ull : tab == VEHICLES ? 0xD21824F5CAB09D98ull : 0x292E82253C0F6216ull, i.key) & 0xFF) != 0;  // IS_MODEL_VALID, _A_VEHICLE, _A_PED
        }
        if (t.checked < t.items.size()) return;
        const size_t all = t.items.size();
        std::vector<Item> good;
        for (const Item& i : t.items)
            if (i.ok) good.push_back(i);
        logf("menu: the game has %zu of %zu %s", good.size(), all, kTabNames[tab]);
        if (good.empty())  // the question itself went wrong, not every one of them
            for (Item& i : t.items) i.ok = true;
        else t.items = good;
        if (tab == WEAPONS) groupWeapons();
        if (tab == PROPS) addItems();
        if (tab == PEOPLE) addSuits(), addZombies(), addBodies();
        if (tab == ANIMALS)  // the same ones to be turned into
            for (const Item& i : t.items) put(PILLS, t.cats[size_t(i.cat)], i.name, i.key, i.special);
        g_tabs[PILLS].checked = g_tabs[PILLS].items.size();
        t.checked = t.items.size();
        return;
    }
}
