// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// How the menu looks: its colours, text sizes and the few shapes every tab is made of. Included by menu.h, inside its namespace, before anything that draws.
//
// The idea: a quiet tool. Dark, plain lists, room between groups instead of a frame around each thing. One colour, the accent, and it means one
// thing: this is on, or this is the one you picked. A new tab takes its shapes from here (sideRow, listRow, button, toggle, pickMark, notice) and picks no colours
// of its own; then it follows when the player picks another menu colour (Options, Sandbox, Menu Colour).
//
// All colours of the menu and of what the mod writes on the screen stand in kPalettes, and nowhere else. The names below follow the one that is picked,
// so never keep a copy of one (no constexpr, no static table). kSand is the accent, whatever its colour: sand was the only one at first. kPink is the same, older still.
struct Palette {
    const char* name;  // as the button and Rykers\sandbox.txt say it
    uint32_t back;     // behind everything
    uint32_t panel;    // a field to write in, a bar's groove
    uint32_t tile;     // something to click
    uint32_t hot;      // the mouse is on it. In Purple it is a strong colour: only `text` can be read on it (onHot)
    uint32_t on;       // the one that is open, or picked
    uint32_t rule;     // a thin line between parts
    uint32_t idle;     // a switch that is off, a step not yet done
    uint32_t frame;    // around a box, the scroll bar
    uint32_t tip;      // under the name of what you point at
    uint32_t text, dim, quiet;           // what you click, what is said beside, what isn't there yet
    uint32_t accent, bright, ink, deep;  // on or picked; the same with the mouse on it; words on top of it; a dark one under light words
    uint32_t yes, care, no;              // fine, look out, wrong: only for how something is, never to decorate. Never close to the accent
};
constexpr Palette kPalettes[] = {
    // Purple: the first menu (before 4d0b5f2), same grounds and accent. Lighter than there: the words beside (was A89BBC, 3.6 to 1 on a picked row)
    {"Purple", 0x15101DE8u, 0x241B33FFu, 0x35284AFFu, 0x7A3FB0FFu, 0x5A3090FFu, 0x3A3150FFu, 0x5C4C78FFu, 0x6E5C8CFFu, 0x0E0A14FFu, 0xF2ECFAFFu, 0xC2B7D3FFu, 0x9A8DAEFFu, 0xD58CFFFFu, 0xE6B8FFFFu, 0x1C1126FFu, 0x8E41C8FFu, 0x86C98AFFu, 0xE8C35AFFu, 0xF58E80FFu},
    {"Sand", 0x16181BF2u, 0x202327FFu, 0x24272CFFu, 0x353A41FFu, 0x3D434BFFu, 0x33373DFFu, 0x4A5058FFu, 0x5A6069FFu, 0x0E0F11FFu, 0xEDEEF0FFu, 0xA3A8AFFFu, 0x888D95FFu, 0xE9B872FFu, 0xF4CB90FFu, 0x1B1712FFu, 0x7D5F33FFu, 0x86C98AFFu, 0xF7E84EFFu, 0xE5796BFFu},
    {"Blue", 0x141920F2u, 0x1D242EFFu, 0x212A36FFu, 0x30405AFFu, 0x384B68FFu, 0x2E3949FFu, 0x465368FFu, 0x566580FFu, 0x0C0F14FFu, 0xEDF0F4FFu, 0xAEB7C4FFu, 0x858F9EFFu, 0x7CB8FFFFu, 0xA9D1FFFFu, 0x10182AFFu, 0x2F5F9EFFu, 0x86C98AFFu, 0xE8C35AFFu, 0xEE8576FFu},
    // Green: more blue in it than `yes`, which is a yellow green here
    {"Green", 0x141A18F2u, 0x1D2623FFu, 0x212C28FFu, 0x2F423BFFu, 0x374D45FFu, 0x2D3A35FFu, 0x455750FFu, 0x556A62FFu, 0x0C100EFFu, 0xEDF1EFFFu, 0xAFBAB5FFu, 0x84928BFFu, 0x45D6AEFFu, 0x86E8CCFFu, 0x0C1F19FFu, 0x1F6B57FFu, 0xB4D867FFu, 0xF7CB55FFu, 0xEE8576FFu},
    // Red: towards pink, so `no` can be an orange that isn't it
    {"Red", 0x1C1517F2u, 0x291E21FFu, 0x302327FFu, 0x4C3239FFu, 0x5A3A42FFu, 0x433036FFu, 0x624A50FFu, 0x755B62FFu, 0x120D0EFFu, 0xF4EEEFFFu, 0xBBAEB1FFu, 0x988A8DFFu, 0xFF7288FFu, 0xFF9DADFFu, 0x2A0C12FFu, 0x96354AFFu, 0x86C98AFFu, 0xF2D35AFFu, 0xFFA05CFFu},
    {"Grey", 0x17181AF2u, 0x212224FFu, 0x26272AFFu, 0x393B3FFFu, 0x43464BFFu, 0x35373AFFu, 0x4E5156FFu, 0x5F6268FFu, 0x0E0F10FFu, 0xEEEFF0FFu, 0xB2B4B8FFu, 0x888A8EFFu, 0xDADDE2FFu, 0xF4F5F7FFu, 0x17181AFFu, 0x62666DFFu, 0x86C98AFFu, 0xE8C35AFFu, 0xEE8576FFu},
};
constexpr int kPaletteN = int(sizeof kPalettes / sizeof kPalettes[0]);
Palette g_palette = kPalettes[0];  // Purple for whoever never picked one
const uint32_t &kBack = g_palette.back, &kPanel = g_palette.panel, &kTile = g_palette.tile, &kHot = g_palette.hot, &kOn = g_palette.on, &kHead = g_palette.panel, &kRule = g_palette.rule, &kIdle = g_palette.idle, &kFrame = g_palette.frame, &kTip = g_palette.tip;
const uint32_t &kText = g_palette.text, &kDim = g_palette.dim, &kQuiet = g_palette.quiet, &kSand = g_palette.accent, &kPink = g_palette.accent, &kBright = g_palette.bright, &kInk = g_palette.ink, &kBlue = g_palette.deep;
const uint32_t &kYes = g_palette.yes, &kCare = g_palette.care, &kNo = g_palette.no;
const uint32_t kSign = 0xFFB43CE6u;  // the word SANDBOX over the game, in every menu colour: amber, as in the first menu. The accents get lost in the sky, purple and blue most
uint32_t thin(uint32_t c, uint32_t alpha) { return (c & 0xFFFFFF00u) | alpha; }  // the same colour, more or less see-through: 0 to 255
float lightOf(uint32_t c) {  // how light a colour is, as the eye sees it: 0 to 1
    const auto part = [](uint32_t v) { const float f = float(v & 255) / 255; return f <= .04045f ? f / 12.92f : std::pow((f + .055f) / 1.055f, 2.4f); };
    return .2126f * part(c >> 24) + .7152f * part(c >> 16) + .0722f * part(c >> 8);
}
uint32_t onHot(uint32_t c, bool hot) {  // words that aren't kText, on a tile that turns kHot under the mouse: as much lighter as it takes to read them there (4.5 to 1)
    if (!hot) return c;
    const float need = 4.6f * (lightOf(kHot) + .05f) - .05f;
    const auto mix = [&](int shift, float k) { return uint32_t(float(c >> shift & 255) * (1 - k) + float(kText >> shift & 255) * k + .5f) << shift; };
    for (int i = 0; i < 8; ++i) if (const uint32_t m = mix(24, i / 8.f) | mix(16, i / 8.f) | mix(8, i / 8.f) | (c & 255); lightOf(m) >= need) return m;
    return kText;
}
int paletteAt() { for (int i = 0; i < kPaletteN; ++i) if (g_palette.name == kPalettes[i].name) return i; return 0; }
void pickColour(int i) { g_palette = kPalettes[i % kPaletteN], keepSandbox(), notify((std::string("Menu colour: ") + g_palette.name).c_str()); }  // at once: the next frame has it
void readColour() {  // Rykers\sandbox.txt, colour=. Missing or unknown: Purple
    g_palette = kPalettes[0];
    char b[64];
    if (FILE* f = file(L"Rykers\\sandbox.txt", L"rb")) {
        while (fgets(b, sizeof b, f))
            if (!strncmp(b, "colour=", 7)) for (const Palette& p : kPalettes) if (const size_t n = strlen(p.name); !_strnicmp(b + 7, p.name, n) && uint8_t(b[7 + n]) <= 32) g_palette = p;
        fclose(f);
    }
}
const char* colourName() { return g_palette.name; }
constexpr float kBig = .0235f, kText1 = .0175f, kText2 = .0158f;  // a title, what you click, what is said beside. At 1080p: 25, 19 and 17 pixels

