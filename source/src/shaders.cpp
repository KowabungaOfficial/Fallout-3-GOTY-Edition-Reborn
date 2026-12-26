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
// ---------------------------------------------------------------- how textures are read
// The engine reads some of the world without the anisotropic filter the player chose (distant land, far trees, grass), and
// blends some textures' sizes in hard steps. While the world is drawn, every texture with smaller sizes gets the full filter.
// The interface keeps what the engine asked for. (Vulkan's DXVK forces the filter too, but not the blending.)
typedef HRESULT (WINAPI* SetSamp_t)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD); static SetSamp_t o_SetSamp;
struct Samp { DWORD mn, mp, an, bi; };                          // smaller sizes: filter, blending, anisotropy, bias
static Samp s_sWant[16], s_sNow[16]; static bool s_sFull = false;
void SamplersReset();
static void TurnedReset();
void SamplersReset() { TurnedReset(); for (int i = 0; i < 16; ++i) s_sWant[i] = s_sNow[i] = {D3DTEXF_POINT, D3DTEXF_NONE, 1, 0}; s_sFull = false; }
static void SampPut(IDirect3DDevice9* d, DWORD i) {
    Samp w = s_sWant[i], &n = s_sNow[i];
    if (s_sFull && w.mp != D3DTEXF_NONE && w.mn >= D3DTEXF_LINEAR && w.mn <= D3DTEXF_ANISOTROPIC) {
        w.mp = D3DTEXF_LINEAR; if (g_cfg.aniso >= 2) { w.mn = D3DTEXF_ANISOTROPIC; w.an = std::max<DWORD>(w.an, g_cfg.aniso); }
        if (g_cfg.renderer == R_D3D9 && g_cfg.lodBias != 0.f) { float b; memcpy(&b, &w.bi, 4); b += g_cfg.lodBias; memcpy(&w.bi, &b, 4); }
    }
    if (w.mn != n.mn) o_SetSamp(d, i, D3DSAMP_MINFILTER, w.mn);
    if (w.mp != n.mp) o_SetSamp(d, i, D3DSAMP_MIPFILTER, w.mp);
    if (w.an != n.an) o_SetSamp(d, i, D3DSAMP_MAXANISOTROPY, w.an);
    if (w.bi != n.bi) o_SetSamp(d, i, D3DSAMP_MIPMAPLODBIAS, w.bi);
    n = w;
}
void SamplersFull(IDirect3DDevice9* d, bool full) { if (!o_SetSamp || full == s_sFull) return; s_sFull = full; for (DWORD i = 0; i < 16; ++i) SampPut(d, i); }
static HRESULT WINAPI Hk_SetSamp(IDirect3DDevice9* d, DWORD i, D3DSAMPLERSTATETYPE t, DWORD v) {
    if (g_modDraw || i >= 16) return o_SetSamp(d, i, t, v);
    Samp& w = s_sWant[i];
    if (t == D3DSAMP_MINFILTER) w.mn = v; else if (t == D3DSAMP_MIPFILTER) w.mp = v; else if (t == D3DSAMP_MAXANISOTROPY) w.an = v; else if (t == D3DSAMP_MIPMAPLODBIAS) w.bi = v; else return o_SetSamp(d, i, t, v);
    SampPut(d, i); return D3D_OK;
}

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
std::string AuditName(void* t);
static void ListDraw(IDirect3DDevice9* d, UINT tris) {
    DWORD ab = 0, sb = 0, db = 0, z = 0, zw = 0, at = 0, st = 0, cw = 0;
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZENABLE, &z);
    d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_STENCILENABLE, &st); d->GetRenderState(D3DRS_COLORWRITEENABLE, &cw);
    char b[400]; int n = snprintf(b, sizeof(b), "  draw %s | %s  z%lu w%lu%s%s%s", s_curPs->c_str(), s_curVs->c_str(), z, zw, at ? " atest" : "", st ? " stencil" : "", cw != 15 ? " cw" : "");
    if (cw != 15) n += snprintf(b + n, sizeof(b) - n, "%lu", cw);
    { DWORD zf = 0, bi = 0, sl = 0; float f1, f2; d->GetRenderState(D3DRS_ZFUNC, &zf); d->GetRenderState(D3DRS_DEPTHBIAS, &bi); d->GetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, &sl); memcpy(&f1, &bi, 4); memcpy(&f2, &sl, 4); n += snprintf(b + n, sizeof(b) - n, " f%lu", zf); if (f1 != 0 || f2 != 0) n += snprintf(b + n, sizeof(b) - n, " bias %g %g", f1, f2); }
    if (ab) n += snprintf(b + n, sizeof(b) - n, " blend %lu/%lu", sb, db);
    { IDirect3DBaseTexture9* t = nullptr; d->GetTexture(0, &t); if (t) { t->Release(); n += snprintf(b + n, sizeof(b) - n, " [%.90s]", AuditName(t).c_str()); } }
    if (s_curPs->compare(0, 2, "IS") == 0) for (DWORD i = 0; i < 5; ++i) {
        IDirect3DBaseTexture9* t = nullptr; d->GetTexture(i, &t); if (!t) continue;
        if (t->GetType() == D3DRTYPE_TEXTURE) { D3DSURFACE_DESC sd; ((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd); IDirect3DSurface9* sf = nullptr; ((IDirect3DTexture9*)t)->GetSurfaceLevel(0, &sf); n += snprintf(b + n, sizeof(b) - n, " s%lu=%ux%u/%d/%p", i, sd.Width, sd.Height, (int)sd.Format, sf); if (sf) sf->Release(); }
        t->Release();
    }
    if (*s_curPs == "SLS2156.pso") {                              // what a shadow's draw gets
        float c[26][4]; d->GetVertexShaderConstantF(0, c[0], 26); float p3[4], e[4]; d->GetPixelShaderConstantF(3, p3, 1); d->GetVertexShaderConstantF(255, e, 1); D3DVIEWPORT9 v; d->GetViewport(&v); IDirect3DBaseTexture9* t = nullptr; d->GetTexture(6, &t);
        IDirect3DSurface9* sf = nullptr; if (t && t->GetType() == D3DRTYPE_TEXTURE) ((IDirect3DTexture9*)t)->GetSurfaceLevel(0, &sf); DWORD mn = 0, mg = 0, mp = 0, au = 0; d->GetSamplerState(6, D3DSAMP_MINFILTER, &mn); d->GetSamplerState(6, D3DSAMP_MAGFILTER, &mg); d->GetSamplerState(6, D3DSAMP_MIPFILTER, &mp); d->GetSamplerState(6, D3DSAMP_ADDRESSU, &au);
        n += snprintf(b + n, sizeof(b) - n, " map %p f%lu%lu%lu a%lu c25 %.0f %.0f %.0f %.0f p3 %.2f %.2f c255 %g %g %g v %g %g c3 %.2f %.2f %.2f %.2f", sf, mn, mg, mp, au, c[25][0], c[25][1], c[25][2], c[25][3], p3[0], p3[3], e[0], e[1], e[2], v.MinZ, v.MaxZ, c[3][0], c[3][1], c[3][2], c[3][3]);
        if (sf) sf->Release(); if (t) t->Release();
    }
    static void* lastDs = nullptr; IDirect3DSurface9* ds = nullptr; d->GetDepthStencilSurface(&ds);
    if (ds != lastDs) { lastDs = ds; ListLine("  depth now " + SurfText(ds)); }
    if (ds) ds->Release();
    ListLine(b, tris);
}
char g_dbgSkip[32] = "";                                       // debug: the world's draws with this shader are left out
void SceneBloom(IDirect3DDevice9* d);
extern volatile LONG g_gpuProf; extern int g_gpuSplit; void GpuProfDraw(IDirect3DDevice9* d); void GpuProfTarget(IDirect3DDevice9* d, IDirect3DSurface9* s);
// ---------------------------------------------------------------- exact depth far away
// The engine's depth goes from 0 at the camera to 1 at the horizon, and almost all of its steps are spent on the first few
// meters: a few hundred meters off, things some steps apart get the same depth and flicker through each other. Kept the
// other way round (1 near, 0 far) in floats, which have their finest steps near 0, it is exact everywhere. For that the
// game's vertex shaders get three more instructions, which reckon the depth anew from the distance, and while the scene is
// drawn the depth test, the clear value, the viewport and the decals' offset are turned round. Shadow maps and the like stay.
bool g_turned = false;                                          // for this run (Vulkan: every card keeps the depth in floats there)
static bool s_tNow = false, s_tOver = false;                     // turned now; this frame's scene is over and its depth thrown away
static DWORD s_zf = D3DCMP_LESSEQUAL, s_bias = 0, s_slope = 0; static float s_tCam[2][4] = {{0, 0, 1, 0}, {1, 0, -1, 0}};
typedef HRESULT (WINAPI* SetRS_t)(IDirect3DDevice9*, D3DRENDERSTATETYPE, DWORD); static SetRS_t o_SetRS;
static DWORD TurnFunc(DWORD f) { return f == D3DCMP_LESS ? D3DCMP_GREATER : f == D3DCMP_LESSEQUAL ? D3DCMP_GREATEREQUAL : f == D3DCMP_GREATER ? D3DCMP_LESS : f == D3DCMP_GREATEREQUAL ? D3DCMP_LESSEQUAL : f; }
float g_tBias = 1.f;                                           // debug
static DWORD Minus(DWORD v) { float f; memcpy(&f, &v, 4); f = -f * g_tBias; memcpy(&v, &f, 4); return f == 0.f ? 0 : v; }
// The planes that cut a shadow's light out of the world (and the like) are given in the space the depth is in: turned as well.
typedef HRESULT (WINAPI* SetClip_t)(IDirect3DDevice9*, DWORD, const float*); static SetClip_t o_SetClip; static float s_clip[6][4]; static DWORD s_clips = 0;
static HRESULT ClipPut(IDirect3DDevice9* d, DWORD i) { const float* p = s_clip[i]; const float t[4] = {p[0], p[1], -p[2], p[3] + p[2]}; return o_SetClip(d, i, s_tNow ? t : p); }
static HRESULT WINAPI Hk_SetClip(IDirect3DDevice9* d, DWORD i, const float* p) {
    if (g_modDraw || i >= 6 || !p) return o_SetClip(d, i, p);
    memcpy(s_clip[i], p, 16); s_clips |= 1u << i; return ClipPut(d, i);
}
static void TurnedConst(IDirect3DDevice9* d) {                  // c254 the sky's, always as far as can be; c255 everything else's
    static const float off[8] = {0, 0, 1, 0, 0, 0, 1, 0}; float on[8] = {1, 0, -1, 0, s_tCam[1][0], s_tCam[1][1], s_tCam[1][2], 0};
    o_SetVSC(d, 254, s_tNow ? on : off, 2);
}
static void TurnedNow(IDirect3DDevice9* d) {
    if (!g_turned) return;
    const bool want = g_mainRt && !s_tOver; if (want == s_tNow) return;
    s_tNow = want; TurnedConst(d);
    for (DWORD i = 0; i < 6; ++i) if (s_clips & (1u << i)) ClipPut(d, i);
    o_SetRS(d, D3DRS_ZFUNC, want ? TurnFunc(s_zf) : s_zf);
    if (s_bias) o_SetRS(d, D3DRS_DEPTHBIAS, want ? Minus(s_bias) : s_bias);
    if (s_slope) o_SetRS(d, D3DRS_SLOPESCALEDEPTHBIAS, want ? Minus(s_slope) : s_slope);
}
void TurnedCamera(IDirect3DDevice9* d, const float* fr) {
    if (!g_turned) return;
    const float n = fr[4], f = fr[5]; float* c = s_tCam[1];
    if (*(const uint8_t*)(fr + 6) || f <= n) { c[0] = 1; c[1] = 0; c[2] = -1; } else { c[0] = -n / (f - n); c[1] = n * f / (f - n); c[2] = 0; }
    if (s_tNow) TurnedConst(d);
}
static bool s_aTest = false;
static HRESULT WINAPI Hk_SetRS(IDirect3DDevice9* d, D3DRENDERSTATETYPE t, DWORD v) {
    if (!g_modDraw) {
        if (t == D3DRS_ZFUNC) { s_zf = v; if (s_tNow) v = TurnFunc(v); }
        else if (t == D3DRS_DEPTHBIAS) { s_bias = v; if (s_tNow) v = Minus(v); }
        else if (t == D3DRS_SLOPESCALEDEPTHBIAS) { s_slope = v; if (s_tNow) v = Minus(v); }
        else if (t == D3DRS_ALPHATESTENABLE) s_aTest = v != 0;
    }
    return o_SetRS(d, t, v);
}
// The tokens an instruction has after its first: written in it from version 2 on, known by the instruction before.
static int Tokens(DWORD op, bool old) {
    if (!old) return (op >> 24) & 15;
    switch (op & 0xffff) { case 0: return 0; case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13: case 17: case 20: case 21: case 22: case 23: case 24: return 3; case 4: case 18: return 4; case 0x51: return 5; default: return 2; }
}
// A vertex shader of the game's whose depth is reckoned anew; empty: it is left as it is (full-screen passes).
static std::vector<DWORD> Turned(const DWORD* c, const std::string& name) {
    std::vector<DWORD> o; const DWORD ver = c[0]; const bool old = ver < 0xfffe0200, v3 = ver >= 0xfffe0300;
    if (name.compare(0, 2, "IS") == 0 || (ver >> 16) != 0xfffe) return o;
    auto type = [](DWORD t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }; auto num = [](DWORD t) { return t & 0x7ff; };
    int out = v3 ? -1 : 0, temp = -1, end = -1; DWORD wrote = 0; std::vector<int> at;
    for (int i = 1; i < 65536;) {
        const DWORD op = c[i], k = op & 0xffff; if (k == 0xffff) { end = i; break; }
        if (k == 0xfffe) { i += 1 + ((op >> 16) & 0x7fff); continue; }
        const int n = Tokens(op, old);
        if (k == 0x1f) { if (v3 && type(c[i + 2]) == 6 && (c[i + 1] & 0x1f) == 0 && !((c[i + 1] >> 16) & 15)) out = num(c[i + 2]); }
        else if (n && k != 0x51 && k != 0x52 && k != 0x53 && k != 0x2f && k != 0x30) {
            for (int j = 1; j <= n; ++j) if ((c[i + j] >> 31) && type(c[i + j]) == 0) temp = std::max(temp, (int)num(c[i + j]));
            if (type(c[i + 1]) == (v3 ? 6u : 4u) && (int)num(c[i + 1]) == out) { at.push_back(i + 1); wrote |= (c[i + 1] >> 16) & 15; }
        }
        i += 1 + n;
    }
    const int r = temp + 1; if (end < 0 || out < 0 || wrote != 15 || r > (v3 ? 31 : 11)) return o;
    o.assign(c, c + end); for (int i : at) o[i] = (o[i] & 0x8fffe000 & ~0x1800u) | (DWORD)r;       // the place goes to a spare register first
    const DWORD len = old ? 0 : 1u << 24, T = 0x80000000u | r, K = 0xa0000000u | (name.compare(0, 3, "SKY") == 0 ? 254 : 255); auto sw = [](int a) { return (DWORD)(a * 0x55) << 16; };
    const DWORD add[] = {4 | len * 4, T | 0x00040000, T | sw(2), K | sw(2), K | sw(1),              // z = z * c.z + c.y
                         4 | len * 4, T | 0x00040000, T | sw(3), K | sw(0), T | sw(2),              // z = w * c.x + z
                         1 | len * 2, (v3 ? 0xe0000000u : 0xc0000000u) | 0x000f0000 | out, T | 0x00e40000, 0x0000ffff};
    o.insert(o.end(), add, add + sizeof(add) / 4); return o;
}
static void TurnedReset() { s_clips = 0; s_tNow = s_tOver = false; s_zf = D3DCMP_LESSEQUAL; s_bias = s_slope = 0; }      // the device starts anew
int g_notTurned = 0;
int g_rtStat = 0;                                               // debug (remote command "shadowmaps"): what is in the shadow maps
static void RtStat(IDirect3DDevice9* d) {
    IDirect3DSurface9 *rt = nullptr, *sys = nullptr; if (FAILED(d->GetRenderTarget(0, &rt)) || !rt) return;
    D3DSURFACE_DESC sd; rt->GetDesc(&sd);
    if (sd.Format == D3DFMT_R32F && SUCCEEDED(d->CreateOffscreenPlainSurface(sd.Width, sd.Height, sd.Format, D3DPOOL_SYSTEMMEM, &sys, nullptr))) {
        D3DLOCKED_RECT r; float lo = 9, hi = -9; long n = 0; DWORD zf = 0, ze = 0; float c[8] = {}; D3DVIEWPORT9 v = {}; d->GetRenderState(D3DRS_ZFUNC, &zf); d->GetRenderState(D3DRS_ZENABLE, &ze); d->GetVertexShaderConstantF(254, c, 2); d->GetViewport(&v);
        if (SUCCEEDED(d->GetRenderTargetData(rt, sys)) && SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
            for (UINT y = 0; y < sd.Height; y += 4) { const float* p = (const float*)((const char*)r.pBits + y * r.Pitch); for (UINT x = 0; x < sd.Width; x += 4) { lo = std::min(lo, p[x]); hi = std::max(hi, p[x]); if (p[x] < 0.9999f) ++n; } }
            sys->UnlockRect();
        }
        Log("shadow map %p: %.4f to %.4f, %.2f%% drawn; zfunc %lu (theirs %lu) z %lu turned %d c254 %g %g %g c255 %g %g %g view %g-%g", rt, lo, hi, n * 1600.0 / sd.Width / sd.Height, zf, s_zf, ze, s_tNow, c[0], c[1], c[2], c[4], c[5], c[6], v.MinZ, v.MaxZ);
    }
    if (sys) sys->Release(); rt->Release();
}
static HRESULT WINAPI Hk_SetRT(IDirect3DDevice9* d, DWORD i, IDirect3DSurface9* s) {
    if (s_list == 2 && !g_modDraw) { IDirect3DSurface9* ds = nullptr; d->GetDepthStencilSurface(&ds); char b[300]; snprintf(b, sizeof(b), "RT%lu %s  (depth %s)", i, SurfText(s).c_str(), SurfText(ds).c_str()); if (ds) ds->Release(); ListLine(b);
        if (i == 0) { std::string st = "    from"; uint32_t* sp = (uint32_t*)__builtin_frame_address(0); int k = 0; for (int q = 0; q < 700 && k < 14; ++q) if (sp[q] > 0x401005 && sp[q] < 0xd99000 && (*(uint8_t*)(uintptr_t)(sp[q] - 5) == 0xE8 || *(uint8_t*)(uintptr_t)(sp[q] - 2) == 0xFF)) { char t[12]; snprintf(t, 12, " %X", (unsigned)sp[q]); st += t; ++k; } ListLine(st); } }
    if (!g_modDraw && i == 0 && s && g_mainRt && g_stage == ST_WORLD) {
        D3DSURFACE_DESC sd; if (SUCCEEDED(s->GetDesc(&sd)) && sd.Format == D3DFMT_A16B16G16R16F && (int)sd.Width == g_bbW / 4) SceneBloom(d);
    }
    if (s_wqOpen && !g_modDraw) WaterEnd();
    if (g_rtStat && !g_modDraw && i == 0) RtStat(d);
    if (!g_modDraw && i == 0) s = AaPictureFor(s);
    HRESULT hr = o_SetRT(d, i, s);
    if (g_gpuProf > 0 && !g_modDraw && i == 0 && s) GpuProfTarget(d, s);
    if (!g_modDraw && i == 0) { g_mainRt = SceneTargetNow(d); TurnedNow(d); }
    return hr;
}
// The game empties the depth buffer before it draws the hands. With TAA they get the near half of its range instead, so the
// world's depth stays and needs no copy.
typedef HRESULT (WINAPI* SetView_t)(IDirect3DDevice9*, const D3DVIEWPORT9*); static SetView_t o_SetView;
static HRESULT WINAPI Hk_SetView(IDirect3DDevice9* d, const D3DVIEWPORT9* v) {
    if (v && !g_modDraw && g_mainRt && (s_tNow || (g_handsNear && g_stage == ST_HANDS))) {
        D3DVIEWPORT9 w = *v; if (g_handsNear && g_stage == ST_HANDS) { w.MinZ *= 0.5f; w.MaxZ *= 0.5f; }
        if (s_tNow) { const float a = w.MinZ; w.MinZ = 1.f - w.MaxZ; w.MaxZ = 1.f - a; }
        return o_SetView(d, &w);
    }
    return o_SetView(d, v);
}
static HRESULT WINAPI Hk_Clear(IDirect3DDevice9* d, DWORD n, const D3DRECT* r, DWORD f, D3DCOLOR c, float z, DWORD st) {
    if (s_list == 2 && !g_modDraw) { char b[100]; snprintf(b, sizeof(b), "clear flags %lu color %08lx z %.2f", f, c, z); ListLine(b); }
    if (!g_modDraw && SceneClear(d, f)) { D3DVIEWPORT9 v; if (SUCCEEDED(d->GetViewport(&v))) { v.MinZ = s_tNow ? 0.5f : 0.f; v.MaxZ = s_tNow ? 1.f : 0.5f; o_SetView(d, &v); } return D3D_OK; }
    if (!g_modDraw && (f & D3DCLEAR_ZBUFFER)) { if (g_stage == ST_DONE) { s_tOver = true; TurnedNow(d); } if (s_tNow) z = 1.f - z; }
    return o_Clear(d, n, r, f, c, z, st);
}
void ScenePlain(IDirect3DSurface9* s);
static HRESULT WINAPI Hk_Stretch(IDirect3DDevice9* d, IDirect3DSurface9* a, const RECT* ar, IDirect3DSurface9* b, const RECT* br, D3DTEXTUREFILTERTYPE f) {
    if (s_list == 2 && !g_modDraw) { char t[300]; snprintf(t, sizeof(t), "stretch %s -> %s", SurfText(a).c_str(), SurfText(b).c_str()); ListLine(t); }
    if (!g_modDraw && (AaPictureFor(a) != a || AaPictureFor(b) != b)) AaPictureBack(d);
    if (!g_modDraw && MsaaNow() && g_mainRt && g_stage == ST_WORLD && a && b) {
        D3DSURFACE_DESC x, y; if (SUCCEEDED(a->GetDesc(&x)) && SUCCEEDED(b->GetDesc(&y)) && x.MultiSampleType != D3DMULTISAMPLE_NONE && y.MultiSampleType == D3DMULTISAMPLE_NONE && x.Width == y.Width && x.Height == y.Height && (int)y.Width == g_bbW && y.Format == D3DFMT_A16B16G16R16F) ScenePlain(b);
    }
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
float4 cQ : register(c41);       // are there plants it knows nothing of, have they a part of their own, near * far, far
float4 cR : register(c42);       // far - near, strength
float4 cG : register(c43);       // the world's fog: near, range, power
float4 cU : register(c44);       // the screen's part of the depth picture
sampler2D sPl : register(s10);   // the plants' part (a quarter of the size)
float4 cW : register(c45);       // w, h, 1/w, 1/h of it
float4 cV : register(c46);       // how far apart things may be: near by, more for each unit away
float Plants(float2 uv, float z) {
    float2 p = uv * cW.xy - 0.5, b = floor(p), f = p - b, sum = 0; float k = 1.0 / (cV.x + z * cV.y);
    static const float2 kO[4] = {float2(0.5, 0.5), float2(1.5, 0.5), float2(0.5, 1.5), float2(1.5, 1.5)};
    [unroll] for (int i = 0; i < 4; ++i) {
        float3 t = tex2Dlod(sPl, float4((b + kO[i]) * cW.zw, 0, 0)).rgb; float2 w = lerp(1 - f, f, kO[i] - 0.5);
        sum += t.rg * ((w.x * w.y + 0.01) * saturate(1.5 - abs(t.b - z) * k));
    }
    return saturate((sum.x + 0.0005) / (sum.y + 0.0005));
}
float Occlusion(float2 uv) {     // the same as kApply in scene.cpp
    float d = DEPTH(tex2Dlod(sZ, float4(uv * cU.xy, 0, 0)).r), z = cQ.z / (cQ.w - d * cR.x);
    [branch] if (z > cQ.w * 0.98 || d < 0.5) return 1;           // the sky; the hands, which are in the near half
    float2 p = uv * cP.xy - 0.25, b = floor(p - 0.5) + 0.5, f = saturate(p - b);
    float sum = 0, ws = 1e-4, m = 1e9;
    static const float2 kO[4] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 1)};
    [unroll] for (int i = 0; i < 4; ++i) {
        float2 o = kO[i], t = tex2Dlod(sAo, float4((b + o) * cP.zw, 0, 0)).rg, w2 = lerp(1 - f, f, o);
        float w = (w2.x * w2.y + 0.02) / (cG.w + abs(t.g - z) / z);
        sum += t.r * w; ws += w; m = min(m, t.g - z);
    }
    float fog = cG.y > 1 ? pow(saturate(1.0 - (cG.x - z) / cG.y), max(cG.z, 0.01)) : 0;
    float ao = lerp(saturate(sum / ws), 1.0, cQ.x * saturate(m / z * 125.0 - 0.5));      // nearer than all it was made of: a plant
    [branch] if (cQ.y > 0) ao *= Plants(uv, z);
    return lerp(pow(ao, cR.y), 1.0, saturate(fog));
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
#ifdef DEBUGSHADOW
    if (cX.z > 3.5) return float4(face.w, 1 - face.w, 0, 1);
    if (cX.z > 2.5) return float4(t, 1 - t, 0, 1);
    if (cX.z > 1.5) return float4(MAP(saturate(at.xy / at.w * float2(0.5, -0.5) + 0.5)).r, at.z, 0, 1);
    if (cX.z > 0.5) return float4(1, 0.2, 0.2, 1);
