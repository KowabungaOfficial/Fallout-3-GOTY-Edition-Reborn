// The Gameplay page: sprint, photo mode, loot list and the like
#pragma once
#include "common.h"
#include "imgui.h"
// gfont.cpp
bool  GameFontReady(IDirect3DDevice9* dev, int font);
float GameFontHeight(int font);
float GameTextWidth(int font, const char* t);
void  GameText(ImDrawList* dl, int font, float x, float y, float scale, ImU32 color, const char* t);
bool  GameColor(int id, float* rgb);
ImU32 HudColor(float a, float bright = 1.f);
// play.cpp
uint8_t* Player();
bool  InPlay();                          // in the world, nothing open
bool  InFight(); bool WeaponOut();
bool  PhotoOn();
int   GameAction(int action, int kind);  // the game's own control, whatever key it is on: 0 held, 1 pressed, 2 released
bool  PadPlays();
bool  InputPoll(XINPUT_STATE& st);        // input.cpp
bool  GyroTake(float* turned);            // how far the controller was turned since the last time: to the left, up
// loot.cpp
void  LootFrame(float dt);
bool  LootTakesAction(int action);       // the list needs this control: the game does not get it
bool  LootTakesWheel(int clicks);
void  LootPad(XINPUT_GAMEPAD& g);
bool  LootDraws();
void  LootDraw(IDirect3DDevice9* dev, ImDrawList* dl, float w, float h);
void  LootReport(FILE* f);
void  LootInstall();
