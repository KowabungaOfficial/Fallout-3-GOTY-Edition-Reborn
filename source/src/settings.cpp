// Settings file (Fallout3Reborn\Fallout3Reborn.ini) and DXVK's configuration
#include "common.h"
#include <stdio.h>
#include <math.h>
#include <algorithm>

Settings g_cfg;

struct Field { const char* section; const char* key; char type; size_t off; };
#define FI(sec, name) { sec, #name, 'i', offsetof(Settings, name) }
#define FF(sec, name) { sec, #name, 'f', offsetof(Settings, name) }
static const Field kFields[] = {
    FI("Display", renderer), FI("Display", width), FI("Display", height), FI("Display", refresh),
    FI("Display", displayMode), FI("Display", aspect), FI("Display", renderScale), FI("Display", vsync), FI("Display", fpsCap),
    FI("Display", showFps), FF("Camera", fov), FF("Camera", fovWeapon), FF("Camera", fovPipboy),
    FI("Camera", idleCamera), FI("Camera", cameraShake), FI("Camera", headBob), FI("Camera", weaponSway), FI("Graphics", aaMode), FI("Graphics", taaSmaa), FI("Graphics", msaaAlpha), FI("Graphics", msaaWater),
    FF("Graphics", taaSharp), FI("Graphics", aniso), FF("Graphics", lodBias), FI("Graphics", distObjects),
    FI("Graphics", distActors), FI("Graphics", distItems), FI("Graphics", distLand), FI("Graphics", distTrees),
    FI("Graphics", distGrass), FI("Graphics", distLights), FI("Graphics", grassDensity),
    FI("Graphics", decals), FI("Graphics", water), FI("Shadows", shadows),
    FI("Shadows", shadowRes), FI("Shadows", shadowCount), FI("Shadows", shadowDist), FI("Shadows", shadowSoft),
    FI("Shadows", canopy), FI("Shadows", ao), FF("Shadows", aoStrength), FI("Shadows", selfShadow), FI("Effects", motionBlur),
    FI("Effects", dof), FI("Effects", bloom), FI("Effects", sunbeams), FI("Effects", heat),
    FI("Effects", radialBlur), FI("Effects", drinkBlur), FI("Effects", colorGrade), FI("Effects", eyeAdapt), FI("Effects", fog), FI("Effects", fogIndoors), FI("Effects", lightShafts), FI("Effects", lampGlow), FI("Effects", tint),
    FI("Effects", sunGlare), FI("Effects", screenBlood), FF("Effects", shine), FF("Effects", highlights), FF("Effects", sharpen),
    FI("Effects", vignetteOn), FI("Effects", chromaOn), FI("Effects", grainOn), FI("Effects", halo), FI("Effects", flare), FI("Effects", lensDirt), FI("Effects", lensBend), FF("Effects", vignette),
    FF("Effects", chroma), FF("Effects", grain), FI("Effects", dither), FF("Effects", brightness),
    FF("Effects", contrast), FF("Effects", saturation), FF("Effects", vibrance), FF("Effects", gamma),
    FF("Effects", temperature), FI("Effects", hudEdges), FI("Controller", padExtra), FI("Controller", padAuto), FI("Controller", padStyle), FI("Controller", gyro), FI("Controller", gyroSpace), FF("Controller", gyroSpeed),
    FF("Controller", deadzoneL), FF("Controller", deadzoneR), FF("Controller", stickCurve), FF("Controller", camSensX),
    FF("Controller", camSensY), FI("Controller", invertX), FI("Controller", invertY), FF("Controller", vibration),
    FI("Controller", swapAB), FI("Controller", mapA), FI("Controller", mapB), FI("Controller", mapX),
    FI("Controller", mapY), FI("Controller", mapLB), FI("Controller", mapRB), FI("Controller", mapLT),
    FI("Controller", mapRT), FI("Controller", mapL3), FI("Controller", mapR3), FI("Gameplay", sprint), FI("Gameplay", sprintKey), FF("Gameplay", sprintSpeed), FI("Gameplay", padSprint), FI("Gameplay", photoKey), FI("Gameplay", weaponKey), FI("Gameplay", lootList), FI("Gameplay", autosave), FI("Gameplay", shoulder), FI("Gameplay", hitMarker),
    FI("Fixes", skipIntro),
    FI("Fixes", skipLauncher), FI("Fixes", saveBackups), FI("Fixes", updateCheck), FI("Fixes", cursorFix), FI("Fixes", mouseAccel), FI("Fixes", dxvkHud),
    FI("Fixes", gpuNvidia), FI("Fixes", frameLatency), FI("Fixes", steadyTime), FI("Fixes", grassSteady), FI("Fixes", fixAudio), FI("Fixes", fixLight), FI("Fixes", fixGrass), FI("Fixes", fixEdges), FI("Fixes", fixSaves), FI("Fixes", fixZip), FI("Fixes", fixData), FI("Fixes", fixFlicker), FI("Fixes", fixCrashes), FI("Fixes", crashGuard),
    FI("Debug", dbgRemote), FI("Debug", dbgPerf), FI("Debug", dbgTaaKeys),
    FI("Debug", dbgFxKeys), FI("Debug", dbgVirtualPad), FI("Debug", dbgPadTest), FI("Debug", dbgPadStyle),
    FI("Debug", dbgGfxProbe), FI("Debug", dbgPassthrough)
};

