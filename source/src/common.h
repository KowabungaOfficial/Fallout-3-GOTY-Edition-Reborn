// Fallout 3 GOTY Edition Reborn - shared declarations
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <d3d9.h>
#include <dinput.h>
#include <xinput.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

#define F3R_NAME    "Fallout 3 GOTY Edition Reborn"
#define F3R_VERSION "1.13"
#define F3R_VERSION_W L"1.13"

// ---------------------------------------------------------------- logging
void Log(const char* fmt, ...);

// ---------------------------------------------------------------- paths
extern std::wstring g_gameDir;   // folder that holds Game.exe (with trailing backslash)
extern std::wstring g_modDir;    // g_gameDir + L"Fallout3Reborn\\"
extern bool g_isGame;            // false when loaded by the launcher or another tool

// ---------------------------------------------------------------- settings
enum DisplayMode { DM_FULLSCREEN = 0, DM_BORDERLESS = 1, DM_WINDOWED = 2 };
enum Renderer    { R_VULKAN = 0, R_D3D9 = 1 };

struct Settings {
    // display
    int renderer      = R_VULKAN;
    int width = 0, height = 0;  // 0 = desktop
    int refresh       = 0;     // 0 = highest available
    int displayMode   = DM_BORDERLESS;
    int aspect        = 0;     // the picture's shape: 0 the screen's, 1 4:3, 2 16:10, 3 16:9, 4 21:9, 5 32:9
    int renderScale   = 100;   // percent of the resolution the game renders at (50..200)
    int vsync         = 1;
    int fpsCap        = 0;     // 0 = match refresh rate
    int showFps       = 0;
    // camera
    float fov         = 75.f;  // the world's field of view, as the game counts it (4:3 width; wider screens add to the sides)
    float fovWeapon   = 55.f;  // hands and weapon
    float fovPipboy   = 47.f;  // the arm with the Pip-Boy while it is open
    int   idleCamera  = 1;     // the camera circling the player when nothing is pressed
    int   cameraShake = 1;
    // anti-aliasing (postfx.cpp): 0 off, 1 FXAA, 2..6 FXAA Ultra, 7 Temporal SMAA, 8 TAA, 9 to 11 MSAA 2x / 4x / 8x (the engine's own)
    int   aaMode      = 8;
    int   msaaAlpha   = 1;     // MSAA for leaves, fences, hair too (the launcher's "Transparency Multisampling")
    int   msaaWater   = 1;     // and for the water
    int   taaSmaa     = 1;     // SMAA Ultra where TAA has no history yet
    float taaSharp    = 0.5f;
    int   aniso       = 16;
    float lodBias     = 0.f;
    // distances: 0 the game's Ultra, 1 far, 2 all the engine can
    int   distObjects = 2, distActors = 2, distItems = 2, distLand = 2, distTrees = 2, distGrass = 2, distLights = 2;
    int   grassDensity = 1;    // 0 the game's, 1 denser, 2 densest
    int   decals      = 2;     // 0 the game's, 1 more, 2 many
    int   water       = 1;     // 1 high quality reflections (2048, everything reflected)
    // shadows
    int   shadows     = 1;
    int   shadowRes   = 4096;  // 1024 / 2048 / 4096
    int   shadowCount = 2;     // people with shadows: 0 the game's, 1 more, 2 most
    int   shadowDist  = 2;     // 0 the game's, 1 far, 2 very far
    int   shadowSoft  = 1;     // the mod's smoother filter
    int   canopy      = 1;     // the trees' shadows on the ground
    int   ao          = 2;     // ambient occlusion: 0 off, 1 medium, 2 high
    float aoStrength  = 1.f;
    int   selfShadow  = 1;     // people's shadows fall on themselves
    // the game's effects
    int   motionBlur = 1, dof = 1, bloom = 1, sunbeams = 0, heat = 1, radialBlur = 1, drinkBlur = 1, colorGrade = 1, eyeAdapt = 1, fog = 1, fogIndoors = 1, tint = 1, sunGlare = 1, screenBlood = 1;
    int   lightShafts = 1;     // the shafts of light from windows, lamps and holes in the roof, the game's own
    int   lampGlow    = 1;     // the glow painted around lamps
    // the mod's effects
    float shine       = 0.2f;    // specular light on surfaces, 0 none
    float highlights  = 0.2f;    // 0 to 1: how much what is brighter than white is held back
    float sharpen     = 0.f;
    int   vignetteOn  = 0, chromaOn = 0, grainOn = 0;
    int   halo = 0, flare = 0, lensDirt = 0, lensBend = 0;      // lens.inc
    float vignette    = 0.35f, chroma = 0.3f, grain = 0.25f;
    int   dither      = 1;
    float brightness = 0.f, contrast = 1.f, saturation = 1.f, vibrance = 0.f, gamma = 1.f, temperature = 0.f;
    int   hudEdges    = 1;     // wide screens: the HUD at the screen's edges (0: in the middle 16:9)
    // controller
    int   padExtra    = 1;     // PlayStation / Switch / generic pads through SDL
    int   padAuto     = 1;     // prompts follow what was used last: the pad or keyboard and mouse
    int   gyro        = 0;     // turning the controller turns the view: 0 no, 1 while aiming, 2 always
    int   gyroSpace   = 0;     // which way counts: 0 player space, 1 world space, 2 local yaw, 3 local roll
    float gyroSpeed   = 2.f;   // 1: the view turns as far as the controller
    int   padStyle    = 0;     // button pictures: 0 the pad in use, 1 Xbox, 2 PlayStation, 3 Nintendo
    float deadzoneL = 0.f, deadzoneR = 0.f, stickCurve = 1.f, camSensX = 1.f, camSensY = 1.f;
    int   invertX = 0, invertY = 0;
    float vibration   = 1.f;
    int   swapAB      = 0;
    int   mapA = 0, mapB = 1, mapX = 2, mapY = 3, mapLB = 4, mapRB = 5, mapLT = 6, mapRT = 7, mapL3 = 8, mapR3 = 9;
    // gameplay (play.cpp, loot.cpp); keys: DirectInput's numbers, 0x100 and up are the mouse's buttons
    int   sprint      = 1;     // 0 off, 1 costs action points, 2 costs nothing
    int   sprintKey   = 0x38;  // left Alt
    float sprintSpeed = 1.4f;
    int   padSprint   = 1;     // LB held while running
    int   photoKey    = 0x44;  // F10
    int   weaponKey   = 0x2d;  // X: the weapon before this one
    int   lootList    = 1;     // what is in a container, next to the crosshair
    int   autosave    = 0;     // every so many minutes, 0 off
    int   shoulder    = 0;     // the third-person camera: 0 the game's, 1 in the middle, 2 right, 3 left
    int   hitMarker   = 0;
    // the rest
    int   skipIntro   = 0;     // the title cards at the start
    int   skipLauncher = 1;
    int   headBob = 1, weaponSway = 1;      // 1: as in the game
    int   saveBackups = 1;     // copies of the last five saves
    int   updateCheck = 1;     // a look at GitHub for a newer release at the start (update.cpp)
    int   cursorFix   = 1;     // menus on wide screens: the cursor moves evenly in both directions
    int   mouseAccel  = 0;     // the game's mouse acceleration
    int   dxvkHud     = 0;
    int   gpuNvidia   = 0;     // the game is told it runs on a GeForce (its shaders for those cards)
    int   frameLatency = 1;
    int   grassSteady = 1;     // grass out of sight stays, new grass comes bit by bit (grass.cpp)
    int   steadyTime  = 1;
    int   fixEdges    = 1;     // holes in fences, metal and concrete without black rims (shaders.cpp)
    int   fixGrass    = 1;     // blades of grass whole to their tips (grassart.cpp)
    int   fixAudio    = 1;     // the radio, music and voices from afar at their full loudness
    int   fixLight    = 1;     // sunlight from where the sun is, shine on the first-person weapon, its muzzle flash on the hands
    int   fixSaves    = 1;     // saved games without the lists nobody reads
    int   fixFlicker  = 1;     // Vulkan: the depth of the scene in floats, turned round: exact far away
    int   fixData     = 1;     // mistakes in the game's data (fixes.cpp, records.cpp)
    int   fixZip      = 1;     // a present-day decompressor
    int   fixCrashes  = 1;     // the engine settings that keep it stable on today's processors
    int   crashGuard  = 1;     // the game reads from something that is not there: it goes on instead of crashing (rescue.cpp)
    // debugging ([Debug] in the ini)
    int   dbgRemote = 0, dbgPerf = 0, dbgTaaKeys = 0, dbgFxKeys = 0, dbgVirtualPad = 0, dbgPadTest = 0, dbgPadStyle = 0, dbgGfxProbe = 0, dbgPassthrough = 0;
};

