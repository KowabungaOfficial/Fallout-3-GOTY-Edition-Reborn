// For tests only ([Debug] dbgRemote=1): who uses memory that has been given back?
#include "common.h"
#include <vector>
extern void (*g_crashMore)(const CONTEXT*);
// ring <blocks> [MB]: from now on what the engine gives back (0x86BA60) is filled with DD and kept for a while; ring 0: no more; ring: how it stands. Whoever
// writes into it afterwards is found when it is given back at last, with the place that gave it back; whoever reads a pointer from it stumbles at once.
namespace {
// the engine is built without frame pointers: whatever on the stack points behind a call is taken for a way back
bool CallBefore(uint32_t v) { if (v < 0x401010 || v > 0xd9a000) return false; const uint8_t* q = (const uint8_t*)(uintptr_t)v; return q[-5] == 0xe8 || (q[-2] == 0xff && (q[-1] & 0xf8) == 0xd0) || (q[-3] == 0xff && (q[-2] & 0xf8) == 0x50) || (q[-6] == 0xff && (q[-5] == 0x15 || (q[-5] & 0xf8) == 0x90)); }
void Way(const uint32_t* sp, uint32_t* r, int most) { int k = 0; const uint32_t top = (uint32_t)__readfsdword(4); for (int i = 0; i < 300 && k < most && (uint32_t)(uintptr_t)(sp + i) + 4 < top; ++i) if (CallBefore(sp[i])) r[k++] = sp[i]; while (k < most) r[k++] = 0; }
struct Kept { uint8_t* p; uint32_t size, was; void* from[10]; };
std::vector<Kept> s_ring; size_t s_first = 0, s_count = 0, s_bytes = 0, s_most = 0, s_room = 0; CRITICAL_SECTION s_ringCs; bool s_ringOn = false; volatile LONG s_freed = 0, s_spoiled = 0, s_twice = 0;
void (__fastcall* o_Release)(void*, void*, void*);
void Spoiled(const Kept& k, uint32_t at) {
    if (InterlockedIncrement(&s_spoiled) > 60) return; char l[600]; int n = snprintf(l, sizeof l, "Written after it was given back: %u bytes at %p, from byte %u:", k.size, (void*)k.p, at);
    for (uint32_t i = at & ~3u; i < k.size && i < (at & ~3u) + 32; i += 4) n += snprintf(l + n, sizeof l - n, " %08X", *(const uint32_t*)(k.p + i));
    n += snprintf(l + n, sizeof l - n, "; given back by"); for (void* a : k.from) if (a) n += snprintf(l + n, sizeof l - n, " %06X", (unsigned)(uintptr_t)a); Log("%s", l);
}
void WhoseMemory(const CONTEXT* c) {     // the words on the stack that point into something given back: what it was and who gave it back
    uint32_t seen[24]; int n = 0; if (!TryEnterCriticalSection(&s_ringCs)) return;
    for (int i = -7; i < 700 && n < 24; ++i) {
        uint32_t v = 0; if (i < 0) { const uint32_t g[] = {c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp}; v = g[i + 7]; } else if (!ReadMem(c->Esp + 4 * i, &v, 4)) break; if (v < 0x10000) continue; bool known = false; for (int k = 0; k < n; ++k) known |= seen[k] == v; if (known) continue;
        for (size_t j = 0; j < s_count; ++j) { const Kept& k = s_ring[(s_first + j) % s_ring.size()]; if (v < (uint32_t)(uintptr_t)k.p || v >= (uint32_t)(uintptr_t)k.p + k.size) continue;
            char l[400]; int m = snprintf(l, sizeof l, "    word %d: %08X, byte %u of %u given back (it began with %08X) by", i, v, v - (uint32_t)(uintptr_t)k.p, k.size, k.was); for (void* a : k.from) if (a) m += snprintf(l + m, sizeof l - m, " %06X", (unsigned)(uintptr_t)a); Log("%s", l); seen[n++] = v; break; }
    } LeaveCriticalSection(&s_ringCs);
}
void GiveBack(const Kept& k) {
    const uint32_t m = k.size < 65536 ? k.size : 65536; uint32_t i = 0; for (; i + 4 <= m && *(const uint32_t*)(k.p + i) == 0xdddddddd; i += 4) {} for (; i < m && k.p[i] == 0xdd; ++i) {}
    if (i < m) Spoiled(k, i); o_Release((void*)0x1090a78, nullptr, k.p);
}
void __fastcall Hk_Release(void* mm, void* e, void* p) {
    if (!s_ringOn || !p) { o_Release(mm, e, p); return; } const uint32_t size = ((uint32_t (__fastcall*)(void*, void*, const void*))0x86b8c0)(mm, nullptr, p); if (!size || size > 0x200000) { o_Release(mm, e, p); return; }
    if (size < 4 ? *(uint8_t*)p == 0xdd : *(uint32_t*)p == 0xdddddddd) {      // perhaps it is given back a second time
        EnterCriticalSection(&s_ringCs); const Kept* was = nullptr; for (size_t j = 0; j < s_count && !was; ++j) if (s_ring[(s_first + j) % s_ring.size()].p == p) was = &s_ring[(s_first + j) % s_ring.size()]; Kept one = was ? *was : Kept(); LeaveCriticalSection(&s_ringCs);
        if (was) { if (InterlockedIncrement(&s_twice) < 60) { void* now[14] = {}; Way((uint32_t*)__builtin_frame_address(0) + 1, (uint32_t*)now, 14); char l[700]; int n = snprintf(l, sizeof l, "Given back twice: %p, %u bytes, it began with %08X; first by", p, size, one.was); for (void* a : one.from) if (a) n += snprintf(l + n, sizeof l - n, " %06X", (unsigned)(uintptr_t)a); n += snprintf(l + n, sizeof l - n, "; now by"); for (void* a : now) if (a) n += snprintf(l + n, sizeof l - n, " %06X", (unsigned)(uintptr_t)a); Log("%s", l); } return; }
    }
    Kept k = {(uint8_t*)p, size, size >= 4 ? *(uint32_t*)p : 0, {}}; Way((uint32_t*)__builtin_frame_address(0) + 1, (uint32_t*)k.from, 10); memset(p, 0xdd, size); InterlockedIncrement(&s_freed);
    for (;;) { Kept old; EnterCriticalSection(&s_ringCs); const bool full = s_count == s_ring.size() || (s_count && s_bytes + size > s_room); if (full) { old = s_ring[s_first]; s_first = (s_first + 1) % s_ring.size(); --s_count; s_bytes -= old.size; } else { s_ring[(s_first + s_count++) % s_ring.size()] = k; s_bytes += size; if (s_bytes > s_most) s_most = s_bytes; } LeaveCriticalSection(&s_ringCs); if (!full) break; GiveBack(old); }
}
}
void UafCommand(FILE* f, int n, int mb) {
    static bool hooked = false;
    if (n > 0) { if (!hooked) { hooked = true; InitializeCriticalSection(&s_ringCs); s_ring.resize((size_t)n); g_crashMore = &WhoseMemory; s_room = (size_t)mb << 20; GameCodeHook((void*)0x86ba60, (void*)&Hk_Release, (void**)&o_Release, "what is given back (test)"); } s_ringOn = true; }
    if (n == 0) { s_ringOn = false; while (s_count) { Kept k = s_ring[s_first]; s_first = (s_first + 1) % s_ring.size(); --s_count; s_bytes -= k.size; GiveBack(k); } }
    fprintf(f, "given back %ld, kept %u of %u MB at most %u, written into %ld, given back twice %ld\n", s_freed, (unsigned)s_count, (unsigned)(s_room >> 20), (unsigned)(s_most >> 20), s_spoiled, s_twice);
}
