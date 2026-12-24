// Blades of grass and twigs of trees that hold together to their tips. The game cuts them out of a picture where the picture is more
// than (for grass) half solid. They grow thinner and fainter towards their tips, so the tips fell apart into loose dots. While the game reads such a
// picture, the solidity of each point is measured against its surroundings instead: faint blades on empty ground stay whole, and dots
// that hang on nothing are left out. Every size of the picture gets the same. In memory only.
#include "common.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>
namespace {
struct Plane { int w, h; std::vector<float> a; };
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
        const float* in = &s.a[(size_t)y * w]; for (int i = 0; i < 3; ++i) { row[i] = in[(w - 3 + i + w) % w]; row[w + 3 + i] = in[i % w]; } memcpy(&row[3], in, w * 4); float* to = &t[(size_t)y * w];
        for (int x = 0; x < w; ++x) { const float* r = &row[x]; to[x] = k[0] * (r[0] + r[6]) + k[1] * (r[1] + r[5]) + k[2] * (r[2] + r[4]) + k[3] * r[3]; }
    }
    for (int y = 0; y < h; ++y) {
        const float* r[7]; for (int i = 0; i < 7; ++i) r[i] = &t[(size_t)((y + i - 3 + 4 * h) % h) * w]; float* to = &o.a[(size_t)y * w];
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
            const int x = (q[k] % p.w + d % 3 - 1 + p.w) % p.w, y = (q[k] / p.w + d / 3 - 1 + p.h) % p.h, j = y * p.w + x; if (!seen[j] && p.a[j] > .5f) { seen[j] = 1; q.push_back(j); }
        }
        if ((int)q.size() <= most) { ++n; for (int j : q) p.a[j] = .3f; }
    }
    return n;
}
int s_dots;
// ref: how solid a point has to be for the game to draw it. A smaller copy of the picture, for farther away, covers as much as the full one.
void Whole(uint8_t* dds, UINT n, bool dxt5, float ref) {
    const uint32_t* hd = (const uint32_t*)dds; int w = hd[4], h = hd[3], levels = std::max(1u, hd[7]); size_t off = 128; s_dots = 0; float cover = 0; const int full = w;
    for (int l = 0; l < levels && w >= 4 && h >= 4; ++l) {
        if (off + (size_t)w * h > n) return;
        Plane a = {w, h, std::vector<float>((size_t)w * h)}, m; uint8_t* b = dds + off; const size_t c = a.a.size();
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) ReadAlpha(b + ((size_t)y / 4 * (w / 4) + x / 4) * 16, dxt5, &a.a[(size_t)y * w + x], w);
        Around(a, m);
        for (size_t i = 0; i < c; ++i) { const float t = std::min(ref, std::max(ref * .3f, m.a[i] * 1.6f)); a.a[i] = a.a[i] <= 0 ? -1 : (a.a[i] - t) * .75f / std::max(t, 1 - t); }
        if (l) {
            size_t now = 0; for (float v : a.a) now += v > 0; const float want = std::min(cover * 1.1f, std::max(cover, (float)now / c));
            std::vector<float> q = a.a; const size_t k = std::min(c - 1, (size_t)(c * want)); std::nth_element(q.begin(), q.begin() + k, q.end(), [](float x, float y) { return x > y; }); const float by = std::min(.25f, std::max(-.25f, q[k])); for (float& v : a.a) v -= by;
        }
        for (float& v : a.a) v += .5f;
        s_dots += Loose(a, l || full < 1024 ? 4 >> std::min(l, 2) : 14);
        if (!l) { size_t k = 0; for (float v : a.a) k += v > .5f; cover = (float)k / c; }
        for (float& v : a.a) { v = std::min(1.f, std::max(0.f, v)); v = v > .5f ? ref + (v - .5f) * 2 * (1 - ref) : v * 2 * ref; }
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) WriteAlpha(b + ((size_t)y / 4 * (w / 4) + x / 4) * 16, dxt5, &a.a[(size_t)y * w + x], w);
        off += c; w /= 2; h /= 2;
    }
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
    // Done once for each picture: the game reads them again in every other place. (Known by its first part and size: 8 MB in all.)
    static std::mutex mx; static std::map<uint32_t, std::vector<uint8_t>> done; uint32_t key = 2166136261u ^ n; const UINT step = std::max(1u, n / 4096); for (UINT i = 0; i < n; i += step) key = (key ^ b[i]) * 16777619u;
    std::lock_guard<std::mutex> l(mx); auto& c = done[key];
    if (c.size() != n) try { c.assign(b, b + n); const DWORD t0 = GetTickCount(); Whole(c.data(), n, five, ref); Log("%s: whole to its tips, %d dots left out (%lu ms)", s_path, s_dots, GetTickCount() - t0); }
    catch (...) { std::vector<uint8_t>().swap(c); return o_From(dev, d, n, t); }                                          // no memory left: as it is
    return o_From(dev, c.data(), n, t);
}
}
const char* TexturePath() { return s_path; }
void GrassArtInstall() {
    GameCodeHook((void*)0x87bb80, (void*)&Hk_Load, (void**)&o_Load, "textures");
    IatHook(GetModuleHandleW(nullptr), "d3dx9_38.dll", "D3DXCreateTextureFromFileInMemory", (void*)&Hk_From, (void**)&o_From);
}
