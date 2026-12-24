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

bool AaMotionTarget(IDirect3DDevice9* dev, IDirect3DSurface9** rt, bool* clear, float* jitter);
bool VertexShaderCode(const std::string& src, std::vector<uint8_t>& out);
bool PixelShaderCode(const std::string& src, std::vector<uint8_t>& out);

struct Obj { uint32_t key; float mvp[16]; float pos[3]; int row; int next; uint8_t kind; bool used, hands, posOk; };
static std::vector<Obj> s_cur, s_prev;
static std::vector<float> s_curBones, s_prevBones;
static int s_map[4096]; static bool s_mapOk = false;     // key -> the first of s_prev with it (and, by next, the others of that place in the table)
static int s_hint = 0;                                   // things are drawn in much the same order every frame: where the next one was a frame ago
static IDirect3DVertexShader9* s_vs[MK_N] = {};
static IDirect3DPixelShader9* s_ps = nullptr;
static IDirect3DDevice9* s_dev = nullptr;
static bool s_failed = false; static uint32_t s_frameNo = 1;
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
    o.pos.z -= max(o.pos.w - o.pos.z, 0.0) * 0.004 + o.pos.w * 6e-7;
#ifdef TURNED
    o.pos.z = o.pos.w - o.pos.z;
#endif
         // a little nearer: the depth test only leaves out what is behind something
    return o;
}
)";
// A tree's trunk and branches: a matrix of the wind for each branch.
static const char* kVsBranch = R"(
O main(float3 p : POSITION, float4 bi : BLENDINDICES) {
    float4 v = float4(p, 1.0); int i = (int)floor(bi.y);
    float4 c = float4(dot(B[i], v), dot(B[i + 1], v), dot(B[i + 2], v), dot(B[i + 3], v)), q = float4(dot(P[i], v), dot(P[i + 1], v), dot(P[i + 2], v), dot(P[i + 3], v));
    return Place(lerp(v, c, bi.x), lerp(v, q, bi.x));
}
)";
// Its leaves: small cards that face the camera, rock and rustle, and go with their branch.
static const char* kVsLeaf = R"(
float4 L[48] : register(c120);
float4 At(float4 p, float4 bi, float4 right, float4 up, float4 rock, float4 rustle, float4 w0, float4 w1, float4 w2, float4 w3) {
    float a = sin(3.14159265 * (bi.z / 48.0 + rustle.y)) * rustle.z * rustle.x, b = sin(3.14159265 * (bi.z / 48.0 + rock.y)) * rock.z * rock.x;
    float3 r1 = float3(cos(a), -sin(a), 0), r2 = float3(sin(a), cos(a), 0), l = bi.w * L[(int)floor(bi.z)].xyz;
    float d0 = cos(b) * l.y - sin(b) * l.z, d1 = sin(b) * l.y + cos(b) * l.z;
    float4 c = float4(dot(r1, right.xyz), dot(r2, right.xyz), right.zw) * d0 + float4(dot(r1, up.xyz), dot(r2, up.xyz), up.zw) * d1 + p;
    return lerp(c, float4(dot(w0, c), dot(w1, c), dot(w2, c), dot(w3, c)), bi.x);
}
O main(float4 p : POSITION, float4 bi : BLENDINDICES) {
    int i = 4 + (int)floor(bi.y);
    return Place(At(p, bi, B[0], B[1], B[2], B[3], B[i], B[i + 1], B[i + 2], B[i + 3]), At(p, bi, P[0], P[1], P[2], P[3], P[i], P[i + 1], P[i + 2], P[i + 3]));
}
)";
// Grass: each blade has its place, its size and the slope it stands on in a list; the wind bends it.
static const char* kVsGrass = R"(
float4 cScale : register(c10);
float4 cWind[2] : register(c11);  // now, a frame ago
float4 cEye[2] : register(c13);
float4 I[236] : register(c20);
O main(float3 p : POSITION, float4 col : COLOR0, float2 id : TEXCOORD1) {
    float4 n = I[(int)floor(id.x)]; float3 l = p * (0.01 * n.w * cScale.xyz + 1.0), c = l, q = l;
#if GRASS == 1
    float3 up = 2.0 * (frac(n.xyz) - 0.5), t = abs(up.x) <= abs(up.y) && abs(up.x) <= abs(up.z) ? float3(0, -up.z, up.y) : float3(-up.z, 0, up.x);
    t = normalize(t); c = q = t * l.y + cross(t, up) * l.x + up * l.z;
#elif GRASS == 2
    float2 e = normalize(cEye[0].xy), f = normalize(cEye[1].xy);
    c = float3(e.x * l.x - e.y * l.y, -e.y * l.x - e.x * l.y, l.z); q = float3(f.x * l.x - f.y * l.y, -f.y * l.x - f.x * l.y, l.z);
#endif
    float a = (n.x + n.y) * 0.0078125, b = col.a * col.a;
    c.xy += cWind[0].xy * (sin(a + cWind[0].w) * cWind[0].z * b); q.xy += cWind[1].xy * (sin(a + cWind[1].w) * cWind[1].z * b);
    return Place(float4(c + n.xyz, 1.0), float4(q + n.xyz, 1.0));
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
sampler2D sZ : register(s0);     // the scene's depth
float4 cS : register(c0);        // width / 2, -height / 2, depth scale (the hands are kept in front of everything), -1 for grass and leaves
float4 cZ : register(c1);        // a pixel of the depth picture
float4 main(float4 c : TEXCOORD0, float4 q : TEXCOORD1, float2 at : VPOS) : COLOR {
    float z = cS.z * c.z / c.w, s = DEPTH(tex2Dlod(sZ, float4((at + 0.5) * cZ.xy, 0, 0)).r);      // only what is to be seen: not behind something, not where a blade's or a leaf's picture has a hole
    clip(max((1.0 - s) * 0.003, 4e-7) - abs(z - s));
    float2 m = q.w > 0.001 ? (q.xy / q.w - c.xy / c.w) * cS.xy : 1e4;
    return float4(m, 1.0 - cS.z * q.z / q.w, (1.0 - cS.z * c.z / c.w) * cS.w);
}
)";

