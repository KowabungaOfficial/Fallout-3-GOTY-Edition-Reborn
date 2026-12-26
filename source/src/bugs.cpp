// More of the engine's own mistakes. The mod's sister for New Vegas (the same engine, two years on) found them there; each was looked up in
// Fallout 3's own code, and those are here that it makes too. Each is changed where it happens, and only when the code there is the one that was
// looked at. Three kinds: memory that belongs to somebody else, waits that never end, and things that are asked although they are not there.
#include "common.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
bool WriteCall(uint32_t at, uint32_t expect, void* to, const char* what); extern bool g_dbgOldFixes; extern float g_dt;

enum { B_LAND, B_OWNERS, B_BEHIND, B_FULL, B_TWICE, B_FONT, B_MENU, B_PAIRS, B_FEET, B_NOWORLD, B_HEAP, B_GROUND, B_STEP, B_THIEF, B_NOBODY, B_NOMIND, B_MARKERS, B_WAITING, B_DRESSING, B_PARTNER, B_SPEAKER, B_VOICE, B_AGAIN, B_VATS, B_FLASH, B_HANDS, B_SHADOW, B_AIM, B_COUNT };
static const char* const kNames[B_COUNT] = {"land waited for", "two threads at one owner", "caught up with what waits to be deleted", "too much waits to be deleted", "texture file twice", "fonts", "menu files", "first of a pair gone", "feet without a world", "cast without a world", "memory not cleared up", "landed on nothing", "steps without a body", "stolen from nobody", "movements without a body", "asked who is far away", "two at the markers", "gone while waiting for the graphics card", "dressing while dressing", "partner gone", "speaker gone", "last voice gone", "hit though destroyed", "VATS hit counted whole", "flash put out", "hands' camera put right", "shadow kept", "shadow follows"};
static volatile LONG s_n[B_COUNT]; static inline void Did(int k) { InterlockedIncrement(&s_n[k]); }
extern "C" { volatile LONG BugsGround = 0, BugsThief = 0, BugsVats = 0; }
static float s_handsOff = 0, s_handsMost = 0; uint32_t g_mostToDelete = 0; static uint32_t ToDelete();
void BugsTell(FILE* f) { s_n[B_GROUND] = BugsGround; s_n[B_THIEF] = BugsThief; s_n[B_VATS] = BugsVats; for (int i = 0; i < B_COUNT; ++i) fprintf(f, "%s %ld; ", kNames[i], s_n[i]); extern int g_offList; fprintf(f, "off the list of targets %d; wait to be deleted %u, at most %u; the hands' camera was off by %.5f, at most %.5f\n", g_offList, ToDelete(), g_mostToDelete, s_handsOff, s_handsMost); }
static uint8_t* Player() { return At<uint8_t*>(0x107a104); }

static bool Mend(uint32_t at, const void* was, const void* now, size_t n, const char* what) {
    if (!memcmp((const void*)(uintptr_t)at, now, n)) return true; if (memcmp((const void*)(uintptr_t)at, was, n)) { Log("%s: unexpected code at %06X", what, at); return false; } return WriteMem((void*)(uintptr_t)at, now, n);
}
static bool Go(uint32_t at, uint8_t op, void* to, const void* was, size_t n, const char* what) {      // n bytes from <at> on become a call (E8) or a jump (E9)
    uint8_t now[16]; memset(now, 0x90, sizeof now); now[0] = op; const uint32_t rel = (uint32_t)(uintptr_t)to - at - 5; memcpy(now + 1, &rel, 4); return Mend(at, was, now, n, what);
}
template <class F> static F V(void* o, int at) { return (F)(*(void***)o)[at / 4]; }
static bool Person(uint8_t* a) { return a && V<bool (__fastcall*)(void*)>(a, 0x100)(a); }
static bool Dead(uint8_t* a) { return V<bool (__fastcall*)(void*, void*, int)>(a, 0x22c)(a, nullptr, 0); }
static bool Somebody(const uint8_t* a) { uint32_t vt = 0; return ReadMem((uint32_t)(uintptr_t)a, &vt, 4) && (vt == *(uint32_t*)Player() || vt == 0xe1447c || vt == 0xe14a7c); }      // a person, a creature, the player

