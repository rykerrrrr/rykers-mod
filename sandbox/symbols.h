// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A small symbol of our own on each tile that has no picture in Rykers\icons. Included by menu.h before draw(), inside its namespace.
//
// Drawn by the code below from a few strokes, never from anything of a game. Each is written once to Rykers\symbols when it is first in view, because ViceHook
// only shows pictures from files, and it is some forty at most. Which one: a word in the name, else its group, else its tab. Can't it be written, the tile shows its name as before.
//
// A symbol: strokes on a field of 24 x 24, x to the right and y down. "L x y x y ..." a line, "Z ..." a closed one, "O x y r" a ring, "D x y r" a dot.
namespace symbols {
struct Sign { const char *name, *draw; };
const Sign kSigns[] = {
    {"thing", "Z 12 3 20 7 20 17 12 21 4 17 4 7 L 4 7 12 11 20 7 L 12 11 12 21"},
    {"sign", "Z 4 4 20 4 20 12 4 12 L 12 12 12 21 L 8 8 16 8"},
    {"cone", "Z 10.5 3 13.5 3 18 19 6 19 L 3 19 21 19 L 9 9 15 9 L 7.6 14 16.4 14"},
    {"fence", "L 5 21 5 6 7 4 9 6 9 21 L 15 21 15 6 17 4 19 6 19 21 L 2 10 22 10 L 2 16 22 16"},
    {"food", "L 4 11 5 7 9 5 15 5 19 7 20 11 Z 4 11 20 11 20 11.5 4 11.5 L 4 14.5 8 13.5 12 15 16 13.5 20 14.5 L 4 17 5 19.5 19 19.5 20 17"},
    {"bottle", "Z 10 3 14 3 14 8 16.5 11 16.5 21 7.5 21 7.5 11 10 8 L 7.5 14 16.5 14"},
    {"cup", "Z 5 7 16 7 15 20 6 20 L 16 9 20 10 19.5 15 15.6 16"},
    {"lamp", "Z 8 3 16 3 19 12 5 12 L 12 12 12 20 L 8 20.5 16 20.5"},
    {"tool", "Z 5 4 16 4 19 7 16 9 5 9 L 10.5 9 10.5 21 L 13 9 13 21 10.5 21"},
    {"plank", "Z 3 16 17 5 21 8 7 19 L 9 14.5 17 8.4"},
    {"barrel", "Z 7 3 17 3 19 8 19 16 17 21 7 21 5 16 5 8 L 5 8 19 8 L 5 16 19 16"},
    {"crate", "Z 4 4 20 4 20 20 4 20 L 4 8 20 8 L 4 16 20 16 L 6 16 18 8"},
    {"pot", "Z 5 9 19 9 18 19 6 19 L 5 11 2 11 L 19 11 22 11 L 4 6.5 20 6.5 L 12 6.5 12 4"},
    {"bath", "Z 3 12 21 12 19 18 5 18 L 6 18 5.5 21 L 18 18 18.5 21 L 6 12 6 5 8 3 10 5"},
    {"chair", "L 7 3 7 21 L 7 13 17 13 17 21 L 7 3 9 3 9 13"},
    {"sofa", "Z 3 10 6 10 6 14 18 14 18 10 21 10 21 18 3 18 L 6 10 6 6 18 6 18 10 L 5 18 5 20.5 L 19 18 19 20.5"},
    {"screen", "Z 3 5 21 5 21 17 3 17 L 12 17 12 20 L 8 20.5 16 20.5"},
    {"phone", "Z 7 3 17 3 17 21 7 21 L 7 6 17 6 L 7 17.5 17 17.5 D 12 19.3 .6"},
    {"speaker", "Z 6 3 18 3 18 21 6 21 O 12 14.5 4 D 12 14.5 1 O 12 7 1.7"},
    {"table", "Z 3 7 21 7 21 9.5 3 9.5 L 5.5 9.5 5.5 20 L 18.5 9.5 18.5 20"},
    {"ball", "O 12 12 9 L 3 12 21 12 L 12 3 9 7.5 8 12 9 16.5 12 21 L 12 3 15 7.5 16 12 15 16.5 12 21"},
    {"cupboard", "Z 4 3 20 3 20 20 4 20 L 12 3 12 20 L 10 10 10 13 L 14 10 14 13 L 6 20 6 22 L 18 20 18 22"},
    {"bed", "L 3 5 3 20 L 3 16 21 16 L 21 20 21 12 9 12 9 16 Z 4.5 11 7.5 11 7.5 13.5 4.5 13.5"},
    {"parasol", "Z 3 11 5 7 9 4.5 12 4 15 4.5 19 7 21 11 L 12 4 12 21 L 8 21 16 21"},
    {"plant", "Z 7 15 17 15 16 21 8 21 L 12 15 12 9 L 12 11 8 10 6 6 10 7 12 11 L 12 9 13.5 5 18 3.5 17 8 12 9"},
    {"book", "Z 3 5 10 5 12 6.5 14 5 21 5 21 18 14 18 12 19.5 10 18 3 18 L 12 6.5 12 19.5"},
    {"tyre", "O 12 12 9 O 12 12 4 L 12 3 12 8 L 12 16 12 21 L 3 12 8 12 L 16 12 21 12"},
    {"door", "Z 6 3 18 3 18 21 6 21 L 3 21 21 21 D 15 12 1"},
    {"bin", "Z 6 7 18 7 17 21 7 21 L 4 7 20 7 L 9.5 7 10 4 14 4 14.5 7 L 10 11 10.4 17 L 14 11 13.6 17"},
    {"car", "Z 2 12 6 11 9 7 16 7 19 11 22 12 22 16 2 16 L 7 11 18 11 O 7 17 2.2 O 17 17 2.2"},
    {"truck", "Z 2 6 14 6 14 16 2 16 L 14 9 18 9 22 13 22 16 14 16 O 6 17.5 2.2 O 18 17.5 2.2"},
    {"bike", "O 6 16 4 O 18 16 4 L 6 16 10 9 16 9 18 16 L 10 9 12.5 16 16 9 L 12.5 16 6 16 L 16 9 15 6 18 5.5 L 8.5 7.5 11.5 7.5"},
    {"boat", "Z 2 14 22 14 18 19 5 19 L 6 14 8 9 15 9 17 14 L 2 21.5 7 21.5 9 20.5 12 21.5 15 20.5 17 21.5 22 21.5"},
    {"helicopter", "L 3 4 19 4 L 11 4 11 7 Z 6 9 9 7 14 7 17 10 17 14 14 16 8 16 6 13 L 17 11 22 10 L 22 7.5 22 12.5 L 6 19.5 17 19.5 L 9 16 9 19.5 L 14 16 14 19.5"},
    {"plane", "Z 12 2 13.5 4 13.5 9 21 14 21 16 13.5 14 13 18.5 16 20.5 16 22 12 21 8 22 8 20.5 11 18.5 10.5 14 3 16 3 14 10.5 9 10.5 4"},
    {"trailer", "Z 5 6 21 6 21 16 5 16 L 5 14 2 14 2 17 O 11 17.8 2 O 16.5 17.8 2"},
    {"pistol", "Z 3 6 21 6 21 10.5 11 10.5 9 19 4.5 19 6 10.5 3 10.5 L 10.6 13.5 14 13.5 14 10.5"},
    {"rifle", "Z 1.5 11 6 9.5 13 9.5 13 12.5 8 12.5 2 15.5 L 13 10.5 22.5 10.5 L 10.5 12.5 11.5 17 L 7.5 12.5 6.8 15.5 L 8 9.5 8 7.5 11 7.5"},
    {"scoped", "Z 1.5 12 6 11 12 11 12 13.5 7.5 13.5 2 16.5 L 12 12 22.5 12 L 5.5 7 13.5 7 13.5 9 5.5 9 5.5 7 L 9.5 9 9.5 11 L 17 12 15.5 17 L 17 12 18.5 17"},
    {"launcher", "Z 2 9 18 9 18 13 2 13 L 18 8 22 6.5 22 15.5 18 14 L 7.5 13 7 18 L 11.5 13 11 16.5 L 9 9 9 6.5 11.5 6.5"},
    {"throw", "O 11.5 14.5 6.5 L 9.5 8 9.5 5 13.5 5 13.5 8 L 13.5 5.5 17 6 19 10 O 7.5 5 1.8"},
    {"knife", "Z 3 21 2.5 18.5 8 13 10.5 15.5 5 21 L 8 13 18 3 21 3 20.5 7 10.5 15.5"},
    {"person", "O 12 6.5 3.6 L 4.5 21 5 16.5 8 13.5 16 13.5 19 16.5 19.5 21"},
    {"paw", "Z 12 11.5 15.5 14 17 17.5 15 20 12 19 9 20 7 17.5 8.5 14 O 5 11 1.8 O 9 6 1.9 O 15 6 1.9 O 19 11 1.8"},
    {"bird", "Z 2 6 8 9 11 13 14 7 20 3 18 10 21 13 16 15 12 18 6 17 9 14.5 3 11 L 11 18 10 21.5"},
    {"fish", "Z 2.5 12 7 7.5 12 7 16.5 11 21.5 6.5 21.5 17.5 16.5 13 12 17 7 16.5 D 7 11 .9 L 10.5 9.5 11.5 12 10.5 14.5"},
    {"bug", "Z 12 6 16 9 16 16 12 20 8 16 8 9 L 12 9 12 20 L 8 10 4 7 L 8 13 3 13 L 8 16 4 19 L 16 10 20 7 L 16 13 21 13 L 16 16 20 19 L 10.5 6.5 9 3.5 L 13.5 6.5 15 3.5"},
    {"lizard", "L 4 5 7 4 9 6.5 12 9 14.5 13 13.5 17 10 19.5 6 20 L 9 6.5 5.5 9.5 L 11 8 14 5 L 14.3 12 18.5 11 L 14.4 14.5 17.5 18 D 5.8 5 .8"},
    {"cross", "Z 9 3 15 3 15 9 21 9 21 15 15 15 15 21 9 21 9 15 3 15 3 9 9 9"},
    {"shield", "Z 12 3 20 6 19.5 13 16.5 18 12 21 7.5 18 4.5 13 4 6 L 12 3 12 21"},
    {"antenna", "L 12 9 12 21 L 8 21 16 21 D 12 7 1.3 L 8 3.5 6.5 7 8 10.5 L 16 3.5 17.5 7 16 10.5 L 5 1.5 3 7 5 12.5 L 19 1.5 21 7 19 12.5"},
    {"drop", "Z 12 3 17 11 18 15 16 19.5 12 21 8 19.5 6 15 7 11"},
};
struct By { const char *word, *name; };
const By kWords[] = {  // in a name; the first that is there. Whole words, also with an s behind
    {"street lamp", "lamp"}, {"streetlight", "lamp"}, {"traffic light", "lamp"}, {"candle", "lamp"}, {"lamp", "lamp"}, {"light", "lamp"}, {"lantern", "lamp"}, {"pathlight", "lamp"},
    {"armchair", "sofa"}, {"sofa", "sofa"}, {"couch", "sofa"}, {"chair", "chair"}, {"stool", "chair"}, {"bench", "sofa"}, {"seat", "chair"}, {"toilet", "bath"}, {"bath", "bath"}, {"sink", "bath"}, {"shower", "bath"},
    {"bedside", "cupboard"}, {"bed", "bed"}, {"mattress", "bed"}, {"table", "table"}, {"desk", "table"}, {"counter", "table"},
    {"cone", "cone"}, {"fence", "fence"}, {"gate", "fence"}, {"barrier", "fence"}, {"railing", "fence"}, {"sign", "sign"}, {"billboard", "sign"},
    {"barrel", "barrel"}, {"drum", "barrel"}, {"keg", "barrel"}, {"tank", "barrel"}, {"crate", "crate"}, {"pallet", "crate"}, {"box", "crate"}, {"case", "crate"},
    {"bottle", "bottle"}, {"wine", "bottle"}, {"beer", "bottle"}, {"cup", "cup"}, {"mug", "cup"}, {"glass", "cup"}, {"can", "barrel"}, {"bin", "bin"}, {"dumpster", "bin"}, {"trash", "bin"},
    {"tv", "screen"}, {"monitor", "screen"}, {"laptop", "screen"}, {"screen", "screen"}, {"computer", "screen"}, {"phone", "phone"}, {"speaker", "speaker"}, {"radio", "speaker"}, {"boombox", "speaker"},
    {"ball", "ball"}, {"beachball", "ball"}, {"tyre", "tyre"}, {"wheel", "tyre"}, {"door", "door"}, {"shelf", "cupboard"}, {"cabinet", "cupboard"}, {"drawer", "cupboard"}, {"locker", "cupboard"}, {"wardrobe", "cupboard"},
    {"plant", "plant"}, {"palm", "plant"}, {"tree", "plant"}, {"vase", "plant"}, {"flower", "plant"}, {"book", "book"}, {"magazine", "book"}, {"plank", "plank"}, {"hammer", "tool"}, {"umbrella", "parasol"}, {"parasol", "parasol"},
    {"pan", "pot"}, {"pot", "pot"}, {"trailer", "trailer"}, {"aerial", "antenna"}, {"antenna", "antenna"}, {"satellite", "antenna"}, {"extinguisher", "bottle"}, {"fridge", "cupboard"}, {"freezer", "cupboard"}, {"curtain", "door"}};
const By kArms[] = {  // weapons the game puts in no group of its own
    {"sniper", "scoped"}, {"rifle", "rifle"}, {"shotgun", "rifle"}, {"smg", "rifle"}, {"machine gun", "rifle"}, {"speargun", "rifle"}, {"launcher", "launcher"}, {"rocket", "launcher"}, {"pistol", "pistol"}, {"revolver", "pistol"}, {"magnum", "pistol"},
    {"knife", "knife"}, {"machete", "knife"}, {"hatchet", "knife"}, {"grenade", "throw"}, {"molotov", "bottle"}, {"basketball", "ball"}, {"binocular", "thing"}, {"camera", "thing"}, {"hammer", "tool"}, {"bat", "tool"}, {"crowbar", "tool"}};
const By kGroups[] = {
    {"Street & Signs", "sign"}, {"Fences & Barriers", "fence"}, {"Food & Drink", "food"}, {"Lights", "lamp"}, {"Building & Tools", "tool"}, {"Barrels & Crates", "crate"}, {"Kitchen & Bathroom", "pot"},
    {"Seats & Sofas", "sofa"}, {"TVs & Electronics", "screen"}, {"Tables & Desks", "table"}, {"Sport & Games", "ball"}, {"Cupboards & Beds", "cupboard"}, {"Boats & Beach", "parasol"}, {"Garden & Farm", "plant"},
    {"Books & Other", "book"}, {"Boats", "boat"}, {"Helicopters", "helicopter"}, {"Planes", "plane"}, {"Motorcycles & Bicycles", "bike"}, {"Trailers", "trailer"}, {"Industrial & Utility", "truck"}, {"Vans & Buses", "truck"},
    {"Pistols", "pistol"}, {"Revolvers", "pistol"}, {"Sniper Rifles", "scoped"}, {"Heavy Weapons", "launcher"}, {"Throwables", "throw"}, {"Melee", "knife"},
    {"Birds", "bird"}, {"Fish", "fish"}, {"Crustaceans & Insects", "bug"}, {"Reptiles", "lizard"}, {"Amphibians", "lizard"}, {"Health", "cross"}, {"Food", "food"}, {"Drinks", "cup"}};
const char* pick(int tab, const std::string& low, const std::string& group) {
    const bool arms = tab == WEAPONS && (group.empty() || group == "Tools & Other");
    if (tab == PROPS || arms)
        for (const By *at_ = arms ? std::begin(kArms) : std::begin(kWords), *end = arms ? std::end(kArms) : std::end(kWords); at_ != end; ++at_) {
            const By& w = *at_;
            const size_t n = strlen(w.word);
            for (size_t at = low.find(w.word); at != std::string::npos; at = low.find(w.word, at + 1)) {
                const size_t to = at + n + (at + n < low.size() && low[at + n] == 's');
                if ((!at || !isalnum(uint8_t(low[at - 1]))) && (to >= low.size() || !isalnum(uint8_t(low[to])))) return w.name;
            }
        }
    if (arms) return "thing";  // no word of it is known: nothing that could be wrong
    if (tab == ITEMS && low.find("armor") != std::string::npos) return "shield";
    if (tab == ITEMS && (low.find("fire") != std::string::npos || low.find("wash") != std::string::npos)) return "drop";
    for (const By& g : kGroups) if (group == g.word) return g.name;
    return tab == VEHICLES ? "car" : tab == WEAPONS ? "rifle" : tab == PEOPLE || tab == MODEL ? "person" : tab == ANIMALS || tab == PILLS ? "paw" : tab == ITEMS ? "food" : "thing";
}
std::string picture(const char* draw) {  // 96 x 96, white, thin; as see-through as its strokes leave it
    struct Part { float ax, ay, bx, by, r; };  // r 0: a line; above: a ring; below: a dot
    std::vector<Part> v;
    std::vector<float> n;
    char what = 0;
    const auto end = [&] {
        if (what == 'O' || what == 'D') { if (n.size() == 3) v.push_back({n[0], n[1], 0, 0, what == 'O' ? n[2] : -n[2]}); }
        else for (size_t i = 0; i + 3 < n.size(); i += 2) v.push_back({n[i], n[i + 1], n[i + 2], n[i + 3], 0});
        if (what == 'Z' && n.size() >= 4) v.push_back({n[n.size() - 2], n[n.size() - 1], n[0], n[1], 0});
        n.clear();
    };
    for (const std::string& w : split(draw, ' ')) {
        if (!w.empty() && isalpha(uint8_t(w[0]))) end(), what = w[0];
        else n.push_back(float(atof(w.c_str())));
    }
    end();
    return markart::png(96, 96, [&](float x, float y) {
        const float px = 12 + x * 12, py = 12 - y * 12;
        float off = 99;
        for (const Part& p : v) {
            if (p.r) { const float d = std::hypot(px - p.ax, py - p.ay); off = std::min(off, p.r > 0 ? std::fabs(d - p.r) : std::max(0.f, d + p.r)); continue; }
            const float ux = p.bx - p.ax, uy = p.by - p.ay, l = ux * ux + uy * uy, k = l > 0 ? markart::clamp(((px - p.ax) * ux + (py - p.ay) * uy) / l) : 0;
            off = std::min(off, std::hypot(px - p.ax - ux * k, py - p.ay - uy * k));
        }
        return markart::grey(1, markart::clamp((.72f - off) / .25f + .5f));
    });
}
bool there(const wchar_t* name, const std::string& png) {  // from an earlier start, whole: then nothing is written (a write waits for the disk, in the middle of a frame)
    FILE* const f = file(name, L"rb");
    if (!f) return false;
    std::string s(png.size() + 1, 0);
    s.resize(fread(&s[0], 1, s.size(), f));
    fclose(f);
    return s == png;
}
int of(int tab, const Item& i) {  // its texture; -1: none, -2: not yet
    static std::unordered_map<std::string, int> known;
    static std::unordered_map<uint64_t, int> its;  // asked for every tile in every frame
    const uint64_t which = i.key * 32 + uint64_t(tab);
    if (const auto it = its.find(which); it != its.end()) return it->second;
    const Tab& t = g_tabs[tab];
    const char* const name = pick(tab, i.low, i.from < 0 && g_tab != FAVORITES && size_t(i.cat) < t.cats.size() ? t.cats[size_t(i.cat)] : [&] {  // a copy in another tab: its group is only known where it belongs
        const Item* const is = itemOf(tab, i.key);
        return is && size_t(is->cat) < t.cats.size() ? t.cats[size_t(is->cat)] : std::string();
    }());
    const auto it = known.find(name);
    if (it != known.end()) return its[which] = it->second;
    if (g_fresh < 6) return -2;
    g_fresh -= 6;
    int& tex = known[name] = -1;
    for (const Sign& s : kSigns) {
        if (strcmp(s.name, name)) continue;
        const std::wstring dir = modsDir() + L"Rykers\\symbols";
        CreateDirectoryW(dir.c_str(), nullptr);
        const std::string path = std::string("Rykers\\symbols\\") + name + ".png", png = picture(s.draw);
        const std::wstring wide(path.begin(), path.end());
        if (there(wide.c_str(), png) || keepText(wide.c_str(), png)) tex = createTexture(path.c_str());
    }
    return its[which] = tex;
}
int ofProp(uint64_t key) {  // for a dupe's tile: a prop of the menu
    const Item* const i = itemOf(PROPS, key);
    return i && i->look.empty() ? of(PROPS, *i) : -1;
}
void draw(int tab, const Item& i, const Box& b) {  // the symbol, and the whole name under it; the name alone while the symbol isn't ready
    constexpr float line = .0165f * 1.15f;
    const size_t n = std::max<size_t>(1, nameLines(b, i.name).size());
    const float h = std::min(.042f, b.h - .012f - float(n) * line), w = h / g_wide;
    const int p = h < .02f ? -1 : of(tab, i);
    if (p == -1) return nameIn(b, i.name);
    if (p >= 0) drawImage(p, b.x + (b.w - w) / 2, b.y + (b.h - float(n) * line - h) / 2 - .001f, w, h, .62f);
    nameIn({b.x, b.y + b.h - float(n) * line - .005f, b.w, float(n) * line}, i.name);
}
}  // namespace symbols