#endif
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
// The Pip-Boy's and the terminals' screens (ISIFSCANBLEND.pso): the page, its glow, the lines and a band that wanders. The glow
// was nine copies of the page around each point, some pixels of the page apart; now that the page is finer (fixes.cpp) it takes
// twenty-five over the same width.
static const char* kScreenPs = R"(
sampler2D s0 : register(s0); sampler2D s1 : register(s1); sampler2D s2 : register(s2); sampler2D s3 : register(s3);
float4 c0_ : register(c0); float4 c1_ : register(c1); float4 c2_ : register(c2); float4 c3_ : register(c3);
float4 cK : register(c28);       // how much finer the page is
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float z = uv.y + c0_.y; float2 p = float2(uv.x, z <= c0_.z ? z : z - c0_.z), d = c3_.xy * cK.x;
    const float W[5] = {0.16, 0.2133, 0.2534, 0.2133, 0.16};
    float4 glow = 0;
    [unroll] for (int y = 0; y < 5; ++y) [unroll] for (int x = 0; x < 5; ++x) glow += tex2D(s0, p + d * float2(x - 2, y - 2) * 0.6) * (W[x] * W[y]);
    float4 r = glow * c0_.x * c2_ + tex2D(s1, p);
    if (c1_.x > 0) r.rgb += tex2D(s3, float2(0.5, uv.y * c1_.x - c1_.y + 1.0)).rgb * c1_.z * c2_.rgb * 0.35;
    return c0_.w > 0 ? r * tex2D(s2, uv * c0_.w) : r;
}
)";
bool PixelShaderCode2(const std::string& src, std::vector<uint8_t>& out); bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out); bool VertexShaderCode(const std::string& src, std::vector<uint8_t>& out);
static IDirect3DPixelShader9* s_screen = nullptr; static bool s_screenTried = false; int g_glowOff = 0;
static IDirect3DPixelShader9* s_shadow[2] = {}; int g_shadowDbg = 0;
static IDirect3DPixelShader9 *s_final[4] = {}, *s_noHaze = nullptr;
static IDirect3DDevice9* s_fxDev = nullptr;
static bool s_fxFailed = false;
int g_hdrLog = 0;                                               // debug: 1 write down the last shader's numbers
static float s_fixedLum = 0;
enum { FX_NONE, FX_FINAL, FX_FINALCIN, FX_REFRACT, FX_SHADOW, FX_SHADOWA, FX_SCREEN };
static int s_fx = FX_NONE;
static int FxOf(const std::string& n) {
    if (n.compare(0, 18, "ISHDRBLENDINSHADER") == 0) return n.compare(0, 21, "ISHDRBLENDINSHADERCIN") == 0 ? FX_FINALCIN : FX_FINAL;
    if (n == "SLS2156.pso") return FX_SHADOW;
    if (n == "SLS2157.pso") return FX_SHADOWA;
    if (n == "ISIFSCANBLEND.pso") return FX_SCREEN;
    return n.compare(0, 9, "ISREFRACT") == 0 ? FX_REFRACT : FX_NONE;
}
int g_dbgPlain = 0;                                             // debug: 1 the plain shadow filter, 2 the occlusion as without TAA
static bool FxReady(IDirect3DDevice9* d) {
    static int plain = 0; if (plain != (g_dbgPlain & 1)) { plain = g_dbgPlain & 1; s_noHaze = nullptr; }
    if (s_fxDev != d) { s_fxDev = d; s_final[0] = s_final[1] = s_final[2] = s_final[3] = s_noHaze = s_shadow[0] = s_shadow[1] = s_screen = nullptr; s_fxFailed = s_screenTried = false; }
    if (s_fxFailed) return false;
    if (s_noHaze) return true;
    const bool was = g_modDraw; g_modDraw = true; std::vector<uint8_t> c;
    bool ok = true;
    for (int i = 0; i < 2 && ok; ++i) ok = PixelShaderCode2(std::string(i ? "#define GRADE\n" : "") + kFinalPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_final[i]));
    // DXVK takes a pixel shader of version 3 with the game's vertex shaders of version 2, and that can leave the work out
    // where the shadow does not reach; Windows' own Direct3D does not, so it gets the version without the test.
    for (int i = 0; i < 2 && ok; ++i) ok = (g_usingDxvk && !plain ? PixelShaderCode : PixelShaderCode2)(std::string(g_cfg.dbgGfxProbe ? "#define DEBUGSHADOW\n" : "") + std::string(g_usingDxvk && !plain ? "#define BRANCH\n" : "") + (i ? "#define ALPHA min(al, dark)\n" : "#define ALPHA (v > 0 ? dark : 1)\n") + kShadowPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_shadow[i]));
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
// Holes cut into surfaces: broken concrete, torn metal, fences, litter. Most of these pictures (DXT1) keep black in their holes; where
// the graphics card blends a point of the surface with one of a hole the edge turns black, and as anything above "nothing" was drawn,
// it ran along the points of the picture in steps. Drawn with such a picture, the shader gets the black taken out of the blend again
// (it is exactly the share that is missing), and near by it cuts in the middle between surface and hole: an even line.
static std::vector<DWORD> CutClean(const DWORD* c) {
    std::vector<DWORD> o; const DWORD ver = c[0]; if (ver < 0xffff0200) return o;
    auto type = [](DWORD t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }; auto num = [](DWORD t) { return t & 0x7ff; };
    int temps = -1, base = 0, after = -1, reg = -1; uint32_t consts = 0; size_t n = 1;
    while (c[n] != 0xffff && n < 8192) {                       // what it uses
        const DWORD op = c[n]; if ((op & 0xffff) == 0xfffe) {
            const uint32_t len = (op >> 16) & 0x7fff;
            if (len > 7 && c[n + 1] == MAKEFOURCC('C', 'T', 'A', 'B')) { const uint8_t* b = (const uint8_t*)&c[n + 2]; const uint32_t* h = (const uint32_t*)b; for (uint32_t k = 0; k < h[3]; ++k) { const uint8_t* e = b + h[4] + k * 20; if (*(const uint16_t*)(e + 4) == 3 && *(const uint16_t*)(e + 6) == 0) base = !strcmp((const char*)b + *(const uint32_t*)e, "BaseMap"); } }
            n += 1 + len; continue;
        }
        const int len = (op >> 24) & 15, code = op & 0xffff;
        for (int i = 1; i <= len; ++i) { if ((code == 0x51 && i > 1) || (code == 0x1f && i == 1)) continue; const DWORD t = c[n + i]; if (!(t & 0x80000000)) continue; if (type(t) == 0) temps = std::max(temps, (int)num(t)); if (type(t) == 2 && num(t) < 32) consts |= 1u << num(t); }
        if (code == 0x42 && len == 3 && after < 0 && type(c[n + 3]) == 10 && num(c[n + 3]) == 0 && type(c[n + 1]) == 0 && ((c[n + 1] >> 16) & 15) == 15) { reg = num(c[n + 1]); after = (int)n; }
        n += 1 + len;
    }
    int k = 31; while (k >= 0 && consts >> k & 1) --k;
    if (!base || after < 0 || k < 0 || temps + 1 > (ver == 0xffff0200 ? 11 : 31)) return o;
    const DWORD T = temps + 1, R = reg, C = 0xa0000000u | k; const auto f = [](float v) { DWORD u; memcpy(&u, &v, 4); return u; };
    const auto dst = [](DWORD r, DWORD m) { return 0x80000000u | r | m << 16; }; const auto src = [](DWORD r, DWORD sw) { return 0x80000000u | r | sw << 16; }; const auto con = [&](DWORD sw) { return C | sw << 16; };
    constexpr DWORD X = 0, Y = 0x55, Z = 0xaa, W = 0xff, ALL = 0xe4, NEG = 0x01000000, SAT = 0x100000;
    size_t i = 1; while ((c[i] & 0xffff) == 0xfffe) i += 1 + ((c[i] >> 16) & 0x7fff);
    o.assign(c, c + i); o.insert(o.end(), {0x05000051, 0xa00f0000u | k, f(.4f), f(1.5f), f(1 / 255.f), f(0)});
    o.insert(o.end(), c + i, c + after + 4);
    const bool slope = ver != 0xffff0200;                      // how fast the surface changes to a hole here: far away the old cut stays
    if (slope) o.insert(o.end(), {0x0200005b, dst(T, 1), src(R, W), 0x0200005c, dst(T, 2), src(R, W), 0x02000023, dst(T, 3), src(T, ALL), 0x03000002, dst(T, 1), src(T, X), src(T, Y),
        0x03000002, dst(T, 1) | SAT, src(T, X) | NEG, con(Y), 0x03000005, dst(T, 1), src(T, X), con(X)});
    else o.insert(o.end(), {0x02000001, dst(T, 1), con(X)});
    o.insert(o.end(), {0x03000002, dst(T, 1), src(R, W), src(T, X) | NEG, 0x0300000b, dst(T, 2), src(R, W), con(Z), 0x02000006, dst(T, 4), src(T, Y), 0x03000005, dst(R, 7), src(R, ALL), src(T, Z),
        0x04000058, dst(R, 8), src(T, X), src(R, W), con(W)});
    o.insert(o.end(), c + after + 4, c + n + 1);
    return o;
}
static std::unordered_map<void*, IDirect3DPixelShader9*> s_cut; int g_cutOff = 0, g_cutDraws = 0; static IDirect3DPixelShader9* s_ps0 = nullptr;
static IDirect3DPixelShader9* CutShader(IDirect3DDevice9* d) {
    if (g_cutOff || !g_cfg.fixEdges || !s_ps0 || (g_stage != ST_WORLD && g_stage != ST_HANDS) || !g_mainRt) return nullptr;
    DWORD fn = 0, ref = 0; d->GetRenderState(D3DRS_ALPHAFUNC, &fn); if (fn != D3DCMP_GREATER) return nullptr; d->GetRenderState(D3DRS_ALPHAREF, &ref);
    IDirect3DBaseTexture9* t = nullptr; d->GetTexture(0, &t); if (!t) return nullptr;
    D3DSURFACE_DESC sd = {}; const bool dxt1 = t->GetType() == D3DRTYPE_TEXTURE && SUCCEEDED(((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd)) && sd.Format == D3DFMT_DXT1; t->Release(); if (!dxt1) return nullptr;
    auto it = s_cut.find(s_ps0);
    if (it == s_cut.end()) {
        IDirect3DPixelShader9* made = nullptr; UINT n = 0; std::vector<uint8_t> c;
        if (SUCCEEDED(s_ps0->GetFunction(nullptr, &n)) && n) { c.resize(n + 4); if (SUCCEEDED(s_ps0->GetFunction(c.data(), &n))) {
            const std::vector<DWORD> t = CutClean((const DWORD*)c.data()); const bool was = g_modDraw; g_modDraw = true;
            if (!t.empty() && FAILED(d->CreatePixelShader(t.data(), &made))) { made = nullptr; Log("Edges: %s is refused", s_curPs->c_str()); }
            g_modDraw = was;
        } }
        it = s_cut.emplace(s_ps0, made).first; if (g_cfg.dbgRemote) Log("Edges: %s %s (alpha test %lu)", s_curPs->c_str(), made ? "made clean" : "left as it is", ref);
    }
    if (it->second) ++g_cutDraws;
    return it->second;
}
// Blades of grass with even edges in every single frame. The game draws a point of a blade or it doesn't, which leaves steps; TAA evens them out
// over some frames, but where a blade has only just come into sight, or moves on, there are none yet. So each blade is drawn twice: what it
// covers by more than half as before, and then its rims, of which less than half is blade, as strongly as it covers them and without a word
// about their depth: a blade behind them, drawn later, is not kept out. (Were the solid part mixed with what is there already, too, it would be the dark
// ground instead of the blade behind: dotted lines.) How far a point is from the cut comes from how fast the picture changes there.
int g_rimOff = 0, g_rimDraws = 0;                                // debug: 1 as the game cuts it, 2 without the rims, 3 with them although TAA is on
static std::vector<DWORD> GrassCut(const DWORD* c, bool rim) {
    std::vector<DWORD> o; const DWORD ver = c[0]; if (ver < 0xffff0201) return o;                // (it takes how things change from point to point)
    auto type = [](DWORD t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }; auto num = [](DWORD t) { return t & 0x7ff; };
    int temps = -1; uint32_t consts = 0; size_t n = 1, cut = 0, last = 0; float def[32][4] = {}; bool has[32] = {};
    while (c[n] != 0xffff && n < 8192) {
        const DWORD op = c[n]; if ((op & 0xffff) == 0xfffe) { n += 1 + ((op >> 16) & 0x7fff); continue; }
        const int len = (op >> 24) & 15, code = op & 0xffff;
        if (code == 0x51 && num(c[n + 1]) < 32) { memcpy(def[num(c[n + 1])], &c[n + 2], 16); has[num(c[n + 1])] = true; }
        for (int i = 1; i <= len; ++i) { if ((code == 0x51 && i > 1) || (code == 0x1f && i == 1)) continue; const DWORD t = c[n + i]; if (!(t & 0x80000000)) continue; if (type(t) == 0) temps = std::max(temps, (int)num(t)); if (type(t) == 2 && num(t) < 32) consts |= 1u << num(t); }
        // add x, -solid, how solid it must be; cmp y, x, 0, 1
        if (code == 0x58 && len == 4 && last && (c[last] & 0xffff) == 2 && !cut) {
            const DWORD x = c[n + 2], z = c[n + 3], u = c[n + 4]; const int sx = (x >> 16) & 3, bit = (c[last + 1] >> 16) & 15; auto val = [&](DWORD t) { return type(t) == 2 && num(t) < 32 && has[num(t)] ? def[num(t)][(t >> 16) & 3] : -9.f; };
            const bool less = ((c[last + 2] >> 24) & 15) == 1 && type(c[last + 2]) == 0 && ((c[last + 2] >> 16) & 3) == 3 && type(c[last + 3]) == 2 && num(c[last + 3]) == 3;
            if (type(x) == 0 && num(x) == num(c[last + 1]) && type(c[last + 1]) == 0 && bit == 1 << sx && ((x >> 24) & 15) == 0 && less && val(z) == 0.f && val(u) == 1.f) cut = n;
        }
        last = n; n += 1 + len;
    }
    int k = 31; while (k >= 0 && consts >> k & 1) --k;
    if (!cut || k < 0 || temps + 1 > 31) return o;
    const DWORD T = temps + 1, C = 0xa0000000u | k, x = c[cut + 2] & 0xf0ffffffu, X0 = (x & 0x00030000u) >> 16, xs = (x & 0xff00ffffu) | (X0 * 0x55u) << 16; const auto f = [](float v) { DWORD u; memcpy(&u, &v, 4); return u; };
    const auto dst = [](DWORD r, DWORD m) { return 0x80000000u | r | m << 16; }; const auto src = [](DWORD r, DWORD sw) { return 0x80000000u | r | sw << 16; }; const auto con = [&](DWORD sw) { return C | sw << 16; };
    constexpr DWORD X = 0, Y = 0x55, Z = 0xaa, W = 0xff, NEG = 0x01000000, SAT = 0x100000;
    size_t i = 1; while ((c[i] & 0xffff) == 0xfffe) i += 1 + ((c[i] >> 16) & 0x7fff);
    o.assign(c, c + i); o.insert(o.end(), {0x05000051, 0xa00f0000u | k, f(.002f), f(.6f), f(.5f), f(0)}); o.insert(o.end(), c + i, c + cut);
    o.insert(o.end(), {0x0200005b, dst(T, 1), xs, 0x0200005c, dst(T, 2), xs, 0x02000023, dst(T, 3), src(T, 0xe4), 0x03000002, dst(T, 1), src(T, X), src(T, Y),      // how much the solidity changes over a point
        0x0300000b, dst(T, 1), src(T, X), con(X), 0x0300000a, dst(T, 1), src(T, X), con(Y), 0x02000006, dst(T, 1), src(T, X),
        0x04000004, dst(T, 1) | SAT, xs | NEG, src(T, X), con(Z), 0x03000002, dst(T, 2), src(T, X), con(Z) | NEG});                                                  // the part of the point that is blade; above a half?
    if (rim) o.insert(o.end(), {c[cut], c[cut + 1], src(T, Y), con(W), src(T, X)}); else o.insert(o.end(), {0x03000002, dst(T, 4), con(Z), con(Z), c[cut], c[cut + 1], src(T, Y), src(T, Z), con(W)});      // (one instruction may read one constant: 1 is a half twice)
    o.insert(o.end(), c + cut + 5, c + n + 1);
    return o;
}
// With MSAA the graphics card makes samples of a blade's solidity (the game's "TMS" shaders give it 1.75 times what the picture has, so blades were half as
// wide again, with soft edges). Now it gets how much of the point the blade covers, reckoned as above.
static std::vector<DWORD> GrassCover(const DWORD* c) {
    std::vector<DWORD> o; const DWORD ver = c[0]; if (ver < 0xffff0201) return o;
    auto type = [](DWORD t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }; auto num = [](DWORD t) { return t & 0x7ff; };
    int temps = -1; uint32_t consts = 0; size_t n = 1, cut = 0; float def[32][4] = {}; bool has[32] = {};
    while (c[n] != 0xffff && n < 8192) {
        const DWORD op = c[n]; if ((op & 0xffff) == 0xfffe) { n += 1 + ((op >> 16) & 0x7fff); continue; }
        const int len = (op >> 24) & 15, code = op & 0xffff;
        if (code == 0x51 && num(c[n + 1]) < 32) { memcpy(def[num(c[n + 1])], &c[n + 2], 16); has[num(c[n + 1])] = true; }
        for (int i = 1; i <= len; ++i) { if ((code == 0x51 && i > 1) || (code == 0x1f && i == 1)) continue; const DWORD t = c[n + i]; if (!(t & 0x80000000)) continue; if (type(t) == 0) temps = std::max(temps, (int)num(t)); if (type(t) == 2 && num(t) < 32) consts |= 1u << num(t); }
        const DWORD x = c[n + 2], k = c[n + 3];                      // mul_sat a.w, picture.w, 1.75
        if (code == 5 && len == 3 && !cut && ((c[n + 1] >> 16) & 15) == 8 && (c[n + 1] & 0x100000) && type(x) == 0 && ((x >> 16) & 0xff) == 0xff && !((x >> 24) & 15) && type(k) == 2 && num(k) < 32 && has[num(k)] && def[num(k)][(k >> 16) & 3] == 1.75f) cut = n;
        n += 1 + len;
    }
    int k = 31; while (k >= 0 && consts >> k & 1) --k;
    if (!cut || k < 0 || temps + 1 > 31) return o;
    const DWORD T = temps + 1, C = 0xa0000000u | k, x = c[cut + 2]; const auto f = [](float v) { DWORD u; memcpy(&u, &v, 4); return u; };
    const auto dst = [](DWORD r, DWORD m) { return 0x80000000u | r | m << 16; }; const auto src = [](DWORD r, DWORD sw) { return 0x80000000u | r | sw << 16; }; const auto con = [&](DWORD sw) { return C | sw << 16; };
    constexpr DWORD X = 0, Y = 0x55, Z = 0xaa, W = 0xff, NEG = 0x01000000;
    size_t i = 1; while ((c[i] & 0xffff) == 0xfffe) i += 1 + ((c[i] >> 16) & 0x7fff);
    o.assign(c, c + i); o.insert(o.end(), {0x05000051, 0xa00f0000u | k, f(.002f), f(.6f), f(.43f), f(.5f)}); o.insert(o.end(), c + i, c + cut);      // (the models draw from a third or from a half on: in between)
    o.insert(o.end(), {0x0200005b, dst(T, 1), x, 0x0200005c, dst(T, 2), x, 0x02000023, dst(T, 3), src(T, 0xe4), 0x03000002, dst(T, 1), src(T, X), src(T, Y),
        0x0300000b, dst(T, 1), src(T, X), con(X), 0x0300000a, dst(T, 1), src(T, X), con(Y), 0x02000006, dst(T, 1), src(T, X), 0x03000002, dst(T, 2), x, con(Z) | NEG,
        0x04000004, c[cut + 1], src(T, Y), src(T, X), con(W)});
    o.insert(o.end(), c + cut + 4, c + n + 1);
    return o;
}
// The rims of a tree's or bush's leaves: there the graphics card itself compares the solidity the shader ends with. What it must exceed falls step by step
// while a tree comes into sight: it is given to the shader with each draw, in a place among the constants (at) that the shader has no use for.
static std::vector<DWORD> LeafRim(const DWORD* c, int* at) {
    std::vector<DWORD> o; const DWORD ver = c[0]; if (ver < 0xffff0201) return o;
    auto type = [](DWORD t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }; auto num = [](DWORD t) { return t & 0x7ff; };
    int temps = -1; uint32_t consts = 0; size_t n = 1, end = 0, last = 0;
    while (c[n] != 0xffff && n < 8192) {
        const DWORD op = c[n]; if ((op & 0xffff) == 0xfffe) { n += 1 + ((op >> 16) & 0x7fff); continue; }
        const int len = (op >> 24) & 15, code = op & 0xffff;
        for (int i = 1; i <= len; ++i) { if ((code == 0x51 && i > 1) || (code == 0x1f && i == 1)) continue; const DWORD t = c[n + i]; if (!(t & 0x80000000)) continue; if (type(t) == 0) temps = std::max(temps, (int)num(t)); if (type(t) == 2 && num(t) < 32) consts |= 1u << num(t); }
        if (type(c[n + 1]) == 8 && code != 0x51 && code != 0x1f) { if (end) return o; end = n; }      // the color it ends with, written once
        last = n; n += 1 + len;
    }
    int k = 31; while (k >= 0 && consts >> k & 1) --k;
    if (!end || end != last || (c[end] & 0xffff) != 1 || num(c[end + 1]) != 0 || type(c[end + 2]) != 0 || ((c[end + 2] >> 16) & 0xff) != 0xe4 || ((c[end + 2] >> 24) & 15) || k < 0 || temps + 1 > 31) return o;
    const DWORD T = temps + 1, R = num(c[end + 2]), C = 0xa0000000u | k;
    const auto dst = [](DWORD r, DWORD m) { return 0x80000000u | r | m << 16; }; const auto src = [](DWORD r, DWORD sw) { return 0x80000000u | r | sw << 16; }; const auto con = [&](DWORD sw) { return C | sw << 16; };
    constexpr DWORD X = 0, Y = 0x55, W = 0xff, ALL = 0xe4, NEG = 0x01000000, SAT = 0x100000;
    o.assign(c, c + end); *at = k;
    o.insert(o.end(), {0x0200005b, dst(T, 1), src(R, W), 0x0200005c, dst(T, 2), src(R, W), 0x02000023, dst(T, 3), src(T, ALL), 0x03000002, dst(T, 1), src(T, X), src(T, Y),
        0x0300000b, dst(T, 1), src(T, X), con(X), 0x02000006, dst(T, 1), src(T, X), 0x03000002, dst(T, 2), src(R, W), con(0xaa) | NEG,
        0x04000004, dst(T, 1) | SAT, src(T, Y), src(T, X), con(Y), 0x03000002, dst(T, 2), src(T, X), con(Y) | NEG, 0x04000058, dst(R, 8), src(T, Y), con(W), src(T, X)});
    o.insert(o.end(), c + end, c + n + 1);
    return o;
}
struct GrassPs { IDirect3DPixelShader9 *solid = nullptr, *rim = nullptr; int at = -1; }; static std::unordered_map<uint64_t, GrassPs> s_grass;      // (by shader; for leaves with a one above it)
static void GrassForget(void* ps) { for (auto g = s_grass.begin(); g != s_grass.end();) if ((uint32_t)g->first == (uint32_t)(uintptr_t)ps) { if (g->second.solid) g->second.solid->Release(); if (g->second.rim) g->second.rim->Release(); g = s_grass.erase(g); } else ++g; }
static const GrassPs* GrassShaders(IDirect3DDevice9* d) {
    if (!s_aTest || s_place->kind < MK_LEAF || g_rimOff == 1 || !g_cfg.fixGrass || !g_cfg.fixEdges || !s_ps0 || g_stage != ST_WORLD || !g_mainRt) return nullptr;
    const bool leaf = s_place->kind == MK_LEAF; DWORD ref = 0; if (leaf && MsaaNow()) return nullptr;
    if (leaf) { DWORD fn = 0, ab = 0; d->GetRenderState(D3DRS_ALPHAFUNC, &fn); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_ALPHAREF, &ref); if (fn != D3DCMP_GREATER || ab || !ref) return nullptr; }
    const uint64_t key = (uint32_t)(uintptr_t)s_ps0 | (uint64_t)leaf << 32; auto it = s_grass.find(key);
    if (it == s_grass.end()) {
        GrassPs g; UINT n = 0; std::vector<uint8_t> c;
        if (SUCCEEDED(s_ps0->GetFunction(nullptr, &n)) && n) { c.resize(n + 4); if (SUCCEEDED(s_ps0->GetFunction(c.data(), &n))) {
            const bool was = g_modDraw; g_modDraw = true; std::vector<DWORD> cover; if (MsaaNow()) cover = GrassCover((const DWORD*)c.data());
            if (!cover.empty()) { const HRESULT hr = d->CreatePixelShader(cover.data(), &g.solid); if (FAILED(hr)) { g.solid = nullptr; Log("%s: refused for MSAA (0x%08lX)", s_curPs->c_str(), hr); } }
            else for (int r = leaf; r < 2; ++r) { const std::vector<DWORD> t = leaf ? LeafRim((const DWORD*)c.data(), &g.at) : GrassCut((const DWORD*)c.data(), r); IDirect3DPixelShader9** to = r ? &g.rim : &g.solid; HRESULT hr = S_OK; if (t.empty() || FAILED(hr = d->CreatePixelShader(t.data(), to))) { *to = nullptr; Log("%s: %s %s (0x%08lX)", s_curPs->c_str(), r ? "rims" : "blades", t.empty() ? "not understood" : "refused", hr); } }
            g_modDraw = was; if (cover.empty() && (!g.rim || (!leaf && !g.solid))) { if (g.solid) g.solid->Release(); if (g.rim) g.rim->Release(); g = {}; }
        } }
        Log("%s: %s, %lu (version %lx) %s", leaf ? "Leaves" : "Grass", s_curPs->c_str(), ref, c.size() >= 4 ? *(DWORD*)c.data() & 0xffff : 0ul, g.rim ? "with even edges" : g.solid ? "with even edges for MSAA" : "left as it is");
        it = s_grass.emplace(key, g).first;
    }
    return it->second.rim || it->second.solid ? &it->second : nullptr;
}
template <class F> static HRESULT GrassDraw(IDirect3DDevice9* d, const GrassPs* g, F draw) {
    IDirect3DPixelShader9* was = s_ps0; if (g->solid) o_SetPS(d, g->solid); const HRESULT hr = draw();
    DWORD ref = 0, zw = 0, ab = 0, sb = 0, db = 0; d->GetRenderState(D3DRS_ALPHAREF, &ref); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &ab); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db);
    // (TAA makes the edges up from several frames as it is: with it nothing of the rims was to be seen, still or moving, and they cost a second drawing of all the grass)
    if ((TaaOn() ? g_rimOff == 3 : !g_rimOff) && g->rim && (!g->solid || (ab && sb == D3DBLEND_SRCALPHA && db == D3DBLEND_INVSRCALPHA))) {
        float held[4]; if (g->at >= 0) { const float with[4] = {.002f, .5f, ref / 255.f, 0}; d->GetPixelShaderConstantF(g->at, held, 1); d->SetPixelShaderConstantF(g->at, with, 1); }
        o_SetPS(d, g->rim); if (zw) o_SetRS(d, D3DRS_ZWRITEENABLE, FALSE); if (ref) o_SetRS(d, D3DRS_ALPHAREF, 0);
        if (!ab) { o_SetRS(d, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA); o_SetRS(d, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA); o_SetRS(d, D3DRS_ALPHABLENDENABLE, TRUE); }
        draw(); ++g_rimDraws; if (g->at >= 0) d->SetPixelShaderConstantF(g->at, held, 1);
        if (!ab) { o_SetRS(d, D3DRS_ALPHABLENDENABLE, FALSE); o_SetRS(d, D3DRS_SRCBLEND, sb); o_SetRS(d, D3DRS_DESTBLEND, db); }
        if (ref) o_SetRS(d, D3DRS_ALPHAREF, ref); if (zw) o_SetRS(d, D3DRS_ZWRITEENABLE, zw);
    }
    o_SetPS(d, was); return hr;
}
struct FxSwap {
    IDirect3DDevice9* d; IDirect3DPixelShader9* old = nullptr; bool ao = false;
    explicit FxSwap(IDirect3DDevice9* dev) : d(dev) {
        if (s_passLog && s_curPs && s_curPs->compare(0, 2, "IS") == 0) ++s_passes[*s_curPs];
        if (s_fx == FX_NONE) { if (s_aTest) if (IDirect3DPixelShader9* c = CutShader(dev)) { old = s_ps0; old->AddRef(); o_SetPS(d, c); } return; }
        IDirect3DPixelShader9* to = nullptr;
        if (s_fx == FX_SCREEN) {
            if (g_glowOff || !FxReady(d)) return;
            if (!s_screenTried) { s_screenTried = true; const bool was = g_modDraw; g_modDraw = true; std::vector<uint8_t> c; if (!PixelShaderCode2(kScreenPs, c) || FAILED(d->CreatePixelShader((const DWORD*)c.data(), &s_screen))) { s_screen = nullptr; Log("The Pip-Boy's screen: its glow stays as the game draws it"); } g_modDraw = was; }
            IDirect3DBaseTexture9* t = nullptr; d->GetTexture(0, &t); D3DSURFACE_DESC sd = {}; if (t) { if (t->GetType() == D3DRTYPE_TEXTURE) ((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd); t->Release(); }
            if (!s_screen || !sd.Width) return;
            const float x[4] = {sd.Width / 1280.f, 0, 0, 0}; d->SetPixelShaderConstantF(28, x, 1); to = s_screen;
        } else if (s_fx >= FX_SHADOW) {
            if (!g_cfg.shadowSoft || !FxReady(d)) return;
            static uint32_t n = 0; static int last = -1; if (last != (int)g_stage) { last = g_stage; ++n; }
            const float x[4] = {1.f / std::max(256, g_cfg.shadowRes), (TaaOn() || g_cfg.aaMode == 7) ? (n % 64) * 0.0137f : 0.f, (float)g_shadowDbg, 0}; d->SetPixelShaderConstantF(28, x, 1);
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
static struct { void* p; const std::string* name; int fx; bool water, light; } s_psFast[256];         // what was looked up last, by the shader's address
static struct { void* p; const std::string* name; const VsPlace* at; } s_vsFast[256];
static bool s_water = false, s_unlit = false;
static inline uint32_t Slot(const void* p) { const uint32_t v = (uint32_t)(uintptr_t)p; return (v >> 4 ^ v >> 12) & 255; }
// Which shaders place their points in their own way.
static void Kind(Vs& v) {
    const std::string& n = v.name; auto is = [&](const char* p) { return n.compare(0, strlen(p), p) == 0; };
    v.at.blend = is("HAIR") || is("SKIN") || is("SM3"); v.at.person = v.at.kind == MK_BONES || is("HAIR") || is("SKIN");
    if (is("STLEAF")) v.at.kind = MK_LEAF;
    else if (is("GRASS2")) {                                   // GRASS2000 to 2023 and GRASS23x000 to 023
        const int k = atoi(n.c_str() + (n[6] == '3' ? 8 : 6));
        v.at.kind = k >= 16 && k < 20 ? MK_GRASSE : k == 20 || k == 22 || k == 23 ? MK_NONE : k % 4 >= 2 || k == 21 ? MK_GRASSB : MK_GRASS;
    }
}
static HRESULT WINAPI Hk_CreatePS(IDirect3DDevice9* d, const DWORD* fn, IDirect3DPixelShader9** out) {
    std::vector<DWORD> t;
    if (g_turned && !g_modDraw && fn && NameOf(fn) == "SKYSUNOCCL.pso") {      // it writes "as far as can be" itself: 1 becomes 0
        int n = 0; while (fn[n] != 0xffff && n < 4096) ++n; t.assign(fn, fn + n + 1);
        for (int i = 0; i < n; ++i) if (t[i] == 0x900f0800) t[i + 1] = 0xa0aa0000;
        fn = t.data();
    }
    HRESULT hr = o_CreatePS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) { s_psFast[Slot(*out)].name = nullptr; if (!g_modDraw) { s_ps[*out] = NameOf(fn); auto c = s_cut.find(*out); if (c != s_cut.end()) { if (c->second) c->second->Release(); s_cut.erase(c); } GrassForget(*out); } }
    return hr;
}
static HRESULT WINAPI Hk_CreateVS(IDirect3DDevice9* d, const DWORD* fn, IDirect3DVertexShader9** out) {
    HRESULT hr = E_FAIL; std::vector<DWORD> t;
    if (g_turned && !g_modDraw && fn) { const std::string n = NameOf(fn); t = Turned(fn, n); if (t.empty()) { if (n.compare(0, 2, "IS")) { ++g_notTurned; Log("Depth: %s is left as it is", n.c_str()); } } else hr = o_CreateVS(d, t.data(), out); if (!t.empty() && FAILED(hr)) Log("Depth: %s failed (0x%08lX)", n.c_str(), hr); }
    if (FAILED(hr)) hr = o_CreateVS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) { s_vsFast[Slot(*out)].name = nullptr; if (!g_modDraw) { Vs v = {NameOf(fn), PlaceOf(fn)}; Kind(v); s_vs[*out] = v; } }
    return hr;
}
static HRESULT WINAPI Hk_SetPS(IDirect3DDevice9* d, IDirect3DPixelShader9* p) {
    if (!g_modDraw) {
        auto& e = s_psFast[Slot(p)];
        if (e.p != p || !e.name) {
            auto it = p ? s_ps.find(p) : s_ps.end(); e.p = p; e.name = !p ? &kNone : it == s_ps.end() ? &kUnknown : &it->second;
            e.fx = p ? FxOf(*e.name) : FX_NONE; e.water = e.name->compare(0, 5, "WATER") == 0; e.light = e.name->compare(0, 7, "NOLIGHT") == 0;
        }
        s_curPs = e.name; s_fx = e.fx; s_water = e.water; s_unlit = e.light; s_ps0 = p;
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
void AuditDraw(IDirect3DDevice9* d, int stage, const char* ps, UINT tris); void AuditPresent();
// The glow of the Pip-Boy's lit button is a square of light in front of the panel, and the game writes its depth like a wall's: the
// ambient occlusion then took the empty air there for a surface, and the square showed as a lighter patch around the button.
struct GlowDepth {
    IDirect3DDevice9* d = nullptr;
    explicit GlowDepth(IDirect3DDevice9* dev) {
        if (!s_unlit || !g_mainRt || !MenuModeNow()) return;
        DWORD w = 0, b = 0, to = 0; dev->GetRenderState(D3DRS_ZWRITEENABLE, &w); if (!w) return;
        dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &b); dev->GetRenderState(D3DRS_DESTBLEND, &to); if (!b || to != D3DBLEND_ONE) return;
        d = dev; o_SetRS(d, D3DRS_ZWRITEENABLE, FALSE);
    }
    ~GlowDepth() { if (d) o_SetRS(d, D3DRS_ZWRITEENABLE, TRUE); }
};
// debug: what kinds of grass are drawn (by the points of the model), and all but one of them left out
static std::map<uint64_t, int> s_grassKinds; static bool s_grassTell = false; UINT g_grassOnly = 0; static float s_grassC3[4]; static DWORD s_grassSamp[4];
void GrassKinds(FILE* f) { s_grassKinds.clear(); s_grassTell = true; Sleep(500); s_grassTell = false; Sleep(50); for (auto& e : s_grassKinds) fprintf(f, "  %u points %u triangles, picture %u: %d draws\n", (unsigned)(e.first >> 40), (unsigned)(e.first >> 16 & 0xffffff), (unsigned)(e.first & 0xffff), e.second); float mb; memcpy(&mb, &s_grassSamp[3], 4); fprintf(f, "  cut %.3f %.3f %.3f %.3f, beyond the edge %lu %lu (1 repeats, 3 clamps), filter %lu, size chosen %+.2f\n", s_grassC3[0], s_grassC3[1], s_grassC3[2], s_grassC3[3], s_grassSamp[0], s_grassSamp[1], s_grassSamp[2], mb); }
static bool GrassHide(IDirect3DDevice9* d, UINT nv, UINT n) {
    if ((!s_grassTell && !g_grassOnly) || !g_mainRt || g_stage != ST_WORLD || !s_curPs || s_curPs->compare(0, 7, "DISTLOD")) return false;
    if (s_grassTell) { IDirect3DBaseTexture9* t = nullptr; d->GetTexture(0, &t); D3DSURFACE_DESC sd = {}; if (t) { if (t->GetType() == D3DRTYPE_TEXTURE) ((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd); t->Release(); } ++s_grassKinds[(uint64_t)nv << 40 | (uint64_t)n << 16 | (sd.Width & 0xffff)]; d->GetPixelShaderConstantF(3, s_grassC3, 1); DWORD au = 0, av = 0, fl = 0, mb = 0; d->GetSamplerState(0, D3DSAMP_ADDRESSU, &au); d->GetSamplerState(0, D3DSAMP_ADDRESSV, &av); d->GetSamplerState(0, D3DSAMP_MINFILTER, &fl); d->GetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, &mb); s_grassSamp[0] = au; s_grassSamp[1] = av; s_grassSamp[2] = fl; s_grassSamp[3] = mb; }
    return g_grassOnly && nv % 1000 != g_grassOnly;
}
static HRESULT WINAPI Hk_DrawP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT s, UINT n) {
    if (g_modDraw) return o_DrawP(d, t, s, n);
    if (g_mainRt && g_stage == ST_WORLD) SceneDraws(d, s_place->kind, s_place->person);
    if (s_list == 2) ListDraw(d, n);
    if (g_cfg.dbgRemote) AuditDraw(d, g_mainRt ? (int)g_stage : 0, s_curPs->c_str(), n);
    FxSwap fx(d);
    WaterDraw(d);
    const GrassPs* const g = GrassShaders(d);
    const HRESULT hr = g ? GrassDraw(d, g, [&] { return o_DrawP(d, t, s, n); }) : o_DrawP(d, t, s, n);
    AfterDraw(d, {false, t, 0, 0, 0, s, n});
    return hr;
}
static HRESULT WINAPI Hk_DrawIP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT bv, UINT mv, UINT nv, UINT s, UINT n) {
    if (g_modDraw) return o_DrawIP(d, t, bv, mv, nv, s, n);
    if (g_mainRt && g_stage == ST_WORLD) SceneDraws(d, s_place->kind, s_place->person);
    if (*g_dbgSkip && g_mainRt && g_stage <= ST_WORLD && strstr(s_curPs->c_str(), g_dbgSkip)) return D3D_OK;
    if (g_cfg.dbgRemote && GrassHide(d, nv, n)) return D3D_OK;
    if (g_gpuSplit && g_gpuProf > 0 && g_mainRt && g_stage <= ST_WORLD) GpuProfDraw(d);
    if (s_list == 2) ListDraw(d, n);
    if (g_cfg.dbgRemote) AuditDraw(d, g_mainRt ? (int)g_stage : 0, s_curPs->c_str(), n);
    FxSwap fx(d);
    WaterDraw(d); GlowDepth gd(d);
    const GrassPs* const g = GrassShaders(d);
    const HRESULT hr = g ? GrassDraw(d, g, [&] { return o_DrawIP(d, t, bv, mv, nv, s, n); }) : o_DrawIP(d, t, bv, mv, nv, s, n);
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
    g_turned = g_usingDxvk && g_cfg.fixFlicker; if ((p = VtableHook(dev, 55, (void*)&Hk_SetClip))) o_SetClip = (SetClip_t)p;
    if ((p = VtableHook(dev, 57, (void*)&Hk_SetRS))) o_SetRS = (SetRS_t)p; if (g_turned) Log("Depth: turned round");
    SamplersReset(); if ((p = VtableHook(dev, 69, (void*)&Hk_SetSamp))) o_SetSamp = (SetSamp_t)p;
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
void ShadersPresent(IDirect3DDevice9* dev) {
    CamLogFrame(); MotionFrame(); ScenePresent(); s_tOver = false; TurnedNow(dev); WaterFrame(); AuditPresent(); SamplersFull(dev, true);
    if (s_list == 2) { if (s_same) fprintf(s_listF, "    x%d %u triangles\n", s_same + 1, s_lineTris); s_same = 0; fclose(s_listF); s_listF = nullptr; s_list = 0; }
    else if (s_list == 1) { s_listF = _wfopen((g_modDir + L"draws.txt").c_str(), L"a"); s_list = s_listF ? 2 : 0; s_lastLine.clear(); s_same = 0; }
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

