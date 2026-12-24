// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// Read-only logging: where the create types are when nothing can be made next to SixM. Included by making.h after lend.h, only where
// MAKING_DIAG is set (Sandbox.asi; never in the pretend menu games). See STUDY.md and DIAG.md of ag\sixmdiag.
//
// Read only: it never writes game memory, and it calls no game code except program() (the current context's own frame walk, which every make calls
// already). Every other context's frames are walked here, with bounds. Each part runs inside __try. Every line starts with "diag:". Script names only as
// hashes (joaat of the lowercased text), never as text: No Spoilers.
// When: one full dump at sandbox start (before any make), one at the first failing make, then one short line for each later fail (at most 8) and one for
// the first success after a fail (at most 4). A full dump: at most 220 lines, about 1.5 s and 64 MB of records read (the image search has its own 0.8 s).
namespace mdiag {
constexpr int kMaxLines = 220, kMaxShort = 8, kMaxMade = 4, kMaxMods = 512, kMaxProgs = 1024, kMaxEntries = 24, kMaxModLines = 32, kMaxFrameLines = 8;
constexpr ULONGLONG kFullMs = 1500, kShortMs = 600, kImageMs = 800;
constexpr uint64_t kMaxBytes = 64ull << 20;
constexpr uint32_t kMaxRecs = 262144, kNo = 0xFFFFFFFFu;
constexpr uint64_t kReturnsTrueRva = 0x4870, kContextVtRva = 0x654FD20, kBuilderTlsRva = 0x192D3F9, kVhCheckRva = 0x23314, kVhIndexRva = 0xCE084;
const uint8_t kVhCheck[] = {0x8B, 0x0D, 0x6A, 0xAD, 0x0A, 0x00};  // ViceHook 0.3.3: mov ecx,[its TLS index]
constexpr uint32_t kArenaIdAt = 0x378, kWatched = 0x71BD9CF7u;   // the script that was (re)started when making worked (LIVE-CLUE.md)
const uint64_t kTypes[3] = {kObjectTask, kVehicleTask, kPedTask};
const char kLetter[3] = {'O', 'V', 'P'};
int typeIndex(uint64_t type) { return type == kObjectTask ? 0 : type == kVehicleTask ? 1 : type == kPedTask ? 2 : -1; }
char typeLetter(uint64_t type) { const int j = typeIndex(type); return j < 0 ? '-' : kLetter[j]; }
char yn(bool b) { return b ? 'y' : 'n'; }

// ---- Limits and output --------------------------------------------------------------------------------------------------
struct Budget { ULONGLONG t0, ms; uint64_t bytes; bool time, mem; };
Budget g_b = {};
int g_lines = 0, g_cap = 0;  // g_cap: the most lines now (0: none)
bool g_saidCap = false;
const char* g_capWhere = "";
void begin(int cap, ULONGLONG ms) { g_b = Budget{GetTickCount64(), ms, 0, false, false}, g_lines = 0, g_cap = cap, g_saidCap = false, g_capWhere = ""; }
bool over() {
    if (!g_b.time && GetTickCount64() - g_b.t0 > g_b.ms) g_b.time = true;
    if (!g_b.mem && g_b.bytes > kMaxBytes) g_b.mem = true;
    return g_b.time || g_b.mem;
}
bool say(const char* fmt, ...) {
    if (g_cap && g_lines >= g_cap) {
        if (!g_saidCap) g_saidCap = true, logf("diag: capped: %d lines (in %s)", g_cap, g_capWhere);
        return false;
    }
    char b[470];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    ++g_lines;
    logf("diag: %s", b);
    return true;
}
struct Buf {  // a line put together piece by piece
    char s[400];
    int n;
    Buf() : n(0) { s[0] = 0; }
    void add(const char* fmt, ...) {
        if (n >= int(sizeof s) - 1) return;
        va_list a;
        va_start(a, fmt);
        const int k = vsnprintf(s + n, sizeof s - n, fmt, a);
        va_end(a);
        if (k > 0) n = std::min<int>(int(sizeof s) - 1, n + k);
    }
};
DWORD g_code = 0;
int filter(DWORD c) { g_code = c; return EXCEPTION_EXECUTE_HANDLER; }
bool guarded(void (*f)(void*), void* arg) {  // no C++ objects here: __try
    __try {
        f(arg);
        return true;
    } __except (filter(GetExceptionCode())) {
        return false;
    }
}
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        const char c = *s >= 'A' && *s <= 'Z' ? char(*s + 32) : *s;
        h += uint8_t(c), h += h << 10, h ^= h >> 6;
    }
    h += h << 3, h ^= h >> 11, h += h << 15;
    return h;
}
// The first pointer in p+0..+0x100 to 4..63 printable bytes and a 0: the joaat of that text (never the text), and where the pointer is. 0: none
uint32_t nameHash(uint64_t p, uint32_t* off) {
    for (uint32_t o = 0; o <= 0x100; o += 8) {
        const uint64_t q = rd64(p + o);
        const size_t room = std::min<size_t>(64, 0x1000 - (q & 0xFFF));
        if (q < 0x10000 || room < 5 || !readable(q, room)) continue;
        char t[64];
        memcpy(t, reinterpret_cast<const void*>(q), room);
        size_t n = 0;
        while (n < room && t[n] >= 0x20 && t[n] < 0x7F) ++n;
        if (n >= 4 && n < room && n <= 63 && !t[n]) return *off = o, joaat(t);
    }
    return 0;
}
int findU32(uint64_t p, uint32_t len, uint32_t v) {  // where v is in p..p+len (4-byte steps), or -1
    if (!v || !readable(p, len)) return -1;
    for (uint32_t o = 0; o + 4 <= len; o += 4)
        if (*reinterpret_cast<const uint32_t*>(p + o) == v) return int(o);
    return -1;
}

