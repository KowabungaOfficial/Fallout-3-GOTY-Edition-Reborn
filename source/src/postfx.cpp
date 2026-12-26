// Post-processing chain run on the final image at Present:
//   [bloom: bright pass 1/2 -> blur 1/4 H -> blur 1/4 V] -> final grade pass to the back buffer
// and the anti-aliasing (SMAA), which runs earlier, in the game's own FXAA pass (PostFxGameAa, below).
#include "common.h"
#include <algorithm>
#include <vector>
#include <math.h>
#include <math.h>

std::string g_pfxError;

static IDirect3DVertexShader9* s_vs = nullptr;
static IDirect3DPixelShader9 *s_psBright = nullptr, *s_psBlur = nullptr, *s_psFinal = nullptr;
static IDirect3DTexture9 *s_scene = nullptr, *s_half = nullptr, *s_q1 = nullptr, *s_q2 = nullptr;
static UINT s_w = 0, s_h = 0;
static D3DFORMAT s_fmt = D3DFMT_UNKNOWN;
static bool s_shaderFailed = false;
static IDirect3DDevice9* s_dev = nullptr;
static uint32_t s_frame = 0;

// ------------------------------------------------------------------ HLSL
static const char* kVS = R"(
float4 cHalfPixel : register(c0);
struct VSO { float4 pos : POSITION; float2 uv : TEXCOORD0; };
VSO main(float3 p : POSITION, float2 uv : TEXCOORD0) {
    VSO o; o.pos = float4(p.xy + cHalfPixel.xy, 0.0, 1.0); o.uv = uv; return o;
}
)";

static const char* kCommon = R"(
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);
float4 cPix : register(c0);   // 1/w, 1/h, w, h of the source in s0
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float3 T(float2 uv) { return tex2Dlod(s0, float4(uv, 0, 0)).rgb; }
)";

static const char* kBright = R"(
float4 c1 : register(c1);  // threshold
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 o = cPix.xy * 0.5;
    float3 c = (T(uv + float2(-o.x, -o.y)) + T(uv + float2(o.x, -o.y)) + T(uv + float2(-o.x, o.y)) + T(uv + o)) * 0.25;
    float l = max(c.r, max(c.g, c.b));
    float k = saturate((l - c1.x) / max(1.0 - c1.x, 0.001));
    return float4(c * k * k, 1);
}
)";

static const char* kBlur = R"(
float4 c1 : register(c1);  // step (texel * radius) in xy
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 d = c1.xy;
    float3 c = T(uv) * 0.2270270;
    c += (T(uv + d * 1.3846154) + T(uv - d * 1.3846154)) * 0.3162162;
    c += (T(uv + d * 3.2307692) + T(uv - d * 3.2307692)) * 0.0702703;
    return float4(c, 1);
}
)";

// Temporal anti-aliasing: the current (jittered) frame blended with the previous result, which is found
// where each pixel was in the last frame (scene depth and the camera's motion: cM maps this frame's
// normalized device coordinates and depth to the last frame's), kept within the colors around the pixel
// now (variance clipping in YCoCg) so moving things do not leave trails.
static const char* kFinal = R"(
float4 cA : register(c1); // sharpen, chroma, bloomAmount, exposure EV
float4 cB : register(c2); // brightness, contrast, saturation, vibrance
float4 cC : register(c3); // gamma, temperature, tint, tonemap
float4 cD : register(c4); // shadows, midtones, highlights, vignette
float4 cE : register(c5); // vignette radius, vignette softness, grain, time
float4 cF : register(c6); // dither, split position, grain size, bloom on
float4 cG : register(c7); // aspect, how much of the sharpened picture is used

float3 Sharpen(float2 uv, float amount) {
    float2 p = cPix.xy;
    float3 a = T(uv + float2(-p.x, -p.y)), b = T(uv + float2(0, -p.y)), c = T(uv + float2(p.x, -p.y));
    float3 d = T(uv + float2(-p.x, 0)),    e = T(uv),                     f = T(uv + float2(p.x, 0));
    float3 g = T(uv + float2(-p.x, p.y)),  h = T(uv + float2(0, p.y)),    i = T(uv + float2(p.x, p.y));
    float3 mn = min(min(min(d, e), min(f, b)), h);
    float3 mn2 = min(mn, min(min(a, c), min(g, i)));
    mn += mn2;
    float3 mx = max(max(max(d, e), max(f, b)), h);
    float3 mx2 = max(mx, max(max(a, c), max(g, i)));
    mx += mx2;
    float3 amp = saturate(min(mn, 2.0 - mx) / max(mx, 0.0001));
    amp = sqrt(amp);
    float peak = -1.0 / lerp(8.0, 5.0, saturate(amount));
    float3 w = amp * peak;
    return saturate((b * w + d * w + f * w + h * w + e) / (1.0 + 4.0 * w));
}

float3 Tonemap(float3 c, float mode) {
    float3 x = c * c;                     // approximate linear light
    if (mode < 1.5) {                     // filmic (ACES fit)
        x *= 0.8;
        x = saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
    } else if (mode < 2.5) {              // Reinhard, white point 1.6
        x *= 1.3;
        x = x * (1 + x / 2.56) / (1 + x);
    } else {                              // Hable / Uncharted 2
        float3 y = x * 2.0;
        float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
        y = ((y * (A * y + C * B) + D * E) / (y * (A * y + B) + D * F)) - E / F;
        float wv = 11.2;
        float wm = ((wv * (A * wv + C * B) + D * E) / (wv * (A * wv + B) + D * F)) - E / F;
        x = y / wm * 1.6;
    }
    return sqrt(saturate(x));
}

float Hash(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }

float4 main(float2 uv : TEXCOORD0) : COLOR {
    float3 orig = T(uv);
    if (cF.y > 0.0 && uv.x < cF.y) {
        if (uv.x > cF.y - cPix.x * 2.0) return float4(1, 0.15, 0.15, 1);
        return float4(orig, 1);
    }
    float3 col = cG.y > 0.0 ? lerp(orig, Sharpen(uv, cA.x), cG.y) : orig;
    if (cA.y > 0.0) {
        float2 dir = (uv - 0.5) * cA.y * 0.012;
        col.r = T(uv + dir).r;
        col.b = T(uv - dir).b;
    }
    if (cF.w > 0.0) col += tex2Dlod(s1, float4(uv, 0, 0)).rgb * cA.z;
    col *= exp2(cA.w);
    if (cC.w > 0.5) col = Tonemap(col, cC.w);
    col = saturate(col);
    // white balance
    col *= float3(1.0 + cC.y * 0.12, 1.0 + cC.z * 0.08, 1.0 - cC.y * 0.12);
    // lift / gamma / gain
    float lift = cD.x * 0.15, gain = 1.0 + cD.z * 0.25, mid = 1.0 + cD.y * 0.4;
    col = pow(saturate(gain * (col + lift * (1.0 - col))), 1.0 / mid);
    // brightness / contrast
    col = (col - 0.5) * cB.y + 0.5 + cB.x * 0.25;
    // saturation / vibrance
    float l = dot(col, float3(0.2126, 0.7152, 0.0722));
    float sat = max(col.r, max(col.g, col.b)) - min(col.r, min(col.g, col.b));
    col = lerp(l.xxx, col, cB.z * (1.0 + cB.w * (1.0 - sat)));
    col = pow(saturate(col), 1.0 / max(cC.x, 0.1));
    // vignette
    if (cD.w > 0.0) {
        float2 v = (uv - 0.5) * float2(cG.x, 1.0);
        float d = length(v) / length(float2(cG.x, 1.0) * 0.5);
        float f = saturate((d - cE.x) / max(cE.y, 0.01));
        col *= 1.0 - cD.w * f * f * (3.0 - 2.0 * f);
    }
    // film grain
    if (cE.z > 0.0) {
        float2 g = floor(uv * cPix.zw / max(cF.z, 0.5));
        float n = Hash(g + frac(cE.w * 0.0137) * 113.0) - 0.5;
        float lw = 1.0 - abs(dot(col, float3(0.333, 0.333, 0.333)) * 2.0 - 1.0) * 0.6;
        col += n * cE.z * 0.18 * lw;
    }
    if (cF.x > 0.0) col += (Hash(uv * cPix.zw + cE.w) - 0.5) / 255.0;
    return float4(saturate(col), 1);
}
)";

// ------------------------------------------------------------------ shader compiler
struct Blob : IUnknown { virtual void* STDMETHODCALLTYPE Ptr() = 0; virtual SIZE_T STDMETHODCALLTYPE Size() = 0; };
typedef HRESULT (WINAPI* D3DXCompileShader_t)(LPCSTR, UINT, const void*, void*, LPCSTR, LPCSTR, DWORD, Blob**, Blob**, void**);
typedef HRESULT (WINAPI* D3DCompile_t)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, Blob**, Blob**);

static Blob* Compile(const std::string& src, const char* profile) {
    static D3DXCompileShader_t dx = nullptr;
    static D3DCompile_t dc = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        HMODULE m = GetModuleHandleW(L"d3dx9_43.dll");
        if (!m) m = LoadLibraryW(L"d3dx9_43.dll");
        if (m) dx = (D3DXCompileShader_t)GetProcAddress(m, "D3DXCompileShader");
        HMODULE c = LoadLibraryW(L"d3dcompiler_47.dll");
        if (c) dc = (D3DCompile_t)GetProcAddress(c, "D3DCompile");
    }
    Blob *code = nullptr, *err = nullptr;
    HRESULT hr = E_FAIL;
    if (dc) hr = dc(src.data(), src.size(), "f3r", nullptr, nullptr, "main", profile, 1 << 15 /*OPTIMIZATION_LEVEL3*/, 0, &code, &err);
    if (FAILED(hr) && dx) {
        if (err) { err->Release(); err = nullptr; }
        hr = dx(src.c_str(), (UINT)src.size(), nullptr, nullptr, "main", profile, 0, &code, &err, nullptr);
    }
    if (FAILED(hr)) {
        g_pfxError = "Shader compile failed";
        if (err) { g_pfxError = std::string((const char*)err->Ptr(), err->Size()); err->Release(); }
        if (!dx && !dc) g_pfxError = "No shader compiler found (d3dx9_43.dll / d3dcompiler_47.dll)";
        Log("PostFX %s: %s", profile, g_pfxError.c_str());
        return nullptr;
    }
    if (err) err->Release();
    return code;
}

static bool CreateShaders(IDirect3DDevice9* dev) {
    if (s_psFinal) return true;
    if (s_shaderFailed) return false;
    Blob* b;
    if (!(b = Compile(kVS, "vs_3_0"))) { s_shaderFailed = true; return false; }
    dev->CreateVertexShader((DWORD*)b->Ptr(), &s_vs); b->Release();
    std::string c = kCommon;
    struct { const char* src; IDirect3DPixelShader9** out; } ps[] = {
        {kBright, &s_psBright}, {kBlur, &s_psBlur}, {kFinal, &s_psFinal}};
    for (auto& p : ps) {
        if (!(b = Compile(c + p.src, "ps_3_0"))) { s_shaderFailed = true; return false; }
        dev->CreatePixelShader((DWORD*)b->Ptr(), p.out); b->Release();
    }
    Log("PostFX shaders ready");
    return s_psFinal != nullptr;
}

static void ReleaseTargets() {
    IDirect3DTexture9** t[] = {&s_scene, &s_half, &s_q1, &s_q2};
    for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
    s_w = s_h = 0;
}

// Shaders survive a Reset (they are not in the default pool); only the render targets go.
static void SmaaDrop(bool all); static void LensLost();
void PostFxLost() {
    LensLost();
    ReleaseTargets();
    SmaaDrop(false);
}

static bool EnsureTargets(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT fmt) {
    if (s_scene && s_w == w && s_h == h && s_fmt == fmt) return true;
    ReleaseTargets();
    D3DFORMAT f = (fmt == D3DFMT_X8R8G8B8 || fmt == D3DFMT_A8R8G8B8 || fmt == D3DFMT_A2R10G10B10) ? fmt : D3DFMT_A8R8G8B8;
    HRESULT hr = dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_scene, nullptr);
    hr |= dev->CreateTexture(w / 2, h / 2, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_half, nullptr);
    hr |= dev->CreateTexture(w / 4, h / 4, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_q1, nullptr);
    hr |= dev->CreateTexture(w / 4, h / 4, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &s_q2, nullptr);
    if (FAILED(hr) || !s_scene || !s_half || !s_q1 || !s_q2) {
        ReleaseTargets();
        g_pfxError = "Could not create post-processing render targets";
        return false;
    }
    s_w = w; s_h = h; s_fmt = fmt;
    Log("PostFX targets %ux%u format %d", w, h, f);
    return true;
}

struct QuadV { float x, y, z, u, v; };

static void Pass(IDirect3DDevice9* dev, IDirect3DPixelShader9* ps, IDirect3DSurface9* target,
                 IDirect3DTexture9* src, IDirect3DTexture9* src1, UINT srcW, UINT srcH) {
    D3DSURFACE_DESC td; target->GetDesc(&td);
    dev->SetRenderTarget(0, target);
    D3DVIEWPORT9 vp = {0, 0, td.Width, td.Height, 0.f, 1.f};
    dev->SetViewport(&vp);
    float hp[4] = {-1.f / td.Width, 1.f / td.Height, 0, 0};
    dev->SetVertexShaderConstantF(0, hp, 1);
    float pix[4] = {1.f / srcW, 1.f / srcH, (float)srcW, (float)srcH};
    dev->SetPixelShaderConstantF(0, pix, 1);
    dev->SetPixelShader(ps);
    dev->SetTexture(0, src);
    dev->SetTexture(1, src1);
    static const QuadV q[4] = {{-1, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {-1, -1, 0, 0, 1}, {1, -1, 0, 1, 1}};
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(QuadV));
}

// ------------------------------------------------------------------ anti-aliasing (SMAA or FXAA), before the HUD
// The game has a full-screen FXAA pass of its own (PostFXFXAA.hlsl), after its other effects and before the HUD,
// but on PC it does not draw it (its render views never ask for it). The mod smooths edges at that point itself:
// just before the first draw of the frame that uses a HUD or menu camera (near plane under 0.05; the world's is
// 0.1) on the back buffer, or at Present when a frame has no such draw (a scene with no HUD). Should the game draw
// its FXAA pass, the mod draws there instead. The HUD and menus are drawn afterwards, so their text and icons are
// not touched. What is drawn: SMAA (Subpixel Morphological Anti-Aliasing, Jimenez et al., the reference shaders
// in smaa/) in three passes (edges, blending weights, neighbourhood blending), at one of SMAA's four presets; or
// FXAA (the mod's version of FXAA 3.11 quality); or nothing. SMAA follows the shape of each edge, so textures keep
// their detail and the look of the game is what it was, without stair-steps.
static const char* kSmaaHlsl =
#include "smaa/SMAA.hlsl.inc"
;
#include "smaa/AreaTex.h"
#include "smaa/SearchTex.h"

struct SmaaPreset { float threshold, steps, diag, corner; int full; const char* name; };
static const SmaaPreset kSmaa[4] = {   // SMAA's own presets
    {0.15f, 4.f, 0.f, 0.f, 0, "SMAA Low"}, {0.10f, 8.f, 0.f, 0.f, 0, "SMAA Medium"},
    {0.10f, 16.f, 8.f, 25.f, 1, "SMAA High"}, {0.05f, 32.f, 16.f, 25.f, 1, "SMAA Ultra"}};
static IDirect3DDevice9* s_smDev = nullptr;
static IDirect3DVertexShader9 *s_smVsEdge = nullptr, *s_smVsWeight = nullptr, *s_smVsBlend = nullptr, *s_smVsCopy = nullptr;
static IDirect3DPixelShader9 *s_smPsEdge = nullptr, *s_smPsWeight[2] = {nullptr, nullptr}, *s_smPsBlend = nullptr, *s_smPsCopy = nullptr;
static IDirect3DTexture9 *s_smEdges = nullptr, *s_smWeights = nullptr, *s_areaTex = nullptr, *s_searchTex = nullptr;
static IDirect3DStateBlock9* s_smState = nullptr;
static UINT s_smW = 0, s_smH = 0;
static bool s_smFailed = false;

