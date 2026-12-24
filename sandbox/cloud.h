// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Dupes on the server: friends put saved builds there, see each other's in the Dupes tab and fetch them. relay\dupes.py is the other end and says how a
// packet looks. Included by menu.h after peers.h (the server's name and the keys) and before the tab; test\cloud.cpp runs it without a game.
//
// UDP on the game's own frame: nothing waits, what is lost is asked for or sent again, and the socket is only open while there is something to do.
// Every packet is proven with the key this copy of the mod has, both ways. What you save is yours through a secret in Rykers\mydupes.txt that never
// leaves this PC. A dupe from there is a stranger's file: here it is only checked for being whole and plain text; builds.h decides what counts.
#pragma once
struct CloudDupe { uint32_t id; std::string name, by; int parts; uint32_t bytes; int64_t when; bool mine; };  // when: seconds since 1970
enum CloudState { CLOUD_NONE /*no server known*/, CLOUD_ASKING, CLOUD_HERE, CLOUD_SILENT, CLOUD_OLD /*the server doesn't do it*/ };
constexpr size_t kCloudText = 200000, kCloudPiece = 1000, kCloudName = 48, kCloudMost = 400;

inline std::string cloudPlain(const std::string& s, size_t most, const char* otherwise) {  // a name that may become a file's: letters, numbers and a little more, never a Windows device
    std::string r;
    for (const char c : s) if (uint8_t(c) < 128 && (isalnum(uint8_t(c)) || strchr(" -_,'", c)) && c && !(r.empty() && c == ' ') && r.size() < most) r += c;
    while (!r.empty() && r.back() == ' ') r.pop_back();
    if (r.empty()) return otherwise;
    std::string l;
    for (const char c : r) l += char(tolower(uint8_t(c)));
    const bool device = l == "con" || l == "prn" || l == "aux" || l == "nul" || (l.size() == 4 && (!l.compare(0, 3, "com") || !l.compare(0, 3, "lpt")) && isdigit(uint8_t(l[3])));
    return device ? "Dupe " + r : r;
}
inline bool cloudIsBuild(const std::string& s) {
    return !s.compare(0, 13, "RYKERS BUILD ") && s.size() <= kCloudText && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 32 && c < 127) || c == '\r' || c == '\n'; });
}

class Cloud {
public:
    std::vector<CloudDupe> list;
    std::vector<std::string> said;
    CloudState state() const { return place(nullptr, nullptr, nullptr) ? state_ : CLOUD_NONE; }
    bool own() const { std::string k; bool o = false; return place(nullptr, nullptr, &k, &o) && o; }  // with the relay's own key anybody's can be taken off
    ~Cloud() { close(); if (wsa_) WSACleanup(); }
    void shut() { close(); }  // the online guard switched the mod off (sandbox.cpp offSandbox)

    void refresh() {
        if (list_.on || !place(nullptr, nullptr, nullptr)) return;
        begin();
        list_ = Get{};
        list_.on = true;
        state_ = CLOUD_ASKING;
    }
    bool save(const std::string& name, const std::string& text, uint32_t instead = 0) {  // instead: yours under another name until now. It only goes once this one is up there
        if (!known()) return false;
        if (put_.on) return say("Your last dupe is still on its way up" + still(instead)), false;
        if (text.size() > kCloudText) return say("That dupe is too big for the server" + still(instead)), false;
        if (!cloudIsBuild(text)) return say("That isn't a dupe" + still(instead)), false;
        uint8_t h[32];
        if (!me() || !net::hashOf(nullptr, 0, text.data(), text.size(), h)) return say("It couldn't be sent" + still(instead)), false;
        begin();
        put_ = Put{};
        if (!net::randomBytes(put_.job, sizeof put_.job)) return say("It couldn't be sent" + still(instead)), false;
        memcpy(put_.sum, h, 16);
        put_.on = true;
        put_.name = cloudPlain(name, kCloudName, "Dupe");
        put_.instead = instead;
        for (const CloudDupe& d : list) if (d.id == instead && !_stricmp(d.name.c_str(), put_.name.c_str())) put_.instead = 0;  // the same name to the server: the old one goes by itself
        put_.text = text;
        put_.here.assign((text.size() + kCloudPiece - 1) / kCloudPiece, 0);
        put_.sent.assign(put_.here.size(), 0);
        return true;
    }
    void fetch(uint32_t id) {
        if (!id || !known()) return;
        if (get_.on && get_.id == id) return;
        begin();
        get_ = Get{};
        get_.on = true;
        get_.id = id;
        get_.name = "Dupe";
        for (const CloudDupe& d : list) if (d.id == id) get_.name = d.name;
    }
    bool got(uint32_t* id, std::string* name, std::string* text) {
        if (!whole_) return false;
        *id = whole_;
        *name = wholeName_;
        text->swap(wholeText_);
        wholeText_.clear();
        whole_ = 0;
        return true;
    }
    void remove(uint32_t id) {
        if (!id || !known() || drops_.size() >= 20 || std::find(drops_.begin(), drops_.end(), id) != drops_.end()) return;
        if (!me()) return say("That didn't work. Try again");
        begin();
        drops_.push_back(id);
    }
    int progress() const {  // of what goes up or comes down, in a hundred; -1: nothing
        if (put_.on) return int(100 * std::count(put_.here.begin(), put_.here.end(), 1) / std::max<size_t>(1, put_.here.size()));
        return get_.on ? int(100 * (get_.here.size() - get_.left) / std::max<size_t>(1, get_.here.size())) : -1;
    }

