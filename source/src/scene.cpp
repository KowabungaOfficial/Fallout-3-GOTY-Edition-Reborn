// The scene's stages in a frame, its depth, and ambient occlusion.
// The engine draws the world into a 16-bit float picture, clears the depth, draws the hands and the weapon with a camera of
// their own, adds its effects, and then the HUD. The mod keeps the world's depth before that clear (TAA needs the depth of
// everything on screen, the ambient occlusion the world's), and puts the ambient occlusion on the world at that point:
// after the world's lights, before bloom and the eye adaptation, never on the HUD or the weapon.
#include "scene.h"
#include <math.h>
#include <string.h>
#include <algorithm>

bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out);
bool VertexShaderCode(const std::string& src, std::vector<uint8_t>& out);
int g_stage = ST_NONE;
bool g_mainRt = false, g_handsNear = false;
static IDirect3DTexture9* s_depth = nullptr;                      // the game's own depth buffer (not ours to keep)
static IDirect3DTexture9* s_msDepth = nullptr;                    // with MSAA: the scene's depth with one sample a pixel
static UINT s_tw = 0, s_th = 0, s_dw = 0, s_dh = 0;                 // its size, and the screen's part of it
static IDirect3DTexture9 *s_world = nullptr, *s_all = nullptr;     // R32F: the world's depth, everything's (the hands at half)
static IDirect3DTexture9 *s_ao[2] = {}, *s_aoZ = nullptr;          // half size: occlusion, distance; distances alone, with three smaller ones
static IDirect3DStateBlock9* s_state = nullptr;
static IDirect3DVertexShader9* s_vs = nullptr;
static IDirect3DPixelShader9 *s_psCopy = nullptr, *s_psMerge = nullptr, *s_psAo[4][2] = {}, *s_psAoZ = nullptr, *s_psBlur = nullptr, *s_psApply = nullptr;
static IDirect3DDevice9* s_dev = nullptr;
static bool s_failed = false, s_worldKept = false, s_worldDone = false;
static float s_jx = 0, s_jy = 0, s_frus[6] = {}, s_fog[4] = {};
static uint32_t s_frame = 0;