// Shared by every SMAA shader: the target's size and the preset as constants (vertex c1 c2, pixel c0 c1), and
// for the vertex shaders the half-pixel shift of Direct3D 9 (c0), as in the mod's other passes.
static std::string SmaaPrefix(bool vs, bool full) {
    std::string s = vs ? "float4 cHalf : register(c0);\nfloat4 cRt : register(c1);\nfloat4 cPre : register(c2);\n"
                       : "float4 cRt : register(c0);\nfloat4 cPre : register(c1);\n";
    s += "#define SMAA_HLSL_3\n#define SMAA_RT_METRICS cRt\n#define SMAA_THRESHOLD cPre.x\n#define SMAA_MAX_SEARCH_STEPS cPre.y\n"
         "#define SMAA_MAX_SEARCH_STEPS_DIAG cPre.z\n#define SMAA_CORNER_ROUNDING cPre.w\n";
    if (!full) s += "#define SMAA_DISABLE_DIAG_DETECTION\n#define SMAA_DISABLE_CORNER_DETECTION\n";
    s += vs ? "#define SMAA_INCLUDE_PS 0\n" : "#define SMAA_INCLUDE_VS 0\n";
    s += kSmaaHlsl;
    s += "\n";
    if (vs) s += "#ifdef TILES\n"                              // a square of 32 x 32 pixels with nothing to do in it is drawn nowhere
         "sampler2D sTiles : register(s0);\nfloat4 cTile : register(c3);\n"
         "float4 Place(float3 p) {\n    float y = floor(p.z / 256.0), x = p.z - y * 256.0;\n"
         "    return tex2Dlod(sTiles, float4((float2(x, y) + 0.5) * cTile.xy, 0, 0)).r > 0.0 ? float4(p.xy + cHalf.xy, 0.0, 1.0) : float4(-2.0, -2.0, 0.0, 1.0);\n}\n"
         "#else\nfloat4 Place(float3 p) { return float4(p.xy + cHalf.xy, 0.0, 1.0); }\n#endif\n";
    return s;
}
static const char* kSmaaVsEdge = R"(
void main(float3 p : POSITION, float2 uv : TEXCOORD0, out float4 pos : POSITION, out float2 tc : TEXCOORD0, out float4 off[3] : TEXCOORD1) {
    pos = Place(p); tc = uv; SMAAEdgeDetectionVS(uv, off);
}
)";
static const char* kSmaaVsWeight = R"(
void main(float3 p : POSITION, float2 uv : TEXCOORD0, out float4 pos : POSITION, out float2 tc : TEXCOORD0, out float2 pix : TEXCOORD1,
          out float4 off[3] : TEXCOORD2) {
    pos = Place(p); tc = uv; SMAABlendingWeightCalculationVS(uv, pix, off);
}
)";
static const char* kSmaaVsBlend = R"(
void main(float3 p : POSITION, float2 uv : TEXCOORD0, out float4 pos : POSITION, out float2 tc : TEXCOORD0, out float4 off : TEXCOORD1) {
    pos = Place(p); tc = uv; SMAANeighborhoodBlendingVS(uv, off);
}
)";
static const char* kSmaaPsEdge = R"(
sampler2D sColor : register(s0);
float4 main(float2 uv : TEXCOORD0, float4 off[3] : TEXCOORD1) : COLOR { return float4(SMAALumaEdgeDetectionPS(uv, off, sColor), 0.0, 0.0); }
)";
// For TAA: only where the history was made of one or two frames (its alpha counts them; a mask a quarter of the size finds
// those places), and a few pixels around, so SMAA's searches along an edge find it whole. Blue: how much of SMAA's picture goes there.
static const char* kSmaaPsEdgeTaa = R"(
sampler2D sColor : register(s0);
sampler2D sHist : register(s3);
sampler2D sMask : register(s4);
float N(float2 uv) { float a = floor(tex2Dlod(sHist, float4(uv, 0, 0)).a + 0.5); return a - 32.0 * floor(a / 32.0); }
float4 main(float2 uv : TEXCOORD0, float4 off[3] : TEXCOORD1) : COLOR {
    float2 e = 0; float n = 9;
    clip(tex2Dlod(sMask, float4(uv, 0, 0)).r - 0.01);
    n = N(uv);
    { float2 t = SMAA_THRESHOLD; float3 w = float3(0.2126, 0.7152, 0.0722);
      float L = dot(tex2Dlod(sColor, float4(uv, 0, 0)).rgb, w), l = dot(tex2Dlod(sColor, float4(off[0].xy, 0, 0)).rgb, w), u = dot(tex2Dlod(sColor, float4(off[0].zw, 0, 0)).rgb, w);
      float4 D; D.xy = abs(L - float2(l, u)); e = step(t, D.xy);
      if (dot(e, 1.0) > 0.0) {
        float r = dot(tex2Dlod(sColor, float4(off[1].xy, 0, 0)).rgb, w), b = dot(tex2Dlod(sColor, float4(off[1].zw, 0, 0)).rgb, w); D.zw = abs(L - float2(r, b));
        float2 m = max(D.xy, D.zw);
        float ll = dot(tex2Dlod(sColor, float4(off[2].xy, 0, 0)).rgb, w), uu = dot(tex2Dlod(sColor, float4(off[2].zw, 0, 0)).rgb, w); D.zw = abs(float2(l, u) - float2(ll, uu));
        m = max(m, D.zw); e *= step(max(m.x, m.y), SMAA_LOCAL_CONTRAST_ADAPTATION_FACTOR * D.xy);
      } }
    return float4(e, n < 0.5 ? 1.0 : n < 1.5 ? 0.3 : 0.0, 0.0);
}
)";
static const char* kSmaaMaskTaa = R"(
sampler2D sHist : register(s0);
float4 cPix : register(c0);
float N(float2 uv) { float a = floor(tex2Dlod(sHist, float4(uv, 0, 0)).a + 0.5); return a - 32.0 * floor(a / 32.0); }
float4 main(float2 uv : TEXCOORD0) : COLOR {          // one for four by four pixels
    float2 p = cPix.xy;
    return min(min(N(uv + p * float2(-1.5, -0.5)), N(uv + p * float2(0.5, -1.5))), min(N(uv + p * float2(1.5, 0.5)), N(uv + p * float2(-0.5, 1.5)))) < 1.5 ? 1.0 : 0.0;
}
)";
static const char* kSmaaTilesTaa = R"(
sampler2D sMask : register(s0);
float4 cPix : register(c0);      // 1/w, 1/h of the mask, 1/w, 1/h of this
float4 main(float2 uv : TEXCOORD0) : COLOR {          // one for eight by eight points of the mask and those around them
    float2 at = floor(uv / cPix.zw) * 8.0; float m = 0;
    [unroll] for (int y = 0; y < 5; ++y) [unroll] for (int x = 0; x < 5; ++x) m += tex2Dlod(sMask, float4((at + 2.0 * float2(x, y)) * cPix.xy, 0, 0)).r;
    return m > 0.0 ? 1.0 : 0.0;
}
)";
static const char* kSmaaPsBlendTaa = R"(
sampler2D sColor : register(s0);
sampler2D sBlend : register(s1);
sampler2D sMask : register(s2);
float4 main(float2 uv : TEXCOORD0, float4 off : TEXCOORD1) : COLOR {
    float a = tex2Dlod(sMask, float4(uv, 0, 0)).b;
    clip(a - 0.01);
    return float4(SMAANeighborhoodBlendingPS(uv, off, sColor, sBlend).rgb, a);
}
)";
static const char* kSmaaPsWeight = R"(
sampler2D sEdges : register(s0);
sampler2D sArea : register(s1);
sampler2D sSearch : register(s2);
float4 cSub : register(c2);   // subsample indices: 0 for SMAA 1x, Temporal SMAA's per frame (1 1 1 0 / 2 2 2 0)
float4 main(float2 uv : TEXCOORD0, float2 pix : TEXCOORD1, float4 off[3] : TEXCOORD2) : COLOR {
    return SMAABlendingWeightCalculationPS(uv, pix, off, sEdges, sArea, sSearch, cSub);
}
)";
static const char* kSmaaPsBlend = R"(
sampler2D sColor : register(s0);
sampler2D sBlend : register(s1);
float4 main(float2 uv : TEXCOORD0, float4 off : TEXCOORD1) : COLOR { return SMAANeighborhoodBlendingPS(uv, off, sColor, sBlend); }
)";
static const char* kSmaaVsCopy = R"(
float4 cHalf : register(c0);
void main(float3 p : POSITION, float2 uv : TEXCOORD0, out float4 pos : POSITION, out float2 tc : TEXCOORD0) {
    pos = float4(p.xy + cHalf.xy, 0.0, 1.0); tc = uv;
}
)";
static const char* kSmaaPsCopy = R"(
sampler2D s0 : register(s0);
float4 main(float2 uv : TEXCOORD0) : COLOR { return tex2Dlod(s0, float4(uv, 0.0, 0.0)); }
)";

static const char* kFxaaPs = R"(
sampler2D s0 : register(s0);
float4 cPix : register(c0);   // 1/w, 1/h, w, h of the source in s0
float Luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float3 T(float2 uv) { return tex2Dlod(s0, float4(uv, 0, 0)).rgb; }
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 px = cPix.xy;
    float3 rgbM = T(uv);
    float lM = Luma(rgbM);
    float lN = Luma(T(uv + float2(0, -px.y)));
    float lS = Luma(T(uv + float2(0,  px.y)));
    float lE = Luma(T(uv + float2( px.x, 0)));
    float lW = Luma(T(uv + float2(-px.x, 0)));
    float mx = max(max(max(lN, lS), max(lE, lW)), lM);
    float mn = min(min(min(lN, lS), min(lE, lW)), lM);
    float range = mx - mn;
    if (range < max(0.0312, mx * 0.125)) return float4(rgbM, 1);
    float lNW = Luma(T(uv + float2(-px.x, -px.y)));
    float lNE = Luma(T(uv + float2( px.x, -px.y)));
    float lSW = Luma(T(uv + float2(-px.x,  px.y)));
    float lSE = Luma(T(uv + float2( px.x,  px.y)));
    float edgeH = abs(lNW + lNE - 2 * lN) + 2 * abs(lW + lE - 2 * lM) + abs(lSW + lSE - 2 * lS);
    float edgeV = abs(lNW + lSW - 2 * lW) + 2 * abs(lN + lS - 2 * lM) + abs(lNE + lSE - 2 * lE);
    bool horz = edgeH >= edgeV;
    float l1 = horz ? lN : lW;
    float l2 = horz ? lS : lE;
    float g1 = l1 - lM, g2 = l2 - lM;
    bool steep1 = abs(g1) >= abs(g2);
    float gradScaled = 0.25 * max(abs(g1), abs(g2));
    float stepLen = horz ? px.y : px.x;
    float avg;
    if (steep1) { stepLen = -stepLen; avg = 0.5 * (l1 + lM); } else { avg = 0.5 * (l2 + lM); }
    float2 cur = uv;
    if (horz) cur.y += stepLen * 0.5; else cur.x += stepLen * 0.5;
    float2 off = horz ? float2(px.x, 0) : float2(0, px.y);
    float2 uv1 = cur - off, uv2 = cur + off;
    float e1 = Luma(T(uv1)) - avg, e2 = Luma(T(uv2)) - avg;
    bool r1 = abs(e1) >= gradScaled, r2 = abs(e2) >= gradScaled;
    [loop] for (int i = 0; i < 10; i++) {
        if (r1 && r2) break;
        float q = i < 4 ? 1.0 : (i < 5 ? 1.5 : (i < 8 ? 2.0 : (i < 9 ? 4.0 : 8.0)));
        if (!r1) { uv1 -= off * q; e1 = Luma(T(uv1)) - avg; r1 = abs(e1) >= gradScaled; }
        if (!r2) { uv2 += off * q; e2 = Luma(T(uv2)) - avg; r2 = abs(e2) >= gradScaled; }
    }
    float d1 = horz ? uv.x - uv1.x : uv.y - uv1.y;
    float d2 = horz ? uv2.x - uv.x : uv2.y - uv.y;
    bool dir1 = d1 < d2;
    float dist = min(d1, d2);
    float edgeLen = d1 + d2;
    float pixOff = -dist / edgeLen + 0.5;
    bool mSmaller = lM < avg;
    bool correct = ((dir1 ? e1 : e2) < 0) != mSmaller;
    float finalOff = correct ? pixOff : 0;
    float lAvg = (1.0 / 12.0) * (2 * (lN + lS + lE + lW) + lNW + lNE + lSW + lSE);
    float sub1 = saturate(abs(lAvg - lM) / range);
    float sub2 = (-2 * sub1 + 3) * sub1 * sub1;
    finalOff = max(finalOff, sub2 * sub2 * 0.75);
    float2 fuv = uv;
    if (horz) fuv.y += finalOff * stepLen; else fuv.x += finalOff * stepLen;
    return float4(T(fuv), 1);
}
)";
// FXAA Ultra (1.10): the FXAA above stays as it was; this is a second, stronger one, in two passes.
// 1. FXAA 3.11's quality algorithm with its "overkill" settings and more: an edge is smoothed when its contrast
//    is a sixteenth of the local brightness (FXAA's default is a sixth, the mod's FXAA an eighth) and above a
//    floor lower than FXAA's visible limit, so faint edges in dark rooms are caught too; along the edge it
//    searches 16 steps (1 x5, 1.5, 2 x6, 4 x2, 8 x2: up to 43 pixels each way) where FXAA's best preset takes 12
//    (26 pixels), so long, nearly flat edges (a window's bottom, a rooftop, a railing) get their full gradient
//    instead of steps. It writes in alpha whether it blended the pixel along an edge (1) or not (0).
// 2. Contrast-adaptive sharpening (after AMD FidelityFX CAS, MIT) everywhere but on and next to the pixels FXAA
//    blended along an edge, so the edges stay smooth while textures get back the crispness FXAA's blending takes
//    from them (measured on a captured frame: texture detail about as crisp as with the plain FXAA).
static const char* kFxaaUltraPs = R"(
sampler2D s0 : register(s0);
float4 cPix : register(c0);   // 1/w, 1/h, w, h
float4 cQ : register(c1);     // edge threshold (share of the local maximum), its floor, sub-pixel amount
float L(float2 uv) { return dot(tex2Dlod(s0, float4(uv, 0, 0)).rgb, float3(0.299, 0.587, 0.114)); }
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 rp = cPix.xy;
    float3 rgbM = tex2Dlod(s0, float4(uv, 0, 0)).rgb;
    float lumaM = dot(rgbM, float3(0.299, 0.587, 0.114));
    float lumaS = L(uv + float2(0, rp.y)), lumaE = L(uv + float2(rp.x, 0));
    float lumaN = L(uv + float2(0, -rp.y)), lumaW = L(uv + float2(-rp.x, 0));
    float rangeMax = max(max(max(lumaS, lumaE), max(lumaN, lumaW)), lumaM);
    float rangeMin = min(min(min(lumaS, lumaE), min(lumaN, lumaW)), lumaM);
    float range = rangeMax - rangeMin;
    if (range < max(cQ.y, rangeMax * cQ.x)) return float4(rgbM, 0.0);
    float lumaNW = L(uv - rp), lumaSE = L(uv + rp);
    float lumaNE = L(uv + float2(rp.x, -rp.y)), lumaSW = L(uv + float2(-rp.x, rp.y));
    float lumaNS = lumaN + lumaS, lumaWE = lumaW + lumaE;
    float edgeHorz = abs(lumaNW + lumaSW - 2.0 * lumaW) + 2.0 * abs(lumaNS - 2.0 * lumaM) + abs(lumaNE + lumaSE - 2.0 * lumaE);
    float edgeVert = abs(lumaSW + lumaSE - 2.0 * lumaS) + 2.0 * abs(lumaWE - 2.0 * lumaM) + abs(lumaNW + lumaNE - 2.0 * lumaN);
    bool horzSpan = edgeHorz >= edgeVert;
    float subpixB = ((lumaNS + lumaWE) * 2.0 + (lumaNW + lumaSW + lumaNE + lumaSE)) * (1.0 / 12.0) - lumaM;
    float lengthSign = horzSpan ? rp.y : rp.x;
    float luma1 = horzSpan ? lumaN : lumaW, luma2 = horzSpan ? lumaS : lumaE;
    float gradient1 = luma1 - lumaM, gradient2 = luma2 - lumaM;
    bool pair1 = abs(gradient1) >= abs(gradient2);
    float gradientScaled = max(abs(gradient1), abs(gradient2)) * 0.25;
    if (pair1) lengthSign = -lengthSign;
    float subpixC = saturate(abs(subpixB) / range);
    float2 posB = uv;
    float2 offNP = horzSpan ? float2(rp.x, 0) : float2(0, rp.y);
    if (horzSpan) posB.y += lengthSign * 0.5; else posB.x += lengthSign * 0.5;
    float lumaHalf = ((pair1 ? luma1 : luma2) + lumaM) * 0.5;   // the average across the edge
    bool lumaMLTZero = lumaM - lumaHalf < 0.0;
    float2 posN = posB - offNP, posP = posB + offNP;
    float lumaEndN = L(posN) - lumaHalf, lumaEndP = L(posP) - lumaHalf;
    bool doneN = abs(lumaEndN) >= gradientScaled, doneP = abs(lumaEndP) >= gradientScaled;
    [loop] for (int i = 0; i < 15; ++i) {
        if (doneN && doneP) break;
        float q = i < 4 ? 1.0 : (i < 5 ? 1.5 : (i < 11 ? 2.0 : (i < 13 ? 4.0 : 8.0)));
        if (!doneN) { posN -= offNP * q; lumaEndN = L(posN) - lumaHalf; doneN = abs(lumaEndN) >= gradientScaled; }
        if (!doneP) { posP += offNP * q; lumaEndP = L(posP) - lumaHalf; doneP = abs(lumaEndP) >= gradientScaled; }
    }
    float dstN = horzSpan ? uv.x - posN.x : uv.y - posN.y;
    float dstP = horzSpan ? posP.x - uv.x : posP.y - uv.y;
    bool goodSpanN = (lumaEndN < 0.0) != lumaMLTZero, goodSpanP = (lumaEndP < 0.0) != lumaMLTZero;
    bool directionN = dstN < dstP;
    float dst = min(dstN, dstP);
    bool goodSpan = directionN ? goodSpanN : goodSpanP;
    float pixelOffsetGood = goodSpan ? 0.5 - dst / (dstN + dstP) : 0.0;
    float subpixF = (-2.0 * subpixC + 3.0) * subpixC * subpixC;
    float subpixH = subpixF * subpixF * cQ.z;
    float pixOff = max(pixelOffsetGood, subpixH);
    float2 posM = uv;
    if (horzSpan) posM.y += pixOff * lengthSign; else posM.x += pixOff * lengthSign;
    float3 rgb = tex2Dlod(s0, float4(posM, 0, 0)).rgb;
    return float4(rgb, pixOff >= 0.01 && pixelOffsetGood >= subpixH ? 1.0 : 0.0);
}
)";
static const char* kCasPs = R"(
sampler2D s0 : register(s0);
float4 cPix : register(c0);   // 1/w, 1/h, w, h
float4 cS : register(c1);     // CAS contrast (0..1), amount (0..1), 1: no edge mask in alpha (TAA)
float4 P(float2 uv) { return tex2Dlod(s0, float4(uv, 0, 0)); }
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 p = cPix.xy;
    float4 eA = P(uv), bA = P(uv + float2(0, -p.y)), dA = P(uv + float2(-p.x, 0)), fA = P(uv + float2(p.x, 0)), hA = P(uv + float2(0, p.y));
    float3 a = P(uv - p).rgb, c = P(uv + float2(p.x, -p.y)).rgb, g = P(uv + float2(-p.x, p.y)).rgb, i = P(uv + p).rgb;
    float3 b = bA.rgb, d = dA.rgb, e = eA.rgb, f = fA.rgb, h = hA.rgb;
    float edge = max(max(max(bA.a, dA.a), max(fA.a, hA.a)), eA.a) * (1.0 - cS.z);   // an edge FXAA blended, here or next door
    float3 mn = min(min(min(d, e), min(f, b)), h);
    float3 mx = max(max(max(d, e), max(f, b)), h);
    mn += min(mn, min(min(a, c), min(g, i)));
    mx += max(mx, max(max(a, c), max(g, i)));
    float3 amp = saturate(min(mn, 2.0 - mx) / max(mx, 0.0001));
    float3 w = -sqrt(amp) / (8.0 - 3.0 * cS.x);
    float3 o = saturate(((b + d + f + h) * w + e) / (4.0 * w + 1.0));
    return float4(lerp(e, o, cS.y * (1.0 - edge)), 1.0);
}
)";
static IDirect3DPixelShader9 *s_smPsFxaaUltra = nullptr, *s_smPsCas = nullptr;

