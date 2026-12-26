// The Gameplay page: sprint, photo mode, the last weapon, timed autosaves, the third-person camera and the hit marker.
#include "play.h"
#include "cfg.h"
#include <algorithm>
#include <math.h>
#include <string.h>
#include <shlobj.h>
#include <zlib-ng.h>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
template <class R, class... A> static R Virt(void* o, int off, A... a) { return ((R (__thiscall*)(void*, A...))(uintptr_t)*(uint32_t*)(*(uint8_t**)o + off))(o, a...); }
uint8_t* Player() { return At<uint8_t*>(0x107a104); }
static uint8_t* Main() { return At<uint8_t*>(0x107a0d4); }
bool PhotoOn();
static bool InWorld() { uint8_t* p = Player(); return p && *(void**)(p + 0x3c) && *(void**)(p + 0x60) && !MenuModeNow() && !At<uint8_t>(0x107a0f6) && !At<void*>(0x10769ac) && Main(); }
bool PlayInWorld() { return InWorld(); }
bool InPlay() { return InWorld() && !Main()[6] && !At<int>(0x108d0a0); }      // no free camera, no V.A.T.S.
// Is somebody who fights the player near him? (0x6F69A0 always says no for the player, and his own list of enemies (0x7706A0) keeps
// those he left behind on the other side of a door.)
bool InFight() {
    static DWORD at = 0; static bool answer = false; const DWORD now = GetTickCount(); uint8_t* p = Player();
    if (((int (__thiscall*)(void*))0x7706a0)(p) <= 0) return answer = false;
    if (now - at < 200) return answer;
    at = now; answer = false; uint8_t* const* a = At<uint8_t* const*>(0x107c0a8); const uint32_t n = At<uint32_t>(0x107c0c4);
    for (uint32_t i = 0; a && i < n && !answer; ++i) { uint8_t* q = a[i];
        answer = q && q != p && Virt<char>(q, 0x100) && !Virt<char>(q, 0x22c, 0) && !(*(uint32_t*)(q + 8) & 0x800) && ((char (__thiscall*)(void*, void*))0x703950)(q, p) && ((float (__thiscall*)(void*, void*, int, int))0x4edbf0)(q, p, 0, 0) < 5000.f; }
    return answer;
}
bool WeaponOut() { return ((char (__thiscall*)(void*))0x6f6c70)(Player()) != 0; }
bool PadPlays() { return At<uint8_t>(0x1075b28) && !At<uint8_t>(0x1075cac); }

// ------------------------------------------------------------------ controls
static uint8_t s_keys[256], s_mouse[8]; static bool s_was[272]; static int s_wheel = 0, s_mx = 0, s_my = 0; static volatile bool s_eat = false, s_escOut = false, s_padOut = false;
static bool Down(int code) { return code > 0 && (code < 256 ? s_keys[code] & 0x80 : code < 264 && (s_mouse[code - 256] & 0x80)); }
static bool Hit(int code) { const bool d = Down(code), h = d && !s_was[std::min(code, 271)]; if (code > 0) s_was[std::min(code, 271)] = d; return h; }
static bool Ours(int code) { return code > 0 && (code == g_cfg.sprintKey && g_cfg.sprint) ; }
// input.cpp shows every read of the keyboard and the mouse here before the game gets it
void PlayKeys(uint8_t* k) {
    memcpy(s_keys, k, 256);
    if (s_escOut) { if (k[DIK_ESCAPE] & 0x80) k[DIK_ESCAPE] = 0; else s_escOut = false; }      // the Esc that ended photo mode does not open the pause menu
    if (!s_eat) return;
    if (PhotoOn()) { memset(k, 0, 256); return; }
    for (int i = 1; i < 256; ++i) if (Ours(i)) k[i] = 0;
}
void PlayMouse(LONG* x, LONG* y, LONG* z, BYTE* b, int n) {
    memset(s_mouse, 0, 8); memcpy(s_mouse, b, n); if (!s_eat) return;
    if (PhotoOn()) { s_mx += *x; s_my += *y; s_wheel += *z; *x = *y = *z = 0; memset(b, 0, n); return; }
    if (*z && LootTakesWheel(*z > 0 ? 1 : -1)) *z = 0;
    for (int i = 0; i < n; ++i) if (Ours(256 + i)) b[i] = 0;
}
static void* s_ctrl = nullptr; static int (__fastcall* o_Action)(void*, void*, int, int);
static int __fastcall Hk_Action(void* c, void* e, int a, int kind) { s_ctrl = c; if ((a == 5 || a == 7) && LootTakesAction(a)) return 0; return o_Action(c, e, a, kind); }
int GameAction(int a, int kind) { return s_ctrl && o_Action ? o_Action(s_ctrl, nullptr, a, kind) : 0; }

