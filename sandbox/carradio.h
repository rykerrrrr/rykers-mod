// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Our stations on the radio of any car, for everybody in it and near it. Included by tv.h, inside menu.h's namespace.
//
// The station belongs to the car: it goes along in describe() (things.h), and a click in a friend's car goes to that friend's game (S_PRESS, kRadio).
// No way is known to turn the game's own radio off, so whoever wants only ours turns that off with the game's own key.
// Ryker's Station (mystation.h) is the files of whoever the car belongs to: with the station goes one byte that says which files (describe()'s a[9]),
// and a game that has other files, or none, stays quiet for that car and says so. Where a car and its radio go together: station | files << 8.
// For races: setStation(car, stations::rykersStation()) on your own car; stations::raceOn(true) while one runs, false after.
// Only Ryker's Station is on the dial unless the player has "Rykers Mod Radio And TV" on: the game's own radio is in every car already.
// With the car's own radio on, Ryker's Station plays the game's songs through it instead (gamesongs.h), and ours stays quiet for that car.
bool theirs(const Entity& e);
#include "gamesongs.h"
std::unordered_map<uint64_t, std::pair<Entity, int>> g_carRadio;
int stationOf(const Entity& car) {
    const auto i = g_carRadio.find(car.a);
    return i == g_carRadio.end() ? 0 : i->second.second;
}
void setStation(const Entity& car, int n) {
    n = std::max(0, std::min(n, int(stations::kStations)));
    if (n) g_carRadio[car.a] = {car, n};
    else g_carRadio.erase(car.a);
}
int filesOf(int station) { return station == stations::RYKER ? stations::own::setByte() : 0; }  // goes along with a radio of yours: which files
int filesOf(int station, const Entity& car) {  // or which of the game's songs: only the car you sit in plays those
    const bool game = station == stations::RYKER && gamesongs::g_playing >= 0 && PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) && Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) == car;
    return game ? stations::own::kGameSong + gamesongs::g_playing : filesOf(station);
}
// What your car on this station plays right now. Without files Ryker's Station is Howl FM until the game's songs are proven, or you chose them
// yourself: never a quiet car. The car keeps its station, as the files may only not be listed yet.
bool playsHere(int station) { return station == stations::RYKER || ours() || stations::own::g_race; }
int playsAs(int station) {
    const bool has = stations::own::g_id || stations::own::g_proven || (stations::own::g_game && gamesongs::g_chosen);
    const int is = station == stations::RYKER && !has ? int(stations::HOWL) : station;
    return playsHere(is) ? is : 0;  // one of ours while those are off
}
int nextCar(int on) { return ours() ? stations::next(on) : on || !stations::mine() ? 0 : int(stations::RYKER); }  // the dial of a car
void copyRadios(std::vector<std::pair<Entity, int>>* v);  // things.h: friends' cars
void carsHeard(stations::Source* want, int* heard) {  // the one you sit in first, then those near
    static const std::wstring folder = modsDir() + L"Rykers\\Ryker's Station\\";
    stations::own::begin(folder);
    for (auto i = g_carRadio.begin(); i != g_carRadio.end();) i = exists(i->second.first) && !ENTITY::IS_ENTITY_DEAD(i->second.first) ? std::next(i) : g_carRadio.erase(i);
    std::vector<std::pair<Entity, int>> cars;
    for (const auto& c : g_carRadio) {
        const int is = playsAs(c.second.second);
        cars.push_back({c.second.first, is | filesOf(is, c.second.first) << 8});
    }
    copyRadios(&cars);
    const Entity in = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity{};
    bool game = false, such = false;  // you sit in a car on Ryker's Station; and the game's own radio plays it
    const ULONGLONG t = GetTickCount64();
    for (const auto& c : cars)
        if (in.valid() && c.first == in && (c.second & 255) == stations::RYKER) {
            const int files = c.second >> 8;
            such = true, game = gamesongs::tick(gamesongs::g_chosen, theirs(in) && files >= stations::own::kGameSong ? files - stations::own::kGameSong : -1, t);
        }
    if (!such) gamesongs::idle(t);
    if (cars.empty()) return;
    std::vector<std::pair<float, std::pair<Entity, int>>> by;
    for (const auto& c : cars) by.push_back({c.first == in ? -1 : size(ENTITY::GET_ENTITY_COORDS(c.first, FALSE) - g_view.eye), c});
    std::sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& c : by) {
        if (*heard >= stations::kSources || c.first > 25) return;
        const int what = stations::heard(c.second.second & 255, c.second.second >> 8);
        if (!what || (c.first < 0 && game) || !playsHere(c.second.second & 255)) continue;  // a friend's own station; or the car's own radio plays
        if (c.first < 0) { want[(*heard)++] = {what, .5f, .5f, 0}; continue; }
        const float g = .42f / (1 + c.first * .22f) * within((25 - c.first) / 8, 0, 1), side = dot(unit(ENTITY::GET_ENTITY_COORDS(c.second.first, FALSE) - g_view.eye), g_view.right) * within(c.first / 3, 0, 1) * .6f;
        want[(*heard)++] = {what, g * (1 - std::max(0.f, side)), g * (1 + std::min(0.f, side)), .75f};  // through its doors
    }
}
void pressFar(const Entity& e, bool anew, uint8_t what);
constexpr uint8_t kRadio = 8;  // S_PRESS: 8 the next station, 9 off
void carRadioTick(bool may, ULONGLONG t) {  // the full stop key: next station; held: off
    static Entity was;
    static ULONGLONG since = 0, down = 0;
    static bool held = false, done = false, told = false;
    const bool key = may && !g_open && gameInFront() && (GetAsyncKeyState(VK_OEM_PERIOD) & 0x8000);
    const Entity car = PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE) ? Entity(PED::GET_VEHICLE_PED_IS_USING(me(), FALSE)) : Entity{};
    if (!(car == was)) was = car, since = t;
    if (!car.valid() || !AUDIO::DOES_PLAYER_VEH_HAVE_RADIO()) { held = key; done = true; return; }
    std::vector<std::pair<Entity, int>> copies;
    copyRadios(&copies);
    static int had = 0;
    int on = playsAs(stationOf(car)), files = filesOf(on, car);
    for (const auto& c : copies) if (c.first == car) on = c.second & 255, files = c.second >> 8;
    if (on != had) had = on, since = t;  // somebody else in the car did it
    auto turn = [&](bool off) {
        if (theirs(car)) pressFar(car, true, uint8_t(kRadio + off));
        else setStation(car, off ? 0 : nextCar(on));
        if (!off && !on && !nextCar(on) && !theirs(car)) notify("Ryker's Station has no music yet: put some into the folder Rykers\\Ryker's Station");
        if (!off && nextCar(on) == stations::RYKER) gamesongs::g_chosen = true;
        sounds::play(sounds::CLICK);
        since = t;
        if (!off && !told && ours()) told = true, notify("Turn the game's own radio off to hear only this one");
    };
    if (key && !held) down = t, done = false;
    if (key && !done && t - down > 600) done = true, turn(true);
    if (!key && held && !done) turn(false);
    held = key;
    if (may && !g_open && on == stations::RYKER && gamesongs::g_line[0] && t - gamesongs::g_lineAt < 5000) return drawText(gamesongs::g_line, .5f, .9f, .02f, kText, 1);
    if (may && !g_open && t - since < 4000) drawText(on ? (std::string(stations::shown(on, files)) + (!playsHere(on) ? " (ours, off in your Options)" : ours() ? "     . next     hold . off" : "     . off")).c_str() : ours() ? "Press . for the radio" : "Press . for Ryker's Station", .5f, .9f, .02f, kText, 1);
}
