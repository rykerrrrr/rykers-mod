// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Friends: the connection. Knows nothing of the game, so test\net.cpp can run several in one program.
//
// UDP, read and written on the game's own frame: nothing waits, no thread. Everybody talks to the host only; the host passes on what the
// others need and sets the time and the weather. A socket is open only between Host or Join and Leave.
//
// The join code holds the host's addresses, the port and a secret that is new each time somebody hosts. Every packet is sealed with that secret
// (AES-GCM, Windows' own): whoever hasn't got the code can neither read nor send anything, and gets no answer. A packet:
//   'R' 'K', who sent it (8 bytes, random for each host and join), a counter (4), the sealed part, its seal (16)
// The first 12 of those are the nonce: never the same twice. Old packets sent again are thrown away (Window). Nobody is let in before they have
// sent back a number the host made for them, so an old "let me in" is no use either.
//
// With a relay (relay\relay.py on somebody's server) nobody needs a way in: host and friends all call the relay, and it passes the sealed packets on
// in a wrapper of its own. It knows the room only by a number made from the secret. Opening a room takes the relay's key, which only a host needs.
//
// What comes in is from a friend's game, not from ours: every length and number is checked here, and the game never gets one that isn't.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <bcrypt.h>
#include <windows.h>
#include <cmath>
#include <functional>
#include <new>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <array>
#include <string>
#include <vector>
#include "edition.h"  // what is in this build: the edition, maps, co-op
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "bcrypt.lib")

namespace net {
constexpr int kSlots = 8, kPlayers = 4;  // what it can carry, and how many may be in now (the host counts as one)
constexpr uint8_t kVersion = 6;          // another one can't join (6: Area A, S_AREA)
constexpr uint16_t kPort = 31797;        // if it is taken, one of the next nine
constexpr uint16_t kRelayPort = 31798;
constexpr size_t kMostLook = 48, kKey = 12, kName = 16, kMostPacket = 1200, kMostData = 1130;
constexpr ULONGLONG kStep = 50, kCardEvery = 2000, kKnock = 400, kJoinFor = 20000;
constexpr ULONGLONG kQuiet = 120000, kSilent = 8000;  // no word for this long: out, and: the others are told to wait. A game that loads or is paused says nothing for a minute and more
// What is spawned (things.h) may take this much a second, each player. The host passes everybody's on to everybody else, so with four it is less: about 100 000 a second
// leave a host with three friends, which a slow line (1 Mbit up) still carries. dataCap: more than this from one friend isn't passed on.
inline float dataBudget(int players, bool host) { return players < 4 ? 22000.f : host ? 13000.f : 8500.f; }
inline size_t dataCap(int players) { return players < 4 ? 60000 : 27000; }

enum : uint16_t { LIMP = 1, DRIVING = 2, SWIMMING = 4, IN_AIR = 8, DEAD = 16, AWAY = 32, ANIMAL = 64, SITTING = 128, FLYING = 256 };  // AWAY: loading, or no body to show
struct State { uint32_t ms = 0; float at[3] = {}, speed[3] = {}, heading = 0; uint16_t flags = 0;
    uint8_t who = 255, slot = 0; int8_t seat = 0;  // DRIVING, SITTING: in or on which shared thing (things.h), and where: the seat, or how far from the middle in 2 cm
    uint32_t weapon = 0;
    uint8_t emote = 0;     // emotes.h: which of its list, or 0
    uint8_t size = 0; };   // resize.h: 0 as they are, or 1 to 255 for 0.2 to 10 times
struct Card {  // who it is and what they wear: the game's own 12-byte keys
    std::string name;
    uint8_t body = 0;  // 0 Jason's, 1 Lucia's
    std::vector<uint8_t> look;
    uint64_t pill = 0;  // the animal they are, or 0
    bool operator==(const Card& o) const { return name == o.name && body == o.body && look == o.look && pill == o.pill; }
};
struct World { uint8_t hour = 0, minute = 0, second = 0, stopped = 0; uint32_t weather = 0; };

// ---- Putting numbers into a packet and taking them out ----
struct Out {
    std::vector<uint8_t> b;
    template <typename T> Out& put(T v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); b.insert(b.end(), p, p + sizeof v); return *this; }
    Out& bytes(const void* p, size_t n) { const auto* q = static_cast<const uint8_t*>(p); b.insert(b.end(), q, q + n); return *this; }
};
struct In {  // past the end: zeros, and ok is false
    const uint8_t* p; size_t n; bool ok = true;
    template <typename T> T get() { T v{}; if (n < sizeof v) { ok = false; n = 0; return v; } memcpy(&v, p, sizeof v); p += sizeof v; n -= sizeof v; return v; }
    bool bytes(void* to, size_t k) { if (n < k) { ok = false; n = 0; return false; } memcpy(to, p, k); p += k; n -= k; return true; }
};
inline std::string cleanName(const std::string& s) {  // plain letters only
    std::string r;
    for (const char c : s) if (c >= 32 && c < 127 && c != '%' && c != '~' && c != '<' && c != '>' && r.size() < kName) r += c;
    while (!r.empty() && r.back() == ' ') r.pop_back();
    while (!r.empty() && r[0] == ' ') r.erase(0, 1);
    return r;
}
inline void putState(Out& o, const State& s) {
    o.put(s.ms);
    for (const float v : s.at) o.put(v);
    for (const float v : s.speed) o.put(int16_t(std::max(-320.f, std::min(320.f, v)) * 100));
    o.put(int16_t(std::remainder(s.heading, 6.2831853f) * 10000)).put(s.flags).put(s.who).put(s.slot).put(s.seat).put(s.weapon).put(s.emote).put(s.size);
}
inline bool getState(In& i, State* s) {
    s->ms = i.get<uint32_t>();
    for (float& v : s->at) { v = i.get<float>(); if (!std::isfinite(v) || std::fabs(v) > 30000.f) i.ok = false; }
    for (float& v : s->speed) v = i.get<int16_t>() / 100.f;
    s->heading = i.get<int16_t>() / 10000.f;
    s->flags = i.get<uint16_t>();
    s->who = i.get<uint8_t>();
    s->slot = i.get<uint8_t>();
    s->seat = i.get<int8_t>();
    s->weapon = i.get<uint32_t>();
    s->emote = i.get<uint8_t>();
    s->size = i.get<uint8_t>();
    return i.ok;
}
inline void putCard(Out& o, const Card& c) {
    const std::string n = cleanName(c.name);
    const size_t keys = std::min(c.look.size() / kKey, kMostLook);
    o.put(uint8_t(n.size())).bytes(n.data(), n.size()).put(c.body).put(c.pill).put(uint8_t(keys)).bytes(c.look.data(), keys * kKey);
}
inline bool getCard(In& i, Card* c) {
    char n[256];
    const size_t len = i.get<uint8_t>();
    if (len > kName || !i.bytes(n, len)) return false;
    c->name = cleanName(std::string(n, len));
    c->body = i.get<uint8_t>();
    c->pill = i.get<uint64_t>();
    const size_t keys = i.get<uint8_t>();
    if (!i.ok || c->body > 1 || keys > kMostLook) return false;
    c->look.resize(keys * kKey);
    return i.bytes(c->look.data(), c->look.size());
}

