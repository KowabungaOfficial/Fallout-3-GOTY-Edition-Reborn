// The render targets and depth buffers the game makes. The scene's depth buffer is made as a texture that shaders can read
// (INTZ): TAA and ambient occlusion need it.
#include "common.h"
#include "scene.h"
#include <set>
#include <tuple>
typedef HRESULT (WINAPI* CreateTexture_t)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
typedef HRESULT (WINAPI* CreateRT_t)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*);
typedef HRESULT (WINAPI* CreateDS_t)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*);
static CreateTexture_t o_CreateTexture; static CreateRT_t o_CreateRT; static CreateDS_t o_CreateDS;

static void Note(const char* what, UINT w, UINT h, D3DFORMAT f, DWORD usage, int ms, void* ret) {
    if (!g_cfg.dbgGfxProbe) return;
    static std::set<std::tuple<UINT, UINT, int, DWORD, int, uintptr_t>> seen;
    if (seen.size() > 400 || !seen.insert(std::make_tuple(w, h, (int)f, usage, ms, (uintptr_t)ret)).second) return;
    char fmt[8] = {}; if ((DWORD)f > 0xffff) memcpy(fmt, &f, 4); else snprintf(fmt, sizeof(fmt), "%d", (int)f);
    Log("Target: %s %ux%u fmt=%s usage=0x%lX ms=%d from %p", what, w, h, fmt, usage, ms, ret);
}
static HRESULT WINAPI Hk_CreateTexture(IDirect3DDevice9* d, UINT w, UINT h, UINT lv, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DTexture9** t, HANDLE* sh) {
    if (!g_modDraw && (usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL))) Note("texture", w, h, f, usage, 0, __builtin_return_address(0));
    PerfScope pc(PF_TEXCREATE, (int64_t)w * h);
    HRESULT hr = o_CreateTexture(d, w, h, lv, usage, f, pool, t, sh);
    if (SUCCEEDED(hr) && t) { void ButtonsTextureCreated(void*); ButtonsTextureCreated(*t); }
    return hr;
}
static HRESULT WINAPI Hk_CreateRT(IDirect3DDevice9* d, UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE ms, DWORD q, BOOL lock, IDirect3DSurface9** s, HANDLE* sh) {
    Note("surface", w, h, f, 0, ms, __builtin_return_address(0));
    return o_CreateRT(d, w, h, f, ms, q, lock, s, sh);
}
// The game makes one depth buffer for its shadow map, its reflections and the scene, as large as the largest of them. The
// mod makes it as a texture that shaders can read, and tells the game it is the ordinary format it asked for.
typedef HRESULT (WINAPI* GetDesc_t)(IDirect3DSurface9*, D3DSURFACE_DESC*);
static GetDesc_t o_GetDesc;
static const D3DFORMAT kIntz = (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z');
static HRESULT WINAPI Hk_GetDesc(IDirect3DSurface9* s, D3DSURFACE_DESC* d) {
    HRESULT hr = o_GetDesc(s, d);
    if (SUCCEEDED(hr) && d && d->Format == kIntz) d->Format = D3DFMT_D24S8;
    return hr;
}
static HRESULT WINAPI Hk_CreateDS(IDirect3DDevice9* d, UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE ms, DWORD q, BOOL disc, IDirect3DSurface9** s, HANDLE* sh) {
    Note("depth", w, h, f, 0, ms, __builtin_return_address(0));
    if (!g_modDraw && s && !sh && ms == D3DMULTISAMPLE_NONE && f == D3DFMT_D24S8 && (int)w >= g_bbW && (int)h >= g_bbH) {
        IDirect3DTexture9* t = nullptr;
        const bool was = g_modDraw; g_modDraw = true;
        HRESULT hr = d->CreateTexture(w, h, 1, D3DUSAGE_DEPTHSTENCIL, kIntz, D3DPOOL_DEFAULT, &t, nullptr);
        g_modDraw = was;
        if (SUCCEEDED(hr) && t && SUCCEEDED(t->GetSurfaceLevel(0, s)) && *s) {
            void* p; if ((p = VtableHook(*s, 12, (void*)&Hk_GetDesc))) o_GetDesc = (GetDesc_t)p;
            t->Release();                                       // the surface keeps it
            if (!MsaaNow()) { SceneDepthMade(t, w, h); Log("Scene depth %ux%u: readable", w, h); }      // (with MSAA the scene has another, see SceneMsaaDepth)
            return D3D_OK;
        }
        if (t) t->Release();
        Log("Scene depth: this graphics driver has no readable kind (0x%08lX): no TAA and no ambient occlusion", hr);
    }
    return o_CreateDS(d, w, h, f, ms, q, disc, s, sh);
}
void GfxProbeDevice(IDirect3DDevice9* dev) {
    void* p;
    if ((p = VtableHook(dev, 23, (void*)&Hk_CreateTexture))) o_CreateTexture = (CreateTexture_t)p;
    if ((p = VtableHook(dev, 28, (void*)&Hk_CreateRT))) o_CreateRT = (CreateRT_t)p;
    if ((p = VtableHook(dev, 29, (void*)&Hk_CreateDS))) o_CreateDS = (CreateDS_t)p;
}
