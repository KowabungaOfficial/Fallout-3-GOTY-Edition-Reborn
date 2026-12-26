// Blades of grass and twigs of trees that hold together to their tips. The game cuts them out of a picture where the picture is more
// than (for grass) half solid. They grow thinner and fainter towards their tips, so the tips fell apart into loose dots. While the game reads such a
// picture, the solidity of each point is measured against its surroundings instead: faint blades on empty ground stay whole, and dots
// that hang on nothing are left out. Every size of the picture gets the same.
// And they are drawn anew on a grid four times as fine. A blade is one to three points wide in the game's picture, whose edge knows 16 steps:
// close to the camera each blade was a string of lumps with steps between them. Smoothed only along the way each blade runs, its edges are even
// and it stays as wide as it was. The colors are the game's; what lies around the blades in the picture no longer comes in at their rims.
// Nothing of the game's files is changed: what was made is kept in Fallout3Reborn\\cache, so that it is done once.
#include "common.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>
namespace {
struct Plane { int w, h; std::vector<float> a; };
// What lies beyond an edge of the picture: its other side, if it goes on there without a seam, or else the edge's own points. (The feet of the grass
// stand on the lower edge; they must not show at the upper one, over which some of the models reach.)
bool s_roundX = false, s_roundY = false;
inline int Cx(int x, int w) { return s_roundX ? x & (w - 1) : x < 0 ? 0 : x >= w ? w - 1 : x; }
inline int Cy(int y, int h) { return s_roundY ? y & (h - 1) : y < 0 ? 0 : y >= h ? h - 1 : y; }
void ReadAlpha(const uint8_t* b, bool dxt5, float* o, int pitch) {
    if (!dxt5) { for (int i = 0; i < 16; ++i) o[i / 4 * pitch + i % 4] = (b[i / 2] >> (i & 1) * 4 & 15) / 15.f; return; }
    float p[8] = {b[0] / 255.f, b[1] / 255.f}; if (b[0] > b[1]) for (int i = 1; i < 7; ++i) p[i + 1] = ((7 - i) * p[0] + i * p[1]) / 7; else { for (int i = 1; i < 5; ++i) p[i + 1] = ((5 - i) * p[0] + i * p[1]) / 5; p[6] = 0; p[7] = 1; }
    uint64_t ix = 0; for (int i = 0; i < 6; ++i) ix |= (uint64_t)b[2 + i] << 8 * i; for (int i = 0; i < 16; ++i) o[i / 4 * pitch + i % 4] = p[ix >> 3 * i & 7];
}
void WriteAlpha(uint8_t* b, bool dxt5, const float* in, int pitch) {
    if (!dxt5) { for (int i = 0; i < 16; i += 2) { const int lo = (int)lrintf(in[i / 4 * pitch + i % 4] * 15), hi = (int)lrintf(in[i / 4 * pitch + i % 4 + 1] * 15); b[i / 2] = (uint8_t)(lo | hi << 4); } return; }
    float lo = 1, hi = 0; for (int i = 0; i < 16; ++i) { const float v = in[i / 4 * pitch + i % 4]; lo = std::min(lo, v); hi = std::max(hi, v); }
    int a = (int)lrintf(hi * 255), c = (int)lrintf(lo * 255); if (a == c) { if (a) --c; else ++a; }
    b[0] = (uint8_t)a; b[1] = (uint8_t)c; uint64_t ix = 0;
    for (int i = 0; i < 16; ++i) { const int q = std::min(7, std::max(0, (int)lrintf((a / 255.f - in[i / 4 * pitch + i % 4]) * 7 * 255 / (a - c)))); ix |= (uint64_t)(q == 0 ? 0 : q == 7 ? 1 : q + 1) << 3 * i; }
    for (int i = 0; i < 6; ++i) b[2 + i] = (uint8_t)(ix >> 8 * i);
}
// The mean over about five points each way, with soft ends; the picture goes on where it ends.
void Around(const Plane& s, Plane& o) {
    static const float k[7] = {.03f, .11f, .22f, .28f, .22f, .11f, .03f}; const int w = s.w, h = s.h; std::vector<float> t(s.a.size()), row(w + 6); o = {w, h, std::vector<float>(s.a.size())};
    for (int y = 0; y < h; ++y) {
        const float* in = &s.a[(size_t)y * w]; for (int i = 0; i < 3; ++i) { row[i] = in[Cx(i - 3, w)]; row[w + 3 + i] = in[Cx(w + i, w)]; } memcpy(&row[3], in, w * 4); float* to = &t[(size_t)y * w];
        for (int x = 0; x < w; ++x) { const float* r = &row[x]; to[x] = k[0] * (r[0] + r[6]) + k[1] * (r[1] + r[5]) + k[2] * (r[2] + r[4]) + k[3] * r[3]; }
    }
    for (int y = 0; y < h; ++y) {
        const float* r[7]; for (int i = 0; i < 7; ++i) r[i] = &t[(size_t)Cy(y + i - 3, h) * w]; float* to = &o.a[(size_t)y * w];
        for (int x = 0; x < w; ++x) to[x] = k[0] * (r[0][x] + r[6][x]) + k[1] * (r[1][x] + r[5][x]) + k[2] * (r[2][x] + r[4][x]) + k[3] * r[3][x];
    }
}
// Loose pieces of up to so many points go.
int Loose(Plane& p, int most) {
    std::vector<uint8_t> seen(p.a.size()); std::vector<int> q; int n = 0;
    for (int i = 0; i < (int)p.a.size(); ++i) {
        if (seen[i] || p.a[i] <= .5f) continue;
        q.assign(1, i); seen[i] = 1;
        for (size_t k = 0; k < q.size(); ++k) for (int d = 0; d < 9; ++d) {
            const int x = Cx(q[k] % p.w + d % 3 - 1, p.w), y = Cy(q[k] / p.w + d / 3 - 1, p.h), j = y * p.w + x; if (!seen[j] && p.a[j] > .5f) { seen[j] = 1; q.push_back(j); }
        }
        if ((int)q.size() <= most) { ++n; for (int j : q) p.a[j] = .3f; }
    }
    return n;
}
int s_dots;
// ---- work for all processors
struct Work { std::atomic<LONG> at{0}; LONG n = 0; void (*fn)(void*, int) = nullptr; void* p = nullptr; };
DWORD WINAPI Hand(LPVOID w) { Work& k = *(Work*)w; for (LONG i; (i = k.at.fetch_add(1)) < k.n;) k.fn(k.p, i); return 0; }
template <class F> void Each(int n, F f) {
    Work w; w.n = n; w.p = &f; w.fn = [](void* p, int i) { (*(F*)p)(i); };
    SYSTEM_INFO si; GetSystemInfo(&si); HANDLE h[7]; int k = 0; const int most = std::min(7, std::min((int)si.dwNumberOfProcessors, n) - 1);
    while (k < most && (h[k] = CreateThread(nullptr, 0x40000, &Hand, &w, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr))) ++k;
    Hand(&w); if (k) { WaitForMultipleObjects(k, h, TRUE, INFINITE); for (int i = 0; i < k; ++i) CloseHandle(h[i]); }
}
typedef std::vector<float> Fl;
// The mean around each point; the picture goes on where it ends.
void Blur(const Fl& in, Fl& out, int w, int h, float s) {
    const int r = std::max(1, (int)ceilf(s * 2.5f)); Fl k(2 * r + 1), t(in.size()); float sum = 0; for (int i = -r; i <= r; ++i) sum += k[i + r] = expf(-i * i / (2 * s * s)); for (float& v : k) v /= sum; out.resize(in.size()); std::vector<int> at(w + 2 * r); for (int i = 0; i < w + 2 * r; ++i) at[i] = Cx(i - r, w);
    Each((h + 15) / 16, [&](int q) { for (int y = q * 16; y < std::min(h, q * 16 + 16); ++y) for (int x = 0; x < w; ++x) { float v = 0; for (int i = -r; i <= r; ++i) v += k[i + r] * in[(size_t)y * w + at[x + i + r]]; t[(size_t)y * w + x] = v; } });
    Each((h + 15) / 16, [&](int q) { for (int y = q * 16; y < std::min(h, q * 16 + 16); ++y) { float* o = &out[(size_t)y * w]; memset(o, 0, w * 4); for (int i = -r; i <= r; ++i) { const float* a = &t[(size_t)Cy(y + i, h) * w]; const float g = k[i + r]; for (int x = 0; x < w; ++x) o[x] += g * a[x]; } } });
}
// Between the points of a picture, smoothly (b 1: as smooth as can be, 0: as sharp).
void Cubic(float t, float b, float* k) {
    const float c = (1 - b) * .5f; auto p = [&](float x) { return x < 1 ? ((12 - 9 * b - 6 * c) * x * x * x + (-18 + 12 * b + 6 * c) * x * x + 6 - 2 * b) / 6 : ((-b - 6 * c) * x * x * x + (6 * b + 30 * c) * x * x + (-12 * b - 48 * c) * x + 8 * b + 24 * c) / 6; };
    k[0] = p(1 + t); k[1] = p(t); k[2] = p(1 - t); k[3] = p(2 - t);
}
// One plane of a square piece (n points each way from x0, y0) on a grid s times as fine.
void Up(const Fl& in, int w, int h, int x0, int y0, int n, int s, float b, Fl& o, Fl& t) {
    const int N = n * s; float k[8][4]; int d[8]; for (int i = 0; i < s; ++i) { const float p = (i + .5f) / s - .5f; d[i] = (int)floorf(p); Cubic(p - d[i], b, k[i]); }
    t.resize((size_t)N * (n + 4)); o.resize((size_t)N * N);
    for (int y = 0; y < n + 4; ++y) { const float* a = &in[(size_t)Cy(y0 + y - 2, h) * w]; float* q = &t[(size_t)y * N]; for (int x = 0; x < N; ++x) { const int c = x0 + x / s + d[x % s]; const float* f = k[x % s]; q[x] = f[0] * a[Cx(c - 1, w)] + f[1] * a[Cx(c, w)] + f[2] * a[Cx(c + 1, w)] + f[3] * a[Cx(c + 2, w)]; } }
    for (int y = 0; y < N; ++y) { const float *f = k[y % s], *a = &t[(size_t)(y / s + d[y % s] + 1) * N]; float* q = &o[(size_t)y * N]; for (int x = 0; x < N; ++x) q[x] = f[0] * a[x] + f[1] * a[x + N] + f[2] * a[x + 2 * N] + f[3] * a[x + 3 * N]; }
}
// ---- colors in blocks of 16 points: two of them and two between, the best line through the block
void WriteColor(uint8_t* b, const float (*c)[3]) {
    float m[3] = {}, v[6] = {}, d[3] = {1, 1, 1}; for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) m[k] += c[i][k] / 16;
    for (int i = 0; i < 16; ++i) { const float x = c[i][0] - m[0], y = c[i][1] - m[1], z = c[i][2] - m[2]; v[0] += x * x; v[1] += x * y; v[2] += x * z; v[3] += y * y; v[4] += y * z; v[5] += z * z; }
    for (int i = 0; i < 6; ++i) { const float x = v[0] * d[0] + v[1] * d[1] + v[2] * d[2], y = v[1] * d[0] + v[3] * d[1] + v[4] * d[2], z = v[2] * d[0] + v[4] * d[1] + v[5] * d[2], l = std::max(fabsf(x), std::max(fabsf(y), fabsf(z))); if (l < 1e-12f) break; d[0] = x / l; d[1] = y / l; d[2] = z / l; }
    const float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2]; float lo = 1e9f, hi = -1e9f, t[16]; for (int i = 0; i < 16; ++i) { t[i] = ((c[i][0] - m[0]) * d[0] + (c[i][1] - m[1]) * d[1] + (c[i][2] - m[2]) * d[2]) / dd; lo = std::min(lo, t[i]); hi = std::max(hi, t[i]); }
    const float in = (hi - lo) / 24; lo += in; hi -= in;
    auto put = [&](float at) { int q[3]; static const float n[3] = {31, 63, 31}; for (int k = 0; k < 3; ++k) q[k] = std::min((int)n[k], std::max(0, (int)lrintf((m[k] + d[k] * at) * n[k]))); return (uint32_t)(q[0] << 11 | q[1] << 5 | q[2]); };
    uint32_t p = put(hi), q = put(lo), ix = 0; if (p < q) { std::swap(p, q); std::swap(lo, hi); }
    if (p != q) for (int i = 0; i < 16; ++i) { const int g = std::min(3, std::max(0, (int)lrintf((hi - t[i]) / (hi - lo) * 3))); static const uint32_t n[4] = {0, 2, 3, 1}; ix |= n[g] << 2 * i; }
    b[0] = (uint8_t)p; b[1] = (uint8_t)(p >> 8); b[2] = (uint8_t)q; b[3] = (uint8_t)(q >> 8); memcpy(b + 4, &ix, 4);
}
void ReadColor(const uint8_t* b, float* const* o, int pitch) {
    const int p = b[0] | b[1] << 8, q = b[2] | b[3] << 8; uint32_t ix; memcpy(&ix, b + 4, 4); float c[4][3]; const int s[3] = {11, 5, 0}, n[3] = {31, 63, 31};
    for (int k = 0; k < 3; ++k) { c[0][k] = (float)(p >> s[k] & n[k]) / n[k]; c[1][k] = (float)(q >> s[k] & n[k]) / n[k]; c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
    for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) o[k][i / 4 * pitch + i % 4] = c[ix >> 2 * i & 3][k];
}
// The cut, 0 where a blade ends, as the solidity the game compares: above ref it draws. Even slopes on both sides.
inline float Solid(float f, float ref) { f = std::min(1.f, std::max(0.f, f + .5f)); return f > .5f ? ref + (f - .5f) * 2 * (1 - ref) : f * 2 * ref; }
// The whole picture from the one the game brought (dds, DXT3 or DXT5): a DXT5 with all its sizes.
// ref: how solid a point has to be for the game to draw it. s: how many times finer (4, 2, 1). A smaller size of the picture, for farther away, covers as much as the full one.
bool Whole(const uint8_t* dds, UINT n, bool dxt5, float ref, int s, std::vector<uint8_t>& out) {
    const uint32_t* hd = (const uint32_t*)dds; const int w = hd[4], h = hd[3]; if (w < 8 || h < 8 || 128 + (size_t)w * h > n) return false;
    const int W = w * s, H = h * s; const size_t c = (size_t)w * h; s_dots = 0;
    int levels = 1; for (int x = W, y = H; x > 1 || y > 1; x = std::max(1, x / 2), y = std::max(1, y / 2)) ++levels;
    size_t all = 128; for (int l = 0; l < levels; ++l) all += (size_t)((std::max(1, W >> l) + 3) / 4) * ((std::max(1, H >> l) + 3) / 4) * 16;
    out.assign(all, 0); memcpy(out.data(), dds, 128); { uint32_t* o = (uint32_t*)out.data(); o[2] |= 0x20000; o[3] = H; o[4] = W; o[5] = W * H; o[7] = levels; memcpy(o + 21, "DXT5", 4); o[27] |= 0x400008; }
    Plane a = {w, h, Fl(c)}, m; Fl p[4], q[3]; for (auto& v : p) v.resize(c);
    for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) { const uint8_t* b = dds + 128 + ((size_t)y / 4 * (w / 4) + x / 4) * 16; const size_t i = (size_t)y * w + x; float* o[3] = {&p[0][i], &p[1][i], &p[2][i]}; ReadAlpha(b, dxt5, &a.a[i], w); ReadColor(b + 8, o, w); }
    // Does it go on over its edges? And where nothing is drawn at an edge of the game's picture, nothing may be at that of any size of the new one: models
    // that reach over the edge would draw it all the way on, as a needle or a board over the plant.
    std::vector<uint8_t> edge[4]; for (int k = 0; k < 4; ++k) { edge[k].resize(k < 2 ? w : h); for (int i = 0; i < (int)edge[k].size(); ++i) edge[k][i] = a.a[k == 0 ? (size_t)i : k == 1 ? (size_t)(h - 1) * w + i : k == 2 ? (size_t)i * w : (size_t)i * w + w - 1] > ref; }
    auto round = [&](const std::vector<uint8_t>& p, const std::vector<uint8_t>& q) { int both = 0, any = 0; for (size_t i = 0; i < p.size(); ++i) { both += p[i] & q[i]; any += p[i] | q[i]; } return both >= 4 && both * 2 > any; }; s_roundY = round(edge[0], edge[1]); s_roundX = round(edge[2], edge[3]);
    auto bare = [&](int x, int y, int lw, int lh) {
        if (lw < 16 || lh < 16) return false;
        for (int k = 0; k < 4; ++k) { if (k == 0 ? y : k == 1 ? y != lh - 1 : k == 2 ? x : x != lw - 1) continue; const int i = k < 2 ? x : y, n = k < 2 ? lw : lh, c = k < 2 ? w : h; bool on = false; for (int j = (int)((int64_t)i * c / n), e = std::max(j + 1, (int)((int64_t)(i + 1) * c / n)); j < e; ++j) on |= edge[k][j] != 0; if (!on) return true; }
        return false;
    };
    {   // which way the blades run: from how the picture changes around each point
        Fl t, x2(c), y2(c), xy(c); Blur(a.a, t, w, h, .8f);
        for (int y = 0; y < h; ++y) { const float *u = &t[(size_t)Cy(y - 1, h) * w], *v = &t[(size_t)y * w], *d = &t[(size_t)Cy(y + 1, h) * w]; for (int x = 0; x < w; ++x) { const int l = Cx(x - 1, w), r = Cx(x + 1, w); const float gx = (u[r] + 2 * v[r] + d[r] - u[l] - 2 * v[l] - d[l]) / 8, gy = (d[l] + 2 * d[x] + d[r] - u[l] - 2 * u[x] - u[r]) / 8; const size_t i = (size_t)y * w + x; x2[i] = gx * gx; y2[i] = gy * gy; xy[i] = gx * gy; } }
        Blur(x2, q[0], w, h, 1.4f); Blur(y2, q[1], w, h, 1.4f); Blur(xy, q[2], w, h, 1.4f);
    }
    {   // colors count as much as there is blade; between the blades those of the nearest go on
        Fl t, u; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {      // only the core of a blade tells its color: the game's picture is a third brighter at their rims, where a light ground was painted around them
            const size_t i = (size_t)y * w + x; const float me = a.a[i]; float most = .02f; if (me > .05f) for (int d = 0; d < 9; ++d) most = std::max(most, a.a[(size_t)Cy(y + d / 3 - 1, h) * w + Cx(x + d % 3 - 1, w)]);
            const float v = me > .05f ? std::min(1.f, std::max(0.f, (me / most - .55f) / .4f)) : 0; p[3][i] = v * v * std::min(1.f, me * 2) + 1e-4f;
        }
        for (int k = 0; k < 3; ++k) for (size_t i = 0; i < c; ++i) p[k][i] *= p[3][i];
        for (auto& v : p) { Blur(v, t, w, h, 1.3f); Blur(t, u, w, h, 4.f); for (size_t i = 0; i < c; ++i) v[i] += t[i] * .03f + u[i] * .003f; }
    }
    // the cut, measured against its surroundings
    Around(a, m); for (size_t i = 0; i < c; ++i) { const float t = std::min(ref, std::max(ref * .3f, m.a[i] * 1.6f)); a.a[i] = (a.a[i] <= 0 ? -.75f : (a.a[i] - t) * .75f / std::max(t, 1 - t)) + .5f; }
    { size_t k = 0; for (float v : a.a) k += v > .5f; s_dots = Loose(a, std::max(w, h) < 1024 ? 4 : 14); for (float& v : a.a) v -= .5f; }
    // The full size, in pieces of 32 points; half of it is kept for the smaller ones (how much of each point is blade, and its color).
    const int P = 32, M = 8, W1 = W / 2, H1 = H / 2; std::vector<uint8_t> half[4]; for (auto& v : half) v.resize((size_t)W1 * H1); std::atomic<LONG> solid{0};
    Each((w + P - 1) / P * ((h + P - 1) / P), [&](int id) {
        const int bx = id % ((w + P - 1) / P) * P, by = id / ((w + P - 1) / P) * P, pw = std::min(P, w - bx), ph = std::min(P, h - by), g = P + 2 * M, N = g * s; static thread_local Fl f, u[4], v[3], t; LONG count = 0;
        Up(a.a, w, h, bx - M, by - M, g, s, .5f, f, t); for (int k = 0; k < 4; ++k) Up(p[k], w, h, bx - M, by - M, g, s, .4f, u[k], t); for (int k = 0; k < 3; ++k) Up(q[k], w, h, bx - M, by - M, g, s, 1.f, v[k], t);
        for (int i = 0; i < N * N; ++i) { const float x = v[0][i], y = v[1][i], z = v[2][i], d = x - y, r = sqrtf(d * d + 4 * z * z), an = .5f * atan2f(2 * z, d) + 1.5707963f; v[0][i] = cosf(an); v[1][i] = sinf(an); v[2][i] = std::min(1.f, std::max(0.f, (r / (x + y + 1e-5f) - .15f) * 2.f)); }
        auto at = [&](const Fl& z, float x, float y) { const int xi = (int)x, yi = (int)y; const float fx = x - xi, fy = y - yi, *r = &z[(size_t)yi * N + xi]; return (r[0] * (1 - fx) + r[1] * fx) * (1 - fy) + (r[N] * (1 - fx) + r[N + 1] * fx) * fy; };
        const float step = s * .5f; const int reach = 9; float along[10], tint[10]; for (int k = 0; k <= reach; ++k) { const float l = k * .5f; along[k] = expf(-l * l / 8.f); tint[k] = expf(-l * l / 1.6f); }
        const int pW = pw * s, pH = ph * s; static thread_local Fl r[4]; for (auto& z : r) z.resize((size_t)pW * pH);
        for (int y = 0; y < pH; ++y) for (int x = 0; x < pW; ++x) {
            const int X = x + M * s, Y = y + M * s, i = Y * N + X; float F = f[i], C[4] = {u[0][i], u[1][i], u[2][i], u[3][i]};
            if (F > -.74f && v[2][i] > .01f) {                      // the mean along the blade, both ways, as long as it goes straight on
                float ws = 1, wc = 1;
                for (int side = -1; side <= 1; side += 2) {
                    float px = (float)X, py = (float)Y, vx = v[0][i] * side, vy = v[1][i] * side, keep = v[2][i];
                    for (int k = 1; k <= reach; ++k) {
                        px += vx * step; py += vy * step; if (px < 0 || py < 0 || px >= N - 1 || py >= N - 1) break;
                        const int j = (int)(py + .5f) * N + (int)(px + .5f); float nx = v[0][j], ny = v[1][j], dt = nx * vx + ny * vy; if (dt < 0) nx = -nx, ny = -ny, dt = -dt;
                        keep *= dt * std::min(1.f, v[2][j] * 1.25f); if (keep < .03f) break; vx = nx; vy = ny; const float e = keep * along[k], l = keep * tint[k]; F += e * at(f, px, py); ws += e;
                        if (l > .02f) { for (int o = 0; o < 4; ++o) C[o] += l * at(u[o], px, py); wc += l; }
                    }
                }
                F /= ws; for (float& z : C) z /= wc;
            }
            if (C[3] < .12f && F > -.6f) {                          // hardly any blade here: the colors around it, each with its share (none of them below nothing)
                const float sx = (x + .5f) / s - .5f, sy = (y + .5f) / s - .5f; const int xi = (int)floorf(sx), yi = (int)floorf(sy); float kx[4], ky[4], D[4] = {}; Cubic(sx - xi, 1, kx); Cubic(sy - yi, 1, ky);
                for (int j = 0; j < 4; ++j) for (int k = 0; k < 4; ++k) { const size_t q = (size_t)Cy(by + yi + j - 1, h) * w + Cx(bx + xi + k - 1, w); const float g = kx[k] * ky[j]; for (int o = 0; o < 4; ++o) D[o] += g * p[o][q]; }
                const float g = std::min(1.f, std::max(0.f, (C[3] - .04f) / .08f)) * std::max(C[3], 1e-3f) ; for (int k = 0; k < 3; ++k) C[k] = C[k] / std::max(C[3], 1e-3f) * g + D[k] / D[3] * (std::max(C[3], 1e-3f) - g); C[3] = std::max(C[3], 1e-3f);
            }
            const size_t o = (size_t)y * pW + x; const float e = 1 / std::max(C[3], 1e-3f); r[3][o] = F += .03f; count += F > 0; for (int k = 0; k < 3; ++k) r[k][o] = std::min(1.f, std::max(0.f, C[k] * e));
        }
        solid.fetch_add(count);
        for (int y = 0; y < pH; y += 4) for (int x = 0; x < pW; x += 4) {
            uint8_t* b = out.data() + 128 + ((size_t)(by * s + y) / 4 * (W / 4) + (bx * s + x) / 4) * 16; float al[16], co[16][3];
            for (int i = 0; i < 16; ++i) { const size_t o = (size_t)(y + i / 4) * pW + x + i % 4; al[i] = bare(bx * s + x + i % 4, by * s + y + i / 4, W, H) ? 0 : Solid(r[3][o], ref); for (int k = 0; k < 3; ++k) co[i][k] = r[k][o]; }
            WriteAlpha(b, true, al, 4); WriteColor(b + 8, co);
        }
        for (int y = 0; y < pH; y += 2) for (int x = 0; x < pW; x += 2) {
            float C[4] = {}; for (int i = 0; i < 4; ++i) { const size_t o = (size_t)(y + i / 2) * pW + x + i % 2; const float z = std::min(1.f, std::max(0.f, r[3][o] * 3 + .5f)); C[3] += z; for (int k = 0; k < 3; ++k) C[k] += r[k][o] * (z + .01f); }
            const size_t o = (size_t)(by * s + y) / 2 * W1 + (bx * s + x) / 2; for (int k = 0; k < 3; ++k) half[k][o] = (uint8_t)lrintf(C[k] / (C[3] + .04f) * 255); half[3][o] = (uint8_t)lrintf(C[3] * 63.75f);
        }
    });
    if (s > 1) {   // Specks that hang on nothing, seen on the finer grid: out of the full size, too.
        std::vector<uint8_t> seen((size_t)W1 * H1); std::vector<int> q; const int most = std::max(w, h) < 1024 ? 24 : 80, up = s == 4 ? 1 : 4;
        for (int i = 0; i < W1 * H1; ++i) {
            if (seen[i] || half[3][i] < 96) continue;
            q.assign(1, i); seen[i] = 1;
            for (size_t k = 0; k < q.size(); ++k) for (int d = 0; d < 9; ++d) { const int x = Cx(q[k] % W1 + d % 3 - 1, W1), y = Cy(q[k] / W1 + d / 3 - 1, H1), j = y * W1 + x; if (!seen[j] && half[3][j] >= 96) { seen[j] = 1; q.push_back(j); } }
            if ((int)q.size() * up > most) continue;
            ++s_dots; LONG gone = 0;
            for (int j : q) for (int d = 0; d < 9; ++d) {
                const int x = Cx(j % W1 + d % 3 - 1, W1), y = Cy(j / W1 + d / 3 - 1, H1); const size_t o = (size_t)y * W1 + x; gone += half[3][o] / 64; half[3][o] = 0;
                uint8_t* k = out.data() + 128 + ((size_t)y / 2 * (W / 4) + x / 2) * 16; float al[16]; ReadAlpha(k, true, al, 4); for (int e = 0; e < 4; ++e) al[(y % 2 * 2 + e / 2) * 4 + x % 2 * 2 + e % 2] = 0; WriteAlpha(k, true, al, 4);
            }
            solid.fetch_sub(gone);
        }
    }
    const float cover = (float)solid.load() / ((float)W * H);
    // The smaller sizes, each from the one before it.
    size_t off = 128 + (size_t)W * H; int lw = W1, lh = H1; Fl z[4];
    // (Below the game's own full size the edge is steeper under the cut: some models draw from a third on, others from a half, and those from a third grew
    // ever fatter with the distance.)
    for (int l = 1; l < levels; ++l) {
        const size_t k = (size_t)lw * lh; const int whole = s == 4 ? 2 : s == 2 ? 1 : 0; const bool fine = l < whole; Plane A = {lw, lh, Fl()}, B; float by = 0;
        if (fine) {                                                  // still finer than the game's: only as much of it as in the full size
            size_t hist[256] = {}; for (uint8_t v : half[3]) ++hist[v]; size_t have = 0; int t = 255; while (t > 1 && have + hist[t] < cover * k) have += hist[t--]; by = std::min(.65f, std::max(.35f, t / 255.f));
        } else if (lw >= 4 && lh >= 4) {
            if (z[0].empty()) { for (int i = 0; i < 4; ++i) { z[i].resize(k); for (size_t j = 0; j < k; ++j) z[i][j] = half[i][j] / 255.f; std::vector<uint8_t>().swap(half[i]); } }
            A.a = z[3]; Around(A, B); size_t now = 0;
            for (size_t i = 0; i < k; ++i) { const float t = std::min(.5f, std::max(.15f, B.a[i] * 1.6f)); A.a[i] = A.a[i] <= .01f ? -1 : (A.a[i] - t) * .75f / std::max(t, 1 - t); now += A.a[i] > 0; }
            const float want = std::min(cover * 1.1f, std::max(cover, (float)now / k)); Fl o = A.a; const size_t e = std::min(k - 1, (size_t)(k * want)); std::nth_element(o.begin(), o.begin() + e, o.end(), [](float x, float y) { return x > y; }); const float b = std::min(.25f, std::max(-.25f, o[e])); for (float& v : A.a) v -= b - .5f;
            s_dots += Loose(A, 4 >> std::min(l - (s == 4 ? 2 : s == 2 ? 1 : 0), 2)); for (float& v : A.a) v -= .5f;
        }
        const int bw = std::max(1, (lw + 3) / 4), bh = std::max(1, (lh + 3) / 4);
        auto block = [&](int y) { for (int x = 0; x < bw; ++x) {
            float al[16], co[16][3]; for (int i = 0; i < 16; ++i) { const size_t o = (size_t)std::min(lh - 1, y * 4 + i / 4) * lw + std::min(lw - 1, x * 4 + i % 4); if (fine) { const float v = half[3][o] / 255.f; al[i] = v < by ? ref * v / by : Solid((v - by) * .8f, ref); for (int e = 0; e < 3; ++e) co[i][e] = half[e][o] / 255.f; } else { al[i] = Solid(A.a.empty() ? z[3][o] - .5f : A.a[o], ref); if (l > whole && al[i] < ref) { const float v = al[i] / ref; al[i] = ref * v * v * sqrtf(v); } for (int e = 0; e < 3; ++e) co[i][e] = z[e][o]; } if (bare(x * 4 + i % 4, y * 4 + i / 4, lw, lh)) al[i] = 0; }
            uint8_t* b = out.data() + off + ((size_t)y * bw + x) * 16; WriteAlpha(b, true, al, 4); WriteColor(b + 8, co); } };
        if (bh > 16) Each(bh, block); else for (int y = 0; y < bh; ++y) block(y);
        off += (size_t)bw * bh * 16;
        // half as wide, half as high
        const int nw = std::max(1, lw / 2), nh = std::max(1, lh / 2), ix = lw > 1, iy = lh > 1;
        auto mix = [&](auto get, auto put) { for (int y = 0; y < nh; ++y) for (int x = 0; x < nw; ++x) { float C[4] = {}; for (int i = 0; i < 4; ++i) { const size_t o = (size_t)(y * (1 + iy) + (i / 2) * iy) * lw + x * (1 + ix) + (i % 2) * ix; const float v = get(3, o); C[3] += v; for (int e = 0; e < 3; ++e) C[e] += get(e, o) * (v + .01f); } const size_t o = (size_t)y * nw + x; for (int e = 0; e < 3; ++e) put(e, o, C[e] / (C[3] + .04f)); put(3, o, C[3] * .25f); } };
        if (fine) { mix([&](int e, size_t o) { return half[e][o] / 255.f; }, [&](int e, size_t o, float v) { half[e][o] = (uint8_t)lrintf(v * 255); }); for (auto& v : half) v.resize((size_t)nw * nh); }
        else { if (z[0].empty()) for (int i = 0; i < 4; ++i) { z[i].resize(k); for (size_t j = 0; j < k; ++j) z[i][j] = half[i][j] / 255.f; } mix([&](int e, size_t o) { return z[e][o]; }, [&](int e, size_t o, float v) { z[e][o] = v; }); for (auto& v : z) v.resize((size_t)nw * nh); }
        lw = nw; lh = nh;
    }
    return true;
}
typedef HRESULT (WINAPI* FromMem_t)(void*, LPCVOID, UINT, void**); FromMem_t o_From = nullptr;
thread_local const char* s_path = nullptr;
uint32_t (__thiscall* o_Load)(void*, const char*, void*, uint32_t, void*);
uint32_t __fastcall Hk_Load(void* self, void*, const char* path, void* data, uint32_t a, void* file) {
    const char* was = s_path; s_path = path; const uint32_t r = o_Load(self, path, data, a, file); s_path = was; return r;
}
bool Has(const char* s, const char* part) { const size_t n = strlen(part); for (; *s; ++s) if (!_strnicmp(s, part, n)) return true; return false; }
// The pictures the game cuts plants out of, and how solid a point must be there (from the models that use them; all grass: a half).
float Plant(const char* path) {
    static const struct { const char* part; float ref; } k[] = {{"\\landscape\\grass\\", .5f}, {"\\trees\\leaves\\", 84 / 255.f}, {"\\treeevergreendetail01.dds", 128 / 255.f}, {"\\treehardwooddetail01.dds", 92 / 255.f},
        {"\\wastelandhedgerow01.dds", 110 / 255.f}, {"\\treedeadlod.dds", 128 / 255.f}};
    if (Has(path, "_n.dds")) return 0; for (auto& e : k) if (Has(path, e.part)) return e.ref; return 0;
}
HRESULT WINAPI Hk_From(void* dev, LPCVOID d, UINT n, void** t) {
    float ref; if (!d || n < 1000 || !s_path || !g_cfg.fixGrass || !(ref = Plant(s_path))) return o_From(dev, d, n, t);
    const uint8_t* b = (const uint8_t*)d; const bool five = !memcmp(b + 84, "DXT5", 4);
    if (memcmp(b, "DDS ", 4) || (!five && memcmp(b + 84, "DXT3", 4)) || (b[113] & 2)) return o_From(dev, d, n, t);        // (no cube maps)
    const uint32_t w = *(const uint32_t*)(b + 16), h = *(const uint32_t*)(b + 12); if (!w || !h || w > 8192 || h > 8192 || (w & (w - 1)) || (h & (h - 1))) return o_From(dev, d, n, t);      // (another mod's picture of an odd size)
    // Done once for each picture and kept in Fallout3Reborn\cache: the game reads them again in every other place.
    static std::mutex mx; static std::map<uint32_t, bool> failed; uint32_t key = 2166136261u ^ n; const UINT step = std::max(1u, n / 4096); for (UINT i = 0; i < n; i += step) key = (key ^ b[i]) * 16777619u;
    key = (key ^ (uint32_t)lrintf(ref * 255)) * 16777619u;
    std::lock_guard<std::mutex> l(mx); if (failed.count(key)) return o_From(dev, d, n, t);
    wchar_t name[40]; swprintf(name, 40, L"cache\\grass7-%08x.dds", key); const std::wstring file = g_modDir + name;
    std::vector<uint8_t> o;
    try {
        const int big = std::max(w, h), s = Has(s_path, "\\grass\\") && big <= 1024 ? 4 : big <= 2048 ? 2 : 1;          // (you walk through grass; the address space has 4 GB)
        if (HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); f != INVALID_HANDLE_VALUE) {
            const DWORD z = GetFileSize(f, nullptr); DWORD got = 0; if (z > 128 && z < (64u << 20)) { o.resize(z); if (!ReadFile(f, o.data(), z, &got, nullptr) || got != z) o.clear(); } CloseHandle(f);
            size_t want = 128; for (int l = 0, W = w * s, H = h * s;; ++l) { want += (size_t)((std::max(1, W >> l) + 3) / 4) * ((std::max(1, H >> l) + 3) / 4) * 16; if ((W >> l) <= 1 && (H >> l) <= 1) break; }
            if (o.size() != want || memcmp(o.data(), "DDS ", 4) || *(uint32_t*)&o[16] != w * s || *(uint32_t*)&o[12] != h * s) o.clear();
        }
        if (o.empty()) {
            const DWORD t0 = GetTickCount(); if (!Whole(b, n, five, ref, s, o)) { failed[key] = true; return o_From(dev, d, n, t); }
            Log("%s: drawn anew, %u x %u to %u x %u, %d dots left out (%lu ms)", s_path, w, h, w * s, h * s, s_dots, GetTickCount() - t0);
            const std::wstring part = file + L".part"; CreateDirectoryW((g_modDir + L"cache").c_str(), nullptr);        // (whole or not at all: the game may end at any moment)
            if (HANDLE f = CreateFileW(part.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); f != INVALID_HANDLE_VALUE) { DWORD put = 0; const bool ok = WriteFile(f, o.data(), (DWORD)o.size(), &put, nullptr) && put == o.size(); CloseHandle(f); if (!ok || !MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(part.c_str()); }
        }
        const HRESULT hr = o_From(dev, o.data(), (UINT)o.size(), t); if (SUCCEEDED(hr)) return hr;
        Log("%s: the finer picture is refused (0x%08lX)", s_path, hr);
    } catch (...) { Log("%s: no memory for the finer picture", s_path); }
    failed[key] = true; return o_From(dev, d, n, t);
}
}
const char* TexturePath() { return s_path; }
void GrassArtInstall() {
    // what another version of the mod kept is of no use any more
    WIN32_FIND_DATAW fd; if (HANDLE f = FindFirstFileW((g_modDir + L"cache\\grass*.dds*").c_str(), &fd); f != INVALID_HANDLE_VALUE) { do if (_wcsnicmp(fd.cFileName, L"grass7-", 7) || wcsstr(fd.cFileName, L".part")) DeleteFileW((g_modDir + L"cache\\" + fd.cFileName).c_str()); while (FindNextFileW(f, &fd)); FindClose(f); }
    GameCodeHook((void*)0x87bb80, (void*)&Hk_Load, (void**)&o_Load, "textures");
    IatHook(GetModuleHandleW(nullptr), "d3dx9_38.dll", "D3DXCreateTextureFromFileInMemory", (void*)&Hk_From, (void**)&o_From);
}
