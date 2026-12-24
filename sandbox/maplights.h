// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Map Lights (Options > Sandbox, on unless turned off). Included by menu.h after keeplit.h, inside its namespace.
//
// A map of the Maps tab is drawn into the game's G-buffer (meshdraw.ini lighting = game), so the game's own lights light it too. Its HL2 lights come from
// the converter (maplights\lights.py): beside the map's .glb in the mesh folder, <same name>.lights.txt ("RYKERS LIGHTS 1"; one light a line:
// "point x y z r g b candela reach" or "spot x y z r g b candela reach dx dy dz inner outer"; x y z GTA metres from the glb's origin, so the light is
// at maps.txt's 'at' + x y z, as the map is drawn with heading 0). Read once per map. The nearest kCount to the camera are sorted again 4 times a second.
//
// lamps=1 (the default): they are lit by real lamps of the game's, as the Light tool's are (lights.h): a lamp model has its light in it, the game keeps that
// on by itself every frame (so no blink when our tick misses a frame: DLSS frame generation, a slow frame), and three commands set its colour, strength and
// reach. A pool of up to kCount lamps (at most kMostLamps) is made once per map, through makeThing (the room rule); each holds one of the nearest lights.
// 4 times a second a lamp whose light is no longer among the nearest gets another one and is moved there; the others stay where they are.
// A point light: the bulb socket (the Light tool's first bulb), its light at the point. A spot: a lamp of the Light tool's that shines one way (spotlamp=,
// the Work light unless another is picked), its light at the spot, turned so it shines where the spot points. With spotlamp=0, or when no such lamp could
// be made, a spot gets a bulb too, pushed along where it points as the drawn way does. No collision, frozen, a mission entity, and on no list: nothing saves it, sends it to friends, copies it, counts it, or lets Remove Everything, Z or a gun take it (mayTouch says no). They go when you
// leave the map, Map Lights or lamps= go off, sandbox ends, the add-on goes (Insert); a load takes them by itself.
// The lamp's own model must not be seen. In the game alpha 0 and "not visible" (hide=1, 2) put the light out too, so (way=, all of them live):
//   1 (the default) the body goes where nobody can see it (lamphide.h: inside a wall, over a ceiling..) and its light stays: a light's place is a vector of
//     its own in its lamp's record, twice: from the lamp's middle, and from the bone the light hangs on (the one the game uses; kRests). Each is only written
//     on the known build, in the lamp's own copy of the record, and if it holds what the model has there. Order: reach, vectors, then the move, which makes the
//     light's place and box anew. THE LIGHT IS NEVER LOST FOR IT: where that isn't so, not yet, or where the game says a second later that the light is
//     somewhere else (its box, lights.h), that lamp goes way 0: the bulb is seen and shines where the map has it.
//     Until its place is found (nearest first, on a big map minutes after you arrive) the body is behind the nearest wall or ceiling (guess(), a second or
//     two after you arrive), and before that 20 m under its light. The places are kept in Rykers\maplamps
//   2 body and light go to the nearest hidden place together (the map throws no shadow for the game's lamps; the face it is behind stays dark)
//   3 another lamp: a flat card of 1 cm, seen, at the light (GUESS: that the game makes it there, and that its tube can be made as short as a bulb)
//   4 the bulb shrunk to 2 % (GUESS: that the game draws it so)
//   0 the bulb is seen, as at first
// box=0 (the default): the light is made at its place with the bulb's own reach (3.5 m) and only then given the file's, as every light so far
// (box=1: the file's first. GUESS: rooms get brighter then, and lights reach through more walls).
// A body far from its light is asked to be drawn from as much farther away (GUESS: a lamp the game no longer draws has no light either).
// vodka=1 (not the default: that light has never run in the real game, and range= does nothing to it): our own Vodka lights the map itself when it says it can (LIGHTS_OK; LIVING-MAPS.md, protocol 1.1): the lamps go and one LIGHT item a
// tick goes out instead, and one more for each lamp that is out or has moved. When it can't any more the lamps are back in the same tick. No other drawer says it.
// lamps=0: the old way: each frame the nearest are drawn with DRAW_LIGHT_WITH_RANGE, which lasts one frame (so a missed tick is a blink). No spot light
// command of the game's is known by name in build 1.0.2.1, so a drawn spot is a point, moved along its direction (kSpotPush of its reach, at most 1.5 m).
// Only on a map, in sandbox proper (lock on, autosave off, no co-op in story): never in the story, so never in a mission. Nothing is saved, nothing is
// sent to friends. Rykers\maplights.txt: on=, count= (how many at once), strength= and range= (times the file's), lamps=, hide=, spotlamp=,
// way=, box=, vodka=; read every 3 s.
namespace maplights {
constexpr size_t kMost = 4096;     // lines read from one file
float kSpotPush = 0;  // maplights.txt "push=" (0..1; 0 = the bulb exactly at the HL2 lamp). 0 (in game: bulbs floated in front of the lamps)
// was: constexpr  // GUESS: a spot drawn as a point, this much of its reach along where it points (at most 1.5 m)
constexpr int kMostLamps = 64;     // lamps at once, whatever count= says
int kCount = 64;  // the most at once (the friends' default)
float kStrength = 1, kRange = 1;
float g_mapStrength = 1;  // mapents.h: what the player wrote for this map (.env.txt lights=)
int kWay = 1;
bool g_noCard = false;  // way 3 was asked for and the game wouldn't make the card: way 1, till another way is asked for
bool kBox = false, kVodka = false;  // one change at a time: the light as it was, only the bulbs go
int kLamps = 1, kHide = 0, kSpotLamp = 0;  // in game: hide=1 and 2 kill the light; spots as bulbs. // lamps=1 the game's lamps, 0 drawn; hide=1 alpha 0, 2 not visible, 0 seen; spotlamp=1..4 (kSpotNames), 0 a bulb
bool g_on = true, g_read = false;
ULONGLONG g_readAt = 0;
struct Light { Vector3 at, dir; float r, g, b, cd, reach, inner, outer; bool spot; int line = -1; Vector3 at0, dir0; bool moved = false; float turn[3][3] = {}; Vector3 shift; };  // line: which light line of the file, from 0 (mapents.h). at0, dir0: as the file has it; moved: turn, shift: from there to now
std::unordered_set<int> g_dark;  // lines the map itself has put out
void setLight(int line, bool on);
struct State {
    std::string map, mesh, file;  // the map these are of; "" none
    Vector3 at;
    std::vector<Light> all;
    std::vector<size_t> nearest;
    ULONGLONG sortAt = 0;
    int spots = 0, drawn = 0, lit = 0, left = 0, moves = 0;
    bool told = false;
    bool vodka = false;  // our Vodka lights this map, and there are no lamps
    ULONGLONG vodkaSince = 0;
} g;

void readOption() {
    g_read = true;
    FILE* f = file(L"Rykers\\maplights.txt", L"rb");
    if (!f) return;
    char buf[512] = {};
    const size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    if (const char* s = strstr(buf, "on=")) g_on = atoi(s + 3) != 0;
    if (const char* s = strstr(buf, "count=")) { const int v = atoi(s + 6); if (v >= 0 && v <= 256) kCount = v; }
    if (const char* s = strstr(buf, "strength=")) { const float v = float(atof(s + 9)); if (v >= 0 && v <= 100) kStrength = v; }
    if (const char* s = strstr(buf, "range=")) { const float v = float(atof(s + 6)); if (v >= .1f && v <= 10) kRange = v; }
    if (const char* s = strstr(buf, "push=")) { const float v = float(atof(s + 5)); if (v >= 0 && v <= 1) kSpotPush = v; }
    if (const char* s = strstr(buf, "lamps=")) kLamps = atoi(s + 6) != 0;
    if (const char* s = strstr(buf, "hide=")) { const int v = atoi(s + 5); if (v >= 0 && v <= 2) kHide = v; }
    if (const char* s = strstr(buf, "way=")) { const int v = atoi(s + 4); if (v >= 0 && v <= 4) kWay = v == 3 && g_noCard ? 1 : v; if (v != 3) g_noCard = false; }
    if (const char* s = strstr(buf, "box=")) kBox = atoi(s + 4) != 0;
    if (const char* s = strstr(buf, "vodka=")) kVodka = atoi(s + 6) != 0;
    if (const char* s = strstr(buf, "spotlamp=")) { const int v = atoi(s + 9); if (v >= 0 && v <= 4) kSpotLamp = v; }
}
bool line(const std::string& s, Light* l) {  // one light of the file; false: not one
    const bool spot = !s.compare(0, 5, "spot "), point = !s.compare(0, 6, "point ");
    if (!spot && !point) return false;
    float v[13];
    const int want = spot ? 13 : 8;
    const char* p = s.c_str() + (spot ? 5 : 6);
    for (int i = 0; i < want; ++i) {
        char* end = nullptr;
        v[i] = strtof(p, &end);
        if (end == p || !std::isfinite(v[i])) return false;
        p = end;
    }
    while (*p == ' ' || *p == '\r') ++p;
    if (*p) return false;
    for (int i = 0; i < 3; ++i)
        if (std::fabs(v[i]) > 5000 || v[3 + i] < 0 || v[3 + i] > 1) return false;
    if (v[6] <= 0 || v[6] > 1e5f || v[7] <= 0 || v[7] > 200) return false;
    *l = Light{vec(v[0], v[1], v[2]), vec(0, 0, 0), v[3], v[4], v[5], v[6], v[7], 0, 0, spot};
    if (spot) {
        const Vector3 d = vec(v[8], v[9], v[10]);
        if (size(d) < .5f) return false;
        l->dir = unit(d), l->inner = v[11], l->outer = v[12];
    }
    return true;
}
std::wstring pathFor(const maps::Map& m, bool byName) {  // the map's .glb, .glb -> .lights.txt; byName: <map>.lights.txt in the glb's folder (a newer glb finds it)
    const std::wstring p = maps::pathOf(m.mesh());
    return byName ? p.substr(0, p.find_last_of(L'\\') + 1) + hl2core::widen(m.name) + L".lights.txt" : p.substr(0, p.size() - 4) + L".lights.txt";
}
void load(const maps::Map& m, const std::string& mesh) {  // once per map: what the file holds
    g = State{};
    g.map = m.name, g.mesh = mesh, g.at = m.at;
    std::string text;
    for (const bool byName : {false, true})
        if (g.file = hl2core::narrow(pathFor(m, byName)), hl2core::readSmall(pathFor(m, byName), &text, 1 << 20)) break;
    if (text.empty()) return void(logf("maplights: %s: no lights file (%s, or %s.lights.txt beside it)", m.name.c_str(), hl2core::narrow(pathFor(m, false)).c_str(), m.name.c_str()));
    std::vector<std::string> lines = split(text, '\n');
    for (std::string& s : lines)
        if (!s.empty() && s.back() == '\r') s.pop_back();
    if (lines.empty() || lines[0] != "RYKERS LIGHTS 1") return void(logf("maplights: %s: %s isn't a lights file (its first line isn't RYKERS LIGHTS 1)", m.name.c_str(), g.file.c_str()));
    int nth = 0;
    for (size_t n = 1; n < lines.size(); ++n) {
        if (lines[n].empty() || lines[n][0] == '#') continue;
        Light l;
        const int no = nth++;
        if (g.all.size() >= kMost || !line(lines[n], &l)) { ++g.left; continue; }
        l.line = no, l.at0 = l.at, l.dir0 = l.dir;
        g.spots += l.spot;
        g.all.push_back(l);
    }
    logf("maplights: %s: %zu lights read (%d spots), %d lines left out, from %s", m.name.c_str(), g.all.size(), g.spots, g.left, g.file.c_str());
}
Vector3 where(const Light& l) {  // in the world: the map's place plus the file's; a spot a bit along where it points
    const Vector3 p = g.at + l.at;
    return l.spot ? p + l.dir * std::min(l.reach * kRange * kSpotPush, 1.5f) : p;
}
void setLight(int line, bool on) { if (on ? g_dark.erase(line) : g_dark.insert(line).second) g.sortAt = 0; }  // the map puts one of its lights on or out
void moveLight(int line, const float turn[3][3], const Vector3& shift) {  // the map moved what it hangs on: from the file's place, in the map's frame
    for (Light& l : g.all) {
        if (l.line != line) continue;
        const auto by = [&](const Vector3& a) { return vec(turn[0][0] * a.x + turn[0][1] * a.y + turn[0][2] * a.z, turn[1][0] * a.x + turn[1][1] * a.y + turn[1][2] * a.z, turn[2][0] * a.x + turn[2][1] * a.y + turn[2][2] * a.z); };
        const Vector3 at = by(l.at0) + shift;
        if (!finite(at)) return;
        memcpy(l.turn, turn, sizeof l.turn), l.shift = shift;
        l.at = at, l.dir = l.spot ? by(l.dir0) : l.dir0;
        l.moved = size(l.at - l.at0) > .001f || size(l.dir - l.dir0) > .001f;
        return;
    }
}
void allBack() { for (Light& l : g.all) l.at = l.at0, l.dir = l.dir0, l.moved = false; }
const char* notNow(bool on, bool loading) {  // why none are lit now; null: they are
    if (!g_on) return "turned off";
    if (!on || now().state != SANDBOX_ON || loading || counts::g_phase != counts::OFF || coop::isOn() || maps::g_guard) return "sandbox ends";
    if (!maps::g_here.on) return "off the map";
    return nullptr;
}

// ---- The game's lamps (lamps=1) ----
const char* const kSpotNames[] = {"bulb socket", "Work light", "Spotlight", "Narrow beam", "Stage light"};
const char* const kWays[] = {"the bulbs are seen", "each bulb out of sight, its light in place", "bulb and light out of sight together", "a 1 cm card at the light", "the bulb shrunk"};
const LampLook* spotLook() { return kSpotLamp >= 1 && kSpotLamp <= 4 ? &kLampLooks[8 + kSpotLamp] : nullptr; }  // kLampLooks 9..12: the Light tool's that shine one way
const LampLook kCard = {"a 1 cm card", vec(.0005f, .001f, .0331f), {}, 20, false};  // way 3
constexpr uint64_t kCardKey = 0xFE298E86D51474D6ull;
constexpr float kSmall = .02f;  // way 4
uint64_t keyFor(const LampLook* l) { return l == &kCard ? kCardKey : modelKey(l->model); }
struct MapLamp {
    Entity e;
    uint64_t key = 0;
    const LampLook* look = nullptr;
    bool spot = false;         // shines one way
    int light = -1, was = -1;  // which of g.all it lights; -1: none (dark)
    float sentI = -1, sentR = -1;
    uint32_t sentC = 1;
    int sentHide = -1;
    bool told = false, wide = false;
    ULONGLONG again = 0, check = 0;
    bool set = false;             // it stands where it should for its light; dark until then
    bool refused = false;         // way 1 can't be done with it: way 0, the bulb is seen
    bool shrunk = false, aimed = false;
    int drawnTo = 0, own60 = 0;   // how far away it is drawn, and how far its kind is
    bool early = false, guessed = false;  // its hidden place isn't found yet: it is where guess() says, or far under its light
    ULONGLONG waits = 0;          // since when the game hasn't made its light yet: the bulb is seen, lit, till it has
    bool late = false;            // and that takes long: asked less often
    Vector3 own, aim, lit, body;  // the light's place in the model, as the model has it and as written; where its light should be now; where it stands
    ULONGLONG look2 = 0, moved = 0, look3 = 0;
    int off = 0;                  // times in a row the game had its light elsewhere
};
struct Pool {
    std::vector<MapLamp> lamps;
    uint32_t no = 0;  // a job made for an older pool leaves what it made
    ULONGLONG busy = 0, again = 0, cutAt = 0;
    int needS = 0, needP = 0, made = 0, took = 0, checks = 0, spotLamp = -1, model = -1, aims = 0, refusals = 0, odd = 0, offs = 0, seenAt = 0;
    bool noSpot = false, told = false;
    ULONGLONG countAt = 0;  // the one line that says how many are lit, and how
    bool counted = false;
    std::array<int, 5> said{}, last{};
} g_pool;
bool ours(const MapLamp& l) { return exists(l.e) && keyOf(l.e) == l.key; }  // its number may be somebody else's by now
void hide(MapLamp& l) {
    if (kHide == 1) ENTITY::SET_ENTITY_ALPHA(l.e, 0, FALSE);
    else ENTITY::RESET_ENTITY_ALPHA(l.e);
    ENTITY::SET_ENTITY_VISIBLE(l.e, kHide == 2 ? FALSE : TRUE);
    l.sentHide = kHide;
}
enum { IN_PLACE, SEEN, TUCKED, DARK, SHORT };
std::string counted(const std::array<int, 5>& n) {
    char b[256], more[120] = "";
    if (n[TUCKED]) snprintf(more, sizeof more, ", %d out of sight together with their light (way=2)", n[TUCKED]);
    snprintf(b, sizeof b, "%d lit in place with the bulb out of sight, %d lit with the bulb seen, %d dark%s", n[IN_PLACE], n[SEEN], n[DARK] + n[SHORT], more);
    return b;
}
void lampsOff(const char* why, bool loading) {
    if (g_pool.lamps.empty() && !g_pool.busy) return;
    if (g_pool.counted && g_pool.last != g_pool.said) logf("maplights: %s: the lamps at the end: %s", g.map.c_str(), counted(g_pool.last).c_str());
    g_pool.countAt = 0, g_pool.counted = false, g_pool.said = g_pool.last = {};
    int n = 0;
    for (const MapLamp& l : g_pool.lamps)
        if (ours(l)) ++n, loading ? void() : void(removeIt(l.e, PROP));  // in a load the game takes them, and their numbers may be somebody else's
    if (n) logf("maplights: %d lamps off (%s)%s", n, why, loading ? ", the load takes them" : "");
    g_pool.lamps.clear();
    ++g_pool.no;  // what is still being made for them goes too
    g_pool.busy = g_pool.again = 0, g_pool.needS = g_pool.needP = g_pool.aims = g_pool.refusals = g_pool.odd = g_pool.offs = g_pool.seenAt = 0, g_pool.noSpot = g_pool.told = false;
}
void shrink(MapLamp& l) {  // way 4: what the thing's matrix is multiplied with, less 1 (its x and y at +0x5C, its z at +0x6C); only if there is nothing yet
    const Fixed f = fixedBy(l.e);
    if (!f.thing || !readable(f.thing + 0x5C, 0x14)) return;
    float* const xy = reinterpret_cast<float*>(f.thing + 0x5C), * const z = reinterpret_cast<float*>(f.thing + 0x6C);
    if (*xy != 0 || *z != 0) return;
    *xy = *z = kSmall - 1;
    l.shrunk = true;
}
void makeLamps(uint32_t no, std::vector<bool> spots) {  // worker fiber: the lamps that are short, one after the other
    for (const bool spot : spots) {
        const LampLook* look = spot ? spotLook() : kWay == 3 ? &kCard : &kBulbs[0];
        if (g_pool.no != no || !look) break;
        const uint64_t key = keyFor(look);
        Entity e;
        MakingFor what("map lamp");
        const char* why = !loadModel(key) ? "the model didn't load" : g_pool.no != no ? "" : !makeThing(key, g.at + vec(0, 0, -30), &e) || !exists(e) ? "the game wouldn't make it" : nullptr;
        vh::invoke<void>(0xD742B065B5269106ull, key);  // SET_MODEL_AS_NO_LONGER_NEEDED
        if (why) {
            if (*why && g_pool.no == no) {
                logf("maplights: no %s lamp (%s): %s", spot ? kSpotNames[kSpotLamp] : "bulb socket", look->model, why);
                if (look == &kCard) g_noCard = true, kWay = 1, logf("maplights: way=3 can't be done here: way=1");
                if (spot) g_pool.noSpot = true;  // spots get a bulb then
                else g_pool.again = GetTickCount64() + 10000;
            }
            break;
        }
        g_weMade[e.a] = {e, key, 0};  // ours.h: the mod's, though on no list
        if (g_pool.no != no) { removeIt(e, PROP); break; }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE);
        ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);  // nothing bumps into it, no aim finds it
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        MapLamp l;
        l.e = e, l.key = key, l.look = look, l.spot = spot;
        if (kWay == 4) shrink(l);
        hide(l);
        GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(e, 0);  // dark until it is given a light
        l.sentI = 0;
        g_pool.lamps.push_back(l);
        ++g_pool.made;
    }
    if (g_pool.no == no) g_pool.busy = 0;
}
void cut(size_t i) {
    if (ours(g_pool.lamps[i])) removeIt(g_pool.lamps[i].e, PROP);
    g_pool.lamps.erase(g_pool.lamps.begin() + long(i));
}
void balance(ULONGLONG t, int most) {  // as many lamps of each kind as the nearest lights need, never more than most
    Pool& p = g_pool;
    p.lamps.erase(std::remove_if(p.lamps.begin(), p.lamps.end(), [](const MapLamp& l) { return !ours(l); }), p.lamps.end());  // the game took it: another
    if (kSpotLamp != p.spotLamp) p.spotLamp = kSpotLamp, p.noSpot = false;
    const bool spotLamps = spotLook() && !p.noSpot;
    for (size_t i = p.lamps.size(); i-- > 0;)
        if (p.lamps[i].spot && (!spotLamps || p.lamps[i].look != spotLook())) cut(i);  // spotlamp= changed
    if (int(p.lamps.size()) > most) {  // count= went down: the dark ones first, then those whose light is no longer among the nearest
        std::vector<char> near_(g.all.size(), 0);
        for (const size_t i : g.nearest) near_[i] = 1;
        for (int pass = 0; pass < 3; ++pass)
            for (size_t i = p.lamps.size(); i-- > 0 && int(p.lamps.size()) > most;)
                if (pass == 2 || p.lamps[i].light < 0 || (pass == 1 && !near_[size_t(p.lamps[i].light)])) cut(i);
    }
    int nS = 0;
    for (const MapLamp& l : p.lamps) nS += l.spot;
    const int nP = int(p.lamps.size()) - nS;
    const bool shortS = nS < p.needS, shortP = nP < p.needP;
    if (!shortS && !shortP) return;
    if (int(p.lamps.size()) >= most) {  // all there, but of the wrong kind for here: one of the other kind goes (a dark one, or a bulb that lights a spot), one a second
        if (t < p.cutAt) return;
        p.cutAt = t + 1000;
        for (size_t i = p.lamps.size(); i-- > 0;) {
            const MapLamp& l = p.lamps[i];
            if (l.spot == shortP && (l.light < 0 || (shortS && !l.spot && g.all[size_t(l.light)].spot))) return cut(i);
        }
        return;
    }
    if (p.busy && t > p.busy) p.busy = 0, ++p.no;  // its job was thrown away (a load, Remove Everything clears the jobs)
    if (p.busy || t < p.again || g_builds.size() >= 8) return;
    std::vector<bool> spots;
    for (int i = nP; i < p.needP && int(p.lamps.size() + spots.size()) < most; ++i) spots.push_back(false);
    for (int i = nS; i < p.needS && int(p.lamps.size() + spots.size()) < most; ++i) spots.push_back(true);
    if (spots.empty()) return;
    p.busy = t + 30000;
    const uint32_t no = p.no;
    g_builds.push_back([no, spots] { makeLamps(no, spots); });
}
Axes turnFromTo(const Vector3& a, const Vector3& b) {  // the smallest turn that takes direction a to b (both of length 1)
    const Vector3 c = cross(a, b);
    const float s = size(c), d = dot(a, b);
    if (s > 1e-5f) return turned(kUpright, c * (std::atan2(s, d) / s));
    if (d > 0) return kUpright;
    return turned(kUpright, unit(cross(a, std::fabs(a.x) < .9f ? vec(1, 0, 0) : vec(0, 1, 0))) * 3.14159265f);  // right round
}
// ---- Where nobody sees them (lamphide.h), looked for once a map on a thread of its own ----
struct Hider {
    Worker job;
    std::atomic<bool> stop{false}, done{false};
    std::mutex lock;                 // the four below
    std::vector<lhide::Spot> spots;  // by g.all
    std::vector<mcore::V> guess;     // the same, for the time before
    std::vector<char> guessed;
    mcore::V eye;                    // the lights near it first
    std::string mesh;
    std::wstring kept;               // where they are written down: Rykers\maplamps\<mesh>.txt
    std::string about;               // its first line: another file of the map, or other lights: not these
    ~Hider() { stop = true; if (job.joinable()) job.join(); }
};
std::unique_ptr<Hider> g_hider;
std::vector<std::unique_ptr<Hider>> g_oldHiders;  // told to stop; they go when they have
void hiderOff() {
    if (g_hider) g_hider->stop = true, g_oldHiders.push_back(std::move(g_hider));
}
void hiderOn(const maps::Map& m, const std::string& mesh, const Vector3& eye) {
    g_hider = std::make_unique<Hider>();
    Hider* to = g_hider.get();
    to->mesh = mesh, to->spots.resize(g.all.size()), to->guess.resize(g.all.size()), to->guessed.resize(g.all.size()), to->eye = mcore::v3(eye.x, eye.y, eye.z);
    std::string flat = mesh;
    for (char& c : flat) if (strchr("\\/:*?\"<>|", c)) c = '_';
    to->kept = modsDir() + L"Rykers\\maplamps\\" + hl2core::widen(flat) + L".txt";
    WIN32_FILE_ATTRIBUTE_DATA d{};
    uint64_t sum = 14695981039346656037ull;
    for (const Light& l : g.all) for (const float v : {l.at0.x, l.at0.y, l.at0.z}) { uint32_t b; memcpy(&b, &v, 4); sum = (sum ^ b) * 1099511628211ull; }
    char first[160];
    GetFileAttributesExW(maps::pathOf(mesh).c_str(), GetFileExInfoStandard, &d);
    snprintf(first, sizeof first, "RYKERS LAMPS 1 %llu %llu %zu %016llx", uint64_t(d.nFileSizeHigh) << 32 | d.nFileSizeLow, uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime, g.all.size(), sum);
    to->about = first;
    std::vector<mcore::V> lights;
    for (const Light& l : g.all) lights.push_back(mcore::v3(l.at0.x, l.at0.y, l.at0.z));
    to->job = Worker([to, lights, name = m.name, floor = maps::floorPath(m), glb = maps::pathOf(mesh)] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        try {
        const ULONGLONG t0 = GetTickCount64();
        size_t had = 0;
        if (std::string text; hl2core::readSmall(to->kept, &text, 1 << 20)) {  // looked for on an earlier visit
            const std::vector<std::string> kept = split(text, '\n');
            std::lock_guard<std::mutex> hold(to->lock);
            if (!kept.empty() && kept[0] == to->about) for (const std::string& s : kept) {
                size_t i = 0;
                int kind = 0;
                lhide::Spot x;
                if (sscanf_s(s.c_str(), "%zu %d %f %f %f %f %f %f", &i, &kind, &x.at.x, &x.at.y, &x.at.z, &x.near_.x, &x.near_.y, &x.near_.z) != 8 || i >= lights.size() || kind < lhide::CLOSED || kind > lhide::NONE) continue;
                if (!(len(x.at - lights[i]) < 45) || !(len(x.near_ - lights[i]) < 45) || to->spots[i].kind != lhide::NOT_YET) continue;
                x.kind = lhide::Kind(kind), x.nearOk = true, to->spots[i] = x, ++had;
            }
        }
        if (had == lights.size()) return void((logf("maplights: %s: places for %zu lamps known from before", name.c_str(), had), to->done = true));
        lhide::Map map;
        map.stop = &to->stop;
        std::string bytes, told;
        hl2core::readSmall(floor, &bytes, size_t(64) << 20);
        FILE* f = nullptr;
        if (_wfopen_s(&f, glb.c_str(), L"rb")) f = nullptr;
        const char* why = lhide::begin(map, reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), f, lights, &told, false, [&] {
            std::vector<std::pair<float, size_t>> by;
            { std::lock_guard<std::mutex> hold(to->lock); for (size_t i = 0; i < lights.size(); ++i) if (to->spots[i].kind == lhide::NOT_YET) by.push_back({len(lights[i] - to->eye), i}); }
            std::sort(by.begin(), by.end());
            for (const auto& b : by) {
                if (to->stop) return;
                const mcore::V at = lhide::guess(map, lights[b.second]);
                std::lock_guard<std::mutex> hold(to->lock);
                to->guess[b.second] = at, to->guessed[b.second] = 1;
            }
            logf("maplights: %s: a first place behind a wall for %zu lamps (%.1f s)", name.c_str(), by.size(), double(GetTickCount64() - t0) / 1000);
        });
        if (f) fclose(f);
        std::string().swap(bytes);
        const ULONGLONG t1 = GetTickCount64();
        int n[4] = {};
        for (size_t k = why ? 0 : had; k < lights.size() && !to->stop; ++k) {
            size_t i = lights.size();
            if (why) i = k;
            else {
                std::lock_guard<std::mutex> hold(to->lock);
                float best = 1e30f;
                for (size_t j = 0; j < lights.size(); ++j) if (const float d = len(lights[j] - to->eye); to->spots[j].kind == lhide::NOT_YET && d < best) best = d, i = j;
            }
            if (i >= lights.size()) break;
            lhide::Spot s;
            if (why) s.kind = lhide::NONE, s.at = s.near_ = lights[i] - mcore::v3(0, 0, 20);  // nothing to look in: far under it
            else s = lhide::find(map, lights[i]);
            if (to->stop) break;
            ++n[s.kind];
            std::lock_guard<std::mutex> hold(to->lock);
            to->spots[i] = s;
        }
        if (!why && n[1] + n[2] + n[3]) {  // the ones found so far, also when you leave
            CreateDirectoryW((modsDir() + L"Rykers\\maplamps").c_str(), nullptr);
            FILE* out = nullptr;
            if (!_wfopen_s(&out, to->kept.c_str(), L"wb") && out) {
                fprintf(out, "%s\n", to->about.c_str());
                std::lock_guard<std::mutex> hold(to->lock);
                for (size_t i = 0; i < to->spots.size(); ++i) if (const lhide::Spot& s = to->spots[i]; s.kind != lhide::NOT_YET) fprintf(out, "%zu %d %.3f %.3f %.3f %.3f %.3f %.3f\n", i, int(s.kind), s.at.x, s.at.y, s.at.z, s.near_.x, s.near_.y, s.near_.z);
                fclose(out);
            }
        }
        if (!to->stop) logf("maplights: %s: places for %zu lamps where nobody sees them: %d inside walls and the like, %d out of sight, %d seen from somewhere (%.1f s to read, %.1f s to look)%s%s%s%s", name.c_str(), lights.size(), n[lhide::CLOSED], n[lhide::UNSEEN], n[lhide::NONE], double(t1 - t0) / 1000, double(GetTickCount64() - t1) / 1000, told.empty() ? "" : "; ", told.c_str(), why ? "; " : "", why ? why : "");
        } catch (const std::exception& e) {  // no memory for a very big map: the bodies stay far under their lights, the game goes on
            logf("maplights: %s: the search for places ended (%s)", name.c_str(), e.what());
        }
        to->done = true;
    });
}
bool hidden(int light, lhide::Spot* s) {  // found yet?
    if (!g_hider) return false;
    std::lock_guard<std::mutex> hold(g_hider->lock);
    return size_t(light) < g_hider->spots.size() && (*s = g_hider->spots[size_t(light)]).kind != lhide::NOT_YET;
}