// ---- The seal ----
class Seal {
public:
    ~Seal() { drop(); }
    void drop() {
        if (key_) BCryptDestroyKey(key_);
        if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
        key_ = nullptr;
        alg_ = nullptr;
    }
    bool set(const uint8_t secret[16]) {  // the key is made from the secret and from what it is for
        drop();
        uint8_t hash[32], text[40] = "Rykers mod, friends";
        memcpy(text + 24, secret, 16);
        BCRYPT_ALG_HANDLE h = nullptr;
        bool ok = !BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        ok = ok && !BCryptHash(h, nullptr, 0, text, sizeof text, hash, sizeof hash);
        if (h) BCryptCloseAlgorithmProvider(h, 0);
        ok = ok && !BCryptOpenAlgorithmProvider(&alg_, BCRYPT_AES_ALGORITHM, nullptr, 0);
        ok = ok && !BCryptSetProperty(alg_, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)), sizeof BCRYPT_CHAIN_MODE_GCM, 0);
        ok = ok && !BCryptGenerateSymmetricKey(alg_, &key_, nullptr, 0, hash, sizeof hash, 0);
        SecureZeroMemory(hash, sizeof hash);
        SecureZeroMemory(text, sizeof text);
        if (!ok) drop();
        return ok;
    }
    std::vector<uint8_t> close(const uint8_t nonce[12], const std::vector<uint8_t>& plain) const { return run(true, nonce, plain.data(), plain.size(), nullptr); }
    bool open(const uint8_t* p, size_t n, std::vector<uint8_t>* plain) const {  // a whole packet
        if (n < 2 + 12 + 1 + 16 || n > kMostPacket || p[0] != 'R' || p[1] != 'K') return false;
        bool good = false;
        *plain = run(false, p + 2, p + 14, n - 30, &good, p + n - 16);
        return good;
    }

private:
    std::vector<uint8_t> run(bool sealing, const uint8_t nonce[12], const uint8_t* in, size_t n, bool* good, const uint8_t* tagIn = nullptr) const {
        uint8_t head[14] = {'R', 'K'}, tag[16] = {};
        memcpy(head + 2, nonce, 12);
        if (tagIn) memcpy(tag, tagIn, 16);
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO m;
        BCRYPT_INIT_AUTH_MODE_INFO(m);
        m.pbNonce = head + 2;
        m.cbNonce = 12;
        m.pbAuthData = head;
        m.cbAuthData = sizeof head;
        m.pbTag = tag;
        m.cbTag = sizeof tag;
        std::vector<uint8_t> o(sealing ? 14 + n + 16 : n);
        ULONG done = 0;
        uint8_t* const to = o.data() + (sealing ? 14 : 0);
        const NTSTATUS r = !key_ ? -1 : sealing ? BCryptEncrypt(key_, const_cast<PUCHAR>(in), ULONG(n), &m, nullptr, 0, to, ULONG(n), &done, 0)
                                                : BCryptDecrypt(key_, const_cast<PUCHAR>(in), ULONG(n), &m, nullptr, 0, to, ULONG(n), &done, 0);
        if (good) *good = !r && done == n;
        if (r || done != n) return {};
        if (sealing) {
            memcpy(o.data(), head, sizeof head);
            memcpy(o.data() + 14 + n, tag, sizeof tag);
        }
        return o;
    }
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_KEY_HANDLE key_ = nullptr;
};
inline bool hashOf(const void* key, size_t nKey, const void* p, size_t n, uint8_t out[32]) {  // SHA-256, or HMAC with it when there is a key
    BCRYPT_ALG_HANDLE h = nullptr;
    bool ok = !BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, nKey ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0);
    ok = ok && !BCryptHash(h, static_cast<PUCHAR>(const_cast<void*>(key)), ULONG(nKey), static_cast<PUCHAR>(const_cast<void*>(p)), ULONG(n), out, 32);
    if (h) BCryptCloseAlgorithmProvider(h, 0);
    return ok;
}
inline bool randomBytes(void* p, size_t n) { return !BCryptGenRandom(nullptr, static_cast<PUCHAR>(p), ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG); }
struct Window {  // which counters of a sender came in already: each counts once, and one far behind the newest not at all
    uint32_t top = 0;
    uint64_t seen = 0;
    bool fresh(uint32_t c) {
        if (!c) return false;
        if (c > top) {
            const uint32_t d = c - top;
            seen = d >= 64 ? 1 : (seen << d) | 1;
            top = c;
            return true;
        }
        const uint32_t d = top - c;
        if (d >= 64 || ((seen >> d) & 1)) return false;
        seen |= 1ull << d;
        return true;
    }
};

// ---- The join code ----
struct Invite { uint16_t port = 0; std::vector<uint32_t> to; uint8_t secret[16] = {}; uint32_t relay = 0; uint16_t relayPort = 0; };  // addresses as the network has them; relay 0: none
constexpr char kLetters[] = "ABCDEFGHJKMNPQRSTUVWXYZ023456789";  // no I, L, O or 1... and 32 of them
static_assert(sizeof kLetters == 33, "five bits a letter");
constexpr char kStart[] = "RYKERS-";
inline uint32_t sum(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u; return h; }
inline std::string writeInvite(const Invite& v, uint8_t version = kVersion) {
    Out o;
    o.put(version).put(v.port).put(uint8_t(v.to.size()));
    for (const uint32_t a : v.to) o.put(a);
    o.put(v.relay).put(v.relayPort).bytes(v.secret, 16);
    o.put(sum(o.b.data(), o.b.size()));
    std::string s = kStart;
    uint32_t bits = 0, have = 0;
    for (const uint8_t b : o.b) {
        bits = (bits << 8) | b;
        for (have += 8; have >= 5;) s += kLetters[(bits >> (have -= 5)) & 31];
    }
    if (have) s += kLetters[(bits << (5 - have)) & 31];
    return s;
}
inline const char* readInvite(const std::string& text, Invite* v) {  // null: it is one. Anything may stand before and after it
    std::string t;
    for (const char c : text) t += char(toupper(uint8_t(c)));
    const size_t at = t.rfind(kStart);
    if (at == std::string::npos) return "There's no invite on your clipboard. Copy the whole message your friend sent you, then click again";
    std::vector<uint8_t> b;
    uint32_t bits = 0, have = 0;
    for (size_t i = at + sizeof kStart - 1; i < t.size() && b.size() < 200; ++i) {
        const char* const l = t[i] ? strchr(kLetters, t[i]) : nullptr;
        if (!l) break;
        bits = (bits << 5) | uint32_t(l - kLetters);
        if ((have += 5) >= 8) b.push_back(uint8_t(bits >> (have -= 8)));
    }
    const char* const kBroken = "That invite isn't complete. Copy the whole message and try again";
    const char* const kOther = b.empty() || b[0] == kVersion ? kBroken : b[0] < kVersion ? "That invite is from an older version of the mod. Your friend needs the newest one, then send a new invite"
                                                                                           : "That invite is from a newer version of the mod. You need the newest one: " RYKERS_GET_NEWEST;
    if (b.size() < 4) return kBroken;
    In i{b.data(), b.size()};
    const uint8_t version = i.get<uint8_t>();
    v->port = i.get<uint16_t>();
    const size_t n = i.get<uint8_t>(), whole = 4 + n * 4 + 6 + 16 + 4;
    uint32_t check = 0;
    if (b.size() < whole) return kOther;  // another version's code may be put together differently
    memcpy(&check, b.data() + whole - 4, 4);
    if (check != sum(b.data(), whole - 4)) return kOther;
    if (version != kVersion) return kOther;
    v->to.clear();
    for (size_t k = 0; k < n; ++k) v->to.push_back(i.get<uint32_t>());
    v->relay = i.get<uint32_t>();
    v->relayPort = i.get<uint16_t>();
    i.bytes(v->secret, 16);
    return (n || v->relay) && n <= 8 && v->port && (!v->relay || v->relayPort) ? nullptr : kBroken;
}
inline std::vector<uint32_t> ownAddresses() {  // of this computer: those with a way out first, then the others (a VPN has none)
    std::vector<uint32_t> v;
    ULONG size = 32768;
    std::vector<uint8_t> b(size);
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG r = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(b.data()), &size);
    if (r == ERROR_BUFFER_OVERFLOW) {
        b.resize(size);
        r = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(b.data()), &size);
    }
    if (r) return v;
    for (int way = 0; way < 2; ++way)
        for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(b.data()); a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || (a->FirstGatewayAddress != nullptr) == (way != 0)) continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
                const uint32_t ip = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr, h = ntohl(ip);
                if ((h >> 24) == 127 || (h >> 16) == 0xA9FE || !h || v.size() >= 6) continue;  // itself, or an address it made up
                v.push_back(ip);
            }
        }
    return v;
}

