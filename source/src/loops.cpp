// Animations that go round and round: walking, running, turning, standing. Their paths are kept as curves (B-splines) with about
// fifteen points a second, and those curves were fitted without a thought for the place where the end meets the start: there almost
// every bone changes its speed at one stroke, and the body itself nearly stops. A feral ghoul runs at 384 units a second on
// average and slows down to 137 at the end of each round, every two thirds of a second; running people drop to two thirds of their speed. At
// 30 frames a second that is one frame, at 240 it is a hitch to be seen from far away.
// When such an animation has been loaded (KFModel::InitSequence 0x4279C0, once a file), the points next to both ends are put where the
// speed goes on evenly from the last round into the next. The first and the last pose, the way covered in a round and the time stay.
#include "common.h"
#include <cmath>
bool g_dbgOldLoops = false; volatile LONG g_loopStat[3] = {};       // looked at, curves of bones evened, ways evened
namespace {
struct Channel { short* p; int n, dim; float off, half; };
struct Curve { float c[96][4]; };
void Read(const Channel& ch, Curve& v) { for (int i = 0; i < ch.n; ++i) for (int k = 0; k < ch.dim; ++k) v.c[i][k] = ch.off + ch.p[i * ch.dim + k] / 32767.f * ch.half; }
void Write(const Channel& ch, const Curve& v, int i) { for (int k = 0; k < ch.dim; ++k) { const float f = (v.c[i][k] - ch.off) / ch.half * 32767.f; ch.p[i * ch.dim + k] = (short)lrintf(std::min(32767.f, std::max(-32767.f, f))); } }
// way: the body's own way over the ground, which does not come back to where it began
void Even(const Channel& ch, bool way) {
    const int n = ch.n; if (n < 7 || n > 96 || !(ch.half > 0.f) || ch.half > 1e6f) return;
    Curve v; Read(ch, v); float d[4] = {}, len = 0, lo[4], hi[4], most = 0;
    for (int k = 0; k < ch.dim; ++k) { d[k] = v.c[n - 1][k] - v.c[0][k]; len += d[k] * d[k]; lo[k] = hi[k] = v.c[0][k]; for (int i = 1; i < n; ++i) { lo[k] = std::min(lo[k], v.c[i][k]); hi[k] = std::max(hi[k], v.c[i][k]); } most = std::max(most, hi[k] - lo[k]); }
    len = sqrtf(len); if (most <= 0.f) return;
    if (!way && len > 0.35f * most + 1e-3f) return;            // it does not end where it began: no round
    bool ground = false;
    if (way && len > 3.f && n >= 9) {                         // the speed along the way: at the ends, and the least in between
        float in = 1e9f; auto step = [&](int i) { float s = 0; for (int k = 0; k < ch.dim; ++k) s += (v.c[i + 1][k] - v.c[i][k]) * d[k]; return s / len; };
        for (int i = 2; i < n - 3; ++i) in = std::min(in, step(i));
        ground = 3.f * std::min(step(0), step(n - 2)) < 0.9f * in;
    }
    for (int k = 0; k < ch.dim; ++k) {
        float* const c = &v.c[0][k]; auto at = [&](int i) -> float& { return c[i * 4]; };
        if (ground) {
            const float s = 0.25f * ((at(4) - at(2)) + (at(n - 3) - at(n - 5)));
            const float a = at(0), z = at(n - 1); at(1) = a + s / 3.f; at(n - 2) = z - s / 3.f; at(2) = 0.5f * (at(2) + a + s); at(n - 3) = 0.5f * (at(n - 3) + z - s);
        } else { const float s = 0.5f * ((at(2) - at(0)) + (at(n - 1) - at(n - 3))); at(1) = at(0) + s / 3.f; at(n - 2) = at(n - 1) - s / 3.f; }
    }
    for (int i : {1, n - 2}) Write(ch, v, i);
    if (ground) for (int i : {2, n - 3}) Write(ch, v, i);
    InterlockedIncrement(&g_loopStat[ground ? 2 : 1]);
}
void Loop(uint8_t* seq) {
    if (*(int*)(seq + 0x24) != 0) return;                      // 0: goes round
    InterlockedIncrement(&g_loopStat[0]);
    const uint32_t n = *(uint32_t*)(seq + 0xc); uint8_t *items = *(uint8_t**)(seq + 0x14), *tags = *(uint8_t**)(seq + 0x18); const char* root = *(const char**)(seq + 0x5c);
    if (!items || !tags || n > 400) return;
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t* ip = *(uint8_t**)(items + i * 0x10); if (!ip || (*(uint32_t**)ip)[2] != 0x8cacf0) continue;     // curves of whole numbers (NiBSplineCompTransformInterpolator)
        uint8_t *data = *(uint8_t**)(ip + 0x14), *basis = *(uint8_t**)(ip + 0x18); if (!data || !basis) continue;
        short* p = *(short**)(data + 0xc); const uint32_t all = *(uint32_t*)(data + 0x14); const int pts = *(int*)(basis + 8); if (!p || pts < 4) continue;
        const bool body = root && *root && *(const char**)(tags + i * 0x14) == root;
        for (int k = 0; k < 2; ++k) {
            const uint32_t h = *(uint32_t*)(ip + 0x3c + 4 * k); const int dim = k ? 4 : 3; if (h == 0xffff || h + (uint32_t)(pts * dim) > all) continue;
            Even({p + h, pts, dim, *(float*)(ip + 0x48 + 8 * k), *(float*)(ip + 0x4c + 8 * k)}, body && !k);
        }
    }
}
void (__fastcall* o_Init)(uint8_t*, void*, const char*);
void __fastcall Hk_Init(uint8_t* kf, void* e, const char* path) { uint8_t* seq = *(uint8_t**)(kf + 4); o_Init(kf, e, path); if (seq && !g_dbgOldLoops) Loop(seq); }
}
void LoopsInstall() { GameCodeHook((void*)0x4279c0, (void*)&Hk_Init, (void**)&o_Init, "animations that go round"); }
void LoopsReport(FILE* f) { fprintf(f, "animations that go round: %ld loaded; %ld curves of bones and %ld ways over the ground evened\n", g_loopStat[0], g_loopStat[1], g_loopStat[2]); }