bool guessed(int light, mcore::V* at) {
    if (!g_hider) return false;
    std::lock_guard<std::mutex> hold(g_hider->lock);
    return size_t(light) < g_hider->guessed.size() && g_hider->guessed[size_t(light)] && (*at = g_hider->guess[size_t(light)], true);
}

// ---- A lamp's light somewhere else than in its lamp (way 1) ----
// 0x4FCF820 of build 1.0.2.1 works out a light's place: its lamp's matrix x record +0x10, or, if the record names a bone (+0x110), that bone's x record +0x00.
// The bones that have a lamp's light on them, by the models' own skeletons: where each is in its model. Not one of them is turned, nor what it hangs on, so
// from the bone the place is the one from the middle, less this. The real game: the socket's light is on 42A53815, 0 -.0001 -.0750 from it and
// 0 -.0001 -.1265 from the middle. On any other bone nothing is written.
struct Rest { const LampLook* look; uint32_t bone; Vector3 at; };
const Rest kRests[] = {
    {&kBulbs[0], 0x42A53815, vec(0, 0, -.0515f)},
    {&kLampLooks[9], 0x42A53815, vec(0, -.0887f, .8071f)}, {&kLampLooks[9], 0xD9F8C9BF, vec(0, -.1111f, .8071f)},
    {&kLampLooks[10], 0xF7E46EE6, vec(.0015f, 0, .3218f)}, {&kLampLooks[10], 0xFDA85F14, vec(.0002f, -.1301f, .4720f)},
    {&kLampLooks[11], 0x84533F51, vec(0, .0275f, .2030f)}, {&kLampLooks[11], 0xD9F8C9BF, vec(0, -.0530f, .2403f)},
    {&kLampLooks[12], 0x84533F51, vec(0, -.0005f, -.2164f)}, {&kLampLooks[12], 0xD9F8C9BF, vec(0, -.1136f, -.2645f)}};