// Temporal SMAA (1.10, aaMode 7): SMAA T2x with the game's depth for reprojection.
// Every world draw is moved by a quarter pixel diagonally, one way on even frames and the other way on odd ones
// (shaders.cpp, the vertex shader's view-projection rows c0/c1, as SMAA's own demo does with its projection), so
// two frames in a row see each pixel at two different places. Each frame gets SMAA Ultra with the area texture for
// its offset (SMAA's subsample indices). One resolve pass (three targets at once) then:
//  - sharpens this frame's SMAA picture off its edges (FidelityFX CAS's formula, 0.4, not on or next to a pixel
//    SMAA blended) and keeps it, with the scene depth, for the next frames: what the two samples average away in
//    textures comes back, and both samples are sharpened alike;
//  - blends it half and half with the previous frame's, fetched where that point of the world was a frame ago:
//    the scene depth (the game's INTZ texture) and the world camera's view-projection of both frames (without the
//    offset) give each pixel's place in the previous frame, the nearest depth in a cross around the pixel deciding
//    (so edges move with what is in front). While nothing moves that is exactly two samples per pixel, averaged,
//    the same every frame: no trail of older frames to smear or flicker;
//  - holds the previous frame's value inside the four pixels around where its sample lies in this frame (half a
//    pixel away diagonally), widening to the 3x3 colour range as the picture moves, read with a Catmull-Rom filter
//    in motion;
//  - leaves the previous frame out where the picture two frames ago (which had this frame's offset, so matches it
//    pixel for pixel where nothing moved) differs: a character breathing or walking, an animated texture. Those
//    pixels are this frame's SMAA alone, sharp and with no ghost. Also left out: where the depth that point had a
//    frame ago is not there (something uncovered), very fast motion, and a cut.
// Measured at 7680x4320 in the Oscorp corridor: about 2.5 ms per frame more than SMAA Ultra (25.3 against 22.8).
static const char* kTsResolvePs = R"(
sampler2D s0 : register(s0);   // this frame's SMAA picture (point)
sampler2D s1 : register(s1);   // the previous frame's picture, as kept (linear)
sampler2D s2 : register(s2);   // the scene depth now (point)
sampler2D s3 : register(s3);   // the scene depth a frame ago (point)
sampler2D s4 : register(s4);   // the picture kept two frames ago, which had this frame's offset (linear)
sampler2D s5 : register(s5);   // SMAA's blending weights this frame (point): where it smoothed an edge
float4 cPix : register(c0);    // 1/w, 1/h, w, h
float4 cR0 : register(c1);     // clip now -> clip a frame ago, rows
float4 cR1 : register(c2);
float4 cR2 : register(c3);
float4 cR3 : register(c4);
float4 cT : register(c5);      // previous frame usable, depth check on, its weight, debug view
float4 cK : register(c6);      // box (std devs) while still, box in motion, depth difference that counts as moved, speed (px) where the history fades out
float4 cJ : register(c7);      // where the previous frame's sample lies in this frame's picture: the 2x2 block towards (+-1, +-1); tolerance; sharpening
float4 cS0 : register(c8);     // clip now -> clip two frames ago, rows
float4 cS1 : register(c9);
float4 cS2 : register(c10);
float4 cS3 : register(c11);
float4 cM2 : register(c12);    // two frames ago usable, difference that counts as change, share of the local contrast added per pixel of motion
float3 C(float2 uv) { return tex2Dlod(s0, float4(uv, 0, 0)).rgb; }
float3 H(float2 uv) { return tex2Dlod(s1, float4(uv, 0, 0)).rgb; }
float D(float2 uv) { return DEPTH(tex2Dlod(s2, float4(uv, 0, 0)).r); }
float P(float2 uv) { return tex2Dlod(s3, float4(uv, 0, 0)).r; }
float W(float2 uv) { float4 w = tex2Dlod(s5, float4(uv, 0, 0)); return max(max(w.x, w.y), max(w.z, w.w)); }
float3 ToY(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 FromY(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
float3 History(float2 uv) {                      // Catmull-Rom in five bilinear taps: keeps the history sharp
    float2 sz = cPix.zw;
    float2 sp = uv * sz, tc = floor(sp - 0.5) + 0.5, f = sp - tc;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 t0 = (tc - 1.0) / sz, t3 = (tc + 2.0) / sz, t12 = (tc + w2 / w12) / sz;
    float3 r = H(float2(t12.x, t0.y)) * (w12.x * w0.y) + H(float2(t0.x, t12.y)) * (w0.x * w12.y) +
               H(t12) * (w12.x * w12.y) + H(float2(t3.x, t12.y)) * (w3.x * w12.y) + H(float2(t12.x, t3.y)) * (w12.x * w3.y);
    float ws = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return saturate(r / ws);
}
struct Out { float4 c0 : COLOR0; float4 c1 : COLOR1; float4 c2 : COLOR2; };
Out main(float2 uv : TEXCOORD0) {
    float2 p = cPix.xy;
    // this frame's 3x3: a b c / d e f / g h i
    float3 a = C(uv - p), b = C(uv + float2(0, -p.y)), c = C(uv + float2(p.x, -p.y));
    float3 d = C(uv + float2(-p.x, 0)), e = C(uv), f = C(uv + float2(p.x, 0));
    float3 g = C(uv + float2(-p.x, p.y)), h = C(uv + float2(0, p.y)), i = C(uv + p);
    // sharpening (FidelityFX CAS's formula) everywhere but on and next to the edges SMAA smoothed; what is kept
    // for the next frames is this sharpened picture, so both samples are sharpened alike
    float edge = max(max(W(uv), max(W(uv - float2(p.x, 0)), W(uv + float2(p.x, 0)))), max(W(uv - float2(0, p.y)), W(uv + float2(0, p.y))));
    float3 smn = min(min(min(d, e), min(f, b)), h), smx = max(max(max(d, e), max(f, b)), h);
    smn += min(smn, min(min(a, c), min(g, i))); smx += max(smx, max(max(a, c), max(g, i)));
    float3 amp = saturate(min(smn, 2.0 - smx) / max(smx, 0.0001));
    float3 sw = -sqrt(amp) / 8.0;
    float3 cur = lerp(e, saturate(((b + d + f + h) * sw + e) / (4.0 * sw + 1.0)), cJ.w * (1.0 - saturate(edge * 8.0)));
    Out o;
    o.c1 = float4(cur, 1.0);
    float dc = D(uv);
    o.c2 = float4(dc, 0.0, 0.0, 1.0);
    // colour range of the neighbourhood (YCoCg)
    float3 ya = ToY(a), yb = ToY(b), yc = ToY(c), yd = ToY(d), ye = ToY(e), yf = ToY(f), yg = ToY(g), yh = ToY(h), yi = ToY(i);
    float3 mn = min(min(min(min(ya, yb), min(yc, yd)), min(min(ye, yf), min(yg, yh))), yi);
    float3 mx = max(max(max(max(ya, yb), max(yc, yd)), max(max(ye, yf), max(yg, yh))), yi);
    float3 m1 = ya + yb + yc + yd + ye + yf + yg + yh + yi;
    float3 m2 = ya * ya + yb * yb + yc * yc + yd * yd + ye * ye + yf * yf + yg * yg + yh * yh + yi * yi;
    // the nearest surface around the pixel (a cross) decides its motion, so edges move with what is in front
    float dn = dc; float2 dOff = 0, o1;
    float t;
    t = D(uv - float2(p.x, 0)); if (t < dn) { dn = t; dOff = float2(-p.x, 0); }
    t = D(uv + float2(p.x, 0)); if (t < dn) { dn = t; dOff = float2(p.x, 0); }
    t = D(uv - float2(0, p.y)); if (t < dn) { dn = t; dOff = float2(0, -p.y); }
    t = D(uv + float2(0, p.y)); if (t < dn) { dn = t; dOff = float2(0, p.y); }
    float2 duv = uv + dOff;
    float4 cl = float4(duv.x * 2.0 - 1.0, 1.0 - duv.y * 2.0, dn, 1.0);
    float4 q = float4(dot(cR0, cl), dot(cR1, cl), dot(cR2, cl), dot(cR3, cl));
    o.c0 = float4(cur, 1.0);
    if (cT.x < 0.5 || q.w <= 1e-6) return o;
    float2 pn = q.xy / q.w;
    float2 pd = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);   // where the nearest point was a frame ago
    float2 prev = pd - dOff;
    if (prev.x < 0.0 || prev.y < 0.0 || prev.x > 1.0 || prev.y > 1.0) return o;
    float vel = length((prev - uv) * cPix.zw);
    // moved: the depth that point should have had a frame ago is not around where it was (something uncovered)
    float moved = 0.0;
    if (cT.y > 0.5) {
        float dExp = q.z / q.w;
        float2 b0 = (floor(pd * cPix.zw - 0.5) + 0.5) * p;
        float d00 = P(b0), d10 = P(b0 + float2(p.x, 0)), d01 = P(b0 + float2(0, p.y)), d11 = P(b0 + p);
        float best = min(min(abs(d00 - dExp) / max(1.0 - d00, 1e-5), abs(d10 - dExp) / max(1.0 - d10, 1e-5)),
                         min(abs(d01 - dExp) / max(1.0 - d01, 1e-5), abs(d11 - dExp) / max(1.0 - d11, 1e-5)));
        moved = saturate((best - cK.z) / cK.z);
    }
    float3 mean = m1 / 9.0, sig = sqrt(abs(m2 / 9.0 - mean * mean));
    float gb = lerp(cK.x, cK.y, saturate(vel / 2.0));
    float3 bmn = max(mn, mean - gb * sig), bmx = min(mx, mean + gb * sig);
    // The previous frame saw this pixel half a pixel away diagonally (the other offset), so a right history value
    // lies within the four pixels around that spot in this frame's picture (towards +x+y or -x-y); in motion the
    // block widens to the 3x3 box, as the reprojection is only that exact.
    float3 pmn = min(min(ye, yf), min(yh, yi)), pmx = max(max(ye, yf), max(yh, yi));
    float3 nmn = min(min(ye, yd), min(yb, ya)), nmx = max(max(ye, yd), max(yb, ya));
    float sp = step(0.0, cJ.x);
    float3 jmn = lerp(nmn, pmn, sp) - cJ.z, jmx = lerp(nmx, pmx, sp) + cJ.z;
    float k = saturate(vel / 3.0);
    bmn = lerp(max(bmn, jmn), bmn, k); bmx = lerp(min(bmx, jmx), bmx, k);
    float3 hy;
    [branch] if (vel < 0.1) hy = ToY(H(prev));          // (nearly) still: one tap is as sharp
    else hy = ToY(History(prev));
    float3 cc = 0.5 * (bmx + bmn), ex = 0.5 * (bmx - bmn) + 0.0001, v = hy - cc, av = abs(v / ex);
    float m = max(av.x, max(av.y, av.z));
    if (m > 1.0 && cM2.w < 0.5) hy = cc + v / m;
    // Two frames ago the world had this frame's offset, so where nothing moved that picture matches this one
    // pixel for pixel (bar the camera's motion, which is reprojected). Where it does not, something moved that
    // the camera's motion does not explain (a character breathing, walking, talking; an animated texture):
    // there the previous frame is left out and the pixel is this frame's SMAA alone, sharp and with no trail.
    float still = 1.0;
    if (cM2.x > 0.5) {
        float4 q2 = float4(dot(cS0, cl), dot(cS1, cl), dot(cS2, cl), dot(cS3, cl));
        if (q2.w > 1e-6) {
            float2 pn2 = q2.xy / q2.w;
            float2 p2 = float2(pn2.x * 0.5 + 0.5, 0.5 - pn2.y * 0.5) - dOff;
            if (p2.x >= 0.0 && p2.y >= 0.0 && p2.x <= 1.0 && p2.y <= 1.0) {
                float vel2 = length((p2 - uv) * cPix.zw);
                float3 h2 = ToY(tex2Dlod(s4, float4(p2, 0, 0)).rgb), c0 = ToY(cur);
                float dy = abs(h2.x - c0.x) + 0.5 * (abs(h2.y - c0.y) + abs(h2.z - c0.z));
                float tau = cM2.y + cM2.z * (mx.x - mn.x) * saturate(vel2);
                still = 1.0 - saturate((dy - tau) / tau);
            }
        }
    }
    float w = cT.z * (1.0 - moved) * saturate(1.0 - vel / cK.w) * still;
    float3 r = lerp(cur, FromY(hy), w);
    if (cT.w > 0.5) r = lerp(r, float3(moved, 1.0 - still, 0.0), 0.7 * max(moved, 1.0 - still));   // debug: red moved (depth), green changed
    o.c0 = float4(r, 1.0);
    return o;
}
)";
static IDirect3DPixelShader9* s_smPsTsResolve = nullptr;
static IDirect3DTexture9* s_tsDepth = nullptr;          // the game's scene depth (INTZ), with a reference of ours
static UINT s_tsDepthW = 0, s_tsDepthH = 0;
static IDirect3DTexture9* s_tsHist[3] = {};             // the SMAA pictures of this frame and the two before it
static int s_tsSlot = 0;                                // which of them is this frame's
static IDirect3DTexture9* s_tsDepthCopy[2] = {};        // the scene depth of this and the previous frame (R32F)
static UINT s_tsW = 0, s_tsH = 0; static D3DFORMAT s_tsFmt = D3DFMT_UNKNOWN;
static int s_tsIdx = 0;                                 // which of the two offsets this frame uses
static bool s_tsHistOk = false;                         // the previous frame's picture, depth and camera are there
static bool s_tsHist2Ok = false;                        // and the frame's before that
static double s_tsPrevM[16], s_tsPrev2M[16];           // their view-projections (rows, no offset)
static bool s_tsFailed = false;
static bool s_tsRun = false;                            // this AaRun is Temporal SMAA with everything it needs
static float s_tsR[16], s_tsR2[16];                    // for the resolve: clip now -> clip a frame / two frames ago (rows)
static bool s_tsUse = false, s_tsUse2 = false;          // for the resolve: those frames can be used
int g_tsDbg = 0;                                        // debug (dbgTaaKeys, F12): 1 show "moved", 2 no history, 3 no offset, 4 no sharpening, 5 no 2x2 block, 6 history not held in
// TAA (aaMode 8): temporal anti-aliasing. The world's draws are moved through sixteen sub-pixel places in turn
// (Halton 2,3), and each frame is blended into a history picture (16-bit floats, so it settles completely) that is
// reprojected with the scene depth and the camera's motion:
//  - this frame's pixel is rebuilt from its 3x3 neighbours weighted by how near each one's sample was to the
//    pixel's middle (a Gaussian, narrower while still), so the offsets add detail instead of wobble;
//  - each pixel counts the frames its history holds and takes in 1 / (count + 1) of the new one, down to 1/32 while
//    still and 0.3 in motion (0.4 on what moves by itself): what was just uncovered is smooth after a few frames, what
//    stands still settles, and nothing drags a trail;
//  - the history is read with a Catmull-Rom filter (sharp) and clipped to the colour range of this frame's
//    neighbours in YCoCg (mean +- a number of standard deviations, wider while still);
//  - things thinner than a pixel (wires, fences, aerials) are in some of the sixteen frames and not in others. Each
//    pixel remembers the nearest depth seen in the last sixteen frames and whether it came back after it was gone:
//    where it did, the history is not taken for something uncovered and may differ from this frame's colours. A
//    car's edge passing by does not come back, so it leaves no trail;
//  - characters and moving objects have motion of their own (motion.cpp), so their history is found too, and they
//    take a little more of each new frame;
//  - where the depth a point had a frame ago is not there (something uncovered), the history is left out, and
//    SMAA Ultra's version of this frame is drawn over it, there alone, until there is one again (taaSmaa);
//  - bright pixels count less (luma weighting), which keeps highlights from flickering;
// then TAA SHARPNESS (FidelityFX CAS's formula, 0 to 1) is drawn from the history to the screen; the history
// itself stays unsharpened.
// Worked out on a made-up scene with a known true picture (384x216, wires 0.24 to 0.6 pixels thick, a fence, brick
// walls, a moving car and a character).
static const char* kTaaPs = R"(
sampler2D s0 : register(s0);   // this frame's picture (point)
sampler2D s1 : register(s1);   // the history (linear)
sampler2D s2 : register(s2);   // the scene depth now (point)
sampler2D s3 : register(s3);   // 1 - depth a frame ago, and the nearest one of the last frames (point)
sampler2D s4 : register(s4);   // the way of characters and moving things (pixels), 1 - depth then, and now, below 0 for grass and leaves (point)
sampler2D s6 : register(s6);   // the history again (point): its alpha holds frames + 32 * age + 512 * came back + 1024 * moved by itself (both: grass, a leaf)
float4 cPix : register(c0);    // 1/w, 1/h, w, h
float4 cR0 : register(c1);     // clip now -> clip a frame ago, rows
float4 cR1 : register(c2);
float4 cR2 : register(c3);
float4 cR3 : register(c4);
float4 cT : register(c5);      // history usable, least new frame's weight where grass was covered, s4 there, debug view
float4 cJ : register(c6);      // this frame's offset (pixels, x right, y down), least new frame's weight still, in motion
float4 cK : register(c7);      // colour box (std devs) still, in motion, things that move; depth difference that counts as moved
float4 cC : register(c8);      // least new frame's weight on things that move, the Gaussian's strength still, in motion, least weight in grass
float4 cG : register(c10);     // grass: the Gaussian's strength, 1 / its sum on the average of the places in a pixel, sharpening of the history
float3 C(float2 uv) { return tex2Dlod(s0, float4(uv, 0, 0)).rgb; }
float3 H(float2 uv) { return tex2Dlod(s1, float4(uv, 0, 0)).rgb; }
float4 cU : register(c9);      // the screen's part of the depth picture; how places are rounded this frame
float D(float2 uv) { return NEARNESS(tex2Dlod(s2, float4(uv * cU.xy, 0, 0)).r); }
float P(float2 uv) { return tex2Dlod(s3, float4(uv, 0, 0)).r; }
float L(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float3 ToY(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 FromY(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
float3 History(float2 uv) {
    float2 sz = cPix.zw;
    float2 sp = uv * sz, tc = floor(sp - 0.5) + 0.5, f = sp - tc;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 t0 = (tc - 1.0) / sz, t3 = (tc + 2.0) / sz, t12 = (tc + w2 / w12) / sz;
    float3 r = H(float2(t12.x, t0.y)) * (w12.x * w0.y) + H(float2(t0.x, t12.y)) * (w0.x * w12.y) +
               H(t12) * (w12.x * w12.y) + H(float2(t3.x, t12.y)) * (w3.x * w12.y) + H(float2(t12.x, t3.y)) * (w12.x * w3.y);
    float ws = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return saturate(r / ws);
}
float2 Before(float2 uv, float z, out float zp) {                      // where a point here (z: 1 - depth) was a frame ago
    float4 cl = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 1.0 - z, 1.0);
    float3 q = float3(dot(cR0, cl), dot(cR1, cl), dot(cR3, cl));
    float w = max(q.z, 1e-6);
    zp = 1.0 - dot(cR2, cl) / w;
    return float2(q.x / w * 0.5 + 0.5, 0.5 - q.y / w * 0.5);
}
struct Out { float4 c0 : COLOR0; float4 c1 : COLOR1; };
Out main(float2 uv : TEXCOORD0) {
    float2 p = cPix.xy;
    // the nearest depth around, so edges move with what is in front. All eight neighbours: the colour box below takes them all in,
    // and a corner left out here (they were, once) kept what had been there: rows of dots along branches and blades of grass
    float dc = D(uv), dn = dc; float2 dOff = 0;
    float t;
    t = D(uv - float2(p.x, 0)); if (t > dn) { dn = t; dOff = float2(-p.x, 0); }
    t = D(uv + float2(p.x, 0)); if (t > dn) { dn = t; dOff = float2(p.x, 0); }
    t = D(uv - float2(0, p.y)); if (t > dn) { dn = t; dOff = float2(0, -p.y); }
    t = D(uv + float2(0, p.y)); if (t > dn) { dn = t; dOff = float2(0, p.y); }
    t = D(uv - p); if (t > dn) { dn = t; dOff = -p; }
    t = D(uv + p); if (t > dn) { dn = t; dOff = p; }
    t = D(uv + float2(p.x, -p.y)); if (t > dn) { dn = t; dOff = float2(p.x, -p.y); }
    t = D(uv + float2(-p.x, p.y)); if (t > dn) { dn = t; dOff = float2(-p.x, p.y); }
    float zExp;
    float2 pd = Before(uv + dOff, dn, zExp);
    float4 mv = tex2Dlod(s4, float4(uv + dOff, 0, 0));
    float has = cT.z * (mv.a != 0.0 && abs(abs(mv.a) - dn) < 0.02 * dn ? 1.0 : 0.0);  // something that has motion of its own
    float soft = has * (mv.a < 0.0 ? 1.0 : 0.0);                                     // grass and leaves
    const float softNow = soft;
    // In grass almost every point is an edge: three in ten had to be taken anew in every frame, others each time, and the grass
    // shimmered when the camera went sideways. Where the point itself is grass (not the ground beside it) the frames are mixed more
    // evenly: more of what was there stays, and a frame counts by how near its sample came to the pixel's middle.
    const float mh = tex2Dlod(s4, float4(uv, 0, 0)).a, grass = softNow * (cC.w > 0.0 && mh < 0.0 && abs(-mh - dc) < 0.02 * dc ? 1.0 : 0.0);
    float2 po = uv + dOff + mv.xy * p;
    float own = has * saturate((length((po - pd) * cPix.zw) - 0.05) * 8.0);           // and does move, not only with the camera
    pd = lerp(pd, po, has); zExp = lerp(zExp, mv.b, has);
    float2 prev = pd - dOff;
    float vel = length((prev - uv) * cPix.zw);
    float ch = has * max(own, saturate(vel * 4.0));        // (grass that hardly sways counts as standing still, until the camera moves)
    float ks = lerp(lerp(cC.y, cC.z, saturate(vel * 2.0)), cG.x, grass);
    float3 sum = 0, m1 = 0, m2 = 0, mn = 1e5, mx = -1e5;
    float wsum = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x) {
            float3 c = C(uv + float2(x, y) * p);
            float2 d = float2(x, y) - cJ.xy;              // how far that pixel's sample was from this pixel's middle
            float w = exp(-ks * dot(d, d));
            sum += c * w; wsum += w;
            float3 yc = ToY(c);
            m1 += yc; m2 += yc * yc; mn = min(mn, yc); mx = max(mx, yc);
        }
    float3 cur = sum / wsum;
    Out o;
    o.c1 = float4(dc, dn, 0.0, 1.0);
    o.c0 = float4(cur, own > 0.5 ? 1024.0 : 0.0);
    if (cT.x < 0.5 || prev.x < 0.0 || prev.y < 0.0 || prev.x > 1.0 || prev.y > 1.0) return o;
    // what the pixel remembers
    float2 at = (floor(prev * cPix.zw) + 0.5) * p;
    float mem = floor(tex2Dlod(s6, float4(at, 0, 0)).a + 0.5);
    float was = mem >= 1024.0 ? 1.0 : 0.0; mem -= was * 1024.0;          // something that moved by itself was here
    float rec = mem >= 512.0 ? 1.0 : 0.0; mem -= rec * 512.0;
    soft = max(soft, was * rec); rec *= 1.0 - was;                      // (and it was grass or a leaf)
    float age = floor(mem / 32.0), n = mem - age * 32.0;
    float held = tex2Dlod(s3, float4(at, 0, 0)).g;
    float then;
    float2 from = Before(uv, held, then);                               // the motion of what was here, too
    float vh = max(vel, length((from - uv) * cPix.zw)), with = 0.0;
    [branch] if (held > zExp * 1.05 + 5e-6 && length((from - prev) * cPix.zw) > 0.02) {
        // What the pixel remembers moves on without it (a branch before the sky). Is it here now? It is if it was where it must
        // have come from; if not, forget it, or everything that passes leaves its colours behind. At 240 frames a second that is a
        // fraction of a pixel from frame to frame: rounded another way each frame (cU.zw) it still gets there, neither late nor early.
        float2 at2 = (floor(from * cPix.zw + cU.zw) + 0.5) * p;
        float hb = tex2Dlod(s3, float4(at2, 0, 0)).g;
        if (abs(hb - then) < cK.w * 1.5 * max(hb, 1e-4) && saturate(from.x) == from.x && saturate(from.y) == from.y) {
            float me = floor(tex2Dlod(s6, float4(at2, 0, 0)).a + 0.5); me = fmod(me, 1024.0);
            rec = me >= 512.0 ? 1.0 - was : 0.0; me = fmod(me, 512.0); age = floor(me / 32.0); n = me - age * 32.0; held = hb; with = 1.0;
        } else { held = 0.0; rec = 0.0; age = 0.0; vh = vel; }
    }
    // was this point there a frame ago?
    float2 b0 = (floor(pd * cPix.zw - 0.5) + 0.5) * p;
    float4 dd = float4(P(b0), P(b0 + float2(p.x, 0)), P(b0 + float2(0, p.y)), P(b0 + p));
    float4 df = abs(dd - zExp) / max(dd, 1e-4);          // (beyond a kilometer the colors decide)
    float best = min(min(df.x, df.y), min(df.z, df.w));
    // a history read from four pixels of which some showed something else is mostly that
    float2 fr = pd * cPix.zw - 0.5; fr -= floor(fr);
    float bad = dot(float4((1.0 - fr.x) * (1.0 - fr.y), fr.x * (1.0 - fr.y), (1.0 - fr.x) * fr.y, fr.x * fr.y), saturate((df - cK.w) / cK.w));
    // (a rod thinner than a pixel, met once in sixteen frames, has not gone when it is missing in the next one: nothing moves here)
    float rod = held > zExp * 1.05 + 5e-6 ? (1.0 - was) * (1.0 - ch) * saturate(2.0 - 4.0 * vh) : 0.0;
    if (bad > 0.3) best = max(best, cK.w * 2.0 * (1.0 - rod));
    float hd = abs(held - zExp) / max(held, 1e-4);
    if (hd < cK.w * 1.5) best *= saturate(vh - 1.0);
    float moved = own < 0.5 && was > 0.5 ? 1.0 : saturate((best - cK.w) / cK.w);      // where it has gone, the history shows it: nothing of that is kept
    const float covered = moved; moved = min(moved, 1.0 - 0.5 * grass);
    float gone = held > zExp * 1.05 + 5e-6 ? 1.0 : 0.0;             // something nearer was here and is not in this frame
    float back = rec * saturate(1.3 - vh);
    float thin = moved < 0.5 ? max(gone * back, 0.5 * rec * saturate(1.0 - vh)) * (1.0 - ch) * (was > 0.5 || own > 0.0 ? 0.0 : 1.0) : 0.0;
    // the colours the history may have
    float3 mean = m1 / 9.0, sig = sqrt(abs(m2 / 9.0 - mean * mean));
    float g = lerp(lerp(cK.x, cK.y, saturate(vel / 2.0)), lerp(cK.z, 1.5 + grass, soft), ch);
    float still = saturate(1.0 - vh * 2.0) * (1.0 - ch);
    float3 wide = (mx - mn) * (0.25 * still) + float3(0.5, 0.25, 0.25) * thin;
    float3 bmn = lerp(max(mn, mean - g * sig), mn, still) - wide, bmx = lerp(min(mx, mean + g * sig), mx, still) + wide;
    float3 cc = 0.5 * (bmx + bmn), ex = 0.5 * (bmx - bmn) + 0.0001;
    if (with * thin > 0.0) prev = from;
    float3 hs = History(prev); hs = saturate(hs + lerp(0.3, cG.z, grass) * (hs - H(prev)));               // (read again and again, it would go soft)
    [branch] if (thin > 0.0) {                                       // with a wide box nothing else keeps that from growing: bright rims under branches
        float2 b1 = (floor(prev * cPix.zw - 0.5) + 0.5) * p;
        float3 q0 = tex2Dlod(s6, float4(b1, 0, 0)).rgb, q1 = tex2Dlod(s6, float4(b1 + float2(p.x, 0), 0, 0)).rgb, q2 = tex2Dlod(s6, float4(b1 + float2(0, p.y), 0, 0)).rgb, q3 = tex2Dlod(s6, float4(b1 + p, 0, 0)).rgb;
        hs = clamp(hs, min(min(q0, q1), min(q2, q3)), max(max(q0, q1), max(q2, q3)));
    }
    float3 v = ToY(hs) - cc, av = abs(v / ex);
    float m = max(av.x, max(av.y, av.z));
    float3 h = FromY(cc + v / max(m, 1.0));
    // the new frame's share
    // In grass almost everything was covered a frame ago. All new, it would be dots: half of what was there stays, within the
    // colours that are there now.
    n = moved > 0.5 ? 2.0 * soft : min(n + 1.0, 31.0);
    float least = lerp(cJ.z, cJ.w, saturate(vel / 4.0));
    const float least0 = least; least = lerp(least, max(least, cC.x), ch);
    float a = lerp(max(1.0 / (n + 1.0), least), 1.0 - 0.5 * soft, moved);
    if (grass > 0.0) {
        a = max(1.0 / (n + 1.0), lerp(least0, max(least0, cC.w), ch));
        a = saturate(lerp(a, max(a, cT.y), covered) * wsum * cG.y);
    }
    if (m > 1.0) n = min(n, max(4.0, floor(31.0 / m)));      // a history that had to be clipped counts for less
    float wc = a / (1.0 + L(cur)), wh = (1.0 - a) / (1.0 + L(h));
    float3 r = (cur * wc + h * wh) / (wc + wh);
    // (cU.z is above 0 in every other frame or so: thirty frames pass before a thing is forgotten. The thinnest rods on roofs far away
    // are met by one of the sixteen places in a pixel, so that they went out and came back all the time.)
    if (moved < 0.5) {
        if (hd < cK.w * 1.5) { if (age > 0.5) rec = 1.0; held = dn; age = 0.0; }
        else if (held > zExp) { age += cU.z > 0.0 ? 1.0 : 0.0; if (age > 15.5) { held = dn; age = 0.0; rec = 0.0; } }
        else { held = dn; age = 0.0; rec = 0.0; }
        o.c1.g = held;
    } else { age = 0.0; rec = 0.0; }
    if (cT.w > 0.5) r = lerp(r, float3(moved, own, thin), 0.6 * max(moved, max(own, thin)));   // debug: red uncovered, green things that move, blue thin things
    o.c0 = float4(r, n + 32.0 * age + (own > 0.5 ? 1024.0 + 512.0 * softNow : 512.0 * rec));
    return o;
}
)";
// Debug (remote command "taaref <frames>"): the true average of that many frames, each at another place within the
// pixel, to compare TAA's still picture with.
static const char* kTaaRefPs = R"(
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);
float4 cA : register(c5);
float4 main(float2 uv : TEXCOORD0) : COLOR { return lerp(tex2Dlod(s1, float4(uv, 0, 0)), tex2Dlod(s0, float4(uv, 0, 0)), cA.x); }
)";
void GpuProfLabel(IDirect3DDevice9* d, const char* label);
static IDirect3DTexture9* s_smMask = nullptr; static IDirect3DPixelShader9* s_smPsMaskTaa = nullptr;
// The squares: a list of them for the whole screen, the picture that says which have work, and SMAA's vertex shaders for them.
static IDirect3DVertexBuffer9* s_tileVb = nullptr; static IDirect3DIndexBuffer9* s_tileIb = nullptr; static UINT s_tileW = 0, s_tileH = 0;
static IDirect3DTexture9* s_tileTex = nullptr; static IDirect3DPixelShader9* s_smPsTiles = nullptr; static IDirect3DVertexShader9* s_tileVs[3] = {}; static int s_tilesOk = 0;    // 0 not asked, 1 yes, -1 no
static IDirect3DSurface9* s_smStencil = nullptr; static UINT s_smStW = 0, s_smStH = 0;
int g_taaRef = 0; static int s_taaRefDone = 0; int g_taaRate = 0; extern float g_dt;      // (debug: 1 the same share at any frame rate)
int TaaRefReset() { return s_taaRefDone = 0; }
int g_taaStat[8] = {};   // debug ("taainfo"): frames run, with history, mask now, mask before, no camera, no inverse, no motion
static IDirect3DPixelShader9 *s_smPsTaa = nullptr, *s_psTaaRef = nullptr, *s_smPsEdgeTaa = nullptr, *s_smPsBlendTaa = nullptr;
static IDirect3DTexture9* s_taaDepth[2] = {};           // 1 - depth, and the nearest one of the last sixteen frames
static IDirect3DTexture9* s_taaHist[2] = {};            // the history, the one written this frame and the other
static IDirect3DTexture9* s_taaMv = nullptr;            // the way of characters and moving things in this frame
static bool s_taaMvOn = false;                          // something was drawn into it in this frame
static UINT s_taaW = 0, s_taaH = 0; static D3DFORMAT s_taaFmt = D3DFMT_UNKNOWN;
static uint32_t s_taaSeq = 0;                           // frames since TAA started: which offset, which texture
static bool s_taaHistOk = false, s_taaUse = false, s_taaFailed = false, s_taaRun = false;
static double s_taaPrevM[16]; static double s_recM[16]; static float s_recOrg[3], s_recR[16];   // (debug: the camera of the last picture recorded)
static float s_taaR[16];
static float s_taaJx = 0, s_taaJy = 0;                  // this frame's offset in pixels (x right, y down)
static double Halton(int i, int b) { double f = 1, r = 0; while (i > 0) { f /= b; r += f * (i % b); i /= b; } return r; }
// Debug (remote command "rec"): what TAA gets, frame by frame, each with the true picture of the same moment (the world
// stands still for that many frames), to work on TAA away from the game.
TaaRec g_rec = {};
void RecPresent() {                                      // at each Present
    if (!g_rec.on) return;
    if (++g_rec.phase > g_rec.refs) { g_rec.phase = 0; if (++g_rec.frame >= g_rec.frames) { fclose(g_rec.f); g_rec.f = nullptr; g_rec.on = false; g_taaRef = 0; return; } }
    g_taaRef = g_rec.phase ? g_rec.refs : 0; if (g_rec.phase <= 1) s_taaRefDone = 0;
}
static void RecSave(IDirect3DDevice9* dev, IDirect3DSurface9* from, D3DFORMAT f, int bytes, bool whole) {
    IDirect3DSurface9 *rt = nullptr, *sys = nullptr; const RECT rc = {g_rec.x, g_rec.y, g_rec.x + g_rec.w, g_rec.y + g_rec.h}; D3DLOCKED_RECT r; bool ok = false;
    if (SUCCEEDED(dev->CreateRenderTarget(g_rec.w, g_rec.h, f, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, nullptr)) && SUCCEEDED(dev->StretchRect(from, whole ? nullptr : &rc, rt, nullptr, D3DTEXF_NONE)) &&
        SUCCEEDED(dev->CreateOffscreenPlainSurface(g_rec.w, g_rec.h, f, D3DPOOL_SYSTEMMEM, &sys, nullptr)) && SUCCEEDED(dev->GetRenderTargetData(rt, sys)) && SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
        for (int y = 0; y < g_rec.h; ++y) fwrite((uint8_t*)r.pBits + y * r.Pitch, bytes, g_rec.w, g_rec.f);
        sys->UnlockRect(); ok = true;
    }
    if (!ok) { std::vector<uint8_t> z(g_rec.w * g_rec.h * bytes); fwrite(z.data(), 1, z.size(), g_rec.f); Log("rec: a picture could not be read"); }
    if (sys) sys->Release(); if (rt) rt->Release();
}
bool g_taaGrassOff = false; int g_taaCycle = 16;                                     // how many places in a pixel are taken in turn
static void TaaOffset(uint32_t seq, float* x, float* y) {
    if (g_rec.on && !g_rec.phase) seq = g_rec.frame;
    int k = g_taaRef ? s_taaRefDone % 256 + 1 : (int)(seq % (uint32_t)g_taaCycle) + 1;
    *x = (float)Halton(k, 2) - 0.5f; *y = (float)Halton(k, 3) - 0.5f;
}
// The engine's places are seen from its camera (it takes the camera's place off all of them), so a camera of an earlier
// frame is moved on by the way the camera has made since: then both take the same places.
static void Since(const double* m, const float* org, double* out) {
    const double d[3] = {(double)g_cam.org[0] - org[0], (double)g_cam.org[1] - org[1], (double)g_cam.org[2] - org[2]};
    for (int r = 0; r < 4; ++r) { for (int c = 0; c < 4; ++c) out[r * 4 + c] = m[r * 4 + c]; out[r * 4 + 3] += m[r * 4] * d[0] + m[r * 4 + 1] * d[1] + m[r * 4 + 2] * d[2]; }
}
static float s_taaOrg[3], s_tsOrg[3], s_ts2Org[3];
bool AaLastCamera(double* m) { Since(s_taaPrevM, s_taaOrg, m); return s_taaHistOk; }
// For motion.cpp: the picture to draw this frame's moving things into (clear: it is the frame's first), the camera
// of the frame before and this frame's offset, both as the world's vertex shaders take them. false: no TAA now.
bool AaJitter(float* jx, float* jy);
bool AaMotionTarget(IDirect3DDevice9* dev, IDirect3DSurface9** rt, bool* clear, float* jitter) {
    (void)dev;
    if (!TaaOn() || s_taaFailed || !s_taaHistOk || !s_taaMv || s_taaW != (UINT)g_bbW || s_taaH != (UINT)g_bbH) return false;
    if (!AaJitter(&jitter[0], &jitter[1])) jitter[0] = jitter[1] = 0.f;
    *clear = !s_taaMvOn; s_taaMvOn = true;
    s_taaMv->GetSurfaceLevel(0, rt);
    if (*rt) (*rt)->Release();      // the texture keeps it
    return *rt != nullptr;
}

