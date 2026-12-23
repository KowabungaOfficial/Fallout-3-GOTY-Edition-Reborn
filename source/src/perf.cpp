// [Debug] dbgPerf=1: where a frame's time goes, to find stutters and how much of the CPU's time is the mod's.
// Every frame (Present to Present on the render thread) the mod adds up the time spent in its own work and in the
// Direct3D calls it watches; a frame that takes much longer than the frames before it is logged as a hitch with
// what happened during it (textures and shaders created, texture uploads looked at, buffers locked), and every
// 5 seconds a summary is logged (frame rate, slowest frames, and the per-frame averages).
// With the option off, nothing is timed (each probe is one test of a global).
#include "common.h"
#include <algorithm>
#include <vector>
#include <psapi.h>
#include <mmsystem.h>

void PerfBoot();
volatile LONG g_perfOn = 0;
static LARGE_INTEGER s_f;
static volatile LONG64 s_t[PF_N], s_b[PF_N];
static volatile LONG s_n[PF_N];
static const char* kName[PF_N] = {"mod at draws", "draw calls", "binds", "texture creates", "upload hashing", "shader creates",
                                  "Present", "mod frame work", "buffer locks", "texture locks", "buffer creates", "frame pacing"};

int64_t PerfNow() { LARGE_INTEGER n; QueryPerformanceCounter(&n); return n.QuadPart; }
void PerfAdd(int c, int64_t ticks, int64_t bytes) {
    if (c < 0 || c >= PF_N) return;
    InterlockedAdd64(&s_t[c], ticks);
    if (bytes) InterlockedAdd64(&s_b[c], bytes);
    InterlockedIncrement(&s_n[c]);
}

struct FrameRec { float ms; float t[PF_N]; int n[PF_N]; int64_t b[PF_N]; };
static std::vector<FrameRec> s_win;          // this 5-second window
static int64_t s_lastFrame = 0, s_winStart = 0;
static float s_ema = 0.f;
static int s_hitches = 0;

void PerfInit() {
    if (!g_cfg.dbgPerf) return;
    QueryPerformanceFrequency(&s_f);
    g_perfOn = 1;
    Log("Perf probe on: hitches and 5-second summaries in this log");
    PerfBoot();
}