    void tick(ULONGLONG t) {
        const float step = std::min(.25f, float(t - last_) / 1000);
        last_ = t;
        if (!busy()) {
            if (sock_ != INVALID_SOCKET && t > idle_) close();
            return;
        }
        idle_ = t + 60000;
        if (sock_ == INVALID_SOCKET && !open(t)) return;
        uint8_t b[2048];
        for (int i = 0; i < 60 && sock_ != INVALID_SOCKET; ++i) {
            const int n = recv(sock_, reinterpret_cast<char*>(b), sizeof b, 0);
            if (n < 0) { if (WSAGetLastError() == WSAEWOULDBLOCK) break; else continue; }
            hear(b, size_t(n), t);
        }
        if (!busy()) return;
        if (fresh_) fresh_ = false, heard_ = t;
        if (passed_ && t - heard_ > 3000) passed_ = false, hello_ = t, ++rounds_;  // perhaps it was started again
        if (!passed_) return knock(t);
        may_ = std::min(8000.f, may_ + step * (together() ? 25000 : 90000));  // the games come first on a home's line
        if (list_.on) ask(list_, t);
        if (get_.on) ask(get_, t);
        if (put_.on) push(t);
        if (!drops_.empty() && t >= nextDrop_) {
            nextDrop_ = t + 700;
            net::Out o;
            o.put(drops_[0]).bytes(masked().data(), 16);
            send(4, o);
        }
    }

private:
    struct Get { bool on = false; uint32_t id = 0, size = 0; std::string name, data; uint8_t sum[8] = {}; std::vector<char> here; size_t left = 0; bool known = false; int waiting = 0, again = 0; ULONGLONG next = 0; };
    struct Put { bool on = false, begun = false; uint32_t instead = 0; std::string name, text; uint8_t job[8] = {}, sum[16] = {}; std::vector<char> here; std::vector<ULONGLONG> sent; ULONGLONG next = 0, word = 0; };