// The scene depth: the game makes it as a readable INTZ texture; the largest one it makes is the scene's.
static float s_tsDepthU = 1.f, s_tsDepthV = 1.f;      // the screen's part of it
void AaCaptureDepth(IDirect3DTexture9* t, UINT w, UINT h, float u, float v) {
    s_tsDepthU = u; s_tsDepthV = v; s_tsDepthW = w; s_tsDepthH = h;
    if (t == s_tsDepth) return;
    t->AddRef();
    if (s_tsDepth) s_tsDepth->Release();
    s_tsDepth = t; s_tsDepthW = w; s_tsDepthH = h;
}
// The offset for the world's draws this frame, in clip space (x right, y up), when Temporal SMAA is on.
bool AaJitter(float* jx, float* jy) {
    if (TaaOn()) {
        if (s_taaFailed || !s_smPsTaa || !s_tsDepth || g_bbW <= 0 || g_bbH <= 0 || g_tsDbg == 3) return false;
        float x, y; TaaOffset(s_taaSeq, &x, &y);
        *jx = 2.f * x / (float)g_bbW; *jy = -2.f * y / (float)g_bbH;
        return true;
    }
    if (g_cfg.aaMode != 7 || s_tsFailed || s_smFailed || !s_smPsTsResolve || !s_tsDepth || g_bbW <= 0 || g_bbH <= 0 || g_tsDbg == 3) return false;
    // SMAA T2x's offsets in pixels, y up: (0.25, -0.25) with subsample indices 1, (-0.25, 0.25) with 2
    float s = s_tsIdx ? -0.25f : 0.25f;
    *jx = 2.f * s / (float)g_bbW; *jy = -2.f * s / (float)g_bbH;
    return true;
}
static IDirect3DPixelShader9* s_smPsFxaa = nullptr;
static IDirect3DTexture9* s_smColor = nullptr;   // a copy of the picture, when the pass draws onto the picture itself
bool g_aaDone = false;                            // this frame's picture has been smoothed

