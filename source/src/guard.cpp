// For tests only ([Debug] dbgRemote=1): guard <size>: the engine's pieces of memory of one size each get a page of their own, with
// nothing after it. When a piece is given back its page is closed. Whoever reads or writes it after that, or writes past its end, is
// caught in the act: where he stands, who had the piece and who gave it back go to the log, the page is opened, and the game goes on.
#include "common.h"
#include <string>
#include <vector>
#include <deque>
namespace {
enum { STEP = 0x2000, WAY = 12 };
struct Slot { uint8_t state; uint32_t tidA, tidF, a[WAY], f[WAY]; DWORD at; };      // state: 0 new, 1 in use, 2 given back, 3 opened for a culprit
uint8_t* s_base = nullptr; uint32_t s_slots = 0, s_used = 0, s_size = 0; Slot* s_slot = nullptr; std::deque<uint32_t> s_free; CRITICAL_SECTION s_cs; volatile LONG s_live = 0, s_n = 0, s_caught = 0, s_past = 0, s_full = 0;
struct Seen { uint32_t eip; int n; }; Seen s_seen[400]; int s_seenN = 0;
void* (__fastcall* o_Alloc)(uint8_t*); void (__fastcall* o_Free)(void*, void*, uint8_t*); uint32_t (__fastcall* o_Size)(void*, void*, uint8_t*);
bool CallBefore(uint32_t v) { if (v < 0x401010 || v > 0xd9a000) return false; const uint8_t* q = (const uint8_t*)(uintptr_t)v; return q[-5] == 0xe8 || (q[-2] == 0xff && (q[-1] & 0xf8) == 0xd0) || (q[-3] == 0xff && (q[-2] & 0xf8) == 0x50) || (q[-6] == 0xff && (q[-5] == 0x15 || (q[-5] & 0xf8) == 0x90)); }
void Way(const uint32_t* sp, uint32_t* r, int most) { int k = 0; const uint32_t top = (uint32_t)__readfsdword(4); for (int i = 0; i < 400 && k < most && (uint32_t)(uintptr_t)(sp + i) + 4 < top; ++i) if (CallBefore(sp[i])) r[k++] = sp[i]; while (k < most) r[k++] = 0; }
bool Mine(const uint8_t* p) { return s_base && p >= s_base && p < s_base + (size_t)s_slots * STEP; }
std::string Text(const uint32_t* r, int n) { std::string t; char b[16]; for (int i = 0; i < n && r[i]; ++i) { snprintf(b, sizeof b, " %06X", r[i]); t += b; } return t; }
void* __fastcall Hk_Alloc(uint8_t* pool) {
    if (*(uint32_t*)(pool + 0x40) != s_size) return o_Alloc(pool);
    EnterCriticalSection(&s_cs); uint32_t i = ~0u; bool fresh = false;
    if (s_used < s_slots) { i = s_used++; fresh = true; } else while (!s_free.empty()) { const uint32_t j = s_free.front(); s_free.pop_front(); if (s_slot[j].state == 2) { i = j; break; } }
    if (i == ~0u) { ++s_full; LeaveCriticalSection(&s_cs); return o_Alloc(pool); }
    uint8_t* page = s_base + (size_t)i * STEP; DWORD o; if (fresh) VirtualAlloc(page, 0x1000, MEM_COMMIT, PAGE_READWRITE); else VirtualProtect(page, 0x1000, PAGE_READWRITE, &o);
    Slot& s = s_slot[i]; s.tidA = GetCurrentThreadId(); Way((uint32_t*)__builtin_frame_address(0) + 1, s.a, WAY); s.state = 1; ++s_live; ++s_n; LeaveCriticalSection(&s_cs);
    return page + 0x1000 - s_size;
}
void __fastcall Hk_Free(void* m, void* e, uint8_t* p) {
    if (!Mine(p)) { o_Free(m, e, p); return; }
    const uint32_t i = (uint32_t)(p - s_base) / STEP; EnterCriticalSection(&s_cs); Slot& s = s_slot[i]; uint32_t w[WAY]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, WAY);
    if (s.state != 1) { if (++s_caught < 60) Log("GUARD: given back twice (%p, state %d), thread %lu:%s; made in %u by%s; given back in %u, %lu ms ago, by%s", p, s.state, GetCurrentThreadId(), Text(w, WAY).c_str(), s.tidA, Text(s.a, WAY).c_str(), s.tidF, GetTickCount() - s.at, Text(s.f, WAY).c_str()); LeaveCriticalSection(&s_cs); return; }
    s.state = 2; s.tidF = GetCurrentThreadId(); memcpy(s.f, w, sizeof w); s.at = GetTickCount(); DWORD o; VirtualProtect(s_base + (size_t)i * STEP, 0x1000, PAGE_NOACCESS, &o); s_free.push_back(i); --s_live; LeaveCriticalSection(&s_cs);
}
uint32_t __fastcall Hk_Size(void* m, void* e, uint8_t* p) { return Mine(p) ? s_size : o_Size(m, e, p); }
LONG CALLBACK Caught(EXCEPTION_POINTERS* x) {
    if (x->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    uint8_t* p = (uint8_t*)x->ExceptionRecord->ExceptionInformation[1]; if (!Mine(p)) return EXCEPTION_CONTINUE_SEARCH;
    const int how = (int)x->ExceptionRecord->ExceptionInformation[0]; const uint32_t i = (uint32_t)(p - s_base) / STEP, off = (uint32_t)(p - s_base) % STEP; uint8_t* page = s_base + (size_t)i * STEP; DWORD o; const uint32_t eip = x->ContextRecord->Eip;
    EnterCriticalSection(&s_cs); Slot& s = s_slot[i]; const bool past = off >= 0x1000;
    if (past) { ++s_past; VirtualAlloc(page + 0x1000, 0x1000, MEM_COMMIT, PAGE_READWRITE); }
    else { if (s.state == 1) { LeaveCriticalSection(&s_cs); return EXCEPTION_CONTINUE_EXECUTION; } if (s.state == 0) { LeaveCriticalSection(&s_cs); return EXCEPTION_CONTINUE_SEARCH; } ++s_caught; VirtualProtect(page, 0x1000, PAGE_READWRITE, &o); s.state = 3; }
    int n = 0, k = 0; for (; k < s_seenN && s_seen[k].eip != eip; ++k) {} if (k == s_seenN && s_seenN < 400) s_seen[s_seenN++] = {eip, 0}; if (k < 400) n = ++s_seen[k].n;
    if (n <= 4) {
        uint32_t w[WAY]; Way((const uint32_t*)(uintptr_t)x->ContextRecord->Esp, w, WAY); const uint32_t* c = (const uint32_t*)(page + 0x1000 - s_size); std::string t; char b[16]; for (uint32_t j = 0; j < s_size / 4 && j < 16; ++j) { snprintf(b, sizeof b, " %08X", c[j]); t += b; }
        Log("GUARD: %s %+d %s, at %06X in thread %lu:%s", how == 1 ? "write" : how == 8 ? "run" : "read", past ? (int)(off - 0x1000 + s_size) : (int)(off - 0x1000 + s_size), past ? "past the end" : "after it was given back", eip, GetCurrentThreadId(), Text(w, WAY).c_str());
        Log("    made in %u by%s", s.tidA, Text(s.a, WAY).c_str()); if (!past) Log("    given back in %u, %lu ms ago, by%s", s.tidF, GetTickCount() - s.at, Text(s.f, WAY).c_str()); Log("    in it:%s", t.c_str());
    }
    LeaveCriticalSection(&s_cs); return EXCEPTION_CONTINUE_EXECUTION;
}
}
void GuardCommand(FILE* f, uint32_t size, uint32_t mb) {
    if (size && !s_base) {
        InitializeCriticalSection(&s_cs); s_slots = mb * 128; s_slot = (Slot*)VirtualAlloc(nullptr, s_slots * sizeof(Slot), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); s_size = size;
        s_base = (uint8_t*)VirtualAlloc(nullptr, (size_t)s_slots * STEP, MEM_RESERVE, PAGE_READWRITE); if (!s_base || !s_slot) { fprintf(f, "no room\n"); return; }
        AddVectoredExceptionHandler(1, Caught);
        const bool ok = GameCodeHook((void*)0x86ba60, (void*)&Hk_Free, (void**)&o_Free, "guard") & GameCodeHook((void*)0x86b8c0, (void*)&Hk_Size, (void**)&o_Size, "guard") & GameCodeHook((void*)0x86d7d0, (void*)&Hk_Alloc, (void**)&o_Alloc, "guard");
        fprintf(f, ok ? "ok, %u places\n" : "failed\n", s_slots); return;
    }
    const uint32_t* p = *(const uint32_t**)(uintptr_t)(0x1090fe0 + (s_size ? s_size : size ? size : 0x1c));
    fprintf(f, "%ld made, %ld in use, %u places used of %u, %ld times no place, %ld used after they were given back, %ld past the end; the engine's own pool: %u pages, %u free\n", s_n, s_live, s_used, s_slots, s_full, s_caught, s_past, p ? p[22] : 0, p ? p[21] : 0);
    for (int i = 0; i < s_seenN; ++i) fprintf(f, "  %06X: %d\n", s_seen[i].eip, s_seen[i].n);
}