void GpuProfLabel(IDirect3DDevice9* d, const char* label);
static const char* kVs = R"(
float4 cHalf : register(c0);
void main(float3 p : POSITION, float2 uv : TEXCOORD0, out float4 pos : POSITION, out float2 tc : TEXCOORD0) { pos = float4(p.xy + cHalf.xy, 0, 1); tc = uv; }
)";
static const char* kCopy = R"(
sampler2D s0 : register(s0);
float4 cU : register(c4);        // the screen's part of the depth buffer
float4 main(float2 uv : TEXCOORD0) : COLOR { return DEPTH(tex2Dlod(s0, float4(uv * cU.xy, 0, 0)).r); }
)";
static const char* kMerge = R"(
sampler2D s0 : register(s0);     // the hands' depth
sampler2D s1 : register(s1);     // the world's
float4 cU : register(c4);
float4 main(float2 uv : TEXCOORD0) : COLOR { float h = DEPTH(tex2Dlod(s0, float4(uv * cU.xy, 0, 0)).r); return h < 1.0 ? h * 0.5 : tex2Dlod(s1, float4(uv, 0, 0)).r; }
)";
// Ambient occlusion after "Practical Realtime Strategies for Accurate Indirect Occlusion" (Jimenez et al. 2016): for a few
// directions around each point, how high its surroundings rise on both sides, weighed by the surface's direction, which is
// worked out from the depth.
// The heights around a point are read from a half-size picture of distances and three smaller ones of it, the further away
// the smaller, as in Intel's XeGTAO: near each other in memory, that costs the graphics card less than half as much.
static const char* kAoZ = R"(
sampler2D s0 : register(s0);     // the scene's depth
float4 cP : register(c0);        // 1/w, 1/h of the depth, w, h of the occlusion picture
float4 cQ : register(c1);
float4 cR : register(c2);
float4 cU : register(c4);
float4 main(float2 uv0 : TEXCOORD0) : COLOR {
    float2 uv = (floor(uv0 * cP.zw) * 2.0 + 0.5) * cP.xy;
    return cQ.z / (cQ.w - DEPTH(tex2Dlod(s0, float4(min(uv * cU.xy, cU.zw), 0, 0)).r) * cR.x);
}
)";
static const char* kAoHead = R"(
sampler2D s1 : register(s1);     // distances, half size and smaller
sampler2D s0 : register(s0);     // the scene's depth
float4 cP : register(c0);        // 1/w, 1/h of the depth, w, h of the occlusion picture
float4 cQ : register(c1);        // half width and height of the view at distance 1, near * far, far
float4 cR : register(c2);        // far - near, radius, noise, pixels a unit covers at distance 1
float4 cS : register(c3);        // most pixels, thickness of things
float4 cU : register(c4);        // the screen's part of the depth buffer, its last pixel
float Z(float2 uv) { return cQ.z / (cQ.w - DEPTH(tex2Dlod(s0, float4(clamp(uv * cU.xy, 0, cU.zw), 0, 0)).r) * cR.x); }
float3 Pos(float2 uv) { float z = Z(uv); return float3((uv * float2(2, -2) + float2(-1, 1)) * cQ.xy * z, z); }
float3 Far(float2 px, float2 o, float lod) {          // the place o half-size pixels away
    float2 q = px + o; float z = tex2Dlod(s1, float4((q + 0.5) / cP.zw, 0, lod)).r;
    return float3(((q * 2.0 + 0.5) * cP.xy * float2(2, -2) + float2(-1, 1)) * cQ.xy * z, z);
}
#ifdef SUN
sampler2D s2 : register(s2);     // the scene; its fourth channel is 0 where people and animals are
float4 cN : register(c7);        // are they marked?
float4 cL : register(c5);        // towards the sun, as the camera sees it; the sun's light against the light from everywhere
float4 cM : register(c6);        // how far a shadow reaches: near by, more for each unit away; steps in the noise; 1 / strength
// What stands between a point and the sun near by: a few steps from the point towards the sun, each compared with the distance
// the picture has there. A shadow leaves the light from everywhere, so it is as dark as the weather makes it.
// People and animals throw them, but get none: the way a surface faces is only known triangle by triangle here, and on a neck or an arm
// that made dark corners which jumped with every step. The game's own shading and shadows do them.
float Sunlit(float2 px, float3 c, float3 n) {
    if (cN.x > 0 && tex2Dlod(s2, float4((px * 2.0 + 0.5) * cP.xy, 0, 0)).a < 0.5) return 1;
    float nl = dot(n, cL.xyz); if (nl < 0.03 || cL.w <= 0) return 1;            // turned away: it has no sunlight to lose
    float len = cM.x + c.z * cM.y, k = frac(52.9829189 * frac(dot(px + 11.0 + cR.z * 2.083, float2(0.06711056, 0.00583715)))), hit = 0;
    float3 o = c + n * (0.25 + c.z * 0.0016), dir = cL.xyz * len;
    [loop] for (int i = 0; i < SUN; ++i) {
        float t = (i + k) / SUN; t = t * (0.35 + 0.65 * t) + 0.004;
        float3 q = o + dir * t; if (q.z < 4.0) break;
        float2 e = q.xy / (q.z * cQ.xy); if (abs(e.x) > 1 || abs(e.y) > 1) break;
        float z = tex2Dlod(s1, float4((floor((e * float2(0.5, -0.5) + 0.5) * cP.zw) + 0.5) / cP.zw, 0, 0)).r, d = q.z - z;
        if (d > 0.12 + q.z * 0.0022 && d < len * 0.35 + 6.0) { hit = saturate(2.2 - 2.2 * t); break; }
    }
    float k0 = cL.w * nl * saturate(nl * 8.0 - 0.24); return pow((1.0 + k0 * (1.0 - hit)) / (1.0 + k0), cM.w);
}
#endif
float Acos(float x) { float a = abs(x); float r = (-0.156583 * a + 1.570796) * sqrt(1.0 - a); return x >= 0 ? r : 3.14159265 - r; }
float4 main(float2 uv0 : TEXCOORD0) : COLOR {
    float2 px = floor(uv0 * cP.zw);
    float2 uv = (px * 2.0 + 0.5) * cP.xy;
    float3 c = Pos(uv);
    if (c.z > cQ.w * 0.98) return float4(1, c.z, 0, 0);
    float3 l = c - Pos(uv - float2(cP.x, 0)), r = Pos(uv + float2(cP.x, 0)) - c;
    float3 t = c - Pos(uv - float2(0, cP.y)), b = Pos(uv + float2(0, cP.y)) - c;
    float3 dx = abs(l.z) < abs(r.z) ? l : r, dy = abs(t.z) < abs(b.z) ? t : b;
    // (a blade of grass is thinner than the way to its neighbours: both lie behind it, or both before it. That says nothing about which
    // way it faces, and a guess would be another one in every frame: it faces the eye)
    if (l.z * r.z < 0 && min(abs(l.z), abs(r.z)) > c.z * cS.z) dx = float3(1, 0, 0);
    if (t.z * b.z < 0 && min(abs(t.z), abs(b.z)) > c.z * cS.z) dy = float3(0, -1, 0);
    float3 n = normalize(cross(dy, dx)); n = dot(n, c) > 0 ? -n : n;
#ifdef SUN
    float sun = Sunlit(px, c, n);
#else
    float sun = 1;
#endif
#if DIRS == 0
    return float4(sun, c.z, 0, 0);
#else
    c *= 0.9985;
    float3 v = -normalize(c);
    float rad = min(cR.y * cR.w / c.z, cS.x);
    float worldRad = rad * c.z / cR.w;
    if (rad < 2.0) return float4(sun, c.z, 0, 0);
    float n1 = frac(52.9829189 * frac(dot(px + cR.z * 5.588238, float2(0.06711056, 0.00583715))));
    float n2 = frac(52.9829189 * frac(dot(px + 37.0 + cR.z * 3.7, float2(0.00583715, 0.06711056))));
    float vis = 0;
    [loop] for (int i = 0; i < DIRS; ++i) {
        float a = (i + n1) * (3.14159265 / DIRS), sa, ca; sincos(a, sa, ca);
        float3 d = float3(ca, sa, 0), od = d - v * dot(d, v), ax = normalize(cross(od, v));
        float3 pn = n - ax * dot(n, ax);
        float pl = length(pn), cn = saturate(dot(pn, v) / max(pl, 1e-4)), na = sign(dot(od, pn)) * Acos(cn), sn = sin(na);
        float lo0 = -sn, lo1 = sn, h0 = lo0, h1 = lo1;       // cos(na + 90 deg), cos(na - 90 deg)
        float2 st = float2(ca, -sa) * (rad * 0.5);
        [loop] for (int j = 0; j < STEPS; ++j) {
            float s = (j + n2) / STEPS; s = s * s + 1.3 / rad;
            float2 o = floor(st * s + 0.5); o = dot(o, o) < 0.5 ? (abs(ca) > abs(sa) ? float2(sign(ca), 0) : float2(0, -sign(sa))) : o;
            float lod = clamp(floor(log2(rad * 0.5 * s) - 3.0), 0.0, 3.0);
            float3 p0 = Far(px, o, lod) - c, p1 = Far(px, -o, lod) - c;
            float l0 = length(p0), l1 = length(p1);
            float w0 = saturate(2.0 - 2.0 * length(float3(p0.xy, p0.z * cS.y)) / worldRad), w1 = saturate(2.0 - 2.0 * length(float3(p1.xy, p1.z * cS.y)) / worldRad);
            h0 = max(h0, lerp(lo0, dot(p0, v) / l0, w0));
            h1 = max(h1, lerp(lo1, dot(p1, v) / l1, w1));
        }
        float a0 = -Acos(clamp(h1, -1, 1)), a1 = Acos(clamp(h0, -1, 1));
        vis += pl * ((cn + 2.0 * a0 * sn - cos(2.0 * a0 - na)) + (cn + 2.0 * a1 * sn - cos(2.0 * a1 - na))) * 0.25;
    }
    vis = saturate(vis / DIRS);
    return float4(lerp(1.0, vis, saturate(rad * 0.25 - 0.5)) * sun, c.z, 0, 0);
#endif
}
)";
float g_aoTune[4] = {1.f, 0.004f, 1.f, 3.f}, g_aoTune2 = 0.004f;      // (debug "aotune": leak, difference in distance that counts, noise turning)
static const char* kBlur = R"(
sampler2D s0 : register(s0);     // occlusion, distance
float4 cP : register(c0);        // a step; how much grass is smoothed, how near things must be for that
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 c = tex2Dlod(s0, float4(uv, 0, 0)).rg;
    float k = 24.0 / c.g;
    float2 g = float2(tex2Dlod(s0, float4(uv + cP.xy, 0, 0)).g - c.g, c.g - tex2Dlod(s0, float4(uv - cP.xy, 0, 0)).g);
    float sl = abs(g.x) < abs(g.y) ? g.x : g.y;               // the surface's own slope
    static const float kG[3] = {0.8869, 0.6188, 0.3396};      // exp(-i * i * 0.12)
    float2 side = 0; float3 aoA, aoB, wA, wB, nA, nB;
    [unroll] for (int i = 0; i < 3; ++i) {
        float2 a = tex2Dlod(s0, float4(uv + cP.xy * (i + 1), 0, 0)).rg, b = tex2Dlod(s0, float4(uv - cP.xy * (i + 1), 0, 0)).rg;
        float2 d = float2(a.g, b.g) - c.g, w = saturate(1.0 - abs(d - sl * float2(i + 1, -i - 1)) * k), n = saturate(2.0 - abs(d) * cP.w / c.g);
        aoA[i] = a.r; aoB[i] = b.r; wA[i] = w.x; wB[i] = w.y; nA[i] = n.x; nB[i] = n.y; side += w * kG[i];
    }
    // A surface goes on to one side at least, also at its edge. In grass it goes on nowhere: every point stands alone at its own
    // distance, and nothing would smooth the few samples it has. There the neighbours count that are about as far away.
    float leak = cP.z * saturate(1.3 - 1.6 * max(side.x, side.y) / (0.8869 + 0.6188 + 0.3396));
    wA = max(wA, nA * leak) * float3(kG[0], kG[1], kG[2]); wB = max(wB, nB * leak) * float3(kG[0], kG[1], kG[2]);
    return float4((c.r + dot(aoA, wA) + dot(aoB, wB)) / (1.0 + dot(wA, 1) + dot(wB, 1)), c.g, 0, 0);
}
)";
static const char* kApply = R"(
sampler2D s0 : register(s0);     // the scene's depth
sampler2D s1 : register(s1);     // occlusion, distance (half size)
float4 cP : register(c0);        // w, h, 1/w, 1/h of the occlusion picture
float4 cQ : register(c1);        // -, -, near * far, far
float4 cR : register(c2);        // far - near, strength, show it alone
float4 cF : register(c3);        // the world's fog: near, range, power
float4 cU : register(c4);
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float z = cQ.z / (cQ.w - DEPTH(tex2Dlod(s0, float4(uv * cU.xy, 0, 0)).r) * cR.x);
    if (z > cQ.w * 0.98) return 1;
    float2 p = uv * cP.xy - 0.25, b = floor(p - 0.5) + 0.5, f = saturate(p - b);
    float sum = 0, ws = 1e-4;
    static const float2 kO[4] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 1)};
    [unroll] for (int i = 0; i < 4; ++i) {
        float2 o = kO[i];
        float2 t = tex2Dlod(s1, float4((b + o) * cP.zw, 0, 0)).rg;
        float2 w2 = lerp(1 - f, f, o);
        float w = (w2.x * w2.y + 0.02) / (cF.w + abs(t.g - z) / z);
        sum += t.r * w; ws += w;
    }
    float ao = saturate(sum / ws);
    clip(0.996 - ao);
    ao = pow(ao, cR.y);
    float fog = cF.y > 1 ? pow(saturate(1.0 - (cF.x - z) / cF.y), max(cF.z, 0.01)) : 0;
    ao = lerp(ao, 1.0, saturate(fog));
    return float4(ao, ao, ao, 1);
}
)";

