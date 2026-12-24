// The game asks for a thing (a weapon in a hand, a body in the physics, a menu that is open), is told there is none, and in many
// places goes on as if there were: it reads at an address near zero, which Windows answers by ending the program. Here such a
// place gets what a check would have led to: what is read of a thing that is not there is zero, what is written to it is
// dropped, and a function of it does nothing and answers zero. Only for the game's own code, only for addresses below 64 KB, and
// not without end: a place that asks again and again crashes as before instead of freezing the game. Memory that was given back
// or written over is something else, and stays a crash.
// How: the exception is taken before anybody else sees it. The register that holds the zero points at a page of zeros for this one
// instruction (the processor stops after it), then it is put back. For a call through a table of functions nobody knows how many
// arguments the function would have taken off the stack: purge_tab.inc says so for each of the game's 43,420 such calls,
// worked out from how each caller's stack has to add up.
#include "common.h"
#include "../src/hde/hde32.h"
static const uint8_t kPurge[] = {
#include "purge_tab.inc"
};
void CrashReport(EXCEPTION_POINTERS* x, const char* what); void LogStackHere(int max); bool InCopy(uint32_t a);
namespace {
enum { ROOM = 0x11000, SLOTS = 8, SITES = 256 };
struct Slot { volatile LONG tid; int reg; uint32_t was, set, at; int how; } s_slot[SLOTS] = {};      // how: 0 the register goes back, 1 it was loaded, 2 its low byte was, 3 its second byte, 4 its lower half, 5 only if it is still ours
struct Site { uint32_t eip; DWORD since; int n; LONG all; } s_site[SITES] = {}; int s_sites = 0;
uint8_t *s_zero = nullptr, *s_stub = nullptr; uint32_t s_to[SLOTS] = {}; volatile LONG s_lock = 0, s_saved = 0, s_refused = 0, s_told = 0; uint32_t s_atomic[3] = {};

int Purge(uint32_t ret, bool* sure) {                             // -1: not known
    uint32_t a = 0x401000;
    for (size_t i = 0; i < sizeof kPurge;) {
        uint32_t d = 0; int k = 0; while (kPurge[i] & 128) { d |= (uint32_t)(kPurge[i++] & 127) << k; k += 7; } d |= (uint32_t)kPurge[i++] << k;
        const int v = kPurge[i++]; a += d; if (a == ret) { *sure = !(v & 64); return (v & 63) * 4; } if (a > ret) return -1;
    }
    return -1;
}
bool Game(uint32_t a) { return a >= 0x401000 && a < 0xd9a000; }
bool Mine(uint32_t a) { static uint32_t b = 0, e = 0; if (!b) { HMODULE m = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&kPurge, &m); if (m) { e = (uint32_t)(uintptr_t)m + ((IMAGE_NT_HEADERS*)((uint8_t*)m + ((IMAGE_DOS_HEADER*)m)->e_lfanew))->OptionalHeader.SizeOfImage; b = (uint32_t)(uintptr_t)m; } } return b && a >= b && a < e; }      // the mod's own code
bool Atomic(uint32_t a) { for (uint32_t f : s_atomic) if (f && a >= f && a < f + 0x20) return true; return false; }
// May this place go on? Not more than 400 times in a second.
bool Again(uint32_t eip, bool* first) {
    while (InterlockedExchange(&s_lock, 1)) Sleep(0);
    int i = 0; while (i < s_sites && s_site[i].eip != eip) ++i;
    bool ok = i < SITES; *first = false;
    if (ok) {
        if (i == s_sites) { ++s_sites; s_site[i] = {eip, GetTickCount(), 0, 0}; *first = true; }
        Site& s = s_site[i]; const DWORD now = GetTickCount(); if (now - s.since > 1000) { s.since = now; s.n = 0; }
        ++s.all; ok = ++s.n <= 400;
    }
    InterlockedExchange(&s_lock, 0); return ok;
}
DWORD* Reg(CONTEXT* c, int r) { DWORD* k[8] = {&c->Eax, &c->Ecx, &c->Edx, &c->Ebx, &c->Esp, &c->Ebp, &c->Esi, &c->Edi}; return k[r & 7]; }
// What is after a call: does it take a number off the floating point stack (the answer of a function that gives one)?
bool WantsFloat(uint32_t a) {
    for (int i = 0; i < 8; ++i) {
        hde32s h; hde32_disasm((const void*)(uintptr_t)a, &h); if (h.flags & F_ERROR) return false; const uint8_t o = h.opcode;
        if (o >= 0xd8 && o <= 0xdf) {
            const int r = h.modrm_reg; const bool mem = h.modrm_mod != 3;
            if (o == 0xd8 || o == 0xda || o == 0xdc || o == 0xde) return true;
            if (mem) return !(r == 0 || (o == 0xdb && r == 5) || (o == 0xdf && r == 5) || (o == 0xd9 && r > 3 ) || (o == 0xdd && r > 3));
            return !(o == 0xd9 && (r == 0 || r == 5)) && !(o == 0xdf && r == 4);
        }
        if (o == 0xe8 || o == 0xe9 || o == 0xeb || o == 0xc3 || o == 0xc2 || (o >= 0x70 && o < 0x80) || o == 0xff || (o == 0x0f && (h.opcode2 & 0xf0) == 0x80)) return false;
        a += h.len;
    }
    return false;
}
// Places where the way out is known: a click on an entry of a list that is gone in the same moment. (Repairing one thing after the
// other, fast, crashed the game like this.) Where it stands, where it goes on, and whether edi and ebp are on the stack before.
struct Way { uint32_t at, to; bool pops; }; const Way kWay[] = {{0x6730d8, 0x67318c, true}, {0x66781e, 0x668315, false}}; volatile LONG s_ways = 0;
bool Take(EXCEPTION_POINTERS* x) {
    EXCEPTION_RECORD* e = x->ExceptionRecord; CONTEXT* c = x->ContextRecord; const uint32_t eip = c->Eip; bool first;
    if (e->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && !c->Edi) for (const Way& w : kWay) if (w.at == eip) {
        if (w.pops) { uint32_t v[2]; if (!ReadMem(c->Esp, v, 8)) return false; c->Edi = v[0]; c->Ebp = v[1]; c->Esp += 8; }
        c->Eip = w.to; if (InterlockedIncrement(&s_ways) == 1) Log("A click on an entry that is gone (%06X): ignored", eip);
        InterlockedDecrement(&s_saved); return true;
    }
    if (e->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO) {
        if (!Game(eip)) return false; hde32s h; hde32_disasm((const void*)(uintptr_t)eip, &h);
        if ((h.flags & F_ERROR) || h.opcode != 0xf7 || h.modrm_reg < 6 || !Again(eip, &first)) return false;
        if (first) CrashReport(x, "A crash avoided (divided by zero)"); c->Eax = c->Edx = 0; c->Eip += h.len; return true;
    }
    if (e->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || e->NumberParameters < 2) return false;
    const uint32_t at = (uint32_t)e->ExceptionInformation[1]; if (at >= 0x10000) return false;
    if (eip == at) {                                              // a function of something that is not there
        uint32_t ret = 0; if (!ReadMem(c->Esp, &ret, 4) || !Game(ret)) return false;
        bool sure = false; const int n = Purge(ret, &sure); if (n < 0 || !Again(ret, &first)) return false;
        if (first) CrashReport(x, sure ? "A crash avoided (a function of nothing)" : "A crash avoided (a function of nothing, arguments guessed)");
        c->Esp += 4 + n; c->Eax = 0; c->Eip = ret;
        if (WantsFloat(ret)) { static volatile LONG turn = 0; const int k = InterlockedIncrement(&turn) & (SLOTS - 1); s_to[k] = ret; c->Eip = (DWORD)(uintptr_t)(s_stub + k * 16); }
        return true;
    }
    if (!Game(eip) && !Atomic(eip) && !InCopy(eip) && !Mine(eip)) return false;
    hde32s h; hde32_disasm((const void*)(uintptr_t)eip, &h); const uint8_t o = h.opcode, o2 = o == 0x0f ? h.opcode2 : 0;
    if ((h.flags & (F_ERROR | F_PREFIX_67)) || !(h.flags & F_MODRM) || h.modrm_mod == 3 || h.p_seg == PREFIX_SEGMENT_FS || h.p_seg == PREFIX_SEGMENT_GS) return false;
    int base = -1;
    if (h.modrm_rm == 4) { if (!(h.sib_base == 5 && h.modrm_mod == 0)) base = h.sib_base; else if (h.sib_scale == 0 && h.sib_index != 4) base = h.sib_index; }
    else if (!(h.modrm_rm == 5 && h.modrm_mod == 0)) base = h.modrm_rm;
    if (base < 0 || base == 4) return false;
    if (h.modrm_rm == 4 && h.sib_index == base) return false;
    // the one that is too small to be an address: with two of them the base may be the number and the other one the place
    if (*Reg(c, base) >= 0x10000 && (int32_t)*Reg(c, base) >= 0) return false;
    int how = 0; const int r = h.modrm_reg;
    const bool loads = o == 0x8b || o == 0x69 || o == 0x6b || (o == 0x0f && (o2 == 0xb6 || o2 == 0xb7 || o2 == 0xbe || o2 == 0xbf));
    if (loads && r == base) how = h.p_66 ? 4 : 1;
    else if (o == 0x8a && (r & 3) == base) how = r < 4 ? 2 : 3;
    else if (o == 0x0f && (o2 & 0xf0) == 0x40 && r == base) how = 5;
    else if (r == base && ((o < 0x40 && ((o & 7) == 3 || (o & 7) == 2) && (o & 0x38) != 0x38) || o == 0x86 || o == 0x87 || (o == 0x0f && (o2 == 0xaf || o2 == 0xbc || o2 == 0xbd || o2 == 0xc1 || o2 == 0xb1)))) return false;
    if (!Again(eip, &first)) { InterlockedIncrement(&s_refused); return false; }
    const LONG me = (LONG)GetCurrentThreadId(); int k = 0;
    for (; k < SLOTS; ++k) if (s_slot[k].tid == me || !InterlockedCompareExchange(&s_slot[k].tid, me, 0)) break;
    if (k == SLOTS) return false;
    if (first) CrashReport(x, "A crash avoided (something that is not there)");
    Slot& s = s_slot[k]; s.reg = base; s.was = *Reg(c, base); s.set = (uint32_t)(uintptr_t)(s_zero + k * ROOM) + s.was; s.at = at; s.how = how;
    *Reg(c, base) = s.set; c->EFlags |= 0x100;                    // one step
    return true;
}
LONG CALLBACK Handler(EXCEPTION_POINTERS* x) {
    const DWORD code = x->ExceptionRecord->ExceptionCode; CONTEXT* c = x->ContextRecord;
    if (code == EXCEPTION_SINGLE_STEP || code == 0x4000001e) {
        const LONG me = (LONG)GetCurrentThreadId();
        for (int k = 0; k < SLOTS; ++k) if (s_slot[k].tid == me) {
            Slot& s = s_slot[k]; DWORD* r = Reg(c, s.reg); const uint32_t now = *r;
            if (s.how == 0) *r = s.was + (now - s.set); else if (s.how == 2) *r = (s.was & ~0xffu) | (now & 0xff); else if (s.how == 3) *r = (s.was & ~0xff00u) | (now & 0xff00); else if (s.how == 4) *r = (s.was & ~0xffffu) | (now & 0xffff); else if (s.how == 5 && now == s.set) *r = s.was;
            memset(s_zero + k * ROOM + s.at, 0, 0x40); c->EFlags &= ~0x100u; InterlockedExchange(&s.tid, 0);
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_INT_DIVIDE_BY_ZERO) return EXCEPTION_CONTINUE_SEARCH;
    if (!g_cfg.crashGuard || !Take(x)) return EXCEPTION_CONTINUE_SEARCH;
    InterlockedIncrement(&s_saved); return EXCEPTION_CONTINUE_EXECUTION;
}
}
// The same in the C library: a string that is not there, or one too long for its place, ends the program (0xC000000D). With this it
// leaves an empty string and says so, as the function's own answer would be. And a function that was never written, of a thing
// that is just being taken apart: like a function of nothing.
static void (__cdecl* o_BadArgument)(const wchar_t*, const wchar_t*, const wchar_t*, uint32_t, uintptr_t);
static void __cdecl Hk_BadArgument(const wchar_t* e, const wchar_t* fn, const wchar_t* file, uint32_t line, uintptr_t r) {
    if (!g_cfg.crashGuard) { o_BadArgument(e, fn, file, line, r); return; }
    bool first; if (!Again((uint32_t)(uintptr_t)__builtin_return_address(0), &first)) { o_BadArgument(e, fn, file, line, r); return; }
    if (first) { Log("A crash avoided (a string that is not there or too long)"); LogStackHere(16); }
    InterlockedIncrement(&s_saved);
}
void RescueInstall() {
    s_zero = (uint8_t*)VirtualAlloc(nullptr, ROOM * SLOTS, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); s_stub = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!s_zero || !s_stub) return;
    for (int k = 0; k < SLOTS; ++k) { uint8_t* p = s_stub + k * 16; const uint32_t to = (uint32_t)(uintptr_t)&s_to[k]; p[0] = 0xd9; p[1] = 0xee; p[2] = 0xff; p[3] = 0x25; memcpy(p + 4, &to, 4); }      // fldz; jmp [s_to]
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll"); const char* fn[3] = {"InterlockedIncrement", "InterlockedDecrement", "InterlockedCompareExchange"}; for (int i = 0; i < 3; ++i) s_atomic[i] = (uint32_t)(uintptr_t)GetProcAddress(k32, fn[i]);
    AddVectoredExceptionHandler(1, Handler);
    GameCodeHook((void*)0xc01e67, (void*)&Hk_BadArgument, (void**)&o_BadArgument, "bad arguments");
    static const uint8_t jump[7] = {0xb8, 8, 0, 0, 0, 0xff, 0xe0};      // to address 8, that is, into Handler
    if (g_cfg.crashGuard && *(const uint32_t*)0xc001e0 == 0xa1d435ff) WriteMem((void*)0xc001e0, jump, sizeof jump);
}
// Each frame, from the game's own thread: the player hears of it once.
void RescueFrame() {
    if (!s_saved || s_told) return; s_told = 1;
    MenuNote("The game made a mistake that would have crashed it. Best save under a new name and restart it soon.", 12000);
}
extern int g_leftOn, g_waterGone, g_waterLeft, g_waterWait, g_noPlace, g_lineAtLoad;
void RescueList(FILE* f) {
    fprintf(f, "crashes avoided: %ld, refused: %ld, places: %d; clicks on nothing: %ld; left on lists: %d; bodies left on a water's list: %d of %d, waiting %d; saved without a place: %d; looked at something while loading: %d\n", s_saved, s_refused, s_sites, s_ways, g_leftOn, g_waterGone, g_waterLeft, g_waterWait, g_noPlace, g_lineAtLoad);
    for (int i = 0; i < s_sites; ++i) fprintf(f, "  %06X: %ld\n", s_site[i].eip, s_site[i].all);
}
void RescueForget() { s_sites = 0; s_saved = 0; s_refused = 0; s_told = 1; }

