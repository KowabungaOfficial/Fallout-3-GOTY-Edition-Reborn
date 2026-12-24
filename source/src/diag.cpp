// Diagnostics written to Fallout3Reborn.log: crashes, early exits, error boxes, DLLs the game loads.
#include "common.h"
#include <psapi.h>

static int s_exceptions = 0;

static void DescribeAddress(void* a, char* out, size_t n) {
    HMODULE m = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)a, &m) && m) {
        char name[MAX_PATH]; GetModuleFileNameA(m, name, MAX_PATH);
        const char* b = strrchr(name, '\\');
        snprintf(out, n, "%s+0x%X", b ? b + 1 : name, (unsigned)((uint8_t*)a - (uint8_t*)m));
    } else snprintf(out, n, "%p", a);
}

void (*g_crashMore)(const CONTEXT*) = nullptr;       // for tests (heap.cpp): whose memory it was
void CrashReport(EXCEPTION_POINTERS* ep, const char* what) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    char where[300]; DescribeAddress(ep->ExceptionRecord->ExceptionAddress, where, sizeof(where));
    CONTEXT* c = ep->ContextRecord;
    Log("%s 0x%08lX at %s (info %p %p) eax=%08lX ebx=%08lX ecx=%08lX edx=%08lX esi=%08lX edi=%08lX ebp=%08lX esp=%08lX",
        what, code, where,
        ep->ExceptionRecord->NumberParameters > 0 ? (void*)ep->ExceptionRecord->ExceptionInformation[0] : nullptr,
        ep->ExceptionRecord->NumberParameters > 1 ? (void*)ep->ExceptionRecord->ExceptionInformation[1] : nullptr,
        c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    // return addresses from the stack: places in code right after a call
    static const uint32_t kMain = 0x108f048; uint32_t ren = 0, st[3] = {}; if (ReadMem(kMain, &ren, 4) && ren) { ReadMem(ren + 0x200, &st[0], 4); ReadMem(ren + 0x208, &st[1], 4); ReadMem(ren + 0x80 + 0xc, &st[2], 4); }
    Log("    thread %lu, the window's %lu; renderer: frame %u, target %u, held by %u", GetCurrentThreadId(), g_hwnd ? GetWindowThreadProcessId(g_hwnd, nullptr) : 0, st[0], st[1] & 0xff, st[2]);
    int shown = 0; char line[1400] = ""; size_t len = 0;
    for (int i = 0; i < 1500 && shown < 28; ++i) {
        uint32_t v = 0; uint8_t k[7]; if (!ReadMem(c->Esp + 4 * i, &v, 4)) break;
        MEMORY_BASIC_INFORMATION mi; if (v < 0x10000 || !VirtualQuery((void*)(uintptr_t)v, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) || !ReadMem(v - 7, k, 7)) continue;
        const bool call = k[2] == 0xe8 || (k[1] == 0xff && (k[2] & 0x38) == 0x10) || (k[4] == 0xff && (k[5] & 0x38) == 0x10) || (k[5] == 0xff && (k[6] & 0x38) == 0x10) || (k[3] == 0xff && (k[4] & 0x38) == 0x10) || (k[0] == 0xff && (k[1] & 0x38) == 0x10);
        if (!call) continue;
        char w[300]; DescribeAddress((void*)(uintptr_t)v, w, sizeof(w)); if (!strncmp(w, "Fallout3.exe+", 13)) snprintf(w, sizeof w, "%06X", v);
        len += snprintf(line + len, sizeof line - len, " %s", w); ++shown; if (len > sizeof line - 80) break;
    }
    Log("    stack:%s", line); if (g_crashMore) g_crashMore(c);
}
static LONG CALLBACK VectoredHandler(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    // only real faults; ignore C++ exceptions, debugger messages and thread naming
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_PRIV_INSTRUCTION && code != 0xC0000409 /*stack buffer overrun*/ && code != 0xC0000374 /*heap*/ && code != 0xC0000602 /*fail fast*/)
        return EXCEPTION_CONTINUE_SEARCH;
    if (s_exceptions++ < 12) CrashReport(ep, "EXCEPTION");
    return EXCEPTION_CONTINUE_SEARCH;
}

typedef void (WINAPI* ExitProcess_t)(UINT);
typedef BOOL (WINAPI* TerminateProcess_t)(HANDLE, UINT);
typedef int  (WINAPI* MessageBoxA_t)(HWND, LPCSTR, LPCSTR, UINT);
typedef HMODULE (WINAPI* LoadLibraryW_t)(LPCWSTR);
static ExitProcess_t o_ExitProcess;
static TerminateProcess_t o_TerminateProcess;
static MessageBoxA_t o_MessageBoxA;
static LoadLibraryW_t o_LoadLibraryW;

static void WINAPI Hk_ExitProcess(UINT code) {
    char w[300]; DescribeAddress(__builtin_return_address(0), w, sizeof(w));
    Log("Game called ExitProcess(%u) from %s", code, w);
    o_ExitProcess(code);
}
static BOOL WINAPI Hk_TerminateProcess(HANDLE h, UINT code) {
    if (h == GetCurrentProcess() || GetProcessId(h) == GetCurrentProcessId()) {
        char w[300]; DescribeAddress(__builtin_return_address(0), w, sizeof(w));
        Log("Game called TerminateProcess(self, %u) from %s", code, w);
    }
    return o_TerminateProcess(h, code);
}
static void LogStack(DWORD* sp, int max) {
    int shown = 0;
    for (int i = 0; i < 1024 && shown < max; ++i) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(sp + i, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) break;
        DWORD v = sp[i];
        MEMORY_BASIC_INFORMATION mi;
        if (VirtualQuery((void*)v, &mi, sizeof(mi)) && (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE))) {
            char w[300]; DescribeAddress((void*)v, w, sizeof(w));
            Log("    stack: %s", w);
            ++shown;
        }
    }
}

void LogStackHere(int max) { LogStack((DWORD*)__builtin_frame_address(0), max); }
static int WINAPI Hk_MessageBoxA(HWND w, LPCSTR text, LPCSTR cap, UINT t) {
    Log("Game message box (thread %lu): [%s] %s", GetCurrentThreadId(), cap ? cap : "", text ? text : "");
    LogStack((DWORD*)__builtin_frame_address(0), 24);
    return o_MessageBoxA(w, text, cap, t);
}
static HMODULE WINAPI Hk_LoadLibraryW(LPCWSTR n) {
    void* from = __builtin_return_address(0);
    HMODULE m = o_LoadLibraryW(n);
    if (InGameCode(from)) Log("LoadLibraryW(%ls) -> %p", n ? n : L"", m);
    return m;
}

void RescueInstall();
void DiagInstall() {
    static bool done = false;
    if (done) return;
    done = true;
    AddVectoredExceptionHandler(1, VectoredHandler); RescueInstall();
    ApiHook(L"kernel32.dll", "ExitProcess", (void*)&Hk_ExitProcess, (void**)&o_ExitProcess);
    ApiHook(L"kernel32.dll", "TerminateProcess", (void*)&Hk_TerminateProcess, (void**)&o_TerminateProcess);
    ApiHook(L"user32.dll", "MessageBoxA", (void*)&Hk_MessageBoxA, (void**)&o_MessageBoxA);
    ApiHook(L"kernel32.dll", "LoadLibraryW", (void*)&Hk_LoadLibraryW, (void**)&o_LoadLibraryW);
    Log("Diagnostics installed");
}