// ------------------------------------------------------------------ memory
// A piece that is being loaded (a texture) knows whom it belongs to (a block of distant buildings, a model, a head). When it is there, a loading thread tells
// the owner and lets go of him (0xAA5240); when the owner is not wanted any more, the main thread lets go of him for the piece (0xAA5A60). Both looked whether
// there was an owner and then let go, and in the same moment both did: one hold too few, and the owner was taken apart while the block still had
// him, or by two threads at once. Memory that belonged to others was damaged from then on. Now only one of them gets him.
static CRITICAL_SECTION s_owners; int g_ownerWait = 0;
struct OwnerList { void** vt; uint8_t** it; uint32_t n; };
static void LetGo(uint8_t* t) { if (InterlockedDecrement((LONG*)(t + 8)) == 0) V<void* (__fastcall*)(void*, void*, uint32_t)>(t, 0)(t, nullptr, 1); }
static void EndList(OwnerList* l) { ((void* (__fastcall*)(void*, void*, uint32_t))l->vt[0])(l, nullptr, 1); }
static bool PartsThere(uint8_t* t) { const uint8_t* c = *(uint8_t**)(t + 0x20); return !c || *(uint32_t*)(c + 8) == *(uint32_t*)(c + 0x10); }
static void (__fastcall* o_TellOwners)(uint8_t*); static void (__fastcall* o_NotWanted)(uint8_t*, void*, int, uint8_t*);
static void __fastcall Hk_TellOwners(uint8_t* t) {
    if (g_dbgOldFixes) { o_TellOwners(t); return; }
    if ((!*(void**)(t + 0x1c) && !*(void**)(t + 0x24)) || *(int*)(t + 0xc) < 4 || !PartsThere(t)) return;
    InterlockedIncrement((LONG*)(t + 8));
    EnterCriticalSection(&s_owners); uint8_t* one = *(uint8_t**)(t + 0x1c); OwnerList* more = *(OwnerList**)(t + 0x24); *(void**)(t + 0x1c) = nullptr; *(void**)(t + 0x24) = nullptr; LeaveCriticalSection(&s_owners);
    if (!one && !more) Did(B_OWNERS);
    if (g_ownerWait) Sleep(g_ownerWait);
    auto Tell = [t](uint8_t* o) { V<void (__fastcall*)(void*, void*, void*)>(o, 0x24)(o, nullptr, t); };
    if (one) { Tell(one); LetGo(one); }
    if (more) { for (uint32_t i = 0; i < more->n; ++i) if (more->it[i]) Tell(more->it[i]); EndList(more); }
    LetGo(t);
}
static void __fastcall Hk_NotWanted(uint8_t* t, void* e, int state, uint8_t* owner) {
    if (g_dbgOldFixes) { o_NotWanted(t, e, state, owner); return; }
    InterlockedIncrement((LONG*)(t + 8)); uint8_t* one = nullptr; OwnerList* all = nullptr; if (owner) InterlockedIncrement((LONG*)(owner + 8));
    EnterCriticalSection(&s_owners);
    uint8_t*& first = *(uint8_t**)(t + 0x1c); OwnerList*& more = *(OwnerList**)(t + 0x24);
    if (!owner) { one = first; first = nullptr; all = more; more = nullptr; }
    else if (first == owner) { one = first; first = nullptr; }
    else if (more) {
        for (uint32_t i = 0; i < more->n; ++i) if (more->it[i] == owner) { ((void (__fastcall*)(void*, void*, uint32_t, uint32_t))0xaa5810)(more, nullptr, i, 1); break; }
        if (!more->n) { all = more; more = nullptr; }
    }
    const bool others = first || more; LeaveCriticalSection(&s_owners);
    if (one) LetGo(one); if (all) EndList(all); if (owner) LetGo(owner);
    void* m = At<void*>(0x116d138);
    if (others) { if (state == 1) V<void (__fastcall*)(void*, void*, void*)>(m, 0x44)(m, nullptr, t); else { const LONG now = *(LONG*)(t + 0xc); InterlockedCompareExchange((LONG*)(t + 0xc), state, now); } }
    else if (const uint8_t* c = *(uint8_t**)(t + 0x20)) { const uint32_t n = *(uint32_t*)(c + 8); for (uint32_t i = 0; i < n; ++i) if (void* part = (*(void***)(*(uint8_t**)(t + 0x20) + 4))[i]) ((void (__fastcall*)(void*, void*, void*, void*))0x427340)(m, nullptr, part, t); }
    LetGo(t);
}

// What the world lets go of waits in lists until the main thread deletes it (0x6E3640): 20 things a picture, and only when no body and nothing else waits,
// of those 10 or 1 a picture. Whoever crosses the land fast lets go of more than that, picture after picture. The lists count to 65,535: with one more they
// start again with a small piece of memory (0x6E2F60) and copy all 65,535 into it - a quarter of a megabyte over whatever lies behind. So the longer they
// are, the more is deleted at a time; and when one is all but full, what comes is deleted at once, as the engine does while it reads a saved game.
static const uint32_t kLists[] = {0xf6dae8, 0xf6daf8, 0xf6db08, 0xf6db18, 0xf6db38};
static uint32_t ToDelete() { uint32_t n = 0; for (uint32_t a : kLists) n += At<uint16_t>(a + 10); return n; }
static void (__cdecl* o_CleanUp)(); static void __cdecl Hk_CleanUp() {
    o_CleanUp(); uint32_t n = ToDelete(); if (n > g_mostToDelete) g_mostToDelete = n; if (n < 3000 || g_dbgOldFixes) return;
    static double tick = 0; if (!tick) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); tick = 1000.0 / f.QuadPart; } LARGE_INTEGER a, b; QueryPerformanceCounter(&a); Did(B_BEHIND);
    for (int idle = 0; idle < 8;) { o_CleanUp(); const uint32_t now = ToDelete(); if (now < n) idle = 0; else ++idle; n = now; QueryPerformanceCounter(&b); const double ms = (b.QuadPart - a.QuadPart) * tick; if (n < 2500 || (n < 40000 && ms > (n < 8000 ? 0.7 : n < 20000 ? 2.0 : 6.0))) break; }
}
static void GameLock(uint32_t at) { ((void (__fastcall*)(void*, void*, const char*))0x409a80)((void*)(uintptr_t)at, nullptr, nullptr); }
static void GameUnlock(uint32_t at) { if (--At<int>(at + 4) == 0) InterlockedCompareExchange(&At<LONG>(at), 0, At<LONG>(at)); }
template <int LIST> struct LetGoLater {
    static void (__cdecl* orig)(void*);
    static void __cdecl Hook(void* what) {
        if (At<uint16_t>(kLists[LIST] + 10) < 65000 || g_dbgOldFixes) { orig(what); return; }
        if (!s_n[B_FULL]) Log("%u things wait to be deleted, as many as their list can count", At<uint16_t>(kLists[LIST] + 10)); Did(B_FULL);
        GameLock(0x1079fe0); const uint8_t was = At<uint8_t>(0xf6dad0); At<uint8_t>(0xf6dad0) = 0; orig(what); At<uint8_t>(0xf6dad0) = was; GameUnlock(0x1079fe0);
    }
};
template <int LIST> void (__cdecl* LetGoLater<LIST>::orig)(void*) = nullptr;

