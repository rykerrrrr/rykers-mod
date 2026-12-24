// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// The online guard. The hard rule of this project (docs\GOAL.md, section 0): nobody may use Rykers Mod in Rockstar's online game.
// This file decides; it changes nothing in the game. input.cpp (SandboxInput.dll) and online.h (Sandbox.asi) both ask it, each for itself.
//
// Closed is the normal state. The mod opens only while ALL of these are seen to be true, and every one of them is looked at again all the time:
//   build    the game's program is a version we have tested (kTested). Any other one, also a newer one of Rockstar's: off.
//   program  the game's own online commands in it are still the empty ones of that version. Build 1.0.2.1 has no online game in it at all: "is this an
//            online script" answers no and "am I the host" yes, whatever happens, and only player 0 can be there. The machine code of those is compared.
//   wall     the game can't reach the internet: its ways out (Winsock, WinHTTP) lead into the program that runs it (Vodka), not to Windows, and that
//            one refuses an address outside this PC. Asked with a UDP socket, which sends nothing when it is given an address.
//   alone    the game itself says that nobody else plays along in its own session (online.h asks it).
// Something is wrong: OFF, and nothing in here leads back from OFF. Only a new start of the game does.
// Something can't be seen: closed at once; for more than kBlindMs, or more than kMostLost times: OFF as well.
//
// What is told apart: our co-op, our relay and a private SixM server make connections of their OWN, in their own files, and never touch the game's.
// So none of the four changes with them, and there is no exception for them here: no "co-op is on, so it's fine", no list of servers, no setting,
// no file and no environment variable that is read. That is why there is nothing in a settings file that could be changed to get past it.
//
// Not used: IS_PLAYER_ONLINE (BD224F14ACBC17C1). That name is a guess in the native list. In build 1.0.2.1 it looks at something the player is on or in
// and has nothing to do with the internet (read in the program at +0x4515980), so it would switch the mod off for no reason, and never for the right one.
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <psapi.h>
#include <stdint.h>
#include <string.h>

#include <atomic>
#pragma comment(lib, "ws2_32.lib")

