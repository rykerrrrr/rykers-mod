// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// SandboxInput.dll: the mouse and the keys while the spawn menu is open or the physics gun or tool gun is in the hands.
//
// Vodka asks Windows for every key and mouse button (GetAsyncKeyState), reads the mouse's movement (GetRawInputData), hides the
// cursor (SetCursor) and gets clicks and the wheel as window messages. Those three calls are swapped in Vodka's own table, and once
// sandbox was on, a message hook sits on the game's window; no code is changed. With INPUT_OFF everything passes untouched, and so it
// does when Sandbox.asi hasn't asked for anything for half a second: keys can't get stuck.
//
// A .dll of its own: it has to be there before Kerosene puts its key filter on top, and SandboxSaves.dll, which guards the saves,
// stays as it is. No thread_local anywhere: see saves.cpp.
//
// The online guard's lock is in here too (guard.h): this file is there before the game and stays when Insert reloads the add-ons, so what
// is OFF stays OFF until the game is started again. While it isn't open nothing is kept from the game; OFF also takes the calls and the hook back out.
#define NOMINMAX
#include "guard.h"  // before windows.h
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>

#include <atomic>
#include <string>

#include "input.h"
#include "room.h"  // more places for things made

namespace {
typedef SHORT(WINAPI* KeyFn)(int);
typedef UINT(WINAPI* RawFn)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
typedef HCURSOR(WINAPI* CursorFn)(HCURSOR);
KeyFn g_key;
RawFn g_raw;
CursorFn g_cursor;

std::atomic<int> g_mode{INPUT_OFF};
std::atomic<ULONGLONG> g_until{0};
std::atomic<bool> g_wanted{false};  // sandbox was on once: only then is the window listened to
std::atomic<bool> g_held[256];      // down while it was kept: the game doesn't get the rest of that press either
std::atomic<HWND> g_window{nullptr};
std::atomic<DWORD> g_thread{0};
int g_swaps = 0;
std::wstring g_dir;
guard::Latch g_guard;  // no patience: how long the game takes to load is its own affair, and until then it is closed

constexpr unsigned kRing = 128;
InputEvent g_ring[kRing];
unsigned g_in = 0, g_out = 0;
SRWLOCK g_lock = SRWLOCK_INIT;

void say(const char* fmt, ...) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_dir + L"SandboxInput.log").c_str(), L"a") || !f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}
std::atomic<long> g_movedX{0}, g_movedY{0};  // the mouse, while something is turned or nothing is kept
bool menuIn(int m) { m &= ~INPUT_FLY; return m == INPUT_MENU || m == INPUT_TYPING; }
bool mouseOurs(int m) { m &= ~INPUT_FLY; return m >= INPUT_MENU && m <= INPUT_SIT; }
std::atomic<int> g_let{0}, g_num{-1};  // SandboxInputLetKeys; Num Lock, as the window's own thread sees it
std::atomic<ULONGLONG> g_letUntil{0};
int mode() { return g_guard.state() == guard::OPEN && GetTickCount64() < g_until ? g_mode.load() : int(INPUT_OFF); }
int ours(int vk) {  // the key on this keyboard -> what we call it (playkeys.h)
    const int s = g_let;
    if ((s & INPUT_SWAP_AQ) && (vk == 'A' || vk == 'Q')) return vk ^ 'A' ^ 'Q';
    if ((s & INPUT_SWAP_WZ) && (vk == 'W' || vk == 'Z')) return vk ^ 'W' ^ 'Z';
    return vk;
}
bool letGo(int vk, int m) {
    const int bit = vk == 'V' ? INPUT_LET_V : vk == 'Q' ? INPUT_LET_Q : 0;
    return bit && !menuIn(m) && (g_let & bit) && GetTickCount64() < g_letUntil;
}
std::atomic<ULONGLONG> g_aimUntil{0};  // SandboxInputLetAim: right mouse also to the game, for its own aim with the flare gun
std::atomic<bool> g_aimDown{false};     // the game got right mouse down: it gets the up too, or it would aim on after the menu opened
bool aimLet(int m) { m &= ~INPUT_FLY; return m >= INPUT_GUN && m <= INPUT_TURN && GetTickCount64() < g_aimUntil; }
bool kept(int vk, int m) {
    vk = ours(vk);
    if (letGo(vk, m)) return false;
    if ((m & INPUT_FLY) && vk && (strchr("WASDC", vk) || vk == VK_SPACE || vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_MENU || vk == VK_LMENU)) return true;
    m &= ~INPUT_FLY;
    if (m == INPUT_OFF) return false;
    if (m == INPUT_TYPING) return true;
    if (!menuIn(m)) {
        if (vk == 'Q' || vk == 'Z' || vk == 'X' || vk == 'V') return true;
        if (m == INPUT_BESIDE) return vk == 'E';
        if (m == INPUT_SIT && vk && (strchr("WASDEFRGC", vk) || vk == VK_SPACE || vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL || (vk >= VK_LEFT && vk <= VK_DOWN))) return true;
        if (m >= INPUT_GUN && (vk == 'R' || vk == VK_LBUTTON || (vk == VK_RBUTTON && !aimLet(m)) || vk == VK_MBUTTON)) return true;
        if (m >= INPUT_HOLD && vk == 'E') return true;
        return m == INPUT_TURN && (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT);
    }
    return vk != 'W' && vk != 'A' && vk != 'S' && vk != 'D' && vk != VK_SHIFT && vk != VK_LSHIFT && vk != VK_RSHIFT && vk != VK_SPACE;
}
SHORT WINAPI onKey(int vk) {
    const SHORT s = g_key(vk);
    if (vk < 0 || vk > 255) return s;
    if (kept(vk, mode())) {
        g_held[vk] = s < 0;
        return 0;
    }
    if (!g_held[vk]) return s;
    if (s >= 0) g_held[vk] = false;
    return 0;
}
UINT WINAPI onRaw(HRAWINPUT h, UINT what, LPVOID to, PUINT size, UINT head) {
    const UINT n = g_raw(h, what, to, size, head);
    if (what != RID_INPUT || !to || n == UINT(-1) || n < sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) return n;
    RAWINPUT* r = static_cast<RAWINPUT*>(to);
    if (r->header.dwType != RIM_TYPEMOUSE) return n;
    const int m = mode() & ~INPUT_FLY;
    if ((m == INPUT_TURN || m == INPUT_OFF) && !(r->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {  // off: only counted, the game gets it all (startmenu.h: does the player look around?)
        g_movedX += r->data.mouse.lLastX;
        g_movedY += r->data.mouse.lLastY;
    }
    if (mouseOurs(m)) {
        if (menuIn(m) || m == INPUT_TURN) r->data.mouse.lLastX = r->data.mouse.lLastY = 0;
        r->data.mouse.usButtonFlags &= aimLet(m) ? USHORT(RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_UP) : g_aimDown ? USHORT(RI_MOUSE_RIGHT_BUTTON_UP) : USHORT(0);  // never the left one
        r->data.mouse.usButtonData = 0;
    }
    if (r->data.mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) g_aimDown = true;  // what the game got
    if (r->data.mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP) g_aimDown = false;
    return n;
}
HCURSOR WINAPI onCursor(HCURSOR c) { return g_cursor(!c && menuIn(mode()) ? LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW)) : c); }