void MotionLost();
static void LastDrop(); static IDirect3DSurface9 *s_lastReal = nullptr, *s_lastOurs = nullptr;
static void SmaaDrop(bool all) {
    IDirect3DTexture9** t[] = {&s_smEdges, &s_smWeights, &s_smColor, &s_tsHist[0], &s_tsHist[1], &s_tsHist[2], &s_tsDepthCopy[0], &s_tsDepthCopy[1], &s_tsDepth,
                               &s_taaHist[0], &s_taaHist[1], &s_taaMv, &s_taaDepth[0], &s_taaDepth[1]};
    s_tsDepthW = s_tsDepthH = 0; s_tsW = s_tsH = 0; s_tsHistOk = s_tsHist2Ok = false;
    s_taaW = s_taaH = 0; s_taaHistOk = false; s_taaMvOn = false; MotionLost(); LastDrop();
    for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
    if (s_smState) { s_smState->Release(); s_smState = nullptr; }
    if (s_smStencil) { s_smStencil->Release(); s_smStencil = nullptr; }
    if (s_smMask) { s_smMask->Release(); s_smMask = nullptr; }
    if (s_tileTex) { s_tileTex->Release(); s_tileTex = nullptr; }
    s_smW = s_smH = 0;
    if (!all) return;
    IDirect3DTexture9** m[] = {&s_areaTex, &s_searchTex};
    for (auto p : m) if (*p) { (*p)->Release(); *p = nullptr; }
    IDirect3DVertexShader9** v[] = {&s_smVsEdge, &s_smVsWeight, &s_smVsBlend, &s_smVsCopy};
    for (auto p : v) if (*p) { (*p)->Release(); *p = nullptr; }
    IDirect3DPixelShader9** q[] = {&s_smPsEdge, &s_smPsWeight[0], &s_smPsWeight[1], &s_smPsBlend, &s_smPsCopy, &s_smPsFxaa, &s_smPsFxaaUltra, &s_smPsCas, &s_smPsTsResolve, &s_smPsTaa, &s_psTaaRef, &s_smPsEdgeTaa, &s_smPsBlendTaa, &s_smPsMaskTaa};
    for (auto p : q) if (*p) { (*p)->Release(); *p = nullptr; }
}
// Compiled shaders are kept in Fallout3Reborn\cache (one file per shader, named by a hash of its source), so each is
// compiled once. Temporal SMAA's resolve and TAA's take d3dcompiler_47 about 20 seconds with full optimisation:
// they are compiled on a thread of their own (below normal priority) and, until they are ready, those modes show
// SMAA Ultra and FXAA Ultra, so the game never waits.
static uint64_t ShaderKey(const std::string& src, const char* profile) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const char* p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= (uint8_t)p[i]; h *= 1099511628211ull; } };
    add(profile, strlen(profile)); add("|O3|", 4); add(src.data(), src.size());
    return h;
}
static std::wstring CachePath(uint64_t key) {
    wchar_t n[40]; swprintf(n, 40, L"%016llx.cso", (unsigned long long)key);
    if (g_cfg.dbgRemote) if (FILE* f = _wfopen((g_modDir + L"shaders.txt").c_str(), L"a")) { fprintf(f, "%ls\n", n); fclose(f); }      // (for the release: which of the cache's files are in use)
    return g_modDir + L"cache\\" + n;
}
static bool CacheRead(uint64_t key, std::vector<uint8_t>& out) {
    HANDLE f = CreateFileW(CachePath(key).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = GetFileSize(f, nullptr), got = 0;
    bool ok = n >= 8 && n < (4u << 20);
    if (ok) { out.resize(n); ok = ReadFile(f, out.data(), n, &got, nullptr) && got == n; }
    CloseHandle(f);
    // a shader starts with its version token (vs_3_0 0xFFFE0300, ps_3_0 0xFFFF0300) and ends with 0x0000FFFF
    ok = ok && (n % 4) == 0 && (*(const uint32_t*)out.data() & 0xFFFE0000u) == 0xFFFE0000u && *(const uint32_t*)(out.data() + n - 4) == 0x0000FFFFu;
    if (!ok) out.clear();
    return ok;
}
static void CacheWrite(uint64_t key, const void* p, size_t n) {
    CreateDirectoryW((g_modDir + L"cache").c_str(), nullptr);
    std::wstring path = CachePath(key), tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD put = 0;
    bool ok = WriteFile(f, p, (DWORD)n, &put, nullptr) && put == n;
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp.c_str());
}
// Shaders read the scene's depth with DEPTH(...): 0 near, 1 far, however it is kept (see g_turned); NEARNESS(...) is 1 - that.
static std::string WithDepth(const std::string& src) {
    if (src.find("DEPTH(") == std::string::npos && src.find("NEARNESS(") == std::string::npos) return src;
    return (g_turned ? "#define DEPTH(d) (1.0 - (d))\n#define NEARNESS(d) (d)\n" : "#define DEPTH(d) (d)\n#define NEARNESS(d) (1.0 - (d))\n") + src;
}
// the bytecode for a shader: from the cache, or compiled now (and kept)
static bool ShaderCode(const std::string& given, const char* profile, std::vector<uint8_t>& out) {
    const std::string src = WithDepth(given);
    uint64_t key = ShaderKey(src, profile);
    if (CacheRead(key, out)) return true;
    DWORD t0 = GetTickCount();
    Blob* b = Compile(src, profile);
    if (!b) return false;
    out.assign((const uint8_t*)b->Ptr(), (const uint8_t*)b->Ptr() + b->Size());
    b->Release();
    DWORD ms = GetTickCount() - t0;
    if (ms > 100) Log("Shader compiled in %lu ms (kept in Fallout3Reborn\\cache)", ms);
    CacheWrite(key, out.data(), out.size());
    return true;
}
bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out) { return ShaderCode(src, "ps_3_0", out); }   // for shadows.cpp
bool PixelShaderCode2(const std::string& src, std::vector<uint8_t>& out) { return ShaderCode(src, "ps_2_b", out); }  // for shaders.cpp: goes with the game's vertex shaders
// compiling on a thread of its own: one job per shader
struct ShaderJob { std::string src; const char* profile; volatile LONG state = 0; std::vector<uint8_t> code; DWORD ms = 0; };   // state 1 running, 2 done, 3 failed
static DWORD WINAPI ShaderJobRun(void* p) {
    ShaderJob* j = (ShaderJob*)p;
    DWORD t0 = GetTickCount();
    bool ok = ShaderCode(j->src, j->profile, j->code);
    j->ms = GetTickCount() - t0;
    InterlockedExchange(&j->state, ok ? 2 : 3);
    return 0;
}
// the pixel shader when it is ready; starts its compile the first time it is asked for
static bool ShaderLater(IDirect3DDevice9* dev, ShaderJob& j, const std::string& src, const char* what, IDirect3DPixelShader9** out) {
    if (*out) return true;
    if (j.state == 0) {
        std::vector<uint8_t> code;
        if (CacheRead(ShaderKey(WithDepth(src), "ps_3_0"), code)) {
            if (FAILED(dev->CreatePixelShader((const DWORD*)code.data(), out))) *out = nullptr;
            return *out != nullptr;
        }
        Blob* warm = Compile(kSmaaPsCopy, "ps_3_0");          // the compiler is found and loaded here, not on the thread
        if (warm) warm->Release();
        j.src = src; j.profile = "ps_3_0"; j.state = 1;
        HANDLE t = CreateThread(nullptr, 0, ShaderJobRun, &j, 0, nullptr);
        if (!t) { j.state = 3; Log("%s: could not start its compile", what); return false; }
        SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
        CloseHandle(t);
        Log("%s: compiling its shader in the background (once; it is kept in Fallout3Reborn\\cache)", what);
        return false;
    }
    if (j.state != 2) return false;
    if (FAILED(dev->CreatePixelShader((const DWORD*)j.code.data(), out))) { *out = nullptr; j.state = 3; return false; }
    Log("%s: shader ready (compiled in %lu ms)", what, j.ms);
    return true;
}
static ShaderJob s_jobTs, s_jobTaa;
static bool TsShaderReady(IDirect3DDevice9* dev) { return ShaderLater(dev, s_jobTs, kTsResolvePs, "Temporal SMAA", &s_smPsTsResolve); }
static bool TaaShaderReady(IDirect3DDevice9* dev) { return ShaderLater(dev, s_jobTaa, kTaaPs, "TAA", &s_smPsTaa); }