// Sun rays: light that streams past what stands in front of the sun. The sky around the sun, a quarter of the size, is drawn
// out from the sun in three passes and added to the scene before bloom. Only the sky gives light, so nothing glows by itself.
static const char* kRayMask = R"(
sampler2D s0 : register(s0);     // the scene
sampler2D s1 : register(s1);     // its depth
float4 cU : register(c4);        // the screen's part of the depth buffer
float4 cS : register(c0);        // the sun on the screen, width / height, 1 / reach
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float sky = DEPTH(tex2Dlod(s1, float4(uv * cU.xy, 0, 0)).r) >= 0.9999 ? 1.0 : 0.0;
    float2 d = (uv - cS.xy) * float2(cS.z, 1);
    float f = saturate(1.0 - length(d) * cS.w);
    float3 c = min(tex2Dlod(s0, float4(uv, 0, 0)).rgb, 4.0);
    return float4(c * (sky * f * f), 1);
}
)";
static const char* kRayBlur = R"(
sampler2D s0 : register(s0);
float4 cS : register(c0);        // the sun on the screen, how far a step reaches
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float2 st = (cS.xy - uv) * cS.z; float3 c = 0; float w = 0;
    [unroll] for (int i = 0; i < 8; ++i) { float k = 1.0 - i * 0.07; c += tex2Dlod(s0, float4(uv + st * i, 0, 0)).rgb * k; w += k; }
    return float4(c / w, 1);
}
)";
static const char* kRayAdd = R"(
sampler2D s0 : register(s0);
sampler2D s1 : register(s1);     // the scene's depth
float4 cU : register(c4);
float4 cS : register(c0);        // strength on what stands in front of the sky, on the sky
float4 main(float2 uv : TEXCOORD0) : COLOR {
    float sky = DEPTH(tex2Dlod(s1, float4(uv * cU.xy, 0, 0)).r) >= 0.9999 ? 1.0 : 0.0;
    return float4(tex2Dlod(s0, float4(uv, 0, 0)).rgb * lerp(cS.x, cS.y, sky), 1);
}
)";
static IDirect3DTexture9* s_ray[2] = {}; static IDirect3DPixelShader9 *s_psRay[3] = {};

