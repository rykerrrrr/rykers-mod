// Rykers Map Draw: the part that listens to Direct3D 12. It knows nothing of Vodka but the ordinary Direct3D calls Vodka
// makes and the game's own upscaler call (src/title.rs), and it draws nothing itself: src/draw.rs says what.
// GPL-3.0-or-later (the drawing it serves is taken from our changed Vodka, which is GPL-3.0-or-later).
//  1. vodka.exe's import of D3D12CreateDevice is swapped (src/lib.rs). Of the new device five calls are noted: views, pipelines and
//     queues. Nothing else is touched while the game starts.
//  1b. Only when the game calls its upscaler (hook_lists) come the lists, of the drawing kind only, and the queue's send.
//  2. Every list keeps a copy of what is set on it (Direct3D has no way to ask), so all of it can be set back.
//  3. A binding of the G-buffer's six formats and a writable depth, at the upscaler's render size, is a candidate. Just
//     before the call that ends it our draw is recorded as ExecuteIndirects whose counts lie in memory of ours: 0 for now.
//  4. When Vodka sends its lists, in order, the first candidate of the frame gets that frame's camera and draws. A frame:
//     the lists between two upscaler calls (the game's call marks the list Vodka records it in, on the calling thread).
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>
using Microsoft::WRL::ComPtr;

extern "C" extern const int SL_Release, SL_Close, SL_Reset, SL_ClearState, SL_DrawInstanced, SL_DrawIndexedInstanced, SL_DispatchMesh, SL_ExecuteIndirect, SL_SetPipelineState, SL_SetPipelineState1,
    SL_SetDescriptorHeaps, SL_SetGraphicsRootSignature, SL_SetComputeRootSignature, SL_SetGraphicsRootDescriptorTable, SL_SetComputeRootDescriptorTable, SL_SetGraphicsRoot32BitConstant,
    SL_SetComputeRoot32BitConstant, SL_SetGraphicsRoot32BitConstants, SL_SetComputeRoot32BitConstants, SL_SetGraphicsRootConstantBufferView, SL_SetComputeRootConstantBufferView,
    SL_SetGraphicsRootShaderResourceView, SL_SetComputeRootShaderResourceView, SL_SetGraphicsRootUnorderedAccessView, SL_SetComputeRootUnorderedAccessView, SL_IASetPrimitiveTopology,
    SL_IASetIndexBuffer, SL_IASetVertexBuffers, SL_RSSetViewports, SL_RSSetScissorRects, SL_OMSetStencilRef, SL_OMSetRenderTargets, SL_ResourceBarrier, SL_Barrier, SL_ClearRenderTargetView,
    SL_Dispatch, SL_CopyResource, SD_CreateCommandQueue, SD_CreateGraphicsPipelineState, SD_CreatePipelineState, SD_CreateCommandList,
    SD_CreateCommandList1, SD_CreateRenderTargetView, SD_CreateDepthStencilView, SQ_ExecuteCommandLists, LIST_SLOTS,
    SL_BeginRenderPass, SL_ExecuteBundle, SL_SetProtectedResourceSession, SL_OMSetFrontAndBackStencilRef, SL_RSSetDepthBias, SL_IASetIndexBufferStripCutValue, LIST9_SLOTS;

using List = ID3D12GraphicsCommandList7;

// ---- What src/draw.rs answers.
struct Rec {   // one recording of our draw
    int32_t slot; uint32_t reference;
    ID3D12PipelineState* pso[6]; uint32_t most[6]; uint64_t args[6], counts[6];   // the map's four kinds, then people's two
    ID3D12RootSignature* root; ID3D12DescriptorHeap* heap; ID3D12CommandSignature* sig[6]; ID3D12Resource* memory;
    uint64_t table;
};
extern "C" {
void mp_say(const char* text);
void mp_opened();                                                  // Vodka made its first device
void mp_device(ID3D12Device* d);                                   // the device the game is drawn with; may keep it
int mp_begin(uint32_t w, uint32_t h, Rec* out);                    // 0: nothing, 1: draw, 2: only watch
void mp_learned(const D3D12_DEPTH_STENCIL_DESC* d, uint32_t reference, uint32_t dsv, uint32_t of, uint32_t seen);
int mp_frame(int32_t slot, uint64_t frame);                        // the list with this slot is about to be sent, for this frame: 1 drawn
uint64_t mp_sent(const int32_t* slots, uint32_t n);                // they are sent: the value to signal
ID3D12Fence* mp_fence();
void mp_dropped(int32_t slot);                                     // its list was reset without being sent
void mp_off(const char* why);                                      // for the rest of the run
void box_opening(int start); void box_life(); void box_step(const char* text); int box_put(void** at, void* v, void** was); int box_is_d3d(const void* a); const char* box_name(const void* a); void* box_own_entry(void** at);
extern std::atomic<uint64_t> mp_size;                              // height << 32 | width of the upscaler's input; 0: stay out
extern std::atomic<uint32_t> mp_count[8];                          // for the log: candidates, marks, ends without draws, sends, resent
}
enum { C_CANDIDATE, C_MARK, C_EMPTY, C_SENT, C_RESENT, C_LISTS, C_UNKNOWN };
static void say(const char* f, ...) { char b[600]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); mp_say(b); }
static bool g_check, g_noRestore; static int g_trip;   // the test program's own switches; trip: a fault made on purpose: 1 at the queue, 2 at a list, 3 at our draw, 4 a stack without end
extern "C" void hook_trip(int at) { g_trip = at; }
// A Vodka this was not tested with (src/other.rs): calls the tested one never makes are looked at too, so that a list whose state is not all known is left alone.
static bool g_careful, g_list9; extern "C" void hook_careful() { g_careful = true; }
static __declspec(noinline) int deep(volatile int* p) { volatile int x[200]; x[0] = *p + 1; return deep(x) + x[0]; }
static void trip(int at) { if (g_trip != at && !(g_trip == 4 && at == 2)) return; if (g_trip == 4) { volatile int z = 0; deep(&z); } *(volatile int*)(uintptr_t)(0x10 + at) = 1; }

// ---- Method tables: the entry replaced where the table is; the old entries kept per table (a debug-layer list, a
// graphics list and a copy list may have different ones).
struct Table { void** at; void* old[160]; };
static const int TABLES = 48; static Table g_tables[TABLES]; static std::atomic<int> g_tableN{0}; static std::mutex g_tableLock;
static Table* tableOf(void* self) { void** vt = *(void***)self; int n = g_tableN.load(std::memory_order_acquire); for (int i = 0; i < n; i++) if (g_tables[i].at == vt) return &g_tables[i]; return nullptr; }
static void* oldEntry(void* self, int slot);
// Another mod (an overlay, say) may hook the same tables after us and call us as "the old one", while we take its entry for the old one:
// then the two would call each other until the stack is full. So the second time round, on the same thread for the same object and call,
// Direct3D's own entry is called. It is known from the first table seen that held it.
enum { K_LIST, K_DEVICE, K_QUEUE }; static std::atomic<void*> g_core[3][160]; static std::atomic<uint32_t> g_loops;
static int kindOf(ID3D12GraphicsCommandList7*) { return K_LIST; } static int kindOf(ID3D12Device*) { return K_DEVICE; } static int kindOf(ID3D12CommandQueue*) { return K_QUEUE; }
static void noteCore(int kind, int slot, void* f) { if (f && !g_core[kind][slot].load(std::memory_order_relaxed) && box_is_d3d(f)) g_core[kind][slot] = f; }
static void noteCoreAt(int kind, int slot, void** at) { noteCore(kind, slot, *at); if (!g_core[kind][slot].load(std::memory_order_relaxed)) if (void* f = box_own_entry(at)) { say("%s call %d was hooked by another program (%s) before", kind == K_DEVICE ? "device" : "queue", slot, box_name(*at)); g_core[kind][slot] = f; } }
static thread_local void* t_in[160];
static void looped(int kind, int slot) { if (g_loops++ < 3) say("another program hooks Direct3D too and calls back into this file (%s call %d): Direct3D itself is called", kind == K_LIST ? "list" : kind == K_DEVICE ? "device" : "queue", slot); }
template <class F> struct Go; template <class R, class... A> struct Go<R(STDMETHODCALLTYPE*)(A...)> {
    void* self; int slot, kind;
    R operator()(A... a) const {
        void *was = t_in[slot], *fn = nullptr; if (was == self) { fn = g_core[kind][slot]; looped(kind, slot); } if (!fn) fn = oldEntry(self, slot); if (!fn) fn = g_core[kind][slot];   // an object whose table somebody swapped for a copy
        struct Back { int s; void* w; ~Back() { t_in[s] = w; } } back{slot, was}; t_in[slot] = self; return ((R(STDMETHODCALLTYPE*)(A...))fn)(a...);
    }
};
template <class F, class T> static Go<F> old(T* self, int slot) { return {self, slot, kindOf(self)}; }
struct Put { int slot; void* fn; };
static bool patch(void** vt, int slots, const std::vector<Put>& puts, const char* what, int kind) {   // may be called again for a table with more entries
    void* self = &vt; if (Table* t = tableOf(self)) { bool all = true; for (auto& x : puts) all &= vt[x.slot] == x.fn; if (all) return true; }
    std::lock_guard<std::mutex> g(g_tableLock); Table* t = tableOf(self); int n = g_tableN;
    if (!t && n == TABLES) { mp_off("more kinds of method tables than expected"); return false; }
    if (!t) { t = &g_tables[n]; memset(t->old, 0, sizeof t->old); memcpy(t->old, vt, slots * 8); t->at = vt; g_tableN.store(n + 1, std::memory_order_release); }
    if (kind != K_LIST) for (auto& x : puts) if (vt[x.slot] != x.fn) noteCoreAt(kind, x.slot, &vt[x.slot]);
    int k = 0; const char* whose = box_name(vt[puts[0].slot]); for (auto& x : puts) if (vt[x.slot] != x.fn) { if (!t->old[x.slot]) t->old[x.slot] = vt[x.slot]; if (!box_put(&vt[x.slot], x.fn, nullptr)) { mp_off("a method table can't be written"); return false; } k++; }
    say("hook: %s, %d calls (they were of %s, the table lies in %s)", what, k, whose, box_name(vt)); return true;
}

