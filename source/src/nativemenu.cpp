// The mod's pages in the game's own Settings (main menu and pause menu). The game keeps its settings as two lists, buttons
// and values, each entry with the page it belongs to; the mod adds entries of its own with pages of their own, so they are
// drawn, clicked, hovered, stepped with the arrow keys and driven with the controller by the game itself.
#include "common.h"
#include <algorithm>
#include <stdio.h>
#include <math.h>
#include <stddef.h>
#include <shlobj.h>

template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
struct Option { void* vt; const char* name; void (__cdecl* click)(); uint32_t page; };
struct UserOption : Option { const char* look; int value, def, kind, count, width; const char** names; void (__cdecl* change)(UserOption*); };
static_assert(sizeof(UserOption) == 0x30, "the game's entry");
enum { PG_GRAPHICS = 0x10000, PG_DETAIL = 0x20000, PG_SHADOWS = 0x40000, PG_EFFECTS = 0x80000, PG_PICTURE = 0x100000, PG_CAMERA = 0x200000, PG_PAD = 0x400000, PG_PLAY = 0x800000 };
static uint8_t* Menu() { return At<uint8_t*>(0x10770ac); }

// ------------------------------------------------------------------ what can be set
struct Def { const char* name; int page; size_t off; bool dec; bool restart; std::vector<float> v; std::vector<const char*> n; };
static std::vector<Def> s_defs;
static std::vector<std::string*> s_text;                         // the names made at run time (kept for good)
static const char* Text(const char* f, double v) { char b[64]; snprintf(b, sizeof(b), f, v); s_text.push_back(new std::string(b)); return s_text.back()->c_str(); }
static void Add(const char* name, int page, size_t off, bool dec, bool restart, std::vector<float> v, std::vector<const char*> n) { s_defs.push_back({name, page, off, dec, restart, v, n}); }
#define I(f) offsetof(Settings, f), false
#define F(f) offsetof(Settings, f), true
static void OnOff(const char* name, int page, size_t off, bool dec, bool restart = false) { Add(name, page, off, dec, restart, {0, 1}, {"Off", "On"}); }
static void Steps(const char* name, int page, size_t off, bool dec, float a, float b, float st, const char* fmt, double mul, bool restart = false) {
    std::vector<float> v; std::vector<const char*> n;
    for (int i = 0; a + i * st <= b + st * 0.01f; ++i) { v.push_back(a + i * st); n.push_back(Text(fmt, (a + i * st) * mul)); }
    Add(name, page, off, dec, restart, v, n);
}
static std::vector<std::pair<int, int>> s_sizes;                  // Resolution: the choices (0, 0: the screen's own)
static int s_sizePick = 0, s_lookPick = 0;                        // two entries that stand for more than one setting
static const size_t kSize = (size_t)-1, kLook = (size_t)-2, kCalibrate = (size_t)-3;
static void Build() {
    if (!s_defs.empty()) return;
    const std::vector<float> three = {0, 1, 2}; const std::vector<const char*> dist = {"Original", "Far", "Farthest"};
    // Graphics
    { s_sizes.push_back({0, 0}); std::vector<const char*> n = {"Screen"};
      DEVMODEW dm = {}; dm.dmSize = sizeof(dm);
      for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &dm); ++i) { std::pair<int, int> p((int)dm.dmPelsWidth, (int)dm.dmPelsHeight); if (p.first >= 1024 && p.second >= 600 && std::find(s_sizes.begin(), s_sizes.end(), p) == s_sizes.end()) s_sizes.push_back(p); }
      std::pair<int, int> own(g_cfg.width, g_cfg.height); if (own.first > 0 && std::find(s_sizes.begin(), s_sizes.end(), own) == s_sizes.end()) s_sizes.push_back(own);
      std::sort(s_sizes.begin() + 1, s_sizes.end(), [](auto& a, auto& b) { return a.first * a.second != b.first * b.second ? a.first * a.second < b.first * b.second : a < b; });
      std::vector<float> v = {0};
      for (size_t i = 1; i < s_sizes.size(); ++i) { char b[32]; snprintf(b, sizeof(b), "%dx%d", s_sizes[i].first, s_sizes[i].second); s_text.push_back(new std::string(b)); n.push_back(s_text.back()->c_str()); v.push_back((float)i); }
      Add("Resolution", PG_GRAPHICS, kSize, false, true, v, n); }
    Add("Display Mode", PG_GRAPHICS, I(displayMode), true, three, {"Fullscreen", "Borderless", "Windowed"});
    Add("Aspect Ratio", PG_GRAPHICS, I(aspect), true, {0, 1, 2, 3, 4, 5}, {"Screen", "4:3", "16:10", "16:9", "21:9", "32:9"});
    Add("Render Scale", PG_GRAPHICS, I(renderScale), true, {50, 60, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200}, {"50%", "60%", "67%", "75%", "80%", "90%", "100%", "110%", "125%", "150%", "175%", "200%"});
    Add("Renderer", PG_GRAPHICS, I(renderer), true, {0, 1}, {"Vulkan", "DirectX 9"});
    OnOff("V-Sync", PG_GRAPHICS, I(vsync), true);
    Add("Frame Rate Limit", PG_GRAPHICS, I(fpsCap), false, {0, 30, 40, 60, 72, 75, 90, 100, 120, 144, 165, 180, 200, 240, 360, 1000}, {"Screen", "30", "40", "60", "72", "75", "90", "100", "120", "144", "165", "180", "200", "240", "360", "None"});
    Add("Anti-Aliasing", PG_GRAPHICS, I(aaMode), false, {0, 9, 10, 11, 1, 6, 2, 3, 4, 5, 7, 8}, {"Off", "MSAA 2x", "MSAA 4x", "MSAA 8x", "FXAA", "FXAA Ultra", "SMAA Low", "SMAA Medium", "SMAA High", "SMAA Ultra", "SMAA T2x", "TAA"});
    OnOff("MSAA Transparency", PG_GRAPHICS, I(msaaAlpha), true); OnOff("MSAA Water", PG_GRAPHICS, I(msaaWater), true);
    Steps("TAA Sharpness", PG_GRAPHICS, F(taaSharp), 0.f, 1.f, 0.1f, "%.0f%%", 100);
    OnOff("TAA: SMAA Assist", PG_GRAPHICS, I(taaSmaa));
    Add("Texture Filter", PG_GRAPHICS, I(aniso), true, {1, 2, 4, 8, 16}, {"Trilinear", "2x", "4x", "8x", "16x"});
    OnOff("Show Frame Rate", PG_GRAPHICS, I(showFps));
    Add("Overall Look", PG_GRAPHICS, kLook, false, false, three, {"Original", "Improved", "Custom"});
    // Detail
    const std::vector<const char*> full = {"Original", "Far", "Maximum"};
    Add("Objects", PG_DETAIL, I(distObjects), false, three, full); Add("Characters", PG_DETAIL, I(distActors), false, three, full); Add("Items", PG_DETAIL, I(distItems), false, three, full);
    Add("Land", PG_DETAIL, I(distLand), false, three, full); Add("Trees", PG_DETAIL, I(distTrees), false, three, full); Add("Grass", PG_DETAIL, I(distGrass), false, three, full);
    Add("Lights", PG_DETAIL, I(distLights), false, three, full);
    Add("Grass Density", PG_DETAIL, I(grassDensity), false, three, {"Original", "Dense", "Densest"});
    Add("Bullet Holes, Blood", PG_DETAIL, I(decals), false, three, {"Original", "More", "Most"});
    Add("Water", PG_DETAIL, I(water), true, {0, 1}, {"Original", "High"});
    // Shadows
    OnOff("Shadows", PG_SHADOWS, I(shadows));
    Add("Shadow Detail", PG_SHADOWS, I(shadowRes), true, {512, 1024, 2048, 4096}, {"512", "1024", "2048", "4096"});
    Add("Shadow Edges", PG_SHADOWS, I(shadowSoft), false, {0, 1}, {"Original", "Smooth"});
    Add("Shadow Distance", PG_SHADOWS, I(shadowDist), false, three, dist);
    Add("Shadow Count", PG_SHADOWS, I(shadowCount), false, three, {"Original", "More", "Most"});
    OnOff("Self-Shadows", PG_SHADOWS, I(selfShadow));
    OnOff("Tree Shadows", PG_SHADOWS, I(canopy), true);
    Add("Ambient Occlusion", PG_SHADOWS, I(ao), false, three, {"Off", "Medium", "High"});
    Steps("Occlusion Strength", PG_SHADOWS, F(aoStrength), 0.25f, 2.f, 0.25f, "%.0f%%", 100);
    // Effects
    OnOff("Motion Blur", PG_EFFECTS, I(motionBlur)); OnOff("Depth of Field", PG_EFFECTS, I(dof)); OnOff("Hit Blur", PG_EFFECTS, I(radialBlur)); OnOff("Drink/Rad Blur", PG_EFFECTS, I(drinkBlur)); OnOff("Bloom", PG_EFFECTS, I(bloom));
    { std::vector<float> v; std::vector<const char*> n; for (int i = 0; i <= 10; ++i) { v.push_back(i * 0.1f); n.push_back(i ? Text("%.0f%%", i * 10) : "Off"); }
      Add("Soft Highlights", PG_EFFECTS, F(highlights), false, v, n); Add("Surface Shine", PG_EFFECTS, F(shine), false, v, n); }
    OnOff("Eye Adaptation", PG_EFFECTS, I(eyeAdapt)); OnOff("Color Tint", PG_EFFECTS, I(tint)); OnOff("Color Grading", PG_EFFECTS, I(colorGrade)); OnOff("Fog Outdoors", PG_EFFECTS, I(fog)); OnOff("Fog Indoors", PG_EFFECTS, I(fogIndoors)); OnOff("Light Shafts", PG_EFFECTS, I(lightShafts)); OnOff("Lamp Glow", PG_EFFECTS, I(lampGlow)); OnOff("Heat Haze", PG_EFFECTS, I(heat));
    OnOff("Sun Glare", PG_EFFECTS, I(sunGlare)); OnOff("Sun Rays", PG_EFFECTS, I(sunbeams)); OnOff("Blood on Screen", PG_EFFECTS, I(screenBlood)); OnOff("Camera Shake", PG_EFFECTS, I(cameraShake)); OnOff("Lighting Fixes", PG_EFFECTS, I(fixLight));
    // Picture
    Steps("Sharpening", PG_PICTURE, F(sharpen), 0.f, 1.f, 0.1f, "%.0f%%", 100);
    OnOff("Vignette", PG_PICTURE, I(vignetteOn)); OnOff("Film Grain", PG_PICTURE, I(grainOn)); OnOff("Chromatic Aberr.", PG_PICTURE, I(chromaOn));
    OnOff("Halo Glow", PG_PICTURE, I(halo)); OnOff("Lens Flare", PG_PICTURE, I(flare)); OnOff("Lens Dirt", PG_PICTURE, I(lensDirt)); OnOff("Lens Distortion", PG_PICTURE, I(lensBend));
    Steps("Contrast", PG_PICTURE, F(contrast), 0.7f, 1.3f, 0.05f, "%.0f%%", 100); Steps("Saturation", PG_PICTURE, F(saturation), 0.f, 1.6f, 0.1f, "%.0f%%", 100);
    Steps("Vibrance", PG_PICTURE, F(vibrance), 0.f, 1.f, 0.1f, "%.0f%%", 100); Steps("Gamma", PG_PICTURE, F(gamma), 0.7f, 1.4f, 0.05f, "%.2f", 1); Steps("Warmth", PG_PICTURE, F(temperature), -0.5f, 0.5f, 0.1f, "%+.0f", 10);
    OnOff("Dithering", PG_PICTURE, I(dither));
    // Camera
    Steps("Field of View", PG_CAMERA, F(fov), 65.f, 120.f, 5.f, "%.0f", 1);
    Steps("Weapon FOV", PG_CAMERA, F(fovWeapon), 45.f, 90.f, 5.f, "%.0f", 1);
    Steps("Pip-Boy FOV", PG_CAMERA, F(fovPipboy), 41.f, 80.f, 3.f, "%.0f", 1);
    OnOff("Head Bob", PG_CAMERA, I(headBob)); OnOff("Weapon Sway", PG_CAMERA, I(weaponSway));
    OnOff("Idle Camera", PG_CAMERA, I(idleCamera));
    Add("Wide Screen HUD", PG_CAMERA, I(hudEdges), true, {0, 1}, {"Centered", "Edges"});
    OnOff("Skip Title Cards", PG_CAMERA, I(skipIntro)); OnOff("Skip Launcher", PG_CAMERA, I(skipLauncher)); OnOff("Save Backups", PG_CAMERA, I(saveBackups)); OnOff("Crash Guard", PG_CAMERA, I(crashGuard));
    OnOff("Mouse Acceleration", PG_CAMERA, I(mouseAccel), true);
    OnOff("Full Radio Volume", 0x20, I(fixAudio));                 // on the game's own Audio page
    // Gameplay
    { const std::vector<float> k = {0, 0x38, 0x2a, 0x1d, 0x2e, 0x2d, 0x22, 0x23, 0x30, 0x31, 0x19, 0x25, 0x40, 0x41, 0x42, 0x44, 0x57, 0x103, 0x104};
      const std::vector<const char*> n = {"Off", "Left Alt", "Left Shift", "Left Ctrl", "C", "X", "G", "H", "B", "N", "P", "K", "F6", "F7", "F8", "F10", "F11", "Mouse 4", "Mouse 5"};
      Add("Sprint", PG_PLAY, I(sprint), false, three, {"Off", "Uses AP", "Free"}); Add("Sprint Key", PG_PLAY, I(sprintKey), false, k, n);
      Steps("Sprint Speed", PG_PLAY, F(sprintSpeed), 1.2f, 1.8f, 0.1f, "%.0f%%", 100); OnOff("Controller Sprint", PG_PLAY, I(padSprint));
      OnOff("Loot List", PG_PLAY, I(lootList)); Add("Photo Mode", PG_PLAY, I(photoKey), false, k, n); Add("Last Weapon", PG_PLAY, I(weaponKey), false, k, n);
      Add("Timed Autosave", PG_PLAY, I(autosave), false, {0, 5, 10, 15, 20, 30}, {"Off", "5 min", "10 min", "15 min", "20 min", "30 min"});
      Add("Third Person View", PG_PLAY, I(shoulder), false, {0, 1, 2, 3}, {"Original", "Centered", "Right", "Left"}); OnOff("Hit Marker", PG_PLAY, I(hitMarker)); }
    OnOff("Update Check", PG_PLAY, I(updateCheck));
    // Controller
    Add("Button Pictures", PG_PAD, I(padStyle), false, {0, 1, 2, 3}, {"Automatic", "Xbox", "PlayStation", "Nintendo"});
    OnOff("Follow Last Used", PG_PAD, I(padAuto));
    Steps("Look Speed X", PG_PAD, F(camSensX), 0.2f, 3.f, 0.1f, "%.0f%%", 100); Steps("Look Speed Y", PG_PAD, F(camSensY), 0.2f, 3.f, 0.1f, "%.0f%%", 100);
    Add("Stick Response", PG_PAD, F(stickCurve), false, {0.7f, 1.f, 1.5f, 2.f, 2.5f}, {"Quick", "Original", "Soft", "Softer", "Softest"});
    Add("Dead Zone Left", PG_PAD, F(deadzoneL), false, {0, 0.05f, 0.08f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f}, {"Original", "5%", "8%", "10%", "15%", "20%", "25%", "30%"});
    Add("Dead Zone Right", PG_PAD, F(deadzoneR), false, {0, 0.05f, 0.08f, 0.1f, 0.15f, 0.2f, 0.25f, 0.3f}, {"Original", "5%", "8%", "10%", "15%", "20%", "25%", "30%"});
    OnOff("Invert Look X", PG_PAD, I(invertX)); OnOff("Invert Look Y", PG_PAD, I(invertY));
    Add("Gyro Aiming", PG_PAD, I(gyro), false, three, {"Off", "While Aiming", "Always On"}); Steps("Gyro Sensitivity", PG_PAD, F(gyroSpeed), 0.25f, 6.f, 0.25f, "%.2f", 1);
    Add("Gyro Space", PG_PAD, I(gyroSpace), false, {0, 1, 2, 3}, {"Player Space", "World Space", "Local Yaw", "Local Roll"}); Add("Gyro Calibration", PG_PAD, kCalibrate, false, false, {0, 1}, {"Automatic", "Calibrate Now"});
    Steps("Vibration", PG_PAD, F(vibration), 0.f, 1.5f, 0.1f, "%.0f%%", 100);
    OnOff("Swap A and B", PG_PAD, I(swapAB)); OnOff("PlayStation, Switch", PG_PAD, I(padExtra), true);
}

