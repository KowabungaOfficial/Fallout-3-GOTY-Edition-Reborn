// The controller buttons in the game's prompts. The game has one picture for all of its interface signs (InterfaceShared0.dds,
// 1024x1024) with the Xbox buttons in it. When a PlayStation or Switch controller is in use, or a button has another one's
// job, the mod hands the graphics card a copy of that picture with its own drawings in the buttons' places
// (Fallout3Reborn\buttons.bin, in the style of the game's; tools/buttons draws them).
#include "common.h"
#include <unordered_map>
#include <string.h>
#include <stdio.h>
typedef HRESULT (WINAPI* SetTexture_t)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
static SetTexture_t o_SetTexture;
static const int kSlots = 12;                                    // A B X Y LB RB LT RT L3 R3 Back Start
static const short kAt[2][kSlots][2] = {
    {{128, 768}, {192, 768}, {640, 768}, {704, 768}, {256, 768}, {512, 704}, {384, 768}, {576, 768}, {320, 768}, {512, 768}, {-1, -1}, {-1, -1}},
    {{960, 768}, {0, 832}, {384, 704}, {448, 704}, {768, 768}, {320, 640}, {192, 832}, {960, 640}, {128, 832}, {896, 640}, {64, 832}, {320, 704}}};
static const uint32_t kAtlasHash = 0xdb3c1b0fu;                     // the glowing A in the game's own file
static std::vector<uint8_t> s_pics;                              // buttons.bin
static std::vector<uint32_t> s_image;                            // the game's picture, unpacked
static std::unordered_map<void*, int> s_known;                   // textures looked at: 1 the picture, 0 another
static IDirect3DTexture9* s_made = nullptr; static uint64_t s_madeKey = 0; static IDirect3DDevice9* s_dev = nullptr;