// The list of loaded textures is used by the loading threads and the main thread. Whoever adds, takes out or looks for a path locks it first (0x108F080);
// only the search by a file's place in its archive (0x424E10) does not, and read an entry that the other thread had just thrown away.
static void (__cdecl* o_FindLoaded)(void*, void*);
static void __cdecl Hk_FindLoaded(void* entry, void* texture) { if (g_dbgOldFixes) { o_FindLoaded(entry, texture); return; } GameLock(0x108f080); o_FindLoaded(entry, texture); GameUnlock(0x108f080); }
// The same list by the file's place: when a texture file was loaded in two sizes, both stood there under one place (0x828DD0 adds without looking). The
// first to go took the other one's line out of the list (0x828E30 takes the newest), and its own stayed, pointing at memory given back: a crash the
// next time somebody asked for that file. One line for each file now, the newest.
static void (__fastcall* o_EntrySet)(void*, void*, uint32_t, void*);
static void __fastcall Hk_EntrySet(void* map, void* e, uint32_t place, void* item) {
    for (int k = 0; k < 64 && !g_dbgOldFixes && ((void* (__fastcall*)(void*, void*, uint32_t))0x828e30)(map, nullptr, place); ++k) { if (!s_n[B_TWICE]) Log("A texture's file was in the list of textures twice: once now"); Did(B_TWICE); }
    o_EntrySet(map, e, place, item);
}

// A font's file is read whole into room for 14,632 bytes, however long it is (0xBF41D7): a larger one from a mod wrote over what lay behind.
static void* Alloc(void* heap, uint32_t n) { return ((void* (__fastcall*)(void*, void*, uint32_t))0x86b930)(heap, nullptr, n); }
extern "C" void* __cdecl FontRoomFor(uint8_t* file, void* heap, uint32_t n) { const uint32_t size = file ? V<uint32_t (__fastcall*)(void*)>(file, 0x24)(file) : 0; if (size > n) Did(B_FONT); return Alloc(heap, std::max(n, size < 0x1000000 ? size : n)); }
__attribute__((naked)) static void FontRoom() { asm volatile("pushl 4(%esp)\n pushl %ecx\n pushl %edi\n call _FontRoomFor\n addl $12, %esp\n ret $4"); }      // the file is in edi there
// A menu's file is packed into room of exactly its length, but then its end is marked one byte further on, and a line's end is put in after each 100,000 letters (0xBFC93A).
static void* __fastcall MenuRoom(void* heap, void*, uint32_t n) { Did(B_MENU); return Alloc(heap, n + 16 + n / 50000); }

// Havok looks for new pairs of things that touch (0x98DF40), tells the game, and then takes the group of the first of them once more from memory, to
// unlock it. The game can have taken that thing out by then. The group is noted down before now; without threads of its own Havok locks nothing at all.
static __thread void* s_group = nullptr;
static void __fastcall GroupLock(void* group, void*, int a) { s_group = group && *(void**)((uint8_t*)group + 0xa8) ? group : nullptr; if (s_group) ((void (__fastcall*)(void*, void*, int))0x9037b0)(group, nullptr, a); }
static void __fastcall GroupUnlock(void* group, void*, int a) {
    if (g_dbgOldFixes) { ((void (__fastcall*)(void*, void*, int))0x9025e0)(group, nullptr, a); return; }
    void* g = s_group; s_group = nullptr; if (g) ((void (__fastcall*)(void*, void*, int))0x9025e0)(g, nullptr, a);
}

// Models wait in a list of the renderer until their points are written into the graphics card's memory (0x878F00, 0x8790C0). A model that goes is taken
// out of it by way of its own buffers (0x876E50) - but bodies, faces and clothes have none of their own, theirs belong to the parts of their skin, which
// others may share: they stayed in the list, and the renderer read their points from memory that had long been given back. The same with the skin itself.
// Only for what is really in the list anybody waits for the renderer here, and not for long: who holds it may be waiting for this very thread. Then it is
// taken out right before the list is worked off.
struct Waiting { uint8_t* data; void* skin; void* part; void* how; uint32_t a, b; void* buffer; uint32_t stream; Waiting* next; };
static CRITICAL_SECTION s_waitCs; static std::unordered_set<void*> s_waiting; static std::vector<void*> s_gone;
static void TakeOut(uint8_t* r, void* const* gone, size_t many) {      // the renderer's two locks are held
    struct Item { Item* next; uint32_t key; Waiting* first; }; struct Map { void* vt; uint32_t size; Item** at; uint32_t count; }* m = (Map*)(r + 0x610);
    if (m->count && m->at) for (uint32_t i = 0; i < m->size; ++i) for (Item *t = m->at[i], *n; t; t = n) {
        n = t->next; for (Waiting** w = &t->first; *w;) { Waiting* x = *w; bool is = false; for (size_t k = 0; k < many; ++k) is |= x->skin == gone[k] || (void*)x->data == gone[k]; if (!is) { w = &x->next; continue; } *w = x->next; Did(B_WAITING); ((void (__cdecl*)(void*, uint32_t))0x89ec10)(x, 0x24); }
        if (!t->first) ((bool (__fastcall*)(void*, void*, uint32_t))0x899cf0)(m, nullptr, t->key);
    }
}
static void NoLongerWaiting(void* gone) {
    uint8_t* r = At<uint8_t*>(0x108f048); if (!r || !gone || g_dbgOldFixes) return; EnterCriticalSection(&s_waitCs); const bool is = s_waiting.count(gone) != 0; LeaveCriticalSection(&s_waitCs); if (!is) return;
    CRITICAL_SECTION *a = (CRITICAL_SECTION*)(r + 0x80), *b = (CRITICAL_SECTION*)(r + 0x100); const DWORD t0 = GetTickCount();
    for (int turn = 0;; ++turn) { if (TryEnterCriticalSection(a)) { if (TryEnterCriticalSection(b)) break; LeaveCriticalSection(a); } if (GetTickCount() - t0 > 60) { EnterCriticalSection(&s_waitCs); s_gone.push_back(gone); LeaveCriticalSection(&s_waitCs); return; } Sleep(turn < 20 ? 0 : 1); }
    TakeOut(r, &gone, 1); LeaveCriticalSection(b); LeaveCriticalSection(a);
}
static bool (__fastcall* o_BodyWaits)(uint8_t*, void*, void*, void*, void*, void*, void*, void*); static bool __fastcall Hk_BodyWaits(uint8_t* r, void* e, void* model, void* data, void* skin, void* how, void* a, void* b) {      // called with both locks held
    EnterCriticalSection(&s_waitCs); s_waiting.insert(data); s_waiting.insert(skin); LeaveCriticalSection(&s_waitCs); return o_BodyWaits(r, e, model, data, skin, how, a, b);
}
static void (__fastcall* o_WorkOff)(uint8_t*); static void __fastcall Hk_WorkOff(uint8_t* r) {
    EnterCriticalSection((CRITICAL_SECTION*)(r + 0x80)); EnterCriticalSection((CRITICAL_SECTION*)(r + 0x100)); EnterCriticalSection(&s_waitCs); std::vector<void*> gone; gone.swap(s_gone); LeaveCriticalSection(&s_waitCs);
    if (!gone.empty()) TakeOut(r, gone.data(), gone.size()); o_WorkOff(r); EnterCriticalSection(&s_waitCs); s_waiting.clear(); LeaveCriticalSection(&s_waitCs);
    LeaveCriticalSection((CRITICAL_SECTION*)(r + 0x100)); LeaveCriticalSection((CRITICAL_SECTION*)(r + 0x80));
}
static void (__fastcall* o_DataGoes)(void*, void*, uint8_t*); static void __fastcall Hk_DataGoes(void* r, void* e, uint8_t* data) { NoLongerWaiting(data); o_DataGoes(r, e, data); }
static void (__fastcall* o_SkinGoes)(void*, void*, void*); static void __fastcall Hk_SkinGoes(void* r, void* e, void* skin) { NoLongerWaiting(skin); o_SkinGoes(r, e, skin); }