// ------------------------------------------------------------------ sprint
// Running, faster, for action points. 0x6FB2E0 works out how fast somebody runs; the engine keeps the answer until something
// changes it (0x6F5B30 says so). The animation follows the speed by itself. On a controller LB held while running sprints, as in
// Fallout 4; a short press still changes the point of view.
static bool s_sprint = false, s_padSprint = false, s_empty = false; static float s_owed = 0, s_since = 9.f; int g_sprints = 0;
static float ActorValue(int v) { uint8_t* o = Player() + 0x9c; return (float)Virt<int>(o, 8, v); }
static float ActorValueMax(int v) { uint8_t* o = Player() + 0x9c; return (float)Virt<int>(o, 0, v); }
static int MoveFlags() { return ((uint16_t (__thiscall*)(void*))0x6f58b0)(Player()); }
static float (__fastcall* o_RunSpeed)(uint8_t*);
static float __fastcall Hk_RunSpeed(uint8_t* a) { const float v = o_RunSpeed(a); return s_sprint && a == Player() ? v * g_cfg.sprintSpeed : v; }
static void Sprint(bool on) { if (on == s_sprint) return; s_sprint = on; if (on) ++g_sprints; ((void (__thiscall*)(void*))0x6f5b30)(Player()); }
static void SprintFrame(float dt) {
    uint8_t* p = Player(); s_since += dt;
    if (!InPlay() || !g_cfg.sprint) { if (p && *(void**)(p + 0x60)) Sprint(false); return; }
    const bool asked = Down(g_cfg.sprintKey) || s_padSprint; const float ap = ActorValue(12);
    if (!asked) s_empty = false;                                       // out of breath: the key has to be let go, and some points must be back
    if (s_empty && ap >= 0.2f * ActorValueMax(12)) s_empty = false;
    const int f = MoveFlags(), busy = ((int (__thiscall*)(void*))0x6f7370)(p);
    const bool can = asked && (f & 1) && !(f & 0x2 ) && (f & 0x200) && !(f & 0x2c00) && busy == -1 && !((char (__thiscall*)(void*))0x6f9660)(p) && !((char (__thiscall*)(void*))0x76d310)(p) && !s_empty;
    Sprint(can);
    if (!s_sprint) { s_owed = 0; return; }
    s_since = 0;
    if (g_cfg.sprint != 1) return;
    s_owed += dt * 12.f;                                               // so a novice's 75 points last six seconds
    if (s_owed >= 1.f) { const float n = floorf(s_owed); s_owed -= n; ((void (__thiscall*)(void*, float))0x76e220)(p, n); }
    if (ap < 1.f) { s_empty = true; Sprint(false); }
}
void PlayPad(XINPUT_GAMEPAD& g) {
    static DWORD down = 0, tap = 0; static bool used = false; const DWORD now = GetTickCount();
    s_padSprint = false;
    if (PhotoOn()) { memset(&g, 0, sizeof g); return; }
    if (s_padOut) { if (g.wButtons & XINPUT_GAMEPAD_B) g.wButtons &= ~XINPUT_GAMEPAD_B; else s_padOut = false; }
    if (InPlay()) LootPad(g);
    if (!g_cfg.sprint || !g_cfg.padSprint || !InPlay()) { down = 0; tap = 0; return; }
    if (g.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) {
        if (!down) { down = now - 1; used = false; }
        if (g.sThumbLY > 16000) used = s_padSprint = true;
        if (used || now - down < 300) g.wButtons &= ~XINPUT_GAMEPAD_LEFT_SHOULDER;      // held while standing: the camera around the player, as ever
    } else {
        if (down && !used && now - down < 300) tap = (now + 70) | 1;
        down = 0;
        if (tap && (int)(tap - now) > 0) g.wButtons |= XINPUT_GAMEPAD_LEFT_SHOULDER; else tap = 0;      // long enough for a frame at any rate
    }
}