// ------------------------------------------------------------------ reading and applying
static std::vector<std::pair<UserOption*, int>> s_live;           // the entries that exist now, and their settings
static bool s_touched = false, s_changed = false, s_later = false; static int s_page = 0; static DWORD s_changedAt = 0;
static float Get(const Def& d) {
    if (d.off == kSize) { for (size_t i = 0; i < s_sizes.size(); ++i) if (s_sizes[i] == std::make_pair(g_cfg.width, g_cfg.height)) return (float)i; return 0; }
    if (d.off == kLook) return (float)SettingsLookNow(); if (d.off == kCalibrate) return 0;
    const char* p = (const char*)&g_cfg + d.off; return d.dec ? *(const float*)p : (float)*(const int*)p;
}
void GyroCalibrate(); extern int g_calibrating; static bool s_calibrating = false;
static void Put(const Def& d, float v) {
    if (d.off == kSize) { const auto& s = s_sizes[std::min((size_t)v, s_sizes.size() - 1)]; g_cfg.width = s.first; g_cfg.height = s.second; return; }
    if (d.off == kLook) { if (v < 1.5f) SettingsLook((int)v); return; } if (d.off == kCalibrate) { if (v > 0.5f) { GyroCalibrate(); s_calibrating = true; } return; }
    char* p = (char*)&g_cfg + d.off; if (d.dec) *(float*)p = v; else *(int*)p = (int)lroundf(v);
}
static int Nearest(const Def& d, float v) { int b = 0; for (size_t i = 1; i < d.v.size(); ++i) if (fabsf(d.v[i] - v) < fabsf(d.v[b] - v) - 1e-4f) b = (int)i; return b; }
static void __cdecl Changed(UserOption* o) {
    const Def* d = nullptr; for (auto& l : s_live) if (l.first == o) d = &s_defs[l.second];
    uint8_t* m = Menu(); if (!d || !m) return;
    if (At<uint32_t>((uint32_t)(uintptr_t)m + 0x1a0) & 0x20) {     // the player changed it (or chose Defaults)
        const int i = std::max(0, std::min(o->value, (int)d->v.size() - 1));
        if (Nearest(*d, Get(*d)) == i && d->off != kLook) return;
        Put(*d, d->v[i]); s_changed = true; s_changedAt = GetTickCount();
        s_touched = true; s_later = false;
        PatchesUpdate();
    } else {
        o->value = Nearest(*d, Get(*d));
        Settings keep = g_cfg, fresh; g_cfg = fresh; o->def = d->off == kLook ? 1 : Nearest(*d, Get(*d)); g_cfg = keep;
    }
}

