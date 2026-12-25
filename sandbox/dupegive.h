// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Dupes for the friends in the same game: "Player 2 saved a dupe", and one given from game to game. Included by builds.h. The topic is S_DUPE (things.h).
//
// A dupe goes over in pieces, slowly beside everything else; who misses some asks for them again. What comes is a stranger's file: only so large, only so many,
// its sum has to be right, and then it goes through readDupe() like any other and is written anew. It lies in the tab Dupes and is never made by itself.
constexpr size_t kPiece = 980, kMostGiven = 150000;
enum : uint8_t { G_SAVED = 1, G_PIECE, G_ASK };
struct { uint32_t id = 0; std::string name, text; std::vector<uint8_t> due; std::vector<char> who; ULONGLONG next = 0, until = 0; int had = 0; } g_giving;  // who: friends that haven't got it yet
struct Coming { uint32_t id = 0, sum = 0; size_t size = 0; std::string name, text; std::vector<char> there; ULONGLONG heard = 0, ask = 0, last = 0, told = 0; int many = 0; uint32_t had = 0, saved = 0; bool whole = false; uint8_t life = 0; } g_coming[net::kSlots];
struct { uint32_t id = 0; std::string name; bool up = false; int left = 0; ULONGLONG next = 0; } g_tell;  // up: on the server too
constexpr size_t kMostFrom = kMostFiles - 100;  // files in the tab Dupes: from here on a friend's isn't kept, so there is always room for your own (kMostFiles)
constexpr int kMostOfOne = 20, kMostOfAll = 40;  // from one place, and from all friends, in one game of yours. Leaving and joining again starts neither anew
struct { uint32_t session = 0; int many = 0; } g_gotAll;
uint32_t sumOf(const std::string& s) { uint32_t h = 2166136261u; for (const char c : s) h = (h ^ uint8_t(c)) * 16777619u; return h; }
void putName(net::Out& o, const std::string& s) { o.put(uint8_t(std::min<size_t>(s.size(), 50))).bytes(s.data(), std::min<size_t>(s.size(), 50)); }
std::string getName(net::In& i) {
    char b[51] = "";
    const uint8_t n = i.get<uint8_t>();
    if (n > 50) return i.ok = false, "";
    i.bytes(b, n);
    return plain(b, 50, "Dupe");
}
bool canGive() { return together() && !g_double; }
void tellSaved(const std::string& name, bool up) {
    if (canGive()) g_tell.id = uint32_t(GetTickCount64()) | 1, g_tell.name = name, g_tell.up = up, g_tell.left = 3, g_tell.next = 0;
}
void giveDupe(const std::string& name) {
    if (!canGive()) return notify("Nobody is here to give it to");
    static ULONGLONG free_ = 0;  // a friend's game takes no more than one in ten seconds
    if (g_giving.id || GetTickCount64() < free_) return notify("One moment, you only just gave one");
    Dupe d;
    if (!loadDupe(name, &d)) return notify("That file isn't a build I can read");
    const std::string s = dupeText(d);
    if (s.size() > kMostGiven) return notify("That one is too large to give away like this");
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    g_giving.id = uint32_t(c.QuadPart) | 1, g_giving.name = plain(name, 50, "Dupe"), g_giving.text = s, g_giving.had = 0;
    g_giving.due.assign((s.size() + kPiece - 1) / kPiece, 1);
    g_giving.who.assign(net::kSlots, 0);
    for (int i = 0; i < net::kSlots; ++i) g_giving.who[size_t(i)] = g_net.peers[i].in && i != g_net.slot();
    g_giving.next = 0, g_giving.until = GetTickCount64() + 30000;
    free_ = GetTickCount64() + 12000;
    notify(("Giving " + g_giving.name + " to your friends...").c_str());
}
void giveTick(ULONGLONG t) {  // from thingsTick, so only while friends are there
    if (g_tell.left > 0 && t >= g_tell.next) {
        --g_tell.left, g_tell.next = t + 350;
        net::Out o;
        o.put(uint8_t(G_SAVED)).put(g_tell.id).put(uint8_t(g_tell.up));
        putName(o, g_tell.name);
        say(S_DUPE, o);
    }
    if (g_giving.id) {
        int left = 0;
        for (int i = 0; i < net::kSlots; ++i) left += g_giving.who[size_t(i)] && g_net.peers[i].in;
        if (!left || t > g_giving.until) {
            notify((g_giving.had ? g_giving.name + " is with " + (left ? "some of your friends, not all" : g_giving.had == 1 ? "your friend now" : "your friends now") : g_giving.name + " didn't get through").c_str());
            g_giving.id = 0, g_giving.text.clear();
        } else if (t >= g_giving.next) {
            const auto it = std::find(g_giving.due.begin(), g_giving.due.end(), 1);
            g_giving.next = t + 90;  // about 12 KB a second
            if (it != g_giving.due.end()) {
                const size_t n = size_t(it - g_giving.due.begin()), from = n * kPiece;
                *it = 0;
                net::Out o;
                o.put(uint8_t(G_PIECE)).put(g_giving.id).put(uint32_t(g_giving.text.size())).put(sumOf(g_giving.text)).put(uint16_t(n));
                putName(o, g_giving.name);
                o.bytes(g_giving.text.data() + from, std::min(kPiece, g_giving.text.size() - from));
                say(S_DUPE, o);
                g_giving.until = t + 12000;
            }
        }
    }
    if (g_gotAll.session != g_session) {  // another game: everything from the start
        g_gotAll = {g_session, 0};
        for (Coming& c : g_coming) c = Coming{};
    }
    for (int i = 0; i < net::kSlots; ++i) {
        Coming& c = g_coming[i];
        if (c.life != g_net.peers[i].life) {  // somebody else, or the same one again: what was counted stays
            const ULONGLONG last = c.last, told = c.told;
            const int many = c.many;
            c = Coming{}, c.life = g_net.peers[i].life, c.last = last, c.told = told, c.many = many;
        }
        if (!c.id || t < c.ask) continue;
        if (t - c.heard > 15000) { c.id = 0, c.text.clear(); continue; }
        c.ask = t + 700;
        net::Out o;  // what is missing; nothing: it's all there
        o.put(uint8_t(G_ASK)).put(c.id);
        for (size_t k = 0, n = 0; k < c.there.size() && n < 300; ++k) if (!c.there[k]) o.put(uint16_t(k)), ++n;
        say(S_DUPE, o);
        if (c.whole && t - c.heard > 2500) c.id = 0;  // said often enough
    }
}
void gotDupe(int from, Coming& c) {
    const std::string who = plain(nameOf(from), 24, "A friend");
    Dupe d;
    const bool good = sumOf(c.text) == c.sum && readDupe(c.text, &d);
    c.text.clear(), c.text.shrink_to_fit();
    if (!good) return logf("dupes: player %d's can't be read, %zu bytes", from + 1, c.size), notify((who + " gives you a dupe, but it can't be read here").c_str());
    listBuilds();
    d.by = who, d.id = 0, d.when = 0, d.name = fileName(c.name);
    if (g_saved.size() >= kMostFrom || !keepFile(d.name, dupeText(d))) return notify((who + " gives you a dupe, but there's no room for it in your tab Dupes").c_str());
    listBuilds();
    sounds::play(sounds::CHIRP);
    logf("dupes: one from player %d, %zu things, %d not on the menu", from + 1, d.things.size(), d.out);
    notify((who + " gives you a dupe: " + d.name + ". It's in your tab Dupes" + (d.out ? ". " + std::to_string(d.out) + (d.out == 1 ? " of its parts isn't" : " of its parts aren't") + " in your menu yet" : "")).c_str());
}
bool hearDupe(int from, net::In in, ULONGLONG t) {
    const uint8_t what = in.get<uint8_t>();
    const uint32_t id = in.get<uint32_t>();
    if (!in.ok || !id || from < 0 || from >= net::kSlots) return false;
    Coming& c = g_coming[from];
    if (what == G_SAVED) {
        const bool up = in.get<uint8_t>() != 0;
        const std::string name = getName(in);
        if (!in.ok) return false;
        if (id == c.saved || t < c.told) return true;
        c.saved = id, c.told = t + 5000;
        const bool there = up && cloudState() != CLOUD_NONE;
        if (there) cloudRefresh();
        notify((plain(nameOf(from), 24, "A friend") + " saved a dupe: " + name + (there ? ". It's in your tab Dupes in a moment" : "")).c_str());
        return true;
    }
    if (what == G_ASK) {
        if (id != g_giving.id) return true;
        if (!in.n) {
            if (g_giving.who[size_t(from)]) g_giving.who[size_t(from)] = 0, ++g_giving.had;
            return true;
        }
        while (in.n) {
            const uint16_t k = in.get<uint16_t>();
            if (!in.ok || k >= g_giving.due.size()) return false;
            g_giving.due[k] = 1;
        }
        return true;
    }
    if (what != G_PIECE) return true;
    const uint32_t size_ = in.get<uint32_t>(), sum = in.get<uint32_t>();
    const uint16_t n = in.get<uint16_t>();
    const std::string name = getName(in);
    if (!in.ok || !size_ || size_ > kMostGiven || n * kPiece >= size_ || in.n != std::min<size_t>(kPiece, size_ - n * kPiece)) return false;
    if (id == c.had) return c.id = id, c.whole = true, c.heard = t, true;  // it didn't hear that it's all there
    if (id != c.id) {
        if (c.id && !c.whole && t - c.heard < 5000) return true;  // one after the other
        if ((c.last && t - c.last < 10000) || c.many >= kMostOfOne || g_gotAll.many >= kMostOfAll) return true;  // not more often than that, and not more in one game
        c.id = id, c.sum = sum, c.size = size_, c.name = name, c.whole = false, c.last = t, ++c.many, ++g_gotAll.many, c.ask = t + 2500;
        c.text.assign(size_, 0), c.there.assign((size_ + kPiece - 1) / kPiece, 0);
    }
    if (c.whole || sum != c.sum || size_ != c.size) return true;
    c.heard = t;
    if (c.ask < t + 600) c.ask = t + 600;
    if (!c.there[n]) in.bytes(&c.text[n * kPiece], in.n), c.there[n] = 1;
    if (std::find(c.there.begin(), c.there.end(), 0) != c.there.end()) return true;
    c.whole = true, c.had = id, c.ask = 0;
    gotDupe(from, c);
    return true;
}