extern Settings g_cfg;
extern bool g_freshRun;
void SettingsLoad();
void SettingsSave();
bool SettingsSet(const char* key, const char* val);
void SettingsLook(int v);                         // 0 the game's own look, 1 with the mod's improvements
int  SettingsLookNow();                           // which of them it is now, 2 neither
void WriteDxvkConf();
extern int g_renderW, g_renderH;   // the size the game renders at (render scale applied)
extern int g_outW, g_outH;         // the size it is shown at
extern bool g_pictureScaled;       // the picture has another size than the window that shows it
int  RunDisplayMode();             // the display mode of this session (a render scale other than 100% needs a window)

// ---------------------------------------------------------------- hooks
void  HooksTogether(bool on);       // hooks made between (true) and (false) go in at (false)
bool  IatHook(HMODULE mod, const char* dll, const char* func, void* hook, void** orig);
void* VtableHook(void* obj, int index, void* hook);
bool  InGameCode(void* p);       // address inside Game.exe's image
bool  CodeHook(void* target, void* detour, void** orig, const char* what);
bool  GameCodeHook(void* target, void* detour, void** orig, const char* what);
bool  ApiHook(const wchar_t* dll, const char* func, void* detour, void** orig);
bool  ApiUnhook(const wchar_t* dll, const char* func);
void  MiscFrame();
void  GfxProbeCompiler(HMODULE d3dcompiler);
void  MenuNote(const char* text, int ms = 3500);
void  GfxProbeDevice(IDirect3DDevice9* dev);
uint8_t* PatternScan(HMODULE mod, const char* pattern, uint8_t* start = nullptr);
bool  WriteMem(void* dst, const void* src, size_t len);