void MotionDrop();
void MotionLost() { MotionDrop(); s_cur.clear(); s_prev.clear(); s_mapOk = false; s_hint = 0; s_curBones.clear(); s_prevBones.clear(); }
static bool Ready(IDirect3DDevice9* d) {
    if (s_dev != d) { s_dev = d; for (auto& v : s_vs) v = nullptr; s_ps = nullptr; s_failed = false; }
    if (s_failed) return false;
    if (s_ps) return true;
    std::vector<uint8_t> c;
    const bool was = g_modDraw; g_modDraw = true;
    bool ok = PixelShaderCode(kPs, c) && SUCCEEDED(d->CreatePixelShader((const DWORD*)c.data(), &s_ps));
    const std::string code[MK_N] = {kVsRigid, kVsBones, kVsBranch, kVsLeaf, std::string("#define GRASS 0\n") + kVsGrass, std::string("#define GRASS 1\n") + kVsGrass, std::string("#define GRASS 2\n") + kVsGrass};
    for (int k = 0; k < MK_N && ok; ++k) ok = VertexShaderCode((g_turned ? "#define TURNED\n" : "") + std::string(kVsHead) + code[k], c) && SUCCEEDED(d->CreateVertexShader((const DWORD*)c.data(), &s_vs[k]));
    g_modDraw = was;
    if (!ok) { s_failed = true; Log("Motion for TAA: its shaders failed, so moving things go by the camera's motion"); return false; }
    Log("Motion for TAA: people, moving objects and the weapon have motion of their own");
    return true;
}
// This frame's camera, and the way from its clip space to that of the frame before (a thing that stands still goes that way).
// The engine works with places seen from the camera: standing things move when the camera does. AaLastCamera gives the
// camera of the frame before as it is for places seen from this frame's.
static double s_inv[16], s_invBefore[16], s_org[3], s_orgBefore[3]; static __m128 s_way[4][4]; static bool s_camOk = false, s_wayOk = false, s_beforeOk = false;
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
    for (int k = 0; k < 3; ++k) s_org[k] = g_cam.org[k];
    s_camOk = Inverse(m, s_inv); s_wayOk = s_camOk && AaLastCamera(pm);
    if (s_wayOk) for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) { double v = 0; for (int k = 0; k < 4; ++k) v += pm[r * 4 + k] * s_inv[k * 4 + c]; s_way[r][c] = _mm_set1_ps((float)v); }
}
int g_stillLog = 0;                                      // debug: so many things that moved or are new go into the log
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
static void Where(Obj& o, const std::vector<float>& bones, const double* inv, const double* org, bool ok) {
    if (o.posOk) return;
    o.posOk = true;
    double at[4] = {o.mvp[3], o.mvp[7], o.mvp[11], o.mvp[15]};
    if (o.kind == MK_BONES) { const float* b = &bones[o.row * kBoneFloats]; for (int r = 0; r < 4; ++r) at[r] += (double)o.mvp[r * 4] * b[3] + (double)o.mvp[r * 4 + 1] * b[7] + (double)o.mvp[r * 4 + 2] * b[11]; }
    if (o.hands || !ok) { for (int k = 0; k < 3; ++k) o.pos[k] = (float)at[k]; return; }
    double w[4]; for (int r = 0; r < 4; ++r) w[r] = inv[r * 4] * at[0] + inv[r * 4 + 1] * at[1] + inv[r * 4 + 2] * at[2] + inv[r * 4 + 3] * at[3];
    for (int k = 0; k < 3; ++k) o.pos[k] = (float)(w[k] / (fabs(w[3]) > 1e-9 ? w[3] : 1.0) + org[k]);
}
static void Table() {
    s_mapOk = true; for (int& m : s_map) m = -1;
    for (int i = (int)s_prev.size() - 1; i >= 0; --i) { int& m = s_map[s_prev[i].key & 4095]; s_prev[i].next = m; m = i; }
}
// Each Present: this frame's objects become the ones of the frame before.
void MotionFrame() {
    MotionDrop();
    memcpy(s_invBefore, s_inv, sizeof s_inv); s_beforeOk = s_camOk; for (int k = 0; k < 3; ++k) s_orgBefore[k] = s_org[k];
    s_camOk = s_wayOk = s_mapOk = false; s_hint = 0;
    s_prev.swap(s_cur); s_prevBones.swap(s_curBones);
    s_cur.clear(); s_curBones.clear(); ++s_frameNo;
}
// What moved this frame, to be drawn once the scene is complete.
struct Wait { MotionCall call; IDirect3DVertexDeclaration9* decl; IDirect3DVertexBuffer9* vb; IDirect3DIndexBuffer9* ib; UINT off, stride; DWORD cull; uint8_t kind; bool hands; int row, before, more, moreN; float now[16], then[16]; };
static std::vector<float> s_more;                          // constants of grass and leaves, until they are drawn
static std::vector<Wait> s_wait;
static void Free(Wait& w) { if (w.decl) w.decl->Release(); if (w.vb) w.vb->Release(); if (w.ib) w.ib->Release(); }
static void Hold(IDirect3DDevice9* d, Wait& w) {
    d->GetVertexDeclaration(&w.decl); d->GetStreamSource(0, &w.vb, &w.off, &w.stride); if (w.call.indexed) d->GetIndices(&w.ib);
    d->GetRenderState(D3DRS_CULLMODE, &w.cull);
    if (!w.decl || !w.vb || (w.call.indexed && !w.ib)) { Free(w); return; }
    s_wait.push_back(w);
}
// Some meshes (heads: their faces move) get their points anew each frame, in a buffer that is another one every time: they
// are told apart by their list of triangles.
static struct { const void* vb; bool dynamic; } s_vbKind[512];
void MotionBufferMade(const void* vb) { s_vbKind[(uintptr_t)vb >> 4 & 511].vb = nullptr; }
static bool Dynamic(IDirect3DDevice9* d, const void* at) {
    auto& e = s_vbKind[(uintptr_t)at >> 4 & 511];
    if (e.vb != at) {
        IDirect3DVertexBuffer9* b = nullptr; UINT o, st; D3DVERTEXBUFFER_DESC vd = {};
        d->GetStreamSource(0, &b, &o, &st); if (b) { b->GetDesc(&vd); b->Release(); }
        e.vb = at; e.dynamic = (vd.Usage & D3DUSAGE_DYNAMIC) != 0;
    }
    return e.dynamic;
}
// The wind of each kind of grass: now and a frame ago.
static struct Blow { const void* vb; uint32_t frame; float now[8], then[8]; } s_blow[64];
static const Blow& Wind(const void* vb, const float (*c)[4]) {
    uint32_t i = (uint32_t)((uintptr_t)vb >> 4) & 63; for (int k = 0; k < 8 && s_blow[i].vb != vb && s_blow[i].frame + 2 > s_frameNo; ++k) i = (i + 1) & 63;
    Blow& b = s_blow[i];
    if (b.vb != vb || b.frame + 1 < s_frameNo) { b.vb = vb; memcpy(b.now, c[4], 16); memcpy(b.now + 4, c[13], 16); b.frame = s_frameNo - 1; }
    if (b.frame != s_frameNo) { memcpy(b.then, b.now, 32); memcpy(b.now, c[4], 16); memcpy(b.now + 4, c[13], 16); b.frame = s_frameNo; }
    return b;
}
// After a draw of the scene. c: the vertex shader's constants as the game set them; call: the draw.
int g_motionOff = 0;                                     // debug: leave out grass (1), leaves and branches (2), people (4), the rest (8)
void MotionDraw(IDirect3DDevice9* d, const float (*c)[4], const VsPlace& vp, bool hands, const void* vb, const MotionCall& call, const char* name) {
    const UINT start = call.start, prims = call.prims;
    if (!vb || !Ready(d) || s_cur.size() > 12000) return;
    Camera();
    const int kind = vp.kind; if (g_motionOff && (g_motionOff & (kind >= MK_GRASS ? 1 : kind == MK_BRANCH || kind == MK_LEAF ? 2 : kind == MK_BONES ? 4 : 8))) return;
     const bool row = kind == MK_BONES || kind == MK_BRANCH || kind == MK_LEAF;
    float jx = 0, jy = 0; SceneJitterNow(&jx, &jy);
    if (kind >= MK_GRASS) {                                    // it stands still but for the wind
        if (!s_wayOk) return;
        const Blow& b = Wind(vb, c);
        Wait w = {}; w.call = call; w.kind = (uint8_t)kind; memcpy(w.now, c[vp.mvp], 64);
        float m[16]; memcpy(m, w.now, 64); for (int k = 0; k < 4; ++k) { m[k] -= jx * m[12 + k]; m[4 + k] -= jy * m[12 + k]; }
        for (int r = 0; r < 4; ++r) { __m128 q = _mm_setzero_ps(); for (int k = 0; k < 4; ++k) q = _mm_add_ps(q, _mm_mul_ps(s_way[r][k], _mm_loadu_ps(m + k * 4))); _mm_storeu_ps(w.then + r * 4, q); }
        w.more = (int)s_more.size(); w.moreN = 246; s_more.resize(s_more.size() + 246 * 4); float* q = &s_more[w.more];
        memcpy(q, c[2], 16); memcpy(q + 4, b.now, 16); memcpy(q + 8, b.then, 16); memcpy(q + 12, b.now + 4, 16); memcpy(q + 16, b.then + 4, 16); memcpy(q + 40, c[20], 236 * 16);
        ++g_motionStat[0]; Hold(d, w); return;
    }
    const bool dyn = Dynamic(d, vb); const void* mesh = vb;
    if (dyn && call.indexed) { IDirect3DIndexBuffer9* ib = nullptr; d->GetIndices(&ib); if (ib) { mesh = ib; ib->Release(); } }
    uint32_t h = 2166136261u;
    for (uint32_t v : {(uint32_t)(uintptr_t)mesh, (uint32_t)start, (uint32_t)prims, (uint32_t)hands | (uint32_t)kind << 1}) { h ^= v; h *= 16777619u; h ^= h >> 15; }
    s_cur.emplace_back(); Obj& o = s_cur.back();
    o.key = h; o.row = -1; o.next = -1; o.used = o.posOk = false; o.hands = hands; o.kind = (uint8_t)kind;
    memcpy(o.mvp, c[vp.mvp], 64);
    if (jx != 0.f || jy != 0.f) for (int k = 0; k < 4; ++k) { o.mvp[k] -= jx * o.mvp[12 + k]; o.mvp[4 + k] -= jy * o.mvp[12 + k]; }
    if (row) {
        o.row = (int)(s_curBones.size() / kBoneFloats);
        s_curBones.resize(s_curBones.size() + kBoneFloats); float* b = &s_curBones[o.row * kBoneFloats];
        if (kind == MK_BONES) memcpy(b, c[vp.bones], kBoneFloats * 4);
        else if (kind == MK_BRANCH) memcpy(b, c[vp.bones], 256);
        else { memcpy(b, c[13], 64); memcpy(b + 16, c[vp.bones], 256); }
    }
    ++g_motionStat[0];
    auto same = [&](const Obj& q) { return Still(o.mvp, q.mvp) && (!row || !memcmp(&s_prevBones[q.row * kBoneFloats], &s_curBones[o.row * kBoneFloats], kBoneFloats * 4)); };
    // most things are the next one of the frame before, and have not moved
    if (!hands) for (int k = s_hint, e = std::min((int)s_prev.size(), s_hint + 3); k < e; ++k) {
        Obj& q = s_prev[k];
        if (q.key != h || q.used || !same(q)) continue;
        q.used = true; s_hint = k + 1; ++g_motionStat[3]; return;
    }
    if (!s_mapOk) Table();
    Where(o, s_curBones, s_inv, s_org, s_camOk);
    int best = -1; float bd = 350.f * 350.f;                       // at most 5 m away
    for (int i = s_map[h & 4095]; i >= 0; i = s_prev[i].next) {
        Obj& q = s_prev[i];
        if (q.key != h || q.used) continue;
        Where(q, s_prevBones, s_invBefore, s_orgBefore, s_beforeOk);
        float dx = q.pos[0] - o.pos[0], dy = q.pos[1] - o.pos[1], dz = q.pos[2] - o.pos[2], dd = dx * dx + dy * dy + dz * dz;
        if (dd < bd) { bd = dd; best = i; }
    }
    if (best < 0) { ++g_motionStat[2]; if (g_stillLog > 0) { --g_stillLog; Log("new: %s, %u triangles, kind %d hands %d dynamic %d", name, prims, kind, hands, dyn); } return; }
    Obj& q = s_prev[best];
    q.used = true; s_hint = best + 1;
    if (!hands && same(q)) { ++g_motionStat[3]; return; }
    if (g_stillLog > 0 && !hands) { --g_stillLog; Log("moved: %s, %u triangles, kind %d dynamic %d w %.1f, from %.2f %.2f %.2f to %.2f %.2f %.2f", name, prims, kind, dyn, o.mvp[15], q.pos[0], q.pos[1], q.pos[2], o.pos[0], o.pos[1], o.pos[2]); }

    Wait w = {}; w.call = call; w.kind = (uint8_t)kind; w.hands = hands; w.row = o.row; w.before = q.row;
    memcpy(w.now, c[vp.mvp], 64); memcpy(w.then, q.mvp, 64);
    if (kind == MK_LEAF) { w.more = (int)s_more.size(); w.moreN = 48; s_more.insert(s_more.end(), &c[34][0], &c[34][0] + 192); }
    Hold(d, w);
}
bool MotionWaits() { return !s_wait.empty(); }
void MotionDrop() { for (Wait& w : s_wait) Free(w); s_wait.clear(); s_more.clear(); }
// Draws what has collected, all in one go: every change of the render target ends a pass of the graphics card's, and
// thirty objects drawn between the game's own cost it over half a millisecond that way. The caller keeps the states.
void MotionFlush(IDirect3DDevice9* d, IDirect3DTexture9* depth, UINT tw, UINT th) {
    IDirect3DSurface9* rt = nullptr; bool clear = false; float jit[2]; D3DSURFACE_DESC md = {};
    if (s_wait.empty() || !AaMotionTarget(d, &rt, &clear, jit) || FAILED(rt->GetDesc(&md))) { MotionDrop(); return; }
    d->SetTexture(0, nullptr); d->SetTexture(1, nullptr);
    // the scene's depth is read and tested at once, which every card can while nothing writes to it: of the many blades of
    // grass behind each other most are left out before they cost anything
    IDirect3DSurface9* ds = nullptr; D3DSURFACE_DESC dd = {}; if (depth) depth->GetSurfaceLevel(0, &ds); if (ds) ds->GetDesc(&dd);
    const bool test = ds && dd.Width >= md.Width && dd.Height >= md.Height && (g_motionOff & 16) == 0;
    d->SetRenderTarget(0, rt); d->SetDepthStencilSurface(nullptr);
    if (clear) d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.f, 0);
    if (test) { d->SetDepthStencilSurface(ds); d->SetRenderState(D3DRS_ZENABLE, TRUE); d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE); d->SetRenderState(D3DRS_ZFUNC, g_turned ? D3DCMP_GREATEREQUAL : D3DCMP_LESSEQUAL); }
    if (ds) ds->Release();
    d->SetTexture(0, depth);
    d->SetPixelShader(s_ps);
    const float zk[4] = {1.f / tw, 1.f / th, 0, 0}; d->SetPixelShaderConstantF(1, zk, 1);
    int hand = -1;
    for (Wait& w : s_wait) {
        const bool soft = w.kind == MK_LEAF || w.kind >= MK_GRASS;
        if (hand != (int)w.hands + 2 * soft) {
            hand = (int)w.hands + 2 * soft;
            const float deep = w.hands ? 0.5f : 1.f; const D3DVIEWPORT9 v = {0, 0, md.Width, md.Height, g_turned ? 1.f - deep : 0.f, g_turned ? 1.f : deep}; d->SetViewport(&v);
            const float pk[4] = {md.Width * 0.5f, md.Height * -0.5f, deep, soft ? -1.f : 1.f}; d->SetPixelShaderConstantF(0, pk, 1);
        }
        float k[9][4] = {};
        memcpy(k[0], w.now, 64); memcpy(k[4], w.then, 64); k[8][0] = jit[0]; k[8][1] = jit[1];
        d->SetVertexShaderConstantF(0, k[0], 9);
        if (w.kind != MK_RIGID && w.kind < MK_GRASS) { const int n = w.kind == MK_BONES ? kBoneRegs : 20; d->SetVertexShaderConstantF(10, &s_curBones[w.row * kBoneFloats], n); d->SetVertexShaderConstantF(64, &s_prevBones[w.before * kBoneFloats], n); }
        if (w.moreN) d->SetVertexShaderConstantF(w.kind >= MK_GRASS ? 10 : 120, &s_more[w.more], w.moreN);
        d->SetVertexShader(s_vs[w.kind]); d->SetVertexDeclaration(w.decl); d->SetStreamSource(0, w.vb, w.off, w.stride); d->SetRenderState(D3DRS_CULLMODE, w.cull);
        const MotionCall& m = w.call;
        if (m.indexed) { d->SetIndices(w.ib); d->DrawIndexedPrimitive(m.type, m.base, m.first, m.count, m.start, m.prims); } else d->DrawPrimitive(m.type, m.start, m.prims);
        ++g_motionStat[1];
    }
    MotionDrop();
}
