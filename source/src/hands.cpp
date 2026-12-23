// Head Bob and Weapon Sway, both as in the game unless switched off.
// In the first person the camera is a node of the arms' skeleton: Bip01 / Bip01 NonAccum / Bip01 Looking (turns with the view) /
// Camera1st, and next to it Bip01 Translate, which carries the arms. Walking animations move Camera1st and Bip01 Translate up
// and down (head bob) and turn the arms; standing and aiming animations let the arms breathe, and the engine adds a wobble by
// skill (0x778A90, the strength comes from 0x701C60).
// Off means: the camera stays at its place; the wobble gets no strength, and the arms as a whole are
// put so that the weapon stays where it is on average, only while they do nothing else than hold or aim it.
#include "common.h"
#include <algorithm>
#include <math.h>
#include <string.h>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
namespace {
struct Q { float x, y, z, w; }; struct V { float x, y, z; };
struct M { float r[9]; V t; };                                      // turn, then move
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; } V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Len(V a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
V Turn(const float* r, V v) { return {r[0] * v.x + r[1] * v.y + r[2] * v.z, r[3] * v.x + r[4] * v.y + r[5] * v.z, r[6] * v.x + r[7] * v.y + r[8] * v.z}; }
M Mul(const M& a, const M& b) { M o; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o.r[3 * i + j] = a.r[3 * i] * b.r[j] + a.r[3 * i + 1] * b.r[3 + j] + a.r[3 * i + 2] * b.r[6 + j]; o.t = Turn(a.r, b.t) + a.t; return o; }
M Inv(const M& a) { M o; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o.r[3 * i + j] = a.r[3 * j + i]; o.t = Turn(o.r, a.t) * -1.f; return o; }
Q ToQ(const float* r) {
    const float t = r[0] + r[4] + r[8]; Q q;
    if (t > 0) { const float s = sqrtf(t + 1) * 2; q = {(r[7] - r[5]) / s, (r[2] - r[6]) / s, (r[3] - r[1]) / s, s / 4}; }
    else if (r[0] > r[4] && r[0] > r[8]) { const float s = sqrtf(1 + r[0] - r[4] - r[8]) * 2; q = {s / 4, (r[1] + r[3]) / s, (r[2] + r[6]) / s, (r[7] - r[5]) / s}; }
    else if (r[4] > r[8]) { const float s = sqrtf(1 + r[4] - r[0] - r[8]) * 2; q = {(r[1] + r[3]) / s, s / 4, (r[5] + r[7]) / s, (r[2] - r[6]) / s}; }
    else { const float s = sqrtf(1 + r[8] - r[0] - r[4]) * 2; q = {(r[2] + r[6]) / s, (r[5] + r[7]) / s, s / 4, (r[3] - r[1]) / s}; }
    return q;
}
void ToR(Q q, float* r) {
    const float n = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w), x = q.x / n, y = q.y / n, z = q.z / n, w = q.w / n;
    r[0] = 1 - 2 * (y * y + z * z); r[1] = 2 * (x * y - z * w); r[2] = 2 * (x * z + y * w); r[3] = 2 * (x * y + z * w); r[4] = 1 - 2 * (x * x + z * z); r[5] = 2 * (y * z - x * w); r[6] = 2 * (x * z - y * w); r[7] = 2 * (y * z + x * w); r[8] = 1 - 2 * (x * x + y * y);
}
Q Mix(Q a, Q b, float s) { const float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.f : 1.f; return {a.x + (b.x * d - a.x) * s, a.y + (b.y * d - a.y) * s, a.z + (b.z * d - a.z) * s, a.w + (b.w * d - a.w) * s}; }
M Mix(const M& a, const M& b, float s) { M o; ToR(Mix(ToQ(a.r), ToQ(b.r), s), o.r); o.t = a.t + (b.t - a.t) * s; return o; }
const M kOne = {{1, 0, 0, 0, 1, 0, 0, 0, 1}, {0, 0, 0}};

uint8_t* s_root = nullptr, * s_move = nullptr, * s_weapon = nullptr, * s_cam = nullptr;
M Local(const uint8_t* n) { M m; memcpy(m.r, n + 0x34, 36); memcpy(&m.t, n + 0x58, 12); return m; }
void SetLocal(uint8_t* n, const M& m) { memcpy(n + 0x34, m.r, 36); memcpy(n + 0x58, &m.t, 12); }
// What the animation last put into a node: the mod's own value is not taken for the animation's when that one does not write
// (the turn and the place each on their own: some animations have only one of them).
struct Kept { uint8_t* n = nullptr; M was, mine; M Now() { M m = Local(n); if (!memcmp(m.r, mine.r, sizeof m.r)) memcpy(m.r, was.r, sizeof m.r); if (!memcmp(&m.t, &mine.t, sizeof m.t)) m.t = was.t; return m; } void Put(const M& w, const M& m) { was = w; mine = m; SetLocal(n, m); } };
Kept s_kMove, s_kCam;
M s_ref = kOne, s_fix = kOne; float s_on = 0; int s_group = -1; float s_same = 0; int64_t s_last = 0;