// At each Present (before the mod's own frame work), on the render thread.
void PerfFrame() {
    if (!g_perfOn) return;
    int64_t now = PerfNow();
    FrameRec r = {};
    double k = 1000.0 / (double)s_f.QuadPart;
    for (int c = 0; c < PF_N; ++c) {
        r.t[c] = (float)(InterlockedExchange64(&s_t[c], 0) * k);
        r.n[c] = InterlockedExchange(&s_n[c], 0);
        r.b[c] = InterlockedExchange64(&s_b[c], 0);
    }
    r.t[PF_DRAWMOD] -= r.t[PF_DRAW];   // the mod's share of the draw hooks (the draws themselves are PF_DRAW)
    if (!s_lastFrame) { s_lastFrame = s_winStart = now; return; }
    r.ms = (float)((now - s_lastFrame) * k);
    s_lastFrame = now;
    // A hitch: much longer than the frames before it.
    if (s_ema > 0.f && r.ms > 12.f && r.ms > s_ema * 1.8f && s_hitches < 600) {
        ++s_hitches;
        char b[900]; int n = snprintf(b, sizeof(b), "Hitch %.1f ms (usual %.1f):", r.ms, s_ema);
        for (int c = 0; c < PF_N; ++c)
            if (r.n[c] && (r.t[c] >= 0.3f || c == PF_TEXCREATE || c == PF_SHADER || c == PF_BUFCREATE))
                n += r.b[c] ? snprintf(b + n, sizeof(b) - n, " %s %.1f ms (%d, %lld KB)", kName[c], r.t[c], r.n[c], (long long)(r.b[c] / 1024))
                            : snprintf(b + n, sizeof(b) - n, " %s %.1f ms (%d)", kName[c], r.t[c], r.n[c]);
        Log("%s", b);
    }
    s_ema = s_ema <= 0.f ? r.ms : s_ema * 0.95f + (r.ms < s_ema * 3.f ? r.ms : s_ema * 3.f) * 0.05f;
    s_win.push_back(r);
    if ((now - s_winStart) * k < 5000.0) return;
    // the 5-second summary
    size_t n = s_win.size();
    std::vector<float> ms(n);
    double sum = 0, tt[PF_N] = {}, nn[PF_N] = {}, bb[PF_N] = {};
    for (size_t i = 0; i < n; ++i) {
        ms[i] = s_win[i].ms; sum += ms[i];
        for (int c = 0; c < PF_N; ++c) { tt[c] += s_win[i].t[c]; nn[c] += s_win[i].n[c]; bb[c] += (double)s_win[i].b[c]; }
    }
    std::vector<float> sorted = ms; std::sort(sorted.begin(), sorted.end());
    float p50 = sorted[n / 2], p99 = sorted[(n * 99) / 100 < n ? (n * 99) / 100 : n - 1], mx = sorted[n - 1];
    int over20 = 0, over33 = 0;
    for (float m : ms) { if (m > 20.f) ++over20; if (m > 33.f) ++over33; }
    char b[1400]; int w = snprintf(b, sizeof(b), "Perf %zu frames, %.1f fps, frame %.2f ms (median %.2f, 1%% %.1f, slowest %.1f; %d over 20 ms, %d over 33 ms); per frame:",
                                   n, n * 1000.0 / sum, sum / n, p50, p99, mx, over20, over33);
    for (int c = 0; c < PF_N; ++c)
        if (nn[c]) w += bb[c] ? snprintf(b + w, sizeof(b) - w, " %s %.2f ms (%.1f, %.0f KB)", kName[c], tt[c] / n, nn[c] / n, bb[c] / n / 1024)
                              : snprintf(b + w, sizeof(b) - w, " %s %.2f ms (%.1f)", kName[c], tt[c] / n, nn[c] / n);
    Log("%s", b);
    s_win.clear(); s_winStart = now;
}

// Buffers (debug only): how often the game creates vertex and index buffers and how long locking them takes
// (a lock that has to wait for the graphics card shows here).
typedef HRESULT (WINAPI* CreateVB_t)(IDirect3DDevice9*, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*);
typedef HRESULT (WINAPI* CreateIB_t)(IDirect3DDevice9*, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*);
typedef HRESULT (WINAPI* BufLock_t)(void*, UINT, UINT, void**, DWORD);
static CreateVB_t o_CreateVB; static CreateIB_t o_CreateIB; static BufLock_t o_VBLock, o_IBLock;
static HRESULT WINAPI Hk_CreateVB(IDirect3DDevice9* d, UINT len, DWORD u, DWORD fvf, D3DPOOL p, IDirect3DVertexBuffer9** o, HANDLE* h) {
    PerfScope s(PF_BUFCREATE, len); return o_CreateVB(d, len, u, fvf, p, o, h);
}
static HRESULT WINAPI Hk_CreateIB(IDirect3DDevice9* d, UINT len, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DIndexBuffer9** o, HANDLE* h) {
    PerfScope s(PF_BUFCREATE, len); return o_CreateIB(d, len, u, f, p, o, h);
}
static HRESULT WINAPI Hk_VBLock(void* b, UINT off, UINT len, void** p, DWORD f) { PerfScope s(PF_BUFLOCK); return o_VBLock(b, off, len, p, f); }
static HRESULT WINAPI Hk_IBLock(void* b, UINT off, UINT len, void** p, DWORD f) { PerfScope s(PF_BUFLOCK); return o_IBLock(b, off, len, p, f); }
void PerfHookDevice(IDirect3DDevice9* dev) {
    if (!g_cfg.dbgPerf || o_CreateVB) return;
    void* p;
    if ((p = VtableHook(dev, 26, (void*)&Hk_CreateVB))) o_CreateVB = (CreateVB_t)p;
    if ((p = VtableHook(dev, 27, (void*)&Hk_CreateIB))) o_CreateIB = (CreateIB_t)p;
    IDirect3DVertexBuffer9* vb = nullptr; IDirect3DIndexBuffer9* ib = nullptr;
    if (SUCCEEDED(dev->CreateVertexBuffer(64, 0, 0, D3DPOOL_MANAGED, &vb, nullptr)) && vb) {
        if ((p = VtableHook(vb, 11, (void*)&Hk_VBLock))) o_VBLock = (BufLock_t)p;
        vb->Release();
    }
    if (SUCCEEDED(dev->CreateIndexBuffer(64, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib, nullptr)) && ib) {
        if ((p = VtableHook(ib, 11, (void*)&Hk_IBLock))) o_IBLock = (BufLock_t)p;
        ib->Release();
    }
    Log("Perf probe: buffer hooks %s", o_VBLock && o_IBLock ? "in place" : "missing");
}