enum Aimed { A_WAIT, A_NO, A_YES };
bool isAt(const float* v, const Vector3& a, float by) { return std::fabs(v[0] - a.x) < by && std::fabs(v[1] - a.y) < by && std::fabs(v[2] - a.z) < by; }
Aimed aim(MapLamp& l, const Vector3& to, bool write = true) {  // to: from the lamp's middle, in its own axes. write false: does it still hold what we wrote?
    const LampRead r = readLamp(l.e);
    if (r.lights <= 0 || !r.record) return A_WAIT;  // the game hasn't made its light yet, or it is still shared with others of its kind; or another build
    float* const bone = reinterpret_cast<float*>(r.record), * const model = reinterpret_cast<float*>(r.record + 0x10);
    const uint32_t which = *reinterpret_cast<uint32_t*>(r.record + 0x110);
    const Rest* const rest = which ? std::find_if(std::begin(kRests), std::end(kRests), [&](const Rest& x) { return x.look == l.look && x.bone == which; }) : nullptr;
    const bool knows = rest != std::end(kRests);
    const Vector3 off = rest && knows ? rest->at : vec(0, 0, 0), own = l.aimed ? l.own : vec(model[0], model[1], model[2]);
    const bool ok = r.lights == 1 && knows && (isAt(model, l.look->at, .01f) || (l.aimed && isAt(model, l.aim, .003f))) && (!which || isAt(bone, own - off, .003f) || (l.aimed && isAt(bone, l.aim - off, .003f)));
    if (!write) return ok && isAt(model, l.aim, .003f) && (!which || isAt(bone, l.aim - off, .003f)) ? A_YES : A_NO;
    if (ok ? g_pool.aims++ < 3 : !l.refused && g_pool.odd++ < 6)
        logf("maplights: a lamp's light: %d in it, bone %u%s, from the bone %.4f %.4f %.4f, from the lamp %.4f %.4f %.4f: %s %.2f %.2f %.2f", r.lights, which, knows ? "" : " (not one we know)", bone[0], bone[1], bone[2], model[0], model[1], model[2], ok ? "offset taken" : "not what the model has, left alone; wanted", to.x, to.y, to.z);
    if (!ok) return A_NO;
    l.own = own;
    model[0] = to.x, model[1] = to.y, model[2] = to.z;
    if (which) bone[0] = to.x - off.x, bone[1] = to.y - off.y, bone[2] = to.z - off.z;
    l.aim = to, l.aimed = true;
    return A_YES;
}
constexpr float kTube = .05f;
void tube(const MapLamp& l) {  // way 3: its light is a tube of 1.8 m, here as short as a bulb; only if that is what stands there
    const LampRead r = readLamp(l.e);  // the known build only, and only once the record is this lamp's own: the game copies what +0x50 points at with it (0x666AE0)
    if (r.lights != 1 || !r.record || *reinterpret_cast<uint8_t*>(r.record + 0x11D) != 4) return;
    float* const v = *reinterpret_cast<float**>(r.record + 0x50);  // a tube's own part: its length first (0x55BFCC0)
    if (!readable(uint64_t(v), 8)) return;
    if (!v || v[0] == kTube) return;
    const bool ok = std::fabs(v[0] - 1.8f) < .001f;
    static int lines = 0;
    if (lines++ < 3) logf("maplights: the card's tube: %.3f m: %s", v[0], ok ? "made short" : "not its length, left alone");
    if (ok) v[0] = kTube;
}
constexpr float kOwnReach = 3.5f;  // the bulb socket's
constexpr int kDrawnTo = 60;       // and how far away the game draws it, metres
void drawnFrom(MapLamp& l, float off) {  // its body so far from its light: the light is to be there as far away as without that
    if (!l.own60) l.own60 = l.look == &kBulbs[0] ? kDrawnTo : ENTITY::GET_ENTITY_LOD_DIST(l.e);
    if (l.own60 <= 0) return;
    const int to = off < 2 ? l.own60 : l.own60 + int(std::ceil(off));
    if (to == (l.drawnTo ? l.drawnTo : l.own60)) return;
    static int lines = 0;
    const int was = lines < 3 ? ENTITY::GET_ENTITY_LOD_DIST(l.e) : 0;
    ENTITY::SET_ENTITY_LOD_DIST(l.e, to), l.drawnTo = to;
    if (lines < 3) ++lines, logf("maplights: a lamp %.1f m from its light: drawn up to %d m, asked %d, now %d", off, was, to, ENTITY::GET_ENTITY_LOD_DIST(l.e));
}
void reachOf(MapLamp& l, float reach) { vh::invoke<void>(kLightReach, l.e, reach), l.sentR = reach; }
int wayOf(const MapLamp& l) {
    const int way = kWay == 3 && l.look != &kCard ? 1 : kWay;
    return way == 1 && l.refused ? 0 : way;
}
void place(MapLamp& l, ULONGLONG t) {  // moved to its light: that light where the file has it, shining where it points. Not yet: l.set stays false
    if (l.light < 0) return;  // dark: it stays where it is
    const Light& x = g.all[size_t(l.light)];
    const Axes ax = l.spot ? turnFromTo(unit(l.look->to), x.dir) : kUpright;
    const Vector3 at = l.spot ? g.at + x.at : where(x);  // a spot on a bulb: a bit along where it points, as drawn
    const int way = wayOf(l);
    const float reach = x.reach * kRange;
    const Vector3 own = l.aimed ? l.own : l.look->at, home = at - ax.out(own);
    Vector3 body = home, to = own;
    if (way == 1 || way == 2) {
        lhide::Spot s;
        l.early = !hidden(l.light, &s);
        l.guessed = way == 1 && l.early && guessed(l.light, &s.at);
        if (l.early && !l.guessed) s.at = mcore::v3(x.at0.x, x.at0.y, x.at0.z - 20);  // the light is on at once
        const mcore::V& h = way == 1 ? s.at : s.near_;
        if (way == 1 || !l.early) body = g.at + vec(h.x, h.y, h.z);  // way 2, not found yet: the bulb is seen till then
        if (way == 2) body = l.early ? body : body + (x.at - x.at0);  // with what it hangs on
        else {
            if (size(at - body) > 45) body = at - vec(0, 0, 20);  // carried far off by a lift or a train: the game stops drawing a socket at 60 m
            to = ax.in(at - body);
        }
    } else l.early = l.guessed = false;  // nothing it waits for: else it would be placed anew each tick
    if (way == 4 && l.shrunk) body = at - ax.out(l.look->at) * kSmall;
    const bool carried = l.set && size(at - l.lit) > .004f;  // by a door or a train, each frame: its reach isn't touched
    if (!carried && (kBox || l.look == &kBulbs[0])) reachOf(l, kBox ? reach : kOwnReach);
    if (way == 1 || l.aimed) {
        const Aimed a = aim(l, to);
        if (a == A_NO && way == 1) {
            l.refused = true, l.waits = 0;
            if (g_pool.refusals++ < 6) logf("maplights: a lamp can't have its light elsewhere (see above): its bulb is seen, its light stays where the map has it");
            return place(l, t);
        }
        if (a == A_WAIT) {
            if (!l.waits) l.waits = t;
            if (way == 1) body = home;  // the bulb is seen till the game has made its light: never dark for it
        } else l.waits = 0, l.late = false;
        if (a == A_NO || (a == A_YES && size(to - l.own) < .001f)) l.aimed = false;  // as it came; or not ours any more
    }
    if (size(body - l.body) < .0015f) body = body + vec(0, 0, l.body.z > body.z ? -.001f : .001f);  // the light's place is only made anew when its lamp moves
    put(l.e, body, ax);
    drawnFrom(l, size(at - body));
    if (!kBox) reachOf(l, reach);
    l.body = body, l.lit = at, l.set = true, l.look2 = t + (l.waits ? 100 : 250), l.moved = t, l.off = 0;
    ++g.moves;
}
void settle(MapLamp& l, ULONGLONG t) {  // each tick: the ones that wait for their place, those whose light is carried along, and those the game made afresh
    if (l.light < 0) return;
    const Light& x = g.all[size_t(l.light)];
    if (l.set && size((l.spot ? g.at + x.at : where(x)) - l.lit) > .004f) return place(l, t);
    if (l.set && l.waits) {
        if (t < l.look2) return;
        if (!l.late && t - l.waits > 6000) { l.late = true; if (g_pool.refusals++ < 6) logf("maplights: a lamp can't have its light elsewhere yet (the game made no light of its own for it): its bulb is seen till it has"); }
        l.look2 = t + (l.late ? 1000 : 100);
        if (const LampRead r = readLamp(l.e); r.lights > 0 && r.record) place(l, t);
        return;
    }
    if (l.set && l.aimed && t >= l.look2) {
        l.look2 = t + 250;
        if (aim(l, l.aim, false) != A_YES) place(l, t);
    }
    if (l.set && l.aimed && !l.refused && t - l.moved > 1000 && t >= l.look3) {  // is it there, as the game sees it?
        l.look3 = t + 500;
        const LampRead r = readLamp(l.e);
        const bool off = r.placed && size(r.at - l.lit) > .25f;
        if (r.placed && !l.off && g_pool.seenAt < 3 && ++g_pool.seenAt) logf("maplights: a light %.1f m from its bulb: the game has it %.2f m from where the map has it", size(l.lit - l.body), size(r.at - l.lit));
        l.off = off ? l.off + 1 : 0;
        if (l.off >= 3) {
            l.refused = true;
            if (g_pool.offs++ < 3) logf("maplights: the game has a lamp's light %.2f m from where the map has it (%.2f %.2f %.2f): its bulb goes back to its light", size(r.at - l.lit), r.at.x - l.lit.x, r.at.y - l.lit.y, r.at.z - l.lit.z);
            return place(l, t);
        }
    }
    mcore::V at;
    if (lhide::Spot s; !l.set || (l.early && (hidden(l.light, &s) || (!l.guessed && wayOf(l) == 1 && guessed(l.light, &at))))) place(l, t);
}
void assign() {  // the nearest lights to the lamps: a lamp that keeps its light stays where it is
    Pool& p = g_pool;
    const size_t n = g.all.size();
    std::vector<char> want(n, 0), held(n, 0);
    for (const size_t i : g.nearest) want[i] = 1;
    const bool spotLamps = spotLook() && !p.noSpot;
    p.needS = 0;
    for (const size_t i : g.nearest) p.needS += g.all[i].spot && spotLamps;
    p.needP = int(g.nearest.size()) - p.needS;
    for (MapLamp& l : p.lamps) {
        l.was = l.light;
        const Light* x = l.light >= 0 && size_t(l.light) < n ? &g.all[size_t(l.light)] : nullptr;
        const bool keeps = x && want[size_t(l.light)] && !held[size_t(l.light)] && (l.spot ? x->spot : !x->spot || !spotLamps);  // a spot on a bulb is asked again below
        if (keeps) held[size_t(l.light)] = 1;
        else l.light = -1;
    }
    auto give = [&](size_t i, bool spot) {  // to a free lamp of that kind: the one that had it a moment ago first
        MapLamp* to = nullptr;
        for (MapLamp& l : p.lamps)
            if (l.light < 0 && l.spot == spot && (!to || l.was == int(i))) {
                to = &l;
                if (l.was == int(i)) break;
            }
        if (to) to->light = int(i), held[i] = 1;
    };
    for (const size_t i : g.nearest) if (!held[i] && (!g.all[i].spot || !spotLamps)) give(i, false);  // the points on bulbs
    for (const size_t i : g.nearest) if (!held[i] && g.all[i].spot) give(i, true);                    // the spots on lamps that shine one way
    for (const size_t i : g.nearest) if (!held[i] && g.all[i].spot) give(i, false);                   // and on a bulb if there are too few of those
    static float placedPush = -1, placedRange = -1;  // push=, range=, way= or box= changed: every lamp goes to its new place
    static int placedWay = -1;
    const int way = kWay * 2 + kBox;
    const bool again = placedPush != kSpotPush || placedRange != kRange || placedWay != way;
    placedPush = kSpotPush, placedRange = kRange, placedWay = way;
    for (MapLamp& l : p.lamps)
        if (again || l.light != l.was) l.set = false, l.refused = l.refused && !again;  // settle() puts it there
}
void shine(MapLamp& l, ULONGLONG t) {  // its colour, strength and reach, sent when they change and now and then anew (the game may have made it afresh)
    const Light* x = l.light >= 0 && l.set ? &g.all[size_t(l.light)] : nullptr;
    const bool all = t >= l.again;
    if (all) l.again = t + 2000;
    if (all || l.sentHide != kHide) hide(l);
    if (all && l.wide) seenFar(readLamp(l.e), l.look->fade);  // the game made its light afresh: it would be out 30 m away again
    if (l.look == &kCard && (all || !l.told)) tube(l);  // the game makes its light a moment after the card
    const float strong = x ? x->cd * (kStrength * g_mapStrength) : 0;
    if (x) {
        const int r = int(x->r * 255 + .5f), gr = int(x->g * 255 + .5f), b = int(x->b * 255 + .5f);
        const uint32_t c = uint32_t(r) << 16 | uint32_t(gr) << 8 | uint32_t(b);
        const float reach = x->reach * kRange;
        if (all || c != l.sentC) GRAPHICS::_SET_LIGHTS_COLOR_FOR_ENTITY(l.e, r, gr, b);
        if (all || reach != l.sentR) vh::invoke<void>(kLightReach, l.e, reach);
        l.sentC = c, l.sentR = reach;
        ++g.lit;
    }
    if (all || strong != l.sentI) GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(l.e, strong);
    l.sentI = strong;
}
bool vodkaLights(ULONGLONG t) {  // our Vodka lights the map: true, and this tick's items are out. Never with the lamps: one of the two
    static ULONGLONG notBefore = 0;
    static int falls = 0;
    const vdb::Bridge* b = meshdraw::g.b;
    vdb::Item it;
    const bool can = kVodka && kLamps && b && vdb::lightsOk(b->header.vodka_flags, b->header.minor) && maps::item(g.mesh, g.at, &it);
    if (!can) {
        if (g.vodka) {
            if (kVodka && kLamps) ++falls, notBefore = t + std::min(5000ull << std::min(falls, 6), 120000ull);  // one that comes and goes would make the lamps blink
            logf("maplights: %s: Vodka doesn't light it any more: the game's lamps again", g.map.c_str());
        }
        g.vodka = false, g.vodkaSince = 0;
        return false;
    }
    if (!g.vodkaSince) g.vodkaSince = t;
    if (!g.vodka && (t < notBefore || t - g.vodkaSince < 1000)) return false;
    if (!g.vodka) g.vodka = true, lampsOff("our Vodka lights the map itself", false), logf("maplights: %s: our Vodka lights it itself (%zu lights in the file, vodka=0 in maplights.txt: the game's lamps)", g.map.c_str(), g.all.size());
    const float strong = kStrength * g_mapStrength;
    size_t dark = 0;
    for (const Light& l : g.all) dark += g_dark.count(l.line);
    if (strong <= 0 || dark >= g.all.size()) return true;  // all out: it would take that for a fault
    it.flags = vdb::LIGHT, memcpy(&it.key, &strong, 4);
    meshdraw::add(it);
    int n = 0;
    for (size_t i = 0; i < g.all.size() && i < 4095 && n < 1000; ++i) {  // Vodka counts the good lines, from 1, as g.all has them
        const Light& l = g.all[i];
        const bool out = g_dark.count(l.line) != 0;
        if (!out && !l.moved) continue;
        vdb::Item o = it;
        o.flags = vdb::LIGHT | uint32_t(i + 1) << 16 | (out ? vdb::HIDDEN : 0u);
        if (l.moved) {
            for (int a = 0; a < 3; ++a) for (int k = 0; k < 3; ++k) o.m[a][k] = l.turn[k][a];
            o.m[3][0] += l.shift.x, o.m[3][1] += l.shift.y, o.m[3][2] += l.shift.z;
        }
        meshdraw::add(o), ++n;
    }
    return true;
}
void checkLamp(MapLamp& l, ULONGLONG t) {  // did it take? Read from the game (build 1.0.2.1): and then the game puts it out no nearer than 150 m (seenFar, lights.h)
    if (l.light < 0 || !l.set || l.told || t < l.check) return;
    l.check = t + 1000;
    const LampRead r = readLamp(l.e);
    if (r.lights <= 0 || std::fabs(r.strong - l.sentI) > 1 + l.sentI * .02f) return;
    l.told = true, l.wide = seenFar(r, l.look->fade);
    ++g_pool.took;
    if (g_pool.checks++ < 3) logf("maplights: a %s: %d light%s in it, strength %.0f (wanted %.0f), reach %.1f, %s", l.spot ? kSpotNames[kSpotLamp] : kSpotNames[0], r.lights, r.lights == 1 ? "" : "s", r.strong, l.sentI, r.reach, l.wide ? "seen from far" : "fades as the game's do");
}
void count(ULONGLONG t, int want) {  // one line a map: how many are lit, and how; one more at the end if that has changed (lampsOff)
    Pool& p = g_pool;
    if (!p.countAt) p.countAt = t + 8000;
    if (t < p.countAt || (!p.told && !p.counted && t < p.countAt + 12000)) return;
    p.countAt = t + 5000;
    std::array<int, 5> n{};
    n[SHORT] = std::max(0, want - int(p.lamps.size()));  // lights that should have one
    for (const MapLamp& l : p.lamps) {
        if (l.light < 0) continue;
        const LampRead r = readLamp(l.e);
        const bool dark = !l.set || !r.lights || (r.lights > 0 && std::fabs(r.strong - l.sentI) > 1 + l.sentI * .02f) || l.off;
        ++n[dark ? DARK : wayOf(l) == 2 ? TUCKED : l.aimed ? IN_PLACE : SEEN];
    }
    p.last = n;
    if (p.counted) return;
    p.counted = true, p.said = n;
    logf("maplights: %s: %d lamps for its %zu lights: %s", g.map.c_str(), int(p.lamps.size()), g.all.size(), counted(n).c_str());
}
void tick(bool on, bool loading, ULONGLONG t) {  // every frame, in the story too
    if (!g_read || t - g_readAt > 3000) g_readAt = t, readOption();
    g.drawn = g.lit = 0;
    const char* why = notNow(on, loading);
    if (why || !kLamps || !kCount) lampsOff(why ? why : !kLamps ? "lamps=0" : "count=0", loading);
    if (!maps::g_here.on && !g.map.empty()) g = State{}, hiderOff();  // off the map: read again when you're on one
    g_oldHiders.erase(std::remove_if(g_oldHiders.begin(), g_oldHiders.end(), [](const std::unique_ptr<Hider>& h) { return h->done.load(); }), g_oldHiders.end());
    if (why) return;
    if (g.map != maps::g_here.map.name || g.mesh != maps::g_here.mesh) lampsOff("another map", loading), hiderOff(), load(maps::g_here.map, maps::g_here.mesh);
    if (g.all.empty() || !kCount) return;
    if (vodkaLights(t)) return;
    size_t dark = 0;
    if (!g_dark.empty()) for (const Light& l : g.all) dark += g_dark.count(l.line);
    const size_t want = std::min(g.all.size() - dark, size_t(kLamps ? std::min(kCount, kMostLamps) : kCount));
    Vector3 c, r;
    keeplit::eye(&c, &r);
    if (kLamps && kWay >= 1 && kWay <= 3) {
        const Vector3 e = c - g.at;
        if (!g_hider) hiderOn(maps::g_here.map, g.mesh, e);
        else if (!g_hider->done) { std::lock_guard<std::mutex> hold(g_hider->lock); g_hider->eye = mcore::v3(e.x, e.y, e.z); }
    }
    const int model = kWay == 3 ? 1 : kWay == 4 ? 2 : 0;
    if (model != g_pool.model) lampsOff("way= wants other lamps", loading), g_pool.model = model;
    bool fresh = false;
    if (t >= g.sortAt || g.nearest.size() != want) {  // the nearest, a few times a second
        g.sortAt = t + 250, fresh = true;
        std::vector<std::pair<float, size_t>> by;
        by.reserve(g.all.size());
        for (size_t i = 0; i < g.all.size(); ++i) if (g_dark.empty() || !g_dark.count(g.all[i].line)) by.push_back({size(where(g.all[i]) - c), i});
        std::partial_sort(by.begin(), by.begin() + long(want), by.end());
        g.nearest.clear();
        for (size_t i = 0; i < want; ++i) g.nearest.push_back(by[i].second);
    }
    if (kLamps) {
        balance(t, int(want));
        if (fresh) assign();
        for (MapLamp& l : g_pool.lamps) settle(l, t), shine(l, t), checkLamp(l, t);
        count(t, int(want));
        if (!g_pool.told && g.lit == int(want) && int(g_pool.lamps.size()) == int(want)) {
            int s = 0;
            for (const MapLamp& l : g_pool.lamps) s += l.spot;
            g_pool.told = true;
            logf("maplights: %s: %d lamps of the game's light the nearest %d (%d %s for spots, %d bulb sockets), way=%d (%s), hide=%d (%s)", g.map.c_str(), int(want), int(want), s, kSpotNames[kSpotLamp], int(want) - s, kWay, kWays[kWay], kHide, kHide == 1 ? "alpha 0" : kHide == 2 ? "not visible" : "seen");
        }
        return;
    }
    for (const size_t i : g.nearest) {
        const Light& l = g.all[i];
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(where(l), int(l.r * 255 + .5f), int(l.g * 255 + .5f), int(l.b * 255 + .5f), l.reach * kRange, l.cd * (kStrength * g_mapStrength));
        ++g.drawn;
    }
    if (!g.told) g.told = true, logf("maplights: %s: lamps=0: %d drawn each frame (the nearest %d; spots drawn as points)", g.map.c_str(), g.drawn, kCount);
}
}  // namespace maplights
bool mapLightsOn() {
    if (!maplights::g_read) maplights::readOption();
    return maplights::g_on;
}
void setMapLights(bool on) {
    maplights::g_on = on, maplights::g_read = true;
    if (FILE* f = file(L"Rykers\\maplights.txt", L"wb")) {
        fprintf(f, "on=%d\ncount=%d\nstrength=%.2f\nrange=%.2f\npush=%.2f\nlamps=%d\nhide=%d\nspotlamp=%d\nway=%d\nbox=%d\nvodka=%d\n", on, maplights::kCount, maplights::kStrength, maplights::kRange, maplights::kSpotPush, maplights::kLamps, maplights::kHide, maplights::kSpotLamp, maplights::kWay, maplights::kBox, maplights::kVodka);
        fclose(f);
    }
}
bool mapLamp(const Entity& e) {  // guns.h mayTouch: never to be touched
    for (const maplights::MapLamp& l : maplights::g_pool.lamps)
        if (l.e == e) return true;
    return false;
}
void mapLightsGone() { maplights::hiderOff(), maplights::g_oldHiders.clear(); }  // Insert: no thread of ours stays
void mapLightsOff(const char* why) { maplights::lampsOff(why, DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE); }