// The marks that only the game's editor shows are taken out of each model that is loaded. Which model that is stands in one place in memory for the main
// thread and the loading ones alike (0x106E99C): one took it away while the other was about to use it.
static CRITICAL_SECTION s_markers;
static uint32_t __cdecl TakeMarkersOut(void* node) {
    const auto take = (uint32_t (__cdecl*)(void*))0x478350; if (g_dbgOldFixes) return take(node);
    if (!TryEnterCriticalSection(&s_markers)) { Did(B_MARKERS); EnterCriticalSection(&s_markers); } const uint32_t r = take(node); LeaveCriticalSection(&s_markers); return r;
}

// What somebody is to put on waits in a list until it is loaded, and leaves the list only after he has it on (0x763190). When it is the Pip-Boy,
// putting it on makes the player's things ready anew, and that can go through the same list: it is put on again, and again, until the
// stack is used up and the program is gone without a word. While the list is being worked on, nobody else works on it now.
static void (__fastcall* o_PutOn)(void*, void*, void*);
static void __fastcall Hk_PutOn(void* process, void* e, void* who) {
    static thread_local void* busy = nullptr; if (process && busy == process && !g_dbgOldFixes) { Did(B_DRESSING); return; }
    void* const was = busy; busy = process; o_PutOn(process, e, who); busy = was;
}

// ------------------------------------------------------------------ the game's own memory
// Most of what the game needs comes from one piece of 200 MB, and that fills up after enough places. From then on the game asks Windows for
// each new block, but before each one it goes through all textures and trees and throws away what nobody uses at that moment
// (0x6E2080): places took longer and longer to load, and the textures had to be loaded again. The piece has 255 MB now (one
// block's length has 28 bits: more would not do), and as long as Windows has plenty left, the clearing up is done once in 3 seconds.
volatile LONG g_roomLargest = 0;             // MB, the largest free piece of the address space (main.cpp)
static int (__fastcall* o_Full)(void*, void*, void*, uint32_t, bool*); static volatile LONG s_fullAsked = 0; static volatile DWORD s_fullLast = 0;
static int __fastcall Hk_Full(void* m, void* e, void* heap, uint32_t pass, bool* allow) {
    if (pass == 0 && !g_dbgOldFixes) {
        InterlockedIncrement(&s_fullAsked); const DWORD now = GetTickCount();
        if (s_fullLast && now - s_fullLast < 3000 && g_roomLargest > 300) { *allow = true; Did(B_HEAP); return 1; }
        s_fullLast = now ? now : 1;
    }
    return o_Full(m, e, heap, pass, allow);
}
void HeapEarly() {
    if (!g_cfg.fixCrashes) return;
    static const uint8_t was[5] = {0x68, 0, 0, 0x80, 0x0c}, now[5] = {0x68, 0, 0, 0xf0, 0x0f};
    Mend(0x6e227a, was, now, 5, "The game's memory");
}
void HeapState(char* t, size_t n) {
    const uint8_t* h = At<const uint8_t*>(0x1090a78 + 0x100); uint32_t used = 0, all = 0; if (!h || !ReadMem((uint32_t)(uintptr_t)h + 0x2c, &used, 4) || !ReadMem((uint32_t)(uintptr_t)h + 0x14, &all, 4)) { *t = 0; return; }
    snprintf(t, n, "; the game's own %u MB: %u in use, full %ld times", all >> 20, used >> 20, s_fullAsked);
}

