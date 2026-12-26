// What a camera's lens adds to a picture, each with a switch of its own and all off as the mod comes: a glow around lights
// (halo), a flare, dust on the glass, and the bend of a wide lens. Drawn on the smoothed picture before the HUD, so the HUD,
// menus and subtitles stay straight and clean. Nothing here costs anything while it is off.
// The bright parts of the picture are taken at a quarter of its size and blurred at an eighth; the flare is that same light
// seen mirrored through the middle, as in a lens (after John Chapman's "Pseudo Lens Flare").
static const char* kLensBright = R"(
sampler2D s0 : register(s0);
float4 cPix : register(c0);   // 1/w, 1/h of the picture
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float3 c = 0; float2 p = cPix.xy;
    [unroll] for (int y = 0; y < 2; ++y) [unroll] for (int x = 0; x < 2; ++x) c += tex2Dlod(s0, float4(uv + p * (float2(x, y) * 2.0 - 1.0), 0, 0)).rgb;
    c *= 0.25; float l = max(c.r, max(c.g, c.b)), k = saturate((l - 0.72) / 0.28);
    return float4(c * k * k, 1);
}
)";
static const char* kLensBlur = R"(
sampler2D s0 : register(s0);
float4 c1 : register(c1);     // one step
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float3 c = tex2Dlod(s0, float4(uv, 0, 0)).rgb * 0.1965; float2 d = c1.xy;
    c += (tex2Dlod(s0, float4(uv + d * 1.4118, 0, 0)).rgb + tex2Dlod(s0, float4(uv - d * 1.4118, 0, 0)).rgb) * 0.2969;
    c += (tex2Dlod(s0, float4(uv + d * 3.2941, 0, 0)).rgb + tex2Dlod(s0, float4(uv - d * 3.2941, 0, 0)).rgb) * 0.0945;
    c += (tex2Dlod(s0, float4(uv + d * 5.1765, 0, 0)).rgb + tex2Dlod(s0, float4(uv - d * 5.1765, 0, 0)).rgb) * 0.0104;
    return float4(c, 1);
}
)";
static const char* kLensFinal = R"(
sampler2D s0 : register(s0);  // the picture
sampler2D s1 : register(s1);  // its light, blurred
sampler2D s2 : register(s2);  // the same, blurred wide
sampler2D s3 : register(s3);  // dust and smears on the glass
float4 cPix : register(c0);
float4 cA : register(c1);     // halo, flare, dirt, bend
float4 cB : register(c2);     // width by height
float3 Near(float2 uv) { return tex2Dlod(s1, float4(uv, 0, 0)).rgb; }
float3 Far(float2 uv) { return tex2Dlod(s2, float4(uv, 0, 0)).rgb; }
float In(float2 uv) { float2 e = saturate((0.5 - abs(uv - 0.5)) * 8.0); return e.x * e.y; }
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 at = uv;
    if (cA.w > 0.0) {                                    // corners stay where they are, the middle comes nearer
        float2 s = (uv - 0.5) * float2(cB.x, 1.0); float2 e = 0.5 * float2(cB.x, 1.0);
        float r = dot(s, s) / dot(e, e);
        at = 0.5 + (uv - 0.5) * (1.0 + cA.w * r) / (1.0 + cA.w);
    }
    float3 col = tex2Dlod(s0, float4(at, 0, 0)).rgb, add = 0;
    float3 wide = Far(at);
    if (cA.x > 0.0) add += (Near(at) * 0.35 + wide * float3(1.0, 0.86, 0.72)) * cA.x;
    if (cA.y > 0.0) {
        float2 m = 1.0 - at, v = 0.5 - m; float3 f = 0;
        const float at4[4] = {0.45, 0.8, 1.35, 1.75}; const float3 tint[4] = {float3(1.0, 0.75, 0.5), float3(0.6, 0.9, 0.7), float3(0.6, 0.7, 1.0), float3(1.0, 0.6, 0.75)};
        [unroll] for (int i = 0; i < 4; ++i) { float2 g = m + v * at4[i]; float3 n = Near(g); f += n * n * n * tint[i] * In(g); }
        float2 a = normalize((m - 0.5) * float2(cB.x, 1.0) + 1e-4) * float2(1.0 / cB.x, 1.0) * 0.42, h = m - a;       // the ring
        float3 n = float3(Near(h + a * 0.03).r, Near(h).g, Near(h - a * 0.03).b); f += n * n * n * In(h) * 0.7;
        add += f * cA.y;
    }
    if (cA.z > 0.0) add += (wide + Near(at) * 0.3 + 0.02 * dot(wide, 1.0)) * tex2Dlod(s3, float4(uv, 0, 0)).r * cA.z;
    col = 1.0 - (1.0 - col) * (1.0 - saturate(add));     // adds light without burning out what is bright already
    return float4(col, 1);
}
)";
static IDirect3DPixelShader9* s_lens[3]; static IDirect3DTexture9 *s_lensPic = nullptr, *s_lensQ = nullptr, *s_lensA[2], *s_lensB[2], *s_lensDust = nullptr;
static UINT s_lensW = 0, s_lensH = 0;
static void LensLost() { for (IDirect3DTexture9** t : {&s_lensPic, &s_lensQ, &s_lensA[0], &s_lensA[1], &s_lensB[0], &s_lensB[1]}) if (*t) { (*t)->Release(); *t = nullptr; } s_lensW = s_lensH = 0; }
static void LensDust(IDirect3DDevice9* dev) {               // made here, always the same: soft discs, small specks, a few smears
    const int W = 512, H = 288; std::vector<float> v(W * H, 0.f); uint32_t r = 0x4e56; auto R = [&]() { r = r * 1664525u + 1013904223u; return (r >> 8) / 16777216.f; };
    for (int i = 0; i < 420; ++i) {
        const float x = R() * W, y = R() * H, q = R(), s = i < 60 ? 9.f + 20.f * q : i < 200 ? 3.f + 6.f * q : 0.8f + 1.6f * q, a = i < 60 ? 0.10f + 0.14f * R() : i < 200 ? 0.14f + 0.2f * R() : 0.25f + 0.4f * R(), sx = i % 7 ? 1.f : 0.35f;
        for (int yy = std::max(0, (int)(y - s - 2)); yy <= std::min(H - 1, (int)(y + s + 2)); ++yy) for (int xx = std::max(0, (int)(x - s / sx - 2)); xx <= std::min(W - 1, (int)(x + s / sx + 2)); ++xx) {
            const float d = sqrtf((xx - x) * (xx - x) * sx * sx + (yy - y) * (yy - y)) / s; if (d > 1.f) continue;
            const float e = std::min(1.f, (1.f - d) * std::max(1.5f, s * 0.35f)), k = a * e * (i < 200 ? 0.6f + 0.4f * d : 1.f); float& o = v[yy * W + xx]; o = 1.f - (1.f - o) * (1.f - k);
        }
    }
    if (FAILED(dev->CreateTexture(W, H, 1, 0, D3DFMT_L8, D3DPOOL_MANAGED, &s_lensDust, nullptr))) { s_lensDust = nullptr; return; }
    D3DLOCKED_RECT l; if (SUCCEEDED(s_lensDust->LockRect(0, &l, nullptr, 0))) { for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) ((uint8_t*)l.pBits)[y * l.Pitch + x] = (uint8_t)(255.f * std::min(1.f, v[y * W + x])); s_lensDust->UnlockRect(0); }
}
static void LensRender(IDirect3DDevice9* dev, IDirect3DSurface9* rt) {
    const Settings& c = g_cfg; if (!c.halo && !c.flare && !c.lensDirt && !c.lensBend) return;
    static IDirect3DDevice9* mine = nullptr; static IDirect3DStateBlock9* sb = nullptr; static ShaderJob job[3];
    if (mine != dev) { mine = dev; sb = nullptr; for (auto& s : s_lens) s = nullptr; s_lensDust = nullptr; s_lensPic = s_lensQ = s_lensA[0] = s_lensA[1] = s_lensB[0] = s_lensB[1] = nullptr; s_lensW = 0; }
    if (!CreateShaders(dev)) return;                        // (the vertex shader)
    const char* src[3] = {kLensBright, kLensBlur, kLensFinal}; bool ready = true;
    for (int i = 0; i < 3; ++i) ready = ShaderLater(dev, job[i], src[i], "Lens effects", &s_lens[i]) && ready;
    D3DSURFACE_DESC d; if (!ready || FAILED(rt->GetDesc(&d)) || d.MultiSampleType != D3DMULTISAMPLE_NONE) return;
    if (d.Width != s_lensW || d.Height != s_lensH) {
        LensLost(); const D3DFORMAT f = D3DFMT_A16B16G16R16F; const UINT w = d.Width, h = d.Height; bool ok = SUCCEEDED(dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &s_lensPic, nullptr));
        ok = ok && SUCCEEDED(dev->CreateTexture(w / 4, h / 4, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_lensQ, nullptr));
        for (int i = 0; i < 2; ++i) ok = ok && SUCCEEDED(dev->CreateTexture(w / 8, h / 8, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_lensA[i], nullptr)) && SUCCEEDED(dev->CreateTexture(w / 16, h / 16, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_lensB[i], nullptr));
        if (!ok) { LensLost(); return; }
        s_lensW = w; s_lensH = h; Log("Lens effects: pictures %ux%u", w, h);
    }
    if (!s_lensDust) LensDust(dev);
    if (!sb && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &sb))) { sb = nullptr; return; }
    sb->Capture(); g_modDraw = true; IDirect3DSurface9 *ds = nullptr, *t = nullptr; dev->GetDepthStencilSurface(&ds);
    s_lensPic->GetSurfaceLevel(0, &t); dev->StretchRect(rt, nullptr, t, nullptr, D3DTEXF_NONE); t->Release();
    const DWORD rs[][2] = {{D3DRS_ZENABLE, 0}, {D3DRS_ZWRITEENABLE, 0}, {D3DRS_ALPHABLENDENABLE, 0}, {D3DRS_ALPHATESTENABLE, 0}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_STENCILENABLE, 0}, {D3DRS_SCISSORTESTENABLE, 0}, {D3DRS_SRGBWRITEENABLE, 0}, {D3DRS_FOGENABLE, 0}, {D3DRS_COLORWRITEENABLE, 15}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_CLIPPLANEENABLE, 0}};
    for (auto& r : rs) dev->SetRenderState((D3DRENDERSTATETYPE)r[0], r[1]);
    for (int s = 0; s < 4; ++s) SmaaSampler(dev, s, true, FALSE);
    dev->SetVertexShader(s_vs); dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1); dev->SetDepthStencilSurface(nullptr);
    auto Into = [&](IDirect3DPixelShader9* ps, IDirect3DTexture9* to, IDirect3DTexture9* from, float sx, float sy) {
        D3DSURFACE_DESC fd; from->GetLevelDesc(0, &fd); const float k[4] = {sx / fd.Width, sy / fd.Height, 0, 0}; dev->SetPixelShaderConstantF(1, k, 1);
        IDirect3DSurface9* o = nullptr; to->GetSurfaceLevel(0, &o); Pass(dev, ps, o, from, nullptr, fd.Width, fd.Height); o->Release(); dev->SetTexture(0, nullptr);
    };
    if (c.halo || c.flare || c.lensDirt) {
        Into(s_lens[0], s_lensQ, s_lensPic, 0, 0);
        Into(s_lens[1], s_lensA[1], s_lensQ, 2, 0); Into(s_lens[1], s_lensA[0], s_lensA[1], 0, 1);
        Into(s_lens[1], s_lensB[1], s_lensA[0], 2, 0); Into(s_lens[1], s_lensB[0], s_lensB[1], 0, 1);
        for (int i = 1; i <= 2; ++i) { Into(s_lens[1], s_lensB[1], s_lensB[0], (float)i * 1.7f, 0); Into(s_lens[1], s_lensB[0], s_lensB[1], 0, (float)i * 1.7f); }
    }
    dev->SetTexture(2, s_lensB[0]); dev->SetTexture(3, s_lensDust);
    const float k[2][4] = {{c.halo ? 0.45f : 0.f, c.flare ? 0.3f : 0.f, c.lensDirt ? 1.1f : 0.f, c.lensBend ? 0.12f : 0.f}, {(float)d.Width / d.Height, 0, 0, 0}};
    dev->SetPixelShaderConstantF(1, k[0], 2);
    Pass(dev, s_lens[2], rt, s_lensPic, s_lensA[0], d.Width, d.Height);
    for (int i = 0; i < 4; ++i) dev->SetTexture(i, nullptr);
    dev->SetRenderTarget(0, rt); dev->SetDepthStencilSurface(ds); if (ds) ds->Release();
    sb->Apply(); g_modDraw = false;
}
