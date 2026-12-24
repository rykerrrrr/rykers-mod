// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Playing together, in plain words: what is going on, what went wrong and what to do about it. Nothing here may fail without a line that says so.
// Included by peers.h in front of Host, Join, Leave. What the tab Friends draws of it is in coopguide.h.
enum Went { NOTHING_WRONG, HOST_FAILED, JOIN_FAILED, GAME_ENDED, TEST_FAILED, TEST_PASSED };
int g_went = NOTHING_WRONG;    // how the last try ended, until the next one
std::string g_why;             // and the line that goes with it
enum Trouble { NO_TROUBLE, HALF_RELAY, NOT_FOUND, NO_ANSWER, WRONG_KEY };
bool g_relayLost = false;      // its name led nowhere, so this game is hosted without it
ULONGLONG g_askSince = 0;      // the relay is being called since then
bool g_wasOpen = false;        // the room there was open once since Host was clicked
ULONGLONG g_joinSince = 0;
constexpr ULONGLONG kRelayWait = 8000, kTestFor = 10000;
// Test My Hosting: a pretend friend of our own knocks at our game, over the relay if there is one
enum { NO_TEST, TEST_OPENS, TEST_KNOCKS };
int g_test = NO_TEST;
std::unique_ptr<net::Net> g_probe;
ULONGLONG g_testAt = 0;
bool g_testRelay = false;

std::vector<uint32_t> myAddresses() {
    return net::ownAddresses();
}
bool vpnSeen(const std::vector<uint32_t>& v) {  // Tailscale gives 100.64 to 100.127, Hamachi 25: others look like any home network
    return std::any_of(v.begin(), v.end(), [](uint32_t a) { const uint32_t h = ntohl(a); return (h >> 22) == 0x191 || (h >> 24) == 25; });
}
bool ownRelay() { return !g_relay.empty() && !g_relayKey.empty(); }
bool hasRelay() { return ownRelay() || (!g_listName.empty() && !g_listHex.empty() && !g_hostKey.empty()); }
bool publicSet() { in_addr a{}; return !g_public.empty() && InetPtonA(AF_INET, g_public.c_str(), &a) == 1; }

void wrong(int went, const std::string& why) {
    g_went = went;
    g_why = why;
    logf("friends: %s: %s", went == HOST_FAILED ? "hosting failed" : went == JOIN_FAILED ? "joining failed" : went == TEST_FAILED ? "the hosting test failed" : went == TEST_PASSED ? "the hosting test passed" : "ended", why.c_str());
    const size_t cut = why.size() > 200 ? why.rfind(". ", 200) : std::string::npos;  // a message on the screen holds no more; the tab has all of it
    notify(cut == std::string::npos ? why.c_str() : why.substr(0, cut).c_str());
}
Trouble relayTrouble(ULONGLONG t) {  // of a host
    if (g_relayLost) return NOT_FOUND;
    if (!hasRelay() && g_relay.empty() != g_relayKey.empty()) return HALF_RELAY;
    if (g_net.room() == net::Net::REFUSED) return WRONG_KEY;
    return g_net.room() == net::Net::ASKING && (g_wasOpen || (g_askSince && t - g_askSince > kRelayWait)) ? NO_ANSWER : NO_TROUBLE;
}
std::string troubleText(Trouble w) {  // never a key, a name or an address: it is logged as well
    const bool own = ownRelay();
    switch (w) {
        case HALF_RELAY: return "Only one of relay= and relaykey= is filled in, in Rykers\\multiplayer.txt. Fill in both, then start the game again.";
        case NOT_FOUND: return own ? "Your relay can't be found. Check your internet and the line relay= in Rykers\\multiplayer.txt, then stop and host again." : "The relay can't be found. Check your internet, then stop and host again.";
        case NO_ANSWER: return own ? "Your relay doesn't answer. Is it running, and is its UDP port open on that server? It's asked again and again." : "The relay doesn't answer just now: it's off, full, or your internet is down. It's asked again and again.";
        case WRONG_KEY: return own ? "Your relay doesn't take your key. relaykey= in Rykers\\multiplayer.txt has to be the same as on the server." : "The relay doesn't take the key of your copy: " RYKERS_GET_NEWEST ".";
        default: return "";
    }
}
std::string whoCanJoin() {  // a host without a relay that works
    if (g_public.empty()) return "Only people on your network or VPN can join.";
    if (!publicSet()) return "Only people on your network or VPN can join: address= in Rykers\\multiplayer.txt isn't an address like 203.0.113.5.";
    const int port = g_net.port() ? g_net.port() : g_port;
    if (port != g_port) return "Port " + std::to_string(g_port) + " is in use on this PC, so this game is on port " + std::to_string(port) + ". The port you opened in your router doesn't lead here: close what uses it, then stop and host again.";
    return "People on your network or VPN can join. From elsewhere too, if UDP port " + std::to_string(port) + " is open in your router.";
}

