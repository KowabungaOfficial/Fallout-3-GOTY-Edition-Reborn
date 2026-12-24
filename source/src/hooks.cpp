// Small hooking helpers: import table hooks, vtable hooks, signature scans
#include "common.h"
#include <ctype.h>
#include <MinHook.h>

bool WriteMem(void* dst, const void* src, size_t len) {
    DWORD old;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(dst, src, len);
    VirtualProtect(dst, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    return true;
}

bool IatHook(HMODULE mod, const char* dll, const char* func, void* hook, void** orig) {
    if (!mod) return false;
    auto base = (uint8_t*)mod;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp((const char*)(base + imp->Name), dll)) continue;
        auto thunk = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        auto name = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        for (; name->u1.AddressOfData; ++name, ++thunk) {
            if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + name->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, func)) continue;
            void* cur = (void*)thunk->u1.Function;
            if (cur == hook) return true;          // already installed
            if (orig) *orig = cur;
            uintptr_t v = (uintptr_t)hook;
            return WriteMem(&thunk->u1.Function, &v, sizeof(v));
        }
    }
    return false;
}

void* VtableHook(void* obj, int index, void* hook) {
    if ((*(void***)obj)[index] == hook) return nullptr;     // already in place (the game makes more than one Direct3D object)
    void** vt = *(void***)obj;
    void* orig = vt[index];
    if (orig == hook) return nullptr;
    WriteMem(&vt[index], &hook, sizeof(void*));
    return orig;
}

// "AA BB ?? CC" style pattern, searched in the executable sections of a module.
uint8_t* PatternScan(HMODULE mod, const char* pattern, uint8_t* start) {
    std::vector<int> pat;
    for (const char* p = pattern; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (*p == '?') { pat.push_back(-1); while (*p == '?') ++p; continue; }
        pat.push_back((int)strtoul(p, nullptr, 16));
        p += 2;
    }
    auto base = (uint8_t*)mod;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* b = base + sec->VirtualAddress;
        uint8_t* e = b + sec->Misc.VirtualSize - pat.size();
        uint8_t* s = (start && start >= b && start < e) ? start : (start && start >= e ? e : b);
        for (uint8_t* q = s; q < e; ++q) {
            size_t k = 0;
            for (; k < pat.size(); ++k) if (pat[k] >= 0 && q[k] != pat[k]) break;
            if (k == pat.size()) return q;
        }
    }
    return nullptr;
}

// ------------------------------------------------------------------ hooks outside Fallout3.exe
// System functions are hooked inside the system DLLs, the game's own with GameCodeHook.
static bool InGameImage(void* p) {
    auto base = (uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    return (uint8_t*)p >= base && (uint8_t*)p < base + nt->OptionalHeader.SizeOfImage;
}

bool InGameCode(void* p) { return InGameImage(p); }

static bool MhReady() {
    static int state = 0;   // 0 not tried, 1 ok, -1 failed
    if (!state) state = MH_Initialize() == MH_OK ? 1 : -1;
    return state > 0;
}

// MinHook looks at every thread of the whole system each time a hook goes in (about 10 ms): at the start they go in together.
static bool s_together = false;
static MH_STATUS PutIn(void* target) { return s_together ? MH_QueueEnableHook(target) : MH_EnableHook(target); }
void HooksTogether(bool on) {
    if (on == s_together) return;
    s_together = on; if (on) return;
    const MH_STATUS st = MH_ApplyQueued(); if (st != MH_OK && st != MH_ERROR_NOT_INITIALIZED) Log("The hooks could not go in (%s)", MH_StatusToString(st));
}

bool CodeHook(void* target, void* detour, void** orig, const char* what) {
    if (!target || !MhReady()) return false;
    if (InGameImage(target)) { Log("Refusing to hook %s inside Fallout3.exe", what); return false; }
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st == MH_ERROR_ALREADY_CREATED) return true;
    if (st == MH_OK) st = PutIn(target);
    if (st != MH_OK) { Log("Could not hook %s (%s)", what, MH_StatusToString(st)); return false; }
    return true;
}

// The first instructions of a hooked function are carried out from a copy.
static uint32_t s_copies[1024]; static int s_copyN = 0;
bool InCopy(uint32_t a) { for (int i = 0; i < s_copyN; ++i) if (a >= s_copies[i] && a < s_copies[i] + 0x20) return true; return false; }

// A hook on a function of Fallout3.exe itself (this game's Fallout3.exe allows it; every target is checked first by the caller).
bool GameCodeHook(void* target, void* detour, void** orig, const char* what) {
    if (!target || !InGameImage(target) || !MhReady()) return false;
    MH_STATUS st = MH_CreateHook(target, detour, orig);
    if (st == MH_OK) st = PutIn(target);
    if (st != MH_OK) { Log("Could not hook %s (%s)", what, MH_StatusToString(st)); return false; }
    if (orig && s_copyN < 1024) s_copies[s_copyN++] = (uint32_t)(uintptr_t)*orig;
    return true;
}

bool ApiHook(const wchar_t* dll, const char* func, void* detour, void** orig) {
    HMODULE m = GetModuleHandleW(dll);
    if (!m) m = LoadLibraryW(dll);
    void* p = m ? (void*)GetProcAddress(m, func) : nullptr;
    if (!p) { Log("%ls!%s not found", dll, func); return false; }
    return CodeHook(p, detour, orig, func);
}

bool ApiUnhook(const wchar_t* dll, const char* func) {
    HMODULE m = GetModuleHandleW(dll);
    void* p = m ? (void*)GetProcAddress(m, func) : nullptr;
    return p && MH_DisableHook(p) == MH_OK;
}