int place(HWND w, POINT p, float* x, float* y) {
    RECT r;
    if (!w || !GetClientRect(w, &r) || r.right <= 0 || r.bottom <= 0) return 0;
    *x = float(p.x) / float(r.right);
    *y = float(p.y) / float(r.bottom);
    return 1;
}
void push(int what, int value, const MSG& m) {
    InputEvent e{what, value, 0, 0};
    if (what == INPUT_CLICK || what == INPUT_RIGHT) place(m.hwnd, POINT{short(LOWORD(m.lParam)), short(HIWORD(m.lParam))}, &e.x, &e.y);
    AcquireSRWLockExclusive(&g_lock);
    if (g_in - g_out < kRing) g_ring[g_in++ % kRing] = e;
    ReleaseSRWLockExclusive(&g_lock);
}
LRESULT CALLBACK onMessage(int code, WPARAM removed, LPARAM l) {
    MSG* m = reinterpret_cast<MSG*>(l);
    g_num = GetKeyState(VK_NUMLOCK) & 1;
    if (code == HC_ACTION && m && mouseOurs(mode())) {
        int what = 0;
        bool drop = true;
        switch (m->message) {
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: what = INPUT_CLICK; break;
            case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: what = INPUT_RIGHT; drop = !aimLet(mode()); break;
            case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: break;
            case WM_MOUSEWHEEL: what = INPUT_WHEEL; break;
            case WM_KEYDOWN: what = menuIn(mode()) ? INPUT_KEY : 0; drop = false; break;
            default: drop = false;
        }
        if (what && removed == PM_REMOVE)  // else it was only looked at, and comes again
            push(what, what == INPUT_WHEEL ? GET_WHEEL_DELTA_WPARAM(m->wParam) : what == INPUT_KEY ? int(m->wParam) : 0, *m);
        if (drop) m->message = WM_NULL;
    }
    return CallNextHookEx(nullptr, code, removed, l);
}
// Keeps the hook on the thread of the window in front (the game can have more than one). A hook ends with the thread that made it; this one never ends.
DWORD WINAPI watch(LPVOID) {
    HHOOK hook = nullptr;
    int said = 0;
    for (;; Sleep(150)) {
        if (g_guard.state() == guard::OFF) {
            if (hook) UnhookWindowsHookEx(hook), say("guard: the window isn't listened to any more");
            return 0;
        }
        if (!g_wanted) continue;
        const HWND w = GetForegroundWindow();
        DWORD pid = 0;
        const DWORD t = w ? GetWindowThreadProcessId(w, &pid) : 0;
        if (!t || pid != GetCurrentProcessId()) continue;
        if (t != g_thread) {
            const HHOOK h = SetWindowsHookExW(WH_GETMESSAGE, onMessage, nullptr, t);
            if (!h) {
                if (said++ < 5) say("the game's window can't be listened to: error %lu", GetLastError());
                continue;
            }
            if (hook) UnhookWindowsHookEx(hook);
            hook = h;
            g_thread = t;
            wchar_t c[64] = L"";
            GetClassNameW(w, c, 64);
            say("listening to the window (%ls)", c);
        }
        g_window = w;
    }
}
int swapCall(HMODULE m, const void* real, void* ours) {  // as in saves.cpp
    if (!m || !real) return 0;
    auto* b = reinterpret_cast<uint8_t*>(m);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(b + reinterpret_cast<IMAGE_DOS_HEADER*>(b)->e_lfanew);
    const auto& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    int n = 0;
    for (DWORD o = 0; iat.VirtualAddress && o + 8 <= iat.Size; o += 8) {
        void** slot = reinterpret_cast<void**>(b + iat.VirtualAddress + o);
        if (*slot != real) continue;
        DWORD was = 0;
        if (!VirtualProtect(slot, 8, PAGE_READWRITE, &was)) continue;
        InterlockedExchangePointer(slot, ours);
        VirtualProtect(slot, 8, was, &was);
        ++n;
    }
    return n;
}
template <typename F> int swapIn(HMODULE user, const char* name, F* real, F ours) {
    *real = reinterpret_cast<F>(GetProcAddress(user, name));
    return swapCall(GetModuleHandleW(nullptr), reinterpret_cast<const void*>(*real), reinterpret_cast<void*>(ours)) > 0;
}
// The online guard's own look, all the time. What Sandbox.asi sees comes in through RykersGuardClose.
DWORD WINAPI watchGame(LPVOID) {
    guard::Eyes eyes;
    uint64_t base = 0;
    for (int was = -1;; Sleep(was == guard::OPEN ? 250 : 20)) {
        guard::Facts f;
        if (!base) base = guard::findGame();
        if (base) eyes.look(base, &f);
        f.alone = guard::GOOD;  // only a script of the game can be asked that: online.h does
        const int is = g_guard.step(f, GetTickCount64());
        if (is != was) {
            if (is == guard::OPEN) say("guard: open. A tested game version%s%s, without online code, and it can't reach the internet", eyes.build() ? ", " : "", eyes.build() ? eyes.build()->name : "");
            else if (is == guard::OFF) say("guard: OFF until the game is started again: %s", guard::name(g_guard.why()));
            else say(was < 0 ? "guard: closed until the game has been looked at" : "guard: closed for now: something can't be seen (version %d, code %d, wall %d)", f.build, f.program, f.wall);
        }
        was = is;
        if (is == guard::OFF) break;
    }
    const HMODULE m = GetModuleHandleW(nullptr);  // the runner gets its own calls back, unless somebody put theirs on top: then ours go on passing everything through
    const int n = swapCall(m, reinterpret_cast<const void*>(&onKey), reinterpret_cast<void*>(g_key)) + swapCall(m, reinterpret_cast<const void*>(&onRaw), reinterpret_cast<void*>(g_raw)) +
                  swapCall(m, reinterpret_cast<const void*>(&onCursor), reinterpret_cast<void*>(g_cursor));
    say("guard: %d of the runner's %d input calls put back as they were", n, g_swaps);
    return 0;
}
}  // namespace

