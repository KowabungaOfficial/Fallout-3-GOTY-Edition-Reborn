// The Pip-Boy's picture has the shadows of its three round buttons painted on: ragged dark arcs that hang below the buttons with a
// bright gap between, which a screen of 3840x2160 shows eight times as large as they were drawn. While the game reads that picture
// (1024x1024, DXT1, three versions of it) the arcs are painted over with the bare metal around them, and each button gets a soft
// shadow that starts at its ring. In memory only.
#include "common.h"
#include <cmath>
#include <vector>
namespace {
constexpr int X0 = 640, Y0 = 128, W = 384, H = 192;            // the part that is read; what changes lies in its upper 128 rows
struct Px { float c[3]; };
void Colors(const uint8_t* b, float p[4][3]) {
    const uint32_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8; const uint32_t c[2] = {c0, c1};
    for (int i = 0; i < 2; ++i) { p[i][0] = (c[i] >> 11) * 255 / 31.f; p[i][1] = (c[i] >> 5 & 63) * 255 / 63.f; p[i][2] = (c[i] & 31) * 255 / 31.f; }
    for (int k = 0; k < 3; ++k) { p[2][k] = c0 > c1 ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2; p[3][k] = c0 > c1 ? (p[0][k] + 2 * p[1][k]) / 3 : 0; }
}
void Decode(const uint8_t* b, Px* out, int pitch) { float p[4][3]; Colors(b, p); const uint32_t ix = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24; for (int i = 0; i < 16; ++i) memcpy(out[i / 4 * pitch + i % 4].c, p[ix >> 2 * i & 3], 12); }
void Encode(const Px* in, int pitch, uint8_t* b) {
    float mean[3] = {}, ax[3] = {1, 1, 1}, cov[3][3] = {}; for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) mean[k] += in[i / 4 * pitch + i % 4].c[k] / 16;
    for (int i = 0; i < 16; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) cov[j][k] += (in[i / 4 * pitch + i % 4].c[j] - mean[j]) * (in[i / 4 * pitch + i % 4].c[k] - mean[k]);
    for (int n = 0; n < 8; ++n) { float t[3], l = 1e-6f; for (int j = 0; j < 3; ++j) { t[j] = cov[j][0] * ax[0] + cov[j][1] * ax[1] + cov[j][2] * ax[2]; l = std::max(l, fabsf(t[j])); } for (int j = 0; j < 3; ++j) ax[j] = t[j] / l; }
    const float len = ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]; float lo = 0, hi = 0;
    if (len > 1e-6f) for (int i = 0; i < 16; ++i) { float d = 0; for (int k = 0; k < 3; ++k) d += (in[i / 4 * pitch + i % 4].c[k] - mean[k]) * ax[k]; lo = std::min(lo, d / len); hi = std::max(hi, d / len); }
    uint32_t e[2]; for (int i = 0; i < 2; ++i) { int q[3]; static const int top[3] = {31, 63, 31}; for (int k = 0; k < 3; ++k) q[k] = std::min(top[k], std::max(0, (int)lrintf((mean[k] + ax[k] * (i ? lo : hi)) * top[k] / 255.f))); e[i] = q[0] << 11 | q[1] << 5 | q[2]; }
    if (e[0] < e[1]) std::swap(e[0], e[1]); if (e[0] == e[1]) { if (e[1]) --e[1]; else ++e[0]; }
    b[0] = (uint8_t)e[0]; b[1] = (uint8_t)(e[0] >> 8); b[2] = (uint8_t)e[1]; b[3] = (uint8_t)(e[1] >> 8); float p[4][3]; Colors(b, p); uint32_t ix = 0;
    for (int i = 0; i < 16; ++i) { float best = 1e9f; uint32_t at = 0; for (uint32_t j = 0; j < 4; ++j) { float d = 0; for (int k = 0; k < 3; ++k) { const float t = in[i / 4 * pitch + i % 4].c[k] - p[j][k]; d += t * t; } if (d < best) best = d, at = j; } ix |= at << 2 * i; }
    memcpy(b + 4, &ix, 4);
}
void Blur(std::vector<float>& a, int w, int h, float s) {      // three running means each way: as good as a Gaussian, and quick
    const int r = (int)lrintf((sqrtf(4 * s * s + 1) - 1) / 2); std::vector<float> t(std::max(w, h));
    auto line = [&](float* p, int n, int step) { float sum = 0; for (int i = -r; i <= r; ++i) sum += p[std::min(n - 1, std::max(0, i)) * step]; for (int i = 0; i < n; ++i) { t[i] = sum / (2 * r + 1); sum += p[std::min(n - 1, i + r + 1) * step] - p[std::max(0, i - r) * step]; } for (int i = 0; i < n; ++i) p[i * step] = t[i]; };
    for (int k = 0; k < 3; ++k) { for (int y = 0; y < h; ++y) line(&a[y * w], w, 1); for (int x = 0; x < w; ++x) line(&a[x], h, w); }
}
float Soft(float x) { x = std::min(1.f, std::max(0.f, x)); return x * x * (3 - 2 * x); }
void Paint(uint8_t* dds) {
    std::vector<Px> a(W * H), d(W * H); uint8_t* top = dds + 128;
    for (int y = 0; y < H; y += 4) for (int x = 0; x < W; x += 4) Decode(top + ((Y0 + y) / 4 * 256 + (X0 + x) / 4) * 8, &a[y * W + x], W);
    static const float at[3] = {762.2f, 829.2f, 895.2f}; const float cy = 176.8f - Y0;
    std::vector<float> w(W * H), shade(W * H, 1.f), good(W * H), ch(W * H), low(W * H);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const int i = y * W + x; float out = 1; const int px = X0 + x, py = Y0 + y; good[i] = py > 150 && py < 232 && px > 705 && px < 955;
        for (float cx : at) { cx -= X0; const float r = hypotf(x - cx, y - cy), t = std::max(0.f, hypotf(x - cx, y - cy - 4) - 25.5f), edge = Soft((r - 26.6f) / 1.2f); out *= edge; w[i] = std::max(w[i], Soft((50 - r) / 5) * Soft((y - cy + 2) / 6)); shade[i] *= 1 - 0.6f * expf(-t * t / 40.5f) * edge; if (r <= 29) good[i] = 0; }
        w[i] *= out;
    }
    for (int i = 0; i < W * H; ++i) good[i] *= 1 - w[i];
    std::vector<float> sum = good; Blur(sum, W, H, 12.f);
    for (int k = 0; k < 3; ++k) {                             // the colour around the arcs, and the grain of the bare metal 66 rows below
        for (int i = 0; i < W * H; ++i) ch[i] = a[i].c[k] * good[i]; Blur(ch, W, H, 12.f);
        for (int i = 0; i < W * H; ++i) low[i] = a[i].c[k]; Blur(low, W, H, 9.f);
        for (int y = 0; y < 126; ++y) for (int x = 0; x < W; ++x) { const int i = y * W + x, j = i + 66 * W; if (w[i] <= 0) continue; const float fill = (ch[i] / std::max(sum[i], 1e-4f) + (a[j].c[k] - low[j]) * 0.8f) * shade[i]; d[i].c[k] = (std::min(255.f, std::max(0.f, fill)) - a[i].c[k]) * w[i]; }
    }
    int off = 128, side = 1024, dw = W, dh = 128, dx = X0, dy = Y0;
    for (int level = 0; level < 6; ++level) {                  // the full size and the smaller ones after it
        for (int y = 0; y < dh; y += 4) for (int x = 0; x < dw; x += 4) {
            float most = 0; for (int i = 0; i < 16; ++i) for (float v : d[(y + i / 4) * dw + x + i % 4].c) most = std::max(most, fabsf(v)); if (most < 0.5f) continue;
            uint8_t* b = dds + off + ((dy + y) / 4 * (side / 4) + (dx + x) / 4) * 8; Px t[16]; Decode(b, t, 4);
            for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) t[i].c[k] += d[(y + i / 4) * dw + x + i % 4].c[k];
            Encode(t, 4, b);
        }
        for (int y = 0; y < dh / 2; ++y) for (int x = 0; x < dw / 2; ++x) { Px s; for (int k = 0; k < 3; ++k) s.c[k] = (d[2 * y * dw + 2 * x].c[k] + d[2 * y * dw + 2 * x + 1].c[k] + d[(2 * y + 1) * dw + 2 * x].c[k] + d[(2 * y + 1) * dw + 2 * x + 1].c[k]) / 4; d[y * (dw / 2) + x] = s; }
        off += side * side / 2; side /= 2; dw /= 2; dh /= 2; dx /= 2; dy /= 2;
    }
}
bool Is(const uint8_t* d, UINT n) {
    if (n != 699192 || memcmp(d, "DDS ", 4) || *(const uint32_t*)(d + 12) != 1024 || *(const uint32_t*)(d + 16) != 1024 || memcmp(d + 84, "DXT1", 4)) return false;
    uint32_t c = ~0u; for (int y = 36; y < 61; ++y) { const uint8_t* p = d + 128 + (y * 256 + 178) * 8; for (int i = 0; i < 59 * 8; ++i) { c ^= p[i]; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); } }
    c = ~c; return c == 0xf67b881e || c == 0x2c71e0e4 || c == 0x367cca62;
}
typedef HRESULT (WINAPI* FromMem_t)(void*, LPCVOID, UINT, void**); FromMem_t o_From = nullptr;
HRESULT WINAPI Hk_From(void* dev, LPCVOID d, UINT n, void** t) {
    if (n != 699192 || !d || !g_cfg.fixLight || !Is((const uint8_t*)d, n)) return o_From(dev, d, n, t);
    std::vector<uint8_t> c; const DWORD t0 = GetTickCount(); try { c.assign((const uint8_t*)d, (const uint8_t*)d + n); Paint(c.data()); } catch (...) { return o_From(dev, d, n, t); } Log("The Pip-Boy's picture: shadows of the round buttons painted anew (%lu ms)", GetTickCount() - t0);
    return o_From(dev, c.data(), n, t);
}
}
void PipArtInstall() { IatHook(GetModuleHandleW(nullptr), "d3dx9_38.dll", "D3DXCreateTextureFromFileInMemory", (void*)&Hk_From, (void**)&o_From); }
#ifdef PIPART_TEST
void PipArtTest(uint8_t* d, unsigned n) { if (Is(d, n)) Paint(d); }
#endif