// ------------------------------------------------------------------ asked although not there
// The camera behind the player, shots and the crosshair ask what is in the way by moving a small body through the physics (0x568600), or what is
// where it stands (0x569BF0). While a place is loaded that body is in no world, and Havok takes one for granted: nothing is in the way then.
static bool NoWorld(const uint8_t* w) { const uint8_t* body = w ? *(uint8_t* const*)(w + 8) : nullptr; if (!body || *(void* const*)(body + 8)) return false; if (!s_n[B_NOWORLD]) Log("Something was looked for in the physics while there was no world: nothing found"); Did(B_NOWORLD); return true; }
static void (__fastcall* o_CastBody)(uint8_t*, void*, int, int, int, int); static void __fastcall Hk_CastBody(uint8_t* w, void* e, int a, int b, int c, int d) { if (!NoWorld(w)) o_CastBody(w, e, a, b, c, d); }
static void (__fastcall* o_WhatIsHere)(uint8_t*, void*, int); static void __fastcall Hk_WhatIsHere(uint8_t* w, void* e, int a) { if (!NoWorld(w)) o_WhatIsHere(w, e, a); }
// Who lands outdoors makes the sound of the ground there; that there may be no ground yet was asked two lines before, and here not (0x6C5C5F). And whose
// body is not there yet, or not any more, is asked whether it swims when a movement of his has the sound of a step in it (0x6C56A0).
__attribute__((naked)) static void Ground() { asm volatile("testl %esi, %esi\n jz 1f\n testb $1, 0x24(%esi)\n jnz 2f\n pushl $0x6c5c65\n ret\n 1: lock incl _BugsGround\n 2: pushl $0x6c5ce4\n ret"); }
static void* __fastcall StepsOf(void* who) { void* c = ((void* (__fastcall*)(void*))0x764ea0)(who); if (c) return c; Did(B_STEP); static uint8_t none[0x400] = {}; return none; }
// Something is stolen that belongs to nobody: "what kind is its owner?" (0x70C11F).
__attribute__((naked)) static void Thief() { asm volatile("testl %ebp, %ebp\n jz 1f\n cmpb $8, 4(%ebp)\n jne 2f\n pushl $0x70c125\n ret\n 2: pushl $0x70c145\n ret\n 1: lock incl _BugsThief\n xorl %eax, %eax\n pushl $0x70c180\n ret"); }
// Movements: a set of them whose body is gone is asked whether its parts are still there (0x49CEA0, 0x49CFB0).
static uint8_t* TargetOf(uint8_t* names) { return names ? V<uint8_t* (__fastcall*)(void*)>(names, 0x98)(names) : nullptr; }
static void (__fastcall *o_PartsStill)(uint8_t*), (__fastcall *o_PartsNamed)(uint8_t*);
static void __fastcall Hk_PartsStill(uint8_t* s) { uint8_t* m = *(uint8_t**)(s + 0x40); if (m && !TargetOf(*(uint8_t**)(m + 0x78))) { Did(B_NOBODY); return; } o_PartsStill(s); }
static void __fastcall Hk_PartsNamed(uint8_t* s) { uint8_t* m = *(uint8_t**)(s + 0x40); if (!m || !*(void**)(m + 0x78)) { Did(B_NOBODY); return; } o_PartsNamed(s); }
// "Is this the chair he sits in?", "what did he do last?", asked in a condition about somebody who is far away and has no mind just now.
typedef int (__cdecl* Asked_t)(uint8_t*, void*, void*, double*); static Asked_t o_Asked[3];
template <int K> static int __cdecl Hk_Asked(uint8_t* who, void* a, void* b, double* v) { if (Person(who) && !*(void**)(who + 0x60)) { Did(B_NOMIND); *v = 0; return 1; } return o_Asked[K](who, a, b, v); }

// Two people talk, and one of them is taken out of the world without having been asked to end the conversation: the other one still has him down
// as his partner, in memory that is somebody else's by then, and asks him things when he ends the talk himself (0x6F8060).
static void Partners(uint8_t* pack) {
    if (!pack || (int8_t)pack[0x20] != 28) return;
    for (int off : {0xb0, 0xb4}) { uint8_t*& a = *(uint8_t**)(pack + off); if (a && !Somebody(a)) { if (!s_n[B_PARTNER]) Log("A conversation with somebody who is gone: ended without him"); Did(B_PARTNER); a = nullptr; } }
}
static void (__fastcall* o_EndTalk)(uint8_t*);
static void __fastcall Hk_EndTalk(uint8_t* a) { if (uint8_t* p = *(uint8_t**)(a + 0x60)) if (!g_dbgOldFixes) for (int at : {0x208, 0x228}) Partners(V<uint8_t* (__fastcall*)(void*)>(p, at)(p)); o_EndTalk(a); }
// The window of a conversation keeps who speaks in it. Taken out of the game altogether by a script, he was asked again with the next picture whether he
// still stands there, in memory that was somebody else's by then (0x63F060). The window closes now as it does at the end of a talk, with the player in his
// place for that one picture: the camera goes back to him. And the one who spoke last (0x107AC98) puts his face at rest when his voice ends.
static uint8_t* s_talkOver = nullptr;
static void (__fastcall* o_Forget)(void*, void*, uint8_t*);
static void __fastcall Hk_Forget(void* lists, void* e, uint8_t* who) {
    o_Forget(lists, e, who); if (!who || g_dbgOldFixes) return;
    if (At<uint8_t*>(0x107ac98) == who) { At<uint8_t*>(0x107ac98) = nullptr; Did(B_VOICE); }
    uint8_t* m = At<uint8_t*>(0x1076138); if (!m || *(uint8_t**)(m + 0x80) != who || !Player() || who == Player()) return;
    *(uint8_t**)(m + 0x80) = Player(); s_talkOver = m; if (!s_n[B_SPEAKER]) Log("Who was talking to the player is gone: the conversation ends"); Did(B_SPEAKER);
}
static void (__fastcall* o_TalkWindow)(uint8_t*);
static void __fastcall Hk_TalkWindow(uint8_t* m) {
    if (s_talkOver) {
        uint8_t* p = Player(); const bool mine = s_talkOver == m; s_talkOver = nullptr;
        if (mine && p && *(int*)(m + 0x28) != 4) {
            V<void (__fastcall*)(void*, void*, uint32_t)>(p, 0x278)(p, nullptr, 0); At<uint32_t>(0x107613c) = 0; ((void (__fastcall*)(void*))0x76d210)(p);
            if (uint8_t* w = *(uint8_t**)(p + 0x60)) V<void (__fastcall*)(void*, void*, uint32_t)>(w, 0x648)(w, nullptr, 1);
            if (void* a = At<void*>(0x11790c8)) ((void (__fastcall*)(void*))0xbcf8e0)(a);
            At<uint8_t>(0x107903a) = 0; ((void (__fastcall*)(void*))0xbfc470)(m); *(float*)(m + 0x108) = 1000.f; *(int*)(m + 0x28) = 4;
        }
    }
    o_TalkWindow(m);
}