// ---- Where the types are: modules (their records) and programs (their windows on modules) ------------------------------
struct Tag { int16_t slot; char kind; uint8_t frame; };  // m: a thread's main program, f: a frame of its own context, c: a frame of the current context, p: program()
void tagText(Buf& b, const Tag& t) {
    if (t.kind == 'm') b.add("s%dm", t.slot);
    else if (t.kind == 'f') b.add("s%df%u", t.slot, t.frame);
    else if (t.kind == 'c') b.add("cf%u", t.frame);
    else b.add("%c", t.kind);
}
struct Mod {
    uint64_t mod, recs, w28, w38;
    uint32_t nmax, scanned, unrd, badRun;  // unrd: the first record that couldn't be read
    uint32_t hit[3], looseIdx[3], looseN[3];  // hit: the first record with the type at +0x10; loose: the hash elsewhere in a record
    uint8_t looseOff[3];
    uint32_t refs, refN[2];
    Tag ref[2];
};
Mod g_mods[kMaxMods];
int g_nMods = 0, g_modsLost = 0;
Mod* modOf(uint64_t mod) {
    if (!mod) return nullptr;
    for (int i = 0; i < g_nMods; ++i)
        if (g_mods[i].mod == mod) return &g_mods[i];
    if (g_nMods == kMaxMods) return ++g_modsLost, nullptr;
    Mod& m = g_mods[g_nMods++];
    memset(&m, 0, sizeof m);
    m.mod = mod, m.recs = rd64(mod + 0x30), m.w28 = rd64(mod + 0x28), m.w38 = rd64(mod + 0x38), m.unrd = kNo;
    for (int j = 0; j < 3; ++j) m.hit[j] = m.looseIdx[j] = kNo;
    return &m;
}
void scanRecs(Mod& m, uint32_t a, uint32_t k, uint64_t blk) {
    const uint64_t* w = reinterpret_cast<const uint64_t*>(blk);
    for (uint32_t i = 0; i < k * 17; ++i) {
        const uint64_t v = w[i];
        for (int j = 0; j < 3; ++j)
            if (v == kTypes[j]) {
                const uint32_t idx = a + i / 17, off = (i % 17) * 8;
                if (off == 0x10) {
                    if (m.hit[j] == kNo) m.hit[j] = idx;
                } else if (!m.looseN[j]++)
                    m.looseIdx[j] = idx, m.looseOff[j] = uint8_t(off);
            }
    }
}
void scanTo(Mod& m, uint32_t want) {  // reads records [scanned, want): 1024 at a time, one by one where a block can't be read
    want = std::min(want, kMaxRecs);
    while (m.recs && m.scanned < want && !over()) {
        const uint32_t a = m.scanned, k = std::min<uint32_t>(1024, want - a);
        const uint64_t blk = m.recs + uint64_t(a) * 136;
        g_b.bytes += uint64_t(k) * 136;
        if (readable(blk, size_t(k) * 136)) {
            scanRecs(m, a, k, blk), m.badRun = 0;
        } else {
            bool any = false;
            for (uint32_t r = 0; r < k; ++r) {
                const uint64_t rec = blk + uint64_t(r) * 136;
                if (readable(rec, 136)) scanRecs(m, a + r, 1, rec), any = true;
                else if (m.unrd == kNo) m.unrd = a + r;
            }
            if (!any && ++m.badRun >= 3) { m.scanned = want; break; }  // nothing there: the rest isn't read
        }
        m.scanned = a + k;
    }
}
// What tokenFor (making.h) finds for type j in one entry of a program's table: the token, else 0 and why
uint32_t windowTok(Mod* m, uint32_t first, uint32_t end, int j, const char** why) {
    if (!m) return *why = "mod?", 0;
    if (!m->recs) return *why = "recs0", 0;
    if (end <= first) return *why = "end<=first", 0;
    const uint32_t n = end - first;
    if (n > 200000) return *why = "n>200000", 0;
    scanTo(*m, n);
    const uint32_t h = m->hit[j];
    if (h < n && h < m->scanned && (m->unrd >= n || (h >> 10) < (m->unrd >> 10))) return first + h;
    *why = m->scanned < n ? "capped" : m->unrd < n ? "unrd" : "none";
    return 0;
}
struct Prog { uint64_t p, tab; uint32_t n, tok[3]; uint8_t shape; bool capped; };
const char* const kShape[] = {"ok", "unrd", "n=0", "n>64", "tbl?"};
Prog g_progs[kMaxProgs];
int g_nProgs = 0;
Prog progOf(uint64_t p, Tag tag) {  // its shape (programShaped) and its tokens (tokenFor), as making.h finds them
    const uint64_t tab = p ? rd64(p + 0x148) : 0;
    const uint32_t n = p ? rd32(p + 0x144) : 0;
    for (int i = 0; i < g_nProgs; ++i)
        if (g_progs[i].p == p && g_progs[i].tab == tab && g_progs[i].n == n && !g_progs[i].capped) return g_progs[i];
    Prog r;
    memset(&r, 0, sizeof r);
    r.p = p, r.tab = tab, r.n = n;
    r.shape = !p || !readable(p, kProgramCode + 8) ? 1 : !n ? 2 : n > 64 ? 3 : !readable(tab, 24) ? 4 : 0;
    for (uint32_t i = 0; !r.shape && i < n; ++i) {
        const uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        const uint32_t first = rd32(e + 0x10), end = rd32(e + 0x14);
        Mod* m = modOf(rd64(e));
        if (m) {
            const uint32_t wn = end > first ? end - first : 0;
            if (m->refs < 2) m->ref[m->refs] = tag, m->refN[m->refs] = wn;
            ++m->refs;
            if (wn <= kMaxRecs) m->nmax = std::max(m->nmax, wn);
        }
        for (int j = 0; j < 3; ++j)
            if (!r.tok[j]) {
                const char* why = "";
                r.tok[j] = windowTok(m, first, end, j, &why);
                if (!r.tok[j] && !strcmp(why, "capped")) r.capped = true;
            }
    }
    if (g_nProgs < kMaxProgs) g_progs[g_nProgs++] = r;
    return r;
}
void hits(Buf& b, const Prog& p) {  // O/V/P tokens
    for (int j = 0; j < 3; ++j) b.add(p.tok[j] ? "%s%u" : "%s-", j ? "/" : "", p.tok[j]);
    if (p.capped) b.add("(capped)");
}
void letters(Buf& b, const Prog& p) { for (int j = 0; j < 3; ++j) b.add("%c", p.tok[j] ? kLetter[j] : '-'); }