struct Status { std::string head, why; int mood; };  // mood: 0 at work, 1 good, 2 good but look at it, 3 failed
Status status(ULONGLONG t) {
    if (g_test) return {"Testing your hosting...", "A pretend friend tries to join you. This takes a few seconds.", 0};
    if (g_hostBy) return {"Starting: looking for the relay...", "", 0};
    if (g_net.role() == net::HOSTING) {
        if (g_double) return {g_net.players() > 1 ? "Your double is here" : "Starting: your double is coming...", "Only you see it. To check that friends can join, use Test My Hosting.", g_net.players() > 1 ? 1 : 0};
        const Trouble w = relayTrouble(t);
        const bool open = g_net.room() == net::Net::OPEN_;
        const int friends = g_net.players() - 1;
        Status s{friends ? "Connected: " + std::to_string(friends) + (friends == 1 ? " friend" : " friends") : w ? "Waiting for friends, on your own network only" : "Waiting for friends", "", w ? 2 : 1};
        if (!friends && !w && g_net.room() == net::Net::ASKING) return {"Starting: calling the relay...", "", 0};
        s.why = w ? troubleText(w) + (friends ? "" : w == HALF_RELAY || !g_wasOpen ? " Until then only people on your network or VPN can join." : "") : open ? "Friends can join from anywhere. Click Copy Invite and send it to them." : whoCanJoin() + " Click Copy Invite and send it to them.";
        if (friends && !w) s.why.clear();
        if (!w && !open && !g_public.empty() && (!publicSet() || g_net.port() != g_port)) s.mood = 2, s.why = whoCanJoin();
        if (!g_net.turned.empty() && t - g_net.turnedAt < 90000) s.mood = 2, s.why = g_net.turned + ".";
        return s;
    }
    if (g_net.role() == net::JOINING) return {"Looking for your friend's game... " + std::to_string(t > g_joinSince ? (t - g_joinSince) / 1000 : 0) + " s", "It gives up after 20 seconds, and says why.", 0};
    if (g_net.role() == net::IN_GAME) {
        const std::string& n = g_net.peers[0].card.name;
        if (g_net.peers[0].silent) return {"Connected, but the host isn't answering", "They are loading, or the connection is gone. It waits 2 minutes for them.", 2};
        return {"Connected: you're in " + (n.empty() ? std::string("your friend's") : n + "'s") + " game", "", 1};
    }
    static const char* const heads[] = {"", "Hosting failed", "Joining failed", "Not connected any more", "The test failed", "The test passed"};
    return {heads[g_went], g_why, g_went == TEST_PASSED ? 1 : g_went == GAME_ENDED ? 2 : g_went ? 3 : 0};
}

// ---- What a friend gets: one text to paste ----
std::string inviteText() {  // the join code holds a secret of this one game and where to knock. Never a relay's key: a guest needs none
    if (g_net.role() != net::HOSTING) return "";
    const bool relay = g_net.room() != net::Net::NO_RELAY && !relayTrouble(GetTickCount64());
    return "Join my GTA VI sandbox (Rykers Mod " + std::string(kModVersion) + ").\r\n"
           "1. Start the game with the mod, load your story, then press * twice.\r\n"
           "2. Copy this whole message. Press Q, open the tab Friends, click Join With An Invite.\r\n" +
           (relay ? "" : publicSet() ? "" : "We have to be on the same network or VPN (Tailscale or Hamachi).\r\n") +
           "Whoever has this can join until I stop hosting, so don't post it in public.\r\n" + g_net.invite();
}