namespace guard {
enum State { CHECKING = 0, OPEN = 1, OFF = 2 };
enum Reason { NONE = 0, OTHER_BUILD, ONLINE_CODE, NO_WALL, OTHERS, BLIND, NO_FILE, REASONS };
enum Fact : uint8_t { NOT_YET, GOOD, BAD };
struct Facts {
    Fact build = NOT_YET, program = NOT_YET, wall = NOT_YET, alone = NOT_YET;
    bool good() const { return build == GOOD && program == GOOD && wall == GOOD && alone == GOOD; }
};
constexpr ULONGLONG kBlindMs = 3000;
constexpr int kMostLost = 3;

inline const char* words(int why) {  // what the player reads: one message, once
    switch (why) {
        case OTHER_BUILD: return "Rykers Mod is off: it hasn't been tested with this version of the game yet. Nothing was changed. Look for an update of the mod";
        case ONLINE_CODE:
        case OTHERS: return "Rykers Mod is off: this looks like an online game, and the mod never runs in Rockstar's online. To use it, close the game and start it again in single player";
        case NO_WALL: return "Rykers Mod is off: this game can reach the internet. The mod only runs where the game itself is kept offline, as Vodka does";
        case NO_FILE: return "Rykers Mod is off: SandboxInput.dll is missing or too old. Put the mod in again, then start the game fresh";
        case BLIND: return "Rykers Mod is off: it couldn't make sure that this is an offline game. Close the game and start it again";
    }
    return "";
}
inline const char* name(int why) {  // for the logs
    static const char* const n[] = {"nothing", "another game version", "the game has online code", "the game can reach the internet", "others are in the game's session", "it couldn't be checked", "SandboxInput.dll is missing or old"};
    return why >= 0 && why < REASONS ? n[why] : "?";
}

// ---- The lock itself: no Windows, no game, so that test\guard.cpp can take it through every order of events ------------------
class Latch {
    std::atomic<int> state_{CHECKING}, why_{NONE};
    ULONGLONG patience_, first_ = 0, since_ = 0;  // since_: when it lost sight of something after it had been open
    int lost_ = 0;
    bool was_ = false;

public:
    explicit Latch(ULONGLONG patience = 0) : patience_(patience) {}  // how long the first look may take before it is OFF; 0: as long as it wants, closed
    int state() const { return state_; }
    int why() const { return why_; }
    bool wasOpen() const { return was_; }
    void close(int why) {  // any thread. The first reason stays
        int none = NONE;
        why_.compare_exchange_strong(none, why > NONE && why < REASONS ? why : int(BLIND));
        state_ = OFF;
    }
    int step(const Facts& f, ULONGLONG t) {  // always from the same thread
        if (state_ == OFF) return OFF;
        const int bad = f.build == BAD ? OTHER_BUILD : f.program == BAD ? ONLINE_CODE : f.wall == BAD ? NO_WALL : f.alone == BAD ? OTHERS : NONE;
        if (bad) return close(bad), OFF;
        int is = state_;
        if (f.good()) {
            is = CHECKING;  // only from CHECKING: a close() of another thread in between stays
            if (state_.compare_exchange_strong(is, OPEN)) was_ = true;
            return state_;
        }
        if (is == OPEN && state_.compare_exchange_strong(is, CHECKING)) ++lost_, since_ = t;
        if (!first_) first_ = t ? t : 1;
        if (was_ ? lost_ > kMostLost || t - since_ >= kBlindMs : patience_ && t - first_ >= patience_) close(BLIND);
        return state_;
    }
};

// ---- The versions that have been tested. A new one gets a row here once somebody has played with it, never before ------------
struct Code { uint32_t at; uint8_t n, is[14]; const char* what; };
struct Way { uint32_t at; const char* what; };
struct Build {
    const char* name;
    uint32_t stamp, size;  // of the program's header
    const Code* code;
    int codes;
    const Way* ways;  // where the program keeps the addresses of its ways out
    int count;
};
constexpr Code k1021Code[] = {
    {0x4C14CCE, 14, {0x48, 0x8B, 0x46, 0x08, 0x48, 0x89, 0xF9, 0x48, 0xC7, 0x00, 0x00, 0x00, 0x00, 0x00}, "NETWORK_GET_THIS_SCRIPT_IS_NETWORK_SCRIPT: always no"},
    {0x4C1505E, 14, {0x48, 0x8B, 0x46, 0x08, 0x48, 0x89, 0xF9, 0x48, 0xC7, 0x00, 0x01, 0x00, 0x00, 0x00}, "NETWORK_IS_HOST_OF_THIS_SCRIPT: always yes"},
    {0x4C148BE, 14, {0x48, 0x8B, 0x46, 0x08, 0x48, 0x89, 0xF9, 0x48, 0xC7, 0x00, 0x00, 0x00, 0x00, 0x00}, "NETWORK_CAN_BAIL: always no, there is no session to leave"},
    {0x4C15163, 5, {0xE8, 0x88, 0x31, 0xA2, 0xFB}, "NETWORK_IS_PLAYER_ACTIVE asks the next one"},
    {0x6382F0, 6, {0x84, 0xC9, 0x0F, 0x94, 0xC0, 0xC3}, "is it player 0? Nobody else can be there"},
};
constexpr Way k1021Ways[] = {{0x6793CD0, "connect"}, {0x6793CC0, "bind"}, {0x6793D48, "sendto"}, {0x6793CE0, "getaddrinfo"}, {0x6793CE8, "gethostbyname"}, {0x6793E58, "WinHttpConnect"}, {0x6793E68, "WinHttpOpen"}};  // connect first: see refuses()
constexpr Build kTested[] = {{"1.0.2.1", 1794606036u, 0x0B06D000u, k1021Code, 5, k1021Ways, 7}};

// ---- Looking. Everything is read with ReadProcessMemory: a wrong address is "can't be seen", never a crash -------------------
inline bool read(uint64_t at, void* to, size_t n) {
    SIZE_T got = 0;
    return at > 0xFFFF && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n, &got) && got == n;
}
inline Fact buildOf(uint64_t base, const Build** is) {
    uint32_t pe = 0, stamp = 0, size = 0;
    *is = nullptr;
    if (!base || !read(base + 0x3C, &pe, 4)) return NOT_YET;
    if (pe < 0x40 || pe > 0x1000) return BAD;
    if (!read(base + pe + 8, &stamp, 4) || !read(base + pe + 0x50, &size, 4)) return NOT_YET;
    for (const Build& b : kTested)
        if (b.stamp == stamp && b.size == size) return *is = &b, GOOD;
    return BAD;
}
inline Fact programOf(uint64_t base, const Build& b) {
    Fact f = GOOD;
    for (int i = 0; i < b.codes; ++i) {
        uint8_t is[14];
        if (!read(base + b.code[i].at, is, b.code[i].n)) f = NOT_YET;
        else if (memcmp(is, b.code[i].is, b.code[i].n)) return BAD;
    }
    return f;
}
inline HMODULE fileOf(uint64_t at) {
    HMODULE m = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at), &m) ? m : nullptr;
}
// Do all the ways out lead into the program that runs the game? Not to Windows itself (the game would be on the internet), and not into the game: on a
// version for Windows the game is that program, and this is BAD there
inline Fact waysOf(uint64_t base, const Build& b) {
    const HMODULE runner = GetModuleHandleW(nullptr);
    if (reinterpret_cast<uint64_t>(runner) == base) return BAD;
    Fact f = GOOD;
    for (int i = 0; i < b.count; ++i) {
        uint64_t to = 0;
        if (!read(base + b.ways[i].at, &to, 8) || !to || to >> 63 || to < b.size) f = NOT_YET;  // still the number or the name of the call: not filled in yet
        else if (fileOf(to) != runner) return BAD;
    }
    return f;
}
// The game's own connect, given an address that belongs to nobody (192.0.2.1, kept for examples in papers: RFC 5737). On a UDP socket connect only notes
// the address, so not one byte leaves this PC, with a wall or without. The wall says "no way there".
inline Fact refuses(uint64_t connectAt) {
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) return NOT_YET;
    Fact f = NOT_YET;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s != INVALID_SOCKET) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(9);
        a.sin_addr.s_addr = htonl(0xC0000201u);
        WSASetLastError(0);
        const int r = reinterpret_cast<int(WSAAPI*)(SOCKET, const sockaddr*, int)>(connectAt)(s, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        f = r == SOCKET_ERROR && WSAGetLastError() == WSAENETUNREACH ? GOOD : BAD;
        closesocket(s);
    }
    WSACleanup();
    return f;
}