// ---------------------------------------------------------------- engine (engine.cpp)
bool WriteCall(uint32_t at, uint32_t expect, void* to, const char* what);   // a call instruction of the game's, to the mod
void EngineEarly();              // in DllMain: the one call that is changed before the game starts
void EngineInstall();            // before the renderer is made
void EngineApply(bool start);    // the settings to the engine's own (start: also those it reads once)
void PatchesUpdate();            // live settings after a change in the menu
void PatchesFrame();             // once per presented frame: pacing and the frame time for the game
int  TargetFps();
int  AutoFps();
extern volatile bool g_dbgFreeze;
extern float g_aspect;           // the picture's shape
extern int   g_bbW, g_bbH;       // back buffer size
extern volatile LONG g_padStyle; // buttons of the pad the game reads: 0 Xbox, 1 PlayStation, 2 Nintendo
struct Cam { float vp[16]; float view[16]; float proj[16]; float pos[3], org[3]; float zn, zf; bool ok; };
extern Cam g_cam;                // this frame's world camera, without TAA's offset
void PlayInstall(); void PlayFrame(float dt); bool PlayDraws(); void PlayDraw(IDirect3DDevice9* dev, float w, float h); void PlayPicture(IDirect3DDevice9* dev);     // play.cpp
void PlayKeys(uint8_t* k); void PlayMouse(LONG* x, LONG* y, LONG* z, BYTE* b, int n); void PlayPad(XINPUT_GAMEPAD& g); void PlayReport(FILE* f);
bool MenuModeNow();              // a menu is up (the world stands still)
void NativeMenuInstall();        // the pages in the game's Settings
void RecordsReport(FILE* f, bool all); void RecordsClose(); void SavePath(const char* name, char* out); void HandsInstall(); void TurnsInstall(); void TurnBegin(); void TurnEnd(); void TurnsReport(FILE* f); void SavesInstall(); void SavesTick(bool end); extern bool g_dbgOldJump;      // backups of saves
// Controller buttons (input.cpp): the ten buttons that can be given other jobs, in the order A, B, X, Y, LB, RB, LT,
// RT, L3, R3. PadMap(out): for each of the game's buttons, the pad's button that does its job now (Swap A and B
// included). PadMapSet(game, pad): gives the game's button to that pad button (the button that had it takes the old one).
enum { PAD_MAPPED = 10 };
void PadMap(int out[PAD_MAPPED]);
uint64_t PadMapKey();
void PadMapSet(int game, int pad);
void PadMapReset();
void PadMapCommit();
void ShadersInstall(IDirect3DDevice9* dev);
void ShadersPresent(IDirect3DDevice9* dev); void SamplersFull(IDirect3DDevice9* d, bool full); void SamplersReset();
extern bool g_turned;                                          // the scene's depth is kept turned round, 1 near and 0 far (shaders.cpp)
void TurnedCamera(IDirect3DDevice9* d, const float* fr);       // a camera for the scene: frustum (.., near, far, flat)
void PostFxCaptureStart(bool plain = false);
void PostFxCapture(IDirect3DDevice9* dev);
void PostFxAaNow(IDirect3DDevice9* dev);        // the world is drawn, the HUD is not: anti-aliasing and the mod's effects
void PostFxAaPresent(IDirect3DDevice9* dev);
void AaCaptureDepth(IDirect3DTexture9* t, UINT w, UINT h, float u, float v);
bool AaJitter(float* jx, float* jy);            // this frame's offset for world draws (clip space)
int  MsaaNow();                                 // the engine's anti-aliasing of this session: 0, 2, 4 or 8
inline bool TaaOn() { return g_cfg.aaMode == 8 && !MsaaNow(); }
bool ShadersWorldCamera(float* vp16);           // the world camera (rows c0..c3)
extern int g_taaRef, g_tsDbg;
extern bool g_aaDone;
extern volatile bool g_modDraw;  // the mod draws its own pass in the game's frame: hooks pass calls on
void PresentReturned();