extern "C" __declspec(dllexport) int RykersGuard(int what) { return what == 1 ? g_guard.why() : g_guard.state(); }
extern "C" __declspec(dllexport) void RykersGuardClose(int why) { g_guard.close(why); }

// Call it every frame with what should be kept from the game. 1: it works; 0: not yet (the window isn't known); -1: it can't.
extern "C" __declspec(dllexport) int SandboxInputMode(int m) {
    if (g_guard.state() != guard::OPEN) {
        g_mode = INPUT_OFF, g_until = 0;
        return -1;
    }
    const int before = mode();
    const bool was = menuIn(before), is = menuIn(m);
    if ((m & ~INPUT_FLY) == INPUT_TURN && (before & ~INPUT_FLY) != INPUT_TURN) g_movedX = g_movedY = 0;
    if (m != INPUT_OFF) g_wanted = true;
    if (m != before && g_key)  // the Esc that closes the menu must not open the game's own
        for (int vk = 1; vk < 256; ++vk)
            if (kept(vk, before) && !kept(vk, m) && g_key(vk) < 0) g_held[vk] = true;
    g_mode = m;
    g_until = m == INPUT_OFF ? 0 : GetTickCount64() + 500;
    const HWND w = g_window;
    if (is != was) {
        AcquireSRWLockExclusive(&g_lock);
        g_out = g_in;
        ReleaseSRWLockExclusive(&g_lock);
        RECT r;
        if (w && is && GetClientRect(w, &r)) {
            POINT c{r.right / 2, r.bottom / 2};
            ClientToScreen(w, &c);
            SetCursorPos(c.x, c.y);
        }
        if (w) PostMessageW(w, WM_SETCURSOR, reinterpret_cast<WPARAM>(w), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));  // the arrow comes, or goes, at once
    }
    return g_swaps < 3 ? -1 : g_thread ? 1 : 0;
}
extern "C" __declspec(dllexport) int SandboxInputNext(InputEvent* e) {
    AcquireSRWLockExclusive(&g_lock);
    const bool any = g_out != g_in;
    if (any) *e = g_ring[g_out++ % kRing];
    ReleaseSRWLockExclusive(&g_lock);
    return any;
}
// Call it every frame after SandboxInputMode: these keys go to the game too while the menu is closed (INPUT_LET_). In a vehicle V is the game's map key again, and Q turns
// a plane. Lapses like the mode. Not a bit of the mode: an older DLL would read such a mode as nothing kept.
extern "C" __declspec(dllexport) int SandboxInputLetKeys(int bits) {
    g_let = bits, g_letUntil = GetTickCount64() + 500;
    return 1;
}
extern "C" __declspec(dllexport) int SandboxInputNumLock() { return g_num; }  // 1 on, 0 off, -1 not known yet
// Call it every frame after SandboxInputMode: 1 lets right mouse through to the game in the gun modes (the flare gun's own aim), left stays
// kept. It lapses like the mode does. Not a bit of the mode: an older DLL would read such a mode as nothing kept, and give the game left as well.
extern "C" __declspec(dllexport) int SandboxInputLetAim(int on) {
    g_aimUntil = on ? GetTickCount64() + 500 : 0;
    return 1;
}
// Where the cursor is, 0..1 of the window, and how wide the window is for its height.
extern "C" __declspec(dllexport) int SandboxInputMouse(float* x, float* y, float* wide) {
    const HWND w = g_window;
    POINT p;
    RECT r;
    if (!w || !GetCursorPos(&p) || !ScreenToClient(w, &p) || !GetClientRect(w, &r) || r.bottom <= 0) return 0;
    *wide = float(r.right) / float(r.bottom);
    return place(w, p, x, y);
}