// ---- Views by their handles
static thread_local uint64_t t_upscaling;
struct View { ID3D12Resource* r; DXGI_FORMAT f; UINT w, h, readonly; uint64_t used; };
static SRWLOCK g_viewLock = SRWLOCK_INIT; static std::unordered_map<SIZE_T, View> g_views;
static const size_t VIEWS_MOST = 65536;
static uint64_t g_viewClock;
static bool viewOf(SIZE_T h, View* v) {
    AcquireSRWLockExclusive(&g_viewLock);
    auto it = g_views.find(h); bool ok = it != g_views.end();
    if (ok) { it->second.used = ++g_viewClock; *v = it->second; }
    ReleaseSRWLockExclusive(&g_viewLock);
    return ok;
}
// The targets a list already has are not looked up again, but their views are still in use.
static void touchViews(const SIZE_T* hs, UINT n, SIZE_T d) {
    AcquireSRWLockExclusive(&g_viewLock); uint64_t t = ++g_viewClock;
    for (UINT i = 0; i < n; i++) { auto it = g_views.find(hs[i]); if (it != g_views.end()) it->second.used = t; }
    if (d) { auto it = g_views.find(d); if (it != g_views.end()) it->second.used = t; }
    ReleaseSRWLockExclusive(&g_viewLock);
}
static void noteView(SIZE_T h, ID3D12Resource* r, DXGI_FORMAT f, UINT ro) {
    View v{r, f, 0, 0, ro, 0};
    if (r) { auto d = r->GetDesc(); v.w = (UINT)d.Width; v.h = d.Height; if (!f) v.f = d.Format; if (d.SampleDesc.Count != 1) v.f = DXGI_FORMAT_UNKNOWN; }
    AcquireSRWLockExclusive(&g_viewLock);
    if (!g_views.count(h) && g_views.size() >= VIEWS_MOST) {   // drop only the least recently used entries, not the views in use
        std::vector<std::pair<uint64_t, SIZE_T>> old;
        old.reserve(g_views.size());
        for (auto& x : g_views) old.push_back({x.second.used, x.first});
        size_t drop = old.size() / 4 + 1;
        std::nth_element(old.begin(), old.begin() + drop, old.end());
        for (size_t i = 0; i < drop; i++) g_views.erase(old[i].second);
    }
    v.used = ++g_viewClock;
    g_views[h] = v;
    ReleaseSRWLockExclusive(&g_viewLock);
}

// ---- What is set on a list
enum Kind : uint8_t { None, TableArg, Cbv, Srv, Uav, Const };
struct Roots { ID3D12RootSignature* sig; Kind kind[64]; UINT64 value[64]; uint64_t setWords[64]; uint32_t word[64][64]; void begin(ID3D12RootSignature* s) { if (s == sig) return; sig = s; memset(kind, 0, sizeof kind); } };
struct Event { bool mark; uint64_t id; int32_t slot; bool sent; };
struct Tally { ID3D12PipelineState* pso; UINT ref; UINT n; };
struct Shadow {
    void** own; void* old[160];   // an open list's method table lies in the list itself (Agility 620, without the debug layer)
    List* list; ID3D12PipelineState* pso; bool rays; ID3D12StateObject* rayState; UINT heapN; ID3D12DescriptorHeap* heaps[2]; Roots g, c; D3D12_PRIMITIVE_TOPOLOGY topo; D3D12_VERTEX_BUFFER_VIEW vb[2]; D3D12_INDEX_BUFFER_VIEW ib;
    UINT vpN, scN; D3D12_VIEWPORT vp[16]; D3D12_RECT sc[16]; UINT stencil;
    bool bound, touched, fired; UINT targetN; ID3D12Resource* target[9]; DXGI_FORMAT dsv; SIZE_T handles[9];
    Tally tally[6]; std::vector<Event> events; uint64_t marked;
    UINT rtvStep;   // of its device
    bool whole;     // seen from its Reset on: only then is all that is set on it known
    bool closed;    // Close was called: its events can be dropped once sent
    bool closedSent;
    std::atomic<bool> gone{false}; // released: a thread's cache of it must not use it again
    void begin() { pso = nullptr; rays = false; heapN = 0; g.sig = c.sig = nullptr; memset(g.kind, 0, 64); memset(c.kind, 0, 64); topo = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED; vb[0] = vb[1] = {}; ib = {}; vpN = scN = stencil = 0; bound = fired = touched = closed = closedSent = false; gone.store(false, std::memory_order_relaxed); targetN = 0; memset(handles, 0, sizeof handles); memset(tally, 0, sizeof tally); events.clear(); marked = 0; }
};
static SRWLOCK g_listLock = SRWLOCK_INIT; static std::unordered_map<void*, std::shared_ptr<Shadow>> g_lists; static thread_local std::shared_ptr<Shadow> t_last;
static void* oldEntry(void* self, int slot) { Shadow* s = t_last.get(); if (s && !s->gone.load(std::memory_order_acquire) && s->list == self && s->own == *(void***)self) return s->old[slot]; Table* t = tableOf(self); return t ? t->old[slot] : nullptr; }
static void checkOwn(Shadow& s); static std::atomic<int> g_rewritten;
static Shadow* find(void* l) { AcquireSRWLockShared(&g_listLock); auto it = g_lists.find(l); Shadow* s = it == g_lists.end() ? nullptr : it->second.get(); ReleaseSRWLockShared(&g_listLock); return s; }
static std::shared_ptr<Shadow> find_sp(void* l) { AcquireSRWLockShared(&g_listLock); auto it = g_lists.find(l); std::shared_ptr<Shadow> s = it == g_lists.end() ? nullptr : it->second; ReleaseSRWLockShared(&g_listLock); return s; }
static Shadow& of(void* l) {
    if (!t_last || t_last->list != l || t_last->gone.load(std::memory_order_acquire)) {
        std::shared_ptr<Shadow> keep = find_sp(l);
        if (!keep) {
            auto n = std::make_shared<Shadow>(); n->list = (List*)l; n->begin();
            AcquireSRWLockExclusive(&g_listLock);
            auto it = g_lists.find(l);
            if (it == g_lists.end()) { g_lists.emplace(l, n); keep = n; } else { keep = it->second; }
            ReleaseSRWLockExclusive(&g_listLock);
        }
        t_last = std::move(keep);
    }
    Shadow& s = *t_last;
    if (g_check) checkOwn(s);
    if (t_upscaling && s.marked != t_upscaling) { s.marked = t_upscaling; s.events.push_back({true, t_upscaling, -1, false}); }
    return s;
}