// ------------------------------------------------------------------ photo mode
// The engine's free camera (0x76D870, which can stop time) with movement of the mod's (0x76EF30): even at any frame rate, with a
// zoom, a tilt and a leash, since the world is only loaded around the player.
static bool s_photo = false, s_hint = false; static float s_vel[3], s_roll = 0, s_fov = 75.f, s_fovWas = 75.f, s_speed = 1.f; static DWORD s_photoAt = 0; static int s_shoot = 0; static float s_from[3];
bool PhotoOn() { return s_photo; }
static void (__fastcall* o_FreeCamera)(uint8_t*);
static void Photo(bool on) {
    uint8_t* p = Player(); if (on == s_photo) return;
    if ((Main()[6] != 0) != on) ((char (__thiscall*)(void*, int))0x76d870)(p, on ? 1 : 0);
    s_photo = on; memset(s_vel, 0, sizeof s_vel); s_roll = 0; s_speed = 1.f; s_photoAt = GetTickCount(); s_hint = true; s_mx = s_my = s_wheel = 0;
    float& fov = *(float*)(p + 0x5d0);
    if (on) { s_fovWas = s_fov = fov; memcpy(s_from, p + 0x720, 12); } else fov = s_fovWas;
    ((void (__cdecl*)(int))0xb2adb0)(on); ((void (__cdecl*)(int))0x61b040)(on ? 0 : At<uint8_t>(0xf50c52));      // the HUD goes away
    Log("Photo mode %s", on ? "on" : "off");
}
static void Rot(float yaw, float pitch, float roll, float* m) {              // the engine's own order, and the tilt before it
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch), cr = cosf(roll), sr = sinf(roll);
    const float h[9] = {cy, sy, 0, -sy, cy, 0, 0, 0, 1}, v[9] = {1, 0, 0, 0, cp, sp, 0, -sp, cp}, r[9] = {cr, 0, sr, 0, 1, 0, -sr, 0, cr}; float t[9];
    auto mul = [](const float* a, const float* b, float* o) { for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o[3 * i + j] = a[3 * i] * b[j] + a[3 * i + 1] * b[3 + j] + a[3 * i + 2] * b[6 + j]; };
    mul(h, v, t); mul(t, r, m);
}
extern float g_dt;
static void __fastcall Hk_FreeCamera(uint8_t* p) {
    if (!s_photo) { o_FreeCamera(p); return; }
    static LARGE_INTEGER last; LARGE_INTEGER now, f; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&f);
    const float dt = std::min(0.05f, last.QuadPart ? (float)((double)(now.QuadPart - last.QuadPart) / (double)f.QuadPart) : 0.f); last = now;
    XINPUT_STATE x = {}; const bool pad = PadPlays() && InputPoll(x); const XINPUT_GAMEPAD& g = x.Gamepad;
    auto ax = [&](SHORT v) { const float a = v / 32767.f; return !pad || fabsf(a) < 0.18f ? 0.f : (a - (a > 0 ? 0.18f : -0.18f)) / 0.82f; };
    const float zoom = s_fov / s_fovWas, sens = 0.0011f * zoom;
    float &yaw = *(float*)(p + 0x718), &pitch = *(float*)(p + 0x71c), *pos = (float*)(p + 0x720);
    yaw += s_mx * sens + ax(g.sThumbRX) * 2.2f * zoom * dt; pitch += s_my * sens * (At<uint8_t>(0x107bcd0) ? -1.f : 1.f) - ax(g.sThumbRY) * 1.8f * zoom * dt; s_mx = s_my = 0;
    pitch = std::max(-1.55f, std::min(1.55f, pitch));
    auto key = [&](int a, int b) { return (Down(a) ? 1.f : 0.f) - (Down(b) ? 1.f : 0.f); };
    float want[3] = {key(DIK_D, DIK_A) + ax(g.sThumbLX), key(DIK_W, DIK_S) + ax(g.sThumbLY), key(DIK_SPACE, DIK_LCONTROL) + (pad ? (g.bRightTrigger - g.bLeftTrigger) / 255.f : 0.f)};
    const float fast = Down(DIK_LSHIFT) || (pad && (g.wButtons & XINPUT_GAMEPAD_A)) ? 900.f : 260.f;
    for (int i = 0; i < 3; ++i) s_vel[i] += (std::max(-1.f, std::min(1.f, want[i])) * fast - s_vel[i]) * (1.f - expf(-dt * 9.f));
    s_roll += (key(DIK_E, DIK_Q) + (pad ? ((g.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER ? 1.f : 0.f) - (g.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER ? 1.f : 0.f)) : 0.f)) * 0.7f * dt; s_roll = std::max(-0.8f, std::min(0.8f, s_roll));
    if (s_wheel) { s_fov *= powf(0.92f, s_wheel / 120.f); s_wheel = 0; }
    if (pad) s_fov *= powf(2.f, ((g.wButtons & XINPUT_GAMEPAD_DPAD_DOWN ? 1.f : 0.f) - (g.wButtons & XINPUT_GAMEPAD_DPAD_UP ? 1.f : 0.f)) * dt);
    s_fov = std::max(12.f, std::min(110.f, s_fov)); *(float*)(p + 0x5d0) = s_fov;
    float m[9]; Rot(yaw, pitch, s_roll, m); float level[9]; Rot(yaw, pitch, 0, level);
    for (int i = 0; i < 3; ++i) pos[i] += (level[3 * i] * s_vel[0] + level[3 * i + 1] * s_vel[1]) * dt;
    pos[2] += s_vel[2] * dt;
    float d[3] = {pos[0] - s_from[0], pos[1] - s_from[1], pos[2] - s_from[2]}; const float far_ = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (far_ > 3000.f) for (int i = 0; i < 3; ++i) pos[i] = s_from[i] + d[i] * 3000.f / far_;
    uint8_t* scene = At<uint8_t*>(0x107a224); if (!scene || !*(uint16_t*)(scene + 0xa6)) return;
    uint8_t* cam = **(uint8_t***)(scene + 0xa0); memcpy(cam + 0x34, m, 36); memcpy(cam + 0x58, pos, 12);
    struct { float time; uint32_t a, b; } u = {0.f, 0, 0}; ((void (__thiscall*)(void*, void*))0x8264c0)(cam, &u);
    if (void* world = ((void* (__thiscall*)(void*))0x4e8880)(p)) if (void* land = ((void* (__thiscall*)(void*))0x501cc0)(world)) { ((void (__thiscall*)(void*, float*, int))0x615b90)(land, pos, 0xf); ((void (__thiscall*)(void*, float*))0x615310)(land, pos); }      // distant land, as the engine does it here
}
static void PhotoFrame() {
    bool ask = Hit(g_cfg.photoKey);
    if (s_photo) {
        XINPUT_STATE x = {}; static WORD was = 0; WORD hit = 0; if (PadPlays() && InputPoll(x)) hit = x.Gamepad.wButtons & ~was; was = x.Gamepad.wButtons;
        const bool out = ask || Hit(DIK_ESCAPE) || (hit & XINPUT_GAMEPAD_B) || !InWorld() || Virt<char>(Player(), 0x22c, 0);
        if (out) { s_escOut = Down(DIK_ESCAPE); s_padOut = (was & XINPUT_GAMEPAD_B) != 0; Photo(false); return; }
        if (Hit(DIK_H) || (hit & XINPUT_GAMEPAD_Y)) { s_hint = !s_hint; s_photoAt = GetTickCount(); }
        if (Hit(DIK_RETURN) || Hit(256) || (hit & XINPUT_GAMEPAD_X)) s_shoot = 1;
        if (Hit(DIK_T)) Main()[7] ^= 1;                                  // time goes on, or stands still
        return;
    }
    if (ask && InPlay() && !Virt<char>(Player(), 0x22c, 0)) Photo(true);
}
// The picture as it is on the screen, without the hints, as a PNG in Pictures\Fallout 3. Packing takes a moment: in a thread of its own.
struct Shot { std::vector<uint8_t> px; int w, h; std::wstring path; };
static volatile LONG s_saved = 0; static DWORD s_savedAt = 0; static bool s_savedOk = false;
static DWORD WINAPI WritePng(void* q) {
    Shot* s = (Shot*)q; try { const size_t row = s->w * 3 + 1; std::vector<uint8_t> raw(row * s->h);
    for (int y = 0; y < s->h; ++y) {
        uint8_t* d = &raw[y * row]; const uint8_t* a = &s->px[(size_t)y * s->w * 3], *up = y ? a - s->w * 3 : nullptr; *d++ = up ? 2 : 0;
        for (int i = 0; i < s->w * 3; ++i) d[i] = up ? (uint8_t)(a[i] - up[i]) : a[i];
    }
    size_t n = zng_compressBound(raw.size()); std::vector<uint8_t> z(n); bool ok = zng_compress2(z.data(), &n, raw.data(), raw.size(), 6) == Z_OK;
    if (FILE* f = ok ? _wfopen(s->path.c_str(), L"wb") : nullptr) {
        auto part = [&](const char* id, const uint8_t* p, uint32_t len) {
            uint8_t b[4] = {(uint8_t)(len >> 24), (uint8_t)(len >> 16), (uint8_t)(len >> 8), (uint8_t)len}; fwrite(b, 1, 4, f); fwrite(id, 1, 4, f); if (len) fwrite(p, 1, len, f);
            uint32_t c = (uint32_t)zng_crc32(0, (const uint8_t*)id, 4); if (len) c = (uint32_t)zng_crc32(c, p, len); uint8_t e[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(e, 1, 4, f); };
        const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
        uint8_t h[13] = {(uint8_t)(s->w >> 24), (uint8_t)(s->w >> 16), (uint8_t)(s->w >> 8), (uint8_t)s->w, (uint8_t)(s->h >> 24), (uint8_t)(s->h >> 16), (uint8_t)(s->h >> 8), (uint8_t)s->h, 8, 2, 0, 0, 0};
        const uint8_t srgb[1] = {0}; part("IHDR", h, 13); part("sRGB", srgb, 1); part("IDAT", z.data(), (uint32_t)n); part("IEND", nullptr, 0); ok = !ferror(f); fclose(f);
    } else ok = false;
    Log(ok ? "Picture saved: %ls" : "Picture not saved: %ls", s->path.c_str()); InterlockedExchange(&s_saved, ok ? 1 : 2);
    } catch (...) { Log("Picture not saved: no memory left"); InterlockedExchange(&s_saved, 2); }
    delete s; return 0;
}
void PlayPicture(IDirect3DDevice9* dev) {                                    // renderer.cpp, before the mod writes anything on it
    if (s_shoot != 1) return;
    s_shoot = 0; IDirect3DSurface9 *bb = nullptr, *sys = nullptr, *rt = nullptr; D3DSURFACE_DESC d; D3DLOCKED_RECT r; bool ok = false;
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && SUCCEEDED(bb->GetDesc(&d)) && SUCCEEDED(dev->CreateRenderTarget(d.Width, d.Height, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, nullptr)) &&
        SUCCEEDED(dev->StretchRect(bb, nullptr, rt, nullptr, D3DTEXF_NONE)) && SUCCEEDED(dev->CreateOffscreenPlainSurface(d.Width, d.Height, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr)) && SUCCEEDED(dev->GetRenderTargetData(rt, sys)) && SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
        Shot* s = new Shot; s->w = d.Width; s->h = d.Height; try { s->px.resize((size_t)s->w * s->h * 3); } catch (...) { s->h = 0; }
        for (int y = 0; y < s->h; ++y) { const uint8_t* a = (const uint8_t*)r.pBits + y * r.Pitch; uint8_t* o = &s->px[(size_t)y * s->w * 3]; for (int x = 0; x < s->w; ++x, a += 4, o += 3) { o[0] = a[2]; o[1] = a[1]; o[2] = a[0]; } }
        sys->UnlockRect();
        wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, CSIDL_MYPICTURES | CSIDL_FLAG_CREATE, nullptr, 0, p); std::wstring dir = std::wstring(p) + L"\\Fallout 3"; if (!g_cfg.dbgRemote) CreateDirectoryW(dir.c_str(), nullptr);
        SYSTEMTIME t; GetLocalTime(&t); wchar_t n[80]; swprintf(n, 80, L"\\Fallout 3 %04d-%02d-%02d %02d-%02d-%02d.%03d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds); s->path = g_cfg.dbgRemote ? g_modDir + L"cap_photo.png" : dir + n;
        if (HANDLE h = s->h ? CreateThread(nullptr, 0, &WritePng, s, 0, nullptr) : nullptr) { CloseHandle(h); ok = true; } else delete s;
    }
    if (!ok) InterlockedExchange(&s_saved, 2);
    for (IDirect3DSurface9* q : {sys, rt, bb}) if (q) q->Release();
}