inline bool atHome(uint32_t ip) {  // an address that says nothing to the world outside: a home's, or a VPN's
    const uint32_t h = ntohl(ip);
    return (h >> 24) == 10 || (h >> 20) == 0xAC1 || (h >> 16) == 0xC0A8 || (h >> 22) == 0x191 || (h >> 24) == 127;
}
class Lookup {  // the address behind a name, without waiting for it: Windows asks, we look in now and then
    struct Request {  // on the heap: if a cancelled lookup never settles, Windows keeps writing into it after this object is gone
        OVERLAPPED over{};
        HANDLE cancel = nullptr;
        ADDRINFOEXW* found = nullptr;
    };
public:
    ~Lookup() { stop(); }
    void ask(const std::string& name) {
        stop();
        if (stuck_ || !kCoop) return;  // edition.h
        result_ = 0;
        waiting_ = false;
        WSADATA w;
        if (!wsa_ && WSAStartup(MAKEWORD(2, 2), &w)) return;
        wsa_ = true;
        std::wstring n(name.begin(), name.end());
        ADDRINFOEXW hints{};
        hints.ai_family = AF_INET;
        req_ = new (std::nothrow) Request();
        if (!req_) { WSACleanup(); wsa_ = false; return; }
        req_->over.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!req_->over.hEvent) {  // no event: no lookup to wait for, just as if the name led nowhere
            delete req_;
            req_ = nullptr;
            WSACleanup();
            wsa_ = false;
            return;
        }
        const int r = GetAddrInfoExW(n.c_str(), nullptr, NS_DNS, nullptr, &hints, &req_->found, nullptr, &req_->over, nullptr, &req_->cancel);
        waiting_ = r == WSA_IO_PENDING;
        result_ = waiting_ ? 0 : take(r, &req_->found);
    }
    bool ready(uint32_t* ip) {  // true: it is settled, *ip 0 when there is none
        if (stuck_) return false;
        if (waiting_) {
            if (WaitForSingleObject(req_->over.hEvent, 0) != WAIT_OBJECT_0) return false;
            waiting_ = false;
            result_ = take(GetAddrInfoExOverlappedResult(&req_->over), &req_->found);
        }
        *ip = result_;
        return true;
    }
    void stop() {
        if (stuck_) return;
        if (req_) {
            if (waiting_) {
                GetAddrInfoExCancel(&req_->cancel);
                if (WaitForSingleObject(req_->over.hEvent, kSettleWait) != WAIT_OBJECT_0) {
                    stuck_ = true;  // still pending: never free or reuse what Windows is writing into
                    req_ = nullptr;  // and keep the request, its event and the Winsock start alive for Windows
                    wsa_ = false;
                    waiting_ = false;
                    return;
                }
                waiting_ = false;
                take(GetAddrInfoExOverlappedResult(&req_->over), &req_->found);
            }
            if (req_->over.hEvent) CloseHandle(req_->over.hEvent);
            delete req_;
            req_ = nullptr;
        }
        if (wsa_) WSACleanup();
        wsa_ = false;
        result_ = 0;
    }

private:
    static constexpr DWORD kSettleWait = 3000;  // ms: a cancelled lookup gets this long to let go of its request
    uint32_t take(int r, ADDRINFOEXW** found) {
        uint32_t ip = 0;
        if (!r && found && *found) for (ADDRINFOEXW* a = *found; a && !ip; a = a->ai_next) if (a->ai_family == AF_INET) ip = reinterpret_cast<sockaddr_in*>(a->ai_addr)->sin_addr.s_addr;
        if (found && *found) FreeAddrInfoExW(*found), *found = nullptr;
        return ip;
    }
    Request* req_ = nullptr;
    uint32_t result_ = 0;
    bool waiting_ = false, wsa_ = false, stuck_ = false;
};

}  // namespace net
#include "games.h"
namespace net {
// ---- One player's end of it ----
struct Where { sockaddr_in at{}; bool relay = false; uint8_t number = 0; };  // straight there, or over the relay; a host tells friends apart by their number
enum Role { OFF, HOSTING, JOINING, IN_GAME };
struct Peer {
    bool in = false, hasState = false, silent = false;
    uint8_t life = 0;     // another one for each player who takes this place
    Card card;
    uint32_t cards = 0;   // goes up each time the card is another one
    State state;
    ULONGLONG heard = 0;  // when the last state came in
    // what only the host knows
    uint64_t id = 0;
    uint64_t self = 0;    // whose copy of the mod it is (Net::me): 0 when they didn't say
    Where at;
    Window window;
    size_t bytes = 0;     // of data this second
    ULONGLONG second = 0;
    uint32_t first = 0, got = 0;  // their packets: the first one's counter, and how many came
};
struct Traffic { uint64_t out = 0, in = 0, packetsOut = 0, packetsIn = 0; size_t biggest = 0; };  // bytes as they travel, with the wrappers of the relay and the network
struct Heard { int from; uint8_t topic; std::vector<uint8_t> b; };  // data of things.h
class Net {
public:
    uint8_t me[16] = {};  // a secret of this PC, from the owner before join(). The host gets eight bytes made of it and the join code's secret, other ones in each game
    State mine;    // these three are filled in by the owner, each frame
    Card card;
    World world;   // the host's; for a friend: what the host has (worldAt: when it came in)
    ULONGLONG worldAt = 0;
    Peer peers[kSlots];  // everybody but you; the host is 0
    std::vector<std::string> said;  // for the player, in the order it happened
    std::vector<std::string> notes; // for the log: what became of the connection. Never an address or a code
    Traffic traffic;                // since host() or join()
    uint32_t gameBuild = 0;
    std::string modVersion, vodka;  // for the list
    uint32_t relayIp = 0;     // set before host(): the relay to open a room at, and its key
    uint16_t relayPort = kRelayPort;
    std::string relayKey, listHex;  // listHex: the list's key, for who hosts with the friends' key
    enum Room { NO_RELAY, ASKING, OPEN_, REFUSED };
    Room room() const { return room_; }  // a host's room at the relay. REFUSED: it answers, but not to this key; ASKING for long: it isn't there
    bool listed = false;      // a host whose room is open: on the list of games, under card.name
    std::string password;     // asked of who joins from there; the join code works without
    std::string turned;       // a host: why the last friend who knocked wasn't let in, and when
    ULONGLONG turnedAt = 0;
    uint16_t port() const { return my_.port; }  // a host's: the one it got
    int roomPing() const { return roomPing_; }
    bool overRelay() const { return role_ == IN_GAME && host_.relay; }
    bool answered() const { return role_ == JOINING && challenged_; }  // a host asked us for its number: it is there
    int dropped = 0;  // packets thrown away
    // sixmjoin.h: two games may open the same room at once, and the relay gives it to whoever asked last. A host with a rank says so into the room
    // every few seconds; the other host hears it (rival*) and one of them steps down. 0: not said (Host A Game)
    uint64_t rank = 0, rivalRank = 0;
    int rivalPlayers = 0;
    ULONGLONG rivalAt = 0, backAt = 0;  // backAt: our own word came back, so the room is ours just now
    uint8_t refused = 0;  // why the last join was turned away: 1 full, 2 another mod version, 3 another game build, or 0
    std::vector<Heard> heard;                // data from the others; the owner takes it out each frame
    std::function<void(uint8_t, const std::vector<uint8_t>&)> echo;  // is told what say() sends
    // Data for everybody. It may get lost or come twice or out of order: who uses it says it again.
    void say(uint8_t topic, const std::vector<uint8_t>& b) {
        if ((role_ != HOSTING && role_ != IN_GAME) || b.size() > kMostData) return;
        if (echo) echo(topic, b);
        pass(slot_, topic, b.data(), b.size());
    }