void SceneDepthMade(IDirect3DTexture9* t, UINT w, UINT h) { s_depth = t; s_tw = w; s_th = h; }
IDirect3DTexture9* SceneDepthTexture() { return s_depth; }
void SceneFog(const float* f) { memcpy(s_fog, f, 16); }
bool SceneJitterNow(float* jx, float* jy) { *jx = s_jx; *jy = s_jy; return s_jx != 0.f || s_jy != 0.f; }
static void PeopleLost(); void ScenePlain(IDirect3DSurface9* s);
void SceneLost() {
    PeopleLost(); ScenePlain(nullptr);
    IDirect3DTexture9** t[] = {&s_world, &s_all, &s_ao[0], &s_ao[1], &s_aoZ, &s_ray[0], &s_ray[1], &s_msDepth};
    for (auto p : t) if (*p) { (*p)->Release(); *p = nullptr; }
    if (s_state) { s_state->Release(); s_state = nullptr; }
    g_stage = ST_NONE; s_worldKept = false; g_mainRt = false;
}

// Full-screen passes, with the game's state put back at the end.
struct Q { float x, y, z, u, v; };
struct Pass2D {
    IDirect3DDevice9* d; IDirect3DSurface9 *rt = nullptr, *ds = nullptr; bool was;
    explicit Pass2D(IDirect3DDevice9* dev) : d(dev), was(g_modDraw) {
        g_modDraw = true;
        s_state->Capture();
        d->GetRenderTarget(0, &rt); d->GetDepthStencilSurface(&ds);
        d->SetDepthStencilSurface(nullptr);
        static const D3DRENDERSTATETYPE off[] = {D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_STENCILENABLE, D3DRS_SCISSORTESTENABLE,
            D3DRS_FOGENABLE, D3DRS_CLIPPLANEENABLE, D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRGBWRITEENABLE};
        for (auto r : off) d->SetRenderState(r, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID); d->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
        d->SetFVF(D3DFVF_XYZ | D3DFVF_TEX1); d->SetVertexShader(s_vs);
        const float u[4] = {(float)s_dw / s_tw, (float)s_dh / s_th, (s_dw - 0.5f) / s_tw, (s_dh - 0.5f) / s_th};
        d->SetPixelShaderConstantF(4, u, 1);
        for (DWORD i = 0; i < 2; ++i) {
            for (auto f : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) d->SetSamplerState(i, f, D3DTEXF_POINT);
            d->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE); d->SetSamplerState(i, D3DSAMP_SRGBTEXTURE, 0); d->SetSamplerState(i, D3DSAMP_MIPMAPLODBIAS, 0);
            d->SetSamplerState(i, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(i, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        }
    }
    void Draw(IDirect3DSurface9* to, IDirect3DPixelShader9* ps, IDirect3DTexture9* a, IDirect3DTexture9* b) {
        d->SetTexture(0, nullptr); d->SetTexture(1, nullptr);
        d->SetRenderTarget(0, to);
        D3DSURFACE_DESC sd; to->GetDesc(&sd);
        const float half[4] = {-1.f / sd.Width, 1.f / sd.Height, 0, 0};
        d->SetVertexShaderConstantF(0, half, 1);
        d->SetPixelShader(ps); d->SetTexture(0, a); d->SetTexture(1, b);
        static const Q q[4] = {{-1, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {-1, -1, 0, 0, 1}, {1, -1, 0, 1, 1}};
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(Q));
    }
    void Draw(IDirect3DTexture9* to, IDirect3DPixelShader9* ps, IDirect3DTexture9* a, IDirect3DTexture9* b) {
        IDirect3DSurface9* s = nullptr; to->GetSurfaceLevel(0, &s); if (s) { Draw(s, ps, a, b); s->Release(); }
    }
    ~Pass2D() {
        d->SetTexture(0, nullptr); d->SetTexture(1, nullptr);
        d->SetRenderTarget(0, rt); d->SetDepthStencilSurface(ds);
        if (rt) rt->Release(); if (ds) ds->Release();
        s_state->Apply();
        g_modDraw = was;
    }
};
static bool PS(IDirect3DDevice9* d, const std::string& src, IDirect3DPixelShader9** out) {
    if (*out) return true;
    std::vector<uint8_t> c;
    return PixelShaderCode(src, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), out));
}
static bool Tex(IDirect3DDevice9* d, UINT w, UINT h, D3DFORMAT f, IDirect3DTexture9** t) {
    if (*t) return true;
    if (FAILED(d->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, t, nullptr))) { *t = nullptr; return false; }
    return true;
}
// With MSAA the scene's depth has several samples a pixel and shaders can not read it. AMD's cards and DXVK make an ordinary
// one of it on request ("RESZ"); without that there is no ambient occlusion next to MSAA.
static int s_resz = 0;      // 0 not asked, 1 yes, -1 no
static bool SceneMsaaDepth(IDirect3DDevice9* d, bool resolve) {
    if (!s_resz) {
        IDirect3D9* o = nullptr; D3DDEVICE_CREATION_PARAMETERS cp = {}; d->GetDirect3D(&o); d->GetCreationParameters(&cp);
        s_resz = o && SUCCEEDED(o->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, (D3DFORMAT)MAKEFOURCC('R', 'E', 'S', 'Z'))) ? 1 : -1;
        if (o) o->Release(); if (s_resz < 0 && g_usingDxvk) s_resz = 1;
        Log("MSAA: the scene's depth %s", s_resz > 0 ? "can be read for the ambient occlusion" : "can not be read with this driver, so no ambient occlusion");
    }
    if (s_resz < 0) return false;
    const bool was = g_modDraw; g_modDraw = true;
    if (!s_msDepth && FAILED(d->CreateTexture(g_bbW, g_bbH, 1, D3DUSAGE_DEPTHSTENCIL, (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z'), D3DPOOL_DEFAULT, &s_msDepth, nullptr))) { s_msDepth = nullptr; s_resz = -1; g_modDraw = was; return false; }
    s_depth = s_msDepth; s_tw = g_bbW; s_th = g_bbH;
    bool ok = true;
    if (resolve) {
        IDirect3DSurface9* ds = nullptr; D3DSURFACE_DESC sd = {}; d->GetDepthStencilSurface(&ds); ok = ds && SUCCEEDED(ds->GetDesc(&sd)) && sd.MultiSampleType != D3DMULTISAMPLE_NONE && (int)sd.Width == g_bbW && (int)sd.Height == g_bbH;
        static int said = 0; if (!ok && said < 3) { ++said; IDirect3DSurface9* rt = nullptr; D3DSURFACE_DESC rd = {}; d->GetRenderTarget(0, &rt); if (rt) { rt->GetDesc(&rd); rt->Release(); }
            Log("MSAA: no depth to read: %ux%u, %d samples, picture %ux%u, %d samples, stage %d", sd.Width, sd.Height, (int)sd.MultiSampleType, rd.Width, rd.Height, (int)rd.MultiSampleType, (int)g_stage); }
        if (ds) ds->Release();
        if (ok && s_state) {
            s_state->Capture();
            const float p[3] = {0, 0, 0};
            d->SetVertexShader(nullptr); d->SetPixelShader(nullptr); d->SetFVF(D3DFVF_XYZ); d->SetTexture(0, s_msDepth);
            d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
            d->DrawPrimitiveUP(D3DPT_POINTLIST, 1, p, sizeof(p));      // the driver takes the texture and the depth in use at a draw
            d->SetRenderState(D3DRS_POINTSIZE, 0x7FA05000); d->SetRenderState(D3DRS_POINTSIZE, 0);
            s_state->Apply();
        }
    }
    g_modDraw = was; return ok;
}
static bool Temporal() { return (g_cfg.aaMode == 7 || g_cfg.aaMode == 8) && !MsaaNow(); }
extern int g_dbgPlain;
static bool AoOn() { return g_cfg.ao || g_cfg.contact; }
static int AoKind() { return !g_cfg.ao ? 3 : g_cfg.ao <= 1 ? 0 : TaaOn() && !(g_dbgPlain & 2) ? 2 : 1; }
static bool Ready(IDirect3DDevice9* d) {
    if (s_dev != d) {
        s_dev = d; s_failed = false; s_state = nullptr; s_msDepth = MsaaNow() ? s_msDepth : nullptr; s_world = s_all = s_ao[0] = s_ao[1] = s_aoZ = nullptr; s_vs = nullptr;
        s_ray[0] = s_ray[1] = nullptr; s_psRay[0] = s_psRay[1] = s_psRay[2] = nullptr;
        memset(s_psAo, 0, sizeof s_psAo); s_psCopy = s_psMerge = s_psAoZ = s_psBlur = s_psApply = nullptr;
    }
    if (s_failed || !s_depth || (int)s_tw < g_bbW || (int)s_th < g_bbH) return false;
    s_dw = (UINT)g_bbW; s_dh = (UINT)g_bbH;
    const bool was = g_modDraw; g_modDraw = true;
    bool ok = true;
    if (!s_vs) { std::vector<uint8_t> c; ok = VertexShaderCode(kVs, c) && SUCCEEDED(d->CreateVertexShader((const DWORD*)c.data(), &s_vs)); }
    ok = ok && PS(d, kCopy, &s_psCopy) && PS(d, kMerge, &s_psMerge);
    if (ok && AoOn()) {
        const int hi = AoKind();                                  // TAA averages sixteen turns of the noise, so fewer samples a frame give the same picture
        ok = PS(d, std::string(g_cfg.contact ? "#define SUN 14\n" : "") + (hi == 3 ? "#define DIRS 0\n#define STEPS 1\n" : hi == 2 ? "#define DIRS 2\n#define STEPS 4\n" : hi ? "#define DIRS 3\n#define STEPS 5\n" : "#define DIRS 2\n#define STEPS 3\n") + kAoHead, &s_psAo[hi][g_cfg.contact != 0]) && PS(d, kAoZ, &s_psAoZ) && PS(d, kBlur, &s_psBlur) && PS(d, kApply, &s_psApply) &&
             Tex(d, (s_dw + 1) / 2, (s_dh + 1) / 2, D3DFMT_G16R16F, &s_ao[0]) && Tex(d, (s_dw + 1) / 2, (s_dh + 1) / 2, D3DFMT_G16R16F, &s_ao[1]);
        if (ok && !s_aoZ && FAILED(d->CreateTexture((s_dw + 1) / 2, (s_dh + 1) / 2, 4, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &s_aoZ, nullptr))) { s_aoZ = nullptr; ok = false; }
    }
    if (ok && g_cfg.sunbeams) ok = PS(d, kRayMask, &s_psRay[0]) && PS(d, kRayBlur, &s_psRay[1]) && PS(d, kRayAdd, &s_psRay[2]) && Tex(d, s_dw / 4, s_dh / 4, D3DFMT_A16B16G16R16F, &s_ray[0]) && Tex(d, s_dw / 4, s_dh / 4, D3DFMT_A16B16G16R16F, &s_ray[1]);
    if (ok && Temporal() && !TaaOn()) ok = Tex(d, s_dw, s_dh, D3DFMT_R32F, &s_world) && Tex(d, s_dw, s_dh, D3DFMT_R32F, &s_all);
    if (ok && !s_state) ok = SUCCEEDED(d->CreateStateBlock(D3DSBT_ALL, &s_state));
    g_modDraw = was;
    if (!ok) { s_failed = true; Log("Scene: its shaders or pictures could not be made; no ambient occlusion and no temporal anti-aliasing"); }
    return ok;
}
int g_aoShow = 0;                                               // debug: 1 the occlusion alone
static bool Sun(float* dir) {                                      // the direction of the sun, outdoors by day (the sky's sun object)
    uint8_t* p = *(uint8_t**)0x107a0d8;                            // TES, its sky, the sky's sun, the sun's place around the camera
    for (int o : {0x68, 0x28, 0x04}) { if (!p) return false; p = *(uint8_t**)(p + o); }
    if (!p) return false;
    const float* w = (const float*)(p + 0x58); float l = 0;
    for (int k = 0; k < 3; ++k) { dir[k] = w[k]; l += w[k] * w[k]; }
    if (!(l > 100.f)) return false;
    l = sqrtf(l); for (int k = 0; k < 3; ++k) dir[k] /= l;
    return true;
}
// For the contact shadows: towards the sun as the camera sees it, and the sun's light against the light from everywhere (the
// sky's two colours, as the weather and the hour make them). Nothing indoors and at night.
extern bool g_dbgOldFixes;
static float s_sunC[2][4]; float g_sunLight[3] = {}; static bool s_sunThen = false;      // contact shadows a frame ago
static bool SunNow() {
    float s[3]; uint8_t* sky = *(uint8_t**)0x107a0d8; if (!sky || !(sky = *(uint8_t**)(sky + 0x68)) || *(int*)(sky + 0xf8) != 3 || !Sun(s) || s[2] < 0.03f) return false;
    const float *a = (const float*)(sky + 0x60), *b = (const float*)(sky + 0x6c); auto lum = [](const float* c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; };
    const float k = std::min(6.f, lum(b) / std::max(0.02f, lum(a))) * std::min(1.f, (s[2] - 0.03f) * 9.f); g_sunLight[0] = lum(a); g_sunLight[1] = lum(b); g_sunLight[2] = k; if (!(k > 0.05f)) return false;
    float c[3]; for (int r = 0; r < 3; ++r) { const int q = r == 2 ? 3 : r; c[r] = g_cam.vp[q * 4] * s[0] + g_cam.vp[q * 4 + 1] * s[1] + g_cam.vp[q * 4 + 2] * s[2]; }
    c[0] *= (s_frus[1] - s_frus[0]) * 0.5f; c[1] *= (s_frus[2] - s_frus[3]) * 0.5f; const float l = sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]); if (!(l > 1e-4f)) return false;
    const float str = 0.9f * (g_cfg.ao ? g_cfg.aoStrength : 1.f / 0.9f);
    const float o[2][4] = {{c[0] / l, c[1] / l, c[2] / l, k}, {g_cfg.contact > 1 ? 110.f : 45.f, g_cfg.contact > 1 ? 0.09f : 0.045f, 0, 1.f / std::max(0.05f, str)}};
    memcpy(s_sunC, o, sizeof o); return true;
}
// Where people and animals are in the picture: the game never writes or reads the scene's fourth channel. It is cleared to 1, and shaders.cpp has them write 0 there.
// (The stencil would do as well, but a Radeon of the 9000 series is slower for the rest of the picture once it was written to: 0.85 ms at 4K.)
static IDirect3DTexture9* s_people = nullptr; static IDirect3DDevice9* s_peopleDev = nullptr;
static void PeopleLost() { if (s_people) s_people->Release(); s_people = nullptr; }
bool ScenePeopleWanted() { return g_cfg.contact && s_sunThen && !g_dbgOldFixes; }
static IDirect3DTexture9* People(IDirect3DDevice9* d, Pass2D& p) {      // released by who asks
    if (s_peopleDev != d) { s_peopleDev = d; s_people = nullptr; }
    if (!ScenePeopleWanted() || !p.rt) return nullptr;
    IDirect3DTexture9* t = nullptr; if (SUCCEEDED(p.rt->GetContainer(IID_IDirect3DTexture9, (void**)&t)) && t) return t;
    D3DSURFACE_DESC sd = {}; p.rt->GetDesc(&sd); IDirect3DSurface9* to = nullptr;      // MSAA: an ordinary picture of it
    if (sd.Width != s_dw || sd.Height != s_dh || !Tex(d, s_dw, s_dh, sd.Format, &s_people) || FAILED(s_people->GetSurfaceLevel(0, &to))) return nullptr;
    const bool ok = SUCCEEDED(d->StretchRect(p.rt, nullptr, to, nullptr, D3DTEXF_NONE)); to->Release(); if (!ok) return nullptr;
    s_people->AddRef(); return s_people;
}
static bool s_aoLate = false; static float s_aoC[5][4];
static void Occlusion(IDirect3DDevice9* d, Pass2D& p, bool late) {
    const float zn = s_frus[4], zf = s_frus[5], w = (float)s_dw, h = (float)s_dh, hw = (float)((s_dw + 1) / 2), hh = (float)((s_dh + 1) / 2);
    if (zf <= zn || zn <= 0) return;
    const float hx = (s_frus[1] - s_frus[0]) * 0.5f, hy = (s_frus[2] - s_frus[3]) * 0.5f;
    float c[4][4] = {{1 / w, 1 / h, hw, hh}, {hx, hy, zn * zf, zf}, {zf - zn, 85.f, Temporal() && g_aoTune[2] > 0.f ? (float)(s_frame % 16) : 0.f, h * 0.5f / hy}, {h * 0.12f, 1.8f, g_aoTune2, 0}};
    d->SetPixelShaderConstantF(0, c[0], 4);
    const bool sun = g_cfg.contact && SunNow(); IDirect3DTexture9* people = sun ? People(d, p) : nullptr; s_sunThen = sun;
    p.Draw(s_aoZ, s_psAoZ, s_depth, nullptr);
    d->SetTexture(0, nullptr);
    IDirect3DSurface9* z[4] = {}; for (int i = 0; i < 4; ++i) s_aoZ->GetSurfaceLevel(i, &z[i]);
    for (int i = 0; i < 3; ++i) if (z[i] && z[i + 1]) d->StretchRect(z[i], nullptr, z[i + 1], nullptr, D3DTEXF_POINT);
    for (auto s : z) if (s) s->Release();
    d->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_POINT); d->SetSamplerState(1, D3DSAMP_MAXMIPLEVEL, 0);
    if (g_cfg.contact) {
        if (!sun) memset(s_sunC, 0, sizeof s_sunC); d->SetPixelShaderConstantF(5, s_sunC[0], 2);
        for (auto f : {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER}) d->SetSamplerState(2, f, D3DTEXF_POINT);
        d->SetSamplerState(2, D3DSAMP_MIPFILTER, D3DTEXF_NONE); d->SetSamplerState(2, D3DSAMP_SRGBTEXTURE, 0); d->SetSamplerState(2, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP); d->SetSamplerState(2, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        const float marked[4] = {people ? 1.f : 0.f, 0, 0, 0}; d->SetPixelShaderConstantF(7, marked, 1); d->SetTexture(2, people);
    }
    p.Draw(s_ao[0], s_psAo[AoKind()][g_cfg.contact != 0], s_depth, s_aoZ);
    if (g_cfg.contact) d->SetTexture(2, nullptr);
    if (people) people->Release();
    d->SetSamplerState(1, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    GpuProfLabel(d, "ambient occlusion: smoothing");
    float b[4] = {1 / hw, 0, g_aoTune[0], g_aoTune[3]}; d->SetPixelShaderConstantF(0, b, 1);
    p.Draw(s_ao[1], s_psBlur, s_ao[0], nullptr);
    b[0] = 0; b[1] = 1 / hh; d->SetPixelShaderConstantF(0, b, 1);
    p.Draw(s_ao[0], s_psBlur, s_ao[1], nullptr);
    float a[4][4] = {{hw, hh, 1 / hw, 1 / hh}, {0, 0, zn * zf, zf}, {zf - zn, g_cfg.ao ? 0.9f * g_cfg.aoStrength : 1.f, 0, 0}, {s_fog[0], s_fog[1], s_fog[2], g_aoTune[1]}};
    // The game's last shader reads the scene anyway: with DXVK the mod's version of it puts the occlusion on (shaders.cpp),
    // which saves a pass over the whole picture.
    if (late) { memcpy(s_aoC, a, sizeof a); const float u[4] = {(float)s_dw / s_tw, (float)s_dh / s_th, TaaOn() ? 1.f : 0.f, 0}; memcpy(s_aoC[4], u, sizeof u); s_aoLate = true; return; }
    GpuProfLabel(d, "ambient occlusion: applying");
    d->SetPixelShaderConstantF(0, a[0], 4);
    if (!g_aoShow) { d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ZERO); }
    d->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
    p.Draw(p.rt, s_psApply, s_depth, s_ao[0]);
}
int g_sunLog = 0;
static void Rays(IDirect3DDevice9* d, Pass2D& p) {
    float s[3] = {}; const bool up = Sun(s);
    if (g_sunLog && !(up && s[2] >= 0.02f)) { g_sunLog = 0; Log("Sun: not up (%d, %.3f %.3f %.3f)", up, s[0], s[1], s[2]); }
    if (!up || s[2] < 0.02f) return;
    float c[4]; for (int r = 0; r < 4; ++r) c[r] = g_cam.vp[r * 4] * s[0] + g_cam.vp[r * 4 + 1] * s[1] + g_cam.vp[r * 4 + 2] * s[2];
    if (g_sunLog) { g_sunLog = 0; Log("Sun: direction %.3f %.3f %.3f, clip %.3f %.3f %.3f", s[0], s[1], s[2], c[0], c[1], c[3]); }
    if (c[3] <= 0.05f) return;
    const float x = c[0] / c[3] * 0.5f + 0.5f, y = 0.5f - c[1] / c[3] * 0.5f, asp = (float)s_dw / s_dh;
    const float off = std::max(std::max(-x, x - 1.f) * asp, std::max(-y, y - 1.f));         // how far outside the screen
    const float amt = 0.38f * std::min(1.f, std::max(0.f, 1.f - off * 2.f)) * std::min(1.f, s[2] * 8.f);
    if (amt <= 0.f) return;
    IDirect3DTexture9* scene = nullptr; IDirect3DBaseTexture9* bt = nullptr;
    if (FAILED(p.rt->GetContainer(IID_IDirect3DBaseTexture9, (void**)&bt)) || !bt) return;
    if (bt->GetType() == D3DRTYPE_TEXTURE) scene = (IDirect3DTexture9*)bt;
    if (scene) {
        const float m[4] = {x, y, asp, 1.f / 0.9f}; d->SetPixelShaderConstantF(0, m, 1);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        p.Draw(s_ray[0], s_psRay[0], scene, s_depth);
        float st = 0.10f;                                          // three passes of eight: 512 steps in all, up to 80% of the way
        for (int i = 0; i < 3; ++i) { const float b[4] = {x, y, st, 0}; d->SetPixelShaderConstantF(0, b, 1); p.Draw(s_ray[(i + 1) & 1], s_psRay[1], s_ray[i & 1], nullptr); st *= 0.36f; }
        const float a[4] = {amt, amt * 0.2f, 0, 0}; d->SetPixelShaderConstantF(0, a, 1);     // little on the sky: it is bright already
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE); d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD); d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE); d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        d->SetRenderState(D3DRS_COLORWRITEENABLE, 7);
        p.Draw(p.rt, s_psRay[2], s_ray[1], s_depth);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); d->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT); d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    }
    bt->Release();
}
bool ShadersLastAo();
bool SceneAoWaits() { return s_aoLate; }
static const D3DSAMPLERSTATETYPE kAoSs[] = {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_SRGBTEXTURE};
static DWORD s_aoSs[2][6]; static IDirect3DBaseTexture9* s_aoTex[2] = {};
void SceneAoBind(IDirect3DDevice9* d) {                        // for the last shader: samplers 8 and 9, constants 40 to 44
    const bool was = g_modDraw; g_modDraw = true; s_aoLate = false;
    static const DWORD to[6] = {D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP, D3DTEXF_POINT, D3DTEXF_POINT, D3DTEXF_NONE, 0};
    for (DWORD i = 0; i < 2; ++i) { d->GetTexture(8 + i, &s_aoTex[i]); for (int k = 0; k < 6; ++k) { d->GetSamplerState(8 + i, kAoSs[k], &s_aoSs[i][k]); d->SetSamplerState(8 + i, kAoSs[k], to[k]); } }
    d->SetTexture(8, s_depth); d->SetTexture(9, s_ao[0]); d->SetPixelShaderConstantF(40, s_aoC[0], 5);
    g_modDraw = was;
}
void SceneAoUnbind(IDirect3DDevice9* d) {
    const bool was = g_modDraw; g_modDraw = true;
    for (DWORD i = 0; i < 2; ++i) { d->SetTexture(8 + i, s_aoTex[i]); if (s_aoTex[i]) s_aoTex[i]->Release(); s_aoTex[i] = nullptr; for (int k = 0; k < 6; ++k) d->SetSamplerState(8 + i, kAoSs[k], s_aoSs[i][k]); }
    g_modDraw = was;
}
// The world is complete: its depth is kept, and the ambient occlusion goes on.
// With MSAA the game makes an ordinary picture of the scene's before its bloom, and goes on with that. In first person the occlusion was on by then (the
// hands come after it), but in third person it went onto the picture nobody looked at any more.
static IDirect3DSurface9* s_plain = nullptr;
void ScenePlain(IDirect3DSurface9* s) { if (s) s->AddRef(); if (s_plain) s_plain->Release(); s_plain = s; }
static void WorldDone(IDirect3DDevice9* d, bool stays, bool bloom = false) {         // stays: the world's depth is still there when the last shader runs
    if (s_worldDone) return;
    s_worldDone = true;
    if (MsaaNow() && ((!AoOn() && !g_cfg.sunbeams) || !SceneMsaaDepth(d, false) || !Ready(d) || !SceneMsaaDepth(d, true))) return;
    if (!Ready(d) || (!Temporal() && !AoOn() && !g_cfg.sunbeams)) return;
    GpuProfLabel(d, "depth copy");
    Pass2D p(d);
    IDirect3DSurface9* const real = p.rt; if (bloom && MsaaNow() && s_plain && !g_dbgOldFixes) p.rt = s_plain;
    if (Temporal() && !TaaOn()) { p.Draw(s_world, s_psCopy, s_depth, nullptr); s_worldKept = true; }
    if (g_cfg.sunbeams && g_mainRt) Rays(d, p);
    GpuProfLabel(d, "ambient occlusion");
    if ((g_cfg.ao || (g_cfg.contact && SunNow())) && g_mainRt) Occlusion(d, p, stays && g_usingDxvk && TaaOn() && !g_aoShow && ShadersLastAo());                 // (with no hands drawn, the scene picture is done with by now)
    p.rt = real;
}
static void SceneMotionNow(IDirect3DDevice9* d) {
    if (!MotionWaits() || !Ready(d)) return;
    GpuProfLabel(d, "motion");
    { Pass2D p(d); MotionFlush(d, s_depth, s_tw, s_th); }
    GpuProfLabel(d, "the game's hands and effects");
}
bool SceneClear(IDirect3DDevice9* d, DWORD flags) {
    if (g_stage != ST_WORLD || !g_mainRt || (flags & D3DCLEAR_TARGET) || !(flags & D3DCLEAR_ZBUFFER)) return false;
    g_handsNear = TaaOn() && flags == D3DCLEAR_ZBUFFER && Ready(d);
    WorldDone(d, g_handsNear);
    GpuProfLabel(d, "the game's hands and effects");
    g_stage = ST_HANDS;
    if (!g_handsNear) SceneMotionNow(d);                      // the world's depth goes now
    return g_handsNear;
}
// The game goes on to its bloom. With no hands drawn (third person, the free camera) the world is complete only now.
void SceneBloom(IDirect3DDevice9* d) { if (g_stage == ST_WORLD && g_mainRt) { WorldDone(d, true, true); GpuProfLabel(d, "the game's hands and effects"); } }
// A camera for the scene picture (the world's, or the hands').
void SceneCamera(IDirect3DDevice9* d, uint8_t* r, const float* pos, const float* fr, float jx, float jy) {
    (void)d;
    s_jx = jx; s_jy = jy;
    if (g_stage == ST_NONE) g_stage = ST_WORLD;
    if (g_stage != ST_WORLD || g_cam.ok) return;
    const float* m = (const float*)(r + 0xa00); const float *v = (const float*)(r + 0x980), *p = (const float*)(r + 0x9c0);
    for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) { g_cam.vp[a * 4 + b] = m[b * 4 + a]; g_cam.view[a * 4 + b] = v[b * 4 + a]; g_cam.proj[a * 4 + b] = p[b * 4 + a]; }
    for (int k = 0; k < 4; ++k) { g_cam.vp[k] -= jx * g_cam.vp[12 + k]; g_cam.vp[4 + k] -= jy * g_cam.vp[12 + k]; }
    // org: what the engine takes off every place in the world (its camera's)
    memcpy(g_cam.pos, pos, 12); for (int k = 0; k < 3; ++k) g_cam.org[k] = ((const float*)0x108f04c)[k]; g_cam.zn = fr[4]; g_cam.zf = fr[5]; g_cam.ok = true;
    memcpy(s_frus, fr, 24);
}
// The game's effects are on, the HUD comes next: the depth of everything for the anti-aliasing.
void SceneFinish(IDirect3DDevice9* d) {
    if (g_stage == ST_NONE || g_stage == ST_DONE) return;
    if (g_stage == ST_WORLD) WorldDone(d, false);                    // no hands were drawn
    SceneMotionNow(d);
    if (TaaOn() && Ready(d) && (g_stage == ST_WORLD || g_handsNear)) AaCaptureDepth(s_depth, s_dw, s_dh, (float)s_dw / s_tw, (float)s_dh / s_th);
    else if (Temporal() && Ready(d) && s_worldKept) {
        GpuProfLabel(d, "depth with the hands");
        Pass2D p(d);
        if (g_stage == ST_HANDS) p.Draw(s_all, s_psMerge, s_depth, s_world);
        AaCaptureDepth(g_stage == ST_HANDS ? s_all : s_world, s_dw, s_dh, 1.f, 1.f);
    }
    g_stage = ST_DONE;
}
volatile int g_worldRun = 0;                                     // frames in a row with the world drawn (debug remote)
void ScenePresent() { ScenePlain(nullptr); g_worldRun = g_cam.ok && !MenuModeNow() ? g_worldRun + 1 : 0; g_stage = ST_NONE; g_cam.ok = g_handsNear = s_aoLate = false; s_worldKept = s_worldDone = false; s_jx = s_jy = 0; ++s_frame; }