// ---- Our draw
static std::mutex g_sendLock; static uint64_t g_ended; static bool g_won; static std::atomic<bool> g_dead{false};
static const DXGI_FORMAT GB[6] = {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM};

template <class A> static void rootArg(List* l, int slot, UINT i, A v) { old<void(STDMETHODCALLTYPE*)(List*, UINT, A)>(l, slot)(l, i, v); }
static void putRoots(List* l, const Roots& r, bool compute) {
    auto S = [&](int g, int c) { return compute ? c : g; };
    if (!r.sig) {
        if (!compute) old<void(STDMETHODCALLTYPE*)(List*, ID3D12RootSignature*)>(l, S(SL_SetGraphicsRootSignature, SL_SetComputeRootSignature))(l, nullptr);
        return;
    }
    old<void(STDMETHODCALLTYPE*)(List*, ID3D12RootSignature*)>(l, S(SL_SetGraphicsRootSignature, SL_SetComputeRootSignature))(l, r.sig);
    for (UINT i = 0; i < 64; i++) switch (r.kind[i]) {
        case TableArg: rootArg(l, S(SL_SetGraphicsRootDescriptorTable, SL_SetComputeRootDescriptorTable), i, D3D12_GPU_DESCRIPTOR_HANDLE{r.value[i]}); break;
        case Cbv: rootArg(l, S(SL_SetGraphicsRootConstantBufferView, SL_SetComputeRootConstantBufferView), i, r.value[i]); break;
        case Srv: rootArg(l, S(SL_SetGraphicsRootShaderResourceView, SL_SetComputeRootShaderResourceView), i, r.value[i]); break;
        case Uav: rootArg(l, S(SL_SetGraphicsRootUnorderedAccessView, SL_SetComputeRootUnorderedAccessView), i, r.value[i]); break;
        case Const: for (UINT a = 0; a < 64;) { if (!(r.setWords[i] >> a & 1)) { a++; continue; } UINT b = a; while (b < 64 && (r.setWords[i] >> b & 1)) b++;
            old<void(STDMETHODCALLTYPE*)(List*, UINT, UINT, const void*, UINT)>(l, S(SL_SetGraphicsRoot32BitConstants, SL_SetComputeRoot32BitConstants))(l, i, b - a, &r.word[i][a], a); a = b; } break;
        default: break;
    }
}
// The card we draw with is that of the first list with the pass on it, not the first one Vodka opened: it opens cards one
// by one and lets go those it can't use. Lists of any other device are left alone. The device is never let go by us.
static std::atomic<ID3D12Device*> g_card{nullptr};
static bool rightCard(List* l) {
    ComPtr<ID3D12Device> d; if (FAILED(l->GetDevice(IID_PPV_ARGS(&d)))) return false;
    ID3D12Device* none = nullptr; if (g_card.compare_exchange_strong(none, d.Get())) { d->AddRef(); mp_device(d.Get()); }
    if (g_card.load() == d.Get()) return true;
    static std::atomic<bool> told{false}; if (!told.exchange(true)) say("a list of another device has the pass too: left alone"); return false;
}
static void learnFrom(Shadow& s);
static void fire(List* l, Shadow& s) {
    if (!s.bound || s.fired) return;
    if (!s.whole) { s.fired = true; mp_count[C_UNKNOWN]++; return; }
    if (!s.touched) { mp_count[C_EMPTY]++; return; }
    if (!rightCard(l)) { s.fired = true; memset(s.tally, 0, sizeof s.tally); return; }
    learnFrom(s); s.fired = true; if (g_dead.load(std::memory_order_relaxed)) return;
    uint64_t wh = mp_size; Rec k; int what = wh ? mp_begin((uint32_t)wh, (uint32_t)(wh >> 32), &k) : 0;
    if (!what) return;
    s.events.push_back({false, 0, what == 1 ? k.slot : -1, false}); if (what != 1) return; trip(3);
    // Only what is listed in the restore below is touched. The targets stay as Vodka bound them.
    using SetHeaps = void(STDMETHODCALLTYPE*)(List*, UINT, ID3D12DescriptorHeap* const*); using SetRoot = void(STDMETHODCALLTYPE*)(List*, ID3D12RootSignature*); using SetPso = void(STDMETHODCALLTYPE*)(List*, ID3D12PipelineState*);
    auto heaps = old<SetHeaps>(l, SL_SetDescriptorHeaps); heaps(l, 1, &k.heap);
    old<SetRoot>(l, SL_SetGraphicsRootSignature)(l, k.root);
    rootArg(l, SL_SetGraphicsRootDescriptorTable, 2, D3D12_GPU_DESCRIPTOR_HANDLE{k.table});
    auto vp = old<void(STDMETHODCALLTYPE*)(List*, UINT, const D3D12_VIEWPORT*)>(l, SL_RSSetViewports); auto sc = old<void(STDMETHODCALLTYPE*)(List*, UINT, const D3D12_RECT*)>(l, SL_RSSetScissorRects);
    D3D12_VIEWPORT v{0, 0, (float)(uint32_t)wh, (float)(wh >> 32), 0, 1}; D3D12_RECT r{0, 0, (LONG)(uint32_t)wh, (LONG)(wh >> 32)}; vp(l, 1, &v); sc(l, 1, &r);
    auto topo = old<void(STDMETHODCALLTYPE*)(List*, D3D12_PRIMITIVE_TOPOLOGY)>(l, SL_IASetPrimitiveTopology); topo(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto ref = old<void(STDMETHODCALLTYPE*)(List*, UINT)>(l, SL_OMSetStencilRef); ref(l, k.reference);
    auto setp = old<SetPso>(l, SL_SetPipelineState);
    for (int i = 0; i < 6; i++) if (k.most[i] && k.pso[i] && k.sig[i]) { setp(l, k.pso[i]); old<void(STDMETHODCALLTYPE*)(List*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64)>(l, SL_ExecuteIndirect)(l, k.sig[i], k.most[i], k.memory, k.args[i], k.memory, k.counts[i]); }
    if (g_noRestore) return;   // the test's own check: without the part below the picture must break
    heaps(l, s.heapN, s.heapN ? s.heaps : nullptr);
    // Ours is not theirs: setting it first makes sure every argument of theirs is taken as new. The compute side was not
    // touched, but its tables and constants are set again too, as a change of heaps unsets tables on some drivers.
    putRoots(l, s.g, false);
    if (s.c.sig) { old<SetRoot>(l, SL_SetComputeRootSignature)(l, k.root); putRoots(l, s.c, true); }
    if (s.rays) old<void(STDMETHODCALLTYPE*)(List*, ID3D12StateObject*)>(l, SL_SetPipelineState1)(l, s.rayState); else if (s.pso) setp(l, s.pso);
    if (s.vpN) vp(l, s.vpN, s.vp); if (s.scN) sc(l, s.scN, s.sc);
    auto vb = old<void(STDMETHODCALLTYPE*)(List*, UINT, UINT, const D3D12_VERTEX_BUFFER_VIEW*)>(l, SL_IASetVertexBuffers); for (UINT i = 0; i < 2; i++) vb(l, i, 1, s.vb[i].BufferLocation ? &s.vb[i] : nullptr);
    topo(l, s.topo); old<void(STDMETHODCALLTYPE*)(List*, const D3D12_INDEX_BUFFER_VIEW*)>(l, SL_IASetIndexBuffer)(l, s.ib.BufferLocation ? &s.ib : nullptr); ref(l, s.stencil);
}

// ---- The stencil and depth rule of the title's own pipelines: what most draws of the pass use
struct Rule { D3D12_DEPTH_STENCIL_DESC d; uint64_t used; };
static std::mutex g_learnLock; static std::unordered_map<ID3D12PipelineState*, Rule> g_rules; static std::vector<Tally> g_seen; static UINT g_seenN; static bool g_told; static D3D12_DEPTH_STENCIL_DESC g_toldRule; static UINT g_toldRef; static UINT g_want = 256; static const size_t RULES_MOST = 16384; static uint64_t g_ruleClock;
static void tally(Shadow& s) { s.touched = true; for (auto& t : s.tally) { if (t.n && (t.pso != s.pso || t.ref != s.stencil)) continue; t = {s.pso, s.stencil, t.n + 1}; return; } }
static void learnFrom(Shadow& s) {   // at the end of a pass: a lock a pass, not a draw
    std::lock_guard<std::mutex> g(g_learnLock);
    for (auto& t : s.tally) { if (!t.n) break; auto it = g_rules.find(t.pso); if (it == g_rules.end()) continue; it->second.used = ++g_ruleClock; g_seenN += t.n; bool there = false; for (auto& x : g_seen) if (x.pso == t.pso && x.ref == t.ref) { x.n += t.n; there = true; break; } if (!there && g_seen.size() < 4096) g_seen.push_back(t); }
    memset(s.tally, 0, sizeof s.tally); if (g_seenN < g_want) return;
    // Pipelines of one rule count together.
    const Tally* best = nullptr; UINT most = 0;
    auto same = [](const Tally& a, const Tally& b) { return a.ref == b.ref && !memcmp(&g_rules[a.pso].d, &g_rules[b.pso].d, sizeof(D3D12_DEPTH_STENCIL_DESC)); };
    for (auto& a : g_seen) { if (!g_rules[a.pso].d.DepthEnable || !g_rules[a.pso].d.DepthWriteMask) continue; UINT n = 0; for (auto& b : g_seen) if (same(a, b)) n += b.n; if (n > most) most = n, best = &a; }
    // The one in use stays until another has more than twice its draws: which of two wins may change from street to street.
    UINT now = 0; if (g_told) for (auto& b : g_seen) if (b.ref == g_toldRef && !memcmp(&g_rules[b.pso].d, &g_toldRule, sizeof g_toldRule)) now += b.n;
    if (best && (!g_told || most > 2 * now)) { g_told = true; g_toldRule = g_rules[best->pso].d; g_toldRef = best->ref; mp_learned(&g_toldRule, g_toldRef, s.dsv, g_seenN, most); }
    g_seen.clear(); g_seenN = 0; g_want = 60000;   // looked at again now and then, not each frame
}
static void noteRule(ID3D12PipelineState* p, const D3D12_DEPTH_STENCIL_DESC& d) {
    D3D12_DEPTH_STENCIL_DESC c; memset((void*)&c, 0, sizeof c); c.DepthEnable = d.DepthEnable != 0; c.DepthWriteMask = d.DepthWriteMask; c.DepthFunc = d.DepthFunc; c.StencilEnable = d.StencilEnable != 0; c.StencilReadMask = d.StencilReadMask; c.StencilWriteMask = d.StencilWriteMask; c.FrontFace = d.FrontFace; c.BackFace = d.BackFace;
    std::lock_guard<std::mutex> g(g_learnLock);
    if (!g_rules.count(p) && g_rules.size() >= RULES_MOST) {   // drop only the least recently drawn rules, not the ones in use
        std::vector<std::pair<uint64_t, ID3D12PipelineState*>> old;
        old.reserve(g_rules.size());
        for (auto& x : g_rules) old.push_back({x.second.used, x.first});
        size_t drop = old.size() / 4 + 1;
        std::nth_element(old.begin(), old.begin() + drop, old.end());
        for (size_t i = 0; i < drop; i++) g_rules.erase(old[i].second);
        UINT n = 0; size_t k = 0;
        for (auto& x : g_seen) if (g_rules.count(x.pso)) { g_seen[k++] = x; n += x.n; }
        g_seen.resize(k); g_seenN = n;
    }
    g_rules[p] = {c, ++g_ruleClock};
}

// ---- The list's calls
static void hold(void* l, bool open);
#define H(ret, name, ...) static ret STDMETHODCALLTYPE h_##name(List* l, __VA_ARGS__)
H(void, SetPipelineState, ID3D12PipelineState* p) { auto& s = of(l); s.pso = p; s.rays = false; old<decltype(&h_SetPipelineState)>(l, SL_SetPipelineState)(l, p); }
H(void, SetDescriptorHeaps, UINT n, ID3D12DescriptorHeap* const* h) { auto& s = of(l); s.heapN = n < 2 ? n : 2; for (UINT i = 0; i < n && i < 2; i++) s.heaps[i] = h[i]; old<decltype(&h_SetDescriptorHeaps)>(l, SL_SetDescriptorHeaps)(l, n, h); }
H(void, GRootSig, ID3D12RootSignature* r) { of(l).g.begin(r); old<decltype(&h_GRootSig)>(l, SL_SetGraphicsRootSignature)(l, r); }
H(void, CRootSig, ID3D12RootSignature* r) { of(l).c.begin(r); old<decltype(&h_CRootSig)>(l, SL_SetComputeRootSignature)(l, r); }
#define ARG(name, slotname, side, k) H(void, name, UINT i, UINT64 v) { auto& r = of(l).side; if (i < 64) { r.kind[i] = k; r.value[i] = v; } old<decltype(&h_##name)>(l, slotname)(l, i, v); }
ARG(GTable, SL_SetGraphicsRootDescriptorTable, g, TableArg) ARG(CTable, SL_SetComputeRootDescriptorTable, c, TableArg)
ARG(GCbv, SL_SetGraphicsRootConstantBufferView, g, Cbv) ARG(CCbv, SL_SetComputeRootConstantBufferView, c, Cbv)
ARG(GSrv, SL_SetGraphicsRootShaderResourceView, g, Srv) ARG(CSrv, SL_SetComputeRootShaderResourceView, c, Srv)
ARG(GUav, SL_SetGraphicsRootUnorderedAccessView, g, Uav) ARG(CUav, SL_SetComputeRootUnorderedAccessView, c, Uav)
static void consts(Roots& r, UINT i, UINT n, const void* v, UINT at) { if (i >= 64 || at + n > 64 || !n) return; if (r.kind[i] != Const) { r.kind[i] = Const; r.setWords[i] = 0; } memcpy(&r.word[i][at], v, n * 4); r.setWords[i] |= (n == 64 ? ~0ull : ((1ull << n) - 1)) << at; }
H(void, GConst, UINT i, UINT v, UINT at) { consts(of(l).g, i, 1, &v, at); old<decltype(&h_GConst)>(l, SL_SetGraphicsRoot32BitConstant)(l, i, v, at); }
H(void, CConst, UINT i, UINT v, UINT at) { consts(of(l).c, i, 1, &v, at); old<decltype(&h_CConst)>(l, SL_SetComputeRoot32BitConstant)(l, i, v, at); }
H(void, GConsts, UINT i, UINT n, const void* v, UINT at) { consts(of(l).g, i, n, v, at); old<decltype(&h_GConsts)>(l, SL_SetGraphicsRoot32BitConstants)(l, i, n, v, at); }
H(void, CConsts, UINT i, UINT n, const void* v, UINT at) { consts(of(l).c, i, n, v, at); old<decltype(&h_CConsts)>(l, SL_SetComputeRoot32BitConstants)(l, i, n, v, at); }
H(void, Topology, D3D12_PRIMITIVE_TOPOLOGY t) { of(l).topo = t; old<decltype(&h_Topology)>(l, SL_IASetPrimitiveTopology)(l, t); }
H(void, IndexBuffer, const D3D12_INDEX_BUFFER_VIEW* v) { of(l).ib = v ? *v : D3D12_INDEX_BUFFER_VIEW{}; old<decltype(&h_IndexBuffer)>(l, SL_IASetIndexBuffer)(l, v); }
H(void, VertexBuffers, UINT a, UINT n, const D3D12_VERTEX_BUFFER_VIEW* v) { auto& s = of(l); for (UINT i = a; i < 2 && i < a + n; i++) s.vb[i] = v ? v[i - a] : D3D12_VERTEX_BUFFER_VIEW{}; old<decltype(&h_VertexBuffers)>(l, SL_IASetVertexBuffers)(l, a, n, v); }
H(void, Viewports, UINT n, const D3D12_VIEWPORT* v) { auto& s = of(l); s.vpN = n < 16 ? n : 16; memcpy(s.vp, v, s.vpN * sizeof *v); old<decltype(&h_Viewports)>(l, SL_RSSetViewports)(l, n, v); }
H(void, Scissors, UINT n, const D3D12_RECT* v) { auto& s = of(l); s.scN = n < 16 ? n : 16; memcpy(s.sc, v, s.scN * sizeof *v); old<decltype(&h_Scissors)>(l, SL_RSSetScissorRects)(l, n, v); }
H(void, StencilRef, UINT r) { of(l).stencil = r; old<decltype(&h_StencilRef)>(l, SL_OMSetStencilRef)(l, r); }
H(void, Draw, UINT a, UINT b, UINT c, UINT d) { auto& s = of(l); if (s.bound) tally(s); old<decltype(&h_Draw)>(l, SL_DrawInstanced)(l, a, b, c, d); }
H(void, DrawIndexed, UINT a, UINT b, UINT c, INT d, UINT e) { auto& s = of(l); if (s.bound) tally(s); old<decltype(&h_DrawIndexed)>(l, SL_DrawIndexedInstanced)(l, a, b, c, d, e); }
H(void, Mesh, UINT a, UINT b, UINT c) { auto& s = of(l); if (s.bound) tally(s); old<decltype(&h_Mesh)>(l, SL_DispatchMesh)(l, a, b, c); }
// An ExecuteIndirect of theirs may leave buffers and root arguments unset (those its signature changes): Vodka sets them again itself.
H(void, Indirect, ID3D12CommandSignature* g, UINT n, ID3D12Resource* a, UINT64 b, ID3D12Resource* c, UINT64 d) { auto& s = of(l); if (s.bound) tally(s); old<decltype(&h_Indirect)>(l, SL_ExecuteIndirect)(l, g, n, a, b, c, d); }
H(void, ClearRtv, D3D12_CPU_DESCRIPTOR_HANDLE h, const FLOAT* c, UINT n, const D3D12_RECT* r) { of(l); old<decltype(&h_ClearRtv)>(l, SL_ClearRenderTargetView)(l, h, c, n, r); }
H(void, Dispatch, UINT a, UINT b, UINT c) { of(l); old<decltype(&h_Dispatch)>(l, SL_Dispatch)(l, a, b, c); }
H(void, CopyRes, ID3D12Resource* a, ID3D12Resource* b) { of(l); old<decltype(&h_CopyRes)>(l, SL_CopyResource)(l, a, b); }
// For the log: six targets that are not the pass looked for (another size or other formats), each kind once.
static void notTaken(View* v, const SIZE_T* hs, uint64_t wh) {
    static std::mutex m; static std::vector<uint64_t> seen; char t[300]; int at = 0; uint64_t h = wh;
    for (int i = 0; i < 7; i++) { int k = i < 6 ? i : 8; View x{}; if (!hs[k] || !viewOf(hs[k], &x)) x = {}; h = h * 1099511628211ull + ((uint64_t)x.f << 40 ^ (uint64_t)x.w << 20 ^ x.h ^ x.readonly); at += snprintf(t + at, sizeof t - at, " %d:%ux%u%s", (int)x.f, x.w, x.h, x.readonly ? "r" : ""); }
    std::lock_guard<std::mutex> g(m); if (seen.size() >= 12) return; for (auto x : seen) if (x == h) return; seen.push_back(h);
    say("six targets, but not the pass at %ux%u:%s", (uint32_t)wh, (uint32_t)(wh >> 32), t);
}
H(void, Targets, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* h, BOOL one, const D3D12_CPU_DESCRIPTOR_HANDLE* d) {
    auto& s = of(l); SIZE_T hs[9]{}; for (UINT i = 0; i < n && i < 8 && h; i++) hs[i] = one ? h[0].ptr + i * s.rtvStep : h[i].ptr; hs[8] = d ? d->ptr : 0;
    uint64_t wh = mp_size.load(std::memory_order_relaxed);
    if (n == 6 || s.bound || s.targetN) if (!(s.targetN == n && !memcmp(hs, s.handles, sizeof hs))) {   // the same targets again do not end a pass
        // New views of the same textures do not end it either (Vodka makes views anew).
        View v[7]; bool ok = n == 6 && d && wh && viewOf(hs[8], &v[6]) && v[6].f == DXGI_FORMAT_D32_FLOAT_S8X24_UINT && !v[6].readonly;
        for (int i = 0; ok && i < 6; i++) ok = viewOf(hs[i], &v[i]) && v[i].r && v[i].f == GB[i];
        for (int i = 0; ok && i < 7; i++) ok = v[i].w == (uint32_t)wh && v[i].h == (wh >> 32);
        if (!ok && n == 6 && wh) notTaken(v, hs, wh);
        bool same = ok && s.bound; for (int i = 0; same && i < 7; i++) same = s.target[i] == v[i].r;
        if (!same) { fire(l, s); s.bound = s.fired = s.touched = false; if (ok) { s.bound = true; s.dsv = v[6].f; for (int i = 0; i < 7; i++) s.target[i] = v[i].r; mp_count[C_CANDIDATE]++; } }
        memcpy(s.handles, hs, sizeof hs); s.targetN = n;
    } else if (n || hs[8]) touchViews(hs, n < 8 ? n : 8, hs[8]);
    old<decltype(&h_Targets)>(l, SL_OMSetRenderTargets)(l, n, h, one, d);
}
static bool ours(const Shadow& s, ID3D12Resource* r) { for (int i = 0; i < 7; i++) if (s.target[i] == r) return true; return false; }
H(void, OldBarrier, UINT n, const D3D12_RESOURCE_BARRIER* b) { auto& s = of(l); if (s.bound && !s.fired) for (UINT i = 0; i < n; i++) if (b[i].Type != D3D12_RESOURCE_BARRIER_TYPE_UAV && (b[i].Type == D3D12_RESOURCE_BARRIER_TYPE_ALIASING || ours(s, b[i].Transition.pResource))) { fire(l, s); break; } old<decltype(&h_OldBarrier)>(l, SL_ResourceBarrier)(l, n, b); }
H(void, Barrier, UINT32 n, const D3D12_BARRIER_GROUP* g) {
    auto& s = of(l);
    if (s.bound && !s.fired) for (UINT i = 0; i < n; i++) if (g[i].Type == D3D12_BARRIER_TYPE_TEXTURE) for (UINT k = 0; k < g[i].NumBarriers; k++) { auto& b = g[i].pTextureBarriers[k]; if ((b.LayoutBefore == D3D12_BARRIER_LAYOUT_RENDER_TARGET || b.LayoutBefore == D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE) && ours(s, b.pResource)) { fire(l, s); i = n - 1; break; }
        // Out of a layout the pass was never seen drawn in: whether something may still be drawn here is not known.
        if (g_careful && s.touched && ours(s, b.pResource)) { s.fired = true; mp_count[C_UNKNOWN]++; i = n - 1; break; } }
    old<decltype(&h_Barrier)>(l, SL_Barrier)(l, n, g);
}
static HRESULT STDMETHODCALLTYPE h_Close(List* l) { auto& s = of(l); fire(l, s); s.bound = false; s.targetN = 0; memset(s.handles, 0, sizeof s.handles); HRESULT r = old<decltype(&h_Close)>(l, SL_Close)(l); if (SUCCEEDED(r)) s.closed = true; hold(l, false); return r; }
// No lock: a list may only be reset after the call that sent it has come back, so nobody else looks at its events now.
static void given(Shadow& s) { if (s.events.empty()) return; for (auto& e : s.events) if (e.slot >= 0 && !e.sent) mp_dropped(e.slot); s.events.clear(); }
static UINT stepOf(List* l) { ComPtr<ID3D12Device> d; return FAILED(l->GetDevice(IID_PPV_ARGS(&d))) ? 0 : d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); }
H(HRESULT, Reset, ID3D12CommandAllocator* a, ID3D12PipelineState* p) { trip(2); auto& s = of(l); given(s); HRESULT r = old<decltype(&h_Reset)>(l, SL_Reset)(l, a, p); if (FAILED(r)) return r; hold(l, true); s.begin(); s.pso = p; if (!s.rtvStep) s.rtvStep = stepOf(l); s.whole = true; if (t_upscaling) of(l); return r; }
H(void, ClearState, ID3D12PipelineState* p) { auto& s = of(l); fire(l, s); auto e = std::move(s.events); auto m = s.marked; s.begin(); s.events = std::move(e); s.marked = m; s.pso = p; old<decltype(&h_ClearState)>(l, SL_ClearState)(l, p); hold(l, true); }
// The list is gone when its last reference goes: its Shadow (about 39 kB) and events go with it.
static ULONG STDMETHODCALLTYPE h_Release(List* l) {
    std::shared_ptr<Shadow> sp = find_sp(l);
    if (sp) t_last = sp;
    auto fn = old<decltype(&h_Release)>(l, SL_Release);
    ULONG r = fn(l);
    if (r == 0) {
        std::shared_ptr<Shadow> gone;
        AcquireSRWLockExclusive(&g_listLock);
        auto it = g_lists.find(l);
        if (it != g_lists.end()) { gone = it->second; gone->gone.store(true, std::memory_order_release); g_lists.erase(it); }
        ReleaseSRWLockExclusive(&g_listLock);
        if (gone) {
            given(*gone);
            if (t_last == gone) t_last.reset();
        }
    }
    return r;
}