// ------------------------------------------------------------------ what is seen
// A muzzle flash that is over leaves its light in the scene, turned down to nothing, until the weapon is put away: it takes the place of a real one,
// since only a few lights count for each thing. (fixes.cpp calls this when a flash has been switched on or off.)
void FlashOver(uint8_t* m) {
    uint8_t* l = *(uint8_t**)(m + 0x10); if (m[0] || !l || g_dbgOldFixes || !g_cfg.fixLight) return;
    void* scene = At<void*>(0x116efb8); if (!scene || !((void* (__fastcall*)(void*, void*, void*))0xae1d30)(scene, nullptr, l)) return;
    ((void (__fastcall*)(void*, void*, void*))0xae5ed0)(scene, nullptr, l); Did(B_FLASH);
}
// The hands and the weapon are drawn with the player at (0, 0, 0), but their camera still came from the place on the map, tens of thousands of units
// away from its middle, where numbers go in steps of 0.004 to 0.008: in the sights, some 8 units before the eye, the weapon trembled by some
// points of a 4K picture with every movement. The camera's place is taken from the same skeleton once it has been put at zero (0x6E68B4).
static void __fastcall HandsPlaced(void* root, void*, void* data) {
    ((void (__fastcall*)(void*, void*, void*))0x8264c0)(root, nullptr, data);
    uint8_t *main = At<uint8_t*>(0x107a0d4), *cam = main ? *(uint8_t**)(main + 0xa0) : nullptr, *eye = At<uint8_t*>(0x107ba78); if (!cam || !eye) return;
    float* c = (float*)(cam + 0x8c); const float* w = (const float*)(eye + 0x8c); const float d = std::max({fabsf(w[0] - c[0]), fabsf(w[1] - c[1]), fabsf(w[2] - c[2])});
    if (!(d < 0.05f)) return; s_handsOff = d; if (d > s_handsMost) s_handsMost = d; if (g_dbgOldFixes) return; memcpy(c, w, 12); Did(B_HANDS);
}
// Somebody whose outline is more than three times as large as his kind's measure says got no shadow (0x6E9036; meant for bodies whose limbs have
// flown apart). For small animals a jump is enough: the outline reaches from the ground to where they are, a radroach's shadow went out each time it
// leapt at you. There is room for a leap now, whatever the size.
extern "C" { float BugsLeap = 300.f; }
__attribute__((naked)) static void Outline() { asm volatile("fmull 0xdc8050\n cmpb $0, _g_dbgOldFixes\n jne 1f\n fadds _BugsLeap\n 1: ret"); }
// The picture a person's shadow is made from looks at the place he stands on, and is as wide as he is. Whoever leaps, flies or is thrown is somewhere
// else than his place says: he was cut off at the picture's edge, and of his shadow a corner was left or nothing. The picture follows him now,
// as far as is needed to have him in it (0xB1F4DC the light, 0xB205C2 and 0xB2086A the picture).
static float s_aimOff = 0;
static void* __fastcall ShadowAim(uint8_t* node, void*, const void* name) {
    static uint8_t copy[0x24]; uint8_t* x = ((uint8_t* (__fastcall*)(void*, void*, const void*))0x824a50)(node, nullptr, name);
    const float* b = *(const float* const*)(node + 0x20); if (!x || !b || g_dbgOldFixes) return x;
    const float *at = (const float*)(node + 0x8c), scale = at[3], *mid = (const float*)(x + 0xc), *half = (const float*)(x + 0x18); if (!(scale > 0.01f)) return x;
    float v[3], l = 0; for (int i = 0; i < 3; ++i) { v[i] = b[i] - at[i] - mid[i] * scale; l += v[i] * v[i]; } l = sqrtf(l);
    const float wide = std::min(256.f, std::max(b[3], 1.5f * scale * std::max(half[0], std::max(half[1], half[2])))), off = std::min(l, l + 0.85f * b[3] - wide);
    if (!(off > 1.f) || !(l < 2000.f)) return x;
    memcpy(copy, x, sizeof copy); for (int i = 0; i < 3; ++i) ((float*)(copy + 0xc))[i] += v[i] / l * off / scale; Did(B_AIM); s_aimOff = off; return copy;
}
// And a shadow fades with the distance from the light that is made for it, which stands close above the person and reaches eight times as far as
// he is large: 512 units for people, 160 for a radroach. A leap of 100 units, and the ground was out of its reach. It reaches as far as people's now,
// at least, and further for who is away from his place (0x6E91F8).
static void __fastcall ShadowLight(uint8_t* light, void*, void* lights, float x, float y, float z) {
    s_aimOff = 0; ((void (__fastcall*)(void*, void*, void*, float, float, float))0xb1f4c0)(light, nullptr, lights, x, y, z); uint8_t* l = *(uint8_t**)(light + 0xf8);
    if (!l || g_dbgOldFixes) return; float& reach = *(float*)(l + 0xe0); const float want = std::max(reach, 640.f) + 12.f * s_aimOff; if (want > reach) { reach = want; ++*(uint32_t*)(l + 0xa8); Did(B_SHADOW); }
}

// ------------------------------------------------------------------ what counts
// Whatever has been destroyed is left out by explosions (0x7BF264). That mark can stay on a creature that has come back to life: grenades, mines and
// missiles did nothing to it any more.
extern "C" uint32_t __cdecl BlastFlags(uint8_t* x) { const uint32_t f = *(uint32_t*)(x + 8); if (!(f & 0x800000) || g_dbgOldFixes || !Person(x) || Dead(x)) return f; Did(B_AGAIN); return f & ~0x800000u; }
__attribute__((naked)) static void Blast() { asm volatile("pushl %edx\n pushl %eax\n call _BlastFlags\n addl $4, %esp\n popl %edx\n movl %eax, %ecx\n ret"); }
// A hit in V.A.T.S. is worked out in advance, with the part that is hit and whether it is a critical one. If the projectile has an explosion of its
// own, the hit is afterwards cut down to the bare damage of the projectile (0x71E44B). For the Gauss Rifle the "explosion" is only the push and does
// no damage, so its hits in the head and its criticals counted for nothing.
__attribute__((naked)) static void VatsBlast() {      // (goes on with "is there none": zero)
    asm volatile("movl 0x84(%eax), %eax\n testl %eax, %eax\n jz 1f\n cmpb $0, _g_dbgOldFixes\n jne 2f\n cmpl $0, 0x78(%eax)\n jg 2f\n lock incl _BugsVats\n xorl %eax, %eax\n 1: ret\n 2: orl $1, %eax\n ret");
}