// ------------------------------------------------------------------ the pages
// The menu's parts are described in Data/Menus/Options/start_menu.xml; the lists get room for the mod's entries here, so
// the file stays the game's (or that of another mod).
static void Trait(void* tile, const char* name, float v) {
    if (!tile) return;
    const int id = ((int (__cdecl*)(const char*, int))0xbecd70)(name, -1);
    ((void (__fastcall*)(void*, void*, int, float, int))0xbee190)(tile, nullptr, id, v, 1);
}
static float TraitOf(void* tile, int id) { return tile ? ((float (__fastcall*)(void*, void*, int))0xbecf40)(tile, nullptr, id) : 0.f; }
static int TraitId(const char* n) { return ((int (__cdecl*)(const char*, int))0xbecd70)(n, -1); }
struct Link { Link* next; Link* prev; void* tile; };              // a menu part's children: a list at +4; its name at +0x20
template <class F> static void Children(void* t, F f) { if (t) for (Link* k = *(Link**)((uint8_t*)t + 4); k; k = k->next) if (k->tile) f(k->tile); }
static void* Child(void* t, const char* name) { void* r = nullptr; Children(t, [&](void* c) { const char* n = *(const char**)((uint8_t*)c + 0x20); if (n && !strcmp(n, name)) r = c; }); return r; }
static void* Part(int id) { uint8_t* m = Menu(); return m ? *(void**)(m + 0x28 + id * 4) : nullptr; }
// How far the arrows stand from the middle of a value (room for the longest one), and how wide the list of pages is (the same
// room before the longest name as after it; the letters bring a little of their own).
float GameTextWidth(int font, const char* t);
static float s_arrows = 108.f, s_listWide = 173.f;
// How wide the mod's pages are: on a narrow screen (4:3) as wide as the game's own, or they would reach into the list of pages.
static float PageWide() { const float w = 960.f * g_aspect; return (w + 640.f) * 0.5f + 5.f <= w - 169.f - s_listWide ? 640.f : 575.f; }
template <class F> static void Rows(F f) { Children(Part(2), f); }
static void (__fastcall* o_FillPage)(void*, void*, uint32_t);
static void __fastcall Hk_FillPage(void* m, void* e, uint32_t page) {
    const bool ours = page >= PG_GRAPHICS;
    Trait(Part(2), "width", ours ? PageWide() : 500.f); Trait(Part(2), "_number_of_visible_items", ours ? std::min(12.f, floorf((940.f - TraitOf(Part(2), TraitId("y"))) / 52.f)) : 9.f);     // as many rows as the screen has room for (the pause menu begins lower)
    o_FillPage(m, e, page);
    void* menu = *(void**)((uint8_t*)m + 4);
    if (ours) { Trait(menu, "_center_x", PageWide() - 73.f - s_arrows); return; }                  // where the values stand: the right arrow ends as far inside the box as the names begin
    // On the game's own pages the words (On, Off, colors) stand 10 to the right of the sliders' middle: under each other they line up.
    const float mid = TraitOf(menu, TraitId("_center_x")); bool sliders = false;
    Rows([&](void* row) { if (void* s = Child(row, "lb_meter_hotrect")) sliders = sliders || TraitOf(s, TraitId("visible")) != 0; });
    if (sliders && mid > 0) Rows([&](void* row) {
        if (void* v = Child(row, "lb_toggle_value")) Trait(v, "_x", mid);
        else if (void* s = Child(row, "lb_meter_hotrect")) if (TraitOf(s, TraitId("visible")) == 0) Trait(row, "user3", 15.f);     // "Action Mapping": its arrow under the sliders' arrows
    });
}
static void ShowPage(int page) {
    uint8_t* m = Menu(); if (!m) return;
    s_page = page;
    ((void (__fastcall*)(void*, void*, int))0x67a7f0)(m + 0xac, nullptr, 0);
    Hk_FillPage(m, nullptr, page);
}
static void (__fastcall* o_MenuMade)(void*, void*, uint32_t, uint32_t);
static double s_pause = 1.3333;
static void LineUp();
static void __fastcall Hk_MenuMade(void* m, void* e, uint32_t a, uint32_t b) {
    s_pause = std::max(1.3333, g_aspect * 0.75);                   // the pause menu's film picture reaches the edges of wider screens too
    Trait(Part(1), "_number_of_visible_items", 12.f); o_MenuMade(m, e, a, b);
    Trait(Part(1), "width", s_listWide); LineUp();
}
template <int P> static void __cdecl Open() { ShowPage(P); }
bool MenuPage(int p) { if (!Menu()) return false; ShowPage(p); return true; }      // (tests)
static bool InGameNow() { uint8_t* m = Menu(); return m && (At<uint32_t>((uint32_t)(uintptr_t)m + 0x1a0) & 1); }
// ------------------------------------------------------------------ settings that need the game started again
// Back in the main menu the game closes and opens again by itself. In a running game it asks first, saves ("RebornRestart",
// always the same file), and the new start loads that save.
static Settings s_started; static int s_saving = 0; static FILETIME s_savedBefore; static DWORD s_saveAt = 0;
static int Msaa(int mode) { return mode >= 9 ? 1 << (mode - 8) : 0; }
static bool NeedsRestart() {
    if (Msaa(g_cfg.aaMode) != Msaa(s_started.aaMode)) return true;
    for (auto& d : s_defs) if (d.restart && d.off != kSize) {
        if ((d.off == offsetof(Settings, msaaAlpha) || d.off == offsetof(Settings, msaaWater)) && !MsaaNow()) continue;
        if (memcmp((char*)&g_cfg + d.off, (char*)&s_started + d.off, 4)) return true;
    }
    return g_cfg.width != s_started.width || g_cfg.height != s_started.height;
}
static std::wstring SavePath() { wchar_t p[MAX_PATH] = L""; SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, p); return std::wstring(p) + L"\\My Games\\Fallout3\\Saves\\RebornRestart.fos"; }
static bool SaveTime(FILETIME* t, DWORD* size) { WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExW(SavePath().c_str(), GetFileExInfoStandard, &a)) { *t = FILETIME{}; *size = 0; return false; } *t = a.ftLastWriteTime; *size = a.nFileSizeLow; return true; }
bool ConsoleRun(const char* line);
static void __cdecl RestartAnswer() {
    const char a = ((char (__cdecl*)())0x619750)(); Log("Restart question: answer %d", a);
    if (a != 1) { s_later = true; return; }
    DWORD n; SaveTime(&s_savedBefore, &n); s_saving = 1; s_saveAt = GetTickCount();
}
static void __cdecl PlainAnswer() { if (((char (__cdecl*)())0x619750)() == 1) RestartGame(); else s_later = true; }
static void Ask(const char* text, void (__cdecl* answer)()) {
    ((uint32_t (__cdecl*)(const char*, void*, void*, void*, int, int, const char*, const char*, int))0x619700)(text, nullptr, nullptr, (void*)answer, 0, 0x17, "Later", "Restart now", 0);
}
static void Restart() {                                          // the player has left the Settings
    if (s_later || s_saving || !NeedsRestart()) return;
    if (InGameNow() || !Menu()) Ask("Some of these changes need the game to start again. It saves your game first and brings you back to this place.", &RestartAnswer);
    else { Log("Settings that need a new start were changed"); RestartGame(); }
}
static void SaveThenRestart() {
    if (!s_saving) return;
    if (s_saving == 1) { s_saving = 2; ConsoleRun("save RebornRestart"); return; }
    FILETIME t; DWORD n; static DWORD size = 0;
    if (SaveTime(&t, &n) && CompareFileTime(&t, &s_savedBefore) && n > 10000 && n == size) {
        if (++s_saving > 20) { SetEnvironmentVariableW(L"F3R_LOAD", L"RebornRestart"); RestartGame(); s_saving = 0; }
        return;
    }
    size = n; if (s_saving > 2) s_saving = 2;
    if (GetTickCount() - s_saveAt > 8000) { s_saving = 0; Log("The save before the new start did not come"); Ask("The game could not be saved now. Restart without saving? Progress since your last save is lost.", &PlainAnswer); }
}
void SaveAndRestart() { DWORD n; SaveTime(&s_savedBefore, &n); s_saveAt = GetTickCount(); s_saving = 1; }      // (debug remote)
// After such a start: the save is loaded as soon as the main menu is there.
static bool s_quick = false;
static void LoadAfterRestart(bool ready) {
    static wchar_t name[64] = L""; static int st = 0;
    if (st == 0) { st = GetEnvironmentVariableW(L"F3R_LOAD", name, 64) ? 1 : 3; SetEnvironmentVariableW(L"F3R_LOAD", nullptr); s_quick = st == 1; }
    if (st == 1 && ready) { st = 2; } else if (st >= 2 && st < 3 && ready) { char c[100]; snprintf(c, sizeof(c), "load %ls", name); Log("Back to the game: %s", c); ConsoleRun(c); st = 3; }
}