bool SettingsSet(const char* key, const char* val) {          // one setting by its name in the file (debug remote)
    for (auto& f : kFields) if (!_stricmp(f.key, key)) {
        if (f.type == 'i') *(int*)((char*)&g_cfg + f.off) = atoi(val); else *(float*)((char*)&g_cfg + f.off) = (float)atof(val);
        return true;
    }
    return false;
}

// Debug: with a file test.ini in the mod's folder the game runs with that one, and with the remote; the player's settings are left alone.
static std::wstring IniPath() {
    static int test = -1; const std::wstring t = g_modDir + L"test.ini"; if (test < 0) test = GetFileAttributesW(t.c_str()) != INVALID_FILE_ATTRIBUTES;
    return test ? t : g_modDir + L"Fallout3Reborn.ini";
}
static void DesktopMode(int& w, int& h, int& hz) {
    DEVMODEW dm = {}; dm.dmSize = sizeof(dm);
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm);
    w = dm.dmPelsWidth; h = dm.dmPelsHeight; hz = dm.dmDisplayFrequency;
}

template <class T> static void Keep(T& v, T lo, T hi) { if (!(v >= lo)) v = lo; if (v > hi) v = hi; }
bool g_freshRun = false;                                       // debug: started by the remote's "fresh" command
// The largest picture of the chosen shape that fits: what is left of the screen stays black.
static const int kShapes[6][2] = {{0, 0}, {4, 3}, {16, 10}, {16, 9}, {64, 27}, {32, 9}};
static void Shape(int a, int& w, int& h) {
    if (a < 1 || a > 5) return; const int x = kShapes[a][0], y = kShapes[a][1];
    if ((int64_t)w * y > (int64_t)h * x) w = (int)((int64_t)h * x / y) & ~1; else h = (int)((int64_t)w * y / x) & ~1;
}
void SettingsLoad() {
    std::wstring ini = IniPath();
    if (GetEnvironmentVariableW(L"F3R_FRESH", nullptr, 0)) { SetEnvironmentVariableW(L"F3R_FRESH", nullptr); g_freshRun = true; DeleteFileW(ini.c_str()); }
    bool exists = GetFileAttributesW(ini.c_str()) != INVALID_FILE_ATTRIBUTES;
    Settings s;
    if (exists) {
        wchar_t sec[64], key[64], buf[64];
        for (auto& f : kFields) {
            MultiByteToWideChar(CP_ACP, 0, f.section, -1, sec, 64);
            MultiByteToWideChar(CP_ACP, 0, f.key, -1, key, 64);
            if (!GetPrivateProfileStringW(sec, key, L"", buf, 64, ini.c_str())) continue;
            if (f.type == 'i') *(int*)((char*)&s + f.off) = _wtoi(buf); else *(float*)((char*)&s + f.off) = (float)_wtof(buf);
        }
    }
    Keep(s.renderScale, 50, 200); Keep(s.aaMode, 0, 11); Keep(s.taaSharp, 0.f, 1.f); Keep(s.fov, 50.f, 120.f); Keep(s.fovWeapon, 40.f, 90.f); Keep(s.fovPipboy, 41.f, 80.f);
    Keep(s.displayMode, 0, 2); Keep(s.aspect, 0, 5); Keep(s.gyro, 0, 2); Keep(s.gyroSpace, 0, 3); Keep(s.gyroSpeed, 0.1f, 10.f); Keep(s.shadowRes, 512, 4096); Keep(s.vibration, 0.f, 2.f); Keep(s.fpsCap, 0, 1000); Keep(s.sprintSpeed, 1.1f, 2.f); Keep(s.autosave, 0, 120); Keep(s.shoulder, 0, 3); Keep(s.gyro, 0, 2); Keep(s.gyroSpeed, 0.1f, 20.f); Keep(s.sprint, 0, 2);
    for (int* v : {&s.distObjects, &s.distActors, &s.distItems, &s.distLand, &s.distTrees, &s.distGrass, &s.distLights}) Keep(*v, 0, 2);
    g_cfg = s;
    // the picture: what is shown, and what the game renders at
    int dw, dh, dhz; DesktopMode(dw, dh, dhz);
    g_outW = s.width > 0 ? s.width : dw; g_outH = s.height > 0 ? s.height : dh;
    Shape(s.aspect, g_outW, g_outH);
    g_renderW = std::min(16384, (int)lround(g_outW * s.renderScale / 100.0)) & ~1; g_renderH = std::min(16384, (int)lround(g_outH * s.renderScale / 100.0)) & ~1;
    int show = g_outW, showH = g_outH;
    if (RunDisplayMode() == DM_BORDERLESS) { show = dw; showH = dh; if ((int64_t)dw * g_outH > (int64_t)dh * g_outW + 2 * g_outH) show = (int)((int64_t)dh * g_outW / g_outH); else if ((int64_t)dh * g_outW > (int64_t)dw * g_outH + 2 * g_outW) showH = (int)((int64_t)dw * g_outH / g_outW); }     // (window.cpp)
    g_pictureScaled = g_renderW != show || g_renderH != showH;
    if (!exists) SettingsSave();
}
void SettingsSave() {
    std::wstring ini = IniPath();
    wchar_t sec[64], key[64], buf[64];
    WritePrivateProfileStringW(L"About", L"Mod", L"" F3R_NAME " " F3R_VERSION, ini.c_str());
    WritePrivateProfileStringW(L"About", L"Note", L"Change these in the game: Settings", ini.c_str());
    for (auto& f : kFields) {
        MultiByteToWideChar(CP_ACP, 0, f.section, -1, sec, 64);
        MultiByteToWideChar(CP_ACP, 0, f.key, -1, key, 64);
        if (!strcmp(f.section, "Debug") && *(int*)((char*)&g_cfg + f.off) == 0) { WritePrivateProfileStringW(sec, key, nullptr, ini.c_str()); continue; }
        if (f.type == 'i') swprintf(buf, 64, L"%d", *(int*)((char*)&g_cfg + f.off)); else swprintf(buf, 64, L"%.4f", *(float*)((char*)&g_cfg + f.off));
        WritePrivateProfileStringW(sec, key, buf, ini.c_str());
    }
}