// (tests, on the main thread: each guarded place is given what it must stand)
std::string BugTest(int n) {
    char t[300]; uint8_t* p = Player();
    if (n == 1) { static uint32_t body[16], w[16]; body[2] = 0; w[2] = (uint32_t)(uintptr_t)body; ((void (__fastcall*)(void*, void*, int, int, int, int))0x568600)(w, nullptr, 0, 0, 0, 0); ((void (__fastcall*)(void*, void*, int))0x569bf0)(w, nullptr, 0); return "nothing in the way"; }
    if (n == 2) { void*& mind = *(void**)(p + 0x60); void* was = mind; mind = nullptr; double v[3] = {5, 5, 5}; int r = 0; for (int i = 0; i < 3; ++i) r += ((Asked_t)(uintptr_t)(i == 0 ? 0x50faf0 : i == 1 ? 0x513570 : 0x514740))(p, p, nullptr, &v[i]); mind = was; snprintf(t, sizeof t, "%d answers: %.1f %.1f %.1f", r, v[0], v[1], v[2]); return t; }
    if (n == 3) {      // 100,000 things are let go of within one picture
        const uint32_t before = ToDelete(); uint32_t most = 0; for (int i = 0; i < 100000; ++i) { void* m = ((void* (__cdecl*)(uint32_t))0x89eb90)(0xac); if (!m) return "no memory"; void* o = ((void* (__fastcall*)(void*, void*, int))0x82ea60)(m, nullptr, 0); ((void (__cdecl*)(void*))0x6e3ce0)(o); most = std::max(most, ToDelete()); }
        snprintf(t, sizeof t, "waited before: %u, now %u, at most %u", before, ToDelete(), most); return t; }
    if (n == 4) { void* c = ((void* (__fastcall*)(void*))0x764ea0)(p); const void* s = StepsOf(p); snprintf(t, sizeof t, "his body %p, the steps' %p", c, s); void*& mind = *(void**)(p + 0x60); void* was = mind; mind = nullptr; s = StepsOf(p); mind = was; snprintf(t + strlen(t), 100, ", without a mind %p", s); return t; }
    if (n == 5) { static uint32_t seq[32]; memset(seq, 0, sizeof seq); ((void (__fastcall*)(void*))0x49cfb0)(seq); static void* vt[64]; static uint32_t palette[4], manager[40]; for (void*& f : vt) f = (void*)+[]() -> void* { return nullptr; }; palette[0] = (uint32_t)(uintptr_t)vt; manager[0x78 / 4] = (uint32_t)(uintptr_t)palette; seq[0x40 / 4] = (uint32_t)(uintptr_t)manager; ((void (__fastcall*)(void*))0x49cea0)(seq); return "went on"; }
    if (n == 6) { ((void (__fastcall*)(void*, void*, void*))0x763190)(*(void**)(p + 0x60), nullptr, p); return "dressed"; }
    if (n == 7) {      // the list of textures' own kind of map, with one file in it twice
        static uint32_t map[0x3ea], one[4], two[4]; memset(map, 0, sizeof map); for (uint32_t* e : {one, two}) ((void (__fastcall*)(void*, void*, uint32_t, void*))0x828dd0)(map, nullptr, 0x12340, e);
        void* a = ((void* (__fastcall*)(void*, void*, uint32_t))0x828e30)(map, nullptr, 0x12340); void* b = ((void* (__fastcall*)(void*, void*, uint32_t))0x828e30)(map, nullptr, 0x12340); snprintf(t, sizeof t, "found the %s, then %s", a == two ? "newest" : "wrong one", b ? "an older one" : "nothing"); return t; }
    return "?";
}
void BugsInstall() {
    if (g_cfg.fixCrashes) {
        // Out of doors, when the next squares of land are due while an earlier one is still being read, the main thread waits for that one's task
        // (0x4C1B10): as long as it is running (3) "or done" (5). Meant was "being finished" (4), as everywhere else. Done tasks are put away by the main
        // thread itself, so it waited for ever: the picture stands still while walking, riding a fall or being thrown by an explosion.
        { const uint8_t was[] = {0x83, 0xf8, 5}, now[] = {0x83, 0xf8, 4}; Mend(0x4c1b98, was, now, 3, "Waiting for the land"); }
        InitializeCriticalSection(&s_owners); GameCodeHook((void*)0xaa5240, (void*)&Hk_TellOwners, (void**)&o_TellOwners, "a loaded piece's owners"); GameCodeHook((void*)0xaa5a60, (void*)&Hk_NotWanted, (void**)&o_NotWanted, "a piece that is not wanted");
        GameCodeHook((void*)0x6e3640, (void*)&Hk_CleanUp, (void**)&o_CleanUp, "what waits to be deleted");
        GameCodeHook((void*)0x6e32a0, (void*)&LetGoLater<0>::Hook, (void**)&LetGoLater<0>::orig, "what waits to be deleted"); GameCodeHook((void*)0x6e33e0, (void*)&LetGoLater<1>::Hook, (void**)&LetGoLater<1>::orig, "what waits to be deleted"); GameCodeHook((void*)0x6e3520, (void*)&LetGoLater<2>::Hook, (void**)&LetGoLater<2>::orig, "what waits to be deleted");
        GameCodeHook((void*)0x6e3ce0, (void*)&LetGoLater<3>::Hook, (void**)&LetGoLater<3>::orig, "what waits to be deleted"); GameCodeHook((void*)0x6e3c00, (void*)&LetGoLater<4>::Hook, (void**)&LetGoLater<4>::orig, "what waits to be deleted");
        GameCodeHook((void*)0x424e10, (void*)&Hk_FindLoaded, (void**)&o_FindLoaded, "the search for loaded textures"); GameCodeHook((void*)0x828dd0, (void*)&Hk_EntrySet, (void**)&o_EntrySet, "the list of textures");
        WriteCall(0xbf41d7, 0x86b930, (void*)&FontRoom, "Font files"); WriteCall(0xbfc93a, 0x86b930, (void*)&MenuRoom, "Menu files");
        if (WriteCall(0x98e326, 0x9037b0, (void*)&GroupLock, "New pairs")) WriteCall(0x98e3bf, 0x9025e0, (void*)&GroupUnlock, "New pairs");
        InitializeCriticalSection(&s_waitCs); GameCodeHook((void*)0x877be0, (void*)&Hk_BodyWaits, (void**)&o_BodyWaits, "waiting bodies"); GameCodeHook((void*)0x8790c0, (void*)&Hk_WorkOff, (void**)&o_WorkOff, "waiting models worked off");
        GameCodeHook((void*)0x876e50, (void*)&Hk_DataGoes, (void**)&o_DataGoes, "waiting models"); GameCodeHook((void*)0x872c60, (void*)&Hk_SkinGoes, (void**)&o_SkinGoes, "waiting skins");
        InitializeCriticalSection(&s_markers); WriteCall(0x4253bb, 0x478350, (void*)&TakeMarkersOut, "The editor's markers");
        GameCodeHook((void*)0x763190, (void*)&Hk_PutOn, (void**)&o_PutOn, "what people put on"); GameCodeHook((void*)0x6e2080, (void*)&Hk_Full, (void**)&o_Full, "full memory");
        // Where people set their feet is looked for with rays through the physics (0x8DF210). For somebody who is in no world (his place is being left) the
        // engine saw that there is none, and asked it all the same. The ray hits nothing now, which it is ready for.
        { const uint8_t was[] = {0x33, 0xc0, 0x8b, 0xc8, 0xeb, 0x02, 0x33, 0xc9}, now[] = {0xe9, 0x4c, 0x02, 0, 0, 0x90, 0xeb, 0xf8}; Mend(0x8df59d, was, now, 8, "People's feet"); }
        GameCodeHook((void*)0x568600, (void*)&Hk_CastBody, (void**)&o_CastBody, "what is in the way"); GameCodeHook((void*)0x569bf0, (void*)&Hk_WhatIsHere, (void**)&o_WhatIsHere, "what is in the way");
        { const uint8_t was[] = {0xf6, 0x46, 0x24, 0x01, 0x75, 0x7f}; Go(0x6c5c5f, 0xe9, (void*)&Ground, was, 6, "The sound of landing"); } WriteCall(0x6c56a0, 0x764ea0, (void*)&StepsOf, "The sound of steps");
        { const uint8_t was[] = {0x80, 0x7d, 0x04, 0x08, 0x75, 0x20}; Go(0x70c11f, 0xe9, (void*)&Thief, was, 6, "Stolen from nobody"); }
        GameCodeHook((void*)0x49cea0, (void*)&Hk_PartsStill, (void**)&o_PartsStill, "movements without a body"); GameCodeHook((void*)0x49cfb0, (void*)&Hk_PartsNamed, (void**)&o_PartsNamed, "movements without a body");
        GameCodeHook((void*)0x50faf0, (void*)&Hk_Asked<0>, (void**)&o_Asked[0], "conditions"); GameCodeHook((void*)0x513570, (void*)&Hk_Asked<1>, (void**)&o_Asked[1], "conditions"); GameCodeHook((void*)0x514740, (void*)&Hk_Asked<2>, (void**)&o_Asked[2], "conditions");
        GameCodeHook((void*)0x6f8060, (void*)&Hk_EndTalk, (void**)&o_EndTalk, "the end of a talk"); if (GameCodeHook((void*)0x63f060, (void*)&Hk_TalkWindow, (void**)&o_TalkWindow, "the window of a talk")) GameCodeHook((void*)0x791ca0, (void*)&Hk_Forget, (void**)&o_Forget, "who is gone");
    }
    WriteCall(0x6e68b4, 0x8264c0, (void*)&HandsPlaced, "The hands' camera");
    { const uint8_t was[] = {0xdc, 0x0d, 0x50, 0x80, 0xdc, 0x00}; Go(0x6e9036, 0xe8, (void*)&Outline, was, 6, "Shadows of who leaps"); }
    for (uint32_t at : {0xb1f4dcu, 0xb205c2u, 0xb2086au}) WriteCall(at, 0x824a50, (void*)&ShadowAim, "Shadows of who leaps");
    WriteCall(0x6e91f8, 0xb1f4c0, (void*)&ShadowLight, "Shadows of who leaps");
    if (!g_cfg.fixData) return;
    { const uint8_t was[] = {0x8b, 0x40, 0x08, 0x8b, 0xc8}; Go(0x7bf264, 0xe8, (void*)&Blast, was, 5, "Explosions"); }
    // What a creature's resistance is raised or lowered by (chems, poisons, scripts) counted twice: the function that stands for a person's armour
    // (0x729C90) gave the sum of everything, and the rest was added to it again. 20 more were 40.
    { const uint8_t was[] = {0x8b, 0x87, 0x9c, 0, 0, 0, 0x8b, 0x50, 0x18, 0x56, 0x8d, 0xb7, 0x9c, 0, 0}, now[] = {0xd9, 0x44, 0x24, 0x08, 0xd9, 0x97, 0xa4, 0x01, 0, 0, 0x5f, 0x83, 0xc4, 0x10, 0xc3}; Mend(0x729ce1, was, now, 15, "Creatures' resistance"); }
    { const uint8_t was[] = {0x83, 0xb8, 0x84, 0, 0, 0, 0}; Go(0x71e44b, 0xe8, (void*)&VatsBlast, was, 7, "Hits in V.A.T.S."); }
}