void ButtonsTextureCreated(void* t) { if (!s_known.empty()) s_known.erase(t); }
static bool Load() {
    static bool tried = false; if (tried) return !s_pics.empty(); tried = true;
    FILE* f = _wfopen((g_modDir + L"buttons.bin").c_str(), L"rb"); if (!f) { Log("Button pictures: buttons.bin is missing"); return false; }
    s_pics.resize(8 + 2 * kSlots * 2 * 4096); if (fread(s_pics.data(), 1, s_pics.size(), f) != s_pics.size() || memcmp(s_pics.data(), "F3RBTN1", 8)) s_pics.clear(); fclose(f);
    return !s_pics.empty();
}
static void Block(const uint8_t* b, uint32_t* out, int pitch) {  // one 4x4 block of DXT5
    uint8_t a[8] = {b[0], b[1]}; for (int i = 2; i < 8; ++i) a[i] = a[0] > a[1] ? (uint8_t)(((8 - i) * a[0] + (i - 1) * a[1]) / 7) : i < 6 ? (uint8_t)(((6 - i) * a[0] + (i - 1) * a[1]) / 5) : i == 6 ? 0 : 255;
    uint64_t ai = 0; memcpy(&ai, b + 2, 6); uint16_t c0, c1; uint32_t ci; memcpy(&c0, b + 8, 2); memcpy(&c1, b + 10, 2); memcpy(&ci, b + 12, 4);
    int c[4][3]; const uint16_t cc[2] = {c0, c1};
    for (int k = 0; k < 2; ++k) { c[k][0] = (cc[k] >> 11) * 255 / 31; c[k][1] = ((cc[k] >> 5) & 63) * 255 / 63; c[k][2] = (cc[k] & 31) * 255 / 31; }
    for (int k = 0; k < 3; ++k) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
    for (int i = 0; i < 16; ++i) { const int* p = c[(ci >> (2 * i)) & 3]; out[(i >> 2) * pitch + (i & 3)] = (uint32_t)a[(ai >> (3 * i)) & 7] << 24 | p[0] << 16 | p[1] << 8 | p[2]; }
}
static bool IsAtlas(IDirect3DTexture9* t) {
    D3DSURFACE_DESC d; if (FAILED(t->GetLevelDesc(0, &d)) || d.Width != 1024 || d.Height != 1024 || d.Format != D3DFMT_DXT5 || d.Pool == D3DPOOL_DEFAULT) return false;
    D3DLOCKED_RECT r; if (FAILED(t->LockRect(0, &r, nullptr, D3DLOCK_READONLY))) return false;
    uint32_t h = 2166136261u;
    for (int y = 0; y < 16; ++y) { const uint8_t* p = (const uint8_t*)r.pBits + (768 / 4 + y) * r.Pitch + 960 / 4 * 16; for (int i = 0; i < 256; ++i) { h ^= p[i]; h *= 16777619u; } }
    const bool ok = h == kAtlasHash;
    if (ok && s_image.empty()) { s_image.resize(1024 * 1024); for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) Block((const uint8_t*)r.pBits + y * r.Pitch + x * 16, &s_image[y * 4 * 1024 + x * 4], 1024); }
    t->UnlockRect(0);
    if (ok) Log("Button pictures: the game's are found");
    return ok;
}
static IDirect3DTexture9* Made(IDirect3DDevice9* d, int style, const int* map, uint64_t key) {
    if (s_dev != d) { s_dev = d; s_made = nullptr; s_madeKey = 0; }
    if (s_made && s_madeKey == key) return s_made;
    if (!Load() && style) return nullptr;
    const bool was = g_modDraw; g_modDraw = true;
    if (!s_made && FAILED(d->CreateTexture(1024, 1024, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_made, nullptr))) s_made = nullptr;
    g_modDraw = was;
    if (!s_made) return nullptr;
    std::vector<uint32_t> im = s_image;
    for (int g = 0; g < 2; ++g) for (int i = 0; i < kSlots; ++i) {
        const short* to = kAt[g][i]; if (to[0] < 0) continue;
        const int b = i < PAD_MAPPED ? map[i] : i;
        for (int y = 0; y < 63; ++y) for (int x = 0; x < 63; ++x) {
            uint32_t c;
            if (style) c = 0xFFFFFF | (uint32_t)s_pics[8 + (((style - 1) * kSlots + b) * 2 + g) * 4096 + y * 64 + x] << 24;
            else { const short* fr = kAt[g][b]; c = s_image[(fr[1] + y) * 1024 + fr[0] + x]; }
            im[(to[1] + y) * 1024 + to[0] + x] = c;
        }
    }
    D3DLOCKED_RECT r; if (FAILED(s_made->LockRect(0, &r, nullptr, 0))) return nullptr;
    for (int y = 0; y < 1024; ++y) memcpy((uint8_t*)r.pBits + y * r.Pitch, &im[y * 1024], 4096);
    s_made->UnlockRect(0); s_madeKey = key;
    Log("Button pictures: %s", style == 1 ? "PlayStation" : style == 2 ? "Nintendo" : "Xbox, with buttons changed");
    return s_made;
}
static HRESULT WINAPI Hk_SetTexture(IDirect3DDevice9* d, DWORD i, IDirect3DBaseTexture9* t) {
    if (!t || i || g_modDraw) return o_SetTexture(d, i, t);
    auto it = s_known.find(t);
    if (it == s_known.end()) {
        const bool was = g_modDraw; g_modDraw = true;
        it = s_known.emplace(t, t->GetType() == D3DRTYPE_TEXTURE && IsAtlas((IDirect3DTexture9*)t) ? 1 : 0).first;
        g_modDraw = was;
    }
    if (it->second) {
        const int style = g_cfg.padStyle > 0 ? g_cfg.padStyle - 1 : (int)g_padStyle;
        int map[PAD_MAPPED]; PadMap(map); bool same = true; uint64_t key = 1 + style;
        for (int k = 0; k < PAD_MAPPED; ++k) { same = same && map[k] == k; key = key * 16 + map[k]; }
        if (style || !same) if (IDirect3DTexture9* m = Made(d, style, map, key)) t = m;
    }
    return o_SetTexture(d, i, t);
}
void ButtonsInstall(IDirect3DDevice9* dev) { void* p; if ((p = VtableHook(dev, 65, (void*)&Hk_SetTexture))) o_SetTexture = (SetTexture_t)p; }
