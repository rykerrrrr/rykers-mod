// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The list of tools beside the spawn menu: the guns on top, the tools in their groups, and what the chosen one can be set to. Its shapes: style.h.
// Included by menu.h, inside its namespace.
constexpr float P0 = .682f, P1 = .977f, kTools0 = P0 + .006f, kToolsW = .112f, kSet0 = P0 + .126f, kSetW = P1 - kSet0 - .008f;
constexpr Gun kGuns[] = {PHYSICS_GUN, GRAVITY_GUN, TOOL_GUN, NO_GUN};
constexpr float kGunShare[] = {0, .284f, .561f, .776f, 1};  // as wide as their names need: Physics Weapon, Gravity Weapon, Tool Weapon, Put Away
Box gunBox(int i) { return {P0 + .006f + kGunShare[i] * (P1 - P0 - .012f), Y0 - .004f, (kGunShare[i + 1] - kGunShare[i]) * (P1 - P0 - .012f) - .003f, kTabH - .003f}; }
struct ToolRow { int tool; const char* head; Box b; };
std::vector<ToolRow> toolRows() {
    std::vector<ToolRow> v;
    const char* group = "";
    for (int i = 0; i < kToolCount; ++i) {
        if (strcmp(group, g_tools[i].group)) v.push_back({-1, group = g_tools[i].group, {}});
        v.push_back({i, nullptr, {}});
    }
    const float h = std::min(.029f, (Y1 - .012f - kTop) / float(v.size()));
    for (size_t i = 0; i < v.size(); ++i) v[i].b = {kTools0, kTop + i * h, kToolsW, h};  // no gaps: so the names can be as large as the lines allow
    return v;
}
constexpr float kSmall = kText2, kLine = .0212f;
struct Words { std::vector<std::string> about, left, right; float end; };
Words words() {
    const Tool& t = g_tools[g_tool];
    Words w{wrapped(t.about, kSmall, kSetW), wrapped(std::string("Left: ") + t.left, kSmall, kSetW), wrapped(std::string("Right: ") + t.right, kSmall, kSetW), 0};
    w.end = kTop + .036f + kLine * float(w.about.size() + w.left.size() + w.right.size()) + .026f;
    return w;
}
std::vector<Box> settingBoxes(float y) {
    std::vector<Box> v;
    for (const Setting& s : g_tools[g_tool].set) {
        const float h = s.kind == 'c' ? .03f : .046f;
        v.push_back({kSet0, y, kSetW, h});
        y += h + .008f;
    }
    return v;
}
Box barOf(const Box& b) { return {b.x + .002f, b.y + .024f, b.w - .004f, .018f}; }
Box keyBox(const Box& b, int k) { return {b.x + k * b.w / 14, b.y + .022f, b.w / 14 * (k < 10 ? 1 : 4) - .0015f, .021f}; }  // 10: Other, keybind.h
void keyClick(Setting& s, const Box& b, float x, float y);
void drawKeyRow(const Setting& s, const Box& b, float mx, float my);
int g_drag = -1;  // the slider that is being pulled
void slideTo(Setting& s, const Box& b, float x) {
    const Box r = barOf(b);
    const float f = within((x - r.x) / r.w, 0, 1), range = s.hi - s.lo;
    const float v = range > 300 ? s.lo * std::pow(std::max(s.hi, 1.f) / std::max(s.lo, 1.f), f) : s.lo + range * f;  // wide ones finer at the start
    const float q = range > 300 ? (v < 100 ? 1.f : v < 1000 ? 10.f : 100.f) : range > 24 ? 1.f : range > 8 ? .5f : .1f;
    s.v = within(std::round(v / q) * q, s.lo, s.hi);
}
float slideAt(const Setting& s) {
    const float range = s.hi - s.lo;
    if (range <= 300) return within((s.v - s.lo) / range, 0, 1);
    return within(std::log(std::max(1.f, s.v) / std::max(1.f, s.lo)) / std::log(std::max(1.f, s.hi) / std::max(1.f, s.lo)), 0, 1);
}
bool panelClick(float x, float y) {
    if (x < P0 || x > P1 || y < Y0 || y > Y1) return false;
    g_typing = false;
    for (int i = 0; i < 4; ++i)
        if (gunBox(i).has(x, y)) return takeGun(kGuns[i]), true;
    for (const ToolRow& r : toolRows())
        if (r.tool >= 0 && r.b.has(x, y)) return chooseTool(r.tool), takeGun(TOOL_GUN), true;
    std::vector<Setting>& set = g_tools[g_tool].set;
    const std::vector<Box> b = settingBoxes(words().end);
    for (size_t i = 0; i < set.size(); ++i) {
        if (!b[i].has(x, y)) continue;
        Setting& s = set[i];
        if (s.kind == 'c') s.v = s.v > .5f ? 0.f : 1.f;
        else if (s.kind == 's') g_drag = int(i), slideTo(s, b[i], x);
        else if (s.kind == 'p') {
            const int n = int(split(s.unit, '|').size());
            s.v = float((int(s.v) + (x < b[i].x + b[i].w * .3f ? n - 1 : 1)) % n);
        } else if (s.kind == 'w') {  // the next click in the Weapons tab is for the tool
            turnTo(WEAPONS, g_cat[WEAPONS]);
            g_choosing = true;
        } else
            keyClick(s, b[i], x, y);
    }
    return true;
}
void panelDrag(float x, float y) {
    if (g_drag < 0) return;
    if (GetAsyncKeyState(VK_LBUTTON) >= 0 || g_drag >= int(g_tools[g_tool].set.size())) {
        g_drag = -1;
        return;
    }
    (void)y;
    slideTo(g_tools[g_tool].set[size_t(g_drag)], settingBoxes(0)[size_t(g_drag)], x);
}
void drawPanel(float mx, float my) {
    drawRect(P0 - .001f, kEdge, P1 - P0 + .003f, Y1 + .007f - kEdge, kBack);
    const char* const guns[] = {"Physics Weapon", "Gravity Weapon", "Tool Weapon", "Put Away"};
    float size = kText1;  // one size for all four, small enough for the longest on a narrow window
    for (int i = 0; i < 4; ++i) size = fitting(guns[i], size, gunBox(i).w - .004f, .0115f);
    for (int i = 0; i < 4; ++i) {
        const Box b = gunBox(i);
        const bool on = g_gun == kGuns[i] && i < 3, hot = b.has(mx, my);
        rect(b, on ? kOn : hot ? kHot : kPanel);
        if (on) drawRect(b.x, b.y + b.h - .0025f, b.w, .0025f, kSand);
        textMid(guns[i], b.x + b.w / 2, b, size, on || hot ? kText : kDim, 1, b.w);
    }
    for (const ToolRow& r : toolRows()) {
        const float size = std::min(kText2, r.b.h * .92f);
        if (r.tool < 0) {
            textMid(r.head, r.b.x, r.b, size, kDim, 0, r.b.w);
            const float at = r.b.x + textWide(r.head, size) + .005f;
            rule(at, r.b.y + r.b.h * .55f, r.b.x + r.b.w - at);
            continue;
        }
        const bool on = r.tool == g_tool, hot = r.b.has(mx, my);
        if (on || hot) rect(r.b, on ? kOn : kHot);
        if (on) drawRect(r.b.x, r.b.y, .0016f, r.b.h, kSand);
        textMid(g_tools[r.tool].name, r.b.x + .007f, r.b, size, kText, 0, r.b.w - .008f);
    }
    const Tool& t = g_tools[g_tool];
    const Words w = words();
    float y = kTop;
    text(t.name, kSet0, y - .004f, kBig, kText, 0, kSetW);
    y += .036f;
    for (const auto* l : {&w.about, &w.left, &w.right}) {
        for (const std::string& s : *l) {
            text(s, kSet0, y, kSmall, l == &w.about ? kText : kDim, 0, 1.f);
            y += kLine;
        }
        y += .005f;
    }
    if (!t.set.empty()) rule(kSet0, w.end - .012f, kSetW);
    const std::vector<Box> bs = settingBoxes(w.end);
    for (size_t i = 0; i < t.set.size(); ++i) {
        const Setting& s = t.set[i];
        const Box b = bs[i];
        const bool hot = b.has(mx, my);
        char n[60] = "";
        if (s.kind == 'c') {
            textMid(s.name, b.x + .002f, b, kSmall, s.v > .5f || hot ? kText : kDim, 0, b.w - toggleWide() - .008f);
            toggle(b.x + b.w - .002f, b, s.v > .5f);
            continue;
        }
        if (s.kind != 'k') text(s.name, b.x + .002f, b.y + .002f, kSmall, kText, 0, b.w * .75f);
        if (s.kind == 's') {
            snprintf(n, sizeof n, s.hi - s.lo > 24 || s.v == std::floor(s.v) ? "%.0f %s" : "%.1f %s", s.v, s.unit);
            text(n, b.x + b.w - .002f, b.y + .002f, kSmall, kText, 2, b.w);
            const Box r = barOf(b);
            drawRect(r.x, r.y + .0075f, r.w, .003f, kRule);
            drawRect(r.x, r.y + .0075f, r.w * slideAt(s), .003f, kSand);
            drawRect(r.x + r.w * slideAt(s) - .0022f, r.y, .0044f, r.h, hot || g_drag == int(i) ? kText : kDim);
        } else if (s.kind == 'p') {
            const Box r = {b.x + .002f, b.y + .022f, b.w - .004f, .022f};
            rect(r, hot ? kHot : kTile);
            textMid("<", r.x + .004f, r, kSmall, onHot(kDim, hot), 0, 1);
            textMid(">", r.x + r.w - .004f, r, kSmall, onHot(kDim, hot), 2, 1);
            textMid(split(s.unit, '|')[size_t(s.v)], r.x + r.w / 2, r, kSmall, kText, 1, r.w);
        } else if (s.kind == 'w') {
            const Item* const item = toGive();
            const Box r = {b.x + .002f, b.y + .022f, b.w - .004f, .022f};
            text(g_choosing ? "click one" : "choose", b.x + b.w - .002f, b.y + .002f, kSmall, kPink, 2, b.w);
            rect(r, g_choosing ? kOn : hot ? kHot : kTile);
            textMid(item ? item->name : "None yet", r.x + r.w / 2, r, kSmall, kText, 1, r.w);
        } else
            drawKeyRow(s, b, mx, my);
    }
}