static bool Enabled(int list) { uint8_t* m = Menu(); return m && ((char (__fastcall*)(void*))0x67a880)(m + list) != 0; }
static void (__cdecl* o_Back)();
static void __cdecl Hk_Back() {
    const bool leaves = Enabled(0xac) && !Enabled(0xdc) && !Enabled(0x10c);      // from the list of pages back to the menu
    o_Back();
    if (s_page) { s_page = 0; if (s_changed) { s_changed = false; SettingsSave(); } }
    if (leaves && s_touched && !InGameNow()) { s_touched = false; Restart(); }
}
// In a running game the question comes when the pause menu closes: a message would open behind it.
static bool InWorld() { const uint8_t* p = At<uint8_t*>(0x107a104); return p && *(void* const*)(p + 0x3c); }
static void SaveChanges() {
    const bool open = Menu() != nullptr;
    if (s_changed && (!open || GetTickCount() - s_changedAt > 1000)) { s_changed = false; SettingsSave(); }
    if (!open) { s_page = 0; if (s_touched && InWorld()) { s_touched = false; Restart(); } }
    SaveThenRestart();
}
static int Append(uint32_t array, void* e) { const int i = ((int (__fastcall*)(void*, void*))0x5e5350)((void*)(uintptr_t)array, nullptr); At<void**>(array + 4)[i] = e; return i; }
static void* Alloc(int n) { return ((void* (__fastcall*)(void*, void*, int))0x86b930)((void*)0x1090a78, nullptr, n); }
static void (__cdecl* o_BuildLists)();
static void __cdecl Hk_BuildLists() {
    o_BuildLists();
    Build(); s_live.clear(); s_page = 0;
    // the game's own sliders for what the mod's Detail and Shadows pages set
    const uint32_t kOurs[] = {0x67b400, 0x67b530, 0x67b660, 0x679cb0, 0x679dd0, 0x679f10, 0x67a050, 0x67a190, 0x67a2b0};
    // the main menu without "LIVE" and "Downloads": there is nothing behind either of them any more
    Option** op = At<Option**>(0xf6b3ac); const int no = At<int>(0xf6b3b0);
    for (int i = 0; i < no; ++i) if (op[i] && ((uint32_t)(uintptr_t)op[i]->click == 0x679800 || (uint32_t)(uintptr_t)op[i]->click == 0x67f830)) op[i]->page = 0;
    UserOption** u = At<UserOption**>(0xf6b3bc); const int nu = At<int>(0xf6b3c0);
    for (int i = 0; i < nu; ++i) if (u[i]) for (uint32_t k : kOurs) if ((uint32_t)(uintptr_t)u[i]->change == k) u[i]->page = 0;
    static const struct { const char* n; void (__cdecl* f)(); } kPages[] = {{"Graphics", &Open<PG_GRAPHICS>}, {"Detail", &Open<PG_DETAIL>}, {"Shadows", &Open<PG_SHADOWS>}, {"Effects", &Open<PG_EFFECTS>},
        {"Picture", &Open<PG_PICTURE>}, {"Camera", &Open<PG_CAMERA>}, {"Controller", &Open<PG_PAD>}, {"Extras", &Open<PG_PLAY>}};
    for (auto& p : kPages) { Option* o = (Option*)Alloc(sizeof(Option)); if (!o) return; *o = {(void*)0xe07ffc, p.n, p.f, 4}; Append(0xf6b3a8, o); }
    {   // the room for the longest value and for the longest page's name
        float value = 0, name = 0; Option** l = At<Option**>(0xf6b3ac); const int nl = At<int>(0xf6b3b0);
        for (auto& d : s_defs) for (const char* n : d.n) value = std::max(value, GameTextWidth(7, n));
        for (int i = 0; i < nl; ++i) if (l[i] && l[i]->page == 4 && l[i]->name) name = std::max(name, GameTextWidth(7, l[i]->name));
        if (value > 40 && value < 300) s_arrows = ceilf(value * 0.5f) + 9.f;
        if (name > 40 && name < 400) s_listWide = std::max(155.f, ceilf(name) + 36.f);
        Log("Settings menu: longest value %.0f, arrows %.0f; longest page %.0f, list %.0f", value, s_arrows, name, s_listWide);
    }
    for (size_t i = 0; i < s_defs.size(); ++i) {
        const Def& d = s_defs[i];
        UserOption* o = (UserOption*)Alloc(sizeof(UserOption)); if (!o) return;
        ((void* (__cdecl*)(void*, const char*, void*, int, int, int, int, ...))0x67a6c0)(o, d.name, (void*)&Changed, d.page, d.v.size() <= 3 ? 0 : 1, 0, d.page >= PG_GRAPHICS ? (int)s_arrows : 45);
        o->count = (int)d.v.size();                                // the names after the constructor: it takes them one by one
        o->names = (const char**)Alloc(4 * o->count); if (!o->names) { o->count = 0; continue; }
        for (int k = 0; k < o->count; ++k) o->names[k] = d.n[k];
        s_live.push_back({o, (int)i}); Append(0xf6b3b8, o);
    }
}
// The Pip-Boy's pages are made once and kept, for the controller or for the keyboard: whichever was in use then. After a
// change of hands (or a controller plugged in later) the Items page had no "Equip" and "Drop" buttons for the controller:
// the game's note to its menus about the change reaches a function of the Items page that does nothing. The pages are
// made again as soon as the Pip-Boy is closed; on an open Items page the buttons are put right at once.
static void PipBoyPages() {
    static bool again = false;
    uint8_t* inv = At<uint8_t*>(0x1076860); if (!inv || !((void* (__cdecl*)(int))0xbeaf00)(0x3ea)) { again = false; return; }
    void *equip = *(void**)(inv + 0x28 + 6 * 4), *repair = *(void**)(inv + 0x28 + 8 * 4), *root = *(void**)(inv + 4); if (!equip || !repair || !root) return;
    static const int y = ((int (__cdecl*)(const char*, int))0xbecd70)("_y", -1);
    const bool pad = At<uint8_t>(0x1075b28) && !At<uint8_t>(0x1075cac), was = TraitOf(repair, y) > 40.f;
    if (MenuModeNow()) {
        if (pad == was && !again) return;
        again = true;
        const bool ring = ((char (__fastcall*)(void*, void*, uint32_t))0xbecf80)(root, nullptr, At<uint32_t>(0x1076874)) != 0;
        auto put = [](void* t, int id, float v) { if (TraitOf(t, id) != v) ((void (__fastcall*)(void*, void*, int, float, int))0xbee190)(t, nullptr, id, v, 1); };
        put(repair, y, pad ? 94.f : 0.f); put(equip, 0xfa3, pad && !ring ? 1.f : 0.f);
        return;
    }
    if (pad == was && !again) return;
    again = false;
    for (uint32_t make : {0x619a90u, 0x619a60u, 0x619a20u, 0x619980u}) { void* t = ((void* (__cdecl*)())(uintptr_t)make)(); if (t) ((void (__fastcall*)(void*, void*, int, float, int))0xbee190)(t, nullptr, 0xfa3, 0.f, 1); }
    Log("The Pip-Boy's pages are made again for the %s", pad ? "controller" : "keyboard");
}
// "Defaults" and "Back" stand on the rows of the list of pages, which now reaches down beside them, and end where the names of
// the menu's own column end. With a controller its button pictures stand there, and the words to the left of them.
static void LineUp() {
    auto named = [](void* t, const char* n) { const char* is = t ? *(const char**)((uint8_t*)t + 0x20) : nullptr; return is && !strcmp(is, n); };
    void *col = Part(0), *list = Part(1), *def = Part(4), *back = Part(5);
    if (!named(col, "main_container") || !named(list, "settings_container") || !named(def, "main_defaults_button") || !named(back, "main_back_button")) return;
    static const int X = TraitId("x"), Y = TraitId("y"), W = TraitId("width"), X_ = TraitId("_x"), Y_ = TraitId("_y"), V = TraitId("visible");
    auto put = [](void* t, const char* n, int id, float v) { if (fabsf(TraitOf(t, id) - v) > 0.1f) Trait(t, n, v); };
    // The list of pages stands a little further to the left than the game has it, away from "Defaults" and "Back"; on a narrow
    // screen as far to the right as the page beside it needs, up to the menu's own column.
    const float edge = TraitOf(col, X) + TraitOf(col, W), page = (960.f * g_aspect + PageWide()) * 0.5f + 5.f;
    if (edge < 400) return;
    const bool pictures = TraitOf(Child(back, "xbox_button"), V) != 0;                  // a controller's: "Defaults" and "Back" reach further to the left
    put(list, "x", X, std::max(edge - 249.f - s_listWide, std::min(page, edge - (pictures ? 164.f : 139.f) - s_listWide)));
    const float top = TraitOf(list, Y) + 10.f, row = 48.f, own = 890.f;                 // the first name's height; the rows; where the game writes "Back"
    if (top < 100 || top > 700) return;
    const float y = top + row * floorf((own - top) / row + 0.5f) - 12.f;                // (the word begins 12 below its button's edge)
    put(back, "_y", Y_, y); put(def, "_y", Y_, y - row);
    put(def, "_x", X_, edge - (pictures ? 50.f : 6.f));
}
static int s_calm = 0;
// the main menu is there and waits, and no question is open
bool UpdateMenuFree() { return s_calm > 30 && Menu() && !InGameNow() && !((bool (__cdecl*)(int, int))0x61ac60)(0x3e9, 0); }
// Esc goes back in the main menu's Settings too (the game only takes a click on "Back" there).
void NativeMenuFrame() {
    static bool was = false; extern volatile bool g_escHeld; const bool now = g_escHeld;
    if (now && !was) { uint8_t* m = Menu(); if (m && !InGameNow() && !((bool (__cdecl*)(int, int))0x61ac60)(0x3e9, 0)) Hk_Back(); }
    was = now;
    SaveChanges();
    if (g_cfg.fixCrashes) PipBoyPages();
    if (Menu()) LineUp();
    // the title cards before the main menu: on to the last one, as a key press does
    static int cards = 0; uint8_t* load = At<uint8_t*>(0x10769ac);
    int& calm = s_calm; calm = Menu() && !InGameNow() && (!load || !At<uint8_t>(0xf6ae1c)) ? calm + 1 : 0;       // the main menu is there and waits
    LoadAfterRestart(calm > 30);
    if (s_calibrating) {                                                  // Gyro Calibration, Calibrate Now
        bool GyroThere(); static DWORD from = 0; if (!from) from = GetTickCount() | 1;
        if (!GyroThere()) { MenuNote(g_cfg.gyro ? "There is no controller in use that has a gyro" : "Turn Gyro Aiming on first", 5000); s_calibrating = false; from = 0; }
        else if (g_calibrating == 2 || GetTickCount() - from > 8000) { MenuNote(g_calibrating == 2 ? "The gyro is calibrated" : "The gyro could not be calibrated", 4000); g_calibrating = 0; s_calibrating = false; from = 0; }
        else MenuNote("Calibrating the gyro: lay the controller down and leave it still", 1000);
    }
    if ((g_cfg.skipIntro || s_quick) && cards < 40 && At<uint8_t>(0xf6ae1c) && load && Menu() && ++cards % 4 == 0) ((void (__fastcall*)(void*))0x658af0)(load);
}
// "Reset your control mappings?" is answered after its page may have closed (the page closes when the player changes between
// controller and keyboard): the game then went through another list's entries and crashed.
static void (__cdecl* o_ResetControls)();
static void __cdecl Hk_ResetControls() {
    uint8_t* m = Menu();
    if (!m || (At<uint32_t>((uint32_t)(uintptr_t)m + 0x1a0) >> 12 & 1)) { o_ResetControls(); return; }
    if (((char (__cdecl*)())0x619750)() != 1) return;
    void* c = ((void* (__fastcall*)(void*))0x6e4eb0)(At<void*>(0x107a0d4));
    if (c) ((void (__fastcall*)(void*, void*, uint32_t))0xbe8850)(c, nullptr, At<uint32_t>((uint32_t)(uintptr_t)m + 0x1c4));
    At<uint32_t>((uint32_t)(uintptr_t)m + 0x1a0) |= 2;
    Log("Controls reset (their page was closed already)");
}
void NativeMenuInstall() {
    s_started = g_cfg;
    if (g_cfg.fixCrashes) GameCodeHook((void*)0x67d6b0, (void*)&Hk_ResetControls, (void**)&o_ResetControls, "the answer to the controls question");
    GameCodeHook((void*)0x681d60, (void*)&Hk_BuildLists, (void**)&o_BuildLists, "the Settings menu");
    GameCodeHook((void*)0x67f920, (void*)&Hk_FillPage, (void**)&o_FillPage, "a page of the Settings menu");
    GameCodeHook((void*)0x681540, (void*)&Hk_MenuMade, (void**)&o_MenuMade, "the Settings menu's list");
    GameCodeHook((void*)0x6809b0, (void*)&Hk_Back, (void**)&o_Back, "Back in the Settings menu");
    { static const uint8_t was[6] = {0xdd, 0x05, 0x08, 0x63, 0xe0, 0x00}; const double* p = &s_pause; if (!memcmp((void*)0x681ae9, was, 6)) WriteMem((void*)0x681aeb, &p, 4); else Log("The pause menu's picture stays as wide as it is"); }
}