// ---- Frames, walked here (never the game's walk on another context: it has no lower bound) -------------------------------
struct Walk { uint64_t first, top; int depth; const char* why; };
Walk walkOf(uint64_t ctx) {
    Walk w = {0, 0, 0, "ok"};
    if (!ctx) return w.why = "null", w;
    if (!readable(ctx, 0x50)) return w.why = "unrd", w;
    w.first = rd64(ctx + 0x40), w.top = rd64(ctx + 0x48);
    if (!w.first) w.why = "first0";
    else if (w.top + 0x38 == w.first) w.why = "empty";
    else if (w.top < w.first) w.why = "top<first";
    else if ((w.top - w.first) % 0x38) w.why = "%38";
    else if (w.top - w.first > 255 * 0x38ull) w.why = ">255";
    else if (!readable(w.first, size_t(w.top - w.first) + 0x38)) w.why = "frames unrd";
    else w.depth = int((w.top - w.first) / 0x38) + 1;
    return w;
}
uint64_t frameAt(const Walk& w, int k) { return w.first + uint64_t(k) * 0x38; }  // f0: the first (bottom) frame
int gameTop(const Walk& w) {  // the frame game+0x3DD2E0 takes: the top one in use (+0x18 not 0); -1: none (the game's walk would go on below)
    for (int k = w.depth - 1; k >= 0; --k)
        if (rd64(frameAt(w, k) + 0x18)) return k;
    return -1;
}
// The frames of ctx, top first: full lines for the top ones, then the rest in one line
void frameLines(const char* sec, const char* label, uint64_t ctx, uint64_t mainProg, uint64_t cur, int cap, Tag tag) {
    const Walk w = walkOf(ctx);
    say("%s %s ctx=%llx first=%llx top=%llx depth=%d why=%s gameTop=f%d", sec, label, ctx, w.first, w.top, w.depth, w.why, gameTop(w));
    Buf rest;
    int shown = 0;
    for (int k = w.depth - 1; k >= 0; --k) {
        const uint64_t f = frameAt(w, k), prog = rd64(f + 8);
        tag.frame = uint8_t(k);
        const Prog p = progOf(prog, tag);
        if (shown < cap) {
            Buf b;
            b.add("%s  f%d @%llx code=%llx prog=%llx live=%c %s n=%u O/V/P=", sec, k, f, rd64(f), prog, yn(rd64(f + 0x18) != 0), kShape[p.shape], p.n);
            hits(b, p);
            b.add(" ==main=%c%s", yn(prog == mainProg), prog && prog == cur ? " =program()" : "");
            say("%s", b.s), ++shown;
        } else {
            rest.add(" f%d:%c", k, rd64(f + 0x18) ? 'L' : '.');
            letters(rest, p);
        }
    }
    if (rest.n) say("%s  lower frames (L in use):%s", sec, rest.s);
}