    void sayTo(int to, uint8_t topic, const std::vector<uint8_t>& b) {  // a host, to one friend only (coop.h)
        if (role_ != HOSTING || to < 1 || to >= kSlots || !peers[to].in || b.size() > kMostData) return;
        Out o;
        o.put(uint8_t(DATA)).put(uint8_t(0)).put(topic).bytes(b.data(), b.size());
        send(peers[to].at, o);
    }

    Net() = default;
    Net(const Net&) = delete;
    ~Net() { leave(); if (wsa_) WSACleanup(); }
    Role role() const { return role_; }
    int slot() const { return slot_; }
    uint16_t door() const { return door_; }  // the port a friend last joined from
    const std::string& invite() const { return invite_; }
    int players() const { int n = role_ == HOSTING || role_ == IN_GAME; for (const Peer& p : peers) n += p.in; return n; }
    ULONGLONG quiet(ULONGLONG now) const { return role_ == IN_GAME ? now - hostHeard_ : 0; }

    const char* host(uint16_t port, const std::vector<uint32_t>& addresses, bool alone = false, const uint8_t* secret = nullptr) {  // null: hosting, and invite() is the code. alone: for this computer only. secret: a room all agree on (sixmjoin.h)
        leave();
        if (addresses.empty() && !relayIp) return "This PC isn't on a network. Connect it to Wi-Fi or a cable, then try again";
        Invite v;
        v.to = addresses;
        if (v.to.size() > 8) v.to.resize(8);
        if (!alone && relayIp && !relayKey.empty()) v.relay = relayIp, v.relayPort = relayPort;
        traffic = Traffic{};
        if (secret) memcpy(v.secret, secret, 16);
        if (!(secret || randomBytes(v.secret, 16)) || !fresh() || !seal_.set(v.secret)) return "Windows couldn't make an invite. Restart the PC, then try again";
        turned.clear();
        bool busy = true;  // every one of them, and not Windows' network itself
        for (int i = 0; i < 10 && sock_ == INVALID_SOCKET; ++i) if (openSocket(uint16_t(port + i), alone)) v.port = uint16_t(port + i); else busy &= failed_ == WSAEADDRINUSE || failed_ == WSAEACCES;
        if (sock_ == INVALID_SOCKET) return busy ? "The ports this game hosts on are all in use on this PC. Close other games and programs that host, or restart the PC, then try again" : "Windows wouldn't open the connection. Restart the PC, then try again";
        if (v.relay) {
            if (!useRelay(v)) { stop(); return "Windows couldn't make an invite. Restart the PC, then try again"; }
            room_ = ASKING;
        }
        invite_ = writeInvite(v);
        my_ = v;
        role_ = HOSTING;
        slot_ = 0;
        return nullptr;
    }
    const char* join(const std::string& text, ULONGLONG now) {  // null: knocking; what becomes of it is in said
        Invite v;
        if (const char* const why = readInvite(text, &v)) return why;
        return join(v, now);
    }
    const char* join(const Invite& v, ULONGLONG now) {  // from the list
        leave();
        if (!fresh() || !seal_.set(v.secret)) return "Windows couldn't read the invite. Restart the PC, then try again";
        self_ = 0;
        uint8_t text[12 + 16] = "rykers self", h[32];
        memcpy(text + 12, v.secret, 16);
        if (std::any_of(me, me + 16, [](uint8_t c) { return c != 0; }) && hashOf(me, sizeof me, text, sizeof text, h)) memcpy(&self_, h, 8);
        if (v.relay && !useRelay(v)) return "Windows couldn't read the invite. Restart the PC, then try again";
        const bool alone = !v.relay && std::all_of(v.to.begin(), v.to.end(), [](uint32_t a) { return (ntohl(a) >> 24) == 127; });
        // The door of last time, if it is free: the router and the relay then know us again, and the host sees that it is the same friend who comes back
        if (!(door_ && openSocket(door_, alone)) && !openSocket(0, alone)) return "Windows wouldn't open the connection. Restart the PC, then try again";
        sockaddr_in own{};
        int len = sizeof own;
        door_ = getsockname(sock_, reinterpret_cast<sockaddr*>(&own), &len) ? uint16_t(0) : ntohs(own.sin_port);
        traffic = Traffic{};
        for (const uint32_t ip : v.to) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(v.port);
            a.sin_addr.s_addr = ip;
            doors_.push_back({a});
        }
        if (v.relay) doors_.push_back({relay_, true});
        role_ = JOINING;
        refused = 0;
        since_ = now;
        next_ = 0;
        notes.push_back("joining: knocking at " + std::to_string(v.to.size()) + " doors" + (v.relay ? " and at the relay" : ", no relay in the code"));
        return nullptr;
    }
    void leave() {
        if (role_ == HOSTING || role_ == IN_GAME) {
            Out o;
            o.put(uint8_t(BYE));
            for (int i = 0; i < 3; ++i) {  // the only word that isn't said again later
                if (role_ == IN_GAME) send(host_, o);
                else for (const Peer& p : peers) if (p.in) send(p.at, o);
            }
        }
        if (shown_) for (int i = 0; i < 2; ++i) wrap(R_SHOW, {});  // off the list
        if (role_ == HOSTING || role_ == IN_GAME) notes.push_back(std::string(role_ == HOSTING ? "hosting" : "playing") + " ended here. " + sums());
        stop();
    }
    void tick(ULONGLONG now) {
        if (role_ == OFF) return;
        receive(now);
        if (role_ == OFF) return;
        if (role_ == JOINING) {
            if (now - since_ > kJoinFor) {
                const bool answered = challenged_, relay = relay_.sin_port != 0;
                const bool home = std::all_of(doors_.begin(), doors_.end(), [](const Where& d) { return !d.relay && atHome(d.at.sin_addr.s_addr); });
                notes.push_back(answered ? std::string("joining failed: the host answered ") + (host_.relay ? "over the relay" : "straight") + ", then nothing more came. " + sums()
                                         : std::string("joining failed: no answer from anywhere in 20 s") + (relay ? " (the relay never says whether the game is still there)" : " (no relay in the code)"));
                stop();
                return said.push_back(answered ? "Your friend's game stopped answering. Try again in a moment"
                                      : relay ? "Nobody answered. That game isn't there any more, or your internet is down. Ask your friend to host again, or refresh the list"
                                              : home ? "Nobody answered. This invite only works on the host's own network or VPN. Be on the same one, and check that they still host and that their Windows firewall lets the game through"
                                                     : "Nobody answered. Check that your friend still hosts. If they do, the port isn't open in their router or their Windows firewall");
            }
            if (now >= next_) next_ = now + kKnock, knock();
            return;
        }
        if (role_ == HOSTING && room_ == OPEN_ && now - asked_ > 2500)  // friends over the relay went silent: perhaps our router gave us another port, and the relay doesn't know it yet
            for (const Peer& p : peers) if (p.in && p.at.relay && now - p.heard > 2500) nextRoom_ = std::min(nextRoom_, now);
        if (role_ == HOSTING && room_ != NO_RELAY && now >= nextRoom_) {  // again and again: it keeps the room and the way there open, and a relay that was restarted knows us again
            nextRoom_ = now + (room_ == OPEN_ ? 10000 : 1000);
            if (room_ == OPEN_ && now - roomHeard_ > 25000) room_ = ASKING;
            if (proofs_ > 4 && room_ != OPEN_) room_ = REFUSED;
            asked_ = now;
            wrap(R_REG, std::vector<uint8_t>(32));
        }
        if (role_ == HOSTING && room_ == OPEN_) show(now);
        if (role_ == HOSTING && room_ == OPEN_ && rank && now >= nextRival_) {  // as if a friend, so that it reaches whoever has the room just now
            nextRival_ = now + 3000;
            Out o;
            o.put(uint8_t(RIVAL)).put(uint8_t(players())).put(rank);
            uint8_t nonce[12];
            ++counter_;
            memcpy(nonce, &id_, 8);
            memcpy(nonce + 8, &counter_, 4);
            const std::vector<uint8_t> b = seal_.close(nonce, o.b);
            if (!b.empty()) wrap(R_IN, b);
        }
        if (role_ == HOSTING)
            for (int i = 1; i < kSlots; ++i) {
                Peer& p = peers[i];
                if (!p.in) continue;
                const bool silent = now - p.heard > kSilent;
                if (silent != p.silent) {
                    p.silent = silent;
                    said.push_back(nameOf(i) + (silent ? " isn't answering: loading, or the connection is gone. Waiting for them" : " is back"));
                    notes.push_back("player " + std::to_string(i + 1) + (silent ? ": no word for 8 s" : ": heard again"));
                }
                if (now - p.heard > kQuiet) {
                    notes.push_back("player " + std::to_string(i + 1) + ": no word for 2 minutes, taken out. " + lossOf(p));
                    gone(i, " lost the connection");
                }
            }
        if (role_ == IN_GAME) {
            const bool silent = now - hostHeard_ > kSilent;
            if (silent != peers[0].silent) {
                peers[0].silent = silent;
                said.push_back(silent ? "The host isn't answering: loading, or the connection is gone. Waiting for them. Leave, in the Friends tab, ends it" : "The host is back");
                notes.push_back(silent ? "the host: no word for 8 s" : "the host: heard again");
            }
        }
        if (role_ == IN_GAME && now - hostHeard_ > kQuiet) {
            notes.push_back("no word from the host for 2 minutes: ended. " + sums());
            stop();
            return said.push_back("The connection to the host is lost. You're playing alone again");
        }
        if (now < next_) return;
        next_ = now + kStep;
        mine.ms = uint32_t(now);
        if (!(card == sent_)) sent_ = card, nextCard_ = 0, again_ = 2;
        const bool cards = now >= nextCard_;
        if (cards) nextCard_ = now + (again_ > 0 ? 250 : kCardEvery), --again_;
        role_ == HOSTING ? tellAll(cards) : tellHost(cards);
    }

private:
    enum Relay : uint8_t { R_REG = 1, R_COOKIE, R_OPEN, R_READY, R_IN, R_TOHOST, R_OUT, R_FROM, R_SHOW };  // relay\relay.py says what each is
    enum Kind : uint8_t { HELLO = 1, ASK, WELCOME, NO, STATE, CARD, BYE, DATA, OUT_, RIVAL };  // OUT_: not in this game (any more). RIVAL: another host of this room. Older games throw it away
    enum Why : uint8_t { FULL = 1, VERSION, BUILD };
    uint16_t door_ = 0;       // the port of the last join: stays over leave()
    int failed_ = 0;          // openSocket: what Windows said
    uint8_t lives_[kSlots] = {};
    ULONGLONG refusedAt_ = 0, outAt_ = 0;
    std::string sums() const {
        return "Sent " + std::to_string(traffic.out / 1000) + " kB in " + std::to_string(traffic.packetsOut) + " packets, got " + std::to_string(traffic.in / 1000) + " kB in " + std::to_string(traffic.packetsIn) +
               ", the biggest " + std::to_string(traffic.biggest) + " bytes, " + std::to_string(dropped) + " thrown away";
    }
    static std::string lossOf(const Peer& p) {  // of what they sent to the host
        const uint32_t sent = p.window.top >= p.first && p.got ? p.window.top - p.first + 1 : 0;
        return sent ? std::to_string(p.got) + " of their " + std::to_string(sent) + " packets came" : "nothing came";
    }
    void count(size_t n, bool relay) {  // one that leaves: 28 bytes more are the network's own
        n += 28;
        (void)relay;
        traffic.out += n;
        ++traffic.packetsOut;
        traffic.biggest = std::max(traffic.biggest, n - 28);
    }
    struct Waiting { uint64_t id, number; ULONGLONG at; };
    Role role_ = OFF;
    SOCKET sock_ = INVALID_SOCKET;
    bool wsa_ = false, challenged_ = false;
    Seal seal_;
    uint64_t id_ = 0, hostId_ = 0, number_ = 0;
    uint32_t counter_ = 0;
    int slot_ = -1, again_ = 0;
    std::string invite_;
    std::vector<Where> doors_;
    Where host_;
    sockaddr_in relay_{};
    uint8_t roomNo_[16] = {};
    Room room_ = NO_RELAY;
    int proofs_ = 0;  // sent since the last answer to one
    ULONGLONG nextRoom_ = 0, roomHeard_ = 0, asked_ = 0, nextShow_ = 0, nextRival_ = 0;
    int roomPing_ = 0;
    uint64_t self_ = 0;
    Invite my_;               // what the list gives along
    bool shown_ = false;
    std::vector<uint8_t> code_, showing_;
    std::string codeFor_;     // the password code_ is locked with

