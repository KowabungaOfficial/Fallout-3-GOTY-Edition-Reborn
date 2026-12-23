// The game's own letters and its HUD color, for what the mod writes on the screen. The engine keeps eight fonts (0x11796F8); each
// has a table of 256 letters (a place in a picture, a size, the spaces around it). The pictures are read again from the game's
// files (TEXTURES\FONTS\*.TEX: width, height, then the pixels), so nothing of the engine's is touched while it draws.
#include "common.h"
#include "play.h"
#include <string.h>
#include <algorithm>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
namespace {
struct Letter { int tex; float u0, v0, u1, v1, u2, v2, u3, v3, w, h, lead, space, top; };
struct FontData { float size; uint32_t count; struct { uint32_t id; char name[32]; } tex[8]; Letter l[256]; };
static_assert(sizeof(Letter) == 0x38 && offsetof(FontData, l) == 0x128, "the game's fonts");
struct Ours { IDirect3DTexture9* tex[8]; int n; bool tried; } s_f[8];
FontData* Data(int font) { uint8_t** m = At<uint8_t**>(0x11796f8); return m && font >= 1 && font <= 8 && m[font - 1] ? *(FontData**)(m[font - 1] + 0x38) : nullptr; }
IDirect3DTexture9* Read(IDirect3DDevice9* dev, const char* name) {
    char path[128]; snprintf(path, sizeof path, "TEXTURES\\FONTS\\%s.TEX", name);
    uint32_t* f = ((uint32_t* (__cdecl*)(const char*, int, int, int))0xbc7fc0)(path, 0, 0x2800, 2); if (!f) return nullptr;
    IDirect3DTexture9* t = nullptr; D3DLOCKED_RECT r; uint32_t size[2] = {}; int one = 1;
    auto read = [&](void* to, uint32_t n) { const int got = ((int (__cdecl*)(void*, void*, uint32_t, int*, int))(uintptr_t)f[2])(f, to, n, &one, 1); f[1] += got; one = 1; return got == (int)n; };
    if (((uint8_t*)f)[0x2c] && read(size, 8) && size[0] >= 1 && size[0] <= 4096 && size[1] >= 1 && size[1] <= 4096) {
        std::vector<uint8_t> p(size[0] * size[1] * 4);
        if (read(p.data(), (uint32_t)p.size()) && SUCCEEDED(dev->CreateTexture(size[0], size[1], 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr)) && SUCCEEDED(t->LockRect(0, &r, nullptr, 0))) {
            for (uint32_t y = 0; y < size[1]; ++y) { const uint8_t* s = &p[y * size[0] * 4]; uint8_t* d = (uint8_t*)r.pBits + y * r.Pitch; for (uint32_t x = 0; x < size[0]; ++x, s += 4, d += 4) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3]; } }
            t->UnlockRect(0);
        }
    }
    ((void (__thiscall*)(void*, int))**(uint32_t**)f)(f, 1);
    return t;
}
}
bool GameFontReady(IDirect3DDevice9* dev, int font) {
    FontData* d = Data(font); if (!d || !d->count || d->count > 8) return false;
    Ours& o = s_f[font - 1];
    if (!o.tried) { o.tried = true; for (uint32_t i = 0; i < d->count; ++i) { char n[33] = ""; memcpy(n, d->tex[i].name, 32); o.tex[i] = Read(dev, n); if (o.tex[i]) ++o.n; else Log("The game's font %d: no picture %s", font, n); } }
    return o.n == (int)d->count;
}
float GameFontHeight(int font) { FontData* d = Data(font); return d ? d->l[' '].h : 0.f; }
float GameTextWidth(int font, const char* t) {
    FontData* d = Data(font); if (!d) return 0; float x = 0;
    for (; *t; ++t) { const Letter& l = d->l[(uint8_t)*t]; x += l.lead + l.w + l.space; }
    return x;
}
void GameText(ImDrawList* dl, int font, float x, float y, float scale, ImU32 color, const char* t) {
    FontData* d = Data(font); if (!d) return; Ours& o = s_f[font - 1]; const float base = y + d->size * scale;
    for (; *t; ++t) {
        const Letter& l = d->l[(uint8_t)*t]; x += l.lead * scale;
        if (l.w > 0 && l.h > 0 && l.tex >= 0 && l.tex < 8 && o.tex[l.tex] && *t != ' ') {
            const float y0 = base - l.top * scale, x1 = x + l.w * scale, y1 = y0 + l.h * scale;
            dl->AddImageQuad((ImTextureID)(intptr_t)o.tex[l.tex], ImVec2(x, y0), ImVec2(x1, y0), ImVec2(x1, y1), ImVec2(x, y1), ImVec2(l.u0, l.v0), ImVec2(l.u1, l.v1), ImVec2(l.u3, l.v3), ImVec2(l.u2, l.v2), color);
        }
        x += (l.w + l.space) * scale;
    }
}
// The colors the game's menus are painted in, by the number their XML files use (systemcolor).
bool GameColor(int id, float* rgb) {
    void* m = At<void*>(0x1075b2c); rgb[0] = rgb[1] = rgb[2] = 1.f;
    return m && ((char (__thiscall*)(void*, int, float*))0x621610)(m, id, rgb) != 0;
}
ImU32 HudColor(float a, float bright) {
    float c[4]; if (!GameColor(4, c)) { c[0] = 0.1f; c[1] = 1.f; c[2] = 0.5f; }
    auto b = [&](float v) { return (int)(std::max(0.f, std::min(1.f, v * bright)) * 255.f + 0.5f); };
    return IM_COL32(b(c[0]), b(c[1]), b(c[2]), (int)(std::max(0.f, std::min(1.f, a)) * 255.f + 0.5f));
}
void FontReport(FILE* f) {
    for (int i = 1; i <= 8; ++i) if (FontData* d = Data(i)) { fprintf(f, " font %d: %s, size %.1f\n", i, d->tex[0].name, d->size); for (const char* c = " We)"; *c; ++c) { const Letter& l = d->l[(uint8_t)*c]; fprintf(f, "   '%c' w %.1f h %.1f lead %.1f space %.1f top %.1f\n", *c, l.w, l.h, l.lead, l.space, l.top); } }
}
bool g_fontShow = false;
void FontShow(IDirect3DDevice9* dev, ImDrawList* dl) { float y = 60; for (int i = 1; i <= 8; ++i) if (GameFontReady(dev, i)) { char t[100]; snprintf(t, sizeof t, "Font %d: E) Talk  Wadsworth, Combat Armor (24)  0123456789", i); GameText(dl, i, 60, y, 2.f, HudColor(1), t); y += 100; } }