// Only on a Vodka that was not tested. What these set can't be set back by this file, or is not kept by it: from there on the list is not known, until its next Reset.
static void strange(List* l, const char* what) { of(l).whole = false; static std::atomic<int> told{0}; if (told++ < 3) say("a list with a call the tested Vodka never makes (%s): left alone from there on", what); }
H(void, Rays, ID3D12StateObject* p) { auto& s = of(l); s.rays = true; s.rayState = p; old<decltype(&h_Rays)>(l, SL_SetPipelineState1)(l, p); }
H(void, RenderPass, UINT n, const D3D12_RENDER_PASS_RENDER_TARGET_DESC* r, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC* d, D3D12_RENDER_PASS_FLAGS f) { auto& s = of(l); fire(l, s); s.bound = s.fired = s.touched = false; s.targetN = 0; memset(s.handles, 0, sizeof s.handles); old<decltype(&h_RenderPass)>(l, SL_BeginRenderPass)(l, n, r, d, f); }
H(void, Bundle, ID3D12GraphicsCommandList* b) { auto& s = of(l); if (s.bound) s.touched = true; strange(l, "a bundle"); old<decltype(&h_Bundle)>(l, SL_ExecuteBundle)(l, b); }
H(void, Protected, ID3D12ProtectedResourceSession* p) { if (p) strange(l, "protected memory"); old<decltype(&h_Protected)>(l, SL_SetProtectedResourceSession)(l, p); }
H(void, TwoRefs, UINT a, UINT b) { of(l).stencil = a; if (a != b) strange(l, "two stencil references"); old<decltype(&h_TwoRefs)>(l, SL_OMSetFrontAndBackStencilRef)(l, a, b); }
H(void, DepthBias, FLOAT a, FLOAT b, FLOAT c) { strange(l, "a depth bias"); old<decltype(&h_DepthBias)>(l, SL_RSSetDepthBias)(l, a, b, c); }
H(void, StripCut, D3D12_INDEX_BUFFER_STRIP_CUT_VALUE v) { strange(l, "a strip cut value"); old<decltype(&h_StripCut)>(l, SL_IASetIndexBufferStripCutValue)(l, v); }