// ------------------------------------------------------------------ the last weapon
static uint8_t *s_weapon = nullptr, *s_lastWeapon = nullptr;
static void WeaponFrame() {
    uint8_t* p = Player(); if (!InPlay()) { Hit(g_cfg.weaponKey); return; }
    uint8_t* e = Virt<uint8_t*>(*(uint8_t**)(p + 0x60), 0x148); uint8_t* now = e ? *(uint8_t**)(e + 8) : nullptr;
    if (now && now != s_weapon) { if (s_weapon) s_lastWeapon = s_weapon; s_weapon = now; }
    if (!Hit(g_cfg.weaponKey) || !s_lastWeapon || ((int (__thiscall*)(void*))0x6f7370)(p) != -1) return;
    struct Node { uint8_t* item; Node* next; }; uint8_t* inv = ((uint8_t* (__cdecl*)(void*))0x47e090)(p); if (!inv) return;
    for (Node* n = *(Node**)inv; n; n = n->next) if (n->item && *(uint8_t**)(n->item + 8) == s_lastWeapon) {
        Node* x = *(Node**)n->item; 
        ((void (__thiscall*)(void*, void*, int, void*, int, int, int))0x7198e0)(p, s_lastWeapon, 1, x ? x->item : nullptr, 0, 0, 1); return;
    }
    s_lastWeapon = nullptr;                                             // sold, dropped or stored
}

