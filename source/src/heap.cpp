// For tests only ([Debug] dbgRemote=1): heap: walks through all blocks of the engine's heaps (0x1090A78: the common one at +0x100, those for one
// purpose from +0xC on) once a frame, and more often when asked. A block has 8 bytes before it: the block before, and its size with the
// flag "free" (0x40000000). When a header does not fit the block before it, somebody wrote past the end of that one, or to one that was
// given back: who had both and who gave them back goes to the log, once.
#include "common.h"
#include <string>
namespace {
struct Note { uint32_t p, size, a[7], f[7], tidA, tidF; bool gone; };
enum { ROOM = 1 << 21, SHIFT = 11 }; Note* s_note = nullptr; CRITICAL_SECTION s_cs; bool s_on = false, s_broken = false; int s_each = 0; volatile LONG s_calls = 0; LONG s_walks = 0, s_blocks = 0; double s_ms = 0;
bool CallBefore(uint32_t v) { if (v < 0x401010 || v > 0xd9a000) return false; const uint8_t* q = (const uint8_t*)(uintptr_t)v; return q[-5] == 0xe8 || (q[-2] == 0xff && (q[-1] & 0xf8) == 0xd0) || (q[-3] == 0xff && (q[-2] & 0xf8) == 0x50) || (q[-6] == 0xff && (q[-5] == 0x15 || (q[-5] & 0xf8) == 0x90)); }
void Way(const uint32_t* sp, uint32_t* r, int most) { int k = 0; const uint32_t top = (uint32_t)__readfsdword(4); for (int i = 0; i < 300 && k < most && (uint32_t)(uintptr_t)(sp + i) + 4 < top; ++i) if (CallBefore(sp[i])) r[k++] = sp[i]; while (k < most) r[k++] = 0; }
std::string Text(const uint32_t* r, int n) { std::string t; char b[16]; for (int i = 0; i < n && r[i]; ++i) { snprintf(b, sizeof b, " %06X", r[i]); t += b; } return t; }
Note* Of(uint32_t p, bool make) { uint32_t h = (p >> 3) * 2654435761u >> SHIFT; for (int i = 0; i < 64; ++i, h = (h + 1) & (ROOM - 1)) { if (s_note[h].p == p) return &s_note[h]; if (!s_note[h].p) return make ? &s_note[h] : nullptr; } return make ? &s_note[(p >> 3) * 2654435761u >> SHIFT] : nullptr; }
bool Read(uint32_t p, uint32_t* v, int n) { SIZE_T got; return ReadProcessMemory(GetCurrentProcess(), (const void*)(uintptr_t)p, v, n * 4, &got) && got == (SIZE_T)n * 4; }
void Tell(uint32_t p, const char* what) {
    EnterCriticalSection(&s_cs); Note* n = Of(p, false); if (n) Log("HEAP:   %s %08X: %u bytes, taken in %u by%s%s%u by%s", what, p, n->size, n->tidA, Text(n->a, 7).c_str(), n->gone ? "; given back in " : "; not given back ", n->tidF, Text(n->f, 7).c_str()); else Log("HEAP:   %s %08X: not known", what, p); LeaveCriticalSection(&s_cs);
    uint32_t v[16]; if (Read(p - 8, v, 16)) { std::string t; char b[12]; for (uint32_t x : v) { snprintf(b, sizeof b, " %08X", x); t += b; } Log("HEAP:     from its header on:%s", t.c_str()); }
}
void Walk(const char* when) {
    if (s_broken) return; LARGE_INTEGER a, b, f; QueryPerformanceCounter(&a); const uint8_t* m = (const uint8_t*)0x1090a78; const uint32_t common = *(const uint32_t*)(m + 0x100); const uint32_t table = *(const uint32_t*)(uintptr_t)common; int blocks = 0;
    for (int h = -1; h < 60 && !s_broken; ++h) {
        const uint32_t heap = h < 0 ? common : *(const uint32_t*)(m + 0xc + h * 4); if (!heap || (h >= 0 && heap == common)) continue; uint32_t t; if (!Read(heap, &t, 1) || t != table) continue;
        CRITICAL_SECTION* c = (CRITICAL_SECTION*)(uintptr_t)(heap + 0x20d8); EnterCriticalSection(c);
        const uint32_t first = *(const uint32_t*)(uintptr_t)(heap + 0x38), last = *(const uint32_t*)(uintptr_t)(heap + 0x3c); uint32_t prev = 0, prev2 = 0;
        for (uint32_t p = first; p; ) {
            uint32_t v[2]; const bool ok = p >= first && p <= last && Read(p, v, 2) && v[0] == prev;
            if (!ok) {
                s_broken = true; uint32_t w[8]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 8); Log("HEAP: damaged (%s, thread %lu, heap %d at %08X, %d blocks good):%s", when, GetCurrentThreadId(), h, heap, blocks, Text(w, 8).c_str());
                Tell(p + 8, "the block"); if (prev) Tell(prev + 8, "the one before"); if (prev2) Tell(prev2 + 8, "the one before that");
                uint32_t z[24]; if (Read(p - 48, z, 24)) { std::string s; char x[12]; for (uint32_t q : z) { snprintf(x, sizeof x, " %08X", q); s += x; } Log("HEAP:   48 bytes before the block's header, and 48 from it on:%s", s.c_str()); }
                break;
            }
            ++blocks; if (p == last) break; prev2 = prev; prev = p; p += 8 + (v[1] & 0xfffffff);
        }
        LeaveCriticalSection(c);
    }
    QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); ++s_walks; s_blocks = blocks; s_ms += (b.QuadPart - a.QuadPart) * 1000. / f.QuadPart;
}
void* (__fastcall* o_New)(void*, void*, uint32_t); void (__fastcall* o_Free)(void*, void*, uint32_t);
void* __fastcall Hk_New(void* m, void* e, uint32_t size) {
    if (s_each && InterlockedIncrement(&s_calls) % s_each == 0) Walk("between");
    void* p = o_New(m, e, size); if (p && size >= 0x24) { EnterCriticalSection(&s_cs); Note* n = Of((uint32_t)(uintptr_t)p, true); n->p = (uint32_t)(uintptr_t)p; n->size = size; n->tidA = GetCurrentThreadId(); n->tidF = 0; n->gone = false; n->f[0] = 0; Way((uint32_t*)__builtin_frame_address(0) + 1, n->a, 7); LeaveCriticalSection(&s_cs); }
    return p;
}
void __fastcall Hk_Free(void* m, void* e, uint32_t p) {
    if (p) { EnterCriticalSection(&s_cs); if (Note* n = Of(p, false)) { n->gone = true; n->tidF = GetCurrentThreadId(); Way((uint32_t*)__builtin_frame_address(0) + 1, n->f, 7); } LeaveCriticalSection(&s_cs); }
    o_Free(m, e, p);
}
}
void HeapTick() { if (s_on) Walk("a frame"); }
void HeapWalk(const char* when) { if (s_on) Walk(when); }
// after a crash: whose memory the registers and the stack point to
extern void (*g_crashMore)(const CONTEXT*);
static void Crashed(const CONTEXT* c) {
    s_broken = true; uint32_t told[24]; int n = 0; auto tell = [&](uint32_t v, const char* what) { if (n >= 24 || v < 0x10000) return; for (int i = 0; i < n; ++i) if (told[i] == v) return; if (Of(v, false)) { told[n++] = v; Tell(v, what); } };
    tell(c->Ecx, "ecx"); tell(c->Esi, "esi"); tell(c->Edi, "edi"); tell(c->Eax, "eax"); tell(c->Ebx, "ebx"); tell(c->Edx, "edx"); tell(c->Ebp, "ebp");
    uint32_t v[120]; if (Read(c->Esp, v, 120)) for (int i = 0; i < 120; ++i) { char b[16]; snprintf(b, sizeof b, "esp+%X", i * 4); tell(v[i], b); }
}
void HeapCommand(FILE* f, int each) {
    if (!s_note) { InitializeCriticalSection(&s_cs); s_note = (Note*)VirtualAlloc(nullptr, ROOM * sizeof(Note), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!s_note) { fprintf(f, "no room\n"); return; }
        const bool ok = GameCodeHook((void*)0x86b930, (void*)&Hk_New, (void**)&o_New, "heap") & GameCodeHook((void*)0x86ba60, (void*)&Hk_Free, (void**)&o_Free, "heap"); s_on = true; g_crashMore = Crashed; fprintf(f, ok ? "ok\n" : "failed\n"); }
    if (each >= 0) s_each = each;
    fprintf(f, "%ld walks, %ld blocks, %.2f ms each, %s\n", s_walks, s_blocks, s_walks ? s_ms / s_walks : 0, s_broken ? "damaged" : "good");
}
// plwatch: whether the player's process (+0x60) is exchanged or thrown away, and by whom
static void (__fastcall* o_ProcEnd)(uint8_t*); static uint32_t s_proc = 0, s_procTable = 0; static bool s_watch = false;
static void Proc(const char* what, const void* frame) {
    const uint8_t* pl = *(uint8_t* const*)0x107a104; if (!pl) return; const uint32_t p = *(const uint32_t*)(pl + 0x60), t = p ? *(const uint32_t*)(uintptr_t)p : 0;
    if (p == s_proc && t == s_procTable) return; uint32_t w[10] = {}; if (frame) Way((const uint32_t*)frame + 1, w, 10);
    const float* at = (const float*)(pl + 0x2c); const uint32_t* cell = *(const uint32_t* const*)(pl + 0x3c); Log("PLAYER: process %08X (%06X) -> %08X (%06X), %s, at %.0f %.0f %.0f, cell %08X:%s", s_proc, s_procTable, p, t, what, at[0], at[1], at[2], cell ? cell[3] : 0, Text(w, 10).c_str()); s_proc = p; s_procTable = t;
}
static void __fastcall Hk_ProcEnd(uint8_t* p) { if ((uint32_t)(uintptr_t)p == s_proc) { uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12); Log("PLAYER: his process %08X is thrown away, thread %lu:%s", s_proc, GetCurrentThreadId(), Text(w, 12).c_str()); } o_ProcEnd(p); }
void PlayerTick() { if (s_watch) Proc("in a frame", nullptr); }
void PlayerWatch(FILE* f) { if (!s_watch) { fprintf(f, GameCodeHook((void*)0x743580, (void*)&Hk_ProcEnd, (void**)&o_ProcEnd, "plwatch") ? "ok\n" : "failed\n"); s_watch = true; } }
