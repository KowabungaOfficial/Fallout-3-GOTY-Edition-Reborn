// The scene's stages in a frame (scene.cpp): the world is drawn, its depth is cleared, the hands and the weapon are drawn
// in front of it, then the picture's own effects, then the HUD.
#pragma once
#include "common.h"
enum { ST_NONE = 0, ST_WORLD = 1, ST_HANDS = 2, ST_DONE = 3 };
extern int g_stage;
enum { MK_RIGID, MK_BONES, MK_BRANCH, MK_LEAF, MK_GRASS, MK_GRASSB, MK_GRASSE, MK_N, MK_NONE = -1 };      // how a shader places its points (motion.cpp)
struct VsPlace { int16_t mvp = -1, bones = -1, fog = -1, kind = MK_RIGID; bool blend = false, person = false; };    // the registers of a vertex shader that place its mesh
void SceneDepthMade(IDirect3DTexture9* t, UINT w, UINT h);     // the scene's depth buffer (INTZ), null: gone
IDirect3DTexture9* SceneDepthTexture();
bool SceneJitterNow(float* jx, float* jy);                     // the offset the cameras of this frame got
void SceneCamera(IDirect3DDevice9* d, uint8_t* renderer, const float* pos, const float* fr, float jx, float jy);
bool SceneClear(IDirect3DDevice9* d, DWORD flags);             // before each Clear of the game's; true: leave it out
extern bool g_handsNear;                                       // the hands are drawn in the near half of the depth range
void SceneFinish(IDirect3DDevice9* d);                         // before the HUD
void ScenePresent();
void SceneDraws(IDirect3DDevice9* d, int kind, bool person);                 // before each draw of the world's: which part of it comes now
void SceneLost();
void SceneFog(const float* fog);                               // the fog the world is drawn with (near, range, power)
void AaTakePicture(IDirect3DDevice9* d);                       // postfx.cpp: the game's last picture goes into a texture of the mod's
IDirect3DSurface9* AaPictureFor(IDirect3DSurface9* s);
void AaPictureBack(IDirect3DDevice9* d);
bool SceneAoWaits();                                           // the ambient occlusion goes on with the game's last shader
void SceneAoBind(IDirect3DDevice9* d); void SceneAoUnbind(IDirect3DDevice9* d);
extern bool g_mainRt;                                          // the game draws to its scene picture now

struct MotionCall { bool indexed; D3DPRIMITIVETYPE type; INT base; UINT first, count, start, prims; };      // a draw of the game's
void MotionDraw(IDirect3DDevice9* d, const float (*c)[4], const VsPlace& vp, bool hands, const void* vb, const MotionCall& call, const char* name);   // motion.cpp, after each draw of the scene
bool MotionWaits();
void MotionFlush(IDirect3DDevice9* d, IDirect3DTexture9* depth, UINT w, UINT h);      // draw the motion collected up to now
