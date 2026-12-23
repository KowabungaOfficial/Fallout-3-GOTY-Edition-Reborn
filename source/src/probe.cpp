// For tests only ([Debug] dbgRemote=1): counts and notes the calls of any of the game's functions, and plays at random.
#include "common.h"
#include <mmsystem.h>
#include <string>
#include <vector>
#include <sstream>
namespace {
struct P { uint32_t at; int kind; volatile LONG n; void* orig; char name[40]; };     // kind 0 count, 1 note the registers and arguments, 2.. argument (kind-1) is a text
P s_p[64]; int s_n = 0; uint8_t* s_stub = nullptr; FILE* s_log = nullptr; CRITICAL_SECTION s_cs; bool s_ready = false; volatile LONG s_lines = 0;
bool Text(uint32_t a, char* o, size_t n) { for (size_t i = 0; i + 1 < n; ++i) { if (!ReadMem(a + i, o + i, 1)) { o[i] = 0; return i > 0; } if (!o[i]) return i > 0; if ((uint8_t)o[i] < 32) { o[i] = 0; return i > 1; } } o[n - 1] = 0; return true; }
}
extern "C" __attribute__((used)) void* __cdecl ProbeIn(uint32_t i, uint32_t* r) {      // r: edi esi ebp esp ebx edx ecx eax, then the number, the return address, the arguments
    P& p = s_p[i]; InterlockedIncrement(&p.n);
    if (p.kind && s_log && s_lines < 20000) {
        InterlockedIncrement(&s_lines); const uint32_t* a = r + 9; char t[96] = "";
        EnterCriticalSection(&s_cs);
        if (s_log) {
            if (p.kind >= 2) { Text(a[p.kind - 1], t, sizeof t); fprintf(s_log, "%lu %s \"%s\" from %08X\n", timeGetTime(), p.name, t, a[0]); }
            else fprintf(s_log, "%lu %s ecx %08X (%08X %08X %08X %08X) from %08X\n", timeGetTime(), p.name, r[6], a[1], a[2], a[3], a[4], a[0]);
        }
        LeaveCriticalSection(&s_cs);
    }
    return p.orig;
}
__attribute__((naked)) static void ProbeStub() {      // comes in with the number on top of an untouched stack
    __asm__ volatile("pushfl\n\t pushal\n\t mov %esp, %eax\n\t push %eax\n\t push 40(%esp)\n\t call _ProbeIn2\n\t add $8, %esp\n\t mov %eax, 36(%esp)\n\t popal\n\t popfl\n\t ret");
}
extern "C" __attribute__((used)) void* __cdecl ProbeIn2(uint32_t i, uint32_t* r) {
    // floating point and SSE registers can hold arguments of a __thiscall made by the optimiser: they are kept
    uint8_t raw[528]; uint8_t* k = (uint8_t*)(((uintptr_t)raw + 15) & ~(uintptr_t)15); __asm__ volatile("fxsave %0" : "=m"(*(uint8_t(*)[512])k)); __asm__ volatile("fninit");
    uint32_t c[24]; memcpy(c, r, 32); memcpy(c + 8, r + 9, 4 * 12);      // (without the flags)
    void* o = ProbeIn(i, c);
    __asm__ volatile("fxrstor %0" : : "m"(*(uint8_t(*)[512])k)); return o;
}
// count <address> <name> [kind]; counts: how often each was called since the last time; notes <name>: start a list, notes: end it
// uaf 1 (or uaf 1c, only pieces of that size): the engine's small pieces of memory (MemoryPool::Free, 0x86D930) are kept back for a while after they are given back, with a copy
// of what was in them; one that has changed meanwhile was written to by somebody who had no right to it any more. uaf: what was found.
struct Kept { uint8_t* p; void* pool; uint32_t size, thread, ret[10]; uint8_t copy[96]; };
struct Bad { uint32_t size, at, was, now, thread, n, ret[10]; };
static Kept* s_kept = nullptr; enum { KEPT_MOST = 1 << 17 }; static uint32_t KEPT = KEPT_MOST; static uint32_t s_only = 0; static uint32_t s_keptN = 0; static CRITICAL_SECTION s_keptCs; static Bad s_bad[256]; static int s_badN = 0; static volatile LONG s_twice = 0;
static uint32_t* s_where = nullptr;                                        // 1 << 19 places: which are kept now
static void (__fastcall* o_PoolFree)(uint8_t*, void*, uint8_t*);
static bool CallBefore(uint32_t v) { if (v < 0x401010 || v > 0xd9a000) return false; const uint8_t* q = (const uint8_t*)(uintptr_t)v; return q[-5] == 0xe8 || (q[-2] == 0xff && (q[-1] & 0xf8) == 0xd0) || (q[-3] == 0xff && (q[-2] & 0xf8) == 0x50) || (q[-6] == 0xff && (q[-5] == 0x15 || (q[-5] & 0xf8) == 0x90)); }
static void Stack10(uint32_t* sp, uint32_t* r) { int k = 0; const uint32_t top = (uint32_t)__readfsdword(4); for (int i = 0; i < 220 && k < 10 && (uint32_t)(uintptr_t)(sp + i) + 4 < top; ++i) if (CallBefore(sp[i])) r[k++] = sp[i]; while (k < 10) r[k++] = 0; }
static void BadOne(const Kept& k, uint32_t at, uint32_t now) {
    const uint32_t was = *(const uint32_t*)(k.copy + at);
    for (int i = 0; i < s_badN; ++i) if (s_bad[i].size == k.size && s_bad[i].at == at && s_bad[i].ret[0] == k.ret[0] && s_bad[i].ret[1] == k.ret[1] && s_bad[i].ret[2] == k.ret[2]) { ++s_bad[i].n; return; }
    if (s_badN >= 256) return; Bad& b = s_bad[s_badN++]; b.size = k.size; b.at = at; b.was = was; b.now = now; b.thread = k.thread; b.n = 1; memcpy(b.ret, k.ret, sizeof b.ret);
}
static void __fastcall Hk_PoolFree(uint8_t* pool, void* e, uint8_t* p) {
    if (!p || (s_only && *(uint32_t*)(pool + 0x40) != s_only)) { o_PoolFree(pool, nullptr, p); return; }
    Kept n; n.p = p; n.pool = pool; n.size = *(uint32_t*)(pool + 0x40); n.thread = GetCurrentThreadId(); Stack10((uint32_t*)__builtin_frame_address(0) + 1, n.ret); memcpy(n.copy, p, std::min<uint32_t>(n.size, sizeof n.copy));
    EnterCriticalSection(&s_keptCs);
    uint32_t h = ((uint32_t)(uintptr_t)p >> 2) * 2654435761u >> 13; for (; s_where[h]; h = (h + 1) & 0x7ffff) if (s_where[h] != 1 && s_kept[s_where[h] - 2].p == p) { InterlockedIncrement(&s_twice); BadOne(n, 0, 0xffffffff); LeaveCriticalSection(&s_keptCs); return; }
    Kept& k = s_kept[s_keptN % KEPT]; uint8_t* out = nullptr; void* outPool = nullptr;
    if (s_keptN >= KEPT) { out = k.p; outPool = k.pool; for (uint32_t i = 0; i + 4 <= std::min<uint32_t>(k.size, sizeof k.copy); i += 4) if (*(uint32_t*)(out + i) != *(uint32_t*)(k.copy + i)) { BadOne(k, i, *(uint32_t*)(out + i)); }
        uint32_t g = ((uint32_t)(uintptr_t)out >> 2) * 2654435761u >> 13; for (; s_where[g]; g = (g + 1) & 0x7ffff) if (s_where[g] == s_keptN % KEPT + 2) { s_where[g] = 1; break; } }
    k = n; h = ((uint32_t)(uintptr_t)p >> 2) * 2654435761u >> 13; while (s_where[h] > 1) h = (h + 1) & 0x7ffff; s_where[h] = s_keptN % KEPT + 2; ++s_keptN;
    if (!(s_keptN & 0x3ffff)) { memset(s_where, 0, 4 << 19); for (uint32_t i = 0; i < std::min<uint32_t>(s_keptN, KEPT); ++i) { uint32_t g = ((uint32_t)(uintptr_t)s_kept[i].p >> 2) * 2654435761u >> 13; while (s_where[g]) g = (g + 1) & 0x7ffff; s_where[g] = i + 2; } }      // the marks of what has gone
    LeaveCriticalSection(&s_keptCs);
    if (out) o_PoolFree((uint8_t*)outPool, nullptr, out);
}
// the queues between the thread that finds paths and the people who asked: is one used after it was given back?
static void LookKept(uint8_t* p, int which, void* frame) {
    if (!s_kept) return; EnterCriticalSection(&s_keptCs);
    for (uint32_t h = ((uint32_t)(uintptr_t)p >> 2) * 2654435761u >> 13; s_where[h]; h = (h + 1) & 0x7ffff) if (s_where[h] != 1 && s_kept[s_where[h] - 2].p == p) {
        Kept k = s_kept[s_where[h] - 2]; uint32_t r[10]; Stack10((uint32_t*)frame + 1, r); static int n = 0; if (++n < 40) { std::string t; char b[16]; for (uint32_t x : r) { snprintf(b, sizeof b, " %06X", x); t += b; } t += "; given back by"; for (uint32_t x : k.ret) { snprintf(b, sizeof b, " %06X", x); t += b; } Log("Queue used after its end (%d, thread %lu, given back in %u):%s", which, GetCurrentThreadId(), k.thread, t.c_str()); }
        break; }
    LeaveCriticalSection(&s_keptCs);
}
static uint8_t (__fastcall* o_Queue[4])(uint8_t*, void*, void*);
template <int N> static uint8_t __fastcall Hk_Queue(uint8_t* p, void* e, void* m) { LookKept(p, N, __builtin_frame_address(0)); return o_Queue[N](p, e, m); }
static void Uaf(FILE* f, uint32_t on) {
    if (on) { s_only = on == 1 ? 0 : on; if (!s_kept) KEPT = s_only ? 12000 : KEPT_MOST; if (!s_kept) { InitializeCriticalSection(&s_keptCs); s_kept = (Kept*)VirtualAlloc(nullptr, sizeof(Kept) * KEPT_MOST, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); s_where = (uint32_t*)VirtualAlloc(nullptr, 4 << 19, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); fprintf(f, GameCodeHook((void*)0x86d930, (void*)&Hk_PoolFree, (void**)&o_PoolFree, "memory given back") ? "ok\n" : "failed\n"); GameCodeHook((void*)0x725060, (void*)&Hk_Queue<0>, (void**)&o_Queue[0], "queue"); GameCodeHook((void*)0x6e8590, (void*)&Hk_Queue<1>, (void**)&o_Queue[1], "queue"); GameCodeHook((void*)0x73a590, (void*)&Hk_Queue<2>, (void**)&o_Queue[2], "queue"); GameCodeHook((void*)0x73a5d0, (void*)&Hk_Queue<3>, (void**)&o_Queue[3], "queue"); } return; }
    if (!s_kept) return; EnterCriticalSection(&s_keptCs);
    for (uint32_t j = 0; j < std::min<uint32_t>(s_keptN, KEPT); ++j) { Kept& k = s_kept[j]; for (uint32_t i = 0; i + 4 <= std::min<uint32_t>(k.size, sizeof k.copy); i += 4) if (*(uint32_t*)(k.p + i) != *(uint32_t*)(k.copy + i)) { BadOne(k, i, *(uint32_t*)(k.p + i)); *(uint32_t*)(k.copy + i) = *(uint32_t*)(k.p + i); } }
    fprintf(f, "%u pieces given back, %ld twice, %d kinds changed afterwards:\n", s_keptN, s_twice, s_badN);
    for (int i = 0; i < s_badN; ++i) { const Bad& b = s_bad[i]; fprintf(f, "  %u times: size %x at +%x: %08X -> %08X, given back in thread %u by", b.n, b.size, b.at, b.was, b.now, b.thread); for (uint32_t r : b.ret) fprintf(f, " %06X", r); fprintf(f, "\n"); }
    LeaveCriticalSection(&s_keptCs);
}
void ProbeCommand(FILE* f, const std::string& c, std::istringstream& is) {
    if (c == "uaf") { uint32_t on = 0; is >> std::hex >> on >> std::dec; Uaf(f, on); return; }
    if (!s_ready) { InitializeCriticalSection(&s_cs); s_ready = true; }
    if (c == "count") {
        std::string a, n; int kind = 0; is >> a >> n >> kind; const uint32_t at = strtoul(a.c_str(), nullptr, 16);
        for (int i = 0; i < s_n; ++i) if (s_p[i].at == at) { s_p[i].kind = kind; s_p[i].n = 0; fprintf(f, "already there\n"); return; }
        if (s_n >= 64) return;
        if (!s_stub) s_stub = (uint8_t*)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        P& p = s_p[s_n]; p.at = at; p.kind = kind; snprintf(p.name, sizeof p.name, "%s", n.c_str());
        uint8_t* q = s_stub + s_n * 16; q[0] = 0x68; *(uint32_t*)(q + 1) = s_n; q[5] = 0xe9; *(int32_t*)(q + 6) = (int32_t)((uint8_t*)&ProbeStub - (q + 10));
        ++s_n; const bool ok = GameCodeHook((void*)(uintptr_t)at, q, &p.orig, "probe"); if (!ok) --s_n; fprintf(f, ok ? "ok\n" : "failed\n");
    } else if (c == "counts") { for (int i = 0; i < s_n; ++i) fprintf(f, "  %s %ld\n", s_p[i].name, InterlockedExchange(&s_p[i].n, 0)); }
    else if (c == "notes") { std::string n; is >> n; EnterCriticalSection(&s_cs); if (s_log) fclose(s_log); s_log = nullptr; s_lines = 0; if (!n.empty()) s_log = _wfopen((g_modDir + std::wstring(n.begin(), n.end()) + L".txt").c_str(), L"wb"); LeaveCriticalSection(&s_cs); }
}
// fuzz <seconds> <seed> <pip|world|menu>: plays at random. Never Esc (the pause menu could save or quit), never quick save or load.
extern void RemoteKeySet(int dik, bool on); extern void RemoteMouseAdd(int x, int y, int z); extern void RemoteButton(int b);
void Fuzz(FILE* f, int sec, uint32_t seed, const std::string& kind) {
    struct K { int dik, w, ms; }; std::vector<K> k;
    if (kind == "pip") k = {{200, 6, 60}, {208, 8, 60}, {203, 4, 60}, {205, 4, 60}, {28, 5, 70}, {18, 5, 70}, {19, 3, 70}, {15, 1, 300}, {30, 2, 60}, {45, 2, 60}, {59, 1, 80}, {60, 2, 80}, {61, 1, 80}, {57, 1, 80}};
    else if (kind == "menu") k = {{200, 5, 60}, {208, 6, 60}, {203, 3, 60}, {205, 3, 60}, {28, 5, 70}, {18, 5, 70}, {30, 3, 60}, {45, 3, 60}, {15, 1, 80}};
    else k = {{17, 8, 500}, {56, 4, 400}, {68, 1, 80}, {45, 2, 80}, {30, 3, 300}, {32, 3, 300}, {31, 2, 300}, {57, 3, 80}, {29, 2, 80}, {19, 3, 80}, {18, 6, 80}, {47, 2, 80}, {15, 1, 80}, {2, 1, 80}, {3, 1, 80}, {4, 1, 80}, {5, 1, 80}, {33, 1, 80}, {44, 1, 400}, {28, 2, 80}, {200, 1, 60}, {208, 1, 60}};
    int all = 0; for (auto& e : k) all += e.w; uint32_t r = seed ? seed : 1; auto rnd = [&](int n) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (int)(r % (uint32_t)n); };
    const DWORD t0 = timeGetTime(); int n = 0;
    while (timeGetTime() - t0 < (DWORD)sec * 1000) {
        ++n; const int what = rnd(10);
        if (what < 6) { int p = rnd(all), i = 0; while (p >= k[i].w) p -= k[i++].w; RemoteKeySet(k[i].dik, true); Sleep(k[i].ms + rnd(40)); RemoteKeySet(k[i].dik, false); }
        else if (what < 8) { const int m = kind == "world" ? 200 : 500; RemoteMouseAdd(rnd(m * 2) - m, rnd(m) - m / 2, 0); }
        else if (what < 9) { RemoteButton(1); Sleep(40 + rnd(kind == "world" ? 500 : 60)); RemoteButton(0); }
        else RemoteMouseAdd(0, 0, rnd(2) ? 120 * (1 + rnd(4)) : -120 * (1 + rnd(4)));
        Sleep(15 + rnd(60));
    }
    fprintf(f, "%d things done, seed %u\n", n, seed);
}
