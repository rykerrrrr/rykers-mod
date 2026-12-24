// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The list of games: who hosts over the relay can be seen and joined there without a join code. Included by net.h, in front of Net.
//
// A host says what the list shows (name, players, versions, its ping) and gives its join code along, locked with the list's key and the
// password if there is one (PBKDF2, then AES-GCM): a wrong password simply doesn't open it, and nobody is asked. The list's key is made from the
// relay's key (relay\relay.py says how), so friends can have it without being able to open rooms.
#pragma once
namespace net {
constexpr size_t kListBytes = 1000, kMostShown = 240, kPassword = 20;
typedef std::array<uint8_t, 16> ListKey;
inline bool listKeyOf(const std::string& relayKey, ListKey* k) {
    uint8_t h[32];
    if (relayKey.empty() || !hashOf(relayKey.data(), relayKey.size(), "rykers list", 11, h)) return false;
    memcpy(k->data(), h, 16);
    return true;
}
inline bool readListKey(const std::string& hex, ListKey* k) {
    if (hex.size() != 32) return false;
    for (size_t i = 0; i < 16; ++i) {
        int v = 0;
        for (int j = 0; j < 2; ++j) {
            const char c = char(tolower(uint8_t(hex[i * 2 + j])));
            if (!isxdigit(uint8_t(c))) return false;
            v = v * 16 + (c <= '9' ? c - '0' : c - 'a' + 10);
        }
        (*k)[i] = uint8_t(v);
    }
    return true;
}
inline std::string cleanPassword(const std::string& s) {  // what the menu can type
    std::string r;
    for (const char c : s) if ((isalnum(uint8_t(c)) || c == ' ') && uint8_t(c) < 128 && r.size() < kPassword) r += char(tolower(uint8_t(c)));
    return r;
}
inline bool lockFor(const ListKey& list, const std::string& password, const uint8_t salt[12], Seal* s) {
    std::vector<uint8_t> in(list.begin(), list.end());
    in.insert(in.end(), password.begin(), password.end());
    uint8_t key[16];
    BCRYPT_ALG_HANDLE h = nullptr;
    bool ok = !BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    ok = ok && !BCryptDeriveKeyPBKDF2(h, in.data(), ULONG(in.size()), const_cast<PUCHAR>(salt), 12, password.empty() ? 1 : 60000, key, sizeof key, 0);
    if (h) BCryptCloseAlgorithmProvider(h, 0);
    ok = ok && s->set(key);
    SecureZeroMemory(key, sizeof key);
    return ok;
}
inline std::vector<uint8_t> lockCode(const Invite& v, const ListKey& list, const std::string& password) {
    uint8_t nonce[12];
    Seal s;
    if (!randomBytes(nonce, sizeof nonce) || !lockFor(list, password, nonce, &s)) return {};
    Out o;
    const size_t n = std::min<size_t>(v.to.size(), 6);
    o.put(v.port).put(uint8_t(n));
    for (size_t i = 0; i < n; ++i) o.put(v.to[i]);
    o.bytes(v.secret, 16);
    return s.close(nonce, o.b);
}

constexpr size_t kNumber = 12;
inline std::string plainNumber(const std::string& s) {  // "0.6.3"
    std::string r;
    for (const char c : s) if (uint8_t(c) < 128 && (isalnum(uint8_t(c)) || c == '.' || c == '-') && r.size() < kNumber) r += c;
    return r;
}
struct Game {  // one line of the list
    std::string name;
    uint8_t version = 0, players = 0, most = 0;
    uint32_t build = 0;
    bool locked = false;
    int ping = 0;                // from you to the host, over the relay; milliseconds
    std::vector<uint8_t> code;   // locked
    std::string mod, vodka;      // what the host runs, as the list shows it
    uint32_t relay = 0;
    uint16_t relayPort = 0;
    bool open(const ListKey& list, const std::string& password, Invite* v) const {  // false: not the password
        if (code.size() < 30) return false;
        Seal s;
        std::vector<uint8_t> p;
        if (!lockFor(list, password, code.data() + 2, &s) || !s.open(code.data(), code.size(), &p)) return false;
        In i{p.data(), p.size()};
        v->port = i.get<uint16_t>();
        const size_t n = i.get<uint8_t>();
        if (n > 6) return false;
        v->to.clear();
        for (size_t k = 0; k < n; ++k) v->to.push_back(i.get<uint32_t>());
        i.bytes(v->secret, 16);
        v->relay = relay;
        v->relayPort = relayPort;
        return i.ok && !i.n && v->port;
    }
};
inline std::vector<uint8_t> putGame(const Game& g) {
    Out o;
    const std::string n = cleanName(g.name);
    o.put(g.version).put(g.build).put(g.players).put(g.most).put(uint8_t(g.locked)).put(uint16_t(std::max(0, std::min(60000, g.ping))));
    o.put(uint8_t(n.size())).bytes(n.data(), n.size());
    for (const std::string& s : {plainNumber(g.mod), plainNumber(g.vodka)}) o.put(uint8_t(s.size())).bytes(s.data(), s.size());
    o.bytes(g.code.data(), g.code.size());
    return o.b;
}
inline bool getGame(const uint8_t* p, size_t size, Game* g) {
    In i{p, size};
    g->version = i.get<uint8_t>();
    g->build = i.get<uint32_t>();
    g->players = i.get<uint8_t>();
    g->most = i.get<uint8_t>();
    g->locked = (i.get<uint8_t>() & 1) != 0;
    g->ping = i.get<uint16_t>();
    char n[kName + 1];
    const size_t len = i.get<uint8_t>();
    if (len > kName || !i.bytes(n, len) || g->most > kSlots || g->players > g->most) return false;
    g->name = cleanName(std::string(n, len));
    if (g->version >= 5)  // before that there were none
        for (std::string* s : {&g->mod, &g->vodka}) {
            const size_t k = i.get<uint8_t>();
            if (k > kNumber || !i.bytes(n, k)) return false;
            *s = plainNumber(std::string(n, k));
        }
    g->code.assign(i.p, i.p + i.n);
    return i.ok && g->code.size() >= 30;
}

class Games {  // asks the relay for the list
public:
    enum Is { NEVER, ASKING, HERE, SILENT };
    std::vector<Game> list;       // the last whole answer
    Is is() const { return is_; }
    ~Games() { stop(); if (wsa_) WSACleanup(); }
    bool ask(uint32_t ip, uint16_t port, const ListKey& key, ULONGLONG now) {
        stop();
        is_ = SILENT;
        if (!kCoop) return false;  // edition.h
        WSADATA w;
        if (!wsa_ && WSAStartup(MAKEWORD(2, 2), &w)) return false;
        wsa_ = true;
        sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock_ == INVALID_SOCKET) return false;
        u_long on = 1;
        BOOL no = FALSE;
        DWORD n = 0;
        WSAIoctl(sock_, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, nullptr, 0, &n, nullptr, nullptr);
        at_ = sockaddr_in{};
        at_.sin_family = AF_INET;
        at_.sin_port = htons(port);
        at_.sin_addr.s_addr = ip;
        // connected: Windows then only lets through what comes from there
        if (ioctlsocket(sock_, FIONBIO, &on) || connect(sock_, reinterpret_cast<sockaddr*>(&at_), sizeof at_)) { stop(); return false; }
        key_ = key;
        coming_.clear();
        from_ = 0;
        pages_ = 0;
        until_ = now + 5000;
        next_ = 0;
        is_ = ASKING;
        return true;
    }
    void tick(ULONGLONG now) {
        if (is_ != ASKING || sock_ == INVALID_SOCKET) return;
        uint8_t b[2048];
        for (int i = 0; i < 50 && is_ == ASKING; ++i) {
            const int n = recv(sock_, reinterpret_cast<char*>(b), sizeof b, 0);
            if (n < 0) { if (WSAGetLastError() == WSAEWOULDBLOCK) break; else continue; }
            hear(b, size_t(n), now);
        }
        if (is_ != ASKING) return stop();
        if (now > until_) {
            is_ = SILENT;
            return stop();
        }
        if (now >= next_) send(now);
    }
    void stop() {
        if (sock_ != INVALID_SOCKET) closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }

private:
    void send(ULONGLONG now) {
        next_ = now + 700;
        uint8_t text[28] = "rykers games", h[32];
        if (!randomBytes(nonce_, 16)) return;
        memcpy(text + 12, nonce_, 16);
        if (!hashOf(key_.data(), 16, text, sizeof text, h)) return;
        std::vector<uint8_t> b = {'R', 'V', 10};
        b.insert(b.end(), nonce_, nonce_ + 16);
        b.insert(b.end(), h, h + 16);
        b.push_back(uint8_t(from_));
        b.resize(kListBytes);  // as long as the answer can be
        asked_ = now;
        ::send(sock_, reinterpret_cast<const char*>(b.data()), int(b.size()), 0);
    }
    void hear(const uint8_t* b, size_t n, ULONGLONG now) {
        if (n < 21 || n > kListBytes || b[0] != 'R' || b[1] != 'V' || b[2] != 11 || memcmp(b + 3, nonce_, 16) || b[19] != from_) return;
        const size_t all = b[20];
        const int ping = int(now - asked_);
        In i{b + 21, n - 21};
        size_t got = 0;
        while (i.n) {
            const size_t k = i.get<uint8_t>();
            if (!k || k > i.n) break;
            Game g;
            if (getGame(i.p, k, &g)) {
                g.ping += ping;
                g.relay = at_.sin_addr.s_addr;
                g.relayPort = ntohs(at_.sin_port);
                coming_.push_back(std::move(g));
            }
            i.p += k;
            i.n -= k;
            ++got;
        }
        from_ += got;
        next_ = 0;
        if (got && from_ < all && ++pages_ < 12) return;  // there are more
        std::stable_sort(coming_.begin(), coming_.end(), [](const Game& a, const Game& c) { return a.ping < c.ping; });
        list = std::move(coming_);
        coming_.clear();
        is_ = HERE;
    }
    Is is_ = NEVER;
    SOCKET sock_ = INVALID_SOCKET;
    bool wsa_ = false;
    sockaddr_in at_{};
    ListKey key_{};
    uint8_t nonce_[16] = {};
    size_t from_ = 0;
    int pages_ = 0;
    ULONGLONG until_ = 0, next_ = 0, asked_ = 0;
    std::vector<Game> coming_;
};
}  // namespace net