#define P(slotname, fn) {slotname, (void*)h_##fn}
static std::vector<Put> madePuts() {
    std::vector<Put> v = {P(SL_Close, Close), P(SL_Reset, Reset), P(SL_ClearState, ClearState), P(SL_SetPipelineState, SetPipelineState), P(SL_SetDescriptorHeaps, SetDescriptorHeaps), P(SL_SetGraphicsRootSignature, GRootSig), P(SL_SetComputeRootSignature, CRootSig),
        P(SL_SetGraphicsRootDescriptorTable, GTable), P(SL_SetComputeRootDescriptorTable, CTable), P(SL_SetGraphicsRootConstantBufferView, GCbv), P(SL_SetComputeRootConstantBufferView, CCbv), P(SL_SetGraphicsRootShaderResourceView, GSrv), P(SL_SetComputeRootShaderResourceView, CSrv),
        P(SL_SetGraphicsRootUnorderedAccessView, GUav), P(SL_SetComputeRootUnorderedAccessView, CUav), P(SL_SetGraphicsRoot32BitConstant, GConst), P(SL_SetComputeRoot32BitConstant, CConst), P(SL_SetGraphicsRoot32BitConstants, GConsts), P(SL_SetComputeRoot32BitConstants, CConsts),
        P(SL_IASetPrimitiveTopology, Topology), P(SL_IASetIndexBuffer, IndexBuffer), P(SL_IASetVertexBuffers, VertexBuffers), P(SL_RSSetViewports, Viewports), P(SL_RSSetScissorRects, Scissors), P(SL_OMSetStencilRef, StencilRef), P(SL_OMSetRenderTargets, Targets), P(SL_ResourceBarrier, OldBarrier),
        P(SL_Barrier, Barrier), P(SL_DrawInstanced, Draw), P(SL_DrawIndexedInstanced, DrawIndexed), P(SL_DispatchMesh, Mesh), P(SL_ExecuteIndirect, Indirect), P(SL_ClearRenderTargetView, ClearRtv), P(SL_Dispatch, Dispatch), P(SL_CopyResource, CopyRes), P(SL_Release, Release)};
    if (g_careful) v.insert(v.end(), {P(SL_SetPipelineState1, Rays), P(SL_BeginRenderPass, RenderPass), P(SL_ExecuteBundle, Bundle), P(SL_SetProtectedResourceSession, Protected)});
    if (g_careful && g_list9) v.insert(v.end(), {P(SL_OMSetFrontAndBackStencilRef, TwoRefs), P(SL_RSSetDepthBias, DepthBias), P(SL_IASetIndexBufferStripCutValue, StripCut)});
    return v;
}
static const std::vector<Put>& allPuts() { static const std::vector<Put> v = madePuts(); return v; }   // first asked for by takeList's hold
// After a list is made, reset or closed: its table is another one, or has been written again. Put our entries where they are not.
// A new list's table is made from the shared one of closed lists, so there only Reset and Release are replaced.
static const std::vector<Put>& closedPuts() { static const std::vector<Put> v = {P(SL_Reset, Reset), P(SL_Release, Release)}; return v; }
// Somebody else's entry where Direct3D's own was never seen: if he hooks again after us there would be no way out of the loop. Then we stay away.
static bool foreign(void** vt) {
    for (auto& p : allPuts()) { if (p.slot == SL_Release) continue; void* f = vt[p.slot]; if (!f || f == p.fn || g_core[K_LIST][p.slot].load(std::memory_order_relaxed) || box_is_d3d(f)) continue; char t[200]; snprintf(t, sizeof t, "another program (%s) hooked the game's lists first", box_name(f)); g_dead = true; mp_off(t); return true; }
    return false;
}
static void hold(void* l, bool open) {
    if (!g_dead.load(std::memory_order_relaxed) && foreign(*(void***)l)) return; if (g_dead.load(std::memory_order_relaxed) && !find(l)) return;
    Shadow& s = of(l); void** vt = *(void***)l; if ((char*)vt < (char*)l || (char*)vt >= (char*)l + 65536) { s.own = nullptr; patch(vt, g_list9 ? LIST9_SLOTS : LIST_SLOTS, open ? allPuts() : closedPuts(), open ? "open list, shared table" : "closed list, shared table", K_LIST); return; }
    static std::atomic<bool> told{false}; if (!told.exchange(true)) say("hook: a drawing list, %d calls (they were of %s, the table lies in the list)", (int)allPuts().size(), box_name(vt[SL_Reset]));
    for (auto& p : allPuts()) { if (vt[p.slot] != p.fn) { if (open || p.slot == SL_Reset) noteCore(K_LIST, p.slot, vt[p.slot]); s.old[p.slot] = vt[p.slot]; vt[p.slot] = p.fn; } else if (!s.old[p.slot]) for (int i = 0; i < g_tableN; i++) if (g_tables[i].at[SL_Reset] == (void*)h_Reset && g_tables[i].old[p.slot]) { s.old[p.slot] = g_tables[i].old[p.slot]; break; } }
    s.own = vt;
}
static void checkOwn(Shadow& s) { if (!s.own || *(void***)s.list != s.own) return; for (auto& p : allPuts()) if (s.own[p.slot] != p.fn) { if (g_rewritten++ < 5) say("hook: entry %d was written again while recording", p.slot); s.old[p.slot] = s.own[p.slot]; s.own[p.slot] = p.fn; } }
// The pass is drawn on lists of the drawing kind. Those of computing, copying and video (a frame generator's, a recorder's) are never touched.
static bool drawing(D3D12_COMMAND_LIST_TYPE t) { return t == D3D12_COMMAND_LIST_TYPE_DIRECT; }
static std::atomic<bool> g_lists_{false};
static void takeList(void* made) {
    ComPtr<List> l; if (!made || FAILED(((IUnknown*)made)->QueryInterface(IID_PPV_ARGS(&l)))) { mp_off("no ID3D12GraphicsCommandList7"); g_dead = true; return; }
    if ((void*)l.Get() != made) { mp_off("the newest list interface is another object"); g_dead = true; return; }
    // Asked once, for the first list: all of one Direct3D are of one kind.
    if (g_careful) { static const bool nine = [&] { ComPtr<ID3D12GraphicsCommandList9> n; return SUCCEEDED(l.As(&n)) && (void*)n.Get() == made; }(); g_list9 = nine; } hold(made, false);
}
// A list made before the lists were looked at: it is closed now and waits to be sent, so nobody records on it before this call is over.
static void meet(ID3D12CommandList* l) { if (!l || !drawing(l->GetType())) return; takeList(l); }

