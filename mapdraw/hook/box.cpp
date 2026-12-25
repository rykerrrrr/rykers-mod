// Rykers Map Draw: the black box. Every line goes to the log at once, by one write to a file opened for adding, without a
// lock and without memory asked for: so it also works inside a fault, at the end of the process and from two threads at once.
// Faults are only noted and always go on as before: this file handles none. GPL-3.0-or-later.
#include <windows.h>
#include <winternl.h>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
void start_closed(uint32_t event, uint64_t quiet_ms);   // src/start.rs: the start window was closed (0 Ctrl+C, 1 Ctrl+Break, 2 closed)
void start_ends(uint32_t code);                         // the game ends itself with this code
}
static HANDLE g_file = INVALID_HANDLE_VALUE; static std::atomic<uint32_t> g_bytes{0};
static std::atomic<uint64_t> g_life{0}; static uint64_t g_born; static char g_step[2][200]; static std::atomic<int> g_stepAt{0};
static const uint32_t MOST = 600000, MOST_OF_ALL = 760000;   // the rest is kept for steps, faults and the end
extern "C" uint64_t box_now() { return GetTickCount64(); }
extern "C" uint64_t box_age() { return GetTickCount64() - g_born; }
extern "C" void box_life() { g_life.store(GetTickCount64(), std::memory_order_relaxed); }
extern "C" uint64_t box_quiet() { uint64_t n = GetTickCount64(), l = g_life; return n > l ? n - l : 0; }
extern "C" int box_open(const wchar_t* path) {
    if (!g_born) { g_born = GetTickCount64(); box_life(); }
    g_file = CreateFileW(path, FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); return g_file != INVALID_HANDLE_VALUE;
}
extern "C" void box_line(const char* text, uint32_t n, int kept) {   // kept: a step, a fault, the end: also on the disk when the PC stops
    if (g_file == INVALID_HANDLE_VALUE) return; if (n > 1500) n = 1500; if (g_bytes.fetch_add(n + 16) > (kept ? MOST_OF_ALL : MOST)) return;
    char b[1540]; SYSTEMTIME t; GetLocalTime(&t); int k = snprintf(b, 32, "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds); memcpy(b + k, text, n); k += n; b[k++] = '\r'; b[k++] = '\n';
    DWORD w; WriteFile(g_file, b, k, &w, nullptr); if (kept) FlushFileBuffers(g_file);
}
static void linef(const char* f, ...) { char b[1200]; va_list a; va_start(a, f); int n = vsnprintf(b, sizeof b, f, a); va_end(a); box_line(b, n < 0 ? 0 : n > 1199 ? 1199 : n, 1); }
extern "C" void box_step(const char* text) { int i = g_stepAt.load() ^ 1; strncpy_s(g_step[i], text, _TRUNCATE); g_stepAt = i; linef("STEP %s", text); }
static char g_note[2][700]; static std::atomic<int> g_noteAt{0};
extern "C" void box_note(const char* text) { int i = g_noteAt.load() ^ 1; strncpy_s(g_note[i], text, _TRUNCATE); g_noteAt = i; }
static void noteLine() { const char* s = g_note[g_noteAt.load()]; if (*s) linef("  this start: %s", s); }
static const char* lastStep() { const char* s = g_step[g_stepAt.load()]; return *s ? s : "nothing yet"; }

// ---- Which file an address is in, by our own list: asking Windows takes the loader's lock, which a faulting game may hold.
struct Module { std::atomic<uintptr_t> base; uint32_t size; char name[44]; };
static Module g_modules[700]; static std::atomic<int> g_moduleN{0}; static uintptr_t g_ours; static uint32_t g_oursSize;
static uint32_t sizeOf(const uint8_t* base) { return ((const IMAGE_NT_HEADERS64*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew))->OptionalHeader.SizeOfImage; }
extern "C" void box_module(const wchar_t* name, uint32_t chars, const uint8_t* base, uint32_t size) {
    int n = g_moduleN.fetch_add(1); if (n >= 700) { g_moduleN = 700; return; } Module& m = g_modules[n]; uint32_t i = 0; for (; i < chars && i < 43; i++) m.name[i] = name[i] < 128 ? (char)name[i] : '?'; m.name[i] = 0; m.size = size; m.base.store((uintptr_t)base, std::memory_order_release);
}
extern "C" void box_module_gone(const uint8_t* base) { for (int i = 0, n = g_moduleN; i < n && i < 700; i++) if (g_modules[i].base == (uintptr_t)base) g_modules[i].base = 0; }
static const Module* moduleOf(uintptr_t a) { for (int i = 0, n = g_moduleN; i < n && i < 700; i++) { uintptr_t b = g_modules[i].base.load(std::memory_order_acquire); if (b && a >= b && a < b + g_modules[i].size) return &g_modules[i]; } return nullptr; }
extern "C" void box_modules(HMODULE ours) {   // in DllMain, so under the loader's lock: what was there before us
    g_ours = (uintptr_t)ours; g_oursSize = sizeOf((const uint8_t*)ours);
    auto* ldr = ((PEB*)__readgsqword(0x60))->Ldr; auto* head = &ldr->InMemoryOrderModuleList;
    for (auto* e = head->Flink; e != head; e = e->Flink) { auto* m = CONTAINING_RECORD(e, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks); if (!m->DllBase) continue; const UNICODE_STRING& f = m->FullDllName; int c = f.Length / 2, s = c; while (s > 0 && f.Buffer[s - 1] != L'\\') s--; box_module(f.Buffer + s, c - s, (const uint8_t*)m->DllBase, sizeOf((const uint8_t*)m->DllBase)); }
}
/// Is this address code of Direct3D itself, its debug layer or the card's driver, and not of somebody who hooked it? (An open list's table
/// names the driver's functions directly: seen with NVIDIA's.) The driver is known by its name, or by being loaded while a card was opened.
static std::atomic<int> g_openedFrom{-1}, g_openedTo{-1};
extern "C" void box_opening(int start) { if (g_openedTo >= 0) return; (start ? g_openedFrom : g_openedTo) = g_moduleN.load(); }
extern "C" int box_is_d3d(const void* a) {
    const Module* m = moduleOf((uintptr_t)a); if (!m) return 0; const int i = (int)(m - g_modules); 
    // AMD's own overlay lies among the driver's files and may be loaded with them, but it hooks Direct3D as any other program does.
    if (!_strnicmp(m->name, "amdihk", 6)) return 0; if (g_openedTo >= 0 && i >= g_openedFrom && i < g_openedTo) return 1;
    static const char* const N[] = {"D3D12Core", "d3d12SDKLayers", "d3d12.dll", "d3d10warp", "nvwgf2", "nvd3d", "amdx", "atidx", "aticfx", "igd", "igc", "qcdx"}; for (auto* n : N) if (!_strnicmp(m->name, n, strlen(n))) return 1; return 0;
}
// Direct3D's own entry at this place of a table, from its file on the disk: for when another program has written over it already.
extern "C" void* box_own_entry(void** at) {
    const Module* m = moduleOf((uintptr_t)at); if (!m || !box_is_d3d(at)) return nullptr; wchar_t p[1024]; if (!GetModuleFileNameW((HMODULE)m->base.load(), p, 1024)) return nullptr;
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return nullptr;
    uint8_t h[4096]; DWORD n = 0; void* r = nullptr; const uint32_t rva = (uint32_t)((uintptr_t)at - m->base);
    if (ReadFile(f, h, sizeof h, &n, nullptr) && n == sizeof h) {
        auto* nt = (const IMAGE_NT_HEADERS64*)(h + ((const IMAGE_DOS_HEADER*)h)->e_lfanew); if ((const uint8_t*)(nt + 1) <= h + sizeof h) { auto* s = IMAGE_FIRST_SECTION(nt);
            for (int i = 0; i < nt->FileHeader.NumberOfSections && (const uint8_t*)(s + i + 1) <= h + sizeof h; i++) if (rva >= s[i].VirtualAddress && rva + 8 <= s[i].VirtualAddress + s[i].SizeOfRawData) {
                uint64_t v = 0; if (SetFilePointer(f, s[i].PointerToRawData + (rva - s[i].VirtualAddress), nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER && ReadFile(f, &v, 8, &n, nullptr) && n == 8 && v > nt->OptionalHeader.ImageBase && v - nt->OptionalHeader.ImageBase < m->size) r = (void*)(m->base + (v - nt->OptionalHeader.ImageBase)); } }
    }
    CloseHandle(f); return r;
}
extern "C" const char* box_name(const void* a) { const Module* m = moduleOf((uintptr_t)a); return m ? m->name : "no file"; }

// ---- Faults
static std::atomic<uintptr_t> g_seen[128]; static std::atomic<DWORD> g_in{0}; static char g_text[1100]; static CONTEXT g_ctx;
static int placeText(char* at, int room, uintptr_t a) { const Module* m = moduleOf(a); return m ? snprintf(at, room, "%s+0x%llX", m->name, (unsigned long long)(a - m->base)) : snprintf(at, room, "no file"); }
static int walk(char* at, int room, int most, bool* ours) {   // __try: a broken stack must not become a second fault
    int k = 0; __try {
        for (int i = 0; i < most && g_ctx.Rip; i++) {
            if (g_ctx.Rip - g_ours < g_oursSize) *ours = true; if (room - k > 60) { if (i) { memcpy(at + k, " < ", 3); k += 3; } k += placeText(at + k, room - k, g_ctx.Rip); }
            DWORD64 base = 0; auto* f = RtlLookupFunctionEntry(g_ctx.Rip, &base, nullptr); if (!f) { g_ctx.Rip = *(DWORD64*)g_ctx.Rsp; g_ctx.Rsp += 8; continue; }
            void* h; DWORD64 e; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, g_ctx.Rip, f, &g_ctx, &h, &e, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { if (room - k > 30) k += snprintf(at + k, room - k, " < (the stack can't be read)"); }
    return k;
}
static const char* kindOf(DWORD c) {
    switch (c) { case 0xC0000005: return "a place in memory that isn't there"; case 0xC0000006: return "a file that can't be read"; case 0xC000001D: case 0xC0000096: return "an instruction it may not run"; case 0xC00000FD: return "the stack is full (calls without end)"; case 0xC0000094: return "divided by zero"; case 0xC0000374: return "the heap is broken"; case 0xC0000409: return "it stopped itself"; case 0xC0000025: return "went on after an end"; default: return nullptr; }
}
// Six threads may run into the same fault at once: the others wait until the first one's report is written, or the game is gone in the middle of it.
static void busy() { const DWORD me = GetCurrentThreadId(); for (int t = 0; g_in && g_in != me && t < 300; t++) Sleep(1); }
// The last of the handlers, from the first device on (box_faults_last): faults the game or Vodka uses for its own work (it plays the
// console's own instructions that way) and has handled don't come by here. One that does may still be handled later on, so the line says
// "seen", and each place is written once.
static LONG CALLBACK onFault(EXCEPTION_POINTERS* e) {
    const DWORD c = e->ExceptionRecord->ExceptionCode; if (c < 0xC0000000) return EXCEPTION_CONTINUE_SEARCH; const char* kind = kindOf(c); if (!kind) return EXCEPTION_CONTINUE_SEARCH;
    // A full stack with next to nothing kept back: one plain write, or this report would be a second fault and Vodka's own would never come.
    if (c == 0xC00000FD) { const uintptr_t low = *(uintptr_t*)((uint8_t*)NtCurrentTeb() + 0x1478); static std::atomic<bool> told{false}; if ((uintptr_t)&c - low < 16384) { static const char S[] = "FAULT seen: C00000FD (the stack is full: calls without end), with no room left to say where\r\n"; DWORD w; if (!told.exchange(true) && g_file != INVALID_HANDLE_VALUE) WriteFile(g_file, S, sizeof S - 1, &w, nullptr); return EXCEPTION_CONTINUE_SEARCH; } }
    const uintptr_t a = (uintptr_t)e->ExceptionRecord->ExceptionAddress; bool fresh = false; size_t i = (a >> 2) * 11400714819323198485ull >> 57;
    for (int k = 0; k < 128; k++, i = (i + 1) & 127) { uintptr_t was = g_seen[i].load(std::memory_order_relaxed); if (was == a) { busy(); return EXCEPTION_CONTINUE_SEARCH; } if (!was && g_seen[i].compare_exchange_strong(was, a)) { fresh = true; break; } }
    if (!fresh) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD me = GetCurrentThreadId(); if (g_in == me) return EXCEPTION_CONTINUE_SEARCH;   // our own reading of the stack
    DWORD none = 0; for (int t = 0; !g_in.compare_exchange_strong(none, me); t++, none = 0) { if (t > 200) return EXCEPTION_CONTINUE_SEARCH; Sleep(1); }
    // The first line at once: with a full stack or a broken heap there may be no second one.
    int n = snprintf(g_text, sizeof g_text, "FAULT seen: %08lX (%s) at ", c, kind); n += placeText(g_text + n, 80, a);
    if (c == 0xC0000005 && e->ExceptionRecord->NumberParameters > 1) n += snprintf(g_text + n, 80, ", %s %llX", e->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing" : e->ExceptionRecord->ExceptionInformation[0] == 8 ? "running" : "reading", (unsigned long long)e->ExceptionRecord->ExceptionInformation[1]);
    n += snprintf(g_text + n, 320, ", thread %lu, %.1f s after the start, last step: %s", me, box_age() / 1000.0, lastStep()); box_line(g_text, n, 1);
    bool ours = false; g_ctx = *e->ContextRecord; n = snprintf(g_text, sizeof g_text, "  stack: "); n += walk(g_text + n, sizeof g_text - n - 60, c == 0xC00000FD ? 10 : 16, &ours); box_line(g_text, n, 0);
    const char* o = ours ? "  this file (RykersMapDraw) is in that stack: YES" : "  this file (RykersMapDraw) is in that stack: no"; box_line(o, (uint32_t)strlen(o), 1);
    g_in = 0; return EXCEPTION_CONTINUE_SEARCH;
}

// ---- Ends
static std::atomic<int> g_over{0};
static BOOL WINAPI onConsole(DWORD e) {
    const uint64_t quiet = box_quiet(); static const char* const N[] = {"Ctrl+C was pressed in the start window", "Ctrl+Break was pressed in the start window", "the start window was closed", "?", "?", "Windows signs out", "Windows shuts down"};
    linef("END from outside: %s, %.1f s after the start. That is no crash. The last sign of life was %.1f s before (last step: %s)", e < 7 ? N[e] : "?", box_age() / 1000.0, quiet / 1000.0, lastStep());
    noteLine(); g_over = 1; start_closed(e, quiet); return FALSE;   // Windows and Vodka do what they always do
}
extern "C" void box_console_first() { SetConsoleCtrlHandler(onConsole, FALSE); SetConsoleCtrlHandler(onConsole, TRUE); }   // the last one added is asked first: Vodka saves its pipelines there, which may take all the time Windows gives
static void* g_handler;
extern "C" void box_watch() { g_handler = AddVectoredExceptionHandler(0, onFault); SetConsoleCtrlHandler(onConsole, TRUE); }
// Vodka adds its own handler after it has loaded its mods, to the end of the row as well: go behind it. First added, then taken away: no gap.
extern "C" void box_faults_last() { void* was = g_handler; if ((g_handler = AddVectoredExceptionHandler(0, onFault)) && was) RemoveVectoredExceptionHandler(was); }
// What the process ends with: at the end Windows stops all other threads with that same code, so one of ours tells it. -1: the end was seen already.
static HANDLE g_thread;
extern "C" void box_thread() { DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_thread, 0, FALSE, DUPLICATE_SAME_ACCESS); }
extern "C" int64_t box_detach() {
    if (g_over.exchange(1)) return -1; DWORD code = 0; if (g_thread && WaitForSingleObject(g_thread, 500) == WAIT_OBJECT_0) GetExitCodeThread(g_thread, &code);
    linef(code ? "END: the game's process ends with error code %u (%08X), %.1f s after the start, last step: %s" : "END: the game's process ends in the ordinary way (code %u, %08X), %.1f s after the start, last step: %s", code, code, box_age() / 1000.0, lastStep()); noteLine(); return code;
}
static decltype(&TerminateProcess) g_terminate; static void(WINAPI* g_exit)(UINT);
extern "C" void box_ends_were(void* terminate, void* exit) { g_terminate = (decltype(g_terminate))terminate; g_exit = (decltype(g_exit))exit; }
static void endedBy(UINT code) {
    if (g_over.exchange(1)) return; linef(code ? "END: Vodka stops the game with error code %u (%08X), %.1f s after the start, last step: %s" : "END: the game was closed in the ordinary way (code %u, %08X), %.1f s after the start, last step: %s", code, code, box_age() / 1000.0, lastStep()); noteLine(); start_ends(code);
}
// Windows does tell files of an ordinary end, but not always: not when one of the threads it stops held one of its own locks.
extern "C" void WINAPI box_exit(UINT code) { endedBy(code); g_exit(code); }
// vodka.exe ends itself by this call, also when all is well: without it a normal end can't be told from a crash.
extern "C" BOOL WINAPI box_terminate(HANDLE p, UINT code) {
    if (p == GetCurrentProcess() || GetProcessId(p) == GetCurrentProcessId()) endedBy(code);
    return g_terminate(p, code);
}

// ---- A word in memory that others may be writing the protection of at the same time (other mods hook as well): tried again, never a fault.
extern "C" int box_put(void** at, void* v, void** was) {
    for (int t = 0; t < 20; t++) {
        MEMORY_BASIC_INFORMATION b; if (!VirtualQuery(at, &b, sizeof b)) return 0; const DWORD can = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY; DWORD p = 0; bool made = false;
        if (!(b.Protect & can)) { if (!VirtualProtect(at, 8, (b.Protect & 0xF0) ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE, &p)) return 0; made = true; }
        bool ok = false; __try { void* w = InterlockedExchangePointer(at, v); if (was) *was = w; ok = true; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        // A page of data stays writable: taking that away could make another mod's write at this very moment a fault.
        if (made && (b.Protect & 0xF0)) VirtualProtect(at, 8, p, &p); if (ok) return 1; Sleep(0);
    }
    return 0;
}
