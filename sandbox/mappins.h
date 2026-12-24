// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Friends on the map: a pin of the game's own for each, on the small map and the big one, with their name and colour, which goes where they go. It needs no
// puppet, so it is there at any distance. Included by peers.h, inside its namespace.
//
// What was read in the game's program (build 1.0.2.1) and what only the game shows:
// - A pin is made from a style, a record in a table. One whose style isn't in the table gives no number, or a number without a pin: so each is looked for in the
//   table, asked for and read back, and the next style has its turn when it isn't there. Whether a pin can be SEEN nobody can ask: styles known to draw come first.
// - No command takes a name that isn't one of the game's own texts. The one for players in an online game writes plain text onto the pin, with five functions
//   of the program. writeName() does the same with ours, after it has compared the code of all five, and the name is read back off the pin.
// - The game's pins can't show which way somebody looks: there is no command for it. The small map drawn here does.
// - If a name doesn't work it stands beside, with direction and distance. If no pin works, a small map is drawn: only dots, so it tells nothing about the world.
//
// A pin isn't part of a save, and none is left over: they go at a load, on the way out of sandbox, with the option, with the friend and with the add-on. The game may give a number of ours to
// a mark of its own after a load: so a pin is only moved or taken away while it stands where we put it. Otherwise it is only forgotten.
bool g_onMap = true;         // the option
bool g_storyPins = false;    // map=3: pins of the game in the host's own story too. Until it is proven that none gets into a save, the story has the drawn map
bool g_mapDrawn = false;     // map=2 in multiplayer.txt: the drawn map, whatever the game can do
struct FriendLook { uint32_t rgba; const char* colour; };  // the colour records hold a colour and nothing else
const FriendLook kFriendLooks[] = {{0xB98CFFFFu, "blip_modifier_debug_purple"}, {0x6FDC7FFFu, "blip_modifier_debug_green"}, {0xF2D24BFFu, nullptr}, {0x62AEFFFFu, nullptr}};
constexpr uint32_t kYellowPin = 0xB844AAAFu, kBluePin = 0x2262B668u;  // the same for yellow and blue: nobody knows what they are called
uint32_t friendColor(int i) { return kFriendLooks[i & 3].rgba; }      // the name over their head, their pin and their dot
namespace pins {
constexpr float kOurs = 2.f;        // m
constexpr ULONGLONG kMoves = 100;   // ms
const char* const kStyles[] = {"blip_style_companion", "blip_style_friendly", "blip_style_temporary_vehicle", "blip_style_heat_vehicle"};  // all four have been seen on the map. The first shows at any distance by itself
constexpr int kStyleCount = int(sizeof kStyles / sizeof *kStyles);
struct Pin {
    int id = 0;
    Vector3 at, was;                // where we put it last, and before that
    std::string name;
    int named = 0;                  // 1: it was read back off the pin
    int reads = 0;                  // how often the name is still looked for
    ULONGLONG again = 0;
    int lost = 0;
    bool failed = false;
};
struct Left { int id; Vector3 at; };
Pin g_pins[net::kSlots];
std::vector<Left> g_left;           // didn't go when told to
int g_style = 0, g_round = 0, g_works = -1;  // g_works: the style that did
int g_names = 0;                    // 1: the game shows them, -1: it can't
ULONGLONG g_again = 0;
bool g_out = false, g_told[kStyleCount] = {}, g_toldNames = false, g_toldOut = false;
int g_panel = 0;                    // what is drawn beside: 0 nothing, 1 names, 2 the small map

int inTable(uint32_t style) {       // is there such a record: 1, 0, or -1 for don't know
    if (!usable() || !readable(g_base + 0x999AA00, 16)) return -1;
    const uint64_t at = *reinterpret_cast<const uint64_t*>(g_base + 0x999AA00);
    const uint32_t n = *reinterpret_cast<const uint16_t*>(g_base + 0x999AA08);
    if (!at || !n || !readable(at, size_t(n) * 0x28)) return -1;
    for (uint32_t i = 0; i < n; ++i) if (*reinterpret_cast<const uint32_t*>(at + i * 0x28ull) == style) return 1;
    return 0;
}
constexpr uint64_t kLock = 0xAAD44E0, kLockIn = 0x4B40, kLockOut = 0x4D9DAB0, kFindPin = 0x15446D0, kMakeText = 0x375E010, kTextOn = 0xC1B770, kTextGone = 0xC1B950, kNameKind = 0x63162D0;
bool mayWrite() {
    static const uint8_t in[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48, 0x8B, 0x19, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58};
    static const uint8_t out[] = {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x44, 0x8D, 0x48, 0xFF, 0x48, 0x89};
    static const uint8_t find[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x89, 0xCE, 0xE8, 0x64, 0x44, 0x98, 0x03, 0xE8, 0x5F, 0x61, 0x6D, 0xFF, 0x48, 0x89, 0xC1, 0x89, 0xF2, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xE9, 0x60, 0x61, 0x6D, 0xFF};
    static const uint8_t make_[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6, 0x48, 0x89, 0xCF, 0x31, 0xC9, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF, 0x44, 0x89, 0xC3, 0x45, 0x31, 0xF6, 0xE8, 0xBF, 0x7B, 0x85};
    static const uint8_t on[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8A, 0x81, 0x4B, 0x01, 0, 0, 0x48, 0x89, 0xD7, 0x48, 0x89, 0xCE, 0x3C, 0x01, 0x74, 0x4B, 0xB9, 0x20, 0, 0, 0, 0xE8, 0x9F, 0xB9, 0x37};
    static const uint8_t gone[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x31, 0xD2, 0x48, 0x89, 0xCE, 0xE8, 0x11, 0, 0, 0, 0x48, 0x8B, 0x0E, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xE9, 0xE4, 0x4D, 0x39, 0x04};
    static int is = 0;
    if (!is) is = usable() && same(kLockIn, in, sizeof in) && same(kLockOut, out, sizeof out) && same(kFindPin, find, sizeof find) && same(kMakeText, make_, sizeof make_) && same(kTextOn, on, sizeof on) && same(kTextGone, gone, sizeof gone) ? 1 : -1;
    return is > 0;
}
int withPin(int id, const char* s, uint64_t* pin) {  // what SET_BLIP_NAME_TO_PLAYER_NAME does, with a text of ours; without one it only finds the pin
    void* const lock = reinterpret_cast<void*>(g_base + kLock);
    int ok = 0;
    __try {
        reinterpret_cast<void (*)(void*)>(g_base + kLockIn)(lock);
        __try {
            if (void* const b = reinterpret_cast<void* (*)(int)>(g_base + kFindPin)(id)) {
                if (pin) *pin = reinterpret_cast<uint64_t>(b);
                if (s) {
                    alignas(16) uint64_t text[2] = {};
                    reinterpret_cast<void* (*)(void*, const char*, uint8_t)>(g_base + kMakeText)(text, s, 1);
                    reinterpret_cast<void (*)(void*, void*)>(g_base + kTextOn)(b, text);
                    reinterpret_cast<void (*)(void*)>(g_base + kTextGone)(text);
                }
                ok = 1;
            }
        } __finally { reinterpret_cast<void (*)(void*)>(g_base + kLockOut)(lock); }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = -1; }
    return ok;
}
bool writeName(int id, const char* s) { return withPin(id, s, nullptr) > 0; }
bool readName(int id, char* out, size_t n) {
    uint64_t b = 0, part = 0, v[2] = {};
    if (withPin(id, nullptr, &b) <= 0 || !readable(b + 0x130, 8)) return false;
    part = *reinterpret_cast<const uint64_t*>(b + 0x130);
    if (!readable(part, 16)) return false;
    memcpy(v, reinterpret_cast<const void*>(part), sizeof v);
    if (v[0] != g_base + kNameKind) return false;
    for (size_t i = 0; i + 1 < n; ++i) {
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(v[1] + i), out + i, 1, nullptr)) return false;
        if (!out[i]) return true;
    }
    return false;
}

