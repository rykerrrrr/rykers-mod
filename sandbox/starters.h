// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The starter dupes: five small builds of our own, so that a new player's tab Dupes isn't empty. Included by builds.h after its reading, inside menu.h's namespace.
//
// Only model numbers of props from the menu, places and ties; the boxes the places are worked out from were measured in the game (the numbers beside the props).
// Written once, as ordinary files in Rykers\builds, and only where there are none yet: so they can be renamed, looked at and thrown away like any other, and
// one that was thrown away stays away (Rykers\starters.txt says they were given). They are by "Rykers Mod", and their names begin with Example.
namespace starters {
const char* const kBy = "Rykers Mod";
constexpr uint64_t kPallet = 0xCBC9802859BF888Aull;  // 1.12 x 1.36 x .15
constexpr uint64_t kTyre = 0x2E6710B3E217B1A7ull;    // .84 across, .268 wide, lies flat: its axle is its up
constexpr uint64_t kChair = 0xD4683FF270FE3574ull;   // the tool Seat's plastic chair: .59 x .57 x .86, its front at -y
constexpr uint64_t kBottle = 0xA33EB8AB486C45EDull;  // the tool Thruster's: .26 high, pushes away from its up
constexpr uint64_t kPlank = 0x23E0A1BFB0CF40C9ull;   // 2.435 long along its up, .21 wide, .04 thick
constexpr uint64_t kBoard = 0x92AC93D9399BD81Bull;   // 3.325 long along its up, .283 wide, .04 thick
constexpr uint64_t kLamp = 0x0029240B6BD0D6A0ull;    // 4.84 high, with a real lamp (lights.h)
constexpr uint64_t kBench = 0x1A05BB8F1BF615F7ull;   // 1.3 x .45 x .45
const Axes kTurned = {vec(-1, 0, 0), vec(0, -1, 0), vec(0, 0, 1)};   // its front the other way
const Axes kAcross = {vec(0, 0, -1), vec(0, 1, 0), vec(1, 0, 0)};    // its up to the right
const Axes kBackward = {vec(1, 0, 0), vec(0, 0, 1), vec(0, -1, 0)};  // its up to the back
bool example(const std::string& name, const std::string& by) { return by == kBy && !name.compare(0, 8, "Example "); }  // a player may be called Rykers Mod too
int add(Dupe& d, uint64_t key, const char* name, const Vector3& at, const Axes& ax = kUpright, bool frozen = false) {
    Copied c;
    c.key = key, c.name = name, c.off = at, c.ax = ax, c.frozen = frozen;
    d.things.push_back(c);
    return int(d.things.size()) - 1;
}
Device& job(Dupe& d, int i, JobKind kind, int plus, int minus) {
    Copied& c = d.things[size_t(i)];
    c.job = true, c.d.job = kind, c.d.plus = plus, c.d.minus = minus;
    return c.d;
}
Vector3 of(const Dupe& d, int i, const Vector3& p) { const Copied& c = d.things[size_t(i)]; return c.ax.in(p - c.off); }  // a spot of the build, as seen from that thing
Link& tied(Dupe& d, LinkKind kind, int a, int b) {
    CopiedLink c;
    c.a = a, c.b = b, c.l.kind = kind;
    d.links.push_back(c);
    return d.links.back().l;
}
void stick(Dupe& d, int a, int b) {
    Link& l = tied(d, L_WELD, a, b);
    l.la = of(d, b, d.things[size_t(a)].off), l.way = inside(d.things[size_t(a)].ax, d.things[size_t(b)].ax);
}
void rope(Dupe& d, int a, const Vector3& from, int b, const Vector3& to) {
    Link& l = tied(d, L_ROPE, a, b);
    l.la = of(d, a, from), l.lb = of(d, b, to), l.len = size(to - from), l.thick = 2, l.color = 0x8A6A45FFu;
}
void wheel(Dupe& d, int deck, const Vector3& hub) {
    const int a = add(d, kTyre, "Wheel", hub - vec(.134f, 0, 0), kAcross);
    Link& l = tied(d, L_AXIS, a, deck);
    l.la = vec(0, 0, .134f), l.lb = of(d, deck, hub), l.line = vec(0, 0, 1), l.lineB = vec(1, 0, 0);
    l.nohit = l.wheel = true, l.plus = 8, l.minus = 5, l.speed = 15, l.power = 60, l.flip = -1;  // -1: to the front
}
void thruster(Dupe& d, int on, const Vector3& at, float strong) {
    const int a = add(d, kBottle, "Thruster", at, kBackward);
    job(d, a, J_THRUSTER, 8, -1).s[0] = strong;
    stick(d, a, on);
}
Dupe cart() {  // W and S drive it from the chair, or the number pad's 8 and 5
    Dupe d;
    const int deck = add(d, kPallet, "Pallet", vec(0, 0, .4f)), chair = add(d, kChair, "Seat", vec(0, -.1f, .55f), kTurned);
    stick(d, chair, deck);
    for (const float x : {-.74f, .74f}) for (const float y : {-.5f, .5f}) wheel(d, deck, vec(x, y, .43f));
    for (const float x : {-.3f, .3f}) thruster(d, deck, vec(x, -.675f, .475f), 3);
    return d;
}
Dupe platform() {  // 9 and 3: up and down; W flies on, A and D turn
    Dupe d;
    const int deck = add(d, kPallet, "Pallet", vec(0, 0, .8f)), left = add(d, kPallet, "Pallet", vec(-1.125f, 0, .8f)), right = add(d, kPallet, "Pallet", vec(1.125f, 0, .8f)), chair = add(d, kChair, "Seat", vec(0, -.1f, .95f), kTurned);
    stick(d, left, deck), stick(d, right, deck), stick(d, chair, deck);  // what carries it all is the middle one: a build turns about the middle of that, and the thrusters would spin it
    for (const float x : {-1.5f, 1.5f}) for (const float y : {-.5f, .5f}) {
        const int ball = add(d, modelKey("prop_am_beachball_01b"), "Hoverball", vec(x, y, .6f));
        Device& j = job(d, ball, J_HOVER, 9, 3);
        j.s[0] = 2, j.s[1] = 5, j.s[2] = 1, j.flag = true;
        stick(d, ball, x < 0 ? left : right);
    }
    for (const float x : {-.4f, .4f}) thruster(d, deck, vec(x, -.675f, .875f), 3);
    return d;
}
Dupe swing() {
    Dupe d;
    const int bar = add(d, kPlank, "Plank Wood", vec(-1.2175f, 0, 2.46f), kAcross, true), chair = add(d, kChair, "Seat", vec(0, 0, .3f));
    for (const float x : {-1.1f, 1.1f}) stick(d, add(d, kPlank, "Plank Wood", vec(x, 0, 0), kUpright, true), bar);
    for (const float x : {-.28f, .28f}) rope(d, chair, vec(x, .3f, 1.1f), bar, vec(x, .06f, 2.435f)), rope(d, chair, vec(x, -.17f, .74f), bar, vec(x, -.06f, 2.435f));
    return d;
}
Dupe lampPost() {  // 2 switches it
    Dupe d;
    Device& j = job(d, add(d, kLamp, "Light", vec(0, 0, .086f), kUpright, true), J_LIGHT, 2, -1);
    j.s[0] = 255, j.s[1] = 190, j.s[2] = 120, j.s[3] = 45, j.s[4] = 25, j.s[5] = 1, j.on = true;
    add(d, kBench, "Garden Bench", vec(1.1f, 0, 0), kUpright, true);
    return d;
}
Dupe ramp() {  // eight boards side by side, their far end on two stacks of pallets
    Dupe d;
    const float up = std::atan(.6f / 2.2f), c = std::cos(up), s = std::sin(up);
    for (const float x : {-.565f, .565f}) for (int i = 0; i < 4; ++i) add(d, kPallet, "Pallet", vec(x, 2.2f + .673f, .15f * i), kUpright, true);
    const Axes lies = {vec(0, -s, c), vec(1, 0, 0), vec(0, c, s)};
    for (int i = 0; i < 8; ++i) add(d, kBoard, "Plank Wood", vec((i - 3.5f) * .285f + .0075f, 0, 0) + lies.r * .017f, lies, true);
    return d;
}
struct Starter { const char* name; Dupe (*make)(); };
const Starter kAll[] = {{"Example Cart", cart}, {"Example Hover Deck", platform}, {"Example Lamp Post", lampPost}, {"Example Ramp", ramp}, {"Example Swing", swing}};
void once() {  // the first time the dupes are looked for
    static bool done = false;
    if (done) return;
    done = true;
    if (FILE* const f = file(L"Rykers\\starters.txt", L"rb")) return void(fclose(f));
    WIN32_FIND_DATAW x;
    const HANDLE h = FindFirstFileW((buildsDir() + L"*.txt*").c_str(), &x);  // also what was thrown away: whoever has made some needs none
    const bool has_ = h != INVALID_HANDLE_VALUE;
    const DWORD why = GetLastError();
    if (has_) FindClose(h);
    else if (why != ERROR_FILE_NOT_FOUND && why != ERROR_PATH_NOT_FOUND) return logf("dupes: the folder can't be looked into just now (%lu): no starter dupes", why);  // there may be some of the player's
    int n = 0;
    for (const Starter& s : kAll) {
        if (has_) break;
        Dupe d = s.make(), back;
        d.by = kBy;
        const std::string text = dupeText(d);
        if (readDupe(text, &back) && back.things.size() == d.things.size() && back.links.size() == d.links.size()) n += keepFile(s.name, text);
        else logf("dupes: the starter %s can't be read back", s.name);
    }
    if (n) logf("dupes: %d starter dupes are in Rykers\\builds", n);
    if (has_ || n) keepf(L"Rykers\\starters.txt", "given=%d\n", n);  // a folder that can't be written to: again next time
}
}  // namespace starters
std::string howTo(const Dupe& d) {  // dupes.h: once it stands there
    if (!starters::example(d.name, d.by)) return "";
    const auto is = [&](const char* n) { return d.name == n; };
    return is("Example Cart") ? "Sit on it with E, then W and S drive it. " : is("Example Hover Deck") ? "Sit on it with E: W flies on, 9 and 3 on the number pad go up and down. " : is("Example Lamp Post") ? "2 on the number pad switches it. " : is("Example Swing") ? "Sit on it with E. " : "";
}