// One pair of eyes: everything but `alone`, which only a script of the game can be asked
class Eyes {
    const Build* b_ = nullptr;
    uint64_t base_ = 0, asked_ = 0;  // asked_: the connect that was tried. Another one there: tried anew

public:
    const Build* build() const { return b_; }
    void look(uint64_t base, Facts* f) {
        if (base != base_) base_ = base, asked_ = 0;
        f->build = buildOf(base, &b_);
        f->program = f->wall = NOT_YET;
        if (f->build != GOOD) return;  // nothing more is read in a program we don't know
        f->program = programOf(base, *b_);
        if (f->program != GOOD) return;
        f->wall = waysOf(base, *b_);
        uint64_t to = 0;
        if (f->wall != GOOD || !read(base + b_->ways[0].at, &to, 8)) return;
        if (to != asked_) f->wall = refuses(to), asked_ = f->wall == GOOD ? to : 0;
    }
};
inline uint64_t findGame() {  // a tested version among the loaded files, for SandboxInput.dll, which is there before the game is
    static HMODULE m[1024];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &bytes)) return 0;
    for (DWORD i = 0; i < bytes / sizeof m[0] && i < 1024; ++i) {
        const Build* b;
        if (buildOf(reinterpret_cast<uint64_t>(m[i]), &b) == GOOD) return reinterpret_cast<uint64_t>(m[i]);
    }
    return 0;
}
// What SandboxInput.dll offers (input.cpp). It can be asked, and it can be closed. There is no call that opens it.
//   int  RykersGuard(int what)       0: State, 1: Reason
//   void RykersGuardClose(int why)   OFF, until the game is started again
typedef int (*AskFn)(int);
typedef void (*CloseFn)(int);
}  // namespace guard