// For tests: a function of the game that answers "there is none" every so many calls.
void RescueInject(FILE* f, uint32_t fn, int purge, int every) {
    static uint8_t* room = nullptr; static int used = 0; if (!room) room = (uint8_t*)VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    struct Set { uint32_t fn; int32_t left, every; void* orig; }; static Set sets[400];
    for (int i = 0; i < used; ++i) if (sets[i].fn == fn) { sets[i].every = every ? every : 0x7fffffff; sets[i].left = sets[i].every; fprintf(f, "%06X: every %d\n", fn, every); return; }
    if (used >= 400 || !room) return; Set& s = sets[used]; s = {fn, every, every, nullptr}; uint8_t* p = room + used * 0x40; uint32_t a = (uint32_t)(uintptr_t)&s.left, b = (uint32_t)(uintptr_t)&s.every, o = (uint32_t)(uintptr_t)&s.orig; int n = 0;
    auto put = [&](std::initializer_list<int> l) { for (int v : l) p[n++] = (uint8_t)v; }; auto d = [&](uint32_t v) { memcpy(p + n, &v, 4); n += 4; };
    put({0xf0, 0xff, 0x0d}); d(a); put({0x74, 0x06, 0xff, 0x25}); d(o); put({0xa1}); d(b); put({0xa3}); d(a); put({0x31, 0xc0}); if (purge) put({0xc2, purge & 255, purge >> 8}); else put({0xc3});
    ++used; const bool ok = GameCodeHook((void*)(uintptr_t)fn, p, &s.orig, "inject"); fprintf(f, "%06X: %s\n", fn, ok ? "ok" : "failed");
}

