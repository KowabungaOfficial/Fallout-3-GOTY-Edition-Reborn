// Per-frame work at Present: post-processing, the settings menu, the FPS counter
#include "common.h"
#include "scene.h"

static IDirect3DStateBlock9* s_sb = nullptr;
static bool s_menuInit = false;

void RendererInit(IDirect3DDevice9* dev, HWND hwnd) {
    D3DDEVICE_CREATION_PARAMETERS cp;
    if (!hwnd && SUCCEEDED(dev->GetCreationParameters(&cp))) hwnd = cp.hFocusWindow;
    g_hwnd = hwnd;
    if (!s_menuInit) { MenuInit(dev, hwnd); s_menuInit = true; }
}

void RendererLost() {
    if (s_sb) { s_sb->Release(); s_sb = nullptr; }
    PostFxLost(); { void WaterLost(); WaterLost(); }
    SceneLost(); SamplersReset();
    MenuLost();
}

void RendererReset(IDirect3DDevice9* dev) {
    (void)dev;
    MenuReset();
}

bool MenuDraws();
void RendererFrame(IDirect3DDevice9* dev) {
    { void RendererShowsPictures(); RendererShowsPictures(); }
    InputFrame(); { void WindowFrame(); WindowFrame(); }
    AaPictureBack(dev);
    ShadersPresent(dev);
    if (dev->TestCooperativeLevel() != D3D_OK) return;

    PlayPicture(dev);
    if (!MenuDraws() && !g_cfg.dbgRemote) { PostFxAaPresent(dev); return; }                  // nothing of the mod's own to draw
    if (!s_sb && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &s_sb))) s_sb = nullptr;
    if (s_sb) s_sb->Capture();
    IDirect3DSurface9 *rt = nullptr, *ds = nullptr;
    dev->GetRenderTarget(0, &rt);
    dev->GetDepthStencilSurface(&ds);

    if (SUCCEEDED(dev->BeginScene())) {
        PostFxAaPresent(dev);
        // The mod's own draws are not the game's.
        const bool was = g_modDraw;
        g_modDraw = true;
        MenuDraw(dev);
        g_modDraw = was;
        dev->EndScene();
        if (g_cfg.dbgRemote) RemoteFrame(dev);
    }

    dev->SetRenderTarget(0, rt);
    dev->SetDepthStencilSurface(ds);
    if (rt) rt->Release();
    if (ds) ds->Release();
    if (s_sb) s_sb->Apply();
}