bool VertexShaderCode(const std::string& src, std::vector<uint8_t>& out) { return ShaderCode(src, "vs_3_0", out); }     // for motion.cpp
static bool SmaaVS(IDirect3DDevice9* dev, const std::string& src, IDirect3DVertexShader9** out) {
    if (*out) return true;
    std::vector<uint8_t> code;
    if (!ShaderCode(src, "vs_3_0", code)) return false;
    return SUCCEEDED(dev->CreateVertexShader((const DWORD*)code.data(), out));
}
static bool SmaaPS(IDirect3DDevice9* dev, const std::string& src, IDirect3DPixelShader9** out) {
    if (*out) return true;
    std::vector<uint8_t> code;
    if (!ShaderCode(src, "ps_3_0", code)) return false;
    return SUCCEEDED(dev->CreatePixelShader((const DWORD*)code.data(), out));
}
// The shaders a mode needs, compiled the first time it is used (the copy for off; SMAA's three passes, with the
// blending-weight pass in the version with or without diagonal and corner detection).
static bool SmaaShaders(IDirect3DDevice9* dev, int mode) {
    if (mode == 0) return SmaaVS(dev, kSmaaVsCopy, &s_smVsCopy) && SmaaPS(dev, kSmaaPsCopy, &s_smPsCopy);
    if (mode == 1) return SmaaVS(dev, kSmaaVsCopy, &s_smVsCopy) && SmaaPS(dev, kFxaaPs, &s_smPsFxaa);
    if (mode == 6) return SmaaVS(dev, kSmaaVsCopy, &s_smVsCopy) && SmaaPS(dev, kFxaaUltraPs, &s_smPsFxaaUltra) && SmaaPS(dev, kCasPs, &s_smPsCas);
    if (mode == 7 && !SmaaVS(dev, kSmaaVsCopy, &s_smVsCopy)) return false;     // the resolve: TsShaderReady
    if (mode == 8 && !(SmaaVS(dev, kSmaaVsCopy, &s_smVsCopy) && SmaaPS(dev, kSmaaPsCopy, &s_smPsCopy) && SmaaPS(dev, kCasPs, &s_smPsCas))) return false;   // and TaaShaderReady
    if (mode == 8 && !g_cfg.taaSmaa) return true;
    if (mode == 8 && !(SmaaPS(dev, SmaaPrefix(false, true) + kSmaaPsEdgeTaa, &s_smPsEdgeTaa) && SmaaPS(dev, SmaaPrefix(false, true) + kSmaaPsBlendTaa, &s_smPsBlendTaa) && SmaaPS(dev, kSmaaMaskTaa, &s_smPsMaskTaa))) return false;
    int full = kSmaa[mode >= 7 ? 3 : mode - 2].full;
    if (s_smVsEdge && s_smPsWeight[full]) return true;
    DWORD t0 = GetTickCount();
    bool ok = SmaaVS(dev, SmaaPrefix(true, true) + kSmaaVsEdge, &s_smVsEdge) && SmaaVS(dev, SmaaPrefix(true, true) + kSmaaVsWeight, &s_smVsWeight) &&
              SmaaVS(dev, SmaaPrefix(true, true) + kSmaaVsBlend, &s_smVsBlend) && SmaaPS(dev, SmaaPrefix(false, true) + kSmaaPsEdge, &s_smPsEdge) &&
              SmaaPS(dev, SmaaPrefix(false, full != 0) + kSmaaPsWeight, &s_smPsWeight[full]) && SmaaPS(dev, SmaaPrefix(false, true) + kSmaaPsBlend, &s_smPsBlend);
    if (ok) Log("SMAA shaders ready (%s detection, %lu ms)", full ? "with diagonal and corner" : "basic", GetTickCount() - t0);
    return ok;
}
// SMAA's two look-up textures, made from its own data (managed: they survive a device reset).
static bool SmaaLookups(IDirect3DDevice9* dev) {
    if (s_areaTex && s_searchTex) return true;
    D3DLOCKED_RECT r;
    if (!s_areaTex) {
        if (FAILED(dev->CreateTexture(AREATEX_WIDTH, AREATEX_HEIGHT, 1, 0, D3DFMT_A8L8, D3DPOOL_MANAGED, &s_areaTex, nullptr))) { s_areaTex = nullptr; return false; }
        if (FAILED(s_areaTex->LockRect(0, &r, nullptr, 0))) return false;
        for (int y = 0; y < AREATEX_HEIGHT; ++y) memcpy((uint8_t*)r.pBits + y * r.Pitch, areaTexBytes + y * AREATEX_PITCH, AREATEX_PITCH);
        s_areaTex->UnlockRect(0);
    }
    if (!s_searchTex) {
        if (FAILED(dev->CreateTexture(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 1, 0, D3DFMT_L8, D3DPOOL_MANAGED, &s_searchTex, nullptr))) { s_searchTex = nullptr; return false; }
        if (FAILED(s_searchTex->LockRect(0, &r, nullptr, 0))) return false;
        for (int y = 0; y < SEARCHTEX_HEIGHT; ++y) memcpy((uint8_t*)r.pBits + y * r.Pitch, searchTexBytes + y * SEARCHTEX_PITCH, SEARCHTEX_PITCH);
        s_searchTex->UnlockRect(0);
    }
    return true;
}
static bool SmaaTargets(IDirect3DDevice9* dev, UINT w, UINT h) {
    if (s_smEdges && s_smW == w && s_smH == h) return true;
    if (s_smEdges) { s_smEdges->Release(); s_smEdges = nullptr; }
    if (s_smWeights) { s_smWeights->Release(); s_smWeights = nullptr; }
    HRESULT hr = dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_smEdges, nullptr);
    hr |= dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_smWeights, nullptr);
    if (FAILED(hr) || !s_smEdges || !s_smWeights) {
        if (s_smEdges) { s_smEdges->Release(); s_smEdges = nullptr; }
        if (s_smWeights) { s_smWeights->Release(); s_smWeights = nullptr; }
        return false;
    }
    s_smW = w; s_smH = h;
    Log("SMAA targets %ux%u", w, h);
    return true;
}
static void SmaaSampler(IDirect3DDevice9* dev, DWORD s, bool linear, DWORD srgb) {
    D3DTEXTUREFILTERTYPE f = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    dev->SetSamplerState(s, D3DSAMP_MINFILTER, f);
    dev->SetSamplerState(s, D3DSAMP_MAGFILTER, f);
    dev->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(s, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(s, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(s, D3DSAMP_SRGBTEXTURE, srgb);
    dev->SetSamplerState(s, D3DSAMP_MAXANISOTROPY, 1);
    dev->SetSamplerState(s, D3DSAMP_MIPMAPLODBIAS, 0);
}
static void SmaaQuad(IDirect3DDevice9* dev) {
    static const QuadV q[4] = {{-1, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {-1, -1, 0, 0, 1}, {1, -1, 0, 1, 1}};
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(QuadV));
}
// SMAA's three passes from src into rt, or (rt null) into s_smEdges, which the edges are done with by then.
static void SmaaPasses(IDirect3DDevice9* dev, IDirect3DTexture9* src, IDirect3DSurface9* rt, const SmaaPreset& p, const float* vc, const float* rtm, const float* sub, DWORD srgbRead, DWORD srgbWrite) {
    dev->SetVertexShaderConstantF(0, vc, 3);
    dev->SetPixelShaderConstantF(0, rtm, 1);
    dev->SetPixelShaderConstantF(1, vc + 8, 1);
    dev->SetPixelShaderConstantF(2, sub, 1);
    IDirect3DSurface9 *se = nullptr, *sw = nullptr;
    s_smEdges->GetSurfaceLevel(0, &se); s_smWeights->GetSurfaceLevel(0, &sw);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    // 1: edges, from the picture's brightness as stored (SMAA finds edges in gamma space)
    GpuProfLabel(dev, "SMAA edges");
    dev->SetRenderTarget(0, se);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    dev->SetVertexShader(s_smVsEdge); dev->SetPixelShader(s_smPsEdge);
    dev->SetTexture(0, src); SmaaSampler(dev, 0, true, FALSE);
    SmaaQuad(dev);
    // 2: how much each pixel takes from its neighbours, from the shape of the edges
    GpuProfLabel(dev, "SMAA weights");
    dev->SetRenderTarget(0, sw);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    dev->SetVertexShader(s_smVsWeight); dev->SetPixelShader(s_smPsWeight[p.full]);
    dev->SetTexture(0, s_smEdges); SmaaSampler(dev, 0, true, FALSE);
    dev->SetTexture(1, s_areaTex); SmaaSampler(dev, 1, true, FALSE);
    dev->SetTexture(2, s_searchTex); SmaaSampler(dev, 2, false, FALSE);
    SmaaQuad(dev);
    // 3: the blend
    GpuProfLabel(dev, "SMAA blend");
    dev->SetTexture(0, nullptr);
    dev->SetRenderTarget(0, rt ? rt : se);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, rt ? srgbWrite : FALSE);
    dev->SetVertexShader(s_smVsBlend); dev->SetPixelShader(s_smPsBlend);
    dev->SetTexture(0, src); SmaaSampler(dev, 0, true, rt ? srgbRead : FALSE);
    dev->SetTexture(1, s_smWeights); SmaaSampler(dev, 1, true, FALSE);
    dev->SetTexture(2, nullptr);
    SmaaQuad(dev);
    se->Release(); sw->Release();
}
static bool Tiles(IDirect3DDevice9* dev, UINT w, UINT h) {
    if (s_tilesOk < 0) return false;
    if (!s_tilesOk) {
        IDirect3D9* d3 = nullptr; D3DDEVICE_CREATION_PARAMETERS cp; D3DDISPLAYMODE dm; s_tilesOk = -1;
        if (FAILED(dev->GetDirect3D(&d3))) return false;
        const bool ok = SUCCEEDED(dev->GetCreationParameters(&cp)) && SUCCEEDED(d3->GetAdapterDisplayMode(cp.AdapterOrdinal, &dm)) &&
                        SUCCEEDED(d3->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, dm.Format, D3DUSAGE_QUERY_VERTEXTEXTURE, D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8));
        d3->Release();
        const std::string head = "#define TILES\n" + SmaaPrefix(true, true);
        if (!ok || !SmaaVS(dev, head + kSmaaVsEdge, &s_tileVs[0]) || !SmaaVS(dev, head + kSmaaVsWeight, &s_tileVs[1]) || !SmaaVS(dev, head + kSmaaVsBlend, &s_tileVs[2]) || !SmaaPS(dev, kSmaaTilesTaa, &s_smPsTiles)) {
            Log("TAA: SMAA goes over the whole picture (no textures in vertex shaders)"); return false;
        }
        s_tilesOk = 1;
    }
    const UINT tw = (w + 31) / 32, th = (h + 31) / 32;
    if (s_tileTex && s_tileVb && s_tileIb && s_tileW == tw && s_tileH == th) return true;
    if (s_tileTex) { s_tileTex->Release(); s_tileTex = nullptr; } if (s_tileVb) { s_tileVb->Release(); s_tileVb = nullptr; } if (s_tileIb) { s_tileIb->Release(); s_tileIb = nullptr; }
    void *v = nullptr, *x = nullptr; const UINT n = tw * th;
    if (tw > 256 || n > 60000 || FAILED(dev->CreateTexture(tw, th, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_tileTex, nullptr)) ||
        FAILED(dev->CreateVertexBuffer(n * 4 * sizeof(QuadV), D3DUSAGE_WRITEONLY, D3DFVF_XYZ | D3DFVF_TEX1, D3DPOOL_MANAGED, &s_tileVb, nullptr)) || FAILED(s_tileVb->Lock(0, 0, &v, 0)) ||
        FAILED(dev->CreateIndexBuffer(n * 6 * 4, D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED, &s_tileIb, nullptr)) || FAILED(s_tileIb->Lock(0, 0, &x, 0))) { s_tilesOk = -1; return false; }
    QuadV* q = (QuadV*)v; uint32_t* k = (uint32_t*)x;
    for (UINT i = 0; i < n; ++i) {
        const UINT tx = i % tw, ty = i / tw;
        for (UINT c = 0; c < 4; ++c) { const float u = std::min(1.f, (tx + (c & 1)) * 32.f / w), t = std::min(1.f, (ty + (c >> 1)) * 32.f / h); *q++ = {u * 2.f - 1.f, 1.f - t * 2.f, (float)(tx + ty * 256), u, t}; }
        for (UINT c : {0u, 1u, 2u, 2u, 1u, 3u}) *k++ = i * 4 + c;
    }
    s_tileVb->Unlock(); s_tileIb->Unlock(); s_tileW = tw; s_tileH = th;
    return true;
}
static void TileQuads(IDirect3DDevice9* dev) {
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1); dev->SetStreamSource(0, s_tileVb, 0, sizeof(QuadV)); dev->SetIndices(s_tileIb);
    dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, s_tileW * s_tileH * 4, 0, s_tileW * s_tileH * 2);
}
static bool SmaaStencil(IDirect3DDevice9* dev, UINT w, UINT h) {
    if (s_smStencil && s_smMask && s_smStW == w && s_smStH == h) return true;
    if (s_smStencil) { s_smStencil->Release(); s_smStencil = nullptr; }
    if (s_smMask) { s_smMask->Release(); s_smMask = nullptr; }
    if (FAILED(dev->CreateTexture((w + 3) / 4, (h + 3) / 4, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_smMask, nullptr))) { s_smMask = nullptr; return false; }
    if (FAILED(dev->CreateDepthStencilSurface(w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &s_smStencil, nullptr))) { s_smStencil = nullptr; return false; }
    s_smStW = w; s_smStH = h; return true;
}
// SMAA Ultra of this frame, drawn into TAA's new history where that has only a frame or two.
static void SmaaFill(IDirect3DDevice9* dev, IDirect3DTexture9* src, IDirect3DTexture9* hist, IDirect3DSurface9* to, const float* half, const float* rtm) {
    const SmaaPreset& p = kSmaa[3];
    const float sub[4] = {0, 0, 0, 0}, vc[12] = {half[0], half[1], 0, 0, rtm[0], rtm[1], rtm[2], rtm[3], p.threshold, p.steps, p.diag, p.corner};
    dev->SetVertexShaderConstantF(0, vc, 3); dev->SetPixelShaderConstantF(0, rtm, 1); dev->SetPixelShaderConstantF(1, vc + 8, 1); dev->SetPixelShaderConstantF(2, sub, 1);
    IDirect3DSurface9 *se = nullptr, *sw = nullptr; s_smEdges->GetSurfaceLevel(0, &se); s_smWeights->GetSurfaceLevel(0, &sw);
    const bool tiles = Tiles(dev, (UINT)(rtm[2] + 0.5f), (UINT)(rtm[3] + 0.5f));
    GpuProfLabel(dev, "SMAA mask");
    {
        IDirect3DSurface9* sm = nullptr; s_smMask->GetSurfaceLevel(0, &sm); D3DSURFACE_DESC md; sm->GetDesc(&md);
        const float mh[4] = {-1.f / md.Width, 1.f / md.Height, 0, 0};
        dev->SetVertexShader(s_smVsCopy); dev->SetVertexShaderConstantF(0, mh, 1); dev->SetPixelShader(s_smPsMaskTaa);
        dev->SetRenderTarget(0, sm); dev->SetTexture(0, hist); SmaaSampler(dev, 0, false, FALSE); SmaaQuad(dev);
        if (tiles) {
            IDirect3DSurface9* st = nullptr; s_tileTex->GetSurfaceLevel(0, &st);
            const float tv[4] = {-1.f / s_tileW, 1.f / s_tileH, 0, 0}, tp[4] = {1.f / md.Width, 1.f / md.Height, 1.f / s_tileW, 1.f / s_tileH};
            dev->SetVertexShaderConstantF(0, tv, 1); dev->SetPixelShaderConstantF(0, tp, 1); dev->SetPixelShader(s_smPsTiles);
            dev->SetRenderTarget(0, st); dev->SetTexture(0, s_smMask); SmaaSampler(dev, 0, true, FALSE); SmaaQuad(dev);
            dev->SetPixelShaderConstantF(0, rtm, 1); st->Release();
        }
        dev->SetTexture(0, nullptr); dev->SetVertexShaderConstantF(0, vc, 1); sm->Release();
    }
    GpuProfLabel(dev, "SMAA edges");
    dev->SetRenderTarget(0, sw); dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    dev->SetRenderTarget(0, se); dev->SetDepthStencilSurface(s_smStencil);          // the pixels at work are marked, so the other two passes skip the rest
    dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.f, 0);
    const DWORD vt = D3DVERTEXTEXTURESAMPLER0;
    if (tiles) {
        const float t[4] = {1.f / s_tileW, 1.f / s_tileH, 0, 0}; dev->SetVertexShaderConstantF(3, t, 1); dev->SetTexture(vt, s_tileTex);
        for (auto f : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) dev->SetSamplerState(vt, f, D3DTEXF_POINT);
        dev->SetSamplerState(vt, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    }
    dev->SetVertexShader(tiles ? s_tileVs[0] : s_smVsEdge); dev->SetPixelShader(s_smPsEdgeTaa);
    dev->SetTexture(0, src); SmaaSampler(dev, 0, false, FALSE); dev->SetTexture(3, hist); SmaaSampler(dev, 3, false, FALSE); dev->SetTexture(4, s_smMask); SmaaSampler(dev, 4, true, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, TRUE); dev->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_ALWAYS); dev->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_REPLACE);
    dev->SetRenderState(D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP); dev->SetRenderState(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP); dev->SetRenderState(D3DRS_STENCILREF, 1);
    dev->SetRenderState(D3DRS_STENCILMASK, 0xff); dev->SetRenderState(D3DRS_STENCILWRITEMASK, 0xff); dev->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
    if (tiles) TileQuads(dev); else SmaaQuad(dev);
    dev->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL); dev->SetRenderState(D3DRS_STENCILPASS, D3DSTENCILOP_KEEP);
    GpuProfLabel(dev, "SMAA weights");
    dev->SetTexture(4, nullptr); dev->SetTexture(3, nullptr); dev->SetTexture(0, nullptr);
    dev->SetRenderTarget(0, sw);
    dev->SetVertexShader(tiles ? s_tileVs[1] : s_smVsWeight); dev->SetPixelShader(s_smPsWeight[p.full]);
    dev->SetTexture(0, s_smEdges); SmaaSampler(dev, 0, true, FALSE); dev->SetTexture(1, s_areaTex); SmaaSampler(dev, 1, true, FALSE); dev->SetTexture(2, s_searchTex); SmaaSampler(dev, 2, false, FALSE);
    if (tiles) TileQuads(dev); else SmaaQuad(dev);
    GpuProfLabel(dev, "SMAA blend");
    dev->SetTexture(1, nullptr);
    dev->SetRenderTarget(0, to);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD); dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
    dev->SetVertexShader(tiles ? s_tileVs[2] : s_smVsBlend); dev->SetPixelShader(s_smPsBlendTaa);
    dev->SetTexture(0, src); SmaaSampler(dev, 0, true, FALSE); dev->SetTexture(1, s_smWeights); SmaaSampler(dev, 1, true, FALSE); dev->SetTexture(2, s_smEdges); SmaaSampler(dev, 2, false, FALSE);
    if (tiles) { TileQuads(dev); dev->SetTexture(vt, nullptr); } else SmaaQuad(dev);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF); dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetDepthStencilSurface(nullptr);
    for (DWORD i = 0; i < 4; ++i) dev->SetTexture(i, nullptr);
    se->Release(); sw->Release();
}
static const GUID kIID_Texture9 = {0x85c31227, 0x3de5, 0x4f00, {0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5}};