// dbgPerf=2: where the start of the game spends its time. Every millisecond the main thread is stopped for a moment and the
// functions it is in are noted; boot.txt then has a line for each (time, place, callers in the game's code).
struct BootRec { float t; DWORD eip, ret[14]; };
static HANDLE s_bootThread; static DWORD s_bootTop; static float s_bootMs = 12000.f;
static bool AfterCall(DWORD v) {
    if (v < 0x401010 || v >= 0xD9A000) return false;
    const uint8_t* p = (const uint8_t*)v;
    return p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10);
}
static DWORD WINAPI BootSampler(void*) {
    const int kMax = 14000; auto* rec = (BootRec*)VirtualAlloc(nullptr, kMax * sizeof(BootRec), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); if (!rec) return 0;
    memset(rec, 0, kMax * sizeof(BootRec));
    timeBeginPeriod(1); const int64_t t0 = PerfNow(); int n = 0;
    while (n < kMax) {
        const float t = (float)((PerfNow() - t0) * 1000.0 / s_f.QuadPart); if (t > s_bootMs) break;
        BootRec& r = rec[n]; CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(s_bootThread) != (DWORD)-1) {
            if (GetThreadContext(s_bootThread, &c)) {
                r.t = t; r.eip = c.Eip; int k = 0;
                for (DWORD* p = (DWORD*)c.Esp; (DWORD)p + 4 <= s_bootTop && p < (DWORD*)c.Esp + 6000 && k < 14; ++p) if (AfterCall(*p)) r.ret[k++] = *p;
                ++n;
            }
            ResumeThread(s_bootThread);
        }
        Sleep(1);
    }
    timeEndPeriod(1);
    FILE* f = _wfopen((g_modDir + L"\\boot.txt").c_str(), L"w"); if (!f) return 0;
    HMODULE m[400]; DWORD need = 0; EnumProcessModules(GetCurrentProcess(), m, sizeof(m), &need); const int nm = std::min<int>(400, need / sizeof(HMODULE));
    for (int i = 0; i < n; ++i) {
        const BootRec& r = rec[i]; char name[MAX_PATH] = "?"; DWORD off = r.eip;
        for (int j = 0; j < nm; ++j) { MODULEINFO mi; if (GetModuleInformation(GetCurrentProcess(), m[j], &mi, sizeof(mi)) && r.eip >= (DWORD)mi.lpBaseOfDll && r.eip < (DWORD)mi.lpBaseOfDll + mi.SizeOfImage) { GetModuleBaseNameA(GetCurrentProcess(), m[j], name, MAX_PATH); if ((DWORD)mi.lpBaseOfDll != 0x400000) off -= (DWORD)mi.lpBaseOfDll; break; } }
        fprintf(f, "%.1f %s+%lx", r.t, name, off); for (DWORD v : r.ret) if (v) fprintf(f, " %lx", v); fputc('\n', f);
    }
    fclose(f); Log("Boot samples: %d", n); return 0;
}
void PerfSample(int ms) { QueryPerformanceFrequency(&s_f); s_bootMs = (float)ms; if (s_bootThread) CloseHandle(CreateThread(nullptr, 0, BootSampler, nullptr, 0, nullptr)); }
void PerfBoot() {
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_bootThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    s_bootTop = (DWORD)((NT_TIB*)NtCurrentTeb())->StackBase;
    if (g_cfg.dbgPerf > 1) CloseHandle(CreateThread(nullptr, 0, BootSampler, nullptr, 0, nullptr));
}