// track: for every piece of 16 to 72 bytes who took it last and who gave it back last; pieces given back twice are reported at once,
// and pool.cpp asks for the story of a piece whose link is broken.
namespace {
struct Last { uint32_t a[4], f[6], tidA, tidF; DWORD at; uint32_t free_; };
Last* s_last[32] = {}; uint32_t s_lastN[32] = {}; bool s_track = false; volatile LONG s_twice = 0, s_taken = 0;
void* (__fastcall* o_Take)(uint8_t*); void (__fastcall* o_Give)(uint8_t*, void*, uint8_t*);
Last* Of(uint8_t* pool, const uint8_t* p) { const uint32_t size = *(uint32_t*)(pool + 0x40), k = size / 4; if (k >= 32 || !s_last[k]) return nullptr; const uint32_t off = (uint32_t)(p - *(uint8_t**)(pool + 4)), i = (off >> 12) * (0x1000 / size) + (off & 0xfff) / size; return i < s_lastN[k] ? &s_last[k][i] : nullptr; }
void* __fastcall Hk_Take(uint8_t* pool) { uint8_t* p = (uint8_t*)o_Take(pool); if (p) if (Last* l = Of(pool, p)) { l->tidA = GetCurrentThreadId(); Way((uint32_t*)__builtin_frame_address(0) + 1, l->a, 4); l->free_ = 0; InterlockedIncrement(&s_taken); } return p; }
std::string Story(Last* l) { char b[80]; snprintf(b, sizeof b, "taken in %u by", l->tidA); std::string t = std::string(b) + Text(l->a, 4); snprintf(b, sizeof b, "; given back in %u, %lu ms ago, by", l->tidF, GetTickCount() - l->at); return t + b + Text(l->f, 6); }
void __fastcall Hk_Give(uint8_t* pool, void* e, uint8_t* p) {
    if (Last* l = p ? Of(pool, p) : nullptr) {
        uint32_t w[6]; Way((uint32_t*)__builtin_frame_address(0) + 1, w, 6);
        if (l->free_ == 1) { if (InterlockedIncrement(&s_twice) < 40) Log("TRACK: %p (%u bytes) given back twice, now in thread %lu by%s; before that %s", p, *(uint32_t*)(pool + 0x40), GetCurrentThreadId(), Text(w, 6).c_str(), Story(l).c_str()); return; }
        memcpy(l->f, w, sizeof w); l->tidF = GetCurrentThreadId(); l->at = GetTickCount(); l->free_ = 1;
    }
    o_Give(pool, e, p);
}
}
void TrackStory(const uint8_t* pool, const uint8_t* p) {
    if (!s_track) return; if (Last* l = Of((uint8_t*)pool, p)) Log("TRACK: %p %s", p, Story(l).c_str());
    const uint32_t size = *(const uint32_t*)(pool + 0x40); for (int k = -1; k <= 1; k += 2) { const uint8_t* q = p + k * (int)size; if (((uintptr_t)q >> 12) != ((uintptr_t)p >> 12)) continue; if (Last* l = Of((uint8_t*)pool, q)) { std::string t; char b[16]; for (uint32_t j = 0; j < size / 4 && j < 18; ++j) { snprintf(b, sizeof b, " %08X", ((const uint32_t*)q)[j]); t += b; } Log("TRACK: the piece %s it, %s, %s: %s", k < 0 ? "before" : "after", l->free_ ? "free" : "in use", Story(l).c_str(), t.c_str()); } }
}
void TrackCommand(FILE* f) {
    if (!s_track) {
        for (uint32_t size = 0x10; size <= 0x48; size += 4) { const uint32_t* p = *(const uint32_t**)(uintptr_t)(0x1090fe0 + size); if (!p || size == 0x38) continue; const uint32_t k = size / 4; s_lastN[k] = (p[20] >> 12) * (0x1000 / size); s_last[k] = (Last*)VirtualAlloc(nullptr, s_lastN[k] * sizeof(Last), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
        s_track = true; const bool ok = GameCodeHook((void*)0x86d930, (void*)&Hk_Give, (void**)&o_Give, "track") & GameCodeHook((void*)0x86d7d0, (void*)&Hk_Take, (void**)&o_Take, "track"); fprintf(f, ok ? "ok\n" : "failed\n"); return;
    }
    fprintf(f, "%ld pieces taken, %ld given back twice\n", s_taken, s_twice);
}