    void show(ULONGLONG now) {
        if (!listed) {
            if (shown_) wrap(R_SHOW, {});
            shown_ = false;
            nextShow_ = 0;
            showing_.clear();
            return;
        }
        if (code_.empty() || codeFor_ != password) {
            ListKey k;
            if (!(listHex.empty() ? listKeyOf(relayKey, &k) : readListKey(listHex, &k))) return;
            code_ = lockCode(my_, k, password);
            codeFor_ = password;
        }
        Game g;
        g.name = card.name;
        g.version = kVersion;
        g.build = gameBuild;
        g.mod = modVersion;
        g.vodka = vodka;
        g.players = uint8_t(players());
        g.most = uint8_t(kPlayers);
        g.locked = !password.empty();
        g.ping = roomPing_;
        g.code = code_;
        std::vector<uint8_t> b = putGame(g);
        if (code_.empty() || b.size() > kMostShown || (now < nextShow_ && b == showing_)) return;
        wrap(R_SHOW, b);
        showing_ = std::move(b);
        shown_ = true;
        nextShow_ = now + 5000;
    }
    Window hostWindow_;
    ULONGLONG hostHeard_ = 0, since_ = 0, next_ = 0, nextCard_ = 0;
    std::vector<Waiting> waiting_;
    Card sent_;

