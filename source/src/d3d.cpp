// Direct3D 9 interception: device creation, display modes, Present/Reset
#include "common.h"
#include <cmath>
#include <algorithm>
#include <map>

HWND g_hwnd = nullptr;
int g_bbW = 0, g_bbH = 0;

typedef HRESULT (WINAPI* CreateDevice_t)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef UINT    (WINAPI* GetAdapterModeCount_t)(IDirect3D9*, UINT, D3DFORMAT);
typedef HRESULT (WINAPI* EnumAdapterModes_t)(IDirect3D9*, UINT, D3DFORMAT, UINT, D3DDISPLAYMODE*);
typedef HRESULT (WINAPI* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT (WINAPI* Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT (WINAPI* SCPresent_t)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);

static CreateDevice_t        o_CreateDevice;
static GetAdapterModeCount_t o_GetAdapterModeCount;
static EnumAdapterModes_t    o_EnumAdapterModes;
static Present_t             o_Present;
static Reset_t               o_Reset;
static SCPresent_t           o_SCPresent;
static int  s_presentDepth = 0;
static bool s_rendererReady = false;

// ------------------------------------------------------------------ display modes
// The game only starts at a size its list of display modes has (0x48FFF0), and only at the screen's own shape when in
// fullscreen. The size it renders at is added to what Windows reports.
static bool OwnMode() { return RunDisplayMode() != DM_FULLSCREEN && g_renderW > 0; }
static UINT WINAPI Hk_GetAdapterModeCount(IDirect3D9* d3d, UINT adapter, D3DFORMAT fmt) {
    UINT n = o_GetAdapterModeCount(d3d, adapter, fmt);
    return n && OwnMode() ? n + 1 : n;
}
static HRESULT WINAPI Hk_EnumAdapterModes(IDirect3D9* d3d, UINT adapter, D3DFORMAT fmt, UINT i, D3DDISPLAYMODE* m) {
    if (m && OwnMode() && i > 0 && i == o_GetAdapterModeCount(d3d, adapter, fmt)) { *m = {(UINT)g_renderW, (UINT)g_renderH, 60, fmt}; return D3D_OK; }
    return o_EnumAdapterModes(d3d, adapter, fmt, i, m);
}

// ------------------------------------------------------------------ present parameters
static void FixParams(D3DPRESENT_PARAMETERS* pp) {
    if (!pp) return;
    if (RunDisplayMode() == DM_FULLSCREEN) {
        pp->Windowed = FALSE;
        int hz = g_cfg.refresh;
        if (hz <= 0) {
            DEVMODEW dm = {}; dm.dmSize = sizeof(dm);
            for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &dm); ++i)
                if (dm.dmPelsWidth == pp->BackBufferWidth && dm.dmPelsHeight == pp->BackBufferHeight && (int)dm.dmDisplayFrequency > hz)
                    hz = dm.dmDisplayFrequency;
        }
        if (hz > 0) pp->FullScreen_RefreshRateInHz = hz;
        if (pp->BackBufferFormat == D3DFMT_UNKNOWN) pp->BackBufferFormat = D3DFMT_X8R8G8B8;
    } else {
        pp->Windowed = TRUE;
        pp->FullScreen_RefreshRateInHz = 0;
    }
    pp->PresentationInterval = g_cfg.vsync ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    // with V-Sync two pictures wait instead of one: a frame that comes late no longer halves the frame rate
    if (g_cfg.vsync && pp->SwapEffect == D3DSWAPEFFECT_DISCARD) pp->BackBufferCount = std::max<UINT>(pp->BackBufferCount, 2);
    if (pp->SwapEffect == D3DSWAPEFFECT_COPY && !pp->Windowed) pp->SwapEffect = D3DSWAPEFFECT_DISCARD;
    if (pp->BackBufferHeight) g_aspect = (float)pp->BackBufferWidth / (float)pp->BackBufferHeight;
    g_bbW = (int)pp->BackBufferWidth; g_bbH = (int)pp->BackBufferHeight; if (g_bbW) { void MenuPictureSize(int); MenuPictureSize(g_bbW); void LocalMapSize(); LocalMapSize(); }
}

// ------------------------------------------------------------------ device hooks
void GpuProfPresentStart(IDirect3DDevice9* d);
void GpuProfPresentEnd(IDirect3DDevice9* d);
static HRESULT WINAPI Hk_Present(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
    if (s_presentDepth++ == 0) {
        PerfFrame();
        GpuProfPresentStart(dev);
        { PerfScope pw(PF_FRAMEWORK); if (s_rendererReady) RendererFrame(dev); }
        PatchesFrame(); 
        GpuProfPresentEnd(dev);
    }
    HRESULT hr;
    { PerfScope pp(PF_PRESENT); hr = o_Present(dev, a, b, w, r); }
    if (s_presentDepth == 1) { PresentReturned(); }
    --s_presentDepth;
    return hr;
}

static HRESULT WINAPI Hk_SCPresent(IDirect3DSwapChain9* sc, const RECT* a, const RECT* b, HWND w, const RGNDATA* r, DWORD f) {
    if (s_presentDepth++ == 0) {
        PerfFrame();
        IDirect3DDevice9* dev = nullptr;
        if (SUCCEEDED(sc->GetDevice(&dev)) && dev) { PerfScope pw(PF_FRAMEWORK); if (s_rendererReady) RendererFrame(dev); dev->Release(); }
        PatchesFrame();
        
    }
    HRESULT hr;
    { PerfScope pp(PF_PRESENT); hr = o_SCPresent(sc, a, b, w, r, f); }
    if (s_presentDepth == 1) {
        PresentReturned();
    }
    --s_presentDepth;
    return hr;
}