// For tests: how long a function of the game takes (one without arguments on the stack).
static void (__fastcall* o_Timed)(void*, void*); static volatile LONG64 s_timeAll = 0, s_timeMost = 0; static volatile LONG s_timeN = 0; static uint32_t s_timed = 0;
static void __fastcall Hk_Timed(void* a, void* b) { LARGE_INTEGER t, u; QueryPerformanceCounter(&t); o_Timed(a, b); QueryPerformanceCounter(&u); const LONG64 d = u.QuadPart - t.QuadPart; s_timeAll += d; if (d > s_timeMost) s_timeMost = d; ++s_timeN; }
void RescueTime(FILE* f, uint32_t fn, int ms) {
    if (s_timed != fn) { if (s_timed) { fprintf(f, "one function each start\n"); return; } s_timed = fn; if (!GameCodeHook((void*)(uintptr_t)fn, (void*)&Hk_Timed, (void**)&o_Timed, "timed")) return; }
    LARGE_INTEGER q; QueryPerformanceFrequency(&q); s_timeAll = 0; s_timeMost = 0; s_timeN = 0; Sleep(ms);
    fprintf(f, "%06X: %ld calls, %.1f us each, at most %.1f us\n", fn, s_timeN, s_timeN ? s_timeAll * 1e6 / q.QuadPart / s_timeN : 0., s_timeMost * 1e6 / q.QuadPart);
}
