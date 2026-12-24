// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Radios and TVs that work: E on one turns it on, goes to the next station or channel, held down turns it off. Included by tools.h after gadgets.h.
//
// They play the game's own radio (gameradio.h) and TV (gametv.h). The rest here is our own stations and channels, only there while the player has
// "Rykers Mod Radio And TV" on. What those play is worked out from the time of day (stations.h for the sound, paint() here for the pictures), so friends see and hear the same without
// anything being sent but the channel. The pictures are ours too.
// A picture is 48 by 27 fields, drawn over the screen of the model (screens.inc, measured from the game's shapes), and left out where something stands in front.
struct Screen { uint64_t key; float at[3], half, up[2]; };
const Screen kScreens[] = {
#include "screens.inc"
};
struct Radio { uint64_t key; float loud; };
const Radio kRadios[] = {
    {0xCFB4AD68C80E22A4ull, 1}, {0x86E910ADB8FEC0F3ull, .8f}, {0x3496397400F0A2ECull, .8f}, {0x876E8AC60686C9BCull, 1}, {0x0BC2D03B8F26694Cull, 1.1f}, {0x4F0FC6DFC279B037ull, 1.1f},
    {0xFF912A346F0A3213ull, 1.1f}, {0xF414F0FC1E20C331ull, 1}, {0xC09EC57088522637ull, 1}, {0x74FA69E8A02B7188ull, 1}, {0xF77AADBD2C6B1792ull, 1.3f}, {0x725A9E27CFBBD59Cull, 1.3f},
    {0x99AB1A4E96750252ull, 1.3f}, {0x35CC79C902245B34ull, 1.3f}, {0x17D1F6522616C453ull, 1.3f}, {0x4F453166FA41D17Eull, 1.3f}, {0xA7D1AB5EE22101A6ull, 1.3f}, {0x76BD5DD125CF3B08ull, 1.3f},
    {0xF5B32ACCDEF53D7Dull, 1.3f}, {0x52A1576D38DDBF97ull, 1.3f}, {0xF3FD8229BF73AED6ull, 1.3f}, {0x5FBFAF5625BAE5BDull, 2}, {0x36246930BC8EFDAAull, 2}, {0x60D960E033DD1A7Aull, 2},
    {0xB3B0050FD90F3E6Dull, 2}, {0x96F863459555C665ull, 2}};
const char* const kChannels[] = {"Off", "Paw TV", "The Zoomies", "Pong Night", "Fish Tank", "Fireplace", "Space Drift", "Test Card"};
constexpr int kChannelCount = 7;
const Screen* screenOf(uint64_t key) { for (const Screen& s : kScreens) if (s.key == key) return &s; return nullptr; }
const Radio* radioOf(uint64_t key) { for (const Radio& r : kRadios) if (r.key == key) return &r; return nullptr; }
int programmes(uint64_t key) { return screenOf(key) ? kChannelCount : radioOf(key) ? int(stations::kStations) : 0; }  // 0: not a set
const char* programme(uint64_t key, int n, int files) { return n < 0 || n > programmes(key) ? "" : screenOf(key) ? kChannels[n] : stations::shown(n, files); }  // files: carradio.h