// Draws the chosen anti-aliasing from src into rt (both the same size; src is not rt). srgbRead / srgbWrite: how the
// picture is read and written at the end (the game's own way in its FXAA pass, plain on the back buffer).
static bool AaRun(IDirect3DDevice9* dev, IDirect3DTexture9* src, IDirect3DSurface9* rt, int mode, DWORD srgbRead, DWORD srgbWrite) {
    D3DSURFACE_DESC rd;
    if (FAILED(rt->GetDesc(&rd)) || rd.MultiSampleType != D3DMULTISAMPLE_NONE) return false;
    UINT w = rd.Width, h = rd.Height;
    if (!SmaaShaders(dev, mode)) { s_smFailed = true; Log("Anti-aliasing: shaders failed (%s)", g_pfxError.c_str()); return false; }
    if (mode >= 2 && (mode != 8 || (g_cfg.taaSmaa && s_taaRun)) && ((mode != 6 && !SmaaLookups(dev)) || !SmaaTargets(dev, w, h))) {
        static int n = 0; if (n < 5) { ++n; Log("Anti-aliasing: no room for SMAA's textures at %ux%u", w, h); }
        return false;
    }
    if (!s_smState && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &s_smState))) { s_smState = nullptr; return false; }
    g_modDraw = true;
    s_smState->Capture();
    IDirect3DSurface9* ds = nullptr;
    dev->GetDepthStencilSurface(&ds);
    dev->SetDepthStencilSurface(nullptr);
    static const D3DRENDERSTATETYPE kOff[] = {D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_STENCILENABLE,
                                              D3DRS_SCISSORTESTENABLE, D3DRS_FOGENABLE, D3DRS_CLIPPLANEENABLE, D3DRS_SEPARATEALPHABLENDENABLE};
    for (auto r : kOff) dev->SetRenderState(r, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
    for (DWORD st = 0; st < 4; ++st) dev->SetTexture(st, nullptr);
    float half[4] = {-1.f / w, 1.f / h, 0, 0}, rtm[4] = {1.f / w, 1.f / h, (float)w, (float)h};
    if (mode == 6) {                                     // FXAA Ultra: FXAA into the spare target, then sharpening
        float q[4] = {1.f / 16.f, 1.f / 48.f, 0.75f, 0.f}, cs[4] = {0.f, 0.8f, 0.f, 0.f};   // (cs.z 0: FXAA's edges in alpha)
        IDirect3DSurface9* se = nullptr;
        s_smEdges->GetSurfaceLevel(0, &se);
        dev->SetVertexShader(s_smVsCopy);
        dev->SetVertexShaderConstantF(0, half, 1);
        dev->SetPixelShaderConstantF(0, rtm, 1);
        dev->SetRenderTarget(0, se);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, srgbRead);   // the spare keeps the picture's own encoding
        dev->SetPixelShader(s_smPsFxaaUltra);
        dev->SetPixelShaderConstantF(1, q, 1);
        dev->SetTexture(0, src); SmaaSampler(dev, 0, true, srgbRead);
        SmaaQuad(dev);
        dev->SetRenderTarget(0, rt);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, srgbWrite);
        dev->SetPixelShader(s_smPsCas);
        dev->SetPixelShaderConstantF(1, cs, 1);
        dev->SetTexture(0, s_smEdges); SmaaSampler(dev, 0, false, srgbRead);
        SmaaQuad(dev);
        se->Release();
    } else if (mode == 8) {                              // TAA: the resolve into the history, then sharpening to the target
        IDirect3DTexture9* show = src;
        if (s_taaRun) {
            int i = s_taaSeq & 1;
            ++g_taaStat[0]; g_taaStat[1] += s_taaUse; g_taaStat[2] += s_taaMvOn;
            const bool ref = g_taaRef > 0 && SmaaPS(dev, kTaaRefPs, &s_psTaaRef);
            bool smaa = g_cfg.taaSmaa && !ref && g_tsDbg != 5 && SmaaStencil(dev, w, h);
            float c[24] = {s_taaUse && g_tsDbg != 2 ? 1.f : 0.f, smaa ? 1.f : 0.f, s_taaMvOn && g_tsDbg != 6 ? 1.f : 0.f, g_tsDbg == 1 ? 1.f : 0.f,
                           s_taaJx, s_taaJy, 1.f / 32.f, 0.3f,
                           1.5f, 1.0f, 1.0f, 0.03f,
                           0.4f, 4.5f, 4.5f, 0.24f, s_tsDepthU, s_tsDepthV, 0.f, 0.f}; c[1] = 0.5f;
            // How long an old frame may be seen is a matter of time, not of frames: at 240 frames a second the new one gets a smaller share,
            // so that four times as many make up the picture. Grass that sways has even edges then.
            { static float dt = 1.f / 60.f; dt += (std::min(1.f / 30.f, std::max(1.f / 500.f, g_dt)) - dt) * 0.05f; const float k = g_taaRate ? 1.f : std::min(1.f, std::max(0.3f, dt * 60.f)); c[7] = 1.f - powf(1.f - c[7], sqrtf(k)); c[12] = 1.f - powf(1.f - c[12], k); c[15] = g_taaGrassOff ? 0.f : 1.f - powf(1.f - c[15], k); c[1] = 1.f - powf(1.f - c[1], k);
              // Many frames a second can each be sharp and rough; the fewer there are, the softer each of them must be.
              const float slow = (k - 0.3f) / 0.7f; c[20] = 8.f - 3.5f * slow; c[22] = 0.5f - 0.2f * slow;
              static float at = 0, one = 1; if (at != c[20]) {         // what the nine weights add up to, on the average of the places in a pixel
                  at = c[20]; double sum = 0;
                  for (int i = 1; i <= 16; ++i) for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) { const double a = x - (Halton(i, 2) - 0.5), b = y - (Halton(i, 3) - 0.5); sum += exp(-at * (a * a + b * b)); }
                  one = (float)(16.0 / sum);
              }
              c[21] = one; }
            { const uint32_t k = s_taaSeq & 1023; const float x = k * 0.7548777f, y = k * 0.5698403f; c[18] = x - floorf(x) - 0.5f; c[19] = y - floorf(y) - 0.5f; }
            if (ref) { c[0] = s_taaRefDone < g_taaRef ? 1.f / (s_taaRefDone + 1) : 0.f; if (s_taaRefDone < g_taaRef) ++s_taaRefDone; }
            GpuProfLabel(dev, "TAA");
            if (g_rec.on && !g_rec.phase) {
                float hd[40] = {s_taaJx, s_taaJy, s_taaUse ? 1.f : 0.f, s_taaMvOn ? 1.f : 0.f}; memcpy(hd + 4, s_taaR, 64); memcpy(hd + 20, s_recR, 64); fwrite(hd, 4, 40, g_rec.f);
                IDirect3DSurface9* q = nullptr; src->GetSurfaceLevel(0, &q); RecSave(dev, q, D3DFMT_A8R8G8B8, 4, false); q->Release();
                static IDirect3DTexture9* full = nullptr; static IDirect3DPixelShader9* ps = nullptr;
                if (!full) dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &full, nullptr);
                SmaaPS(dev, "sampler2D s2 : register(s2); float4 cU : register(c9); float4 main(float2 uv : TEXCOORD0) : COLOR { return DEPTH(tex2Dlod(s2, float4(uv * cU.xy, 0, 0)).r); }", &ps);
                full->GetSurfaceLevel(0, &q); dev->SetRenderTarget(0, q); dev->SetVertexShader(s_smVsCopy); dev->SetPixelShader(ps); dev->SetVertexShaderConstantF(0, half, 1);
                const float u[4] = {s_tsDepthU, s_tsDepthV, 0, 0}; dev->SetPixelShaderConstantF(9, u, 1); dev->SetTexture(2, s_tsDepth); SmaaSampler(dev, 2, false, FALSE); SmaaQuad(dev); dev->SetTexture(2, nullptr);
                RecSave(dev, q, D3DFMT_R32F, 4, false); q->Release();
                if (s_taaMvOn) { s_taaMv->GetSurfaceLevel(0, &q); RecSave(dev, q, D3DFMT_A16B16G16R16F, 8, false); q->Release(); }
            }
            IDirect3DSurface9 *sh = nullptr, *sd = nullptr, *rt1 = nullptr;
            s_taaHist[i]->GetSurfaceLevel(0, &sh);
            s_taaDepth[i]->GetSurfaceLevel(0, &sd);
            dev->GetRenderTarget(1, &rt1);
            for (DWORD st = 0; st < 8; ++st) dev->SetTexture(st, nullptr);
            dev->SetRenderTarget(0, sh);
            if (!ref) dev->SetRenderTarget(1, sd);
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            dev->SetRenderState(D3DRS_COLORWRITEENABLE1, 0xF);
            dev->SetVertexShader(s_smVsCopy); dev->SetPixelShader(ref ? s_psTaaRef : s_smPsTaa);
            dev->SetVertexShaderConstantF(0, half, 1);
            dev->SetPixelShaderConstantF(0, rtm, 1);
            dev->SetPixelShaderConstantF(1, s_taaR, 4);
            dev->SetPixelShaderConstantF(5, c, 6);
            dev->SetTexture(0, src); SmaaSampler(dev, 0, false, FALSE);
            dev->SetTexture(1, s_taaHist[i ^ 1]); SmaaSampler(dev, 1, !ref, FALSE);
            dev->SetTexture(2, s_tsDepth); SmaaSampler(dev, 2, false, FALSE);
            dev->SetTexture(3, s_taaDepth[i ^ 1]); SmaaSampler(dev, 3, false, FALSE);
            dev->SetTexture(4, s_taaMv); SmaaSampler(dev, 4, false, FALSE);
            dev->SetTexture(6, s_taaHist[i ^ 1]); SmaaSampler(dev, 6, false, FALSE);
            SmaaQuad(dev);
            for (DWORD st = 0; st < 8; ++st) dev->SetTexture(st, nullptr);
            dev->SetRenderTarget(1, rt1);
            if (rt1) rt1->Release();
            if (smaa) SmaaFill(dev, src, s_taaHist[i], sh, half, rtm);      // SMAA Ultra where there was no history
            sh->Release(); sd->Release();
            show = s_taaHist[i];
            if (g_rec.on && g_rec.phase == g_rec.refs) { IDirect3DSurface9* q = nullptr; s_taaHist[i]->GetSurfaceLevel(0, &q); RecSave(dev, q, D3DFMT_A16B16G16R16F, 8, false); q->Release(); }
        }
        // TAA SHARPNESS, from the history to the target
        GpuProfLabel(dev, "TAA sharpness");
        float cs[4] = {0.f, g_tsDbg == 4 || g_taaRef ? 0.f : std::min(1.f, std::max(0.f, g_cfg.taaSharp)), 1.f, 0.f};
        dev->SetRenderTarget(0, rt);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, srgbWrite);
        dev->SetVertexShader(s_smVsCopy); dev->SetPixelShader(s_smPsCas);
        dev->SetVertexShaderConstantF(0, half, 1);
        dev->SetPixelShaderConstantF(0, rtm, 1);
        dev->SetPixelShaderConstantF(1, cs, 1);
        dev->SetTexture(0, show); SmaaSampler(dev, 0, false, show == src ? srgbRead : FALSE);
        SmaaQuad(dev);
        dev->SetTexture(0, nullptr);
    } else if (mode <= 1) {                              // a copy, or FXAA: one pass
        dev->SetRenderTarget(0, rt);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, srgbWrite);
        dev->SetVertexShader(s_smVsCopy); dev->SetPixelShader(mode ? s_smPsFxaa : s_smPsCopy);
        dev->SetVertexShaderConstantF(0, half, 1);
        dev->SetPixelShaderConstantF(0, rtm, 1);
        dev->SetTexture(0, src); SmaaSampler(dev, 0, mode != 0, srgbRead);
        SmaaQuad(dev);
    } else {
        const SmaaPreset& p = kSmaa[mode == 7 ? 3 : mode - 2];
        float pre[4] = {p.threshold, p.steps, p.diag, p.corner};
        float sub[4] = {0, 0, 0, 0};
        bool ts = mode == 7 && s_tsRun;
        if (ts) { float k = s_tsIdx ? 2.f : 1.f; sub[0] = sub[1] = sub[2] = k; }
        float vc[12] = {half[0], half[1], 0, 0, rtm[0], rtm[1], rtm[2], rtm[3], pre[0], pre[1], pre[2], pre[3]};
        SmaaPasses(dev, src, ts ? nullptr : rt, p, vc, rtm, sub, srgbRead, srgbWrite);
        if (ts) {
            // 4: the resolve: this frame's SMAA picture, sharpened, with the previous one's, into the target; the
            // sharpened picture and the depth are kept for the frames to come (three targets at once)
            float sj = s_tsIdx ? -1.f : 1.f;
            float t[12] = {s_tsUse && g_tsDbg != 2 ? 1.f : 0.f, s_tsUse ? 1.f : 0.f, 0.5f, g_tsDbg == 1 ? 1.f : 0.f,
                           1e4f, 1.25f, 0.03f, 64.f, sj, sj, g_tsDbg == 5 ? 10.f : 0.01f, g_tsDbg == 4 ? 0.f : 0.4f};
            float t2[4] = {s_tsUse2 && g_tsDbg != 2 ? 1.f : 0.f, 0.01f, 0.5f, g_tsDbg == 6 ? 1.f : 0.f};
            IDirect3DSurface9 *sh = nullptr, *sd = nullptr, *rt1 = nullptr, *rt2 = nullptr;
            s_tsHist[s_tsSlot]->GetSurfaceLevel(0, &sh);
            s_tsDepthCopy[s_tsIdx]->GetSurfaceLevel(0, &sd);
            dev->GetRenderTarget(1, &rt1); dev->GetRenderTarget(2, &rt2);
            dev->SetRenderTarget(0, rt);
            dev->SetRenderTarget(1, sh);
            dev->SetRenderTarget(2, sd);
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            dev->SetRenderState(D3DRS_COLORWRITEENABLE1, 0xF);
            dev->SetRenderState(D3DRS_COLORWRITEENABLE2, 0xF);
            dev->SetVertexShader(s_smVsCopy); dev->SetPixelShader(s_smPsTsResolve);
            dev->SetVertexShaderConstantF(0, half, 1);
            dev->SetPixelShaderConstantF(0, rtm, 1);
            dev->SetPixelShaderConstantF(1, s_tsR, 4);
            dev->SetPixelShaderConstantF(5, t, 3);
            dev->SetPixelShaderConstantF(8, s_tsR2, 4);
            dev->SetPixelShaderConstantF(12, t2, 1);
            dev->SetTexture(0, s_smEdges); SmaaSampler(dev, 0, false, FALSE);
            dev->SetTexture(1, s_tsHist[(s_tsSlot + 2) % 3]); SmaaSampler(dev, 1, true, FALSE);
            dev->SetTexture(2, s_tsDepth); SmaaSampler(dev, 2, false, FALSE);
            dev->SetTexture(3, s_tsDepthCopy[s_tsIdx ^ 1]); SmaaSampler(dev, 3, false, FALSE);
            dev->SetTexture(4, s_tsHist[(s_tsSlot + 1) % 3]); SmaaSampler(dev, 4, true, FALSE);
            dev->SetTexture(5, s_smWeights); SmaaSampler(dev, 5, false, FALSE);
            SmaaQuad(dev);
            for (DWORD st = 0; st < 6; ++st) dev->SetTexture(st, nullptr);
            dev->SetRenderTarget(1, rt1); dev->SetRenderTarget(2, rt2);
            if (rt1) rt1->Release();
            if (rt2) rt2->Release();
            sh->Release(); sd->Release();
        }
    }
    // the game's state as it was
    dev->SetRenderTarget(0, rt);
    dev->SetDepthStencilSurface(ds);
    if (ds) ds->Release();
    s_smState->Apply();
    g_modDraw = false;
    return true;
}
static const char* AaName(int mode) { return mode == 0 ? "off" : mode == 1 ? "FXAA" : mode == 6 ? "FXAA Ultra" : mode == 7 ? "Temporal SMAA" : mode == 8 ? "TAA" : kSmaa[mode - 2].name; }
static void AaDevice(IDirect3DDevice9* dev) {
    if (s_smDev == dev) return;
    if (s_smDev) {           // a new device: what belonged to the old one is gone with it
        s_lastReal = s_lastOurs = nullptr; s_tileTex = nullptr; s_tileVb = nullptr; s_tileIb = nullptr; s_tileVs[0] = s_tileVs[1] = s_tileVs[2] = nullptr; s_smPsTiles = nullptr; s_tilesOk = 0;
        s_smEdges = s_smWeights = s_smColor = s_areaTex = s_searchTex = nullptr; s_smState = nullptr; s_smStencil = nullptr; s_smMask = nullptr; s_smW = s_smH = 0;
        s_smVsEdge = s_smVsWeight = s_smVsBlend = s_smVsCopy = nullptr;
        s_smPsEdge = s_smPsWeight[0] = s_smPsWeight[1] = s_smPsBlend = s_smPsCopy = s_smPsFxaa = s_smPsFxaaUltra = s_smPsCas = nullptr;
        s_smPsTsResolve = s_smPsTaa = s_psTaaRef = s_smPsEdgeTaa = s_smPsBlendTaa = s_smPsMaskTaa = nullptr;
        s_tsHist[0] = s_tsHist[1] = s_tsHist[2] = s_tsDepthCopy[0] = s_tsDepthCopy[1] = s_tsDepth = nullptr;
        s_taaHist[0] = s_taaHist[1] = s_taaMv = s_taaDepth[0] = s_taaDepth[1] = nullptr; s_taaW = s_taaH = 0; s_taaHistOk = false;
        s_tsDepthW = s_tsDepthH = s_tsW = s_tsH = 0; s_tsHistOk = s_tsHist2Ok = false;
    }
    s_smDev = dev;
}

