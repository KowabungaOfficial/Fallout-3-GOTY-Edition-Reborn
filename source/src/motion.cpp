// Real motion for TAA (postfx.cpp): where each point of a person or a moving object was a frame ago.
// The game has no motion vectors, but nearly all of its shaders place a vertex the same way: bones (people), then one
// matrix to the screen. Every object that is not where it was gets drawn a second time after the game's own draw, into a
// picture of its own, with a shader that works its place out twice: now, and with the bones and the matrix of the frame
// before, which the mod kept. The picture holds the way in pixels, the old depth and the depth now; it is empty where
// nothing moved by itself, and there the camera's motion is right. Objects are told apart by their mesh, several with the
// same mesh by the nearest place a frame ago. The hands and the weapon have a camera of their own, so they are always drawn.
#include "common.h"
#include "scene.h"
#include <xmmintrin.h>
#include <emmintrin.h>
#include <math.h>
#include <algorithm>
#include <string.h>

bool AaMotionTarget(IDirect3DDevice9* dev, IDirect3DSurface9** rt, bool* clear, float* prevVp, float* jitter);
bool VertexShaderCode(const std::string& src, std::vector<uint8_t>& out);
bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out);

struct Obj { uint32_t key; float mvp[16]; float pos[3]; int row; int next; bool used, hands, posOk; };
static std::vector<Obj> s_cur, s_prev;
static std::vector<float> s_curBones, s_prevBones;
static int s_map[4096]; static bool s_mapOk = false;     // key -> the first of s_prev with it (and, by next, the others of that place in the table)
static int s_hint = 0;                                   // things are drawn in much the same order every frame: where the next one was a frame ago
static IDirect3DVertexShader9* s_vs[2] = {};
static IDirect3DPixelShader9* s_ps = nullptr;
static IDirect3DDevice9* s_dev = nullptr;
static bool s_failed = false;
int g_motionStat[4] = {};                                // debug: seen, drawn, not found a frame ago, not moved
static const int kBoneRegs = 54, kBoneFloats = kBoneRegs * 4;

static const char* kVsHead = R"(
float4 M[4] : register(c0);      // to the screen now (with this frame's offset)
float4 Q[4] : register(c4);      // and a frame ago (without)
float4 cJ : register(c8);        // this frame's offset
float4 B[54] : register(c10);
float4 P[54] : register(c64);
struct O { float4 pos : POSITION; float4 cur : TEXCOORD0; float4 prev : TEXCOORD1; };
O Place(float4 v, float4 q) {
    O o;
    o.pos = float4(dot(M[0], v), dot(M[1], v), dot(M[2], v), dot(M[3], v));
    o.cur = float4(o.pos.xy - cJ.xy * o.pos.w, o.pos.zw);
    o.prev = float4(dot(Q[0], q), dot(Q[1], q), dot(Q[2], q), dot(Q[3], q));
    return o;
}
)";
static const char* kVsRigid = R"(
O main(float3 p : POSITION) { return Place(float4(p, 1.0), float4(p, 1.0)); }
)";
static const char* kVsBones = R"(
O main(float3 p : POSITION, float4 bi : BLENDINDICES, float3 bw : BLENDWEIGHT) {
    float4 v = float4(p, 1.0), w = float4(bw, 1.0 - dot(bw, 1.0));
    float4 b = floor(bi.zyxw * 765.01);
    float3 c = 0, q = 0;
    for (int k = 0; k < 4; ++k) {
        c += float3(dot(B[b.x], v), dot(B[b.x + 1], v), dot(B[b.x + 2], v)) * w.x;
        q += float3(dot(P[b.x], v), dot(P[b.x + 1], v), dot(P[b.x + 2], v)) * w.x;
        b = b.yzwx; w = w.yzwx;
    }
    return Place(float4(c, 1.0), float4(q, 1.0));
}
)";
static const char* kPs = R"(
float4 cS : register(c0);        // width / 2, -height / 2, depth scale (the hands are kept in front of everything)
float4 main(float4 c : TEXCOORD0, float4 q : TEXCOORD1) : COLOR {
    float2 m = q.w > 0.001 ? (q.xy / q.w - c.xy / c.w) * cS.xy : 1e4;
    return float4(m, 1.0 - cS.z * q.z / q.w, 1.0 - cS.z * c.z / c.w);
}
)";