// How far the mouse went since the last call, in its own steps. Only while INPUT_TURN, and INPUT_OFF.
extern "C" __declspec(dllexport) int SandboxInputMoved(float* x, float* y) {
    *x = float(g_movedX.exchange(0));
    *y = float(g_movedY.exchange(0));
    return 1;
}

BOOL APIENTRY DllMain(HMODULE self, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&SandboxInputMode), &self);
    wchar_t p[1024];
    const DWORD n = GetModuleFileNameW(self, p, 1024);
    if (!n || n >= 1024) return TRUE;
    g_dir.assign(p, n);
    g_dir.resize(g_dir.find_last_of(L'\\') + 1);
    DeleteFileW((g_dir + L"SandboxInput.log").c_str());
    const HMODULE u = GetModuleHandleW(L"user32.dll");
    g_swaps = swapIn(u, "GetAsyncKeyState", &g_key, &onKey) + swapIn(u, "GetRawInputData", &g_raw, &onRaw) + swapIn(u, "SetCursor", &g_cursor, &onCursor);
    say("ready: %d of 3 of the runner's input calls found", g_swaps);
    if (const HANDLE t = CreateThread(nullptr, 0, watch, nullptr, 0, nullptr)) CloseHandle(t);
    if (const HANDLE t = CreateThread(nullptr, 0, watchGame, nullptr, 0, nullptr)) CloseHandle(t);
    if (const HANDLE t = CreateThread(nullptr, 0, [](void*) -> DWORD { room::watch([](const char* f, auto... v) { say(f, v...); }, [] { return g_guard.state(); }); return 0; }, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