// Temporal SMAA's frame: its textures, and the motion from the previous frame's camera to this one's.
static bool TsInverse(const double* m, double* o) {
    double a[4][8];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 8; ++c) a[r][c] = c < 4 ? m[r * 4 + c] : (c - 4 == r ? 1 : 0);
    for (int c = 0; c < 4; ++c) {
        int piv = c;
        for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[piv][c])) piv = r;
        if (fabs(a[piv][c]) < 1e-12) return false;
        if (piv != c) for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[piv][k]);
        double d = a[c][c];
        for (int k = 0; k < 8; ++k) a[c][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) { double f = a[r][c]; for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k]; }
    }
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) o[r * 4 + c] = a[r][c + 4];
    return true;
}
// Clip now -> clip in an earlier frame (m: this frame's view-projection, inv its inverse, pm the earlier one's);
// false for a cut (another camera, a teleport).
static bool TsMotion(const double* m, const double* inv, const double* pm, float* out) {
    double r[16];
    for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) {
        double v = 0; for (int k = 0; k < 4; ++k) v += pm[a * 4 + k] * inv[k * 4 + b]; r[a * 4 + b] = v;
    }
    double fc = sqrt(m[12] * m[12] + m[13] * m[13] + m[14] * m[14]), fp = sqrt(pm[12] * pm[12] + pm[13] * pm[13] + pm[14] * pm[14]);
    double dot = fc > 0 && fp > 0 ? (m[12] * pm[12] + m[13] * pm[13] + m[14] * pm[14]) / (fc * fp) : 0;
    double pc[4], pp[4], ip[16];
    bool posOk = TsInverse(pm, ip);
    for (int a = 0; a < 4; ++a) { pc[a] = inv[a * 4 + 3]; pp[a] = posOk ? ip[a * 4 + 3] : 0; }
    double jump = 0;
    if (posOk && fabs(pc[3]) > 1e-9 && fabs(pp[3]) > 1e-9)
        for (int a = 0; a < 3; ++a) { double d = pc[a] / pc[3] - pp[a] / pp[3]; jump += d * d; }
    for (int i = 0; i < 16; ++i) out[i] = (float)r[i];
    return dot > 0.9 && posOk && jump < 210.0 * 210.0;
}
// TAA's frame: its textures (history, depth, character masks) and the camera's motion.
static bool TaaPrepare(IDirect3DDevice9* dev, const D3DSURFACE_DESC& rd) {
    if (s_taaFailed || !s_tsDepth) return false;
    if (s_tsDepthW != rd.Width || s_tsDepthH != rd.Height) {
        s_taaFailed = true;
        Log("TAA: the scene depth is %ux%u, the picture %ux%u: no TAA", s_tsDepthW, s_tsDepthH, rd.Width, rd.Height);
        return false;
    }
    if (!s_taaHist[0] || s_taaW != rd.Width || s_taaH != rd.Height || s_taaFmt != rd.Format) {
        IDirect3DTexture9** t[] = {&s_taaHist[0], &s_taaHist[1], &s_taaMv, &s_taaDepth[0], &s_taaDepth[1]};
        for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
        D3DCAPS9 caps = {};
        dev->GetDeviceCaps(&caps);
        HRESULT hr = caps.NumSimultaneousRTs >= 2 ? S_OK : E_FAIL;
        // targets drawn at once have the same size per pixel, unless the graphics card says it can mix them
        const D3DFORMAT df = (caps.PrimitiveMiscCaps & D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS) ? D3DFMT_G16R16F : D3DFMT_G32R32F;
        for (int i = 0; i < 2 && SUCCEEDED(hr); ++i) {
            hr |= dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &s_taaHist[i], nullptr);
            hr |= dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, df, D3DPOOL_DEFAULT, &s_taaDepth[i], nullptr);
        }
        if (SUCCEEDED(hr)) hr |= dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &s_taaMv, nullptr);
        if (FAILED(hr) || !s_taaHist[0] || !s_taaHist[1] || !s_taaMv || !s_taaDepth[0] || !s_taaDepth[1]) {
            for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
            s_taaFailed = true; Log("TAA: no room for its pictures at %ux%u: no TAA", rd.Width, rd.Height);
            return false;
        }
        s_taaW = rd.Width; s_taaH = rd.Height; s_taaFmt = rd.Format; s_taaHistOk = false; s_taaMvOn = false;
        Log("TAA: pictures %ux%u, 16-bit floats", rd.Width, rd.Height);
    }
    TaaOffset(s_taaSeq, &s_taaJx, &s_taaJy);
    float vp[16];
    s_taaUse = false;
    if (!ShadersWorldCamera(vp)) { ++g_taaStat[4]; s_taaHistOk = false; return true; }
    double m[16], inv[16];
    for (int i = 0; i < 16; ++i) m[i] = vp[i];
    if (!TsInverse(m, inv)) { ++g_taaStat[5]; s_taaHistOk = false; return true; }
    if (s_taaHistOk) { double pm[16]; Since(s_taaPrevM, s_taaOrg, pm); s_taaUse = TsMotion(m, inv, pm, s_taaR); g_taaStat[6] += !s_taaUse; }
    if (g_rec.on && !g_rec.phase) { double pm[16]; Since(s_recM, s_recOrg, pm); TsMotion(m, inv, pm, s_recR); for (int i = 0; i < 16; ++i) s_recM[i] = m[i]; memcpy(s_recOrg, g_cam.org, 12); }
    for (int i = 0; i < 16; ++i) s_taaPrevM[i] = m[i];
    memcpy(s_taaOrg, g_cam.org, 12);
    s_taaHistOk = true;
    return true;
}
static bool TsPrepare(IDirect3DDevice9* dev, const D3DSURFACE_DESC& rd) {
    if (s_tsFailed || !s_tsDepth) return false;
    if (s_tsDepthW != rd.Width || s_tsDepthH != rd.Height) {
        s_tsFailed = true;
        Log("Temporal SMAA: the scene depth is %ux%u, the picture %ux%u: SMAA Ultra instead", s_tsDepthW, s_tsDepthH, rd.Width, rd.Height);
        return false;
    }
    if (!s_tsHist[0] || s_tsW != rd.Width || s_tsH != rd.Height || s_tsFmt != rd.Format) {
        IDirect3DTexture9** t[] = {&s_tsHist[0], &s_tsHist[1], &s_tsHist[2], &s_tsDepthCopy[0], &s_tsDepthCopy[1]};
        for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
        D3DCAPS9 caps = {};
        dev->GetDeviceCaps(&caps);
        HRESULT hr = caps.NumSimultaneousRTs >= 3 ? S_OK : E_FAIL;
        for (int i = 0; i < 3 && SUCCEEDED(hr); ++i) hr |= dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, rd.Format, D3DPOOL_DEFAULT, &s_tsHist[i], nullptr);
        for (int i = 0; i < 2 && SUCCEEDED(hr); ++i) hr |= dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &s_tsDepthCopy[i], nullptr);
        if (FAILED(hr) || !s_tsHist[0] || !s_tsHist[1] || !s_tsHist[2] || !s_tsDepthCopy[0] || !s_tsDepthCopy[1]) {
            for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
            s_tsFailed = true; Log("Temporal SMAA: no room for its pictures at %ux%u (or fewer than 3 render targets at once): SMAA Ultra instead", rd.Width, rd.Height);
            return false;
        }
        s_tsW = rd.Width; s_tsH = rd.Height; s_tsFmt = rd.Format; s_tsHistOk = s_tsHist2Ok = false;
        Log("Temporal SMAA: pictures %ux%u", rd.Width, rd.Height);
    }
    float vp[16];
    s_tsUse = s_tsUse2 = false;
    if (!ShadersWorldCamera(vp)) { s_tsHistOk = s_tsHist2Ok = false; return true; }   // no world drawn this frame
    double m[16], inv[16];
    for (int i = 0; i < 16; ++i) m[i] = vp[i];
    if (!TsInverse(m, inv)) { s_tsHistOk = s_tsHist2Ok = false; return true; }
    double pm[16];
    if (s_tsHistOk) { Since(s_tsPrevM, s_tsOrg, pm); s_tsUse = TsMotion(m, inv, pm, s_tsR); }
    if (s_tsHist2Ok && s_tsUse) { Since(s_tsPrev2M, s_ts2Org, pm); s_tsUse2 = TsMotion(m, inv, pm, s_tsR2); }
    memcpy(s_ts2Org, s_tsOrg, 12); memcpy(s_tsOrg, g_cam.org, 12);
    for (int i = 0; i < 16; ++i) { s_tsPrev2M[i] = s_tsPrevM[i]; s_tsPrevM[i] = m[i]; }
    s_tsHist2Ok = s_tsHistOk;
    s_tsHistOk = true;
    return true;
}

// With TAA the game draws its last picture into s_smColor instead of the back buffer: TAA reads it there, with no copy.
// (s_lastReal: the back buffer that is meant, s_lastOurs: s_smColor's surface)
static void LastDrop() { if (s_lastReal) s_lastReal->Release(); if (s_lastOurs) s_lastOurs->Release(); s_lastReal = s_lastOurs = nullptr; }
static bool ColorTexture(IDirect3DDevice9* dev, const D3DSURFACE_DESC& rd) {
    if (s_smColor) { D3DSURFACE_DESC cd; s_smColor->GetLevelDesc(0, &cd); if (cd.Width != rd.Width || cd.Height != rd.Height || cd.Format != rd.Format) { s_smColor->Release(); s_smColor = nullptr; } }
    if (!s_smColor && FAILED(dev->CreateTexture(rd.Width, rd.Height, 1, D3DUSAGE_RENDERTARGET, rd.Format, D3DPOOL_DEFAULT, &s_smColor, nullptr))) s_smColor = nullptr;
    return s_smColor != nullptr;
}
void AaTakePicture(IDirect3DDevice9* dev) {                      // before the draw of the game's last shader
    if (!TaaOn() || g_aaDone || s_lastReal || !g_cam.ok || s_smFailed || s_smDev != dev || !s_smPsTaa) return;
    IDirect3DSurface9* rt = nullptr; D3DSURFACE_DESC rd; IDirect3DTexture9* t = nullptr; D3DVIEWPORT9 v;
    if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;
    const bool was = g_modDraw; g_modDraw = true;
    if (SUCCEEDED(rt->GetContainer(kIID_Texture9, (void**)&t)) && t) t->Release();                   // (that can be read as it is)
    else if (SUCCEEDED(rt->GetDesc(&rd)) && rd.MultiSampleType == D3DMULTISAMPLE_NONE && (int)rd.Width == g_bbW && (int)rd.Height == g_bbH && SUCCEEDED(dev->GetViewport(&v)) &&
             ColorTexture(dev, rd) && SUCCEEDED(s_smColor->GetSurfaceLevel(0, &s_lastOurs))) {
        if (SUCCEEDED(dev->SetRenderTarget(0, s_lastOurs))) { dev->SetViewport(&v); s_lastReal = rt; rt = nullptr; } else LastDrop();
    }
    g_modDraw = was;
    if (rt) rt->Release();
}
IDirect3DSurface9* AaPictureFor(IDirect3DSurface9* s) { return s_lastReal && s == s_lastReal ? s_lastOurs : s; }        // for the game's SetRenderTarget
static IDirect3DSurface9* AaBackIsReal(IDirect3DDevice9* dev) {   // the back buffer is the game's target again
    IDirect3DSurface9* now = nullptr; dev->GetRenderTarget(0, &now);
    if (now == s_lastOurs) { const bool was = g_modDraw; g_modDraw = true; D3DVIEWPORT9 v; dev->GetViewport(&v); dev->SetRenderTarget(0, s_lastReal); dev->SetViewport(&v); g_modDraw = was; }
    if (now) now->Release();
    return s_lastReal;
}
void AaPictureBack(IDirect3DDevice9* dev) {                      // no anti-aliasing came: the picture goes where it was meant for
    if (!s_lastReal) return;
    AaBackIsReal(dev);
    const bool was = g_modDraw; g_modDraw = true; dev->StretchRect(s_lastOurs, nullptr, s_lastReal, nullptr, D3DTEXF_NONE); g_modDraw = was;
    LastDrop();
}
// The picture on the back buffer, smoothed in place (through a copy of it, or from s_smColor when it is there already).
// where: for the log.
static bool AaOnBackBuffer(IDirect3DDevice9* dev, IDirect3DSurface9* rt, const char* where) {
    int mode = g_cfg.aaMode; const bool there = s_lastReal != nullptr;
    g_aaDone = true;
    if (mode <= 0 || mode > 8 || s_smFailed) return false;
    GpuProfLabel(dev, "copy for anti-aliasing");
    static int lastMode = -1;
    if (mode != lastMode) { lastMode = mode; s_tsHistOk = s_tsHist2Ok = s_taaHistOk = false; s_taaMvOn = false; }
    AaDevice(dev);
    D3DSURFACE_DESC rd;
    if (FAILED(rt->GetDesc(&rd)) || rd.MultiSampleType != D3DMULTISAMPLE_NONE) return false;
    // TAA draws into its history first, so it can read the picture itself when that is a texture
    IDirect3DTexture9* own = nullptr; IDirect3DBaseTexture9* bt = nullptr;
    if (mode == 8 && !there && SUCCEEDED(rt->GetContainer(IID_IDirect3DBaseTexture9, (void**)&bt)) && bt) { if (bt->GetType() == D3DRTYPE_TEXTURE) own = (IDirect3DTexture9*)bt; else bt->Release(); }
    { static int said = 0; const int now = own || there ? 1 : 2; if (g_cfg.dbgRemote && mode == 8 && s_smPsTaa && said != now) { said = now; Log("TAA: the picture is %s", now == 1 ? "read where it is" : "copied"); } }
    struct Rel { IDirect3DTexture9* t; ~Rel() { if (t) t->Release(); } } rel{own};
    if (!there && !ColorTexture(dev, rd)) return false;
    // Temporal SMAA's and TAA's shaders are made in the background the first time (see ShaderLater): until then
    // Temporal SMAA shows SMAA Ultra and TAA FXAA Ultra. Both are started once any anti-aliasing runs, one after
    // the other, so switching to them later is quick.
    bool tsDone = s_smPsTsResolve || s_jobTs.state >= 2, taaDone = s_smPsTaa || s_jobTaa.state >= 2;
    if ((mode == 8 || tsDone) && !taaDone && s_jobTaa.state == 0) TaaShaderReady(dev);     // the chosen mode's first
    if ((mode != 8 || taaDone) && !tsDone && s_jobTs.state == 0) TsShaderReady(dev);
    int run = mode == 8 && !TaaShaderReady(dev) ? 6 : mode;
    s_tsRun = run == 7 && TsShaderReady(dev) && TsPrepare(dev, rd);
    s_taaRun = run == 8 && TaaPrepare(dev, rd);
    const bool direct = own && s_taaRun; HRESULT hr = S_OK;
    if (!direct && !there) {
        IDirect3DSurface9* cs = nullptr;
        s_smColor->GetSurfaceLevel(0, &cs);
        g_modDraw = true;
        hr = dev->StretchRect(rt, nullptr, cs, nullptr, D3DTEXF_NONE);
        g_modDraw = false;
        cs->Release();
    }
    bool ran = SUCCEEDED(hr) && AaRun(dev, direct ? own : s_smColor, rt, run, FALSE, FALSE);
    if (s_tsRun) { if (!ran) s_tsHistOk = s_tsHist2Ok = false; s_tsIdx ^= 1; s_tsSlot = (s_tsSlot + 1) % 3; }
    if (s_taaRun) { if (!ran) s_taaHistOk = false; ++s_taaSeq; }
    s_taaMvOn = false;
    s_tsRun = s_taaRun = false;
    if (!ran) return false;
    static int logged = -1;
    static const char* lastWhere = nullptr;
    if (logged != mode || lastWhere != where) { logged = mode; lastWhere = where; Log("Anti-aliasing: %s at %ux%u, %s", AaName(mode), rd.Width, rd.Height, where); }
    return true;
}
// The world is drawn and the HUD is not yet (engine.cpp): anti-aliasing, then the mod's effects, on the picture in rt.
bool PostFxRender(IDirect3DDevice9* dev, IDirect3DSurface9* bb);
#include "lens.inc"
void PostFxAaNow(IDirect3DDevice9* dev) {
    IDirect3DSurface9* rt = nullptr;
    if (g_aaDone || !g_cam.ok || FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;      // no world in this frame: a menu's or a film's picture
    if (s_lastReal) { rt->Release(); rt = AaBackIsReal(dev); rt->AddRef(); }
    if (AaOnBackBuffer(dev, rt, "before the HUD")) LastDrop(); else AaPictureBack(dev);
    GpuProfLabel(dev, "effects page");
    LensRender(dev, rt);
    PostFxRender(dev, rt);
    GpuProfLabel(dev, "HUD");
    rt->Release();
}
void PostFxAaPresent(IDirect3DDevice9* dev) { (void)dev; g_aaDone = false; }

static bool Neutral(const Settings& c) {
    auto z = [](float v) { return fabsf(v) < 0.001f; };
    return z(c.sharpen) && !c.vignetteOn && !c.chromaOn && !c.grainOn && z(c.brightness) && z(c.contrast - 1.f) && z(c.saturation - 1.f) && z(c.vibrance) && z(c.gamma - 1.f) && z(c.temperature);
}
bool PostFxRender(IDirect3DDevice9* dev, IDirect3DSurface9* bb) {
    if (s_dev && s_dev != dev) {
        // a new device: the old objects belonged to the old one, drop them
        s_vs = nullptr; s_psBright = s_psBlur = s_psFinal = nullptr;
        s_scene = s_half = s_q1 = s_q2 = nullptr;
        s_w = s_h = 0; s_shaderFailed = false;
    }
    s_dev = dev;
    ++s_frame;
    if (!CreateShaders(dev)) return false;
    if (Neutral(g_cfg)) return true;           // nothing to change in the picture: 0.27 ms of a 4K frame saved
    D3DSURFACE_DESC bd; bb->GetDesc(&bd);
    if (bd.MultiSampleType != D3DMULTISAMPLE_NONE || !EnsureTargets(dev, bd.Width, bd.Height, bd.Format)) return false;
    static IDirect3DStateBlock9* sb = nullptr; static IDirect3DDevice9* sbDev = nullptr;
    if (sbDev != dev) { sb = nullptr; sbDev = dev; }
    if (!sb && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &sb))) { sb = nullptr; return false; }
    sb->Capture(); g_modDraw = true;
    IDirect3DSurface9* ds0 = nullptr; dev->GetDepthStencilSurface(&ds0);

    IDirect3DSurface9 *sScene, *sHalf, *sQ1, *sQ2;
    s_scene->GetSurfaceLevel(0, &sScene); s_half->GetSurfaceLevel(0, &sHalf);
    s_q1->GetSurfaceLevel(0, &sQ1); s_q2->GetSurfaceLevel(0, &sQ2);
    dev->StretchRect(bb, nullptr, sScene, nullptr, D3DTEXF_NONE);

    // fixed pipeline state for full screen passes
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    for (int s = 0; s < 2; ++s) {
        dev->SetSamplerState(s, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(s, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        dev->SetSamplerState(s, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(s, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(s, D3DSAMP_SRGBTEXTURE, FALSE);
        dev->SetSamplerState(s, D3DSAMP_MAXANISOTROPY, 1);
    }
    dev->SetVertexShader(s_vs);
    dev->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1);
    dev->SetDepthStencilSurface(nullptr);

    const Settings& c = g_cfg;
    IDirect3DTexture9* src = s_scene;

    const bool bloom = false;
    float k[7][4] = {
        {c.sharpen, c.chromaOn ? c.chroma : 0.f, 0.f, 0.f},
        {c.brightness, c.contrast, c.saturation, c.vibrance},
        {c.gamma, c.temperature, 0.f, 0.f},
        {0.f, 0.f, 0.f, c.vignetteOn ? c.vignette : 0.f},
        {0.75f, 0.45f, c.grainOn ? c.grain : 0.f, (float)(s_frame % 10000)},
        {(float)c.dither, 0.f, std::max(1.f, (float)s_h / 1440.f), 0.f},
        {(float)s_w / (float)s_h, c.sharpen > 0.f ? c.sharpen : 0.f, 0, 0}};
    dev->SetPixelShaderConstantF(1, &k[0][0], 7);
    Pass(dev, s_psFinal, bb, src, bloom ? s_q2 : nullptr, s_w, s_h);

    dev->SetTexture(0, nullptr);
    dev->SetTexture(1, nullptr);
    sScene->Release(); sHalf->Release(); sQ1->Release(); sQ2->Release();
    dev->SetRenderTarget(0, bb); dev->SetDepthStencilSurface(ds0); if (ds0) ds0->Release();
    sb->Apply(); g_modDraw = false;
    return true;
}