// ---- Sending: now it is known which frame each list is of
static void STDMETHODCALLTYPE h_Execute(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* ls) {
    auto go = old<decltype(&h_Execute)>(q, SQ_ExecuteCommandLists);
    if (t_in[SQ_ExecuteCommandLists] == q || q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return go(q, n, ls);
    mp_count[C_LISTS] += n; box_life(); if (!g_dead.load(std::memory_order_relaxed)) for (UINT i = 0; i < n; i++) if (!find(ls[i])) meet(ls[i]);
    // Only lists with the pass or the upscaler's call in them have an order that counts. All others (a frame generator's
    // queue, say) go past the lock, behind which one may wait up to wait_ms for the game.
    { bool any = false; for (UINT i = 0; i < n && !any; i++) if (Shadow* s = find(ls[i])) any = !s->events.empty() || s->closedSent; if (!any) { mp_count[C_SENT]++; return go(q, n, ls); } }
    std::lock_guard<std::mutex> g(g_sendLock); std::vector<int32_t> used;
    for (UINT i = 0; i < n; i++) if (Shadow* s = find(ls[i])) {
        if (s->closedSent) { if (!mp_count[C_RESENT]++) mp_off("Vodka sent one list twice, which this drawing does not know"); g_dead = true; continue; }
        for (auto& e : s->events) {
            if (e.mark) { if (!e.sent) { g_ended = e.id; g_won = false; mp_count[C_MARK]++; } e.sent = true; continue; }
            if (e.sent) { if (!mp_count[C_RESENT]++) mp_off("Vodka sent one list twice, which this drawing does not know"); g_dead = true; continue; }
            e.sent = true; if (e.slot >= 0) used.push_back(e.slot);
            if (!g_won) g_won = mp_frame(e.slot, g_ended + 1) != 0;
        }
        // A closed list waits to be Reset or let go: its sent events are not needed any more.
        if (s->closed) { std::vector<Event>().swap(s->events); s->closedSent = true; }
    }
    static ID3D12CommandQueue* one; if (!used.empty()) { if (!one) one = q; else if (one != q) mp_off("Vodka draws on two queues, which this drawing does not know"); }   // one fence, one order
    uint64_t v = used.empty() ? 0 : mp_sent(used.data(), (uint32_t)used.size());
    go(q, n, ls); mp_count[C_SENT]++;
    if (v) q->Signal(mp_fence(), v);
}

// ---- The device's calls
static void STDMETHODCALLTYPE h_Rtv(ID3D12Device* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) { noteView(h.ptr, r, v ? v->Format : DXGI_FORMAT_UNKNOWN, 0); old<decltype(&h_Rtv)>(d, SD_CreateRenderTargetView)(d, r, v, h); }
static void STDMETHODCALLTYPE h_Dsv(ID3D12Device* d, ID3D12Resource* r, const D3D12_DEPTH_STENCIL_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) { noteView(h.ptr, r, v ? v->Format : DXGI_FORMAT_UNKNOWN, v ? v->Flags : 0); old<decltype(&h_Dsv)>(d, SD_CreateDepthStencilView)(d, r, v, h); }
static HRESULT STDMETHODCALLTYPE h_List(ID3D12Device* d, UINT n, D3D12_COMMAND_LIST_TYPE t, ID3D12CommandAllocator* a, ID3D12PipelineState* p, REFIID id, void** o) { HRESULT r = old<decltype(&h_List)>(d, SD_CreateCommandList)(d, n, t, a, p, id, o); if (SUCCEEDED(r) && o && *o && drawing(t) && !g_dead) { takeList(*o); if (g_dead) return r; hold(*o, true); auto& s = of(*o); s.whole = true; s.rtvStep = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); given(s); s.begin(); s.pso = p; } return r; }
static HRESULT STDMETHODCALLTYPE h_List1(ID3D12Device* d, UINT n, D3D12_COMMAND_LIST_TYPE t, D3D12_COMMAND_LIST_FLAGS f, REFIID id, void** o) { HRESULT r = old<decltype(&h_List1)>(d, SD_CreateCommandList1)(d, n, t, f, id, o); if (SUCCEEDED(r) && o && *o && drawing(t) && !g_dead) { takeList(*o); if (g_dead) return r; auto& s = of(*o); s.rtvStep = d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); given(s); s.begin(); } return r; }
// Only where its method table lies is kept: all queues of Direct3D share one, and it is written when the lists are (hook_lists).
static std::atomic<void**> g_queueTable{nullptr}; static std::atomic<void**> g_deviceTable{nullptr}; static std::atomic<bool> g_queueSeen{false};
static void queuesNow() { if (void** vt = g_queueTable.exchange(nullptr)) patch(vt, SQ_ExecuteCommandLists + 1, {{SQ_ExecuteCommandLists, (void*)h_Execute}}, "queue", K_QUEUE); }
static void* real(void* o);
static void queueMade(void* o) {
    trip(1); void* q = real(o); void** vt = *(void***)q; g_queueSeen = true; static void** last; if (vt == last) return; last = vt;
    if (vt[SQ_ExecuteCommandLists] != (void*)h_Execute) noteCoreAt(K_QUEUE, SQ_ExecuteCommandLists, &vt[SQ_ExecuteCommandLists]);   // now, before the game shows a picture and overlays come
    if ((char*)vt >= (char*)q && (char*)vt < (char*)q + 65536) { patch(vt, SQ_ExecuteCommandLists + 1, {{SQ_ExecuteCommandLists, (void*)h_Execute}}, "queue with a table of its own", K_QUEUE); return; }
    g_queueTable = vt; if (g_lists_) queuesNow();
}
static HRESULT STDMETHODCALLTYPE h_Queue(ID3D12Device* d, const D3D12_COMMAND_QUEUE_DESC* q, REFIID id, void** o) { HRESULT r = old<decltype(&h_Queue)>(d, SD_CreateCommandQueue)(d, q, id, o); if (SUCCEEDED(r) && o && *o && q && q->Type == D3D12_COMMAND_LIST_TYPE_DIRECT) queueMade(*o); return r; }
// Streamline may hand out stand-ins that pass calls on to the real object. The real one is asked for by the name Streamline gives it
// (StreamlineRetrieveBaseInterface); any other object doesn't know that name.
static void* real(void* o) {
    static const GUID BASE = {0xADEC44E2, 0x61F0, 0x45C3, {0xAD, 0x9F, 0x1B, 0x37, 0x37, 0x92, 0x84, 0xFF}}; void* b = nullptr; if (FAILED(((IUnknown*)o)->QueryInterface(BASE, &b)) || !b || b == o) return o;
    // Not let go: whether Streamline counted this is not known, and one too many costs nothing.
    static std::atomic<bool> told{false}; if (!told.exchange(true)) say("an object of Streamline's stands before the real one: the real one is used"); return b;   // the stand-in keeps it alive
}
static bool sixFormats(UINT n, const DXGI_FORMAT* f) { return n == 6 && !memcmp(f, GB, sizeof GB); }
static HRESULT STDMETHODCALLTYPE h_Pso(ID3D12Device* d, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* p, REFIID id, void** o) {
    box_life(); HRESULT r = old<decltype(&h_Pso)>(d, SD_CreateGraphicsPipelineState)(d, p, id, o);
    if (SUCCEEDED(r) && o && *o && p && sixFormats(p->NumRenderTargets, p->RTVFormats)) noteRule((ID3D12PipelineState*)*o, p->DepthStencilState);
    return r;
}
// A pipeline given as a stream: a run of (type, description), each at a multiple of 8. Read until the first type not known here.
static bool readStream(const D3D12_PIPELINE_STATE_STREAM_DESC& s, D3D12_DEPTH_STENCIL_DESC* depth, bool* six) {
    const uint8_t *p = (const uint8_t*)s.pPipelineStateSubobjectStream, *end = p + s.SizeInBytes; bool got = false; *six = false;
    while (p + 8 <= end) {
        uint32_t t = *(const uint32_t*)p; size_t size, align = 8;
        switch (t) {
#define T(name, type) case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_##name: size = sizeof(type); align = alignof(type); break;
            T(ROOT_SIGNATURE, void*) T(VS, D3D12_SHADER_BYTECODE) T(PS, D3D12_SHADER_BYTECODE) T(DS, D3D12_SHADER_BYTECODE) T(HS, D3D12_SHADER_BYTECODE) T(GS, D3D12_SHADER_BYTECODE) T(CS, D3D12_SHADER_BYTECODE) T(AS, D3D12_SHADER_BYTECODE) T(MS, D3D12_SHADER_BYTECODE)
            T(STREAM_OUTPUT, D3D12_STREAM_OUTPUT_DESC) T(BLEND, D3D12_BLEND_DESC) T(SAMPLE_MASK, UINT) T(RASTERIZER, D3D12_RASTERIZER_DESC) T(RASTERIZER1, D3D12_RASTERIZER_DESC1) T(RASTERIZER2, D3D12_RASTERIZER_DESC2) T(DEPTH_STENCIL, D3D12_DEPTH_STENCIL_DESC) T(DEPTH_STENCIL1, D3D12_DEPTH_STENCIL_DESC1) T(DEPTH_STENCIL2, D3D12_DEPTH_STENCIL_DESC2)
            T(INPUT_LAYOUT, D3D12_INPUT_LAYOUT_DESC) T(IB_STRIP_CUT_VALUE, D3D12_INDEX_BUFFER_STRIP_CUT_VALUE) T(PRIMITIVE_TOPOLOGY, D3D12_PRIMITIVE_TOPOLOGY_TYPE) T(RENDER_TARGET_FORMATS, D3D12_RT_FORMAT_ARRAY) T(DEPTH_STENCIL_FORMAT, DXGI_FORMAT) T(SAMPLE_DESC, DXGI_SAMPLE_DESC) T(NODE_MASK, UINT)
            T(CACHED_PSO, D3D12_CACHED_PIPELINE_STATE) T(FLAGS, D3D12_PIPELINE_STATE_FLAGS) T(VIEW_INSTANCING, D3D12_VIEW_INSTANCING_DESC)
#undef T
            default: return got && *six;
        }
        const uint8_t* at = (const uint8_t*)(((uintptr_t)p + 4 + align - 1) & ~(uintptr_t)(align - 1)); if (at + size > end) break;
        if (t == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL || t == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1) { memcpy(depth, at, sizeof *depth); got = true; }   // the second only has a field more, at the end
        else if (t == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL2) { D3D12_DEPTH_STENCIL_DESC2 x; memcpy(&x, at, sizeof x); depth->DepthEnable = x.DepthEnable; depth->DepthWriteMask = x.DepthWriteMask; depth->DepthFunc = x.DepthFunc; depth->StencilEnable = x.StencilEnable; depth->StencilReadMask = x.FrontFace.StencilReadMask; depth->StencilWriteMask = x.FrontFace.StencilWriteMask;
            auto f = [](const D3D12_DEPTH_STENCILOP_DESC1& o) { return D3D12_DEPTH_STENCILOP_DESC{o.StencilFailOp, o.StencilDepthFailOp, o.StencilPassOp, o.StencilFunc}; }; depth->FrontFace = f(x.FrontFace); depth->BackFace = f(x.BackFace); got = true; }
        else if (t == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS) { D3D12_RT_FORMAT_ARRAY x; memcpy(&x, at, sizeof x); *six = sixFormats(x.NumRenderTargets, x.RTFormats); }
        p = (const uint8_t*)(((uintptr_t)at + size + 7) & ~(uintptr_t)7);
    }
    return got && *six;
}
static HRESULT STDMETHODCALLTYPE h_PsoStream(ID3D12Device* d, const D3D12_PIPELINE_STATE_STREAM_DESC* p, REFIID id, void** o) {
    box_life(); HRESULT r = old<decltype(&h_PsoStream)>(d, SD_CreatePipelineState)(d, p, id, o);
    if (SUCCEEDED(r) && o && *o && p && p->pPipelineStateSubobjectStream) { D3D12_DEPTH_STENCIL_DESC x; bool six; if (readStream(*p, &x, &six)) noteRule((ID3D12PipelineState*)*o, x); }
    return r;
}

