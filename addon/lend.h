// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// When the script we run in has no type for what is made (next to SixM). Included by making.h after tokenFor.
//
// The create natives look their last slot up in the program of the context at TLS+0x1478: game+0x192D3C0 asks the context's vtable+0x20 (game+0x3DD2E0:
// the program of the top frame in use) and takes its error path when no type range of that program holds the token. Next to SixM, ViceHook can run its
// plugins inside one of SixM's own calls (both use PLAYER_PED_ID's handler, game+0x4504480): then SixM's context is there (sixm-host runtime\mods.rs
// our_context: one frame, the thread's main program), and that program has none of the create types. Nothing could be made, by ViceHook's spawnObject
// neither. Then the call alone goes through a context of ours: the same vtable and thread (so the same owner and the same memory), one frame whose
// program has the type: a running script's, from the game's table of script threads. Never across a WAIT: the game would go on with it.
constexpr uint64_t kTopProgramRva = 0x3DD2E0, kThreadsRva = 0x98C1840;  // the frame walk; the threads: how many (u32), at +8 the table (16 bytes a slot, the thread at +8)
const uint8_t kTopProgramSig[] = {0x48, 0x8B, 0x41, 0x48, 0x48, 0x83, 0xC0, 0x38, 0x48, 0x83, 0x78, 0xE0, 0x00, 0x48, 0x8D, 0x40, 0xC8, 0x74, 0xF5, 0x48, 0x8B, 0x40, 0x08, 0xC3};
constexpr uint64_t kCountReadRva = 0x4F61F4F, kTableReadRva = 0x4F61F83, kStateReadRva = 0x4F61EA9;  // the game's own lookup of a thread reads them like this
const uint8_t kCountRead[] = {0x44, 0x8B, 0x05, 0xEA, 0xF8, 0x95, 0x04}, kTableRead[] = {0x48, 0x8B, 0x15, 0xBE, 0xF8, 0x95, 0x04};
const uint8_t kStateRead[] = {0x8A, 0x80, 0x44, 0x03, 0x00, 0x00, 0x3C, 0x07};  // state 7: the thread has ended
constexpr uint32_t kThreadState = 0x344, kThreadId = 0x348, kThreadProgram = 0x380, kThreadContext = 0x388, kProgramCode = 0xE8;

bool lendable() {
    static int known = 0;
    if (!known)
        known = usable() && same(kTopProgramRva, kTopProgramSig, sizeof kTopProgramSig) && same(kCountReadRva, kCountRead, sizeof kCountRead) &&
                same(kTableReadRva, kTableRead, sizeof kTableRead) && same(kStateReadRva, kStateRead, sizeof kStateRead) ? 1 : -1;
    return known > 0;
}
bool running(uint64_t t) { return readable(t, kThreadContext + 8) && *reinterpret_cast<const uint8_t*>(t + kThreadState) != 7; }
bool programShaped(uint64_t p) {
    const uint32_t n = p && readable(p, kProgramCode + 8) ? rd32(p + 0x144) : 0;
    return n > 0 && n <= 64 && readable(rd64(p + 0x148), 24);
}
struct Lent { uint64_t prog = 0, thread = 0, at = 0; uint32_t token = 0; };  // at: where the program was read (the thread's, or a frame's), checked before each use
Lent g_lent[3];
ULONGLONG g_lentNone[3] = {};  // when no running script had it
int g_lookedAt = 0;  // how many running scripts the last look went through (for the log)
// A running script whose program has `type`: the one of last time while it is still there, else the first in the table: by its main program, else by
// a frame in use on its own context (a script that waits inside a function of another program keeps that frame)
Lent lender(uint64_t type) {
    const int which = type == kVehicleTask ? 1 : type == kObjectTask ? 2 : 0;
    Lent& l = g_lent[which];
    const bool still = l.prog && running(l.thread) && rd64(l.at) == l.prog &&
                       (l.at == l.thread + kThreadProgram || (rd64(l.at + 0x10) && l.at - 8 <= rd64(rd64(l.thread + kThreadContext) + 0x48)));  // a frame: still in use
    if (still && (l.token = tokenFor(l.prog, type))) return l;
    l = Lent{}, g_lookedAt = 0;
    if (g_lentNone[which] && GetTickCount64() - g_lentNone[which] < 2000) return l;  // none a moment ago: not again at once
    const uint32_t count = rd32(g_base + kThreadsRva);
    const uint64_t table = rd64(g_base + kThreadsRva + 8);
    for (int pass = 0; pass < 2 && count && count <= 1u << 16 && readable(table, count * 16ull); ++pass)
        for (uint32_t i = 0; i < count; ++i) {
            const uint64_t t = rd32(table + i * 16ull) ? rd64(table + i * 16ull + 8) : 0;
            if (!t || !running(t)) continue;
            if (scanOver()) break;
            g_lookedAt += !pass;
            uint64_t from = t + kThreadProgram, to = from, step = 8;  // pass 0: its main program
            if (pass) {  // pass 1: the frames of its own context (+0x40 the first, +0x48 the top, 0x38 bytes each)
                const uint64_t ctx = rd64(t + kThreadContext), first = ctx && rd64(ctx + 8) == t ? rd64(ctx + 0x40) : 0, top = first ? rd64(ctx + 0x48) : 0;
                if (!first || top < first || (top - first) % 0x38 || top - first > 255 * 0x38ull || !readable(first, size_t(top - first) + 0x38)) continue;
                from = first + 8, to = top + 8, step = 0x38;
            }
            for (uint64_t a = from; a <= to; a += step) {
                const uint64_t p = rd64(a);
                if ((!pass || rd64(a + 0x10)) && programShaped(p))  // a frame's +0x18: not 0 while in use
                    if (const uint32_t token = tokenFor(p, type)) return g_lentNone[which] = 0, l = Lent{p, t, a, token};
            }
        }
    g_lentNone[which] = GetTickCount64();
    return l;
}