    bool fresh() {
        counter_ = 0;
        return randomBytes(&id_, sizeof id_);
    }
    bool useRelay(const Invite& v) {
        uint8_t h[32], text[32] = "Rykers room";
        memcpy(text + 16, v.secret, 16);
        relay_ = sockaddr_in{};
        relay_.sin_family = AF_INET;
        relay_.sin_port = htons(v.relayPort);
        relay_.sin_addr.s_addr = v.relay;
        if (!hashOf(nullptr, 0, text, sizeof text, h)) return false;
        memcpy(roomNo_, h, 16);
        return true;
    }
    void wrap(Relay kind, const std::vector<uint8_t>& rest, int number = -1) {
        std::vector<uint8_t> b = {'R', 'V', uint8_t(kind)};
        b.insert(b.end(), roomNo_, roomNo_ + 16);
        if (number >= 0) b.push_back(uint8_t(number));
        b.insert(b.end(), rest.begin(), rest.end());
        count(b.size(), true);
        sendto(sock_, reinterpret_cast<const char*>(b.data()), int(b.size()), 0, reinterpret_cast<const sockaddr*>(&relay_), sizeof relay_);
    }
    // Something from the relay itself, or a wrapper: then what is in it is moved to the front of b. Returns how long that is, 0: nothing more to do.
    size_t unwrap(uint8_t* b, size_t n, Where* from, ULONGLONG now) {
        if (n < 19 || b[1] != 'V' || memcmp(b + 3, roomNo_, 16)) return 0;
        const uint8_t kind = b[2];
        from->relay = true;
        if (role_ != HOSTING) {
            if (kind != R_FROM) return 0;
            memmove(b, b + 19, n - 19);
            return n - 19;
        }
        if (kind == R_TOHOST && n > 20) {
            from->number = b[19];
            memmove(b, b + 20, n - 20);
            return n - 20;
        }
        if (kind == R_COOKIE && n == 35) {
            uint8_t text[43] = "rykers host", h[32];
            memcpy(text + 11, roomNo_, 16);
            memcpy(text + 27, b + 19, 16);
            if (!hashOf(relayKey.data(), relayKey.size(), text, sizeof text, h)) return 0;
            const int took = int(now - asked_);
            if (took < 5000) roomPing_ = roomPing_ ? (roomPing_ * 3 + took) / 4 : took;
            std::vector<uint8_t> o(b + 19, b + 35);
            o.insert(o.end(), h, h + 16);
            ++proofs_;
            wrap(R_OPEN, o);
        } else if (kind == R_READY && n == 19) {
            proofs_ = 0;
            room_ = OPEN_;
            roomHeard_ = now;
        }
        return 0;
    }
    bool openSocket(uint16_t port, bool alone) {  // alone: nobody outside this computer reaches it, so Windows doesn't ask either
        if (!kCoop) return false;  // edition.h
        WSADATA w;
        failed_ = 0;
        if (!wsa_ && WSAStartup(MAKEWORD(2, 2), &w)) return false;
        wsa_ = true;
        const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return false;
        u_long on = 1;
        BOOL yes = TRUE, no = FALSE;
        DWORD n = 0;
        int room = 1 << 18;
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(alone ? INADDR_LOOPBACK : INADDR_ANY);
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&yes), sizeof yes);
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<char*>(&room), sizeof room);
        WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, nullptr, 0, &n, nullptr, nullptr);  // SIO_UDP_CONNRESET: a closed door isn't an error
        if (ioctlsocket(s, FIONBIO, &on) || bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a)) {
            failed_ = WSAGetLastError();
            closesocket(s);
            return false;
        }
        sock_ = s;
        return true;
    }
    void stop() {
        if (sock_ != INVALID_SOCKET) closesocket(sock_);
        sock_ = INVALID_SOCKET;
        role_ = OFF;
        slot_ = -1;
        challenged_ = false;
        number_ = hostId_ = 0;
        hostWindow_ = Window{};
        next_ = nextCard_ = worldAt = 0;
        sent_ = Card{};
        invite_.clear();
        doors_.clear();
        host_ = Where{};
        relay_ = sockaddr_in{};
        memset(roomNo_, 0, sizeof roomNo_);
        room_ = NO_RELAY;
        proofs_ = 0;
        nextRoom_ = roomHeard_ = asked_ = nextShow_ = nextRival_ = 0;
        rivalRank = rivalAt = backAt = 0;
        rivalPlayers = 0;
        roomPing_ = 0;
        shown_ = false;
        code_.clear();
        showing_.clear();
        codeFor_.clear();
        SecureZeroMemory(my_.secret, sizeof my_.secret);
        waiting_.clear();
        refusedAt_ = outAt_ = 0;
        heard.clear();
        for (Peer& p : peers) p = Peer{};
        seal_.drop();
    }
    void send(const Where& to, const Out& o) {
        if (sock_ == INVALID_SOCKET || counter_ == 0xFFFFFFFFu) return;
        uint8_t nonce[12];
        ++counter_;
        memcpy(nonce, &id_, 8);
        memcpy(nonce + 8, &counter_, 4);
        const std::vector<uint8_t> b = seal_.close(nonce, o.b);
        if (b.empty() || b.size() > kMostPacket) return;
        if (to.relay) return role_ == HOSTING ? wrap(R_OUT, b, to.number) : wrap(R_IN, b);
        count(b.size(), false);
        sendto(sock_, reinterpret_cast<const char*>(b.data()), int(b.size()), 0, reinterpret_cast<const sockaddr*>(&to.at), sizeof to.at);
    }
    void knock() {
        Out o;
        o.put(uint8_t(HELLO)).put(kVersion).put(gameBuild).put(number_);
        putCard(o, card);
        o.put(self_);  // an older host leaves it unread
        if (challenged_) send(host_, o);
        else for (const Where& d : doors_) send(d, o);
    }
    void tellHost(bool cards) {
        Out o;
        o.put(uint8_t(STATE));
        putState(o, mine);
        send(host_, o);
        if (!cards) return;
        Out c;
        c.put(uint8_t(CARD));
        putCard(c, card);
        send(host_, c);
    }
    void tellAll(bool cards) {
        Out o;
        o.put(uint8_t(STATE)).put(world.hour).put(world.minute).put(world.second).put(world.stopped).put(world.weather);
        uint8_t who = 1;
        for (int i = 1; i < kSlots; ++i) who |= uint8_t((peers[i].in ? 1 : 0) << i);  // who is in, with a state yet or not
        o.put(who);
        for (int i = 1; i < kSlots; ++i) if (peers[i].in) o.put(peers[i].life);  // so that somebody new in a place is never taken for who was there before
        for (int i = 0; i < kSlots; ++i) {
            if (i && (!peers[i].in || !peers[i].hasState)) continue;
            o.put(uint8_t(i));
            putState(o, i ? peers[i].state : mine);
        }
        std::vector<Out> c;
        for (int i = 0; cards && i < kSlots; ++i) {
            if (i && !peers[i].in) continue;
            c.emplace_back();
            c.back().put(uint8_t(CARD)).put(uint8_t(i)).put(uint8_t(i ? peers[i].life : 0));
            putCard(c.back(), i ? peers[i].card : card);
        }
        for (const Peer& p : peers) {
            if (!p.in) continue;
            send(p.at, o);
            for (const Out& x : c) send(p.at, x);
        }
    }
    void pass(int from, uint8_t topic, const uint8_t* p, size_t n) {
        Out o;
        o.put(uint8_t(DATA));
        if (role_ == HOSTING) o.put(uint8_t(from));
        o.put(topic).bytes(p, n);
        if (role_ == IN_GAME) return send(host_, o);
        for (int i = 1; i < kSlots; ++i) if (i != from && peers[i].in) send(peers[i].at, o);
    }
    bool hear(int from, In& in) {
        Heard h{from, in.get<uint8_t>(), {}};
        if (!in.ok || in.n > kMostData) return false;
        h.b.assign(in.p, in.p + in.n);
        if (heard.size() < 800) heard.push_back(std::move(h));  // not listened to, while loading: it is said again
        return true;
    }
    void gone(int i, const char* how) {
        said.push_back(nameOf(i) + how);
        peers[i] = Peer{};
    }
    std::string nameOf(int i) const { return peers[i].card.name.empty() ? "Player " + std::to_string(i + 1) : peers[i].card.name; }
    void setCard(int i, const Card& c) {
        if (peers[i].card == c && peers[i].cards) return;
        peers[i].card = c;
        ++peers[i].cards;
        nextCard_ = 0;  // the host passes it on at once
    }
    void receive(ULONGLONG now) {
        uint8_t b[2048];
        std::vector<uint8_t> plain;
        for (int i = 0; i < 400 && sock_ != INVALID_SOCKET; ++i) {  // an end to it, whatever somebody sends
            Where from;
            int len = sizeof from.at;
            const int got = recvfrom(sock_, reinterpret_cast<char*>(b), sizeof b, 0, reinterpret_cast<sockaddr*>(&from.at), &len);
            if (got < 0) {
                if (WSAGetLastError() == WSAEWOULDBLOCK) return;
                continue;
            }
            size_t n = size_t(got);
            traffic.in += n + 28;
            ++traffic.packetsIn;
            if (relay_.sin_port && from.at.sin_port == relay_.sin_port && from.at.sin_addr.s_addr == relay_.sin_addr.s_addr && !(n = unwrap(b, n, &from, now))) continue;
            if (!seal_.open(b, n, &plain)) { ++dropped; continue; }
            uint64_t id;
            uint32_t counter;
            memcpy(&id, b + 2, 8);
            memcpy(&counter, b + 10, 4);
            if (id == id_) {
                if (from.relay && role_ == HOSTING) backAt = now;
                ++dropped;
                continue;
            }
            In in{plain.data(), plain.size()};
            if (!(role_ == HOSTING ? atHost(in, id, counter, from, now) : atFriend(in, id, counter, from, now))) ++dropped;
        }
    }
    bool atHost(In in, uint64_t id, uint32_t counter, const Where& from, ULONGLONG now) {
        const uint8_t kind = in.get<uint8_t>();
        int who = 0;
        for (int i = 1; i < kSlots; ++i) if (peers[i].in && peers[i].id == id) who = i;
        if (kind == HELLO) return hello(in, id, who, from, now);
        if (kind == RIVAL) {
            const uint8_t n = in.get<uint8_t>();
            const uint64_t r = in.get<uint64_t>();
            if (!in.ok || !r || !rank || r == rank) return false;
            rivalPlayers = n, rivalRank = r, rivalAt = now;
            return true;
        }
        if (!who && kind == STATE && now - outAt_ >= 500) {  // somebody who was taken out and doesn't know: they needn't wait two minutes to learn it
            outAt_ = now;
            Out o;
            o.put(uint8_t(OUT_)).put(id);
            send(from, o);
        }
        if (!who || !peers[who].window.fresh(counter)) return false;
        Peer& p = peers[who];
        if (!p.got++) p.first = counter;
        p.at = from;  // their router may give them another door
        if (kind == BYE) { gone(who, " left"); return true; }
        if (kind == STATE) {
            State s;
            if (!getState(in, &s)) return false;
            if (!p.hasState || int32_t(s.ms - p.state.ms) > 0) p.state = s;  // not an older one that came late
            p.hasState = true;
            p.heard = now;
            return true;
        }
        if (kind == DATA) {
            if (now - p.second >= 1000) p.second = now, p.bytes = 0;
            if ((p.bytes += in.n) > dataCap(players())) return false;  // more than any game of ours says (dataBudget)
            const uint8_t* const b = in.p;
            const size_t n = in.n;
            if (!hear(who, in)) return false;
            pass(who, b[0], b + 1, n - 1);  // at once: every wait shows
            return true;
        }
        Card c;
        if (kind != CARD || !getCard(in, &c)) return false;
        setCard(who, c);
        return true;
    }
    bool hello(In& in, uint64_t id, int who, const Where& from, ULONGLONG now) {
        const uint8_t version = in.get<uint8_t>();
        const uint32_t build = in.get<uint32_t>();
        const uint64_t number = in.get<uint64_t>();
        Card c;
        Out o;
        auto no = [&](Why w) { o.put(uint8_t(NO)).put(id).put(uint8_t(w)); send(from, o); return true; };
        if (!in.ok) return false;
        if (version != kVersion || build != gameBuild) {  // the host is told as well: it may be them who needs the newer one
            if (!refusedAt_ || now - refusedAt_ > 30000) {
                refusedAt_ = now;
                said.push_back(version < kVersion ? "A friend tried to join with an older version of the mod. They need the newest one" : version > kVersion ? "A friend tried to join with a newer version of the mod. You need the newest one: " RYKERS_GET_NEWEST
                                                  : "A friend tried to join with another version of the game. You both need the same one");
                turned = said.back(), turnedAt = now;
                notes.push_back(version != kVersion ? "somebody knocked with mod messages " + std::to_string(version) + ", here " + std::to_string(kVersion) : "somebody knocked with another game build");
            }
            o.put(uint8_t(NO)).put(id).put(uint8_t(version != kVersion ? VERSION : BUILD)).put(kVersion);
            send(from, o);
            return true;
        }
        if (!getCard(in, &c)) return false;
        const uint64_t self = in.n >= 8 ? in.get<uint64_t>() : 0;
        if (who) {  // in already: they didn't hear it
            o.put(uint8_t(WELCOME)).put(id).put(uint8_t(who));
            send(from, o);
            return true;
        }
        waiting_.erase(std::remove_if(waiting_.begin(), waiting_.end(), [now](const Waiting& w) { return now - w.at > kJoinFor; }), waiting_.end());
        auto w = std::find_if(waiting_.begin(), waiting_.end(), [id](const Waiting& x) { return x.id == id; });
        if (w == waiting_.end()) {
            Waiting n{id, 0, now};
            if (waiting_.size() >= 16 || !randomBytes(&n.number, sizeof n.number) || !n.number) return false;
            waiting_.push_back(n);
            w = waiting_.end() - 1;
        }
        if (number != w->number) {
            o.put(uint8_t(ASK)).put(id).put(w->number);
            send(from, o);
            return true;
        }
        // The same friend again, whose goodbye got lost or whose game was started anew: through the same door, or from the same PC while the old one says nothing. Never by the name: everybody sees it, and a friend who loads is silent too
        for (int i = 1; i < kSlots; ++i) {
            const Peer& x = peers[i];
            const bool door = x.at.relay == from.relay && (from.relay ? x.at.number == from.number : x.at.at.sin_port == from.at.sin_port && x.at.at.sin_addr.s_addr == from.at.sin_addr.s_addr);
            if (x.in && door && now - x.heard <= 2000) return true;  // the old one may still be there: they knock again
            if (x.in && now - x.heard > 2000 && (door || (players() >= kPlayers && now - x.heard > kSilent && self && x.self == self))) {
                notes.push_back("player " + std::to_string(i + 1) + " came back anew: the old one is taken out");
                gone(i, " left");
            }
        }
        int free = 0;
        for (int i = kSlots; i-- > 1;) if (!peers[i].in) free = i;
        if (!free || players() >= kPlayers) {
            if (!refusedAt_ || now - refusedAt_ > 30000) refusedAt_ = now, notes.push_back("somebody knocked, but the game is full");
            turned = "A friend tried to join, but the game is full. Somebody has to leave first", turnedAt = now;
            return no(FULL);
        }
        waiting_.erase(w);
        Peer& p = peers[free];
        p = Peer{};
        p.in = true;
        p.id = id;
        p.self = self;
        p.at = from;
        p.heard = now;
        p.life = lives_[free] = uint8_t(lives_[free] + 1);
        notes.push_back("player " + std::to_string(free + 1) + " joined, " + (from.relay ? "over the relay" : "straight"));
        setCard(free, c);
        o.put(uint8_t(WELCOME)).put(id).put(uint8_t(free));
        send(from, o);
        said.push_back(nameOf(free) + " joined");
        return true;
    }
    bool atFriend(In in, uint64_t id, uint32_t counter, const Where& from, ULONGLONG now) {
        const uint8_t kind = in.get<uint8_t>();
        if (role_ == JOINING) {
            if (hostId_ && id != hostId_) return false;
            if (in.get<uint64_t>() != id_ || !in.ok) return false;  // it has to be an answer to us
            if (kind == NO) {
                const uint8_t why = in.get<uint8_t>(), theirs = in.n ? in.get<uint8_t>() : uint8_t(0);  // before 5 the host didn't say which it has
                refused = why;
                notes.push_back(why == FULL ? "joining failed: the game is full" : why == VERSION ? "joining failed: the host's mod messages are " + (theirs ? std::to_string(theirs) : "older than 5") + ", here " + std::to_string(kVersion)
                                                                                 : "joining failed: the host has another game build");
                stop();
                said.push_back(why == FULL ? "That game is full. Try again when somebody has left"
                               : why != VERSION ? "Your friend has another version of the game. You both need the same one"
                               : theirs > kVersion ? "Your friend's mod is newer than yours. You need the newest one: " RYKERS_GET_NEWEST : "Your friend's mod is older than yours. They need the newest one first");
                return true;
            }
            if (kind == ASK) {
                const uint64_t n = in.get<uint64_t>();
                if (!in.ok || challenged_) return false;
                number_ = n;
                challenged_ = true;
                hostId_ = id;
                host_ = from;
                notes.push_back(std::string("joining: the host answered ") + (from.relay ? "over the relay" : "straight") + " after " + std::to_string(now - since_) + " ms");
                knock();
                return true;
            }
            const int s = in.get<uint8_t>();
            if (kind != WELCOME || !in.ok || !challenged_ || s < 1 || s >= kSlots || !hostWindow_.fresh(counter)) return false;
            role_ = IN_GAME;
            slot_ = s;
            hostHeard_ = now;
            next_ = nextCard_ = 0;
            again_ = 2;
            peers[0].in = true;
            peers[0].heard = now;
            notes.push_back("joined after " + std::to_string(now - since_) + " ms, as player " + std::to_string(s + 1));
            said.push_back("You're in");
            return true;
        }
        if (id != hostId_ || !hostWindow_.fresh(counter)) return false;
        hostHeard_ = now;
        if (kind == WELCOME) return true;
        if (kind == OUT_) {
            if (in.get<uint64_t>() != id_ || !in.ok) return false;
            notes.push_back("the host says we aren't in the game any more (away too long). " + sums());
            stop();
            said.push_back("You were away too long, and your friend's game let you go. Join again");
            return true;
        }
        if (kind == BYE) {
            notes.push_back("the host ended it. " + sums());
            stop();
            said.push_back("The host ended the game together. You're playing alone again");
            return true;
        }
        if (kind == CARD) {
            const int i = in.get<uint8_t>();
            const uint8_t life = in.get<uint8_t>();
            Card c;
            if (!in.ok || i >= kSlots || !getCard(in, &c)) return false;
            if (i == slot_ || !peers[i].in || peers[i].life != life) return true;
            const bool first = !peers[i].cards;
            setCard(i, c);
            if (first) said.push_back(i ? nameOf(i) + " is here" : "You're playing with " + nameOf(i));
            return true;
        }
        if (kind == DATA) {
            const int i = in.get<uint8_t>();
            return in.ok && i < kSlots && i != slot_ && peers[i].in && hear(i, in);
        }
        if (kind != STATE) return false;
        World w;
        w.hour = in.get<uint8_t>();
        w.minute = in.get<uint8_t>();
        w.second = in.get<uint8_t>();
        w.stopped = in.get<uint8_t>();
        w.weather = in.get<uint32_t>();
        const uint8_t who = in.get<uint8_t>();
        uint8_t lives[kSlots] = {};
        for (int i = 1; i < kSlots; ++i) if ((who >> i) & 1) lives[i] = in.get<uint8_t>();
        if (!in.ok || w.hour > 23 || w.minute > 59 || w.second > 59) return false;
        struct Came { int slot; State s; };
        std::vector<Came> all;
        while (in.n) {
            Came c;
            c.slot = in.get<uint8_t>();
            if (c.slot >= kSlots || !getState(in, &c.s)) return false;
            all.push_back(c);
        }
        world = w;
        worldAt = now;
        for (int i = 1; i < kSlots; ++i) {
            const bool in_ = ((who >> i) & 1) && i != slot_;
            if (peers[i].in && (!in_ || peers[i].life != lives[i])) gone(i, " left");
            peers[i].in = in_;
            peers[i].life = lives[i];
        }
        for (const Came& c : all) {
            Peer& p = peers[c.slot];
            if (c.slot == slot_ || !p.in || (p.hasState && int32_t(c.s.ms - p.state.ms) <= 0)) continue;
            p.state = c.s;
            p.hasState = true;
            p.heard = now;
        }
        return true;
    }
};
}  // namespace net