// The whole look at once. 0: as the game draws it at the best of its launcher's settings, nothing of the mod's.
// 1: with the mod's improvements, as the mod comes. Resolution, camera and controls are left alone.
static void Look(Settings& s, int v) {
    Settings d; const bool m = v == 1;
    s.aaMode = m ? d.aaMode : 1; s.taaSmaa = 1; s.taaSharp = d.taaSharp; s.aniso = 16; s.lodBias = 0.f;
    s.distObjects = s.distActors = s.distItems = s.distLand = s.distTrees = s.distGrass = s.distLights = m ? 2 : 0;
    s.grassDensity = m ? d.grassDensity : 0; s.decals = m ? d.decals : 0; s.water = m ? d.water : 0; s.selfShadow = m ? d.selfShadow : 0;
    s.shadows = 1; s.shadowRes = m ? d.shadowRes : 1024; s.shadowCount = m ? d.shadowCount : 0; s.shadowDist = m ? d.shadowDist : 0; s.shadowSoft = m; s.canopy = 1;
    s.ao = m ? d.ao : 0; s.aoStrength = d.aoStrength;
    s.motionBlur = s.dof = s.bloom = s.heat = s.radialBlur = s.drinkBlur = s.colorGrade = s.eyeAdapt = s.fog = s.fogIndoors = s.lightShafts = s.lampGlow = s.tint = s.sunGlare = s.screenBlood = 1; s.sunbeams = 0;
    s.sharpen = 0.f; s.vignetteOn = s.chromaOn = s.grainOn = s.halo = s.flare = s.lensDirt = s.lensBend = 0; s.dither = 1;
    s.brightness = 0.f; s.contrast = s.saturation = s.gamma = 1.f; s.vibrance = s.temperature = 0.f; s.shine = m ? d.shine : 1.f; s.highlights = m ? d.highlights : 0.f;
}
void SettingsLook(int v) { Look(g_cfg, v); }
int SettingsLookNow() {
    for (int v = 0; v < 2; ++v) {
        Settings t = g_cfg; Look(t, v); bool same = true;
        for (auto& f : kFields) if (f.type == 'i' ? *(int*)((char*)&t + f.off) != *(int*)((char*)&g_cfg + f.off) : fabsf(*(float*)((char*)&t + f.off) - *(float*)((char*)&g_cfg + f.off)) > 0.001f) same = false;
        if (same) return v;
    }
    return 2;
}