// The arms do nothing else than hold or aim the weapon: only idling, walking and one of the aiming animations run.
int HoldGroup(const uint8_t* p) {
    const uint8_t* a = *(const uint8_t* const*)(p + 0x5ec); if (!a) return -1;
    for (int k = 0; k < 8; ++k) if (k != 0 && k != 1 && k != 4 && *(const uint32_t*)(a + 0xe0 + 4 * k)) return -1;
    if (!*(const uint32_t*)(a + 0xe0 + 16)) return -1;
    const int g = *(const uint16_t*)(a + 0x4c + 8), k = g & 0xff; return k >= 0x11 && k <= 0x16 ? g : -1;
}
void Hands(uint8_t* p) {
    uint8_t* root = *(uint8_t**)(p + 0x5f0), * cam = At<uint8_t*>(0x107ba78);
    if (!root || !cam) { s_root = nullptr; return; }
    auto find = [&](const char* n) { return ((uint8_t* (__cdecl*)(const void*, const char*, int))0xaab350)(root, n, 1); };
    if (root != s_root || cam != s_cam) {
        s_root = root; s_cam = cam; s_move = find("Bip01 Translate"); s_weapon = find("Weapon"); s_kMove = Kept(); s_kCam = Kept(); s_kMove.n = s_move; s_kCam.n = cam; s_on = 0; s_group = -1;
        if (s_move) s_kMove.was = s_kMove.mine = Local(s_move); s_kCam.was = s_kCam.mine = Local(cam);
    }
    if (!s_move) return;
    struct { float time; uint32_t a, b; } u = {0.f, 0, 0}; auto update = [&] { ((void (__thiscall*)(void*, void*))0x8264c0)(root, &u); };
    if (g_cfg.headBob && g_cfg.weaponSway) { SetLocal(cam, s_kCam.Now()); SetLocal(s_move, s_kMove.Now()); update(); s_root = nullptr; return; }      // switched on again: as the game has it
    LARGE_INTEGER now, f; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&f); const float dt = std::min(0.1f, s_last ? (float)((double)(now.QuadPart - s_last) / (double)f.QuadPart) : 0.f); s_last = now.QuadPart;
    const M camWas = s_kCam.Now(), moveWas = s_kMove.Now(); M c = camWas, t = moveWas;
    // the camera's own place is 118 units up in Bip01 Looking, 3.74 back; walking adds under one unit
    if (!g_cfg.headBob) { const V d = camWas.t - V{0, -3.7414f, 0}; const float s = Len(d) < 3.f ? 1.f : std::max(0.f, 1.f - (Len(d) - 3.f) / 3.f); c.t = c.t - d * s; }
    if (s_weapon && !g_cfg.weaponSway) {
        M w = t; { const uint8_t* l[24]; int n = 0; for (const uint8_t* x = s_weapon; x && x != s_move && n < 24; x = *(const uint8_t* const*)(x + 0x18)) l[n++] = x; if (n < 24) while (n-- > 0) w = Mul(w, Local(l[n])); }
        const M seen = Mul(Inv(c), w); const int g = HoldGroup(p);        // the weapon as the camera sees it
        if (g != s_group) { s_group = g; s_same = 0; } else s_same += dt;
        if (g >= 0 && s_same > 0.35f) {
            if (s_on < 1.f) { if (s_on < 0.02f) { s_ref = seen; s_on = 1.f; } }
            if (s_on >= 1.f) {
                s_ref = Mix(s_ref, seen, 1.f - expf(-dt / 3.f));
                const V d = seen.t - s_ref.t; if (Len(d) > 4.f) s_ref.t = seen.t - d * (4.f / Len(d));
                s_fix = Mul(Mul(c, s_ref), Inv(w));
            }
        }
        if (g < 0 || s_same <= 0.35f || s_on < 1.f) { s_on = s_on > 0.02f ? s_on * expf(-dt / 0.07f) : 0.f; if (s_on >= 1.f) s_on = 0.98f; }
        for (float x : s_fix.r) if (!(fabsf(x) < 2.f)) { s_on = 0; s_fix = s_ref = kOne; break; }
        if (!(Len(s_fix.t) < 200.f)) s_on = 0;
        if (s_on > 0.f) t = Mul(s_on >= 1.f ? s_fix : Mix(kOne, s_fix, s_on), t);
    } else { s_on = 0; s_group = -1; }
    s_kCam.Put(camWas, c); s_kMove.Put(moveWas, t);
    update();
}
void (__fastcall* o_PlayerCamera)(uint8_t*, void*, int);
void __fastcall Hk_PlayerCamera(uint8_t* p, void* e, int a) {
    if (p && p == At<uint8_t*>(0x107a104) && !(g_cfg.headBob && g_cfg.weaponSway && !s_root)) Hands(p);
    o_PlayerCamera(p, e, a);
}
float (__fastcall* o_Wobble)(uint8_t*, void*, int);
float __fastcall Hk_Wobble(uint8_t* a, void* e, int kind) {
    const uint32_t from = (uint32_t)(uintptr_t)__builtin_return_address(0);
    if (!g_cfg.weaponSway && from >= 0x778a90 && from < 0x77919a) return 0.f;
    return o_Wobble(a, e, kind);
}
}
void HandsInstall() {
    GameCodeHook((void*)0x77d670, (void*)&Hk_PlayerCamera, (void**)&o_PlayerCamera, "the player's camera");
    GameCodeHook((void*)0x701c60, (void*)&Hk_Wobble, (void**)&o_Wobble, "the weapon's wobble");
}
