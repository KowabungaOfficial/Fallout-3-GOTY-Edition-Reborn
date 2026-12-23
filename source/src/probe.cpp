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
void ProbeCommand(FILE* f, const std::string& c, std::istringstream& is) {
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
    else k = {{17, 8, 500}, {30, 3, 300}, {32, 3, 300}, {31, 2, 300}, {57, 3, 80}, {29, 2, 80}, {19, 3, 80}, {18, 6, 80}, {47, 2, 80}, {15, 1, 80}, {2, 1, 80}, {3, 1, 80}, {4, 1, 80}, {5, 1, 80}, {33, 1, 80}, {44, 1, 400}, {28, 2, 80}, {200, 1, 60}, {208, 1, 60}};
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