// ---- The pictures ----
constexpr int kWide = 48, kHigh = 27;
struct Picture { uint32_t p[kHigh][kWide]; };
uint32_t rgb(float r, float g, float b) { return uint32_t(within(r, 0, 1) * 255) << 24 | uint32_t(within(g, 0, 1) * 255) << 16 | uint32_t(within(b, 0, 1) * 255) << 8 | 255u; }
void dot(Picture& q, int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < kWide && y < kHigh) q.p[y][x] = c; }
void block(Picture& q, int x, int y, int w, int h, uint32_t c) { for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) dot(q, x + i, y + j, c); }
void stamp(Picture& q, int x, int y, const char* const* rows, int n, const uint32_t* colors) {  // '1' to '9': that colour
    for (int j = 0; j < n; ++j) for (int i = 0; rows[j][i]; ++i) if (rows[j][i] > '0') dot(q, x + i, y + j, colors[rows[j][i] - '1']);
}
float toAndFro(double at) { const double f = at - std::floor(at); return float(f < .5 ? f * 2 : 2 - f * 2); }  // 0 to 1 and back
void paint(int channel, double now, Picture& q) {
    const float t = float(std::fmod(now, 3600.));
    switch (channel) {
        case 1: {  // a paw wanders about and changes colour at every edge
            const double a = now * .11, b = now * .17;
            const int x = int(toAndFro(a) * (kWide - 13) + .5f), y = int(toAndFro(b) * (kHigh - 11) + .5f), hits = int(std::fmod(std::floor(a * 2) + std::floor(b * 2), 6.));
            for (int j = 0; j < kHigh; ++j) for (int i = 0; i < kWide; ++i) q.p[j][i] = rgb(.05f + .03f * j / kHigh, .05f, .12f + .12f * j / kHigh);
            static const uint32_t look[6] = {0xFF6FB5FFu, 0x66D9FFFFu, 0xFFD34DFFu, 0x8CFF7AFFu, 0xC58CFFFFu, 0xFF8A4DFFu};
            static const char* const paw[] = {"0001100011000", "0011110111100", "0011110111100", "1101100110011", "1110000000111", "1110111110111", "0101111111010", "0001111111000", "0011111111100", "0011110111100", "0001100011000"};
            stamp(q, x, y, paw, 11, &look[hits]);
            return;
        }
        case 2: {  // a husky runs, and jumps over what's in the way
            const double way = now * 14;
            for (int j = 0; j < kHigh; ++j) for (int i = 0; i < kWide; ++i) q.p[j][i] = j > 21 ? rgb(.36f, .70f, .30f) : rgb(.45f + j * .012f, .72f + j * .008f, .98f);
            block(q, 38, 3, 4, 4, 0xFFE27AFFu);
            for (int i = 0; i < kWide; ++i) {
                const double far_ = i + way * .25;
                const int h = 4 + int(3 * std::sin(far_ * .21) + 2 * std::sin(far_ * .083 + 1));
                block(q, i, 22 - h, 1, h, 0x5FA8A0FFu);
                if (int64_t(std::floor(i + way)) % 6 == 0) dot(q, i, 23, 0x4C9B3FFFu);
            }
            for (int k = 0; k < 3; ++k) block(q, int(std::floor(52 - std::fmod(now * (2 + k) + k * 23, 62.))), 3 + k * 3, 6 - k, 2, 0xFFFFFFFFu);
            const double cycle = std::fmod(way, 40.);  // a fence every 40 fields; he is at 12
            const int fence = int(48 - cycle), gap = fence - 14;
            block(q, fence, 18, 1, 4, 0x9A6A3AFFu), block(q, fence + 2, 18, 1, 4, 0x9A6A3AFFu), block(q, fence - 1, 19, 5, 1, 0x9A6A3AFFu);
            const float high = std::fabs(float(gap)) < 10 ? 7 * (1 - gap * gap / 100.f) : 0;
            const bool step = std::fmod(now * 7, 1.) < .5;
            static const uint32_t fur[] = {0x5A6472FFu, 0xF4F6F8FFu, 0x14181CFFu, 0x4DB8FFFFu};
            static const char* const a[] = {"00000000001010", "00000000011110", "10000000012423", "11000000012222", "01111111112200", "00111111122000", "00122222222000", "01200000002100", "12000000000210"};
            static const char* const b[] = {"00000000001010", "10000000011110", "11000000012423", "01000000012222", "01111111112200", "00111111122000", "00122222222000", "00012000120000", "00001201200000"};
            stamp(q, 6, 13 - int(high + .5f), step || high > 0 ? a : b, 9, fur);
            return;
        }
        case 3: {  // the sound hits when the ball does: stations::pong
            const float x = toAndFro(now * stations::kPongX), y = toAndFro(now * stations::kPongY);
            block(q, 0, 0, kWide, kHigh, 0x0A0F0AFFu);
            for (int j = 0; j < kHigh; j += 3) block(q, kWide / 2, j, 1, 2, 0x3C6E48FFu);
            const int by = int(y * (kHigh - 2)), sleepy = int(2.5f * std::sin(t * 1.7f));
            block(q, 2, std::max(0, std::min(kHigh - 6, by - 2 + int(sleepy * x))), 1, 6, 0x8CFFA6FFu);
            block(q, kWide - 3, std::max(0, std::min(kHigh - 6, by - 2 - int(sleepy * (1 - x)))), 1, 6, 0x8CFFA6FFu);
            block(q, 3 + int(x * (kWide - 8)), by, 2, 2, 0xFFFFFFFFu);
            return;
        }
        case 4: {  // fish
            for (int j = 0; j < kHigh; ++j) for (int i = 0; i < kWide; ++i) q.p[j][i] = j > 23 ? rgb(.80f, .70f, .45f) : rgb(.02f, .30f - j * .006f + .04f * std::sin(i * .4f + t + j * .3f), .55f - j * .008f);
            for (int k = 0; k < 5; ++k) for (int j = 0; j < 5 + k % 3 * 2; ++j) dot(q, 5 + k * 9 + int(std::lround(std::sin(t * 1.3f + j * .6f + k))), 23 - j, k % 2 ? 0x2FA55BFFu : 0x57C46AFFu);
            for (int k = 0; k < 6; ++k) {
                const uint32_t c[2] = {std::initializer_list<uint32_t>{0xFF8A3CFFu, 0xFFE14DFFu, 0xFF6FB5FFu, 0x7DE3FFFFu, 0xFFFFFFFFu, 0xC58CFFFFu}.begin()[k], 0x101820FFu};
                const double speed = 3 + k * 1.1, at = std::fmod(now * speed + k * 17, 60.);
                const int y = 3 + k * 3 + int(std::lround(1.4f * std::sin(t * .9f + k * 2))), x = k % 2 ? int(54 - at) : int(at) - 6;
                static const char* const right[] = {"101110", "111121", "101110"};
                static const char* const left[] = {"011101", "121111", "011101"};
                stamp(q, x, y, k % 2 ? left : right, 3, c);
            }
            for (int k = 0; k < 7; ++k) dot(q, 4 + k * 7 + int(std::lround(std::sin(t * 2 + k))), 23 - int(std::fmod(now * (4 + k % 3) + k * 5, 24.)), 0xCFF2FFFFu);
            return;
        }
        case 5: {  // a fire
            const int64_t tick = int64_t(std::floor(now * 9));
            for (int j = 0; j < kHigh; ++j) for (int i = 0; i < kWide; ++i) {
                const float mid = 1 - std::fabs(i - kWide / 2.f) / 17, part = (kHigh - 4 - j) / 20.f;
                float w = 0;
                for (int k = 0; k < 2; ++k) w += stations::chance(uint64_t(tick - k) * 131071 + uint64_t(i / 2) * 257 + uint64_t(j / 2 + (tick - k))) * .5f;
                const float heat = mid * 1.35f - part * 1.15f + (w - .5f) * .75f;
                q.p[j][i] = j >= kHigh - 3 ? (std::abs(i - kWide / 2) < 15 ? 0x5A3418FFu : 0x1A0D08FFu) : part < 0 || heat < .22f ? rgb(.09f + mid * .06f, .035f, .02f) : rgb(.55f + heat * .9f, heat * .85f - .05f, heat * heat * .45f - .1f);
            }
            return;
        }
        case 6: {  // stars come towards you
            block(q, 0, 0, kWide, kHigh, 0x04040CFFu);
            for (int k = 0; k < 70; ++k) {
                const double go = now * (.10 + .10 * stations::chance(k * 3 + 1)) + stations::chance(k * 7);
                const uint64_t again = uint64_t(std::floor(go)) * 71 + k;
                const float z = 1 - float(go - std::floor(go)), x = (stations::chance(again * 5) - .5f) * 2 / std::max(.04f, z) * .5f, y = (stations::chance(again * 11) - .5f) * 2 / std::max(.04f, z) * .5f, b = 1 - z;
                dot(q, int(kWide / 2 + x * kWide / 2), int(kHigh / 2 + y * kHigh / 2), rgb(.3f + b * .7f, .3f + b * .7f, .45f + b * .55f));
            }
            return;
        }
        default: {  // the test card, with your time
            static const double here = [] { TIME_ZONE_INFORMATION z; const DWORD k = GetTimeZoneInformation(&z); return -60. * (z.Bias + (k == TIME_ZONE_ID_DAYLIGHT ? z.DaylightBias : z.StandardBias)); }();
            static const uint32_t bars[7] = {0xD0D0D0FFu, 0xD0D000FFu, 0x00D0D0FFu, 0x00D000FFu, 0xD000D0FFu, 0xD00000FFu, 0x0000D0FFu};
            for (int j = 0; j < kHigh; ++j) for (int i = 0; i < kWide; ++i) q.p[j][i] = j < 18 ? bars[i * 7 / kWide] : j < 20 ? bars[6 - i * 7 / kWide] : rgb(i / float(kWide), i / float(kWide), i / float(kWide));
            static const char* const digit[] = {"111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001", "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111"};
            const int day = int(std::fmod(now + here, 86400.)), show[6] = {day / 36000, day / 3600 % 10, day / 600 % 6, day / 60 % 10, day / 10 % 6, day % 10};
            block(q, 8, 7, 32, 9, 0x101010FFu);
            for (int k = 0, x = 10; k < 6; ++k, x += k % 2 ? 4 : 6) {
                for (int p = 0; p < 15; ++p) if (digit[show[k]][p] == '1') dot(q, x + p % 3, 9 + p / 3, 0xFFFFFFFFu);
                if (k == 1 || k == 3) dot(q, x + 4, 10, 0xFFFFFFFFu), dot(q, x + 4, 12, 0xFFFFFFFFu);
            }
        }
    }
}

