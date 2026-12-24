// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The tab Friends when you play alone: how playing together works, or the list of games; and at the top of it, always, what is going on.
// Included by serverlist.h, after menu.h's boxes and panel.h's text.
constexpr float kPart0 = kTop + kRowH * 4 + .004f, kPartW = X1 - X0 - kSide - .024f, kPartX = X0 + kSide + .006f, kStrip = .032f;
bool choosing() { return g_net.role() == net::OFF && !g_hostBy; }  // nothing goes on: the buttons to host and join are there
float statusHigh(const Status& s) { return s.head.empty() ? 0 : .036f + .024f * float(s.why.empty() ? 0 : wrapped(s.why, .019f, kPartW - .03f).size()) + (s.why.empty() ? 0 : .004f); }
float drawStatus(const Status& s, float y) {  // returns where the rest goes on
    if (s.head.empty()) return y;
    const float h = statusHigh(s);
    const uint32_t c = s.mood == 1 ? kYes : s.mood == 2 ? kCare : s.mood == 3 ? kNo : kText;
    drawRect(kPartX, y, kPartW, h, kPanel);
    drawRect(kPartX, y, .003f, h, c);
    text(s.head, kPartX + .012f, y + .007f, .022f, c, 0, kPartW - .02f);
    float at = y + .035f;
    if (!s.why.empty()) for (const std::string& l : wrapped(s.why, .019f, kPartW - .03f)) drawText(l.c_str(), kPartX + .012f, at, .019f, kText, 0), at += .024f;
    return y + h + .006f;
}
float partTop() { return kPart0 + statusHigh(status(GetTickCount64())) + (status(GetTickCount64()).head.empty() ? 0 : .006f); }  // under what went wrong last, if anything did
Box partBox(int i) { return {kPartX + i * kPartW / 2, partTop(), kPartW / 2 - kGap, kStrip - kGap}; }
bool guideClick(float x, float y) {
    if (g_tab != FRIENDS || !choosing()) return false;
    for (int i = 0; i < 2; ++i)
        if (partBox(i).has(x, y)) {
            if (g_guide != (i == 0)) g_guide = i == 0, keepFriends();
            return true;
        }
    return false;
}
void drawParts(float mx, float my) {
    static const char* const names[] = {"How To Play Together", "Games You Can Join"};
    for (int i = 0; i < 2; ++i) {
        sideRow(partBox(i), names[i], (i == 0) == g_guide, mx, my);
    }
}
void drawGuide() {
    static ULONGLONG again = 0;
    static bool network = false, vpn = false;
    const ULONGLONG t = GetTickCount64();
    if (t >= again)
    {
        const std::vector<uint32_t> a = myAddresses();
        network = !a.empty(), vpn = vpnSeen(a), again = t + 5000;
    }
    float y = partTop() + kStrip + .006f;
    const auto line = [&](const std::string& s, uint32_t c = kDim, float in = 0) { for (const std::string& l : wrapped(s, .0175f, kPartW - .014f - in)) if (y < kBottom - .02f) drawText(l.c_str(), kPartX + .004f + in, y, .0175f, c, 0), y += .0222f; };
    const auto head = [&](const char* s) { y += .004f; line(s, kText); };
    const bool relay = hasRelay();
    line(std::string("You all need: Rykers Mod ") + kModVersion + ", the same game version, and sandbox on (press * twice).");
    head("Host a game");
    line("1. Click Host A Game.   2. Paste the invite to your friends.   3. Stay in the game.", kDim, .008f);
    head("Join a friend");
    line("1. Copy the whole invite they sent.   2. Click Join With An Invite." + std::string(relay ? "   Or click their game in Games You Can Join." : ""), kDim, .008f);
    head("Who can join you");
    line("Same home: works by itself. If Windows asks about the network, click Allow.", kDim, .008f);
    if (relay) line("Anywhere else: your copy has a relay, so your friends only need the invite.", kDim, .008f);
    else {
        line("Anywhere else: one of these three.", kDim, .008f);
        line("- A VPN: all of you run Tailscale or Hamachi, in the same network there.", kDim, .014f);
        line("- Your own relay: only the host sets it up. relay= and relaykey= in Rykers\\multiplayer.txt.", kDim, .014f);
        line("- An open port: UDP " + std::to_string(g_port) + " in the host's router, and address= in that same file.", kDim, .014f);
    }
    head("Your PC now");
    const bool half = !relay && g_relay.empty() != g_relayKey.empty();
    line(std::string("Network: ") + (network ? "yes" : "NO") + "    Relay: " + (relay ? "set up" : half ? "HALF SET UP" : "not set up") + (relay ? "" : std::string("    VPN: ") + (vpn ? "yes" : "not seen") + "    Address: " + (g_public.empty() ? "not set" : publicSet() ? "set" : "NOT RIGHT")), network && !half && (relay || g_public.empty() || publicSet()) ? kYes : kNo, .008f);
    if (network && !relay) line(std::string("So now the people who can join are those in your home") + (vpn ? ", on your VPN" : "") + (publicSet() ? ", and anybody if your port is open." : vpn ? "." : ", and nobody else."), vpn || publicSet() ? kYes : kCare, .008f);
    line("Not sure? Click Test My Hosting: it checks without a friend.", kDim, .008f);
}
