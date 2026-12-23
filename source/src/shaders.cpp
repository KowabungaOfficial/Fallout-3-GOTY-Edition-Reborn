#include <map>
// The game's draws: which of its shaders each one uses (told by name: the shader packages in Data\Shaders name them), the
// switches for single effects, and a list of a frame's draws for finding things (debug).
#include "common.h"
#include "cfg.h"
#include "scene.h"
#include <unordered_map>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <algorithm>

volatile bool g_modDraw = false;
struct Sh { char name[28]; };
static std::unordered_map<uint32_t, std::string> s_names;      // hash of the code -> name in the package
static std::unordered_map<void*, std::string> s_ps;
struct Vs { std::string name; VsPlace at; };
static std::unordered_map<void*, Vs> s_vs;
static const VsPlace kNoPlace; static const VsPlace* s_place = &kNoPlace;
static float s_vsC[256][4];                                    // the vertex shader's constants, as the game set them
static const std::string kNone = "-", kUnknown = "?";
static const std::string *s_curPs = &kNone, *s_curVs = &kNone;

static uint32_t Fnv(const void* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; ++i) { h ^= ((const uint8_t*)p)[i]; h *= 16777619u; } return h; }
static size_t CodeBytes(const DWORD* c) {
    size_t i = 1;
    while (c[i] != 0x0000FFFF) { if ((c[i] & 0xFFFF) == 0xFFFE) i += 1 + ((c[i] >> 16) & 0x7FFF); else if (*c >= 0xFFFE0200) i += 1 + ((c[i] >> 24) & 0xF); else ++i; if (i > 200000) break; }
    return (i + 1) * 4;
}
static void LoadNames() {
    static bool done = false; if (done) return; done = true;
    int pkg = ((int (__cdecl*)())0xb02460)();
    wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lsData\\Shaders\\shaderpackage%03d.sdp", g_gameDir.c_str(), pkg);
    FILE* f = _wfopen(p, L"rb"); if (!f) { Log("Shader package %d not found", pkg); return; }
    uint32_t h[3]; std::vector<uint8_t> code; char nm[256]; uint32_t n;
    if (fread(h, 4, 3, f) == 3) for (uint32_t i = 0; i < h[1]; ++i) {
        if (fread(nm, 1, 256, f) != 256 || fread(&n, 4, 1, f) != 1 || n > 1000000) break;
        code.resize(n); if (fread(code.data(), 1, n, f) != n) break;
        nm[255] = 0; s_names[Fnv(code.data(), CodeBytes((const DWORD*)code.data()))] = nm;
    }
    fclose(f);
    Log("Shader package %d: %u names", pkg, (unsigned)s_names.size());
}
static std::string NameOf(const DWORD* fn) {
    LoadNames(); auto it = s_names.find(Fnv(fn, CodeBytes(fn)));
    if (it != s_names.end()) return it->second;
    char b[32]; snprintf(b, sizeof(b), "?%08x", Fnv(fn, CodeBytes(fn))); return b;
}
// Where a vertex shader keeps the matrices that place its mesh: the package's shaders carry the names of their constants.
static VsPlace PlaceOf(const DWORD* c) {
    VsPlace r;
    for (size_t i = 1; c[i] != 0x0000FFFF && i < 200000;) {
        if ((c[i] & 0xFFFF) != 0xFFFE) { i += *c >= 0xFFFE0200 ? 1 + ((c[i] >> 24) & 0xF) : 1; continue; }
        const uint32_t n = (c[i] >> 16) & 0x7FFF;
        if (n > 7 && c[i + 1] == MAKEFOURCC('C', 'T', 'A', 'B')) {
            const uint8_t* b = (const uint8_t*)&c[i + 2]; const uint32_t *h = (const uint32_t*)b;
            for (uint32_t k = 0; k < h[3]; ++k) {
                const uint8_t* e = b + h[4] + k * 20; const char* nm = (const char*)b + *(const uint32_t*)e;
                const uint16_t set = *(const uint16_t*)(e + 4), reg = *(const uint16_t*)(e + 6), cnt = *(const uint16_t*)(e + 8);
                if (set != 2) continue;
                if ((!strcmp(nm, "ModelViewProj") || !strcmp(nm, "SkinModelViewProj")) && cnt == 4) r.mvp = reg;
                else if (!strcmp(nm, "Bones") && cnt == 54) { r.bones = reg; r.kind = MK_BONES; }
                else if (!strcmp(nm, "WindMatrices") && cnt == 16) { r.bones = reg; r.kind = MK_BRANCH; }
                else if (!strcmp(nm, "FogParam")) r.fog = reg;
            }
            break;
        }
        i += 1 + n;
    }
    return r;
}
static const void* s_stream0 = nullptr;                        // the vertex buffer in use (its place in memory tells meshes apart)
typedef HRESULT (WINAPI* SetVSC_t)(IDirect3DDevice9*, UINT, const float*, UINT);
static SetVSC_t o_SetVSC;
static IDirect3DQuery9* s_wqOpen = nullptr;                     // the count of the water's pixels, for a run of its draws (below)
static void WaterEnd() { s_wqOpen->Issue(D3DISSUE_END); s_wqOpen = nullptr; }
static HRESULT WINAPI Hk_SetVSC(IDirect3DDevice9* d, UINT r, const float* f, UINT n) {
    if (!g_modDraw && f && r < 256) memcpy(s_vsC[r], f, std::min(n, 256 - r) * 16);
    return o_SetVSC(d, r, f, n);
}
// Is the game drawing to its scene picture (16-bit floats, as large as the screen)?
bool SceneTargetNow(IDirect3DDevice9* d) {
    IDirect3DSurface9* s = nullptr; D3DSURFACE_DESC sd;
    if (FAILED(d->GetRenderTarget(0, &s)) || !s) return false;
    const bool ok = SUCCEEDED(s->GetDesc(&sd)) && (int)sd.Width == g_bbW && (int)sd.Height == g_bbH && sd.Format == D3DFMT_A16B16G16R16F;
    s->Release(); return ok;
}
void MotionFrame();
// After a draw of the game's: the fog of the world, and the motion of what moves.
static void AfterDraw(IDirect3DDevice9* d, const MotionCall& call) {
    if (!g_mainRt || (g_stage != ST_WORLD && g_stage != ST_HANDS)) return;
    if (g_stage == ST_WORLD && s_place->fog >= 0) SceneFog(s_vsC[s_place->fog]);
    if (!TaaOn() || s_place->mvp < 0 || s_place->kind == MK_NONE) return;
    DWORD zw = 0, ab = 0; d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); if (!zw) return;
    if (s_place->kind == MK_RIGID && !s_place->blend) { d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); if (ab && g_stage == ST_WORLD) return; }
    MotionDraw(d, s_vsC, *s_place, g_stage == ST_HANDS, s_stream0, call, s_curVs->c_str());
}
typedef HRESULT (WINAPI* CreatePS_t)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);
typedef HRESULT (WINAPI* CreateVS_t)(IDirect3DDevice9*, const DWORD*, IDirect3DVertexShader9**);
typedef HRESULT (WINAPI* SetPS_t)(IDirect3DDevice9*, IDirect3DPixelShader9*);
typedef HRESULT (WINAPI* SetVS_t)(IDirect3DDevice9*, IDirect3DVertexShader9*);
typedef HRESULT (WINAPI* DrawP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (WINAPI* DrawIP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (WINAPI* DrawPUP_t)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT (WINAPI* SetRT_t)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
typedef HRESULT (WINAPI* Clear_t)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
typedef HRESULT (WINAPI* Stretch_t)(IDirect3DDevice9*, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE);
static CreatePS_t o_CreatePS; static CreateVS_t o_CreateVS; static SetPS_t o_SetPS; static SetVS_t o_SetVS;
static DrawP_t o_DrawP; static DrawIP_t o_DrawIP; static DrawPUP_t o_DrawPUP; static SetRT_t o_SetRT; static Clear_t o_Clear; static Stretch_t o_Stretch;

// ------------------------------------------------------------------ debug: one frame's draws
static int s_list = 0;          // 1 armed, 2 this frame
static FILE* s_listF = nullptr;
static UINT s_lineTris = 0; static int s_same = 0; static std::string s_lastLine;
void DrawListNow() { if (!s_list) s_list = 1; }
void DrawListText(const char* t) { if (s_list == 2 && s_listF) { if (s_same) fprintf(s_listF, "    x%d %u triangles\n", s_same + 1, s_lineTris); s_same = 0; s_lastLine.clear(); fprintf(s_listF, "%s\n", t); } }
static void ListLine(const std::string& l, UINT tris = 0) {
    if (l == s_lastLine) { ++s_same; s_lineTris += tris; return; }
    if (s_same) fprintf(s_listF, "    x%d %u triangles\n", s_same + 1, s_lineTris);
    s_same = 0; s_lineTris = tris; s_lastLine = l; fprintf(s_listF, "%s\n", l.c_str());
}
static std::string SurfText(IDirect3DSurface9* s) {
    if (!s) return "none"; D3DSURFACE_DESC d; s->GetDesc(&d); char b[96];
    char fm[8] = {}; if ((DWORD)d.Format > 0xffff) memcpy(fm, &d.Format, 4); else snprintf(fm, 8, "%d", (int)d.Format);
    snprintf(b, sizeof(b), "%ux%u/%s/%p", d.Width, d.Height, fm, s); return b;
}
static void ListDraw(IDirect3DDevice9* d, UINT tris) {
    DWORD ab = 0, sb = 0, db = 0, z = 0, zw = 0, at = 0, st = 0, cw = 0;
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZENABLE, &z);
    d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_STENCILENABLE, &st); d->GetRenderState(D3DRS_COLORWRITEENABLE, &cw);
    char b[400]; int n = snprintf(b, sizeof(b), "  draw %s | %s  z%lu w%lu%s%s%s", s_curPs->c_str(), s_curVs->c_str(), z, zw, at ? " atest" : "", st ? " stencil" : "", cw != 15 ? " cw" : "");
    if (cw != 15) n += snprintf(b + n, sizeof(b) - n, "%lu", cw);
    if (ab) n += snprintf(b + n, sizeof(b) - n, " blend %lu/%lu", sb, db);
    if (s_curPs->compare(0, 2, "IS") == 0) for (DWORD i = 0; i < 5; ++i) {
        IDirect3DBaseTexture9* t = nullptr; d->GetTexture(i, &t); if (!t) continue;
        if (t->GetType() == D3DRTYPE_TEXTURE) { D3DSURFACE_DESC sd; ((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd); IDirect3DSurface9* sf = nullptr; ((IDirect3DTexture9*)t)->GetSurfaceLevel(0, &sf); n += snprintf(b + n, sizeof(b) - n, " s%lu=%ux%u/%d/%p", i, sd.Width, sd.Height, (int)sd.Format, sf); if (sf) sf->Release(); }
        t->Release();
    }
    static void* lastDs = nullptr; IDirect3DSurface9* ds = nullptr; d->GetDepthStencilSurface(&ds);
    if (ds != lastDs) { lastDs = ds; ListLine("  depth now " + SurfText(ds)); }
    if (ds) ds->Release();
    ListLine(b, tris);
}
char g_dbgSkip[32] = "";                                       // debug: the world's draws with this shader are left out
void SceneBloom(IDirect3DDevice9* d);
extern volatile LONG g_gpuProf; extern int g_gpuSplit; void GpuProfDraw(IDirect3DDevice9* d); void GpuProfTarget(IDirect3DDevice9* d, IDirect3DSurface9* s);
static HRESULT WINAPI Hk_SetRT(IDirect3DDevice9* d, DWORD i, IDirect3DSurface9* s) {
    if (s_list == 2 && !g_modDraw) { IDirect3DSurface9* ds = nullptr; d->GetDepthStencilSurface(&ds); char b[300]; snprintf(b, sizeof(b), "RT%lu %s  (depth %s)", i, SurfText(s).c_str(), SurfText(ds).c_str()); if (ds) ds->Release(); ListLine(b);
        if (i == 0) { std::string st = "    from"; uint32_t* sp = (uint32_t*)__builtin_frame_address(0); int k = 0; for (int q = 0; q < 700 && k < 14; ++q) if (sp[q] > 0x401005 && sp[q] < 0xd99000 && (*(uint8_t*)(uintptr_t)(sp[q] - 5) == 0xE8 || *(uint8_t*)(uintptr_t)(sp[q] - 2) == 0xFF)) { char t[12]; snprintf(t, 12, " %X", (unsigned)sp[q]); st += t; ++k; } ListLine(st); } }
    if (!g_modDraw && i == 0 && s && g_mainRt && g_stage == ST_WORLD) {
        D3DSURFACE_DESC sd; if (SUCCEEDED(s->GetDesc(&sd)) && sd.Format == D3DFMT_A16B16G16R16F && (int)sd.Width == g_bbW / 4) SceneBloom(d);
    }
    if (s_wqOpen && !g_modDraw) WaterEnd();
    if (!g_modDraw && i == 0) s = AaPictureFor(s);
    HRESULT hr = o_SetRT(d, i, s);
    if (g_gpuProf > 0 && !g_modDraw && i == 0 && s) GpuProfTarget(d, s);
    if (!g_modDraw && i == 0) g_mainRt = SceneTargetNow(d);
    return hr;
}
// The game empties the depth buffer before it draws the hands. With TAA they get the near half of its range instead, so the
// world's depth stays and needs no copy.
typedef HRESULT (WINAPI* SetView_t)(IDirect3DDevice9*, const D3DVIEWPORT9*); static SetView_t o_SetView;
static HRESULT WINAPI Hk_SetView(IDirect3DDevice9* d, const D3DVIEWPORT9* v) {
    if (v && !g_modDraw && g_handsNear && g_stage == ST_HANDS && g_mainRt) { D3DVIEWPORT9 w = *v; w.MinZ *= 0.5f; w.MaxZ *= 0.5f; return o_SetView(d, &w); }
    return o_SetView(d, v);
}
static HRESULT WINAPI Hk_Clear(IDirect3DDevice9* d, DWORD n, const D3DRECT* r, DWORD f, D3DCOLOR c, float z, DWORD st) {
    if (s_list == 2 && !g_modDraw) { char b[100]; snprintf(b, sizeof(b), "clear flags %lu color %08lx z %.2f", f, c, z); ListLine(b); }
    if (!g_modDraw && SceneClear(d, f)) { D3DVIEWPORT9 v; if (SUCCEEDED(d->GetViewport(&v))) { v.MinZ = 0.f; v.MaxZ = 0.5f; o_SetView(d, &v); } return D3D_OK; }
    return o_Clear(d, n, r, f, c, z, st);
}
static HRESULT WINAPI Hk_Stretch(IDirect3DDevice9* d, IDirect3DSurface9* a, const RECT* ar, IDirect3DSurface9* b, const RECT* br, D3DTEXTUREFILTERTYPE f) {
    if (s_list == 2 && !g_modDraw) { char t[300]; snprintf(t, sizeof(t), "stretch %s -> %s", SurfText(a).c_str(), SurfText(b).c_str()); ListLine(t); }
    if (!g_modDraw && (AaPictureFor(a) != a || AaPictureFor(b) != b)) AaPictureBack(d);
    return o_Stretch(d, a, ar, b, br, f);
}

// ------------------------------------------------------------------ single effects
// The engine puts bloom, eye adaptation, the colour grade of the place and the fades on in one last shader. The mod's
// version of it can leave each of them out, and dithers: the scene is in 16-bit floats up to here, and 8 bits a colour
// leave bands in skies and dark rooms. Heat haze is one shader as well.
static const char* kFinalPs = R"(
sampler2D s0 : register(s0);     // bloom, and the brightness the eye has got used to
sampler2D s1 : register(s1);     // the scene
float4 cH : register(c1);        // the brightness aimed for
float4 cB : register(c2);
float4 cC : register(c19);       // saturation, middle grey, contrast, brightness
float4 cT : register(c20);       // tint, how much of it
float4 cF : register(c22);       // fade
float4 cX : register(c28);       // bloom, the brightness instead of the eye's (0: the eye's), dither, noise
float4 cS : register(c29);       // highlights: where they begin to be held back, 1 - that, on
float4 cE : register(c30);       // the place's colours, its tint
#ifdef AO
sampler2D sZ : register(s8);     // the scene's depth
sampler2D sAo : register(s9);    // occlusion, distance (half size)
float4 cP : register(c40);       // w, h, 1/w, 1/h of the occlusion picture
float4 cQ : register(c41);       // -, -, near * far, far
float4 cR : register(c42);       // far - near, strength
float4 cG : register(c43);       // the world's fog: near, range, power
float4 cU : register(c44);       // the screen's part of the depth picture
float Occlusion(float2 uv) {     // the same as kApply in scene.cpp
    float d = tex2Dlod(sZ, float4(uv * cU.xy, 0, 0)).r, z = cQ.z / (cQ.w - d * cR.x);
    [branch] if (z > cQ.w * 0.98 || d < 0.5) return 1;           // the sky; the hands, which are in the near half
    float2 p = uv * cP.xy - 0.25, b = floor(p - 0.5) + 0.5, f = saturate(p - b);
    float sum = 0, ws = 1e-4;
    static const float2 kO[4] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 1)};
    [unroll] for (int i = 0; i < 4; ++i) {
        float2 o = kO[i], t = tex2Dlod(sAo, float4((b + o) * cP.zw, 0, 0)).rg, w2 = lerp(1 - f, f, o);
        float w = (w2.x * w2.y + 0.02) / (0.002 + abs(t.g - z) / z);
        sum += t.r * w; ws += w;
    }
    float fog = cG.y > 1 ? pow(saturate(1.0 - (cG.x - z) / cG.y), max(cG.z, 0.01)) : 0;
    return lerp(pow(saturate(sum / ws), cR.y), 1.0, saturate(fog));
}
#endif
float4 main(float2 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1) : COLOR {
    float4 b = tex2D(s0, uv0); float3 s = tex2D(s1, uv1).rgb;
#ifdef AO
    s *= Occlusion(uv1);
#endif
    float l = max(cX.y > 0 ? cX.y : b.a, cH.x);
    float3 c = s * (cH.x / l) + max(b.rgb * (0.5 / l) * cX.x, 0);
#ifdef GRADE
    float y = dot(c, float3(0.299, 0.587, 0.114));
    float3 g = lerp(y, c, cC.x);
    g = lerp(g, y * cT.rgb, cT.a * cE.y);
    g = (g * cC.w - cC.y) * cC.z + cC.y;
    c = lerp(lerp(c, g, cE.x), cF.rgb, cF.a);
#endif
    if (cS.z > 0) {                      // sunlit ground goes far over white: what is over the start comes ever slower towards it
        float4 v = float4(c, max(max(c.r, max(c.g, c.b)), 0.001));
        float4 w = min(v, cS.x) + cS.y * (1 - exp(-max(v - cS.x, 0) / cS.y));
        c = lerp(w.rgb, c * (w.w / v.w), saturate(1.1 - 1.2 * (1 - min(c.r, min(c.g, c.b)) / v.w)));      // sky and ground keep their tint, fire its yellow
    }
    float2 n = frac(uv1 * cX.w * float2(12.9898, 78.233) + cX.w);
    float n1 = frac(sin(dot(n, float2(127.1, 311.7))) * 43758.5453), n2 = frac(sin(dot(n, float2(269.5, 183.3))) * 28001.8384);
    c += (n1 - n2) * cX.z;
    return float4(c, cB.z);
}
)";
// Heat haze off: only what is hidden by a stealth field still bends the picture (the game marks it in the map's alpha and
// tints it), or it could not be seen at all.
static const char* kNoHazePs = R"(
sampler2D s0 : register(s0);     // the scene
sampler2D s1 : register(s1);     // where to look instead, how far, mark
float4 cT : register(c0);        // tint, how much of it
float4 main(float2 uv0 : TEXCOORD0, float2 uv1 : TEXCOORD1) : COLOR {
    float4 r = tex2D(s1, uv1); float3 plain = tex2D(s0, uv0).rgb;
    float2 u = uv0 + float2(-2, 2) * (r.xy - 0.5) * r.z;
    float3 bent = tex2D(s0, u).rgb, c = tex2D(s1, u).a > 0 ? bent : plain;
    c = c * (1 - cT.a) + dot(bent, float3(0.299, 0.587, 0.114)) * cT.a * cT.rgb;
    return float4(r.a > 0.8 && r.a < 1 ? c : plain, 1);
}
)";
// A person's shadow on the world: the game compares nine points in a cross, up to 80 texels apart at 4096, which shows as
// steps. Sixteen points on a turned spiral instead, with the turn different from pixel to pixel (TAA evens it out). The
// strength, the colour and the fading are the game's.
static const char* kShadowPs = R"(
#ifdef BRANCH
#define MAP(p) tex2Dlod(sMap, float4(p, 0, 0))
#else
#define MAP(p) tex2D(sMap, p)
#endif
sampler2D sBase : register(s0);
sampler2D sMap : register(s6);
float4 cL : register(c3);        // the light's colour, the shadow's strength
float4 cX : register(c28);       // one texel, noise
float4 main(float2 uv : TEXCOORD0, float4 at : TEXCOORD1, float4 light : TEXCOORD2, float4 face : TEXCOORD3, float3 pos : TEXCOORD6) : COLOR {
    float t = saturate(length(pos - light.xyz) / (light.w * 0.5));
#ifdef BRANCH
    float2 at2 = abs(at.xy / at.w);
    [branch] if (max(t, face.w) > 0.998 || max(at2.x, at2.y) > 1.03) { clip(-1); return 1; } else {
#endif
    float k = 1.0 / (15.0 * max(1.0 - sqrt(t), 0.05));
    float r = clamp(0.017 * k, cX.x * 1.5, 0.010);
    float2 c = at.xy / at.w * float2(0.5, -0.5) + 0.5;
    float a = frac(sin(dot(frac(c * 71.7 + cX.y), float2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
    float2 dir; sincos(a, dir.y, dir.x);
    const float2x2 turn = float2x2(-0.7373688, 0.6754903, -0.6754903, -0.7373688);      // the golden angle
    float lit = 0;
    for (int i = 0; i < 16; ++i) { lit += MAP(saturate(c + dir * (r * sqrt((i + 0.5) / 16.0)))).r - at.z + 0.0011718 > 0 ? 1.0 : 0.0; dir = mul(dir, turn); }
    float v = lerp(1.0, saturate(lit / 14.0), cL.w), dark = 1.0 - v;
    float3 o = 1.0 - dark * 0.6 * cL.rgb;
    o = lerp(o, 1.0, t * t); o = lerp(o, 1.0, face.w);
#ifdef BRANCH
    float al = tex2Dlod(sBase, float4(uv, 0, 0)).a;
#else
    float al = tex2D(sBase, uv).a;
#endif
    return float4(lerp(1.0, o, al), ALPHA);
#ifdef BRANCH
    }
#endif
}
)";
bool PixelShaderCode2(const std::string& src, std::vector<uint8_t>& out); bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out);
static IDirect3DPixelShader9* s_shadow[2] = {};
static IDirect3DPixelShader9 *s_final[4] = {}, *s_noHaze = nullptr;
static IDirect3DDevice9* s_fxDev = nullptr;
static bool s_fxFailed = false;
int g_hdrLog = 0;                                               // debug: 1 write down the last shader's numbers
static float s_fixedLum = 0;
enum { FX_NONE, FX_FINAL, FX_FINALCIN, FX_REFRACT, FX_SHADOW, FX_SHADOWA };
static int s_fx = FX_NONE;
static int FxOf(const std::string& n) {
    if (n.compare(0, 18, "ISHDRBLENDINSHADER") == 0) return n.compare(0, 21, "ISHDRBLENDINSHADERCIN") == 0 ? FX_FINALCIN : FX_FINAL;
    if (n == "SLS2156.pso") return FX_SHADOW;
    if (n == "SLS2157.pso") return FX_SHADOWA;
    return n.compare(0, 9, "ISREFRACT") == 0 ? FX_REFRACT : FX_NONE;
}
int g_dbgPlain = 0;                                             // debug: 1 the plain shadow filter, 2 the occlusion as without TAA
static bool FxReady(IDirect3DDevice9* d) {
    static int plain = 0; if (plain != (g_dbgPlain & 1)) { plain = g_dbgPlain & 1; s_noHaze = nullptr; }
    if (s_fxDev != d) { s_fxDev = d; s_final[0] = s_final[1] = s_final[2] = s_final[3] = s_noHaze = s_shadow[0] = s_shadow[1] = nullptr; s_fxFailed = false; }
    if (s_fxFailed) return false;
    if (s_noHaze) return true;
    const bool was = g_modDraw; g_modDraw = true; std::vector<uint8_t> c;
    bool ok = true;
    for (int i = 0; i < 2 && ok; ++i) ok = PixelShaderCode2(std::string(i ? "#define GRADE\n" : "") + kFinalPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_final[i]));
    // DXVK takes a pixel shader of version 3 with the game's vertex shaders of version 2, and that can leave the work out
    // where the shadow does not reach; Windows' own Direct3D does not, so it gets the version without the test.
    for (int i = 0; i < 2 && ok; ++i) ok = (g_usingDxvk && !plain ? PixelShaderCode : PixelShaderCode2)(std::string(g_usingDxvk && !plain ? "#define BRANCH\n" : "") + (i ? "#define ALPHA min(al, dark)\n" : "#define ALPHA (v > 0 ? dark : 1)\n") + kShadowPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_shadow[i]));
    if (ok && g_usingDxvk) for (int i = 0; i < 2; ++i) if (!PixelShaderCode(std::string(i ? "#define AO\n#define GRADE\n" : "#define AO\n") + kFinalPs, c) || FAILED(d->CreatePixelShader((const DWORD*)c.data(), &s_final[2 + i]))) s_final[2 + i] = nullptr;
    ok = ok && PixelShaderCode2(kNoHazePs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_noHaze));
    g_modDraw = was;
    if (!ok) { s_fxFailed = true; Log("Effects: the mod's last shader could not be made; bloom, eye adaptation, colours and heat haze stay as the game has them"); }
    return ok;
}
// Debug: which of the game's full-screen passes run (remote command "passes").
static std::map<std::string, int> s_passes; static volatile bool s_passLog = false;
std::string PassList(int ms) { s_passes.clear(); s_passLog = true; Sleep(ms); s_passLog = false; Sleep(30); std::string r; for (auto& p : s_passes) r += p.first + " x" + std::to_string(p.second) + "\n"; return r; }
static IDirect3DDevice9* s_lastSeen = nullptr;                // the device the last shader has run on
bool ShadersLastAo() { return s_lastSeen && s_lastSeen == s_fxDev && s_final[2] && s_final[3]; }
struct FxSwap {
    IDirect3DDevice9* d; IDirect3DPixelShader9* old = nullptr; bool ao = false;
    explicit FxSwap(IDirect3DDevice9* dev) : d(dev) {
        if (s_passLog && s_curPs && s_curPs->compare(0, 2, "IS") == 0) ++s_passes[*s_curPs];
        if (s_fx == FX_NONE) return;
        IDirect3DPixelShader9* to = nullptr;
        if (s_fx >= FX_SHADOW) {
            if (!g_cfg.shadowSoft || !FxReady(d)) return;
            static uint32_t n = 0; static int last = -1; if (last != (int)g_stage) { last = g_stage; ++n; }
            const float x[4] = {1.f / std::max(256, g_cfg.shadowRes), (TaaOn() || g_cfg.aaMode == 7) ? (n % 64) * 0.0137f : 0.f, 0, 0}; d->SetPixelShaderConstantF(28, x, 1);
            to = s_shadow[s_fx - FX_SHADOW];
        } else if (s_fx == FX_REFRACT) { if (g_cfg.heat || !FxReady(d)) return; to = s_noHaze; }
        else {
            AaTakePicture(d);
            if (!FxReady(d)) return;
            s_lastSeen = d;
            static uint32_t n = 0; ++n;
            float c1[4]; d->GetPixelShaderConstantF(1, c1, 1);
            const float x[4] = {g_cfg.bloom ? 1.f : 0.f, g_cfg.eyeAdapt ? 0.f : std::max(c1[0], s_fixedLum), g_cfg.dither ? 1.f / 255.f : 0.f, 1.f + (n % 61) * 0.37f};
            d->SetPixelShaderConstantF(28, x, 1);
            const float soft = std::min(1.f, std::max(0.f, g_cfg.highlights)), hs[4] = {0.8f - 0.5f * soft, 0.2f + 0.5f * soft, soft > 0.f ? 1.f : 0.f, 0}; d->SetPixelShaderConstantF(29, hs, 1);
            const float cg[4] = {g_cfg.colorGrade ? 1.f : 0.f, g_cfg.tint ? 1.f : 0.f, 0, 0}; d->SetPixelShaderConstantF(30, cg, 1);
            ao = SceneAoWaits(); if (ao) SceneAoBind(d);
            to = s_final[(s_fx == FX_FINALCIN) + 2 * ao];
            if (g_hdrLog) {
                g_hdrLog = 0; float k[23][4]; d->GetPixelShaderConstantF(0, k[0], 23);
                Log("Last shader %s: aim %g %g %g %g, saturation %g grey %g contrast %g brightness %g, tint %g %g %g x %g, fade %g %g %g x %g", s_curPs->c_str(), k[1][0], k[1][1], k[1][2], k[1][3],
                    k[19][0], k[19][1], k[19][2], k[19][3], k[20][0], k[20][1], k[20][2], k[20][3], k[22][0], k[22][1], k[22][2], k[22][3]);
                for (DWORD t : {0, 2}) {                         // the bloom picture's middle and the eye's brightness
                    IDirect3DBaseTexture9* bt = nullptr; d->GetTexture(t, &bt); if (!bt) continue;
                    IDirect3DSurface9 *a = nullptr, *m = nullptr; D3DSURFACE_DESC sd; ((IDirect3DTexture9*)bt)->GetSurfaceLevel(0, &a); a->GetDesc(&sd);
                    D3DLOCKED_RECT r;
                    if (SUCCEEDED(d->CreateOffscreenPlainSurface(sd.Width, sd.Height, sd.Format, D3DPOOL_SYSTEMMEM, &m, nullptr)) && SUCCEEDED(d->GetRenderTargetData(a, m)) && SUCCEEDED(m->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
                        const uint16_t* p = (const uint16_t*)((uint8_t*)r.pBits + (sd.Height / 2) * r.Pitch) + (sd.Width / 2) * 4; float v[4];
                        for (int i = 0; i < 4; ++i) { const int e = (p[i] >> 10) & 31, f = p[i] & 1023; v[i] = e ? ldexpf(1.f + f / 1024.f, e - 15) : f / 16777216.f; }
                        Log("  picture %lu: %ux%u, middle %g %g %g %g", t, sd.Width, sd.Height, v[0], v[1], v[2], v[3]); m->UnlockRect();
                    }
                    if (m) m->Release(); if (a) a->Release(); bt->Release();
                }
            }
        }
        d->GetPixelShader(&old); o_SetPS(d, to);
    }
    ~FxSwap() { if (old) { o_SetPS(d, old); old->Release(); } if (ao) SceneAoUnbind(d); }
};

// ------------------------------------------------------------------ hooks
static struct { void* p; const std::string* name; int fx; bool water; } s_psFast[256];         // what was looked up last, by the shader's address
static struct { void* p; const std::string* name; const VsPlace* at; } s_vsFast[256];
static bool s_water = false;
static inline uint32_t Slot(const void* p) { const uint32_t v = (uint32_t)(uintptr_t)p; return (v >> 4 ^ v >> 12) & 255; }
// Which shaders place their points in their own way.
static void Kind(Vs& v) {
    const std::string& n = v.name; auto is = [&](const char* p) { return n.compare(0, strlen(p), p) == 0; };
    v.at.blend = is("HAIR") || is("SKIN") || is("SM3");
    if (is("STLEAF")) v.at.kind = MK_LEAF;
    else if (is("GRASS2")) {                                   // GRASS2000 to 2023 and GRASS23x000 to 023
        const int k = atoi(n.c_str() + (n[6] == '3' ? 8 : 6));
        v.at.kind = k >= 16 && k < 20 ? MK_GRASSE : k == 20 || k == 22 || k == 23 ? MK_NONE : k % 4 >= 2 || k == 21 ? MK_GRASSB : MK_GRASS;
    }
}
static HRESULT WINAPI Hk_CreatePS(IDirect3DDevice9* d, const DWORD* fn, IDirect3DPixelShader9** out) {
    HRESULT hr = o_CreatePS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) { s_psFast[Slot(*out)].name = nullptr; if (!g_modDraw) s_ps[*out] = NameOf(fn); }
    return hr;
}
static HRESULT WINAPI Hk_CreateVS(IDirect3DDevice9* d, const DWORD* fn, IDirect3DVertexShader9** out) {
    HRESULT hr = o_CreateVS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) { s_vsFast[Slot(*out)].name = nullptr; if (!g_modDraw) { Vs v = {NameOf(fn), PlaceOf(fn)}; Kind(v); s_vs[*out] = v; } }
    return hr;
}
static HRESULT WINAPI Hk_SetPS(IDirect3DDevice9* d, IDirect3DPixelShader9* p) {
    if (!g_modDraw) {
        auto& e = s_psFast[Slot(p)];
        if (e.p != p || !e.name) {
            auto it = p ? s_ps.find(p) : s_ps.end(); e.p = p; e.name = !p ? &kNone : it == s_ps.end() ? &kUnknown : &it->second;
            e.fx = p ? FxOf(*e.name) : FX_NONE; e.water = e.name->compare(0, 5, "WATER") == 0;
        }
        s_curPs = e.name; s_fx = e.fx; s_water = e.water;
    }
    return o_SetPS(d, p);
}
typedef HRESULT (WINAPI* SetStream_t)(IDirect3DDevice9*, UINT, IDirect3DVertexBuffer9*, UINT, UINT); static SetStream_t o_SetStream;
static HRESULT WINAPI Hk_SetStream(IDirect3DDevice9* d, UINT i, IDirect3DVertexBuffer9* vb, UINT off, UINT st) { if (!i && !g_modDraw) s_stream0 = vb ? (const uint8_t*)vb + off : nullptr; return o_SetStream(d, i, vb, off, st); }
// How much water is to be seen? The graphics card counts the pixels of the world's water. While there are none, the engine
// is kept from drawing the whole world a second time for reflections on it (two of its passes, 2048 x 2048). A few pixels
// far away get a new reflection every fourth frame, a small part of the picture every other one.
static struct { IDirect3DQuery9* q[8]; bool close[8]; int n; bool wait; } s_wq[8]; static int s_wqAt = 0; static uint32_t s_waterSeen = 0, s_waterFrame = 0; static IDirect3DDevice9* s_wqDev = nullptr;
static uint32_t s_nearSeen = 0; static bool s_nearNow = false; static double s_waterPart = 1; int g_waterStat[3] = {}; int WaterPart() { return (int)(s_waterPart * 1e6); }         // how much of the picture it covers; debug: frames, with a reflection, counts that were late
int g_waterAlways = 0;                                           // debug: 1 reflections always
void WaterLost() { s_wqOpen = nullptr; for (auto& f : s_wq) { for (auto& q : f.q) if (q) { q->Release(); q = nullptr; } f.n = 0; f.wait = false; } s_waterSeen = s_nearSeen = s_waterFrame; s_waterPart = 1; }
// Water near by bends what is under it: for that the engine copies the whole scene picture, also when a hill hides the water.
bool WaterCopyHidden() {                                         // asked right before that copy
    if (s_wqOpen) WaterEnd();
    s_nearNow = true;
    return !g_waterAlways && s_waterFrame - s_nearSeen > 16 && s_waterFrame % 4;
}
bool WaterHidden() {                                             // asked twice a frame
    if (g_waterAlways) return false;
    if (s_waterFrame - s_waterSeen > 16) return s_waterFrame % 32;      // (an old reflection is made new now and then)
    return s_waterFrame % (s_waterPart < 0.0025 ? 4 : s_waterPart < 0.05 ? 2 : 1);
}
static void WaterFrame() {
    if (s_wqOpen) WaterEnd();
    s_nearNow = false;
    ++g_waterStat[0]; g_waterStat[1] += !WaterHidden();
    ++s_waterFrame;
    for (int k = 0; k < 8; ++k) {                               // the frames before, the oldest first; most counts are there after two frames
        auto& f = s_wq[(s_wqAt + 1 + k) % 8]; if (!f.wait) continue;
        double px = 0, nx = 0; bool all = true;
        for (int i = 0; i < f.n && all; ++i) { DWORD n = 0; const HRESULT hr = f.q[i]->GetData(&n, sizeof n, 0); if (FAILED(hr)) n = 1u << 30; else if (hr != S_OK) all = false; px += n; if (f.close[i]) nx += n; }
        if (!all) { if (k) break; ++g_waterStat[2]; f.wait = false; continue; }      // the graphics card has not come to it yet
        f.wait = false;
        if (nx > 0) s_nearSeen = s_waterFrame;
        if (px > 0) { s_waterSeen = s_waterFrame; const double p = px / std::max(1.0, (double)g_bbW * g_bbH); s_waterPart = p > s_waterPart ? p : s_waterPart * 0.9 + p * 0.1; }
        else s_waterPart *= 0.9;
    }
    auto& f = s_wq[s_wqAt = (s_wqAt + 1) % 8]; f.wait = false;
    f.n = 0;
}
static inline void WaterDraw(IDirect3DDevice9* d) {              // before each draw of the game's
    if (s_wqOpen) { if (s_water) return; WaterEnd(); }
    if (!s_water || !g_mainRt || g_stage != ST_WORLD) return;
    if (s_wqDev != d) { s_wqDev = d; memset(s_wq, 0, sizeof s_wq); }
    auto& f = s_wq[s_wqAt]; if (f.n >= 8) { s_waterSeen = s_waterFrame; s_waterPart = 1; return; }
    if (!f.q[f.n] && FAILED(d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &f.q[f.n]))) { f.q[f.n] = nullptr; s_waterSeen = s_waterFrame; s_waterPart = 1; return; }
    f.close[f.n] = s_nearNow; s_wqOpen = f.q[f.n++]; f.wait = true; s_wqOpen->Issue(D3DISSUE_BEGIN);
}
static HRESULT WINAPI Hk_SetVS(IDirect3DDevice9* d, IDirect3DVertexShader9* p) {
    if (!g_modDraw) {
        auto& e = s_vsFast[Slot(p)];
        if (e.p != p || !e.name) { auto it = p ? s_vs.find(p) : s_vs.end(); e.p = p; if (it == s_vs.end()) { e.name = p ? &kUnknown : &kNone; e.at = &kNoPlace; } else { e.name = &it->second.name; e.at = &it->second.at; } }
        s_curVs = e.name; s_place = e.at;
    }
    return o_SetVS(d, p);
}
static HRESULT WINAPI Hk_DrawP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT s, UINT n) {
    if (g_modDraw) return o_DrawP(d, t, s, n);
    if (s_list == 2) ListDraw(d, n);
    FxSwap fx(d);
    WaterDraw(d);
    const HRESULT hr = o_DrawP(d, t, s, n);
    AfterDraw(d, {false, t, 0, 0, 0, s, n});
    return hr;
}
static HRESULT WINAPI Hk_DrawIP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT bv, UINT mv, UINT nv, UINT s, UINT n) {
    if (g_modDraw) return o_DrawIP(d, t, bv, mv, nv, s, n);
    if (*g_dbgSkip && g_mainRt && g_stage <= ST_WORLD && strstr(s_curPs->c_str(), g_dbgSkip)) return D3D_OK;
    if (g_gpuSplit && g_gpuProf > 0 && g_mainRt && g_stage <= ST_WORLD) GpuProfDraw(d);
    if (s_list == 2) ListDraw(d, n);
    FxSwap fx(d);
    WaterDraw(d);
    const HRESULT hr = o_DrawIP(d, t, bv, mv, nv, s, n);
    AfterDraw(d, {true, t, bv, mv, nv, s, n});
    return hr;
}
static HRESULT WINAPI Hk_DrawPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT st) {
    if (g_modDraw) return o_DrawPUP(d, t, n, v, st);
    if (s_list == 2) ListDraw(d, n);
    FxSwap fx(d);
    return o_DrawPUP(d, t, n, v, st);
}
void ButtonsInstall(IDirect3DDevice9* dev);
void ShadersInstall(IDirect3DDevice9* dev) {
    void* p;
    ButtonsInstall(dev);
    if ((p = VtableHook(dev, 106, (void*)&Hk_CreatePS))) o_CreatePS = (CreatePS_t)p;
    if ((p = VtableHook(dev, 91, (void*)&Hk_CreateVS))) o_CreateVS = (CreateVS_t)p;
    if ((p = VtableHook(dev, 107, (void*)&Hk_SetPS))) o_SetPS = (SetPS_t)p;
    if ((p = VtableHook(dev, 92, (void*)&Hk_SetVS))) o_SetVS = (SetVS_t)p;
    if ((p = VtableHook(dev, 100, (void*)&Hk_SetStream))) o_SetStream = (SetStream_t)p;
    if ((p = VtableHook(dev, 94, (void*)&Hk_SetVSC))) o_SetVSC = (SetVSC_t)p;
    if ((p = VtableHook(dev, 81, (void*)&Hk_DrawP))) o_DrawP = (DrawP_t)p;
    if ((p = VtableHook(dev, 82, (void*)&Hk_DrawIP))) o_DrawIP = (DrawIP_t)p;
    if ((p = VtableHook(dev, 83, (void*)&Hk_DrawPUP))) o_DrawPUP = (DrawPUP_t)p;
    if ((p = VtableHook(dev, 37, (void*)&Hk_SetRT))) o_SetRT = (SetRT_t)p;
    if ((p = VtableHook(dev, 47, (void*)&Hk_SetView))) o_SetView = (SetView_t)p;
    if ((p = VtableHook(dev, 43, (void*)&Hk_Clear))) o_Clear = (Clear_t)p;
    if ((p = VtableHook(dev, 34, (void*)&Hk_Stretch))) o_Stretch = (Stretch_t)p;
}
void CamLogFrame();
void ShadersPresent() {
    CamLogFrame(); MotionFrame(); ScenePresent(); WaterFrame();
    if (s_list == 2) { if (s_same) fprintf(s_listF, "    x%d %u triangles\n", s_same + 1, s_lineTris); s_same = 0; fclose(s_listF); s_listF = nullptr; s_list = 0; }
    else if (s_list == 1) { s_listF = _wfopen((g_modDir + L"draws.txt").c_str(), L"w"); s_list = s_listF ? 2 : 0; s_lastLine.clear(); s_same = 0; }
}
// Debug (remote command "gpu"): the graphics card's time for each part of a frame, from time stamps.
volatile LONG g_gpuProf = 0;                                   // frames still to measure
static struct GpuFrame { IDirect3DQuery9 *t[400], *dis, *freq; const char* name[400]; int n; bool open, wait; } s_gf[6];
static int s_gfAt = 0; static double s_gpuMs[150]; static const char* s_gpuName[150]; int g_gpuSplit = 0; static int s_gpuKinds = 0, s_gpuFrames = 0;
void GpuProfLabel(IDirect3DDevice9* d, const char* label) {
    GpuFrame& g = s_gf[s_gfAt]; if (!g.open || g.n >= 400) return;
    if (!g.t[g.n] && FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &g.t[g.n]))) { g.t[g.n] = nullptr; return; }
    g.t[g.n]->Issue(D3DISSUE_END); g.name[g.n++] = label;
}
void GpuProfDraw(IDirect3DDevice9* d) { GpuFrame& g = s_gf[s_gfAt]; if (g.open && g.n && s_curPs && g.name[g.n - 1] != s_curPs->c_str()) GpuProfLabel(d, s_curPs->c_str()); }      // the world by its shaders
void GpuProfTarget(IDirect3DDevice9* d, IDirect3DSurface9* s) {            // the game's own passes, by where they draw to
    static struct { UINT w, h; D3DFORMAT f; char n[48]; } k[24]; static int n = 0;
    D3DSURFACE_DESC sd; s->GetDesc(&sd); int i = 0; while (i < n && !(k[i].w == sd.Width && k[i].h == sd.Height && k[i].f == sd.Format)) ++i;
    if (i == n) { if (n == 24) return; k[n].w = sd.Width; k[n].h = sd.Height; k[n].f = sd.Format; snprintf(k[n].n, 48, "game: to %ux%u format %d", sd.Width, sd.Height, (int)sd.Format); ++n; }
    GpuProfLabel(d, k[i].n);
}
static void GpuRead(GpuFrame& g) {
    UINT64 f = 0, v[400]; BOOL dis = TRUE; g.wait = false;
    for (DWORD t0 = GetTickCount(); g.dis->GetData(&dis, sizeof dis, D3DGETDATA_FLUSH) == S_FALSE;) if (GetTickCount() - t0 > 500) return;
    if (dis || g.freq->GetData(&f, sizeof f, D3DGETDATA_FLUSH) != S_OK || !f) return;
    for (int i = 0; i < g.n; ++i) if (g.t[i]->GetData(&v[i], sizeof(UINT64), D3DGETDATA_FLUSH) != S_OK) return;
    for (int i = 0; i + 1 < g.n; ++i) { int k = 0; while (k < s_gpuKinds && s_gpuName[k] != g.name[i]) ++k; if (k == 150) continue; if (k == s_gpuKinds) { s_gpuName[k] = g.name[i]; s_gpuMs[k] = 0; ++s_gpuKinds; } s_gpuMs[k] += (double)(v[i + 1] - v[i]) * 1000.0 / (double)f; }
    ++s_gpuFrames;
}
void GpuProfPresentStart(IDirect3DDevice9* d) {
    GpuFrame& g = s_gf[s_gfAt]; if (!g.open) return;
    GpuProfLabel(d, "end"); g.freq->Issue(D3DISSUE_END); g.dis->Issue(D3DISSUE_END); g.open = false; g.wait = true;
}
void GpuProfPresentEnd(IDirect3DDevice9* d) {
    if (g_gpuProf <= 0) return;
    InterlockedDecrement(&g_gpuProf); s_gfAt = (s_gfAt + 1) % 6; GpuFrame& g = s_gf[s_gfAt];
    if (g.wait) GpuRead(g);
    if (!g.dis && (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &g.dis)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &g.freq)))) { g_gpuProf = 0; return; }
    g.n = 0; g.open = true; g.dis->Issue(D3DISSUE_BEGIN); GpuProfLabel(d, "the game's world");
}
std::string GpuProfRun() {
    s_gpuKinds = s_gpuFrames = 0; InterlockedExchange(&g_gpuProf, 400); for (int i = 0; i < 100 && g_gpuProf > 0; ++i) Sleep(100); Sleep(50);
    std::string r; double sum = 0; char b[160]; for (int k = 0; k < s_gpuKinds; ++k) { const double ms = s_gpuMs[k] / std::max(1, s_gpuFrames); sum += ms; snprintf(b, sizeof b, "%7.3f ms %s\n", ms, s_gpuName[k]); r += b; }
    snprintf(b, sizeof b, "%7.3f ms in all (%d frames)\n", sum, s_gpuFrames); return r + b;
}
bool ShadersWorldCamera(float* vp) { if (!g_cam.ok) return false; memcpy(vp, g_cam.vp, 64); return true; }
bool g_keepUnused = false;