static bool s_windowed = false;
static HRESULT WINAPI Hk_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    RendererLost();
    FixParams(pp);
    HRESULT hr = o_Reset(dev, pp);
    Log("Reset(%ux%u windowed=%d) -> 0x%08lX", pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, pp ? pp->Windowed : -1, hr);
    if (SUCCEEDED(hr)) { RendererReset(dev); s_windowed = pp && pp->Windowed; }
    PatchesUpdate();
    return hr;
}

static void HookDevice(IDirect3DDevice9* dev) {
    void* p;
    if ((p = VtableHook(dev, 17, (void*)&Hk_Present))) o_Present = (Present_t)p;
    if ((p = VtableHook(dev, 16, (void*)&Hk_Reset)))   o_Reset = (Reset_t)p;
    PerfHookDevice(dev);
    IDirect3DSwapChain9* sc = nullptr;
    if (SUCCEEDED(dev->GetSwapChain(0, &sc)) && sc) {
        if ((p = VtableHook(sc, 3, (void*)&Hk_SCPresent))) o_SCPresent = (SCPresent_t)p;
        sc->Release();
    }
}

static HRESULT WINAPI Hk_CreateDevice(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND focus, DWORD flags,
                                      D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    FixParams(pp);
    Log("CreateDevice: %ux%u windowed=%d hz=%u, thread %lu, window thread %lu", pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, pp ? pp->Windowed : -1,
        pp ? pp->FullScreen_RefreshRateInHz : 0, GetCurrentThreadId(), GetWindowThreadProcessId(focus, nullptr));
    HRESULT hr = o_CreateDevice(d3d, adapter, type, focus, flags, pp, out);
    if (FAILED(hr) && pp && !pp->Windowed && pp->FullScreen_RefreshRateInHz) {
        Log("CreateDevice failed (0x%08lX) at %u Hz, retrying at 60 Hz", hr, pp->FullScreen_RefreshRateInHz);
        pp->FullScreen_RefreshRateInHz = 60;
        hr = o_CreateDevice(d3d, adapter, type, focus, flags, pp, out);
    }
    Log("CreateDevice(%ux%u windowed=%d hz=%u interval=0x%X) -> 0x%08lX",
        pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, pp ? pp->Windowed : -1,
        pp ? pp->FullScreen_RefreshRateInHz : 0, pp ? pp->PresentationInterval : 0, hr);
    if (SUCCEEDED(hr) && out && *out) {
        HWND wnd = pp && pp->hDeviceWindow ? pp->hDeviceWindow : focus;
        g_hwnd = wnd;
        s_windowed = pp && pp->Windowed;
        HookDevice(*out);
        GfxProbeDevice(*out);
        ShadersInstall(*out);
        RendererInit(*out, wnd);
        s_rendererReady = true;
        PatchesUpdate();
    }
    return hr;
}

// The game does not know Intel's graphics: with some of them it crashes. It is told of a card it knows.
typedef HRESULT (WINAPI* GetAdapterIdentifier_t)(IDirect3D9*, UINT, DWORD, D3DADAPTER_IDENTIFIER9*); static GetAdapterIdentifier_t o_GetAdapterIdentifier;
static HRESULT WINAPI Hk_GetAdapterIdentifier(IDirect3D9* d3d, UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER9* id) {
    const HRESULT hr = o_GetAdapterIdentifier(d3d, adapter, flags, id); if (FAILED(hr) || !id) return hr;
    const bool other = g_cfg.gpuNvidia || (g_cfg.fixCrashes && id->VendorId == 0x8086);
    static bool told = false; if (!told) { told = true; Log("Graphics card: %s (%04lx:%04lx)%s", id->Description, id->VendorId, id->DeviceId, other ? ", a GeForce GTX 680 for the game" : ""); }
    if (other) { id->VendorId = 0x10de; id->DeviceId = 0x1180; id->SubSysId = 0; id->Revision = 0xa1; strcpy(id->Description, "NVIDIA GeForce GTX 680"); }
    return hr;
}

// Windows' own compatibility layer (apphelp.dll) wraps some of these functions for old games as well. The game asks for Direct3D twice
// and gets the same functions: hooked a second time, the layer's wrapper would lead back here and round and round.
void HookD3D9(IDirect3D9* d3d) {
    void* p; void** const vt = *(void***)d3d; static void** s_done[4] = {}; for (void**& t : s_done) { if (t == vt) return; if (!t) { t = vt; break; } }
    if ((p = VtableHook(d3d, 5,  (void*)&Hk_GetAdapterIdentifier))) o_GetAdapterIdentifier = (GetAdapterIdentifier_t)p;
    if ((p = VtableHook(d3d, 16, (void*)&Hk_CreateDevice)))        o_CreateDevice = (CreateDevice_t)p;
    if ((p = VtableHook(d3d, 6,  (void*)&Hk_GetAdapterModeCount))) o_GetAdapterModeCount = (GetAdapterModeCount_t)p;
    if ((p = VtableHook(d3d, 7,  (void*)&Hk_EnumAdapterModes)))    o_EnumAdapterModes = (EnumAdapterModes_t)p;
}
