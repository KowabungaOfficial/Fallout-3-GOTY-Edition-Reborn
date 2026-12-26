// While a place is loaded a thread of its own draws the loading picture (0x6596B0), and the main thread goes on to draw
// things into textures now and then (distant land, faces, trees...). The engine keeps the two apart only while a target is
// in use: what it asks before ("is a frame open?", "is there a target I should put away first?") it asks without a lock.
// So one of them could put away the other's target, which ends in a crash at 0x627180, or go on without one.
// Here they draw in turns: the loading picture leaves a picture out when the main thread draws, the main thread waits until
// the loading picture is finished. (The game drew its loading pictures at 20 a second and rarely met the case; at 120 it showed in tests.)
#include "common.h"
#include <mmsystem.h>
#include <string.h>
namespace {
CRITICAL_SECTION s_turn; DWORD s_main, s_drawer; volatile LONG s_picture;          // s_picture: the loading picture is being drawn
void* s_back[256]; int s_deep;                                          // where the functions below return to; only touched inside s_turn
bool s_off;                                                             // for tests: only count
// functions that draw into a target of their own or begin a frame
struct F { uint32_t at; const char* what; void* orig; volatile LONG met; };
F s_f[] = {
    {0x6ed560, "the frame"}, {0x6197c0, "messages"}, {0x4db3e0, "distant land"}, {0x494c20, "ripples"}, {0x49bf80, "water"},
    {0x469230, "faces"}, {0x69a8a0, "reflections"}, {0x69b430, "reflections, clear"}, {0x69ff10, "shadows"}, {0xae7f00, "image effects"},
    {0xae8390, "copies"}, {0xae8e10, "copies, bent light"}, {0xb21180, "bloom"}, {0xb5a5c0, "pictures of trees"}, {0xb5a9b0, "pictures of trees, light"}, {0xb86390, "an effect"} };
LONG s_left, s_scene, s_drawn;
}
extern "C" void TurnOutStub();
extern "C" __attribute__((used)) void* __cdecl TurnIn(uint32_t i, void** ret) {
    const bool met = s_picture && GetCurrentThreadId() != s_drawer; if (met) InterlockedIncrement(&s_f[i].met);
    if (!s_off) EnterCriticalSection(&s_turn);
    if (GetCurrentThreadId() == s_main && s_deep < 256) { s_back[s_deep++] = *ret; *ret = (void*)&TurnOutStub; }      // (any other thread keeps its way back, see below)
    else if (!s_off) LeaveCriticalSection(&s_turn);
    return s_f[i].orig;
}
extern "C" __attribute__((used)) void* __cdecl TurnOut() { void* b = s_back[--s_deep]; if (!s_off) LeaveCriticalSection(&s_turn); return b; }
// comes in with the function's number pushed on top of an untouched stack
__attribute__((naked)) static void TurnInStub() {
    __asm__ volatile(
        "pushal\n\t pushfl\n\t"
        "lea 40(%esp), %eax\n\t pushl %eax\n\t"             // the return address
        "pushl 40(%esp)\n\t"                                // the number: 36 bytes of registers, and the push before
        "call _TurnIn\n\t add $8, %esp\n\t"
        "mov %eax, 36(%esp)\n\t"                            // the function goes where the number was
        "popfl\n\t popal\n\t ret");
}
extern "C" __attribute__((naked)) void TurnOutStub() {
    __asm__ volatile("sub $4, %esp\n\t pushal\n\t pushfl\n\t call _TurnOut\n\t mov %eax, 36(%esp)\n\t popfl\n\t popal\n\t ret");
}
static void (__cdecl* o_PictureItself)();
static void __cdecl o_Picture() {                       // what the picture leaves free (wide screens) is black, not the sky's color
    uint8_t* r = *(uint8_t**)0x108f048; if (!r) { o_PictureItself(); return; }
    uint32_t& back = *(uint32_t*)(r + 0x5e0); const uint32_t was = back; back = 0xff000000; o_PictureItself(); if (back == 0xff000000) back = was;
}
static void __cdecl Hk_Picture() {
    const bool main = GetCurrentThreadId() == s_main; if (!main) s_drawer = GetCurrentThreadId();
    uint8_t* r = *(uint8_t**)0x108f048; IDirect3DDevice9* d = r ? *(IDirect3DDevice9**)(r + 0x288) : nullptr;
    if (s_off || !r) { if (!main) s_picture = 1; o_Picture(); if (!main) { s_picture = 0; ++s_drawn; } return; }
    if (d && d->TestCooperativeLevel() != D3D_OK) { InterlockedIncrement(&s_left); if (!main) Sleep(20); return; }      // fullscreen, and the player went to another window: there is nothing to draw on
    if (main) { EnterCriticalSection(&s_turn); o_Picture(); LeaveCriticalSection(&s_turn); return; }
    if (!TryEnterCriticalSection(&s_turn)) { InterlockedIncrement(&s_left); return; }
    CRITICAL_SECTION* c = (CRITICAL_SECTION*)(r + 0x80);                                    // the renderer's own lock
    if (TryEnterCriticalSection(c)) {
        if (!*(int*)(r + 0x200) && !r[0x208]) { s_picture = 1; o_Picture(); s_picture = 0; ++s_drawn; } else InterlockedIncrement(&s_left);      // not while a frame is open
        LeaveCriticalSection(c);
    } else InterlockedIncrement(&s_left);
    LeaveCriticalSection(&s_turn);
}
// The loading picture's thread itself, written anew, and how the main thread stops it. The game's had two mistakes:
// it asks the time twice and sleeps for the difference, so when the time passed in between it slept for 49 days, and the main
// thread, which waits for its answer, with it (the game hung in the loading screen); and it said "I have stopped" (+0x40)
// before it noted it (+0x49), so being told to go on right after was lost, or kept for the next time, when it then did not stop.
// +0x48 the main thread wants it to stop (0: go on, with +0x34 to wake it), +0x49 it has stopped, +0x4a the end.
static uint32_t (__fastcall* o_Thread)(uint8_t*); static void (__cdecl* o_Stop)(); static int s_ms = 8;
static CRITICAL_SECTION s_state; static HANDLE s_stopped;               // s_stopped is set as long as it does nothing
static uint32_t __fastcall Hk_Thread(uint8_t* t) {
    auto flag = [t](int at) { return *(volatile uint8_t*)(t + at); };
    auto stop = [&] {
        if (!flag(0x48)) return false;
        if (*(uint8_t*)0xf6ae1c && !**(char**)0x107a3e0) {              // it goes on drawing while the pictures at the game's start are shown
            uint8_t* m = *(uint8_t**)0x10769ac; m = m ? *(uint8_t**)(m + 0x28) : nullptr; m = m ? *(uint8_t**)(m + 0x3c) : nullptr; if (m && *(int*)(m + 0x44) == 1) return false; }
        return true; };
    timeBeginPeriod(1); DWORD next = timeGetTime();
    while (flag(0x4a) != 1) {
        for (int left; !stop() && flag(0x4a) != 1 && (left = (int)(next - timeGetTime())) > 0 && left < 1000;) Sleep(1);
        if (stop()) {
            *(volatile uint8_t*)(t + 0x49) = 1; SetEvent(s_stopped); if (!o_Stop) ReleaseSemaphore(*(HANDLE*)(t + 0x40), 1, nullptr);
            for (bool on = false; !on;) {
                if (flag(0x48) && flag(0x4a) != 1) WaitForSingleObject(*(HANDLE*)(t + 0x34), 100);
                EnterCriticalSection(&s_state); on = !flag(0x48) || flag(0x4a) == 1; if (on) { ResetEvent(s_stopped); *(volatile uint8_t*)(t + 0x49) = 0; } LeaveCriticalSection(&s_state);
            }
            ((void (__thiscall*)(void*, int))0x86ce30)(t, -1);          // its priority: the main thread raised it to get its answer sooner
        }
        next = timeGetTime() + s_ms;
        if (void* m = *(void**)0x10769ac) { ((void (__thiscall*)(void*))0x658f40)(m); ((void (__cdecl*)())0x657fc0)(); }
    }
    timeEndPeriod(1); return 0;
}
static void __cdecl Hk_Stop() {
    uint8_t* t = *(uint8_t**)0x10769b0; if (!*(void**)0x10769ac || !t || !t[0x2c] || t[0x48]) return;
    ((void (__thiscall*)(void*, int))0x86ce30)(t, 1);
    EnterCriticalSection(&s_state); *(volatile uint8_t*)(t + 0x48) = 1; LeaveCriticalSection(&s_state);
    WaitForSingleObject(s_stopped, INFINITE);
}
// Beginning a frame (the renderer's own, +0x17c). When it fails there is no target to draw into, and the interface's drawing
// goes on all the same, to an end at 0x627180.
static uint8_t (__fastcall* o_BeginFrame)(uint8_t*); static LONG s_failed; static int s_failEach;      // for tests: each so-manieth loading picture's frame fails
static uint8_t __fastcall Hk_BeginFrame(uint8_t* r) {
    if (s_failEach && s_picture && s_drawn % s_failEach == 0) return 0;
    const uint8_t ok = o_BeginFrame(r); if (ok && !r[0x6fc]) return ok;
    IDirect3DDevice9* d = *(IDirect3DDevice9**)(r + 0x288); if (!d) return ok;
    const HRESULT lost = d->TestCooperativeLevel(), end = d->EndScene();              // a scene somebody left open is closed here, and the frame begins after all
    const uint8_t now = lost == D3D_OK && end == D3D_OK ? o_BeginFrame(r) : ok;
    if (InterlockedIncrement(&s_failed) <= 20) Log("A frame did not begin (thread %lu, the main one %lu, loading picture %ld, frame %d): device %08lx (lost before: %d), open scene %08lx, now %d", GetCurrentThreadId(), s_main, s_picture, *(int*)(r + 0x200), lost, r[0x6fc], end, now);
    return now;
}
// For tests (F3R_SLOWPIC=ms): a loading picture takes longer between its beginning and its end, so the main thread is sure to come in between.
static int s_slow = 0; static void (__fastcall* o_DrawInterface)(void*, void*, void*, int); static LONG s_noTarget;
static void __fastcall Hk_DrawInterface(void* m, void* e, void* c, int b) { o_DrawInterface(m, e, c, b); if (s_picture && GetCurrentThreadId() == s_drawer) Sleep(s_slow); }
// Should the target be gone all the same when the interface has been drawn, the game asks nothing for its size (0x627180).
// It gets something that has the window's.
struct NoTarget { const void* const* table; };
static uint32_t __fastcall NoWidth(void*, void*, int) { RECT c = {}; GetClientRect(g_hwnd, &c); return c.right > 0 ? c.right : 1280; }
static uint32_t __fastcall NoHeight(void*, void*, int) { RECT c = {}; GetClientRect(g_hwnd, &c); return c.bottom > 0 ? c.bottom : 720; }
static const void* s_noTable[0x94 / 4]; static NoTarget s_no = {s_noTable};
static void* __fastcall TargetNow(uint8_t* r) {
    if (void* t = *(void**)(r + 0x888)) return t;
    if (InterlockedIncrement(&s_noTarget) <= 10) Log("The interface was drawn without a target (thread %lu, the main one %lu, frame %d)", GetCurrentThreadId(), s_main, *(int*)(r + 0x200));
    return &s_no;
}
// Textures and trees nobody uses are thrown away now and then, and before every bigger piece of memory once the game's own is full
// (0x433420, 0x8294A0). That needs a lock (0x108F080) the loading picture holds while it draws, and the loading picture needs one the
// main thread holds while it loads a texture (the renderer's, +0x80): each waited for the other for good, the game stood still in the
// loading screen. It is done only while no loading picture is drawn, and left out for this time otherwise.
static void (__cdecl* o_Unused)(); static void (__fastcall* o_UnusedAll)(void*, void*, int); static volatile LONG s_later; extern bool g_dbgOldFixes;
static void __cdecl Hk_Unused() { if (s_off || g_dbgOldFixes) { o_Unused(); return; } if (!TryEnterCriticalSection(&s_turn)) { InterlockedIncrement(&s_later); return; } o_Unused(); LeaveCriticalSection(&s_turn); }
static void __fastcall Hk_UnusedAll(void* t, void* e, int how) { if (s_off || g_dbgOldFixes) { o_UnusedAll(t, e, how); return; } if (!TryEnterCriticalSection(&s_turn)) { InterlockedIncrement(&s_later); return; } o_UnusedAll(t, e, how); LeaveCriticalSection(&s_turn); }
// for the mod's own hook on the scene (0x6ECBA0)
void TurnBegin() { if (s_picture && GetCurrentThreadId() != s_drawer) InterlockedIncrement(&s_scene); if (!s_off) EnterCriticalSection(&s_turn); }
void TurnEnd() { if (!s_off) LeaveCriticalSection(&s_turn); }
void TurnsReport(FILE* f) {
    char b[600]; size_t n = snprintf(b, sizeof b, "loading pictures drawn: %ld, left out: %ld; cleared up later %ld; frames that did not begin: %ld; no target at the end: %ld; others drew at the same time:", s_drawn, s_left, s_later, s_failed, s_noTarget);
    for (auto& e : s_f) if (e.met && n < 500) n += snprintf(b + n, sizeof b - n, " %s %ld", e.what, e.met); if (s_scene) snprintf(b + n, sizeof b - n, " the scene %ld", s_scene);
    if (f) fprintf(f, "%s\n", b); else Log("%s", b);
}
void TurnsInstall() {
    wchar_t v[8] = L""; GetEnvironmentVariableW(L"F3R_NOTURNS", v, 8); s_off = *v == L'1';
    InitializeCriticalSection(&s_turn); s_main = GetCurrentThreadId();
    uint8_t* m = (uint8_t*)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!m) return;
    GameCodeHook((void*)0x657fc0, (void*)&Hk_Picture, (void**)&o_PictureItself, "the loading picture"); if (!o_PictureItself) return;
    *v = 0; GetEnvironmentVariableW(L"F3R_LOADMS", v, 8); if (_wtoi(v) > 0) s_ms = _wtoi(v);
    *v = 0; GetEnvironmentVariableW(L"F3R_FAILFRAME", v, 8); s_failEach = _wtoi(v);
    *v = 0; GetEnvironmentVariableW(L"F3R_SLOWPIC", v, 8); s_slow = _wtoi(v); if (s_slow > 0) GameCodeHook((void*)0x6268d0, (void*)&Hk_DrawInterface, (void**)&o_DrawInterface, "the interface (test)");
    InitializeCriticalSection(&s_state); s_stopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!s_off && s_stopped && GameCodeHook((void*)0x6596b0, (void*)&Hk_Thread, (void**)&o_Thread, "the loading picture's thread")) GameCodeHook((void*)0x657ab0, (void*)&Hk_Stop, (void**)&o_Stop, "stopping the loading picture");
    if (g_cfg.fixCrashes && !s_off) { GameCodeHook((void*)0x8294a0, (void*)&Hk_Unused, (void**)&o_Unused, "unused textures"); GameCodeHook((void*)0x433420, (void*)&Hk_UnusedAll, (void**)&o_UnusedAll, "unused textures and trees"); }
    GameCodeHook((void*)0x879e30, (void*)&Hk_BeginFrame, (void**)&o_BeginFrame, "the beginning of a frame");
    static const uint8_t kAsk1[10] = {0x8b, 0x01, 0x8b, 0x90, 0xcc, 0, 0, 0, 0xff, 0xd2}, kAsk2[10] = {0x8b, 0x11, 0x8b, 0x82, 0xcc, 0, 0, 0, 0xff, 0xd0};
    if (!memcmp((void*)0x627176, kAsk1, 10) && !memcmp((void*)0x627197, kAsk2, 10)) {
        s_noTable[0x8c / 4] = (const void*)&NoWidth; s_noTable[0x90 / 4] = (const void*)&NoHeight;
        for (uint32_t at : {0x627176u, 0x627197u}) { uint8_t c[10] = {0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90}; const int32_t d = (int32_t)((uint8_t*)&TargetNow - (uint8_t*)(uintptr_t)(at + 5)); memcpy(c + 1, &d, 4); WriteMem((void*)(uintptr_t)at, c, 10); }
    } else Log("The interface's target: the game's code is not as expected");
    const int n = sizeof s_f / sizeof *s_f;
    for (int i = 0; i < n; ++i) {
        if (s_f[i].at == 0x69ff10 && g_cfg.fixCrashes) continue;                                                     // (fixes.cpp has it, and takes turns there)
        uint8_t* p = m + i * 16; p[0] = 0x68; *(uint32_t*)(p + 1) = i; p[5] = 0xe9; *(int32_t*)(p + 6) = (int32_t)((uint8_t*)&TurnInStub - (p + 10));      // push i; jmp TurnInStub
        GameCodeHook((void*)(uintptr_t)s_f[i].at, p, &s_f[i].orig, s_f[i].what);
    }
    DWORD o; VirtualProtect(m, 4096, PAGE_EXECUTE_READ, &o); FlushInstructionCache(GetCurrentProcess(), m, 4096);
}