// ---- Drawing one ----
constexpr int kSeeX = 5, kSeeY = 3;
struct Sight { bool clear[kSeeY][kSeeX] = {}; ULONGLONG next = 0, seen = 0; bool wall = false; };
std::unordered_map<uint64_t, Sight> g_sights;
bool clearTo(const Vector3& to, const Entity& not_) {  // nothing between your eyes and there
    const int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(g_view.eye, to, -1, not_, 7);
    alignas(16) uint64_t hit[2] = {}, ent[2] = {};
    alignas(16) float end[4] = {}, normal[4] = {};
    const int st = vh::invoke<int>(0xAEF704E212175383ull, test, reinterpret_cast<Any>(hit), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal), reinterpret_cast<Any>(ent), FALSE);
    return st != 2 || !(hit[0] & 0xFF);
}
int g_fields = 0;  // drawn in this frame
void show(const Entity& e, const Screen& s, int channel, double now, ULONGLONG t) {
    const Axes ax = axesOf(e);
    const Vector3 mid = outOf(e, vec(s.at[0], s.at[1], s.at[2])), up = outOf(e, vec(s.at[0], s.at[1] + s.up[0], s.at[2] + s.up[1])) - mid, right = outOf(e, vec(s.at[0] + s.half, s.at[1], s.at[2])) - mid;
    const Vector3 front = unit(cross(right, up)), eye = g_view.eye - mid;
    const float far_ = size(eye);
    (void)ax;
    Sight& see = g_sights[e.a];
    see.seen = t;
    if (far_ > 45 || dot(front, eye) < .03f * far_) return;  // too far, or from behind
    Picture q;
    paint(channel, now, q);
    glowLight(mid + front * .5f, 130, 150, 190, 3.2f * s.half + 1.2f, .8f + .25f * std::sin(float(std::fmod(now, 60.)) * 9));
    float cx[4], cy[4];
    const Vector3 corner[4] = {mid - right + up, mid + right + up, mid - right - up, mid + right - up};
    for (int i = 0; i < 4; ++i) if (!onScreen(corner[i], &cx[i], &cy[i])) return;
    if (t >= see.next) {  // who or what stands in front, looked at some times a second
        see.next = t + (far_ < 12 ? 90 : 250);
        for (int j = 0; j < kSeeY; ++j) for (int i = 0; i < kSeeX; ++i) see.clear[j][i] = clearTo(mid + right * ((i + .5f) / kSeeX * 1.9f - .95f) + up * (.95f - (j + .5f) / kSeeY * 1.9f) + front * .03f, e);
    }
    // The right perspective: how near each corner is counts
    float w[4];
    for (int i = 0; i < 4; ++i) w[i] = 1 / std::max(.1f, dot(corner[i] - g_view.eye, g_view.dir));
    auto at = [&](float u, float v, float* x, float* y) {
        const float p[4] = {(1 - u) * (1 - v) * w[0], u * (1 - v) * w[1], (1 - u) * v * w[2], u * v * w[3]}, all = p[0] + p[1] + p[2] + p[3];
        *x = (p[0] * cx[0] + p[1] * cx[1] + p[2] * cx[2] + p[3] * cx[3]) / all, *y = (p[0] * cy[0] + p[1] * cy[1] + p[2] * cy[2] + p[3] * cy[3]) / all;
    };
    const float tall = std::max(std::fabs(cy[2] - cy[0]), std::fabs(cy[3] - cy[1])), slope = std::max(std::fabs(cy[1] - cy[0]), std::fabs(cy[3] - cy[2]));
    const int each = tall > .10f ? 1 : tall > .05f ? 2 : 3;  // far away: fewer, bigger fields
    const int most = std::max(1, std::min(kWide, int(kWide * (tall / kHigh * each * .4f) / std::max(.0001f, slope))));  // so long a strip may be before it has to step
    for (int j = 0; j < kHigh; j += each) for (int i = 0; i < kWide;) {
        const uint32_t c = q.p[std::min(kHigh - 1, j + each / 2)][std::min(kWide - 1, i + each / 2)];
        const bool free = see.clear[j * kSeeY / kHigh][i * kSeeX / kWide];
        int n = i + each;
        while (n < kWide && n - i < most && q.p[std::min(kHigh - 1, j + each / 2)][std::min(kWide - 1, n + each / 2)] == c && see.clear[j * kSeeY / kHigh][n * kSeeX / kWide] == free) n += each;
        n = std::min(n, kWide);
        if (free && g_fields < 2600) {
            const float v0 = float(j) / kHigh, v1 = std::min(1.f, float(j + each) / kHigh), um = (i + n) / 2.f / kWide, vm = (v0 + v1) / 2;
            float x0, y0, x1, y1, d;
            at(float(i) / kWide, vm, &x0, &d), at(float(n) / kWide, vm, &x1, &d), at(um, v0, &d, &y0), at(um, v1, &d, &y1);
            if (x1 < x0) std::swap(x0, x1);
            if (y1 < y0) std::swap(y0, y1);
            drawRect(x0, y0, x1 - x0 + .0003f, y1 - y0 + .0005f, c);
            ++g_fields;
        }
        i = n;
    }
}

