// The engine keeps small pieces of memory (8 to 512 bytes) in pools, one for each size, and the free ones of a pool in a chain
// whose links are written into the pieces themselves (MemoryPool, 0x86D7D0 and 0x86D930). When a piece is given back twice, or
// somebody still writes to one that he has given back, the chain is broken, and the next one who asks for memory of that size
// brings the game down, a long way from the mistake. (sync.cpp is about the one that was found.)
// Here each link is looked at before it is followed. If it leads out of the pool, or the first piece has one before it, the rest of
// the chain is given up: the pool takes fresh memory instead, and the game goes on.
#include "common.h"
static volatile LONG s_broken = 0; void TrackStory(const uint8_t* pool, const uint8_t* p);      // guard.cpp, for tests
extern "C" __attribute__((used)) void __cdecl PoolBroken(uint32_t* pool, const uint32_t* piece) {      // the pool is locked
    const LONG n = InterlockedIncrement(&s_broken); const uint32_t size = pool[16];
    if (n <= 20) { char t[200] = ""; int k = 0; for (uint32_t i = 0; i < size / 4 && i < 12; ++i) k += snprintf(t + k, sizeof t - k, " %08X", piece[i]); Log("Memory: a broken link among the free pieces of %u bytes (%u of them given up), thread %lu, at %p:%s", size, pool[21], GetCurrentThreadId(), piece, t); }
    if (g_cfg.dbgRemote && n <= 20) { TrackStory((const uint8_t*)pool, (const uint8_t*)piece); }
    pool[2] = 0; pool[21] = 0;                                           // no free pieces: the pool takes a new page
}
// at 0x86D8CE, in Allocate: esi the pool, ebx its lock; the first free piece and the link to the next one
extern "C" { __attribute__((used)) uint32_t g_poolGo[3] = {0x86d8d7, 0x86d90d, 0x86d7ea}; }     // take it; none there; ask again
extern "C" __attribute__((naked)) void PoolStub() {
    __asm__ volatile(
        "mov 8(%esi), %eax\n\t xor %edi, %edi\n\t test %eax, %eax\n\t je 1f\n\t"
        "cmpl $0, (%eax)\n\t jne 3f\n\t"                  // the first one has none before it
        "mov 4(%eax), %ecx\n\t test %ecx, %ecx\n\t je 2f\n\t"
        "test $3, %cl\n\t jne 3f\n\t"
        "mov %ecx, %edx\n\t sub 4(%esi), %edx\n\t cmp 0x50(%esi), %edx\n\t jae 3f\n\t"
        "2: jmp *_g_poolGo\n\t"
        "1: jmp *_g_poolGo+4\n\t"
        "3: push %eax\n\t push %esi\n\t call _PoolBroken\n\t add $8, %esp\n\t"
        "jmp *_g_poolGo+8");
}
void PoolInstall() {
    static const uint8_t was[7] = {0x8b, 0x46, 0x08, 0x33, 0xff, 0x85, 0xc0}; uint8_t* at = (uint8_t*)0x86d8ce;
    if (memcmp(at, was, 7)) { Log("Memory pools: the code is not what it should be, left alone"); return; }
    uint8_t now[7] = {0xe9, 0, 0, 0, 0, 0x90, 0x90}; const int32_t rel = (int32_t)((uint8_t*)&PoolStub - (at + 5)); memcpy(now + 1, &rel, 4); WriteMem(at, now, 7);
}
// for tests: breaks the first link of the pool for this size, as in the crash
void PoolBreak(FILE* f, uint32_t size, uint32_t link) {
    uint32_t* p = *(uint32_t**)(uintptr_t)(0x1090fe0 + size); if (!p) { fprintf(f, "no pool\n"); return; }
    ((void (__thiscall*)(void*, const char*))0x409a80)(p + 8, "test"); uint32_t* first = (uint32_t*)(uintptr_t)p[2]; const uint32_t was = first ? first[1] : 0, free_ = p[21]; if (first && link) first[1] = link;
    if (--p[9] == 0) InterlockedExchange((LONG*)(p + 8), 0);
    fprintf(f, "%u free, the first link %08X, broken so far %ld\n", free_, was, s_broken);
}