void MotionDrop();
void MotionLost() { MotionDrop(); s_cur.clear(); s_prev.clear(); s_mapOk = false; s_hint = 0; s_curBones.clear(); s_prevBones.clear(); }
static bool Ready(IDirect3DDevice9* d) {
    if (s_dev != d) { s_dev = d; s_vs[0] = s_vs[1] = nullptr; s_ps = nullptr; s_failed = false; }
    if (s_failed) return false;
    if (s_ps) return true;
    std::vector<uint8_t> c;
    const bool was = g_modDraw; g_modDraw = true;
    bool ok = PixelShaderCode(kPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_ps));
    for (int k = 0; k < 2 && ok; ++k) ok = VertexShaderCode(std::string(kVsHead) + (k ? kVsBones : kVsRigid), c) && SUCCEEDED(d->CreateVertexShader((const DWORD*)c.data(), &s_vs[k]));
    g_modDraw = was;
    if (!ok) { s_failed = true; Log("Motion for TAA: its shaders failed, so moving things go by the camera's motion"); return false; }
    Log("Motion for TAA: people, moving objects and the weapon have motion of their own");
    return true;
}
// This frame's camera, and the way from its clip space to that of the frame before (a thing that stands still goes that way).
static double s_inv[16], s_invBefore[16]; static __m128 s_way[4][4]; static bool s_camOk = false, s_wayOk = false, s_beforeOk = false;
bool AaLastCamera(double* m);
static bool Inverse(const double* m, double* o) {
    double a[4][8];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 8; ++c) a[r][c] = c < 4 ? m[r * 4 + c] : (c - 4 == r ? 1 : 0);
    for (int c = 0; c < 4; ++c) {
        int v = c; for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[v][c])) v = r;
        if (fabs(a[v][c]) < 1e-12) return false;
        if (v != c) for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[v][k]);
        const double d = a[c][c]; for (int k = 0; k < 8; ++k) a[c][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) { const double f = a[r][c]; for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k]; }
    }
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) o[r * 4 + c] = a[r][c + 4];
    return true;
}
static void Camera() {
    if (s_camOk || !g_cam.ok) return;
    double m[16], pm[16]; for (int i = 0; i < 16; ++i) m[i] = g_cam.vp[i];
    s_camOk = Inverse(m, s_inv); s_wayOk = s_camOk && AaLastCamera(pm);
    if (s_wayOk) for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) { double v = 0; for (int k = 0; k < 4; ++k) v += pm[r * 4 + k] * s_inv[k * 4 + c]; s_way[r][c] = _mm_set1_ps((float)v); }
}
// Did the thing stay where it was? Four points of it, by the camera's way and by its own matrix a frame ago, in pixels.
static inline bool Still(const float* now, const float* before) {
    if (!s_wayOk) return true;
    const __m128 n0 = _mm_loadu_ps(now), n1 = _mm_loadu_ps(now + 4), n2 = _mm_loadu_ps(now + 8), n3 = _mm_loadu_ps(now + 12);
    const __m128 k60 = _mm_setr_ps(60, 60, 60, 0), mag = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    auto pts = [&](__m128 row) { return _mm_add_ps(_mm_mul_ps(row, k60), _mm_shuffle_ps(row, row, _MM_SHUFFLE(3, 3, 3, 3))); };      // the row times (60,0,0) (0,60,0) (0,0,60) (0,0,0)
    auto diff = [&](int r) {
        const __m128 q = _mm_add_ps(_mm_add_ps(_mm_mul_ps(s_way[r][0], n0), _mm_mul_ps(s_way[r][1], n1)), _mm_add_ps(_mm_mul_ps(s_way[r][2], n2), _mm_mul_ps(s_way[r][3], n3)));
        return _mm_and_ps(mag, pts(_mm_sub_ps(q, _mm_loadu_ps(before + r * 4))));
    };
    const __m128 w = _mm_max_ps(_mm_and_ps(mag, pts(_mm_loadu_ps(before + 12))), _mm_set1_ps(5.f));
    const __m128 least = _mm_mul_ps(w, _mm_set1_ps(0.16f));                                                                          // 0.08 pixels
    __m128 bad = _mm_cmpgt_ps(_mm_mul_ps(diff(0), _mm_set1_ps((float)g_bbW)), least);
    bad = _mm_or_ps(bad, _mm_cmpgt_ps(_mm_mul_ps(diff(1), _mm_set1_ps((float)g_bbH)), least));
    bad = _mm_or_ps(bad, _mm_cmpgt_ps(diff(3), _mm_mul_ps(w, _mm_set1_ps(0.004f))));
    return !_mm_movemask_ps(bad);
}
// Where a thing is in the world (the hands: before their own camera), for telling several of the same mesh apart.
static void Where(Obj& o, const std::vector<float>& bones, const double* inv, bool ok) {
    if (o.posOk) return;
    o.posOk = true;
    double at[4] = {o.mvp[3], o.mvp[7], o.mvp[11], o.mvp[15]};
    if (o.row >= 0) { const float* b = &bones[o.row * kBoneFloats]; for (int r = 0; r < 4; ++r) at[r] += (double)o.mvp[r * 4] * b[3] + (double)o.mvp[r * 4 + 1] * b[7] + (double)o.mvp[r * 4 + 2] * b[11]; }
    if (o.hands || !ok) { for (int k = 0; k < 3; ++k) o.pos[k] = (float)at[k]; return; }
    double w[4]; for (int r = 0; r < 4; ++r) w[r] = inv[r * 4] * at[0] + inv[r * 4 + 1] * at[1] + inv[r * 4 + 2] * at[2] + inv[r * 4 + 3] * at[3];
    for (int k = 0; k < 3; ++k) o.pos[k] = (float)(w[k] / (fabs(w[3]) > 1e-9 ? w[3] : 1.0));
}
static void Table() {
    s_mapOk = true; for (int& m : s_map) m = -1;
    for (int i = (int)s_prev.size() - 1; i >= 0; --i) { int& m = s_map[s_prev[i].key & 4095]; s_prev[i].next = m; m = i; }
}
// Each Present: this frame's objects become the ones of the frame before.
void MotionFrame() {
    MotionDrop();
    memcpy(s_invBefore, s_inv, sizeof s_inv); s_beforeOk = s_camOk;
    s_camOk = s_wayOk = s_mapOk = false; s_hint = 0;
    s_prev.swap(s_cur); s_prevBones.swap(s_curBones);
    s_cur.clear(); s_curBones.clear();
}
// What moved this frame, to be drawn once the scene is complete.
struct Wait { MotionCall call; IDirect3DVertexDeclaration9* decl; IDirect3DVertexBuffer9* vb; IDirect3DIndexBuffer9* ib; UINT off, stride; DWORD cull; bool bones, hands; int row, before; float now[16], then[16]; };
static std::vector<Wait> s_wait;
static void Free(Wait& w) { if (w.decl) w.decl->Release(); if (w.vb) w.vb->Release(); if (w.ib) w.ib->Release(); }
// After a draw of the scene. c: the vertex shader's constants as the game set them; call: the draw.
void MotionDraw(IDirect3DDevice9* d, const float (*c)[4], const VsPlace& vp, bool hands, const void* vb, const MotionCall& call) {
    const UINT start = call.start, prims = call.prims;
    if (!vb || !Ready(d) || s_cur.size() > 12000) return;
    Camera();
    const bool bones = vp.bones >= 0;
    uint32_t h = 2166136261u;
    for (uint32_t v : {(uint32_t)(uintptr_t)vb, (uint32_t)start, (uint32_t)prims, (uint32_t)hands}) { h ^= v; h *= 16777619u; h ^= h >> 15; }
    float jx = 0, jy = 0; SceneJitterNow(&jx, &jy);
    s_cur.emplace_back(); Obj& o = s_cur.back();
    o.key = h; o.row = -1; o.next = -1; o.used = o.posOk = false; o.hands = hands;
    memcpy(o.mvp, c[vp.mvp], 64);
    if (jx != 0.f || jy != 0.f) for (int k = 0; k < 4; ++k) { o.mvp[k] -= jx * o.mvp[12 + k]; o.mvp[4 + k] -= jy * o.mvp[12 + k]; }
    if (bones) {
        o.row = (int)(s_curBones.size() / kBoneFloats);
        s_curBones.insert(s_curBones.end(), &c[vp.bones][0], &c[vp.bones][0] + kBoneFloats);
    }
    ++g_motionStat[0];
    auto same = [&](const Obj& q) { return Still(o.mvp, q.mvp) && (!bones || !memcmp(&s_prevBones[q.row * kBoneFloats], &s_curBones[o.row * kBoneFloats], kBoneFloats * 4)); };
    // most things are the next one of the frame before, and have not moved
    if (!hands) for (int k = s_hint, e = std::min((int)s_prev.size(), s_hint + 3); k < e; ++k) {
        Obj& q = s_prev[k];
        if (q.key != h || q.used || (bones && q.row < 0) || !same(q)) continue;
        q.used = true; s_hint = k + 1; ++g_motionStat[3]; return;
    }
    if (!s_mapOk) Table();
    Where(o, s_curBones, s_inv, s_camOk);
    int best = -1; float bd = 350.f * 350.f;                       // at most 5 m away
    for (int i = s_map[h & 4095]; i >= 0; i = s_prev[i].next) {
        Obj& q = s_prev[i];
        if (q.key != h || q.used || (bones && q.row < 0)) continue;
        Where(q, s_prevBones, s_invBefore, s_beforeOk);
        float dx = q.pos[0] - o.pos[0], dy = q.pos[1] - o.pos[1], dz = q.pos[2] - o.pos[2], dd = dx * dx + dy * dy + dz * dz;
        if (dd < bd) { bd = dd; best = i; }
    }
    if (best < 0) { ++g_motionStat[2]; return; }
    Obj& q = s_prev[best];
    q.used = true; s_hint = best + 1;
    if (!hands && same(q)) { ++g_motionStat[3]; return; }

    Wait w = {}; w.call = call; w.bones = bones; w.hands = hands; w.row = o.row; w.before = q.row;
    memcpy(w.now, c[vp.mvp], 64); memcpy(w.then, q.mvp, 64);
    d->GetVertexDeclaration(&w.decl); d->GetStreamSource(0, &w.vb, &w.off, &w.stride); if (call.indexed) d->GetIndices(&w.ib);
    d->GetRenderState(D3DRS_CULLMODE, &w.cull);
    s_wait.push_back(w);
    if (!w.decl || !w.vb || (call.indexed && !w.ib)) { Free(s_wait.back()); s_wait.pop_back(); return; }
    // a vertex buffer that is filled again and again can hold something else by the time this is drawn
    D3DVERTEXBUFFER_DESC vd; if (SUCCEEDED(w.vb->GetDesc(&vd)) && (vd.Usage & D3DUSAGE_DYNAMIC)) SceneMotionNow(d);
}
bool MotionWaits() { return !s_wait.empty(); }
void MotionDrop() { for (Wait& w : s_wait) Free(w); s_wait.clear(); }
// Draws what has collected, all in one go: every change of the render target ends a pass of the graphics card's, and
// thirty objects drawn between the game's own cost it over half a millisecond that way. The caller keeps the states.
void MotionFlush(IDirect3DDevice9* d, IDirect3DSurface9* depth) {
    IDirect3DSurface9* rt = nullptr; bool clear = false; float pvp[16], jit[2];
    D3DSURFACE_DESC dd = {}, md = {};
    if (s_wait.empty() || !AaMotionTarget(d, &rt, &clear, pvp, jit) || FAILED(depth->GetDesc(&dd)) || FAILED(rt->GetDesc(&md)) || dd.Width < md.Width || dd.Height < md.Height) { MotionDrop(); return; }
    d->SetTexture(0, nullptr); d->SetTexture(1, nullptr);
    d->SetRenderTarget(0, rt); d->SetDepthStencilSurface(depth);
    if (clear) d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    d->SetRenderState(D3DRS_ZENABLE, TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL); d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, 0);
    // a hair nearer than the game's own draw: the two shaders' sums can round differently
    const float bias = -2e-7f; DWORD bv; memcpy(&bv, &bias, 4); d->SetRenderState(D3DRS_DEPTHBIAS, bv);
    d->SetPixelShader(s_ps);
    int hand = -1;
    for (Wait& w : s_wait) {
        if (hand != (int)w.hands) {
            hand = w.hands;
            const D3DVIEWPORT9 v = {0, 0, md.Width, md.Height, 0.f, hand ? 0.5f : 1.f}; d->SetViewport(&v);
            const float pk[4] = {md.Width * 0.5f, md.Height * -0.5f, v.MaxZ, 0}; d->SetPixelShaderConstantF(0, pk, 1);
        }
        float k[9][4] = {};
        memcpy(k[0], w.now, 64); memcpy(k[4], w.then, 64); k[8][0] = jit[0]; k[8][1] = jit[1];
        d->SetVertexShaderConstantF(0, k[0], 9);
        if (w.bones) { d->SetVertexShaderConstantF(10, &s_curBones[w.row * kBoneFloats], kBoneRegs); d->SetVertexShaderConstantF(64, &s_prevBones[w.before * kBoneFloats], kBoneRegs); }
        d->SetVertexShader(s_vs[w.bones]); d->SetVertexDeclaration(w.decl); d->SetStreamSource(0, w.vb, w.off, w.stride); d->SetRenderState(D3DRS_CULLMODE, w.cull);
        const MotionCall& m = w.call;
        if (m.indexed) { d->SetIndices(w.ib); d->DrawIndexedPrimitive(m.type, m.base, m.first, m.count, m.start, m.prims); } else d->DrawPrimitive(m.type, m.start, m.prims);
        ++g_motionStat[1];
    }
    MotionDrop();
}