// ---- The threads (D), also for the short lines ----------------------------------------------------------------------------
struct Totals {
    uint32_t count, used, live, shapeOk, n0, n64, tbl, unrd, ownOk, frames, mainHit[3], frameHit[3];
    int lendSlot[3], lendFrame[3];  // lender() as it would go: pass 0 main programs, pass 1 frames
    uint32_t lendId[3];
    uint64_t table;
    bool rd, capped;
};
bool mayOwn(uint64_t t) { const uint64_t vt = rd64(t); return vt && rd64(vt + 0x58) == g_base + kReturnsTrueRva; }
bool live(uint64_t t) { return readable(t, kThreadContext + 8) && *reinterpret_cast<const uint8_t*>(t + kThreadState) != 7; }
void threads(bool print, Totals& T) {
    memset(&T, 0, sizeof T);
    for (int j = 0; j < 3; ++j) T.lendSlot[j] = -1;
    T.count = rd32(g_base + kThreadsRva), T.table = rd64(g_base + kThreadsRva + 8);
    T.rd = T.count && T.count <= 1u << 16 && readable(T.table, T.count * 16ull);
    int lendPass1Slot[3] = {-1, -1, -1}, lendPass1Frame[3] = {-1, -1, -1};
    uint32_t lendPass1Id[3] = {};
    g_capWhere = "D";
    for (uint32_t i = 0; T.rd && i < T.count; ++i) {
        const uint32_t id = rd32(T.table + i * 16ull);
        const uint64_t t = rd64(T.table + i * 16ull + 8);
        if (!id || !t) continue;
        ++T.used;
        const bool rdT = readable(t, kThreadContext + 8);
        const bool isLive = live(t);
        T.live += isLive;
        const uint64_t cls = rd64(t), main = rd64(t + kThreadProgram), ctx = rd64(t + kThreadContext);
        const Prog mp = progOf(main, Tag{int16_t(i), 'm', 0});
        T.shapeOk += mp.shape == 0, T.n0 += mp.shape == 2, T.n64 += mp.shape == 3, T.tbl += mp.shape == 4, T.unrd += mp.shape == 1;
        const bool back = ctx && rd64(ctx + 8) == t;
        T.ownOk += back;
        const Walk w = walkOf(ctx);
        Buf fh;
        bool frameHas[3] = {};
        int lowest[3] = {-1, -1, -1};
        for (int k = 0; k < w.depth && k < 256; ++k) {
            const uint64_t f = frameAt(w, k), prog = rd64(f + 8);
            ++T.frames;
            if (!rd64(f + 0x18)) continue;  // not in use: lender() skips it
            const Prog p = progOf(prog, Tag{int16_t(i), 'f', uint8_t(k)});
            if (p.tok[0] | p.tok[1] | p.tok[2]) fh.add("%sf%d:", fh.n ? "," : "", k), letters(fh, p);
            for (int j = 0; j < 3; ++j)
                if (p.tok[j]) { frameHas[j] = true; if (lowest[j] < 0) lowest[j] = k; }
        }
        for (int j = 0; j < 3; ++j) {
            if (isLive) T.mainHit[j] += mp.tok[j] != 0, T.frameHit[j] += frameHas[j] && back;  // as lender() counts: live threads, frames of their own context
            if (isLive && mp.tok[j] && T.lendSlot[j] < 0) T.lendSlot[j] = int(i), T.lendFrame[j] = -1, T.lendId[j] = rd32(t + kThreadId);
            if (isLive && back && lowest[j] >= 0 && lendPass1Slot[j] < 0) lendPass1Slot[j] = int(i), lendPass1Frame[j] = lowest[j], lendPass1Id[j] = rd32(t + kThreadId);
        }
        if (!print) continue;
        uint32_t noff = 0;
        const uint32_t nh = mp.shape == 1 ? 0 : nameHash(main, &noff);
        const int nt = nh ? findU32(t, kThreadProgram, nh) : -1, wt = findU32(t, kThreadProgram, kWatched), wp = main ? findU32(main, 0x200, kWatched) : -1;
        Buf b;
        b.add("D s%u id=%x tid=%x st=%u cls=", i, id, rdT ? rd32(t + kThreadId) : 0, rdT ? *reinterpret_cast<const uint8_t*>(t + kThreadState) : 0xFFu);
        if (inImage(cls)) b.add("+%llx", cls - g_base); else b.add("%llx", cls);
        b.add(" own=%c arena=%x main=%llx %s n=%u mh=", yn(mayOwn(t)), rd32(t + kArenaIdAt), main, kShape[mp.shape], mp.n);
        letters(b, mp);
        b.add(" ctx=%llx back=%c first=%llx top=%llx dep=", ctx, yn(back), w.first, w.top);
        if (w.depth) b.add("%d", w.depth); else b.add("%s", w.why);
        b.add(" fh=%s", fh.n ? fh.s : "-");
        if (nh) b.add(" nh=%08x@p+%x", nh, noff);
        if (nt >= 0) b.add("@t+%x", nt);
        if (wt >= 0 || wp >= 0) b.add(" 71bd9cf7@%c+%x", wt >= 0 ? 't' : 'p', wt >= 0 ? wt : wp);
        say("%s", b.s);
    }
    T.capped = over();  // the lines go on when time or memory runs out; only the records aren't read any more ("(capped)")
    for (int j = 0; j < 3; ++j)
        if (T.lendSlot[j] < 0 && lendPass1Slot[j] >= 0) T.lendSlot[j] = lendPass1Slot[j], T.lendFrame[j] = lendPass1Frame[j], T.lendId[j] = lendPass1Id[j];
}
void lenders(Buf& b, const Totals& T) {
    for (int j = 0; j < 3; ++j) {
        b.add(" %c=", kLetter[j]);
        if (T.lendSlot[j] < 0) b.add("-");
        else if (T.lendFrame[j] < 0) b.add("s%d(tid %x)main", T.lendSlot[j], T.lendId[j]);
        else b.add("s%d(tid %x)f%d", T.lendSlot[j], T.lendId[j], T.lendFrame[j]);
    }
}