std::string plain(const std::string& s, int i) {  // from somebody else's computer: short, and nothing in it the game could take for a sign of its own
    std::string r;
    for (const char c : s) if (c >= 32 && c < 127 && !strchr("~<>%\\{}", c) && r.size() < 16) r += c;
    while (!r.empty() && r.back() == ' ') r.pop_back();
    while (!r.empty() && r[0] == ' ') r.erase(0, 1);
    return r.empty() ? "Player " + std::to_string(i + 1) : r;
}
std::string nameFor(int i) { return plain(nameOf(i), i); }
bool near_(const Vector3& a, const Vector3& b) { return std::fabs(a.x - b.x) < kOurs && std::fabs(a.y - b.y) < kOurs; }
bool stands(int id, const Vector3& at) {  // whether there is a pin at that place. The game looks for the number among those of the script that runs now: its no alone means little
    const Vector3 v = HUD::GET_BLIP_COORDS(id);
    return near_(v, at) && (v.x != 0 || v.y != 0 || HUD::DOES_BLIP_EXIST(id));  // nobody's number stands at 0, 0
}
bool ours(const Pin& p) { return p.id && (stands(p.id, p.at) || stands(p.id, p.was)); }
void keepLeft();
void removeBlip(int id) {
    alignas(16) uint64_t cell[2] = {uint32_t(id), 0};  // it takes the address, and clears it
    HUD::REMOVE_BLIP(reinterpret_cast<Any>(cell));
}
void takeAway(int id) {             // one that is ours for sure
    const Vector3 v = HUD::GET_BLIP_COORDS(id);
    removeBlip(id);
    if (stands(id, v) && g_left.size() < 16) g_left.push_back({id, v}), keepLeft();
}
void drop(Pin& p) {
    if (ours(p)) takeAway(p.id);
    p = Pin{};
}
void keepLeft() {                   // the process outlives the add-on: what wouldn't go is tried again after a reload
    std::string s;
    char b[80];
    for (const Left& l : g_left) snprintf(b, sizeof b, "%d %.2f %.2f ", l.id, l.at.x, l.at.y), s += b;
    SetEnvironmentVariableA("RYKERS_MAP_PINS", s.empty() ? nullptr : s.c_str());
}
void over() {
    for (Pin& p : g_pins) drop(p);
    g_panel = 0;
}
void afresh() { g_style = g_round = 0, g_works = -1, g_names = 0, g_again = 0, g_out = false; }  // the option was turned on: everything gets another go
void tidy(bool loading, ULONGLONG t) {  // each frame, whatever goes on
    static bool read = false;
    static ULONGLONG next = 0;
    if (!read) {
        read = true;
        char b[900] = "";
        const DWORD n = GetEnvironmentVariableA("RYKERS_MAP_PINS", b, sizeof b);
        SetEnvironmentVariableA("RYKERS_MAP_PINS", nullptr);
        int id = 0, used = 0;
        float x = 0, y = 0;
        if (n && n < sizeof b) for (const char* s = b; sscanf(s, "%d %f %f %n", &id, &x, &y, &used) == 3 && g_left.size() < 16; s += used) g_left.push_back({id, vec(x, y, 0)});
    }
    if (loading || !together() || !g_onMap) over();
    if (g_left.empty() || loading || t < next) return;
    next = t + 2000;
    for (size_t i = g_left.size(); i-- > 0;) {
        const Left& l = g_left[i];
        if (stands(l.id, l.at)) removeBlip(l.id);  // as long as it takes
        else g_left.erase(g_left.begin() + long(i));
    }
    keepLeft();
}
bool shown(int i, ULONGLONG t) {    // here, not loading, and heard from lately
    const net::Peer& p = g_net.peers[i];
    if (!p.in || !p.hasState || p.silent || (p.state.flags & net::AWAY) || t > p.heard + 5000) return false;
    for (const float v : p.state.at) if (!std::isfinite(v) || std::fabs(v) > 50000.f) return false;
    return true;
}
const char* tryStyle(int i, int style, const Vector3& at) {  // nullptr: the pin is there
    Pin& p = g_pins[i];
    const uint32_t key = joaat(kStyles[style]);
    if (!inTable(key)) return "this game doesn't have it";
    const int id = MAP::BLIP_ADD_FOR_COORDS(key, at);
    if (!id) return "the game made none";
    const Vector3 is = HUD::GET_BLIP_COORDS(id);
    const bool asked = HUD::DOES_BLIP_EXIST(id) != FALSE;
    if (!near_(is, at)) {
        if (asked) takeAway(id);  // a new number that exists is ours, wherever it stands
        return asked ? "it stood somewhere else" : "there was a number, but no pin";
    }
    const uint32_t tint = (i & 3) == 2 ? kYellowPin : (i & 3) == 3 ? kBluePin : joaat(kFriendLooks[i & 3].colour), far_ = joaat("blip_modifier_long_range");
    const bool coloured = inTable(tint) && MAP::BLIP_ADD_MODIFIER(id, tint);
    if (style && inTable(far_)) MAP::BLIP_ADD_MODIFIER(id, far_);  // the first one is seen from any distance by itself
    p.id = id;
    p.at = p.was = at;
    p.failed = false;
    if (!g_told[style]) {
        g_told[style] = true;
        logf("map: player %d's pin: style %d of %d, there%s, %d m from where they are%s", i + 1, style + 1, kStyleCount, asked ? "" : " (but the game says it isn't)", int(size(vec(is.x - at.x, is.y - at.y, 0))), coloured ? ", in their colour" : ", without a colour of its own");
    }
    return nullptr;
}
void makePin(int i, const Vector3& at, ULONGLONG t) {  // one style at a go
    Pin& p = g_pins[i];
    const char* const why = tryStyle(i, g_style, at);
    if (!why) { g_works = g_style; return; }
    p.failed = true;
    if (g_works == g_style) {       // it did before: the game's marks may be all in use
        p.again = t + 10000;
        return;
    }
    static bool told[kStyleCount] = {};
    if (!told[g_style]) told[g_style] = true, logf("map: style %d of %d doesn't work: %s", g_style + 1, kStyleCount, why);
    if (++g_style < kStyleCount) return;
    g_out = true;
    g_again = t + 60000ull * ++g_round;
    if (!g_toldOut) g_toldOut = true, logf("map: the game makes no pin for us: friends are on a small map of our own");
}
void nameIt(int i) {
    Pin& p = g_pins[i];
    const std::string n = nameFor(i), on = n + " ";  // the space: so it can't be the name of one of the game's own texts, which would show in its place
    if (p.name != n && g_names >= 0) {
        p.name = n;
        p.named = 0;
        p.reads = mayWrite() && writeName(p.id, on.c_str()) ? 30 : 0;  // about 3 s. Counted, not timed: the game may stand still in between
    }
    if (p.named || g_names < 0) return;
    char b[40] = "";
    if (readName(p.id, b, sizeof b) && on == b) {
        p.named = 1;
        g_names = 1;
        if (!g_toldNames) g_toldNames = true, logf("map: player %d's name is on their pin, read back right", i + 1);
    } else if (--p.reads < 0) {
        g_names = -1;
        for (Pin& q : g_pins) q.named = 0;
        logf("map: names don't go on the pins (%s): they stand beside, with the distance", mayWrite() ? "read back, it wasn't there" : "this game version isn't known");
    }
}
// ---- Drawn over the game: names for pins without one, or the small map ----
const char* wayTo(const Vector3& d) {
    static const char* const k[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return k[int(std::floor(std::atan2(d.x, d.y) / .7853982f + .5f) + 8) % 8];
}
void drawPanel(const bool* who, bool map, ULONGLONG) {
    const Vector3 my = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    constexpr float side = .17f, x = .012f, row = .024f;
    const float w = side / g_wide;
    float y = map ? .36f : .5f, most = 0;
    if (map) {
        for (int i = 0; i < net::kSlots; ++i) if (who[i]) { const Vector3 d = vec3(g_net.peers[i].state.at) - my; most = std::max(most, std::max(std::fabs(d.x), std::fabs(d.y))); }
        const float reach = within(most * 1.2f, 150.f, 3000.f), cx = x + w / 2, cy = y + side / 2;  // who is farther stands at the edge
        auto dot_ = [&](float px, float py, float s, uint32_t c) { drawRect(px - s / g_wide / 2, py - s / 2, s / g_wide, s, c); };
        auto one = [&](float dx, float dy, float heading, uint32_t c) {
            const float px = cx + within(dx / reach, -1, 1) * (w / 2 - .008f), py = cy - within(dy / reach, -1, 1) * (side / 2 - .012f);
            dot_(px - std::sin(heading) * .011f / g_wide, py - std::cos(heading) * .011f, .006f, c);  // which way they look
            dot_(px, py, .012f, c);
        };
        drawRect(x, y, w, side, thin(kBack, 0xC0));
        drawRect(x, y, w, .002f, kPink);
        drawText("Friends", x + .005f, y + .005f, .016f, kDim, 0);
        drawText("N", cx, y + .005f, .016f, kDim, 1);
        one(0, 0, g_view.yaw, kPink);
        for (int i = 0; i < net::kSlots; ++i) if (who[i]) { const net::State& s = g_net.peers[i].state; one(s.at[0] - my.x, s.at[1] - my.y, s.heading, friendColor(i)); }
        y += side + .004f;
    }
    for (int i = 0; i < net::kSlots; ++i) {
        if (!who[i]) continue;
        Vector3 d = vec3(g_net.peers[i].state.at) - my;
        d.z = 0;
        const int m = int(size(d));
        const std::string s = nameFor(i) + "  " + (m < 1000 ? std::to_string(m) + " m" : std::to_string(m / 1000) + "." + std::to_string(m % 1000 / 100) + " km") + (m > 3 ? std::string("  ") + wayTo(d) : "");
        drawRect(x, y, std::max(w, s.size() * .0088f / g_wide + .016f), row - .002f, thin(kBack, 0x90));
        drawRect(x + .004f, y + .006f, .01f / g_wide, .01f, friendColor(i));
        drawText(s.c_str(), x + .013f, y + .003f, .017f, kText, 0);
        y += row;
    }
}
void tick(bool may, bool clean, ULONGLONG t, const bool* yes = nullptr) {  // each frame while playing together. yes: in the story, who said they come along
    static ULONGLONG next = 0;
    const bool go = t >= next;
    if (go) next = t + kMoves;
    if (g_out && t >= g_again && g_round < 3) g_out = false, g_style = 0;  // the map may not have been ready
    const bool drawn = g_mapDrawn || (yes && !g_storyPins);
    bool list[net::kSlots] = {}, any = false, map = false;
    for (int i = 0; i < net::kSlots; ++i) {
        Pin& p = g_pins[i];
        if (!may || !g_onMap || drawn || !shown(i, t) || (yes && !yes[i])) { if (p.id || p.failed) drop(p); }
        else if (go && !p.id) { if (!g_out && t >= p.again) makePin(i, vec3(g_net.peers[i].state.at), t); }
        else if (go) {
            const Vector3 at = vec3(g_net.peers[i].state.at);
            if (!ours(p)) {                // a load, or the game took it: the number may be somebody else's by now
                const int lost = std::min(p.lost + 1, 15);
                p = Pin{};
                p.lost = lost;
                p.again = t + 2000ull * lost;
                continue;
            }
            if (size(at - p.at) > .3f) HUD::SET_BLIP_COORDS(p.id, at), p.was = p.at, p.at = at;
            nameIt(i);
        }
        if (!may || !g_onMap || !shown(i, t) || (yes && !yes[i])) continue;
        const bool none = drawn || (!p.id && (g_out || p.failed));
        list[i] = none || (p.id && g_names < 0);
        any |= list[i], map |= none;
    }
    g_panel = any ? map ? 2 : 1 : 0;
    if (any && !clean && !photoBare() && !g_open && exists(me())) drawPanel(list, map, t);
}
void flip() {
    g_onMap = !g_onMap;
    if (g_onMap) afresh();
    else over();
    notify(g_onMap ? "Friends show on your map, with their names" : "Friends don't show on your map");
}
}  // namespace pins