struct Box {
    float x, y, w, h;
    bool has(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
void rect(const Box& b, uint32_t c) { drawRect(b.x, b.y, b.w, b.h, c); }

// ViceHook writes in Segoe UI, weight 600; the letter is `size` high (of the window), its line begins at y (read in ViceHook.dll). So how wide a text is can be known:
// the letters' widths, in hundredths of the size.
constexpr uint8_t kLetters[95] = {27, 30, 44, 59, 56, 84, 72, 26, 33, 33, 43, 69, 24, 40, 24, 41, 56, 56, 56, 56, 58, 56, 56, 56, 56, 56, 24, 24, 69, 69, 69, 44, 95, 67, 60, 62, 72, 52, 50, 70, 74, 29, 40, 61, 49, 92, 77, 76, 58, 76, 62, 54, 55, 70, 64, 97, 62, 58, 59, 33, 40, 33, 69, 42,
                                    29, 52, 60, 47, 60, 53, 34, 60, 58, 26, 26, 52, 26, 89, 58, 60, 60, 60, 37, 43, 36, 58, 51, 76, 50, 51, 46, 33, 28, 33, 69};
float letterWide(char c) { const uint8_t u = uint8_t(c); return u >= 32 && u < 127 ? kLetters[u - 32] : u >= 0xC0 ? 62.f : 0.f; }  // 0: the rest of a longer letter (UTF-8)
float textWide(const std::string& s, float size) {
    float w = 0;
    for (char c : s) w += letterWide(c);
    return w * .01f * size / g_wide;
}
void text(const std::string& s, float x, float y, float size, uint32_t c, int align, float room) {  // room: cut off to fit
    if (textWide(s, size) <= room * 1.01f) return drawText(s.c_str(), x, y, size, c, align);
    float left = room - textWide("..", size);
    size_t n = 0;
    for (; n < s.size(); ++n) if ((left -= textWide(s.substr(n, 1), size)) < 0 && n >= 2) break;
    while (n && (uint8_t(s[n]) & 0xC0) == 0x80) --n;  // never in the middle of a letter
    while (n && s[n - 1] == ' ') --n;
    drawText((s.substr(0, n) + "..").c_str(), x, y, size, c, align);
}
float fitting(const std::string& s, float size, float room, float least) { return std::max(least, std::min(size, size * room / std::max(.001f, textWide(s, size)))); }  // a little smaller, if that makes it fit
void textMid(const std::string& s, float x, const Box& b, float size, uint32_t c, int align, float room) { text(s, x, b.y + b.h / 2 - size * .71f, size, c, align, room); }  // in the middle of its box: small letters and tall ones both look right there
std::vector<std::string> wrapped(const std::string& s, float size, float room) {
    std::vector<std::string> l(1);
    float at = 0;
    const float gap = textWide(" ", size);
    for (const std::string& w : split(s, ' ')) {
        const float wide = textWide(w, size);
        if (!l.back().empty() && at + gap + wide > room) l.emplace_back(), at = 0;
        at += (l.back().empty() ? 0 : gap) + wide;
        l.back() += (l.back().empty() ? "" : " ") + w;
    }
    return l;
}

// ---- The shapes ----
void rule(float x, float y, float w) { drawRect(x, y, w, .0012f, kRule); }
void sideRow(const Box& b, const std::string& s, bool on, float mx, float my) {  // one of several, down the side: nothing around those that aren't picked
    if (on || b.has(mx, my)) rect(b, on ? kOn : kHot);
    if (on) drawRect(b.x, b.y, .0016f, b.h, kSand);
    textMid(s, b.x + .007f, b, fitting(s, kText1, b.w - .009f, .0145f), on || b.has(mx, my) ? kText : kDim, 0, b.w - .009f);
}
void listRow(const Box& b, bool on, float mx, float my) {  // under anything in a list that can be clicked; what stands on it, its tab says
    rect(b, b.has(mx, my) ? kHot : on ? kOn : kTile);
    if (on) drawRect(b.x, b.y, .0016f, b.h, kSand);
}
enum Press { PLAIN, MAIN, RESTS };  // MAIN: the one thing to do here, never two of them in sight. RESTS: can't be pressed now
void button(const Box& b, const std::string& s, float mx, float my, Press how = PLAIN) {
    const bool hot = how != RESTS && b.has(mx, my);
    rect(b, how == MAIN ? hot ? kBright : kSand : how == RESTS ? kPanel : hot ? kHot : kOn);
    textMid(s, b.x + b.w / 2, b, std::min(kText1, b.h * .62f), how == MAIN ? kInk : how == RESTS ? kDim : kText, 1, b.w - .006f);
}
constexpr float kToggleH = .0165f;
float toggleWide() { return kToggleH * 1.8f / g_wide; }
void toggle(float right, const Box& b, bool on) {  // a switch, its right end at `right`: on has the accent, with the knob to the right. The words beside it say On or Off as well
    const float w = toggleWide(), h = kToggleH, x = right - w, y = b.y + (b.h - h) / 2, in = h * .16f, knob = h - in * 2;
    drawRect(x, y, w, h, on ? kSand : kIdle);
    drawRect(on ? x + w - (in + knob) / g_wide : x + in / g_wide, y + in, knob / g_wide, knob, on ? kInk : kDim);
}
void pickMark(const Box& b, bool on) {  // one of several that can be picked: a small square at the left, full when it is the one
    const float h = .0135f, w = h / g_wide, x = b.x + .007f, y = b.y + (b.h - h) / 2;
    drawRect(x, y, w, h, on ? kSand : kFrame);
    if (!on) drawRect(x + w * .16f, y + h * .16f, w * .68f, h * .68f, kTile);
}
// The six squares of Menu Colour, at the right end of its button: a click on one picks it, a click beside them the next one
constexpr float kSwatchW = .0102f;
Box swatch(const Box& b, int i) { return {b.x + b.w - .006f - kSwatchW * float(kPaletteN - i), b.y + (b.h - .013f) / 2, kSwatchW - .0014f, .013f}; }
void drawSwatches(const Box& b) {
    for (int i = 0; i < kPaletteN; ++i) {
        const Box s = swatch(b, i);
        rect(s, kPalettes[i].accent);
        if (i == paletteAt()) drawRect(s.x, s.y + s.h + .0025f, s.w, .0025f, kText);  // the picked one: a line under it
    }
}
int swatchAt(const Box& b, float x) {  // the next one: beside the squares
    for (int i = 0; i < kPaletteN; ++i) if (x >= swatch(b, i).x && x < swatch(b, i).x + kSwatchW) return i;
    return paletteAt() + 1;
}
float notice(float x, float y, float w, const std::string& s, uint32_t c = kDim) {  // some words over the full width, without a frame. Returns where the next goes
    for (const std::string& l : wrapped(s, kText2, w)) drawText(l.c_str(), x, y, kText2, c, 0), y += kText2 * 1.35f;
    return y + kText2 * .4f;
}