// ---- The full dump -----------------------------------------------------------------------------------------------------
struct Dump {
    const char* why; uint64_t type, prog;  // prog: program(), as the make saw it
    uint64_t ctx, thread, block;
    bool anyHit[3];
};
void secA(void* v) {
    Dump& d = *static_cast<Dump*>(v);
    g_capWhere = "A";
    const bool sixmHost = GetModuleHandleW(L"sixm_host.dll") != nullptr, sixm = GetModuleHandleW(L"sixm.dll") != nullptr;
    say("== %s type=%c t=%llu sixm_host.dll=%c sixm.dll=%c base=%llx usable=%c (B..F follow; f0 is a context's first frame; O/V/P = object/vehicle/ped)", d.why,
        typeLetter(d.type), GetTickCount64(), yn(sixmHost), yn(sixm), g_base, yn(usable()));
    say("A lendable=%c topProgram=%c countRead=%c tableRead=%c stateRead=%c", yn(lendable()), yn(same(kTopProgramRva, kTopProgramSig, sizeof kTopProgramSig)),
        yn(same(kCountReadRva, kCountRead, sizeof kCountRead)), yn(same(kTableReadRva, kTableRead, sizeof kTableRead)), yn(same(kStateReadRva, kStateRead, sizeof kStateRead)));
    const uint64_t arr = __readgsqword(0x58);
    Buf o;
    int others = 0;
    for (int k = 0; k < 128 && others < 8; ++k) {
        const uint64_t blk = rd64(arr + uint64_t(k) * 8), c = blk ? rd64(blk + 0x1478) : 0;
        if (c && k != g_slot) o.add(" %d:%llx/%llx", k, blk, c), ++others;
    }
    say("A g_slot=%d gs58=%llx block=%llx ctx=%llx; other slots with +1478 set:%s", g_slot, arr, d.block, d.ctx, others ? o.s : " none");
    if (d.block && readable(d.block + 0x1440, 0x50)) {
        Buf b;
        for (uint32_t off = 0x1440; off < 0x1490; off += 8) b.add(" +%x=%llx", off, rd64(d.block + off));
        say("A block:%s (+1458 arena id, +1470 arena, +1478 context)", b.s);
    } else say("A block: unreadable");
    const HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const uint64_t vb = reinterpret_cast<uint64_t>(vh);
    if (!vh) say("A vicehook: not loaded");
    else if (!readable(vb + kVhCheckRva, sizeof kVhCheck) || memcmp(reinterpret_cast<const void*>(vb + kVhCheckRva), kVhCheck, sizeof kVhCheck)) say("A vicehook=%llx: not 0.3.3's bytes", vb);
    else {
        const int vi = int(rd32(vb + kVhIndexRva));
        const uint64_t vblk = vi >= 0 && vi < 128 ? rd64(arr + uint64_t(vi) * 8) : 0, vctx = vblk ? rd64(vblk + 0x1478) : 0;
        say("A vicehook=%llx index=%d ==g_slot=%c its ctx=%llx ==ours=%c", vb, vi, yn(vi == g_slot), vctx, yn(vctx == d.ctx));
    }
    const uint64_t at = g_base + kBuilderTlsRva;
    if (!readable(at, 16)) return void(say("A builder TLS read: unreadable"));
    Buf b;
    for (int i = 0; i < 16; ++i) b.add("%02X", *reinterpret_cast<const uint8_t*>(at + i));
    if (*reinterpret_cast<const uint8_t*>(at) != 0xE8) return void(say("A builder TLS read at +%llx: %s (not a call)", kBuilderTlsRva, b.s));
    const uint64_t to = at + 5 + int64_t(*reinterpret_cast<const int32_t*>(at + 1));
    HMODULE hm = nullptr;
    char name[MAX_PATH] = "no module (allocated)";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(to), &hm) && hm) {
        char full[MAX_PATH] = "";
        GetModuleFileNameA(hm, full, MAX_PATH);
        const char* slash = strrchr(full, '\\');
        snprintf(name, sizeof name, "%s", slash ? slash + 1 : full);
    }
    Buf th;
    int index = -1;
    if (readable(to, 20)) {
        for (int i = 0; i < 20; ++i) th.add("%02X", *reinterpret_cast<const uint8_t*>(to + i));
        if ((rd32(to) & 0x00FFFBFFu) == 0x008B4865u && rd32(to + 5) == 0x58) {  // mov r64,gs:[58h]; lea r64,[r64+index*8] (larp-loader tls.rs, as SixM reads it)
            const int sib = (*reinterpret_cast<const uint8_t*>(to + 11) & 7) == 4;
            index = int(rd32(to + 12 + sib) / 8);
        }
    }
    say("A builder TLS read at +%llx: %s -> call %llx (%s) thunk=%s index=%d ==g_slot=%c", kBuilderTlsRva, b.s, to, name, th.n ? th.s : "unreadable", index, yn(index == g_slot));
}
void secB(void* v) {
    Dump& d = *static_cast<Dump*>(v);
    g_capWhere = "B";
    const uint64_t ctx = d.ctx, vt = ctx ? rd64(ctx) : 0, t = d.thread;
    const bool rdT = t && readable(t, kThreadContext + 8);
    Buf b;
    b.add("B ctx=%llx vt=", ctx);
    if (inImage(vt)) b.add("+%llx", vt - g_base); else b.add("%llx", vt);
    b.add(" (want +%llx) vt+20=", kContextVtRva);
    const uint64_t f4 = vt ? rd64(vt + 0x20) : 0;
    if (inImage(f4)) b.add("+%llx", f4 - g_base); else b.add("%llx", f4);
    b.add(" (want +%llx) thread=%llx tid=%x state=%u", kTopProgramRva, t, rdT ? rd32(t + kThreadId) : 0, rdT ? *reinterpret_cast<const uint8_t*>(t + kThreadState) : 0xFFu);
    say("%s", b.s);
    const uint64_t own = rdT ? rd64(t + kThreadContext) : 0, main = rdT ? rd64(t + kThreadProgram) : 0, cls = rdT ? rd64(t) : 0;
    Buf c;
    c.add("B class vt=");
    if (inImage(cls)) c.add("+%llx", cls - g_base); else c.add("%llx", cls);
    c.add(" mayOwn=%c ownCtx=%llx same=%c main=%llx arenaId=%x", yn(rdT && mayOwn(t)), own, yn(own && own == ctx), main, rdT ? rd32(t + kArenaIdAt) : 0);
    say("%s", c.s);
    frameLines("B", "current context frames:", ctx, main, d.prog, kMaxFrameLines, Tag{-1, 'c', 0});
    const Walk w = walkOf(ctx);
    int at = -1;
    for (int k = 0; k < w.depth; ++k)
        if (rd64(frameAt(w, k) + 8) == d.prog) at = k;
    const Prog p = progOf(d.prog, Tag{-1, 'p', 0});
    Buf e;
    e.add("B program()=%llx is f%d ==main=%c %s n=%u O/V/P=", d.prog, at, yn(d.prog && d.prog == main), kShape[p.shape], p.n);
    hits(e, p);
    e.add(" ViceHook's spawnObject check (O in program()): %s", p.tok[0] ? "has it" : "doesn't");
    say("%s", e.s);
    if (rdT && own != ctx) frameLines("B", "the thread's own context frames:", own, main, d.prog, 6, Tag{-2, 'o', 0});
    // SixM's pick, replayed read only (sixm-host runtime\mods.rs live_thread and creating_thread)
    const uint32_t count = rd32(g_base + kThreadsRva);
    const uint64_t table = rd64(g_base + kThreadsRva + 8);
    if (!count || count > 1u << 16 || !readable(table, count * 16ull)) return void(say("B sixm pick: the thread table can't be read"));
    int plain = -1, fallback = -1, owner = -1;
    for (uint32_t i = 0; i < count && plain < 0; ++i) {
        const uint32_t id = rd32(table + i * 16ull);
        const uint64_t th = rd64(table + i * 16ull + 8);
        if (!id || !th || !live(th)) continue;
        const uint64_t oc = rd64(th + kThreadContext);
        if (oc && rd64(oc + 8) == th) plain = int(i);
        else if (fallback < 0) fallback = int(i);
    }
    const bool hadOwn = plain >= 0;
    if (!hadOwn) plain = fallback;
    const uint64_t pt = plain >= 0 ? rd64(table + plain * 16ull + 8) : 0;
    if (pt && !mayOwn(pt))
        for (uint32_t i = 0; i < count && owner < 0; ++i) {
            const uint32_t id = rd32(table + i * 16ull);
            const uint64_t th = rd64(table + i * 16ull + 8);
            if (id && th && live(th) && mayOwn(th) && rd32(th + kThreadId)) owner = int(i);
        }
    const uint64_t ot = owner >= 0 ? rd64(table + owner * 16ull + 8) : 0, pick = ot ? ot : pt;
    uint64_t pprog = pick ? rd64(pick + kThreadProgram) : 0;
    if (!pprog && pt) pprog = rd64(pt + kThreadProgram);
    say("B sixm pick: plain=s%d tid=%x ownCtx=%c owner=s%d (-1: none needed or none may own) tid=%x -> thread %llx ==ctx+8=%c, its program %llx ==program()=%c", plain, pt ? rd32(pt + kThreadId) : 0, yn(hadOwn), owner,
        ot ? rd32(ot + kThreadId) : 0, pick, yn(pick && pick == t), pprog, yn(pprog && pprog == d.prog));
}
void secC(void* v) {
    Dump& d = *static_cast<Dump*>(v);
    g_capWhere = "C";
    const uint64_t p = d.prog, tab = p ? rd64(p + 0x148) : 0;
    const uint32_t n = p ? rd32(p + 0x144) : 0;
    say("C program()=%llx entries=%u table=%llx (each: module, +8, first, end; records of 136 bytes at module+0x30, the type at +0x10)", p, n, tab);
    Buf rest;
    for (uint32_t i = 0; i < n && i < 64; ++i) {
        const uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) { say("C e%u: unreadable (tokenFor stops here)", i); break; }
        if (over()) { say("C capped at e%u (time or 64 MB)", i); break; }
        const uint64_t mod = rd64(e), w8 = rd64(e + 8);
        const uint32_t first = rd32(e + 0x10), end = rd32(e + 0x14), wn = end > first ? end - first : 0;
        Mod* m = modOf(mod);
        const char* why[3] = {"", "", ""};
        uint32_t tok[3];
        for (int j = 0; j < 3; ++j) tok[j] = windowTok(m, first, end, j, &why[j]);
        if (i >= uint32_t(kMaxEntries)) {
            rest.add(" e%u:", i);
            for (int j = 0; j < 3; ++j) rest.add("%c", tok[j] ? kLetter[j] : '-');
            continue;
        }
        Buf b;
        b.add("C e%u mod=%llx +8=%llx first=%u end=%u n=%u recs=%llx rd=", i, mod, w8, first, end, wn, m ? m->recs : 0);
        if (!m) b.add("?");
        else if (m->unrd < wn) b.add("unrd@%u", m->unrd);
        else b.add("%c", yn(m->scanned >= wn));
        b.add(" O/V/P=");
        for (int j = 0; j < 3; ++j) b.add(tok[j] ? "%s%u" : "%s-", j ? "/" : "", tok[j] ? tok[j] - first : 0);
        b.add(" loose=");
        bool any = false;
        for (int j = 0; m && j < 3; ++j)
            if (m->looseN[j] && m->looseIdx[j] < wn) b.add("%c@%u+%x(x%u) ", kLetter[j], m->looseIdx[j], m->looseOff[j], m->looseN[j]), any = true;
        if (!any) b.add("- ");
        if (m && m->recs && wn && readable(m->recs + 0x10, 8)) b.add("r0=%llx", rd64(m->recs + 0x10));
        if (m && m->recs && wn && readable(m->recs + uint64_t(wn - 1) * 136 + 0x10, 8)) b.add(" rN=%llx", rd64(m->recs + uint64_t(wn - 1) * 136 + 0x10));
        b.add(" why=%s/%s/%s", tok[0] ? "hit" : why[0], tok[1] ? "hit" : why[1], tok[2] ? "hit" : why[2]);
        say("%s", b.s);
    }
    if (rest.n) say("C more entries:%s", rest.s);
}
void secD(void* v) {
    Dump& d = *static_cast<Dump*>(v);
    say("D the thread table (s<slot>; mh: main program hits; fh: hits in frames in use of its own context; nh: name hash)");
    Totals T;
    threads(true, T);
    Buf b;
    b.add("D totals: table=%llx rd=%c slots=%u used=%u live=%u shape ok=%u (unrd=%u n0=%u n>64=%u tbl?=%u) ownCtx ok=%u frames=%u live with a hit, main O/V/P=%u/%u/%u frame=%u/%u/%u lender:",
          T.table, yn(T.rd), T.count, T.used, T.live, T.shapeOk, T.unrd, T.n0, T.n64, T.tbl, T.ownOk, T.frames, T.mainHit[0], T.mainHit[1], T.mainHit[2], T.frameHit[0],
          T.frameHit[1], T.frameHit[2]);
    lenders(b, T);
    b.add(" records read=%lluKB ms=%llu%s", g_b.bytes >> 10, GetTickCount64() - g_b.t0, T.capped || over() ? " CAPPED" : "");
    say("%s", b.s);
    (void)d;
}
void secE(void* v) {
    Dump& d = *static_cast<Dump*>(v);
    g_capWhere = "E";
    say("E modules: %d seen%s (hit: record index with the type at +0x10; cov: does that window reach the hit, O/V/P)", g_nMods, g_modsLost ? " (more not kept)" : "");
    for (int i = 0; i < g_nMods && !over(); ++i) scanTo(g_mods[i], g_mods[i].nmax);
    int shown = 0, quiet = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < g_nMods; ++i) {
            const Mod& m = g_mods[i];
            const bool any = m.hit[0] != kNo || m.hit[1] != kNo || m.hit[2] != kNo || m.looseN[0] || m.looseN[1] || m.looseN[2];
            for (int j = 0; j < 3; ++j) d.anyHit[j] |= m.hit[j] != kNo;
            if (any != (pass == 0)) continue;
            if (shown >= kMaxModLines) { quiet += pass == 1; continue; }
            Buf b;
            b.add("E m%d mod=%llx +28=%llx +38=%llx recs=%llx nmax=%u read=%u unrd=", i, m.mod, m.w28, m.w38, m.recs, m.nmax, m.scanned);
            if (m.unrd == kNo) b.add("-"); else b.add("%u", m.unrd);
            b.add(" O/V/P=");
            for (int j = 0; j < 3; ++j) b.add(m.hit[j] != kNo ? "%s%u" : "%s-", j ? "/" : "", m.hit[j]);
            for (int j = 0; j < 3; ++j)
                if (m.looseN[j]) b.add(" loose%c=%u+%x(x%u)", kLetter[j], m.looseIdx[j], m.looseOff[j], m.looseN[j]);
            b.add(" refs=%u", m.refs);
            for (uint32_t r = 0; r < m.refs && r < 2; ++r) {
                b.add(" ");
                tagText(b, m.ref[r]);
                b.add("[n=%u cov=", m.refN[r]);
                for (int j = 0; j < 3; ++j) b.add("%c", m.hit[j] == kNo ? '-' : m.hit[j] < m.refN[r] ? 'y' : 'n');
                b.add("]");
            }
            say("%s", b.s), ++shown;
        }
    if (quiet) say("E %d more modules without any hit", quiet);
    say("E any module with the type at +0x10: O=%c V=%c P=%c%s", yn(d.anyHit[0]), yn(d.anyHit[1]), yn(d.anyHit[2]), over() ? " (CAPPED: not every module read)" : "");
}
void secF(void* v) {  // only for a type no module has: the game image, once
    Dump& d = *static_cast<Dump*>(v);
    g_capWhere = "F";
    if (d.anyHit[0] && d.anyHit[1] && d.anyHit[2]) return;
    const uint64_t recBytes = g_b.bytes;  // its own budget: the 64 MB of records (often used up when no module has the type) mustn't skip it
    g_b.t0 = GetTickCount64(), g_b.ms = kImageMs, g_b.time = false, g_b.bytes = 0, g_b.mem = false;
    uint64_t found[3][2] = {};
    int nf[3] = {};
    uint64_t a = g_base, readKB = 0;
    MEMORY_BASIC_INFORMATION mi;
    while (a < g_base + kImageSize && !over() && VirtualQuery(reinterpret_cast<void*>(a), &mi, sizeof mi)) {
        const uint64_t end = std::min<uint64_t>(uint64_t(mi.BaseAddress) + mi.RegionSize, g_base + kImageSize);
        if (mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (mi.Protect & 0xEE)) {
            for (uint64_t q = (a + 7) & ~7ull; q + 8 <= end; q += 8) {
                const uint64_t w = *reinterpret_cast<const uint64_t*>(q);
                for (int j = 0; j < 3; ++j)
                    if (w == kTypes[j] && !d.anyHit[j] && nf[j] < 2) found[j][nf[j]++] = q - g_base;
                if ((q & 0xFFFFF) == 0 && over()) break;
            }
            readKB += (end - a) >> 10;
        }
        a = end;
    }
    for (int j = 0; j < 3; ++j)
        if (!d.anyHit[j]) {
            if (!nf[j]) say("F image: %c nowhere%s", kLetter[j], over() ? " (CAPPED)" : "");
            else say("F image: %c at +%llx%s%llx", kLetter[j], found[j][0], nf[j] > 1 ? " and +" : "", nf[j] > 1 ? found[j][1] : 0ull);
        }
    say("F image read %lluMB in %llums%s", readKB >> 10, GetTickCount64() - g_b.t0, over() ? " CAPPED" : "");
    g_b.bytes = recBytes;
}
void reset() { g_nMods = 0, g_modsLost = 0, g_nProgs = 0; }
Dump snapshot(const char* why, uint64_t type, uint64_t prog) {
    Dump d;
    memset(&d, 0, sizeof d);
    d.why = why, d.type = type, d.prog = prog;
    d.block = g_slot >= 0 ? blockAt(g_slot) : 0, d.ctx = d.block ? rd64(d.block + 0x1478) : 0, d.thread = d.ctx ? rd64(d.ctx + 8) : 0;
    return d;
}
void full(const char* why, uint64_t type, uint64_t prog) {
    begin(kMaxLines, kFullMs), reset();
    const ULONGLONG t0 = GetTickCount64();
    Dump d = snapshot(why, type, prog);
    void (*const parts[])(void*) = {secA, secB, secC, secD, secE, secF};
    const char* const names = "ABCDEF";
    for (int i = 0; i < 6; ++i)
        if (!guarded(parts[i], &d)) say("section %c: fault %08lX", names[i], g_code);
    say("== end of %s dump: %d lines, %lluKB of records, %llums in all", why, g_lines + 1, g_b.bytes >> 10, GetTickCount64() - t0);
}

