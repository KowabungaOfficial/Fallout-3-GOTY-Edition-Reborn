// Fallout 3 GOTY Edition Reborn - d3d9.dll proxy entry point
#include "common.h"
#include <stdio.h>
#include <stdarg.h>
#include <algorithm>

std::wstring g_gameDir, g_modDir;
bool g_isGame = false;
bool g_usingDxvk = false;
const char* g_rendererNote = "";

static HMODULE s_self = nullptr;
static bool g_passthrough = false;
static HMODULE s_real = nullptr;
static CRITICAL_SECTION s_logLock;
static FILE* s_log = nullptr;

void Log(const char* fmt, ...) {
    if (!s_log) return;
    EnterCriticalSection(&s_logLock);
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(s_log, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(s_log, fmt, ap); va_end(ap);
    fputc('\n', s_log);
    fflush(s_log);
    LeaveCriticalSection(&s_logLock);
}

// Fallout3.exe gets the mod. The launcher and the G.E.C.K. load d3d9.dll from this folder too: they are passed through.
static bool DetectGame() {
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* n = wcsrchr(exe, L'\\'); n = n ? n + 1 : exe;
    if (!_wcsicmp(n, L"FalloutLauncher.exe") || !_wcsicmp(n, L"GECK.exe")) return false;
    // version 1.7.0.3 (GOG, and Steam or Epic after the Anniversary Patcher): the call WinMain makes after it read the
    // settings, and the Settings menu's version text
    MEMORY_BASIC_INFORMATION mbi;
    const uint8_t* at = (const uint8_t*)0x6ee5ba;
    if ((uint32_t)(uintptr_t)GetModuleHandleW(nullptr) != 0x400000 || !VirtualQuery(at, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    return !memcmp(at, "\xE8\x21\x19\xDA\xFF", 5);
}

// Is Fallout3.exe on the disk the version the mod is for (the same test as above, in the file)?
static bool GameFileOk() {
    FILE* f = _wfopen((g_gameDir + L"Fallout3.exe").c_str(), L"rb"); if (!f) return false;
    bool ok = false; static uint8_t h[4096];
    if (fread(h, 1, sizeof(h), f) == sizeof(h)) {
        const IMAGE_NT_HEADERS32* nt = (const IMAGE_NT_HEADERS32*)(h + std::min<DWORD>(((IMAGE_DOS_HEADER*)h)->e_lfanew, 2048)); const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections && i < 16; ++i) if (0x2ee5ba >= s[i].VirtualAddress && 0x2ee5ba < s[i].VirtualAddress + s[i].SizeOfRawData) {
            uint8_t c[5]; ok = nt->OptionalHeader.ImageBase == 0x400000 && !fseek(f, 0x2ee5ba - s[i].VirtualAddress + s[i].PointerToRawData, SEEK_SET) && fread(c, 1, 5, f) == 5 && !memcmp(c, "\xE8\x21\x19\xDA\xFF", 5);
        }
    }
    fclose(f); return ok;
}
// The launcher with its "Play" is not needed: the game's Settings have all of it. It loads this file right after it has made its
// window; the game is started instead and the launcher ends. Shift held down, or "Skip Launcher" off, opens it as ever.
static BOOL CALLBACK HideWindow(HWND w, LPARAM) { ShowWindow(w, SW_HIDE); return TRUE; }
static void SkipLauncher() {
    if (GetEnvironmentVariableW(L"F3R_LAUNCHED", nullptr, 0) || GetAsyncKeyState(VK_SHIFT) < 0) return;      // (the game itself has called for it)
    if (!GetPrivateProfileIntW(L"Fixes", L"skipLauncher", 1, (g_modDir + L"Fallout3Reborn.ini").c_str()) || !GameFileOk()) return;
    EnumThreadWindows(GetCurrentThreadId(), &HideWindow, 0);
    if (HWND w = FindWindowA("Fallout3", nullptr)) {       // it is running already: that one comes to the front (a second one only says "already an instance")
        if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
        SetForegroundWindow(w); TerminateProcess(GetCurrentProcess(), 0);
    }
    std::wstring exe = g_gameDir + L"Fallout3.exe", cmd = L"\"" + exe + L"\""; STARTUPINFOW si = {}; si.cb = sizeof(si); PROCESS_INFORMATION pi = {};
    SetEnvironmentVariableW(L"F3R_LAUNCHED", L"1");
    SetEnvironmentVariableW(L"F3R_FRONT", L"1");           // Windows gives the front to a program started by hand, not to the one that one starts
    if (CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, g_gameDir.c_str(), &si, &pi)) { AllowSetForegroundWindow(pi.dwProcessId); TerminateProcess(GetCurrentProcess(), 0); }
    SetEnvironmentVariableW(L"F3R_LAUNCHED", nullptr);
}

// Is there a graphics driver DXVK can use (Vulkan 1.3)? Without one DXVK ends the whole program, so it is asked first.
// The few parts of Vulkan's interface this takes are written out here.
static bool VulkanWorks() {
    struct AppInfo { int type; const void* next; const char* app; uint32_t appV; const char* eng; uint32_t engV, api; };
    struct CreateInfo { int type; const void* next; uint32_t flags; const AppInfo* app; uint32_t layers; const char* const* layerNames; uint32_t exts; const char* const* extNames; };
    typedef int (WINAPI* Create)(const CreateInfo*, const void*, void**); typedef void (WINAPI* Destroy)(void*, const void*);
    typedef void* (WINAPI* GetProc)(void*, const char*); typedef int (WINAPI* Enum)(void*, uint32_t*, void**); typedef void (WINAPI* Props)(void*, uint32_t*);
    HMODULE m = LoadLibraryW(L"vulkan-1.dll"); if (!m) { Log("No Vulkan on this system (vulkan-1.dll)"); return false; }
    auto get = (GetProc)GetProcAddress(m, "vkGetInstanceProcAddr"); auto create = get ? (Create)get(nullptr, "vkCreateInstance") : nullptr;
    if (!create) return false;
    AppInfo a = {0, nullptr, "Fallout 3", 0, "", 0, (1u << 22) | (3u << 12)}; CreateInfo c = {1, nullptr, 0, &a, 0, nullptr, 0, nullptr}; void* inst = nullptr;
    const int r = create(&c, nullptr, &inst); if (r || !inst) { Log("No Vulkan driver (vkCreateInstance: %d)", r); return false; }
    auto destroy = (Destroy)get(inst, "vkDestroyInstance"); auto en = (Enum)get(inst, "vkEnumeratePhysicalDevices"); auto props = (Props)get(inst, "vkGetPhysicalDeviceProperties");
    uint32_t n = 8, best = 0; void* dev[8] = {}; if (en && props && en(inst, &n, dev) >= 0) for (uint32_t i = 0; i < n && i < 8; ++i) {
        static uint32_t p[1024]; props(dev[i], p);                // apiVersion, driverVersion, vendorID, deviceID, deviceType, ...
        if (p[4] != 4 && p[0] > best) best = p[0];                // (not a processor drawing in software)
    }
    if (destroy) destroy(inst, nullptr);
    if (best < ((1u << 22) | (3u << 12))) { Log("The graphics driver has Vulkan %u.%u, DXVK needs 1.3", best >> 22, (best >> 12) & 1023); return false; }
    return true;
}
// A start with Vulkan that never got to a picture: DirectX 9 the next time.
static std::wstring VulkanMark() { return g_modDir + L"vulkan-start.tmp"; }
void RendererShowsPictures() { static bool done = false; if (!done) { done = true; if (g_usingDxvk) DeleteFileW(VulkanMark().c_str()); } }

static void LoadReal() {
    if (s_real) return;
    bool vulkan = g_isGame && g_cfg.renderer == R_VULKAN;
    if (vulkan && GetFileAttributesW(VulkanMark().c_str()) != INVALID_FILE_ATTRIBUTES) {
        Log("The last start with Vulkan did not get to a picture: DirectX 9 this time"); DeleteFileW(VulkanMark().c_str());
        vulkan = false; g_rendererNote = "DirectX 9 (Vulkan failed last time)";
    } else if (vulkan && !VulkanWorks()) { vulkan = false; g_rendererNote = "DirectX 9 (no Vulkan 1.3 driver)"; }
    if (vulkan) {
        if (FILE* f = _wfopen(VulkanMark().c_str(), L"wb")) fclose(f);
        WriteDxvkConf();
        std::wstring conf = g_modDir + L"dxvk.conf";
        std::wstring logs = g_modDir + L"logs";
        CreateDirectoryW(logs.c_str(), nullptr);
        SetEnvironmentVariableW(L"DXVK_CONFIG_FILE", conf.c_str());
        SetEnvironmentVariableW(L"DXVK_LOG_PATH", logs.c_str());
        SetEnvironmentVariableW(L"DXVK_LOG_LEVEL", g_cfg.dbgPerf ? L"info" : L"warn");
        // A restart from the menu hands its environment on: what was set here for an earlier run goes again.
        if (!g_cfg.dxvkHud && GetEnvironmentVariableW(L"F3R_HUD", nullptr, 0)) SetEnvironmentVariableW(L"DXVK_HUD", nullptr);
        SetEnvironmentVariableW(L"F3R_HUD", g_cfg.dxvkHud ? L"1" : nullptr);
        if (g_cfg.dxvkHud) SetEnvironmentVariableW(L"DXVK_HUD", g_cfg.dxvkHud == 2 ? L"fps,frametimes,gpuload,memory,allocations,drawcalls,submissions,pipelines,compiler"
                                                                              : L"devinfo,fps,frametimes,gpuload,memory,api");
        std::wstring p = g_modDir + L"dxvk\\d3d9.dll";
        s_real = LoadLibraryW(p.c_str());
        if (s_real) {
            g_usingDxvk = true;
            g_rendererNote = "Vulkan (DXVK)";
            Log("Loaded DXVK from %ls", p.c_str());
        } else {
            Log("DXVK could not be loaded (error %lu), falling back to DirectX 9", GetLastError());
            g_rendererNote = "DirectX 9 (DXVK failed to load)";
        }
    }
    if (!s_real) {
        wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
        std::wstring p = std::wstring(sys) + L"\\d3d9.dll";
        s_real = LoadLibraryW(p.c_str());
        g_usingDxvk = false;
        if (!*g_rendererNote) g_rendererNote = "DirectX 9";
        Log("Loaded system d3d9: %ls (%p)", p.c_str(), s_real);
    }
}

static FARPROC Real(const char* name) {
    LoadReal();
    return s_real ? GetProcAddress(s_real, name) : nullptr;
}

IDirect3D9* WINAPI RealCreate9(UINT sdk) {
    typedef IDirect3D9* (WINAPI* fn)(UINT);
    auto f = (fn)Real("Direct3DCreate9");
    IDirect3D9* d = f ? f(sdk) : nullptr;
    if (!d && g_usingDxvk) {
        // No Vulkan driver: switch to the system DirectX 9 runtime for this session.
        Log("DXVK Direct3DCreate9 failed (no Vulkan 1.3 driver?), falling back to DirectX 9");
        s_real = nullptr; g_usingDxvk = false; g_rendererNote = "DirectX 9 (no Vulkan driver)";
        int keep = g_cfg.renderer; g_cfg.renderer = R_D3D9; LoadReal(); g_cfg.renderer = keep;
        f = (fn)Real("Direct3DCreate9");
        d = f ? f(sdk) : nullptr;
    }
    return d;
}

// ------------------------------------------------------------------ exports
extern "C" {
IDirect3D9* WINAPI Proxy_Direct3DCreate9(UINT sdk) {
    if (!g_isGame) return RealCreate9(sdk);
    IDirect3D9* d = RealCreate9(sdk);
    Log("Direct3DCreate9(%u) -> %p via %s", sdk, d, g_rendererNote);
    if (d) HookD3D9(d);
    return d;
}
HRESULT WINAPI Proxy_Direct3DCreate9Ex(UINT sdk, IDirect3D9Ex** out) {
    typedef HRESULT (WINAPI* fn)(UINT, IDirect3D9Ex**);
    auto f = (fn)Real("Direct3DCreate9Ex");
    return f ? f(sdk, out) : D3DERR_NOTAVAILABLE;
}
int WINAPI Proxy_D3DPERF_BeginEvent(D3DCOLOR c, LPCWSTR n) {
    typedef int (WINAPI* fn)(D3DCOLOR, LPCWSTR); static auto f = (fn)Real("D3DPERF_BeginEvent"); return f ? f(c, n) : 0; }
int WINAPI Proxy_D3DPERF_EndEvent() {
    typedef int (WINAPI* fn)(); static auto f = (fn)Real("D3DPERF_EndEvent"); return f ? f() : 0; }
DWORD WINAPI Proxy_D3DPERF_GetStatus() {
    typedef DWORD (WINAPI* fn)(); static auto f = (fn)Real("D3DPERF_GetStatus"); return f ? f() : 0; }
BOOL WINAPI Proxy_D3DPERF_QueryRepeatFrame() {
    typedef BOOL (WINAPI* fn)(); static auto f = (fn)Real("D3DPERF_QueryRepeatFrame"); return f ? f() : FALSE; }
void WINAPI Proxy_D3DPERF_SetMarker(D3DCOLOR c, LPCWSTR n) {
    typedef void (WINAPI* fn)(D3DCOLOR, LPCWSTR); static auto f = (fn)Real("D3DPERF_SetMarker"); if (f) f(c, n); }
void WINAPI Proxy_D3DPERF_SetOptions(DWORD o) {
    typedef void (WINAPI* fn)(DWORD); static auto f = (fn)Real("D3DPERF_SetOptions"); if (f) f(o); }
void WINAPI Proxy_D3DPERF_SetRegion(D3DCOLOR c, LPCWSTR n) {
    typedef void (WINAPI* fn)(D3DCOLOR, LPCWSTR); static auto f = (fn)Real("D3DPERF_SetRegion"); if (f) f(c, n); }
void* WINAPI Proxy_Direct3DShaderValidatorCreate9() {
    typedef void* (WINAPI* fn)(); auto f = (fn)Real("Direct3DShaderValidatorCreate9"); return f ? f() : nullptr; }
void WINAPI Proxy_Direct3D9EnableMaximizedWindowedModeShim(UINT a) {
    typedef void (WINAPI* fn)(UINT); auto f = (fn)Real("Direct3D9EnableMaximizedWindowedModeShim"); if (f) f(a); }
}

// The game is a 32-bit program: with the 4GB flag it gets 4 GB of address space, without it 2 GB. This logs
// how much of it is in use (every 30 s and whenever a new peak is reached), to see how close 4K gets.
static DWORD WINAPI MemoryWatch(LPVOID) {
    uint64_t peak = 0; DWORD last = 0;
    for (;;) {
        Sleep(5000);
        MEMORYSTATUSEX ms = {}; ms.dwLength = sizeof(ms);
        if (!GlobalMemoryStatusEx(&ms)) continue;
        uint64_t used = ms.ullTotalVirtual - ms.ullAvailVirtual;
        // largest free block: what a big allocation (a texture, a level) can still get
        uint64_t largest = 0;
        MEMORY_BASIC_INFORMATION mbi;
        for (uint8_t* p = nullptr; VirtualQuery(p, &mbi, sizeof(mbi)); p = (uint8_t*)mbi.BaseAddress + mbi.RegionSize) {
            if (mbi.State == MEM_FREE && mbi.RegionSize > largest) largest = mbi.RegionSize;
            if ((uintptr_t)p + mbi.RegionSize < (uintptr_t)p) break;
        }
        { extern volatile LONG g_roomLargest; g_roomLargest = (LONG)(largest >> 20); }
        bool newPeak = used > peak + (64ull << 20);
        if (used > peak) peak = used;
        DWORD now = GetTickCount();
        if (newPeak || now - last > 30000) {
            last = now;
            char own[160]; void HeapState(char*, size_t); HeapState(own, sizeof own);
            Log("Memory: %llu MB of %llu MB address space in use (peak %llu MB), largest free block %llu MB%s",
                used >> 20, ms.ullTotalVirtual >> 20, peak >> 20, largest >> 20, own);
        }
    }
}

static void WaitForPreviousInstance() {
    wchar_t buf[32];
    if (!GetEnvironmentVariableW(L"F3R_WAIT_PID", buf, 32)) return;
    SetEnvironmentVariableW(L"F3R_WAIT_PID", nullptr);
    DWORD pid = wcstoul(buf, nullptr, 10);
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (h) { WaitForSingleObject(h, 15000); CloseHandle(h); }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    s_self = inst;
    DisableThreadLibraryCalls(inst);
    InitializeCriticalSection(&s_logLock);

    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    g_gameDir = path;
    g_gameDir = g_gameDir.substr(0, g_gameDir.find_last_of(L"\\/") + 1);
    g_modDir = g_gameDir + L"Fallout3Reborn\\";

    g_isGame = DetectGame();
    if (!g_isGame) { const wchar_t* n = wcsrchr(path, L'\\'); if (n && !_wcsicmp(n + 1, L"FalloutLauncher.exe")) SkipLauncher(); }
    if (!g_isGame) return TRUE;   // the launcher, the G.E.C.K. or another version: a plain pass-through

    WaitForPreviousInstance();
    if (auto aware = (BOOL (WINAPI*)())GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware")) aware();   // real pixels on a scaled desktop
    CreateDirectoryW(g_modDir.c_str(), nullptr);
    s_log = _wfopen((g_modDir + L"Fallout3Reborn.log").c_str(), L"w");
    Log("%s %s starting in %ls", F3R_NAME, F3R_VERSION, path);
    if (GetPrivateProfileIntW(L"Debug", L"dbgPassthrough", 0, (g_modDir + L"Fallout3Reborn.ini").c_str())) {
        Log("Debug pass-through: the mod is inactive"); g_isGame = false; g_passthrough = true; return TRUE;
    }
    SettingsLoad();
    PerfInit();
    Log("Settings: %dx%d mode=%d scale=%d%% vsync=%d renderer=%s fpsCap=%d fov=%.1f", g_cfg.width, g_cfg.height, g_cfg.displayMode, g_cfg.renderScale,
        g_cfg.vsync, g_cfg.renderer == R_VULKAN ? "vulkan" : "d3d9", g_cfg.fpsCap, g_cfg.fov);
    CreateThread(nullptr, 0, MemoryWatch, nullptr, 0, nullptr);
    RemoteStart();
    { void HeapEarly(); HeapEarly(); } EngineEarly();
    return TRUE;
}