    void say(const std::string& s) { if (said.size() < 10) said.push_back(s); }
    static std::string still(uint32_t instead) { return instead ? ". Your friends still see it under its old name" : ""; }
    bool known() { return place(nullptr, nullptr, nullptr) || (say("This copy of the mod doesn't know a server"), false); }
    bool busy() const { return list_.on || get_.on || put_.on || !drops_.empty(); }
    void begin() { if (!busy()) fresh_ = true, rounds_ = 0, hello_ = 0; }
    // The server and the key: your own relay's, or what came with the pack (there the key friends host with)
    static bool place(std::string* name, uint16_t* port, std::string* key, bool* own = nullptr) {
        if (!kCoop) return false;  // edition.h: also with a server in multiplayer.txt from the friends' edition. Or a saved dupe says it was sent, and nothing is
        const bool mine = !g_relay.empty() && !g_relayKey.empty();
        const std::string &at = mine ? g_relay : g_listName, &k = mine ? g_relayKey : g_hostKey;
        if (at.empty() || k.empty()) return false;
        const size_t colon = at.rfind(':');
        const int p = colon == std::string::npos ? 0 : atoi(at.c_str() + colon + 1);
        if (name) *name = at.substr(0, colon);
        if (port) *port = p > 0 && p < 65536 ? uint16_t(p) : net::kRelayPort;
        if (key) *key = k;
        if (own) *own = mine;
        return true;
    }
    bool me() {  // who you are there: a number made from this PC's secret
        if (haveMe_) return true;
        uint8_t secret[16], h[32];
        bool good = false;
        char b[200];
        if (FILE* f = file(L"Rykers\\mydupes.txt", L"rb")) {
            net::ListKey k;
            while (fgets(b, sizeof b, f)) if (!strncmp(b, "secret=", 7) && net::readListKey(std::string(b + 7).substr(0, 32), &k)) memcpy(secret, k.data(), 16), good = true;
            fclose(f);
            const std::wstring p = modsDir() + L"Rykers\\mydupes.txt";
            if (!good) MoveFileExW(p.c_str(), (p + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        if (!good) {
            if (!net::randomBytes(secret, 16)) return false;
            FILE* f = file(L"Rykers\\mydupes.txt", L"wbx");  // x: never over one that is there but couldn't be read just now
            if (!f) return false;
            fprintf(f, "# Shows the server which dupes are yours, so that only you can change them or take them off. Keep it, and give it to nobody.\r\nsecret=");
            for (const uint8_t c : secret) fprintf(f, "%02x", c);
            fprintf(f, "\r\n");
            if (fclose(f)) return false;
        }
        if (!net::hashOf(secret, 16, "rykers dupe owner", 17, h)) return false;
        SecureZeroMemory(secret, sizeof secret);
        memcpy(me_, h, 16);
        uint8_t t[33] = "rykers dupe owner";
        memcpy(t + 17, me_, 16);
        if (!net::hashOf(nullptr, 0, t, 33, h)) return false;
        memcpy(tag_, h, 4);
        return haveMe_ = true;
    }
    std::array<uint8_t, 16> masked() const {
        uint8_t t[27] = "rykers mask", h[32] = {};
        memcpy(t + 11, pass_, 16);
        net::hashOf(key_.data(), key_.size(), t, 27, h);
        std::array<uint8_t, 16> m;
        for (size_t i = 0; i < 16; ++i) m[i] = uint8_t(h[i] ^ me_[i]);
        return m;
    }

    bool open(ULONGLONG t) {
        if (!kCoop) return end(CLOUD_SILENT, nullptr), false;  // edition.h
        std::string name;
        if (!place(&name, &port_, &key_)) return end(CLOUD_SILENT, nullptr), false;
        if (!lookBy_) look_.ask(name), lookBy_ = t + 5000;
        uint32_t ip = 0;
        if (!look_.ready(&ip) && t < lookBy_) return false;
        look_.stop();
        lookBy_ = 0;
        WSADATA w;
        if (!ip || (!wsa_ && WSAStartup(MAKEWORD(2, 2), &w))) return end(CLOUD_SILENT, "The server doesn't answer"), false;
        wsa_ = true;
        sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        u_long on = 1;
        BOOL no = FALSE;
        DWORD n = 0;
        int room = 1 << 18;
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_port = htons(port_);
        at.sin_addr.s_addr = ip;
        if (sock_ != INVALID_SOCKET) {
            WSAIoctl(sock_, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, nullptr, 0, &n, nullptr, nullptr);
            setsockopt(sock_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&room), sizeof room);
        }
        // connected: Windows then only lets through what comes from there
        if (sock_ == INVALID_SOCKET || ioctlsocket(sock_, FIONBIO, &on) || connect(sock_, reinterpret_cast<sockaddr*>(&at), sizeof at)) return end(CLOUD_SILENT, "The server doesn't answer"), false;
        passed_ = alive_ = false;
        hello_ = t;
        next_ = 0;
        return true;
    }
    void close() {
        if (sock_ != INVALID_SOCKET) closesocket(sock_);
        sock_ = INVALID_SOCKET;
        passed_ = false;
    }
    void end(CloudState s, const char* why) {  // nothing more to hope for
        const bool went = std::any_of(put_.sent.begin(), put_.sent.end(), [](ULONGLONG s) { return s != 0; });  // then its last answer may be what got lost
        if (why && (put_.on || get_.on || !drops_.empty())) say(!put_.on ? why : std::string(why) + (went ? ". Refresh the list to see if your dupe is up there" : put_.instead ? still(put_.instead) : ". Your dupe isn't up there"));
        list_ = get_ = Get{};
        put_ = Put{};
        drops_.clear();
        moved_ = 0;
        state_ = s;
        lookBy_ = 0;
        close();
    }
    void knock(ULONGLONG t) {
        if (!hello_) hello_ = t;
        if (rounds_ > 2 || t - hello_ > 5000) return end(alive_ && !wasHere_ ? CLOUD_OLD : CLOUD_SILENT, alive_ && !wasHere_ ? "The server doesn't keep dupes yet" : "The server doesn't answer");
        if (alive_ && !wasHere_ && t - hello_ > 3500) return end(CLOUD_OLD, "The server doesn't keep dupes yet");
        if (t < next_) return;
        next_ = t + 600;
        uint8_t b[64] = {'R', 'V', 12};
        if (nonceFor_ != hello_) {  // one for all of this round, so that an answer may take longer than the next knock
            if (!net::randomBytes(nonce_, 16)) return;
            nonceFor_ = hello_;
        }
        memcpy(b + 3, nonce_, 16);
        ::send(sock_, reinterpret_cast<const char*>(b), sizeof b, 0);
        if (t - hello_ > 500) {  // is there a relay at all? Every version answers this one
            uint8_t r[51] = {'R', 'V', 1};
            memcpy(r + 3, nonce_, 16);
            ::send(sock_, reinterpret_cast<const char*>(r), sizeof r, 0);
        }
    }
    void send(uint8_t what, const net::Out& rest) {
        std::vector<uint8_t> text = {'r', 'y', 'k', 'e', 'r', 's', ' ', 'd', 'u', 'p', 'e'}, b = {'R', 'V', 12};
        text.insert(text.end(), pass_, pass_ + 16);
        text.push_back(what);
        text.insert(text.end(), rest.b.begin(), rest.b.end());
        uint8_t h[32];
        if (!net::hashOf(key_.data(), key_.size(), text.data(), text.size(), h)) return;
        b.insert(b.end(), pass_, pass_ + 16);
        b.insert(b.end(), h, h + 16);
        b.insert(b.end(), text.begin() + 27, text.end());
        ::send(sock_, reinterpret_cast<const char*>(b.data()), int(b.size()), 0);
    }
    void ask(Get& g, ULONGLONG t) {
        if (t < g.next) return;
        g.next = t + 700;
        size_t first = 0;
        while (first < g.here.size() && g.here[first]) ++first;
        uint16_t which = 0;
        g.waiting = 0;
        for (size_t i = 0; i < 16; ++i) if (!g.known || (first + i < g.here.size() && !g.here[first + i])) which |= uint16_t(1 << i), ++g.waiting;
        net::Out o;
        o.put(g.id).put(uint16_t(first)).put(which).put(uint64_t(0));
        send(1, o);
    }
    void push(ULONGLONG t) {
        if (put_.begun && t - put_.word > 2500) put_.begun = false, put_.next = 0;  // it knows nothing of it any more?
        if (!put_.begun) {
            if (t < put_.next) return;
            put_.next = t + 700;
            const std::string by = cloudPlain(g_name, 16, "Somebody");
            net::Out o;
            o.bytes(put_.job, 8).bytes(masked().data(), 16).put(uint32_t(put_.text.size())).bytes(put_.sum, 16);
            o.put(uint8_t(put_.name.size())).bytes(put_.name.data(), put_.name.size()).put(uint8_t(by.size())).bytes(by.data(), by.size());
            return send(2, o);
        }
        int flying = 0;
        for (size_t i = 0; i < put_.here.size(); ++i) flying += !put_.here[i] && put_.sent[i] && t - put_.sent[i] < 900;
        for (size_t i = 0; i < put_.here.size() && flying < 12 && may_ > 0; ++i) {
            if (put_.here[i] || (put_.sent[i] && t - put_.sent[i] < 900)) continue;
            const size_t at = i * kCloudPiece, n = std::min(kCloudPiece, put_.text.size() - at);
            net::Out o;
            o.bytes(put_.job, 8).put(uint16_t(i)).bytes(put_.text.data() + at, n);
            send(3, o);
            put_.sent[i] = t;
            may_ -= float(n + 100);
            ++flying;
        }
    }

    void hear(const uint8_t* b, size_t n, ULONGLONG t) {
        if (n < 19 || b[0] != 'R' || b[1] != 'V') return;
        if (b[2] == 2 && !memcmp(b + 3, nonce_, 16)) alive_ = true;  // an answer to "is there a relay at all"
        if (b[2] != 13 || n < 36) return;
        const uint8_t what = b[35];
        net::In i{b + 36, n - 36};
        if (what == 10) {
            if (i.n != 16 || memcmp(b + 3, passed_ ? pass_ : nonce_, 16)) return;
            i.bytes(pass_, 16);
            passed_ = wasHere_ = true;
            heard_ = t;
            list_.next = get_.next = put_.next = nextDrop_ = 0;
            return;
        }
        if (!passed_ || memcmp(b + 3, pass_, 16)) return;
        if (what == 12 && i.n == 1 && i.p[0] == 2) return end(CLOUD_SILENT, nullptr), say("The server doesn't take your key any more. You need a newer pack");
        std::vector<uint8_t> text = {'r', 'y', 'k', 'e', 'r', 's', ' ', 'd', 'u', 'p', 'e', 'd'};
        text.insert(text.end(), pass_, pass_ + 16);
        text.insert(text.end(), b + 35, b + n);
        uint8_t h[32];
        if (!net::hashOf(key_.data(), key_.size(), text.data(), text.size(), h) || memcmp(h, b + 19, 16)) return;
        heard_ = t;
        rounds_ = 0;
        if (what == 11) piece(i);
        else if (what == 12) {
            i.get<uint8_t>();
            if (i.get<uint32_t>() != get_.id || !i.ok || !get_.on) return;
            get_ = Get{};
            say("That dupe isn't there any more");
            refresh();
        } else if (what == 13) going(i, t);
        else if (what == 14) {
            const uint32_t id = i.get<uint32_t>();
            const uint8_t how = i.get<uint8_t>();
            if (!i.ok || drops_.empty() || drops_[0] != id) return;
            drops_.erase(drops_.begin());
            nextDrop_ = 0;
            const bool renamed = id == moved_;
            if (renamed) moved_ = 0;
            if (how > 1) return say(how == 2 ? "That dupe isn't yours, so it stays" : "The server couldn't take it off. Try again later");
            list.erase(std::remove_if(list.begin(), list.end(), [&](const CloudDupe& d) { return d.id == id; }), list.end());
            if (renamed) return refresh();
            if (how) return say("That dupe isn't there any more"), refresh();  // it may be up there again under another number
            say("Taken off the server");
        }
    }
    void piece(net::In& i) {
        const uint32_t id = i.get<uint32_t>();
        uint8_t sum[8];
        i.bytes(sum, 8);
        const uint32_t size = i.get<uint32_t>();
        const size_t number = i.get<uint16_t>(), at = number * kCloudPiece;
        Get& g = id ? get_ : list_;
        if (!i.ok || !g.on || g.id != id || size > kCloudText || i.n != (at < size ? std::min<size_t>(kCloudPiece, size - at) : 0)) return;
        if (!g.known || memcmp(sum, g.sum, 8) || size != g.size) {  // the list can change on the way: then from the start
            if (g.known && ++g.again > 8) {
                g = Get{};
                if (!id) state_ = CLOUD_SILENT;
                else say("That dupe couldn't be fetched");
                return;
            }
            memcpy(g.sum, sum, 8);
            g.size = size;
            g.known = true;
            g.data.assign(size, '\0');
            g.here.assign((size + kCloudPiece - 1) / kCloudPiece, 0);
            g.left = g.here.size();
        }
        if (number < g.here.size() && !g.here[number]) {
            g.here[number] = 1;
            --g.left;
            if (i.n) memcpy(&g.data[at], i.p, i.n);
        }
        if (g.left) {
            if (--g.waiting <= 0) g.next = 0;
            return;
        }
        uint8_t h[32];
        const bool good = net::hashOf(nullptr, 0, g.data.data(), g.data.size(), h) && !memcmp(h, g.sum, 8);
        if (!id) return read(good);
        const Get all = std::move(get_);
        get_ = Get{};
        if (!good || !cloudIsBuild(all.data)) return say("That dupe is broken");
        whole_ = all.id;
        wholeName_ = all.name;
        wholeText_ = all.data;
    }
    void read(bool good) {
        const std::string data = std::move(list_.data);
        list_ = Get{};
        state_ = good ? CLOUD_HERE : CLOUD_SILENT;
        if (!good) return;
        if (!haveMe_ && GetFileAttributesW((modsDir() + L"Rykers\\mydupes.txt").c_str()) != INVALID_FILE_ATTRIBUTES) me();
        list.clear();
        net::In i{reinterpret_cast<const uint8_t*>(data.data()), data.size()};
        while (i.n && i.ok && list.size() < kCloudMost) {
            CloudDupe d;
            uint8_t whose[4];
            char s[256];
            d.id = i.get<uint32_t>();
            i.bytes(whose, 4);
            d.parts = i.get<uint16_t>();
            d.bytes = i.get<uint32_t>();
            d.when = i.get<uint32_t>();
            size_t n = i.get<uint8_t>();
            if (!i.bytes(s, n)) break;
            d.name = cloudPlain(std::string(s, n), kCloudName, "Dupe");
            n = i.get<uint8_t>();
            if (!i.bytes(s, n)) break;
            d.by = cloudPlain(std::string(s, n), 16, "Somebody");
            d.mine = haveMe_ && !memcmp(whose, tag_, 4);
            if (i.ok && d.id) list.push_back(std::move(d));
        }
    }
    void going(net::In& i, ULONGLONG t) {
        uint8_t job[8];
        if (!i.bytes(job, 8)) return;
        const uint8_t how = i.get<uint8_t>();
        i.get<uint32_t>();
        if (!i.ok || !put_.on || memcmp(job, put_.job, 8)) return;
        if (!how) {
            put_.begun = true;
            put_.word = t;
            for (size_t k = 0; k < put_.here.size() && k / 8 < i.n; ++k) put_.here[k] = (i.p[k / 8] >> (k % 8)) & 1;
            return;
        }
        const std::string name = put_.name;
        const uint32_t old = put_.instead;
        put_ = Put{};
        const char* const why[] = {"", "", "You have 25 dupes on the server. Take one off first", "The server is full. Take an old dupe off first", "That dupe is too big for the server",
                                   "The server didn't take that dupe", "The server is busy. Try again in a few minutes", "The server has no room just now"};
        say(how == 1 ? "Your friends can now get \"" + name + "\" from the server" : (how < 8 ? why[how] : "The server didn't take that dupe") + still(old));
        if (how != 1) return;
        refresh();
        if (old) moved_ = old, remove(old);
    }

    CloudState state_ = CLOUD_ASKING;
    Get list_, get_;
    Put put_;
    std::vector<uint32_t> drops_;
    uint32_t whole_ = 0, moved_ = 0;  // moved_: goes because it has another name now
    std::string wholeName_, wholeText_, key_;
    SOCKET sock_ = INVALID_SOCKET;
    net::Lookup look_;
    uint16_t port_ = 0;
    uint8_t pass_[16] = {}, nonce_[16] = {}, me_[16] = {}, tag_[4] = {};
    bool wsa_ = false, passed_ = false, alive_ = false, wasHere_ = false, haveMe_ = false, fresh_ = false;  // alive_: some relay answers; wasHere_: one that keeps dupes did
    int rounds_ = 0;
    float may_ = 0;
    ULONGLONG lookBy_ = 0, last_ = 0, idle_ = 0, heard_ = 0, hello_ = 0, nonceFor_ = 0, next_ = 0, nextDrop_ = 0;
} g_cloud;

// ---- For the Dupes tab ----
inline CloudState cloudState() { return g_cloud.state(); }  // ASKING from the start until the first answer; cloudList() keeps what it had meanwhile
inline const std::vector<CloudDupe>& cloudList() { return g_cloud.list; }  // the newest first
inline void cloudRefresh() { g_cloud.refresh(); }
inline bool cloudSave(const std::string& name, const std::string& text, uint32_t instead = 0) { return g_cloud.save(name, text, instead); }  // the same name again takes the place of your old one
inline void cloudFetch(uint32_t id) { g_cloud.fetch(id); }
inline bool cloudGot(uint32_t* id, std::string* name, std::string* text) { return g_cloud.got(id, name, text); }
inline void cloudRemove(uint32_t id) { g_cloud.remove(id); }
inline bool cloudMayRemove(const CloudDupe& d) { return d.mine || g_cloud.own(); }
inline int cloudProgress() { return g_cloud.progress(); }
inline bool cloudSaid(std::string* what) {
    if (g_cloud.said.empty()) return false;
    *what = g_cloud.said[0];
    g_cloud.said.erase(g_cloud.said.begin());
    return true;
}
inline void cloudTick(ULONGLONG t) { g_cloud.tick(t); }