// ------------------------------------------------------------------ autosaves by the clock
static void AutosaveFrame(float dt) {
    static float t = 0; if (!g_cfg.autosave) { t = 0; return; }
    if (InPlay()) t += dt; if (t < g_cfg.autosave * 60.f) return;
    uint8_t* p = Player(); if (!InPlay() || InFight() || Virt<char>(p, 0x22c, 0) || (MoveFlags() & 0x3800) || ActorValue(16) < 0.25f * ActorValueMax(16)) return;      // not in a fight, in the air, or half dead
    if (!At<void*>(0x10799fc) || !((char (__stdcall*)(int))0x6d5b50)(0)) return;
    t = 0; ((void (__thiscall*)(void*))0x6d45c0)(At<void*>(0x10799fc)); Log("Autosave by the clock");
}

// ------------------------------------------------------------------ the third-person camera
static void CameraFrame() {
    static float x0 = 0, z0 = 0; static int was = -1; if (!At<void*>(0x1072a98) && !Player()) return;
    float &x = At<float>(0xf5eb00), &z = At<float>(0xf5eb0c);            // fOverShoulderPosX and Z: the game's data sets them while it loads
    if (was < 0) { if (!InWorld()) return; x0 = x; z0 = z; was = 0; Log("The third-person camera: %.1f to the side, %.1f up", x0, z0); }
    if (g_cfg.shoulder == was) return; was = g_cfg.shoulder;
    x = was == 0 ? x0 : was == 1 ? 0.f : was == 2 ? 45.f : -45.f; z = was == 0 ? z0 : was == 1 ? z0 : 0.f;
}

