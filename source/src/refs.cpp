// For tests only ([Debug] dbgRemote=1): refs [delay]: watches the engine's counting of owners (it all goes through the two imports
// InterlockedIncrement and InterlockedDecrement). For every piece of memory from the engine's pools it is known who took it, who gave it
// back and who counted it down to nothing; a count that is changed after the piece was given back, or raised again by another thread while
// the last owner is throwing it away, is reported at once with everybody's way there. With a delay the threads dawdle at random just before
// they count up and just after they counted down, where two of them can get into each other's way, so what happens once in thousands of
// loads happens often. Also here: which threads work on the list of the menus' fades (0x11796A8), and whether two do so at once.
#include "common.h"
#include <intrin.h>
#include <string>
extern void (*g_fadeProbe)(int kind, bool in, const uint32_t* sp);      // sync.cpp
namespace {
struct Last { uint32_t a[5], f[7], z[6], tidA, tidF, tidZ; DWORD at; uint32_t state; };      // state: 1 given back, 2 in use, 3 counted down to nothing
Last* s_last[256] = {}; uint32_t s_n[256] = {}, s_base[256] = {}; uint8_t* s_page = nullptr; int s_delay = 0; volatile LONG s_up = 0, s_down = 0, s_free = 0, s_dying = 0, s_twice = 0, s_waits = 0;
struct Seen { uint32_t w[3]; int kind, n; }; Seen s_seen[600]; volatile LONG s_seenN = 0; CRITICAL_SECTION s_cs;
bool CallBefore(uint32_t v) { if (v < 0x401010 || v > 0xd9a000) return false; const uint8_t* q = (const uint8_t*)(uintptr_t)v; return q[-5] == 0xe8 || (q[-2] == 0xff && (q[-1] & 0xf8) == 0xd0) || (q[-3] == 0xff && (q[-2] & 0xf8) == 0x50) || (q[-6] == 0xff && (q[-5] == 0x15 || (q[-5] & 0xf8) == 0x90)); }
void Way(const uint32_t* sp, uint32_t* r, int most) { int k = 0; const uint32_t top = (uint32_t)__readfsdword(4); for (int i = 0; i < 300 && k < most && (uint32_t)(uintptr_t)(sp + i) + 4 < top; ++i) if (CallBefore(sp[i])) r[k++] = sp[i]; while (k < most) r[k++] = 0; }
std::string Text(const uint32_t* r, int n) { std::string t; char b[16]; for (int i = 0; i < n && r[i]; ++i) { snprintf(b, sizeof b, " %06X", r[i]); t += b; } return t; }
Last* Of(uint32_t p, uint32_t* at, uint32_t* size) {
    const uint32_t k = s_page[p >> 12]; if (!k) return nullptr; *size = k * 4; const uint32_t off = p - s_base[k], in = off & 0xfff, j = in / *size; if (j >= 0x1000 / *size) return nullptr;
    *at = in - j * *size; const uint32_t i = (off >> 12) * (0x1000 / *size) + j; return i < s_n[k] ? &s_last[k][i] : nullptr;
}
int First(const uint32_t* w, int kind) {        // how often this way was seen
    EnterCriticalSection(&s_cs); int n = 99; for (int i = 0; i < s_seenN; ++i) if (s_seen[i].kind == kind && s_seen[i].w[0] == w[0] && s_seen[i].w[1] == w[1] && s_seen[i].w[2] == w[2]) { n = ++s_seen[i].n; break; }
    if (n == 99 && s_seenN < 600) { s_seen[s_seenN] = {{w[0], w[1], w[2]}, kind, 1}; ++s_seenN; n = 1; } LeaveCriticalSection(&s_cs); return n;
}
void Report(const char* what, int kind, uint32_t p, uint32_t at, uint32_t size, const Last& l, LONG now, const uint32_t* w) {
    if (First(w, kind) > 3) return;
    Log("REFS: %s: %08X +%X of %u bytes, now %ld, thread %lu:%s", what, p - at, at, size, now, GetCurrentThreadId(), Text(w, 12).c_str());
    Log("    taken in %u by%s; counted down to nothing in %u by%s; given back in %u, %lu ms ago, by%s", l.tidA, Text(l.a, 5).c_str(), l.tidZ, Text(l.z, 6).c_str(), l.tidF, GetTickCount() - l.at, Text(l.f, 7).c_str());
}
inline void Dawdle() {
    if (!s_delay) return; const uint64_t c = __rdtsc(); const uint32_t t = (uint32_t)(c ^ (c >> 7) ^ __readfsdword(0x24)) * 2654435761u; if (t >> 22) return;
    InterlockedIncrement(&s_waits); if (!((t >> 14) & 0xff)) { Sleep(1); return; } const uint64_t end = c + (uint64_t)s_delay * 3000; while (__rdtsc() < end) _mm_pause();
}
LONG WINAPI Hk_Inc(LONG volatile* v) {
    Dawdle(); uint32_t at, size; Last* l = Of((uint32_t)(uintptr_t)v, &at, &size); Last c; const uint32_t st = l ? l->state : 0; if (st == 1 || st == 3) c = *l;
    const LONG r = InterlockedIncrement(v); InterlockedIncrement(&s_up);
    if (st == 1) { InterlockedIncrement(&s_free); uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12); Report("counted up after it was given back", 1, (uint32_t)(uintptr_t)v, at, size, c, r, w); }
    else if (st == 3 && at == 4) { if (c.tidZ != GetCurrentThreadId()) { InterlockedIncrement(&s_dying); uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12); Report("counted up while another throws it away", 2, (uint32_t)(uintptr_t)v, at, size, c, r, w); } else l->state = 2; }
    return r;
}
LONG WINAPI Hk_Dec(LONG volatile* v) {
    uint32_t at, size; Last* l = Of((uint32_t)(uintptr_t)v, &at, &size); const uint32_t st = l ? l->state : 0; Last c; if (st == 1) c = *l;
    const LONG r = InterlockedDecrement(v); InterlockedIncrement(&s_down);
    if (st == 1) { InterlockedIncrement(&s_free); uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12); Report("counted down after it was given back", 3, (uint32_t)(uintptr_t)v, at, size, c, r, w); }
    else if (st >= 2 && at == 4 && r < 0) { uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12); Report("counted down below nothing", 4, (uint32_t)(uintptr_t)v, at, size, *l, r, w); }
    else if (st == 2 && at == 4 && r == 0) { Way((uint32_t*)__builtin_frame_address(0) + 1, l->z, 6); l->tidZ = GetCurrentThreadId(); l->state = 3; }
    Dawdle(); return r;
}
void* (__fastcall* o_Take)(uint8_t*); void (__fastcall* o_Give)(uint8_t*, void*, uint8_t*);
void* __fastcall Hk_Take(uint8_t* pool) {
    uint8_t* p = (uint8_t*)o_Take(pool); uint32_t at, size; if (Last* l = p ? Of((uint32_t)(uintptr_t)p, &at, &size) : nullptr) { l->tidA = GetCurrentThreadId(); Way((uint32_t*)__builtin_frame_address(0) + 1, l->a, 5); l->tidZ = 0; l->z[0] = 0; l->state = 2; }
    return p;
}
void __fastcall Hk_Give(uint8_t* pool, void* e, uint8_t* p) {
    uint32_t at, size; if (Last* l = p ? Of((uint32_t)(uintptr_t)p, &at, &size) : nullptr) {
        uint32_t w[12]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 12);
        if (l->state == 1) { InterlockedIncrement(&s_twice); Report("given back twice", 5, (uint32_t)(uintptr_t)p, at, size, *l, 0, w); return; }
        memcpy(l->f, w, sizeof l->f); l->tidF = GetCurrentThreadId(); l->at = GetTickCount(); l->state = 1;
    }
    o_Give(pool, e, p);
}
// the fades
DWORD s_main = 0; volatile LONG s_in[3] = {}, s_who[3] = {}, s_met = 0, s_calls[3] = {}, s_other[3] = {};       // 0 going through them all, 1 a new one, 2 taking away
const char* const kName[3] = {"through all fades", "a new fade", "a fade taken away"};
void In(int k, const uint32_t* sp) {
    const DWORD t = GetCurrentThreadId(); InterlockedIncrement(&s_calls[k]); uint32_t w[12]; bool way = false;
    if (t != s_main) { InterlockedIncrement(&s_other[k]); Way(sp, w, 12); way = true; if (First(w, 10 + k) <= 2) Log("FADES: %s, in thread %lu:%s", kName[k], t, Text(w, 12).c_str()); }
    for (int j = 0; j < 3; ++j) if (s_in[j] > 0 && (DWORD)s_who[j] != t) { InterlockedIncrement(&s_met); if (!way) Way(sp, w, 12); way = true; if (First(w, 20 + k * 3 + j) <= 3) Log("FADES: %s in thread %lu while thread %ld is at: %s;%s", kName[k], t, s_who[j], kName[j], Text(w, 12).c_str()); }
    if (InterlockedIncrement(&s_in[k]) == 1) s_who[k] = t;
}
void Out(int k) { InterlockedDecrement(&s_in[k]); }
void Probe(int k, bool in, const uint32_t* sp) { if (in) In(k, sp); else if (s_in[k] > 0) Out(k); }
}
void RefsCommand(FILE* f, int delay) {
    if (!s_page) {
        InitializeCriticalSection(&s_cs); s_main = GetWindowThreadProcessId(g_hwnd, nullptr); uint8_t* page = (uint8_t*)VirtualAlloc(nullptr, 1 << 20, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); int pools = 0; size_t room = 0;
        for (uint32_t size = 0xc; size <= 0x200; size += 4) {
            const uint32_t* p = *(const uint32_t**)(uintptr_t)(0x1090fe0 + size); if (!p || p[16] != size) continue; const uint32_t k = size / 4, base = p[1], pages = p[20] >> 12;
            s_n[k] = pages * (0x1000 / size); s_base[k] = base; s_last[k] = (Last*)VirtualAlloc(nullptr, s_n[k] * sizeof(Last), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!s_last[k]) { s_n[k] = 0; continue; } room += s_n[k] * sizeof(Last);
            for (uint32_t i = 0; i < pages; ++i) page[(base >> 12) + i] = (uint8_t)k; ++pools; fprintf(f, " %X:%uK", size, p[20] >> 10);
        }
        s_page = page;
        bool ok = GameCodeHook((void*)0x86d7d0, (void*)&Hk_Take, (void**)&o_Take, "refs") & GameCodeHook((void*)0x86d930, (void*)&Hk_Give, (void**)&o_Give, "refs");
        g_fadeProbe = Probe;
        const void* up = (const void*)&Hk_Inc; const void* down = (const void*)&Hk_Dec; WriteMem((void*)0xd9b068, &up, 4); WriteMem((void*)0xd9b064, &down, 4);
        fprintf(f, "\n%s: %d pools, %u KB for the notes\n", ok ? "ok" : "failed", pools, (unsigned)(room >> 10));
    }
    if (delay >= 0) s_delay = delay;
    fprintf(f, "%ld up, %ld down, %ld after the end, %ld while thrown away, %ld given back twice, %ld waits (%d us); fades: %ld/%ld/%ld calls, %ld/%ld/%ld in other threads, %ld at once\n", s_up, s_down, s_free, s_dying, s_twice, s_waits, s_delay, s_calls[0], s_calls[1], s_calls[2], s_other[0], s_other[1], s_other[2], s_met);
    for (int i = 0; i < s_seenN; ++i) if (s_seen[i].kind < 10 && s_seen[i].n > 1) fprintf(f, "  %d: %d times %06X %06X %06X\n", s_seen[i].kind, s_seen[i].n, s_seen[i].w[0], s_seen[i].w[1], s_seen[i].w[2]);
}
