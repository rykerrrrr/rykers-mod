// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Paint: marks on walls, the ground and things. Included by tools.h, after tv.h.
//
// The game's own marks on walls need numbers nobody knows, so these are drawn here: the outline is put on the screen and filled in rows. Things in front
// of a mark are looked for some times a second. Each player has a list of marks, and friends get the whole list (things.h).
struct Mark {
    Entity on;              // not valid: the world
    uint8_t who = 255, slot = 0;  // a friend's: whose thing it is on, resolved each frame
    Vector3 at;             // in the thing's own directions, or the world's
    Axes ax = kUpright;     // its right, its top, and away from the wall
    float size = .5f;       // from one side to the other, in metres
    uint8_t color = 0, kind = 0;
    uint16_t clear = 0x1FF; // which of its nine parts can be seen
    ULONGLONG next = 0;
};
constexpr size_t kMostMarks = 40;
constexpr uint32_t kSprays[] = {0xE0342BFFu, 0xF58A1FFFu, 0xFFD83AFFu, 0x3DBB57FFu, 0x2F7DE1FFu, 0x8E4FD0FFu, 0xF273B5FFu, 0xF4F1ECFFu, 0x17161AFFu};
constexpr int kPaintCount = int(sizeof kSprays / sizeof *kSprays), kMarkKinds = 8;
std::vector<Mark> g_marks;  // yours
int g_fills = 0, g_peeks = 0;  // drawn and looked for in this frame
struct Flat { float x, y; };
using Outline = std::vector<std::vector<Flat>>;
const Outline& outlineOf(int kind) {  // from -1 to 1 both ways; an outline in another one is a hole
    static std::vector<Outline> all;
    if (all.empty()) {
        auto round = [](float x, float y, float w, float h, int n) {
            std::vector<Flat> p;
            for (int i = 0; i < n; ++i) p.push_back({x + w * std::cos(i * 6.2831853f / n), y + h * std::sin(i * 6.2831853f / n)});
            return p;
        };
        std::vector<Flat> splash, star, heart, smile;
        const float far_[] = {.95f, .5f, .78f, .46f, 1.f, .55f, .7f, .48f, .92f, .5f, .8f, .45f, .98f, .52f, .72f, .5f};
        for (int i = 0; i < 16; ++i) splash.push_back({far_[i] * std::cos(i * .3926991f), far_[i] * std::sin(i * .3926991f)});
        for (int i = 0; i < 10; ++i) star.push_back({(i % 2 ? .42f : 1.f) * std::sin(i * .6283185f), (i % 2 ? .42f : 1.f) * std::cos(i * .6283185f)});
        for (int i = 0; i < 28; ++i) {
            const float a = i * 6.2831853f / 28, s = std::sin(a);
            heart.push_back({s * s * s, (13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a)) / 16 + .1f});
        }
        for (int i = 0; i <= 8; ++i) smile.push_back({.6f * std::cos(3.1415927f + i * .3926991f), -.1f + .6f * std::sin(3.1415927f + i * .3926991f)});
        all = {{round(0, 0, 1, 1, 22)},
               {splash, round(.8f, .72f, .1f, .1f, 8), round(-.86f, -.62f, .08f, .08f, 8), round(-.7f, .78f, .12f, .12f, 8)},
               {round(0, 0, 1, 1, 24), round(0, 0, .72f, .72f, 24)},
               {heart},
               {star},
               {round(0, -.32f, .56f, .46f, 16), round(-.7f, .18f, .2f, .27f, 10), round(-.27f, .6f, .21f, .3f, 10), round(.27f, .6f, .21f, .3f, 10), round(.7f, .18f, .2f, .27f, 10)},
               {{{0, 1}, {.8f, .1f}, {.32f, .1f}, {.32f, -1}, {-.32f, -1}, {-.32f, .1f}, {-.8f, .1f}}},
               {round(0, 0, 1, 1, 24), round(-.36f, .34f, .13f, .2f, 10), round(.36f, .34f, .13f, .2f, 10), smile}};
    }
    return all[size_t(kind) % all.size()];
}
void drawMark(Mark& m, ULONGLONG t) {
    const bool thing = m.on.valid();
    const Vector3 mid = thing ? outOf(m.on, m.at) : m.at, eye = mid - g_view.eye;
    const float far_ = size(eye), half = m.size / 2;
    if (!finite(mid) || far_ > 80 || half / std::max(.1f, far_) < .003f || dot(eye, g_view.dir) < -half) return;
    const Axes ax = thing ? outside(m.ax, axesOf(m.on)) : m.ax;
    if (dot(ax.u, eye) > -.04f * far_) return;  // from behind, or all along the wall
    const Vector3 r = ax.r * half, u = ax.f * half;
    // On the screen: with all four corners there, the rest follows from how near each is; else each point by itself
    float cx[4], cy[4], w[4];
    bool whole = true;
    for (int i = 0; i < 4 && whole; ++i) {
        const Vector3 c = mid + r * (i & 1 ? 1.f : -1.f) + u * (i & 2 ? 1.f : -1.f);
        whole = onScreen(c, &cx[i], &cy[i]);
        w[i] = 1 / std::max(.1f, dot(c - g_view.eye, g_view.dir));
    }
    auto put = [&](const Flat& f, float* x, float* y) {
        if (!whole) return onScreen(mid + r * f.x + u * f.y, x, y);
        const float a = (f.x + 1) / 2, b = (f.y + 1) / 2, p[4] = {(1 - a) * (1 - b) * w[0], a * (1 - b) * w[1], (1 - a) * b * w[2], a * b * w[3]}, all = p[0] + p[1] + p[2] + p[3];
        *x = (p[0] * cx[0] + p[1] * cx[1] + p[2] * cx[2] + p[3] * cx[3]) / all;
        *y = (p[0] * cy[0] + p[1] * cy[1] + p[2] * cy[2] + p[3] * cy[3]) / all;
        return true;
    };
    float ox, oy, rx, ry, ux, uy;
    const bool flat = put({0, 0}, &ox, &oy) && put({.6f, 0}, &rx, &ry) && put({0, .6f}, &ux, &uy);
    rx -= ox, ry -= oy, ux -= ox, uy -= oy;
    const float area = flat ? rx * uy - ry * ux : 0, high = half / far_;
    if (t >= m.next && g_peeks < 18) {  // who or what stands in front
        m.next = t + (far_ < 12 ? 150 : 400);
        if (high < .03f || std::fabs(area) < 1e-7f) ++g_peeks, m.clear = clearTo(mid + ax.u * .04f, m.on) ? 0x1FF : 0;
        else {
            g_peeks += 9;
            m.clear = 0;
            for (int i = 0; i < 9; ++i)
                if (clearTo(mid + r * ((i % 3 - 1) * .6f) + u * ((i / 3 - 1) * .6f) + ax.u * .04f, m.on)) m.clear = uint16_t(m.clear | 1 << i);
        }
    }
    if (!m.clear) return;
    static std::vector<std::vector<Flat>> line;
    const Outline& o = outlineOf(m.kind);
    line.resize(o.size());
    float y0 = 9, y1 = -9;
    for (size_t k = 0; k < o.size(); ++k) {
        line[k].clear();
        for (const Flat& f : o[k]) {
            Flat s;
            if (!put(f, &s.x, &s.y)) continue;
            line[k].push_back(s);
            y0 = std::min(y0, s.y), y1 = std::max(y1, s.y);
        }
    }
    y0 = std::max(y0, 0.f), y1 = std::min(y1, 1.f);
    if (y1 <= y0) return;
    const uint32_t color = kSprays[m.color % kPaintCount];
    const int rows = int(within(std::ceil((y1 - y0) / .0026f), 1, 70));
    const float step = (y1 - y0) / rows;
    auto seen = [&](float x, float y) {
        if (m.clear == 0x1FF || std::fabs(area) < 1e-7f) return true;
        const float a = ((x - ox) * uy - (y - oy) * ux) / area, b = (rx * (y - oy) - ry * (x - ox)) / area;
        return (m.clear >> (int(within(std::round(a), -1, 1)) + 1 + 3 * (int(within(std::round(b), -1, 1)) + 1)) & 1) != 0;
    };
    float cut[40];
    for (int j = 0; j < rows && g_fills < 2400; ++j) {
        const float y = y0 + (j + .5f) * step;
        int n = 0;
        for (const std::vector<Flat>& l : line)
            for (size_t i = 0; i < l.size() && n < 40; ++i) {
                const Flat &a = l[i], &b = l[(i + 1) % l.size()];
                if ((a.y > y) != (b.y > y)) cut[n++] = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
            }
        std::sort(cut, cut + n);
        for (int i = 0; i + 1 < n; i += 2) {
            const float a = within(cut[i], 0, 1), b = within(cut[i + 1], 0, 1);
            const int parts = m.clear == 0x1FF ? 1 : 6;
            float from = a;
            for (int k = 0; k < parts && b > a; ++k) {
                const float to = a + (b - a) * (k + 1) / parts;
                const bool is = seen((to + a + (b - a) * k / parts) / 2, y);
                if (is && k + 1 < parts) continue;
                const float end = is ? to : a + (b - a) * k / parts;
                if (end > from) drawRect(from, y - step / 2, end - from, step * 1.04f, color), ++g_fills;
                from = to;
            }
        }
    }
}
void friendsMarks(ULONGLONG t);  // things.h
void sprayTick(ULONGLONG t) {  // before anything else is drawn
    g_fills = g_peeks = 0;
    g_marks.erase(std::remove_if(g_marks.begin(), g_marks.end(), [](const Mark& m) { return m.on.valid() && !exists(m.on); }), g_marks.end());
    for (Mark& m : g_marks) drawMark(m, t);
    friendsMarks(t);
}
int wipeMarks() {
    const int n = int(g_marks.size());
    g_marks.clear();
    return n;
}
void spray(const Hit& h, bool left) {
    if (!left) {
        if (g_marks.empty()) return notify("There's no paint of yours yet");
        return g_marks.pop_back();
    }
    if (!h.any) return notify("Too far away: go closer to a wall or the ground");
    if (h.e.valid() && isPed(h.e)) return notify("Paint is for walls, the ground and things, not for anybody");
    Mark m;
    const Vector3 up = std::fabs(h.normal.z) > .7f ? vec(g_view.dir.x, g_view.dir.y, 0) : vec(0, 0, 1);
    m.on = h.e;
    m.ax = standing(h.normal, up);
    m.at = h.at;
    if (h.e.valid()) m.ax = inside(m.ax, axesOf(h.e)), m.at = into(h.e, h.at);
    m.color = uint8_t(within(val(0), 0, kPaintCount - 1));
    m.size = within(val(1), .1f, 3);
    m.kind = uint8_t(within(val(2), 0, kMarkKinds - 1));
    if (g_marks.size() >= kMostMarks) g_marks.erase(g_marks.begin());  // the oldest fades
    g_marks.push_back(m);
}