// ------------------------------------------------------------------ the hit marker
static float s_mark = 0; static bool s_killed = false; int g_marks = 0;
static void (__fastcall* o_HitMe)(uint8_t*, void*, uint8_t*);
static void __fastcall Hk_HitMe(uint8_t* a, void* e, uint8_t* hit) {
    const bool mine = hit && *(uint8_t**)hit == Player() && a != Player(), alive = mine && !Virt<char>(a, 0x22c, 0); const float hurt = hit ? *(float*)(hit + 0x14) : 0.f;
    o_HitMe(a, e, hit);
    if (alive && hurt > 0.f) { s_killed = Virt<char>(a, 0x22c, 0) != 0; s_mark = 1.f; ++g_marks; }
}

// ------------------------------------------------------------------ aiming by turning the controller
// Where the engine turns the player by the right stick (0x77B3A0), and under the same conditions; with a scope as much slower as it is there.
static bool (__fastcall* o_Look)(uint8_t*, void*, float, int, uint16_t*, int);
static bool __fastcall Hk_Look(uint8_t* p, void* e, float dt, int force, uint16_t* flags, int x) {
    const bool r = o_Look(p, e, dt, force, flags, x); float t[2];
    if (!GyroTake(t) || !g_cfg.gyro || p != Player() || !InPlay() || !PadPlays() || (g_cfg.gyro == 1 && !GameAction(6, 0))) return r;
    if (*(int*)(p + 0xfc) || ((char (__thiscall*)(void*))0x76b7c0)(p) || Virt<int>(p, 0x214) || At<uint8_t>(0x107ba5b) || At<uint8_t>(0x107ba67)) return r;
    const uint8_t* scene = At<uint8_t*>(0x107a224); static float hip = 0; const float now = scene ? *(const float*)(scene + 0xbc) : 0; if (!GameAction(6, 0) || hip < now) hip = now;
    const float k = g_cfg.gyroSpeed * (now > 1.f && now < hip ? now / hip : 1.f);
    ((void (__thiscall*)(void*, float))0x765400)(p, -t[0] * k); ((void (__thiscall*)(void*, float))0x7654d0)(p, -t[1] * k);
    return true;
}