alignas(16) uint64_t g_lendCtx[128], g_lendFrame[8], g_lendLocals[64];  // our context, its one frame, and what stands in for that frame's arguments and locals
struct AsLent {  // our context at TLS+0x1478 for one call, with `prog` in its frame; the one there before is put back after it
    uint64_t at = 0, before = 0;
    explicit AsLent(uint64_t prog) {
        if (!prog || g_slot < 0) return;
        const uint64_t blk = blockAt(g_slot), ctx = blk ? rd64(blk + 0x1478) : 0, vt = ctx && readable(ctx, 16) ? rd64(ctx) : 0;
        const uint64_t th = ctx ? rd64(ctx + 8) : 0;  // the thread the call answers as: the game reads it, so a context without one isn't copied
        if (!vt || !inImage(vt) || rd64(vt + 0x20) != g_base + kTopProgramRva || !th || !readable(th, kThreadContext + 8)) return;
        memset(g_lendCtx, 0, sizeof g_lendCtx), memset(g_lendFrame, 0, sizeof g_lendFrame), memset(g_lendLocals, 0, sizeof g_lendLocals);
        g_lendFrame[0] = rd64(prog + kProgramCode), g_lendFrame[1] = prog, g_lendFrame[2] = g_lendFrame[3] = reinterpret_cast<uint64_t>(g_lendLocals);  // +0x18 not 0: in use
        g_lendCtx[0] = vt, g_lendCtx[1] = th;  // +8: the thread the call answers as, the same as before
        g_lendCtx[0x40 / 8] = g_lendCtx[0x48 / 8] = reinterpret_cast<uint64_t>(g_lendFrame);  // the first frame and the top one
        at = blk + 0x1478, before = ctx;
        *reinterpret_cast<volatile uint64_t*>(at) = reinterpret_cast<uint64_t>(g_lendCtx);
    }
    ~AsLent() { if (at) *reinterpret_cast<volatile uint64_t*>(at) = before; }
};
uint64_t callLent(uint64_t lent) {  // nativeCall()'s first cell, made as `lent`'s program (0: as the script we run in)
    if (!guardOpen()) return 0;
    AsLent as(lent);
    if (lent && !as.at) return 0;  // never a lent token in a program it isn't from: it could name another type there
    return nativeCall()[0];
}

int g_lentSaid = 0;
// The token for a create native's last slot, from the program of the script we run in or else from a running script's; *lent is that one (0: ours).
uint32_t tokenHere(uint64_t type, uint64_t* lent, const char** why) {
    *lent = 0;
    MAKING_DIAG_DO(diagStart(type));  // diag.h (the logging build only): once, before the first make
    const uint64_t prog = program();
    const uint32_t token = prog ? tokenFor(prog, type) : 0;
    *why = prog ? "no task type for it" : "no script program";
    if (token || !prog || !lendable()) {
        MAKING_DIAG_DO(diagAfter(type, prog, token, 0));
        return token;
    }
    const Lent l = lender(type);
    MAKING_DIAG_DO(diagAfter(type, prog, l.token, l.prog));
    if (g_lentSaid < 4) {
        ++g_lentSaid;
        const uint64_t ctx = g_slot >= 0 ? rd64(blockAt(g_slot) + 0x1478) : 0, t = ctx ? rd64(ctx + 8) : 0;
        const bool known = t && readable(t, kThreadContext + 8);
        logf("making: the script this runs in (thread %u, %s) has no %s type: %s %u", known ? rd32(t + kThreadId) : 0u,
             known && rd64(t + kThreadContext) == ctx ? "its own context" : "a context not its own, SixM's?", type == kVehicleTask ? "vehicle" : type == kObjectTask ? "object" : "ped",
             l.token ? "made with the program of thread" : "no running script has it either, threads looked at:", l.token ? rd32(l.thread + kThreadId) : rd32(g_base + kThreadsRva));
    }
    *lent = l.prog;
    return l.token;
}
bool hereHas(uint64_t type) {  // whether the script we run in can make it itself (ViceHook's spawnObject can): its program has the type
    MAKING_DIAG_DO(diagStart(type));
    const uint64_t p = usable() ? program() : 0;
    const bool has = !p || tokenFor(p, type);  // no program: ViceHook says why, as before
    MAKING_DIAG_DO(if (p && has) diagAfter(type, p, 1, 0));  // a success; when it hasn't, makeObject asks tokenHere, which tells
    return has;
}