// ---- Using them ----
#include "gameradio.h"
#include "gametv.h"
struct Set { Entity e; uint64_t key; int on, files; };  // on: ours from 1 on, the game's own from kGame + 1 on
int filesOf(int station);  // carradio.h
int setFiles(uint64_t key, int on) { return !radioOf(key) ? 0 : on > kGame ? gameradio::byteOf(on) : filesOf(on); }  // what goes along with the number
int setNumber(uint64_t key, float v) {  // one that was kept or sent
    const int n = int(within(v, 0, 255)), most = programmes(key);
    return most && n > kGame && n <= kGame + 60 ? n : std::min(n, most);
}
int nextSet(uint64_t key, int was) {  // ours first, if they're wanted, then the game's. 0: nothing plays here
    const bool tv = screenOf(key) != nullptr;
    const int own = !ours() ? 0 : tv ? kChannelCount : stations::own::g_id ? int(stations::kStations) : int(stations::kStations) - 1, game = tv ? gametv::count() : gameradio::count(key);
    if (was > kGame ? was - kGame < game : was < own) return was + 1;
    if (was <= kGame && game) return kGame + 1;
    return own ? 1 : game ? kGame + 1 : 0;
}
bool g_pressed[2] = {};  // somebody pressed E on a radio, a TV: only then the game's own are tried
void noGame(bool tv) {
    const Ways& w = tv ? gametv::g_ways : gameradio::g_ways;
    const std::string what = tv ? "TV" : "radio";
    if (w.waits(0)) return notify(("The game's own " + what + " isn't tried while your story is being saved. Turn one on in plain sandbox first").c_str());
    notify(("This game doesn't let me put its " + what + " on here" + (ours() ? "" : tv ? ". Our own channels are in Options: Rykers Mod Radio And TV" : ". Our own stations are in Options: Rykers Mod Radio And TV")).c_str());
}
std::string setShows(const Set& s) {
    if (s.on <= kGame) return std::string(programme(s.key, s.on, s.files)) + (ours() ? "" : " (ours, off in your Options)");
    if (screenOf(s.key)) return s.on - kGame > gametv::channels() ? "Not shown: No Spoilers is on" : std::string(gametv::name(s.on)) + (gametv::count() ? "" : " (can't play here)");
    return "Game Station " + std::to_string(s.on - kGame) + (!gameradio::count(s.key) ? " (can't play here)" : !gameradio::stationFor(s.on, s.files) ? " (not in your game yet)" : gameradio::silent(s.e) ? " (quiet just now, try the next)" : "");
}
void friendsSets(const std::function<void(const Set&)>& see);  // things.h
void eachSet(const std::function<void(const Set&)>& see) {
    for (const Thing& m : g_made) {
        if (m.kind != PROP || !m.e.valid()) continue;
        const uint64_t key = m.key ? m.key : keyOf(m.e);
        if (!programmes(key) || !exists(m.e)) continue;
        Device* const d = device(m.e);
        if (d && d->job == J_SET && radioOf(key) && int(d->s[0]) == stations::RYKER && !stations::own::g_id && stations::own::g_listed) d->s[0] = float(stations::HOWL);  // the files went
        if (d && d->job == J_SET && (d->s[0] > kGame ? !g_pressed[screenOf(key) != nullptr] : !ours())) d->s[0] = 0;  // out of a dupe, or the option went off
        const int on = d && d->job == J_SET ? int(d->s[0]) : 0;
        see({m.e, key, on, setFiles(key, on)});
    }
    friendsSets(see);
}
bool tuneSet(const Entity& e, bool off) {  // your own; false: it has another job
    const uint64_t key = keyOf(e);
    const int n = programmes(key);
    Device* d = device(e);
    if (!n || (d && d->job != J_SET)) return false;
    const bool tv = screenOf(key) != nullptr;
    const int to = off ? 0 : nextSet(key, d ? setNumber(key, d->s[0]) : 0);
    if (!off) g_pressed[tv] = true;
    if (!off && !to) noGame(tv);
    if (!d && !to) return true;
    if (!d) {
        Device is;
        is.e = e;
        is.job = J_SET;
        g_devices.push_back(is);
        d = &g_devices.back();
    }
    d->s[0] = float(to);
    return true;
}
#include "carradio.h"
bool setsTick(bool may, bool eHit, ULONGLONG t) {  // true: E is the set's
    static std::vector<Set> all;
    static ULONGLONG look = 0, down = 0;
    static Entity held;
    static bool done = false;
    if (t >= look) {
        look = t + 250;
        all.clear();
        eachSet([&](const Set& s) { if (all.size() < 40) all.push_back(s); });
        for (auto i = g_sights.begin(); i != g_sights.end();) i = t - i->second.seen > 5000 ? g_sights.erase(i) : std::next(i);
    }
    const double now = stations::worldTime();
    std::vector<std::pair<float, const Set*>> on;
    const Set* ahead = nullptr;
    float most = .86f;
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (Set& s : all) {
        if (!exists(s.e)) continue;
        if (const Device* const d = device(s.e)) if (d->job == J_SET) s.on = int(d->s[0]), s.files = setFiles(s.key, s.on);
        const Vector3 p = outOf(s.e, vec(0, 0, 0)), q = screenOf(s.key) ? outOf(s.e, vec(0, screenOf(s.key)->at[1], screenOf(s.key)->at[2])) : p;
        const float f = size(q - here) < 2.8f ? dot(unit(q - g_view.eye), g_view.dir) : 0;
        if (f > most) most = f, ahead = &s;
        if (s.on > 0) on.push_back({size(q - g_view.eye), &s});
    }
    std::sort(on.begin(), on.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    stations::Source want[stations::kSources];
    g_fields = 0;
    int heard = 0, pictures = 0;
    carsHeard(want, &heard);
    carRadioTick(may, t);
    std::vector<Wish> wishes[2];  // the game's own radio and TV
    for (const auto& i : on) {
        const Set& s = *i.second;
        const Screen* const tv = screenOf(s.key);
        if (s.on > kGame) { wishes[tv != nullptr].push_back({s.e, s.key, s.on, theirs(s.e) ? s.files : 0, i.first}); continue; }
        if (!ours()) continue;
        if (tv && pictures < 4) show(s.e, *tv, s.on, now, t), ++pictures;
        const float loud = tv ? .8f : radioOf(s.key)->loud, reach = 22 * loud;
        const int what = tv ? stations::TV_PAW - 1 + s.on : stations::heard(s.on, s.files);
        if (i.first > reach || heard >= stations::kSources || !what) continue;
        Sight& see = g_sights[s.e.a];
        see.seen = t;
        static std::unordered_map<uint64_t, ULONGLONG> walls;
        if (walls.size() > 200) walls.clear();
        ULONGLONG& next = walls[s.e.a];
        const Vector3 p = outOf(s.e, vec(0, 0, .1f));
        if (t >= next) next = t + 400, see.wall = !clearTo(p, s.e);
        const float g = .5f * loud / (1 + i.first * .28f) * within((reach - i.first) / (reach * .3f), 0, 1) * (see.wall ? .6f : 1), side = dot(unit(p - g_view.eye), g_view.right) * within(i.first / 2, 0, 1) * .6f;
        want[heard++] = {what, g * (1 - std::max(0.f, side)), g * (1 + std::min(0.f, side)), see.wall ? .9f : 0};
    }
    const bool cutscene = !g_lens && !photoOn() && !rolling() && !gameCam() && !CAM::IS_CINEMATIC_CAM_RENDERING();  // a cutscene: no music over it. The cinematic camera is only a way to drive
    if (cutscene) stations::want({}), wishes[0].clear(), wishes[1].clear();
    else stations::want(want);
    auto failed = [&](const Entity& e) {  // a friend's stays as it is: it may play there
        Device* const d = theirs(e) ? nullptr : device(e);
        if (d && d->job == J_SET && d->s[0] > kGame) d->s[0] = 0, look = 0, noGame(screenOf(keyOf(e)) != nullptr);
    };
    gameradio::tick(wishes[0], t, failed);
    if (gametv::tick(wishes[1], t, now)) for (const Wish& w : wishes[1]) failed(w.e);
    if (!may || g_open || notYourself() || g_paused || holding()) { held = Entity{}; return false; }
    if (held.valid()) {  // E is still down: long enough turns it off
        if (GetAsyncKeyState('E') >= 0) held = Entity{};
        else if (!done && t - down > 600) {
            done = true;
            if (theirs(held)) pressFar(held, true, 2);
            else tuneSet(held, true);
            sounds::play(sounds::CLICK);
            look = 0;
        }
        return true;
    }
    if (!ahead) return false;
    besideE();
    const std::string is = ahead->on ? setShows(*ahead) + "     E: next     hold E: off" : screenOf(ahead->key) ? "E: turn the TV on" : "E: turn the radio on";
    drawText(is.c_str(), .5f, .86f, .022f, kText, 1);
    if (eHit) {
        held = ahead->e, down = t, done = false;
        if (theirs(held)) pressFar(held, true, 1);
        else if (!tuneSet(held, false)) notify("That one can't play: it has another job already");
        sounds::play(sounds::CLICK);
        look = t + 60;
    }
    return true;
}
void setGoes(const Entity& e) { gameradio::goes(e), gametv::goes(e); }
void gameSetsOver() { gameradio::over(), gametv::over(); }
void setsOver() {
    gamesongs::over();
    gameSetsOver();
    stations::want({});
    g_sights.clear();
    g_carRadio.clear();
}