// ------------------------------------------------------------------ each turn of the game's loop, on its thread
void PlayFrame(float dt) {
    static bool said = false; if (!Player()) return; if (!said) { said = true; Log("Gameplay: ready"); }
    s_eat = InWorld();
    SprintFrame(dt); PhotoFrame(); if (!s_photo) WeaponFrame(); LootFrame(dt); AutosaveFrame(dt); CameraFrame();
    if (s_mark > 0) s_mark -= dt / 0.35f;
}
extern bool g_fontShow;
bool PlayDraws() { return g_fontShow || s_photo || s_saved || s_savedAt || (g_cfg.hitMarker && s_mark > 0) || LootDraws(); }
void PlayDraw(IDirect3DDevice9* dev, float w, float h) {
    ImDrawList* dl = ImGui::GetForegroundDrawList(); const float k = h / 1080.f; const int font = 1;
    if (g_cfg.hitMarker && s_mark > 0 && InPlay()) {
        const float a = std::min(1.f, s_mark * 1.6f), r0 = (s_killed ? 9.f : 7.f) * k, r1 = (s_killed ? 21.f : 15.f) * k; const ImVec2 c(w * 0.5f, h * 0.5f);
        for (int i = 0; i < 4; ++i) { const float sx = i & 1 ? 1.f : -1.f, sy = i & 2 ? 1.f : -1.f; dl->AddLine(ImVec2(c.x + sx * (r0 - k), c.y + sy * (r0 - k)), ImVec2(c.x + sx * (r1 + k), c.y + sy * (r1 + k)), IM_COL32(0, 0, 0, (int)(a * 110)), 4.5f * k); dl->AddLine(ImVec2(c.x + sx * r0, c.y + sy * r0), ImVec2(c.x + sx * r1, c.y + sy * r1), HudColor(a, 1.15f), (s_killed ? 3.2f : 2.4f) * k); }
    }
    if (g_fontShow) { void FontShow(IDirect3DDevice9*, ImDrawList*); FontShow(dev, dl); }
    if (LootDraws()) LootDraw(dev, dl, w, h);
    if (const LONG got = InterlockedExchange(&s_saved, 0)) { s_savedAt = GetTickCount() - 1; s_savedOk = got == 1; }
    if (s_savedAt && GetTickCount() - s_savedAt > 2500) s_savedAt = 0;
    if (s_savedAt && GameFontReady(dev, font)) {
        const char* t = s_savedOk ? "Picture saved in Pictures\\Fallout 3" : "The picture could not be saved"; const float s = 28.f * k / std::max(1.f, GameFontHeight(font)), wide = GameTextWidth(font, t) * s, y = h - 178.f * k, a = std::min(1.f, (2500 - (float)(GetTickCount() - s_savedAt)) / 400.f);
        dl->AddRectFilled(ImVec2((w - wide) * 0.5f - 22.f * k, y - 10.f * k), ImVec2((w + wide) * 0.5f + 22.f * k, y + 40.f * k), IM_COL32(0, 0, 0, (int)(a * 120))); GameText(dl, font, (w - wide) * 0.5f, y, s, HudColor(a), t);
    }
    if (s_photo && s_hint && GameFontReady(dev, font)) {
        const bool pad = PadPlays(); const float s = 28.f * k / std::max(1.f, GameFontHeight(font)); const float a = std::min(1.f, (GetTickCount() - s_photoAt) / 250.f);
        const char* lines[] = {pad ? "Left stick) Move    Triggers) Up, down    A) Faster    LB, RB) Tilt    D-pad) Zoom" : "W, A, S, D) Move    Space, Ctrl) Up, down    Shift) Faster    Q, E) Tilt    Wheel) Zoom",
                               pad ? "X) Picture    Y) Hide this    B) Back" : "Enter) Picture    T) Time    H) Hide this    Esc) Back"};
        float wide = 0; for (const char* t : lines) wide = std::max(wide, GameTextWidth(font, t) * s);
        float y = h - 104.f * k; dl->AddRectFilled(ImVec2((w - wide) * 0.5f - 22.f * k, y - 10.f * k), ImVec2((w + wide) * 0.5f + 22.f * k, y + 74.f * k), IM_COL32(0, 0, 0, (int)(a * 120)));
        for (const char* t : lines) { const float tw = GameTextWidth(font, t) * s; GameText(dl, font, (w - tw) * 0.5f, y, s, HudColor(a), t); y += 34.f * k; }
    }
}
void PlayReport(FILE* f) {
    uint8_t* p = Player(); if (!p) return; fprintf(f, "sprint %d (%d times), points %.0f of %.0f, flags %x, action %d, photo %d, marks %d, weapon %08X last %08X\n", s_sprint, g_sprints, ActorValue(12), ActorValueMax(12), MoveFlags(), ((int (__thiscall*)(void*))0x6f7370)(p), s_photo, g_marks, s_weapon ? *(uint32_t*)(s_weapon + 0xc) : 0, s_lastWeapon ? *(uint32_t*)(s_lastWeapon + 0xc) : 0);
    fprintf(f, "fight %d, %d in the player's list, weapon out %d\n", InFight(), ((int (__thiscall*)(void*))0x7706a0)(p), WeaponOut());
    uint8_t* const* a = At<uint8_t* const*>(0x107c0a8); const uint32_t n = At<uint32_t>(0x107c0c4);
    for (uint32_t i = 0; a && i < n; ++i) if (uint8_t* q = a[i]) if (q != p && ((char (__thiscall*)(void*, void*))0x703950)(q, p)) fprintf(f, "  %08X fights him, dead %d, %.0f away\n", *(uint32_t*)(q + 0xc), Virt<char>(q, 0x22c, 0), ((float (__thiscall*)(void*, void*, int, int))0x4edbf0)(q, p, 0, 0));
    LootReport(f);
}
void PlayInstall() {
    GameCodeHook((void*)0xbe97a0, (void*)&Hk_Action, (void**)&o_Action, "the controls");
    GameCodeHook((void*)0x6fb2e0, (void*)&Hk_RunSpeed, (void**)&o_RunSpeed, "how fast somebody runs");
    GameCodeHook((void*)0x76ef30, (void*)&Hk_FreeCamera, (void**)&o_FreeCamera, "the free camera");
    GameCodeHook((void*)0x71c930, (void*)&Hk_HitMe, (void**)&o_HitMe, "hits");
    LootInstall();
    GameCodeHook((void*)0x77b3a0, (void*)&Hk_Look, (void**)&o_Look, "looking around");
}