int g_renderW = 0, g_renderH = 0, g_outW = 0, g_outH = 0;
bool g_pictureScaled = false;
// A picture of another size than the screen's needs a borderless window, so a scale other than 100% runs borderless.
int RunDisplayMode() {
    static int mode = -1;
    if (mode < 0) mode = (g_cfg.renderScale != 100 || g_cfg.aspect) && g_cfg.displayMode == DM_FULLSCREEN ? DM_BORDERLESS : g_cfg.displayMode;
    return mode;
}

void WriteDxvkConf() {
    FILE* f = _wfopen((g_modDir + L"dxvk.conf").c_str(), L"w");
    if (!f) return;
    fprintf(f, "# Written by %s on every start. Change these in the game: Settings.\n", F3R_NAME);
    fprintf(f, "d3d9.samplerAnisotropy = %d\n", g_cfg.aniso >= 2 ? g_cfg.aniso : -1);
    fprintf(f, "d3d9.useD32forD24 = %s\n", g_cfg.fixFlicker ? "True" : "False");      // GeForce cards: depth in floats as well
    fprintf(f, "d3d9.samplerLodBias = %.2f\n", g_cfg.lodBias);
    fprintf(f, "d3d9.maxFrameLatency = %d\n", g_cfg.frameLatency < 1 ? 1 : g_cfg.frameLatency > 3 ? 3 : g_cfg.frameLatency);
    fprintf(f, "d3d9.floatEmulation = Strict\n");
    if (g_cfg.gpuNvidia) fprintf(f, "d3d9.customVendorId = 10de\nd3d9.customDeviceId = 1180\nd3d9.customDeviceDesc = \"NVIDIA GeForce GTX 680\"\n");
    fclose(f);
}