// ---- When ----------------------------------------------------------------------------------------------------------------
bool g_startDone = false, g_failSince = false;
int g_fails = 0, g_shorts = 0, g_mades = 0;
ULONGLONG g_queued = 0;
int g_queuedTimes = 0;
bool startWanted() { return !g_startDone && g_queuedTimes < 6; }  // cheap: menu.h asks it first, before anything that calls the game
bool startOwed(ULONGLONG t) {  // menu.h: a job to put on the worker fiber at sandbox start, once (again after 10 s if it didn't run; 6 times at most)
    if (!startWanted() || (g_queued && t - g_queued < 10000)) return false;
    g_queued = t, ++g_queuedTimes;
    return true;
}
struct Short { uint64_t type, prog, lent; bool made; };
void shortLine(void* v) {
    const Short& s = *static_cast<const Short*>(v);
    begin(0, kShortMs), reset();
    const Dump d = snapshot("", s.type, s.prog);
    const bool rdT = d.thread && readable(d.thread, kThreadContext + 8);
    const uint64_t main = rdT ? rd64(d.thread + kThreadProgram) : 0;
    const Prog p = progOf(s.prog, Tag{-1, 'p', 0});
    Buf b;
    if (s.made) {
        const Walk w = walkOf(d.ctx);
        int at = -1;
        for (int k = 0; k < w.depth; ++k)
            if (rd64(frameAt(w, k) + 8) == s.prog) at = k;
        uint32_t off = 0;
        const uint32_t nh = s.lent ? nameHash(s.lent, &off) : s.prog ? nameHash(s.prog, &off) : 0;  // of the program it was made with
        b.add("made after fail t=%llu type=%c ctx=%llx tid=%x own=%c prog=%llx ==main=%c frame=f%d of depth %d nh(made with)=%08x lent=", GetTickCount64(), typeLetter(s.type), d.ctx,
              rdT ? rd32(d.thread + kThreadId) : 0, yn(rdT && rd64(d.thread + kThreadContext) == d.ctx), s.prog, yn(s.prog && s.prog == main), at, w.depth, nh);
        if (s.lent) b.add("%llx", s.lent); else b.add("-");
        say("%s", b.s);
        return;
    }
    Totals T;
    threads(false, T);
    b.add("fail#%d t=%llu type=%c ctx=%llx tid=%x own=%c prog=%llx ==main=%c cur=", g_fails, GetTickCount64(), typeLetter(s.type), d.ctx, rdT ? rd32(d.thread + kThreadId) : 0,
          yn(rdT && rd64(d.thread + kThreadContext) == d.ctx), s.prog, yn(s.prog && s.prog == main));
    hits(b, p);
    b.add(" live=%u shapeok=%u ownCtx=%u hit main=%u/%u/%u frame=%u/%u/%u lender:", T.live, T.shapeOk, T.ownOk, T.mainHit[0], T.mainHit[1], T.mainHit[2], T.frameHit[0],
          T.frameHit[1], T.frameHit[2]);
    lenders(b, T);
    b.add(" ms=%llu%s", GetTickCount64() - g_b.t0, T.capped || over() ? " CAPPED" : "");
    say("%s", b.s);
}
void start(uint64_t type) {  // at sandbox start (a job of its own), or else before the first make
    if (g_startDone || !usable()) return;
    g_startDone = true;
    full("start", type, program());
}
void after(uint64_t type, uint64_t prog, uint32_t token, uint64_t lent) {  // tokenHere's answer
    if (!usable()) return;
    if (!token) {
        g_failSince = true;
        if (++g_fails == 1) return full("fail#1", type, prog);
        if (g_shorts >= kMaxShort) return;
        ++g_shorts;
        Short s = {type, prog, lent, false};
        if (!guarded(shortLine, &s)) logf("diag: short line: fault %08lX", g_code);
        return;
    }
    if (!g_failSince || g_mades >= kMaxMade) return;
    g_failSince = false, ++g_mades;
    Short s = {type, prog, lent, true};
    if (!guarded(shortLine, &s)) logf("diag: short line: fault %08lX", g_code);
}
}  // namespace mdiag
void diagStart(uint64_t type) { if (sixmIn()) mdiag::start(type); }  // without SixM: nothing is read, nothing is said
void diagAfter(uint64_t type, uint64_t prog, uint32_t token, uint64_t lent) { if (sixmIn()) mdiag::after(type, prog, token, lent); }