// debug (remote "rec", postfx.cpp): TAA's inputs, frame by frame, with the true picture of each moment
struct TaaRec { bool on; int x, y, w, h, frames, refs, frame, phase; float step; FILE* f; }; extern TaaRec g_rec;
extern volatile float g_dbgStep;

// ---------------------------------------------------------------- d3d
IDirect3D9* WINAPI RealCreate9(UINT sdk);
void HookD3D9(IDirect3D9* d3d);
void RendererInit(IDirect3DDevice9* dev, HWND hwnd);
void RendererFrame(IDirect3DDevice9* dev);
void RendererLost();
void RendererReset(IDirect3DDevice9* dev);
extern HWND g_hwnd;
bool ReadMem(uint32_t a, void* o, size_t n);      // false when that memory is not there
extern bool g_usingDxvk;
extern const char* g_rendererNote;

// ---------------------------------------------------------------- input
void InputInstall();
void InputFrame();               // once a frame from Present
std::string InputDescribePads();
extern volatile DWORD g_lastPadKey;
extern int g_sdlTest;

// ---------------------------------------------------------------- the rest
void WindowInstall();
void DiagInstall();
void RestartGame();
void RemoteStart();
void RemoteFrame(IDirect3DDevice9* dev);
bool RemotePad(XINPUT_GAMEPAD& g);
void MenuInit(IDirect3DDevice9* dev, HWND hwnd);  // the FPS counter
void MenuDraw(IDirect3DDevice9* dev);
void MenuLost();
void MenuReset();
void PostFxLost();
extern std::string g_pfxError;

// ---------------------------------------------------------------- perf probe (debug, dbgPerf=1; perf.cpp)
enum PerfCat { PF_DRAWMOD, PF_DRAW, PF_BIND, PF_TEXCREATE, PF_TEXHASH, PF_SHADER, PF_PRESENT, PF_FRAMEWORK, PF_BUFLOCK, PF_TEXLOCK,
               PF_BUFCREATE, PF_PACE, PF_N };
extern volatile LONG g_perfOn;
int64_t PerfNow();
void PerfAdd(int cat, int64_t ticks, int64_t bytes = 0);
struct PerfScope {
    int c; int64_t t0, b;
    explicit PerfScope(int cat, int64_t bytes = 0) : c(cat), t0(g_perfOn ? PerfNow() : 0), b(bytes) {}
    ~PerfScope() { if (t0) PerfAdd(c, PerfNow() - t0, b); }
};
void PerfInit();
void PerfFrame();
void PerfHookDevice(IDirect3DDevice9* dev);