// ---- Called from src/
extern "C" void hook_upscaling(uint64_t frame) { t_upscaling = frame; }   // on the game's thread, around its upscaler call
static void listsNow(void** vt) { patch(vt, SD_CreateCommandList1 + 1, {{SD_CreateCommandList, (void*)h_List}, {SD_CreateCommandList1, (void*)h_List1}}, "device, its lists", K_DEVICE); }
// The game draws frames: from now on its drawing lists are looked at. 0: no queue was seen to send them.
extern "C" int hook_lists() { if (g_dead) return 0; void** d = g_deviceTable; if (!d || !g_queueSeen) return 0; g_lists_ = true; listsNow(d); queuesNow(); return !g_dead; }
static decltype(&D3D12CreateDevice) g_create; static std::atomic<bool> g_first{false};
extern "C" HRESULT WINAPI hook_create(IUnknown* a, D3D_FEATURE_LEVEL f, REFIID id, void** o) {
    // The same loop as with the tables: a program that swaps this import again after us and comes back here.
    static thread_local bool in; if (in) { static const auto d3d = (decltype(g_create))GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12CreateDevice"); return d3d ? d3d(a, f, id, o) : E_FAIL; }
    in = true; box_opening(1); HRESULT r = g_create(a, f, id, o); if (SUCCEEDED(r)) box_opening(0); in = false; box_life();
    if (SUCCEEDED(r) && o && *o) {   // every device: which one the game is drawn with shows later (rightCard)
        if (!g_first.exchange(true)) mp_opened();
        IUnknown* dev = (IUnknown*)real(*o); ComPtr<ID3D12Device10> d; if (FAILED(dev->QueryInterface(IID_PPV_ARGS(&d)))) { say("a device without ID3D12Device10: left alone"); return r; }
        if ((void*)d.Get() != (void*)dev) { say("a device whose newest interface is another object: left alone"); return r; }
        void** vt = *(void***)d.Get(); if (patch(vt, SD_CreateCommandList1 + 1, {{SD_CreateRenderTargetView, (void*)h_Rtv}, {SD_CreateDepthStencilView, (void*)h_Dsv}, {SD_CreateCommandQueue, (void*)h_Queue}, {SD_CreateGraphicsPipelineState, (void*)h_Pso}, {SD_CreatePipelineState, (void*)h_PsoStream}}, "device", K_DEVICE)) { g_deviceTable = vt; if (g_lists_) listsNow(vt); }
    }
    return r;
}
extern "C" void hook_start(void* create, int check, int noRestore) { g_create = (decltype(g_create))create; g_check = check != 0; g_noRestore = noRestore != 0; }
extern "C" void hook_dead() { g_dead = true; }
