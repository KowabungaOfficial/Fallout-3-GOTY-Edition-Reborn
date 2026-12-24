// The menus and the HUD, on which two of the engine's threads worked at once. Found with the refs command (refs.cpp) and in the
// logs of crashes that came once in hundreds of loads:
// 1. The menus and the HUD are updated by a second thread (AILinearTaskThreadManager, 0x107AFB4), and the main thread waits for it
//    before it goes through them itself (0x6253C0). The second thread says "done" once a frame, and the main thread takes that away
//    when it waits. But when the second thread is through with everything before the main thread asks, the main thread does not wait
//    at all, and the "done" stays for the next frame. From then on each wait was over at once, one frame ahead, for the rest of the
//    session: both threads made, changed and threw away the HUD's parts at the same time. (Only with iNumHWThreads=2, which the mod
//    sets; with three threads another one takes the signals.) A fade that both found finished was given back twice: the crash in the
//    pool for pieces of 28 bytes, see pool.cpp.
//    Here what is left over from the last frame is taken away before the second thread starts anew.
// 2. While a place loads, the loading picture's thread goes through all fades of the menus, whoever they belong to, without a lock.
//    The list of the fades gets the lock the menus' values have.
#include "common.h"
void (*g_fadeProbe)(int kind, bool in, const uint32_t* sp) = nullptr;       // refs.cpp, for tests
namespace {
enum { AI = 1, FADES = 2 };
int s_on = AI | FADES;                                      // for tests: what is switched on
volatile LONG s_left = 0, s_early = 0, s_starts = 0, s_fadeMet = 0;
struct Turn {
    CRITICAL_SECTION* c;
    Turn(CRITICAL_SECTION* cs, bool on, volatile LONG* met) : c(on ? cs : nullptr) { if (c && !TryEnterCriticalSection(c)) { InterlockedIncrement(met); EnterCriticalSection(c); } }
    ~Turn() { if (c) LeaveCriticalSection(c); }
};
// ---- 1
void (__fastcall* o_Start)(uint8_t*);
void __fastcall Hk_Start(uint8_t* m) {
    ++s_starts;
    if (s_on & AI) {
        if (*(volatile uint8_t*)0x107af89) { ++s_early; ((void (__thiscall*)(void*))0x7243b0)(m); }        // nobody waited for the end of the last turn
        for (int i = 0; i < 2; ++i) { HANDLE h = *(HANDLE*)(m + 0x1c + i * 12); while (h && WaitForSingleObject(h, 0) == WAIT_OBJECT_0) { InterlockedDecrement((LONG*)(m + 0x18 + i * 12)); ++s_left; } }
    }
    o_Start(m);
}
// ---- 2
CRITICAL_SECTION* const kValues = (CRITICAL_SECTION*)0x1179690;            // the lock of the menus' values
DWORD s_tls = TLS_OUT_OF_INDEXES; int s_slow = 0;                          // for tests: how long somebody who looks for fades that are over takes over each
struct Fades : Turn { int k; Fades(int kind, void* frame) : Turn(kValues, (s_on & FADES) != 0, &s_fadeMet), k(kind) { if (s_slow) TlsSetValue(s_tls, (void*)((uintptr_t)TlsGetValue(s_tls) + 1)); if (g_fadeProbe) g_fadeProbe(k, true, (const uint32_t*)frame + 1); } ~Fades() { if (g_fadeProbe) g_fadeProbe(k, false, nullptr); if (s_slow) TlsSetValue(s_tls, (void*)((uintptr_t)TlsGetValue(s_tls) - 1)); } };
void (__fastcall* o_Note)(void*, void*, void*); volatile LONG s_slept = 0; void __fastcall Hk_Note(void* l, void* e, void* what) { o_Note(l, e, what); if (s_slow && l != (void*)0x11796a8 && TlsGetValue(s_tls)) { InterlockedIncrement(&s_slept); Sleep(s_slow); } }
void (__cdecl* o_All)(); void (__fastcall* o_New)(void*, void*, int, float, float, float, int); void (__fastcall* o_Away)(void*, void*, int);
uint32_t (__fastcall* o_Has)(void*, void*, int); uint32_t (__fastcall* o_Done)(void*, void*, int); uint32_t (__fastcall* o_Kind)(void*, void*, int); float (__fastcall* o_End)(void*, void*, int);
void __cdecl Hk_All() { Fades l(0, __builtin_frame_address(0)); o_All(); }
void __fastcall Hk_New(void* t, void* e, int trait, float from, float to, float time, int kind) { Fades l(1, __builtin_frame_address(0)); o_New(t, e, trait, from, to, time, kind); }
void __fastcall Hk_Away(void* t, void* e, int trait) { Fades l(2, __builtin_frame_address(0)); o_Away(t, e, trait); }
uint32_t __fastcall Hk_Has(void* t, void* e, int trait) { Turn l(kValues, (s_on & FADES) != 0, &s_fadeMet); return o_Has(t, e, trait); }
uint32_t __fastcall Hk_Done(void* t, void* e, int trait) { Turn l(kValues, (s_on & FADES) != 0, &s_fadeMet); return o_Done(t, e, trait); }
uint32_t __fastcall Hk_Kind(void* t, void* e, int trait) { Turn l(kValues, (s_on & FADES) != 0, &s_fadeMet); return o_Kind(t, e, trait); }
float __fastcall Hk_End(void* t, void* e, int trait) { Turn l(kValues, (s_on & FADES) != 0, &s_fadeMet); return o_End(t, e, trait); }
}
void SyncInstall() {
    GameCodeHook((void*)0x724350, (void*)&Hk_Start, (void**)&o_Start, "the second thread's start");
    GameCodeHook((void*)0xbee440, (void*)&Hk_All, (void**)&o_All, "the menus' fades"); GameCodeHook((void*)0xbf05a0, (void*)&Hk_New, (void**)&o_New, "the menus' fades");
    GameCodeHook((void*)0xbed770, (void*)&Hk_Away, (void**)&o_Away, "the menus' fades"); GameCodeHook((void*)0xbeac60, (void*)&Hk_Has, (void**)&o_Has, "the menus' fades");
    GameCodeHook((void*)0xbeaca0, (void*)&Hk_Done, (void**)&o_Done, "the menus' fades"); GameCodeHook((void*)0xbead10, (void*)&Hk_Kind, (void**)&o_Kind, "the menus' fades");
    GameCodeHook((void*)0xbed850, (void*)&Hk_End, (void**)&o_End, "the menus' fades");
}
void SyncCommand(FILE* f, int on, int slow) {        // sync [what is switched on: 1 the second thread, 2 fades] [milliseconds]
    if (slow > 0 && s_tls == TLS_OUT_OF_INDEXES) { s_tls = TlsAlloc(); GameCodeHook((void*)0x49fac0, (void*)&Hk_Note, (void**)&o_Note, "sync (test)"); } if (slow >= 0) s_slow = slow;
    if (on >= 0) { s_on = on; s_left = s_early = s_starts = s_fadeMet = 0; }
    fprintf(f, "sync %d: %ld frames with the second thread, %ld times \"done\" left over, %ld times nobody had waited; fades: %ld times two at once; %ld waits\n", s_on, s_starts, s_left, s_early, s_fadeMet, s_slept);
}
