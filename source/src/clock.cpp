// Time that is added up. The engine adds each frame's time to clocks kept in floats, whose steps get coarser the larger they
// are. At 30 frames a second nobody noticed; at 240 a frame's time gets lost in the rounding.
//  - GameDaysPassed (0x6E28B0) is in the saved game. At 240 frames a second it ran a third too fast from day 8 and stood still
//    from day 32 on (at 120 from day 64, at 60 from day 128), except while waiting, sleeping and travelling. 135 scripts of the
//    game, the shops' stock and the places that fill up again go by it.
//  - The world's animations (0x437290), fights (0x7A74A0) and picture effects (0x6EA9B0) have clocks that start with the
//    program: some hours in, they went up to an eighth too fast or too slow, and in the end twice as fast or not at all.
// The sums are kept in doubles here, and the engine's floats get them rounded.
#include "common.h"
#include <algorithm>
#include <math.h>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
extern bool g_dbgOldFixes; extern float g_dt; bool WriteCall(uint32_t at, uint32_t expect, void* to, const char* what);
namespace {
struct Sum { double d = 0; float seen = -1.f; };                         // the exact sum, and the float the engine has for it
double From(Sum& s, float v) { if (v != s.seen) s.d = v; return s.d; }   // set from outside: a saved game, a script
struct Global { uint8_t head[0x24]; float value; };
struct Calendar { Global *year, *month, *day, *hour, *days, *scale; int count; };
Sum s_hour, s_days, s_world, s_fight, s_image;
void (__fastcall* o_Calendar)(Calendar*, void*, float);
void __fastcall Hk_Calendar(Calendar* c, void* e, float dt) {
    if (g_dbgOldFixes || !c->hour || !c->days || !c->scale) { o_Calendar(c, e, dt); return; }
    const double step = (double)c->scale->value * dt / 3600.0; double h = From(s_hour, c->hour->value) + step; const double d = From(s_days, c->days->value) + step / 24.0;
    if ((float)(c->hour->value + (float)step) > 24.f) {                  // midnight: the engine turns the page
        o_Calendar(c, e, dt); do h -= 24.0; while (h > 24.0); if (h < 0) h = 0;
    }
    s_hour.d = h; s_days.d = d; c->hour->value = s_hour.seen = (float)h; c->days->value = s_days.seen = (float)d;
}
// before the engine adds delta to v: v becomes what it has to be for the sum to come out right
void Before(Sum& s, float& v, double delta) { From(s, v); s.d += delta; v = (float)(s.d - delta); }
void (__fastcall* o_World)(void*, void*, float); void (__fastcall* o_Fight)(void*, void*, int); void (__stdcall* o_Image)(int);
void __fastcall Hk_World(void* t, void* e, float dt) { float& v = At<float>(0x106caf8); if (!g_dbgOldFixes) Before(s_world, v, dt); o_World(t, e, dt); s_world.seen = v; }
void __fastcall Hk_Fight(void* m, void* e, int paused) { float& v = At<float>(0x108cba0); if (!g_dbgOldFixes && !(paused & 0xff)) Before(s_fight, v, At<float>(0x1090bac)); o_Fight(m, e, paused); s_fight.seen = v; }
void __stdcall Hk_Image(int on) { float& v = At<float>(0x1070bfc); if (!g_dbgOldFixes && (on & 0xff)) Before(s_image, v, At<float>(0x1090bac)); o_Image(on); s_image.seen = v; }

// People on patrol far away are moved along their way for the time that has passed since they were last looked at (0x74FF20),
// one stop after the other. That time is reckoned from the game's clock: with a slow one (timescale 1) a day is 24 hours of
// walking for everybody, 100000 moves in a row, and with timescale 0 it never ended and took all memory. Half an hour of
// walking is enough to be anywhere on a round.
float __fastcall Hk_PatrolTime(void* p, void*, void* actor) { const float t = ((float (__thiscall*)(void*, void*))0x749cc0)(p, actor); return g_dbgOldFixes ? t : t < 1800.f ? t : 1800.f; }

// Blood that sprays from a wound falls in drops, one a frame until all have fallen (0x46BFF0): at 240 frames a second they
// all fell at once, on one spot. 60 times a second now, at any frame rate.
void (__fastcall* o_Drops)(void*);
void __fastcall Hk_Drops(void* m) { static float t = 0; t += g_dt; if (!g_dbgOldFixes && t < 1.f / 62.f) return; t = 0; o_Drops(m); }
}
void ClockInstall() {
    GameCodeHook((void*)0x6e28b0, (void*)&Hk_Calendar, (void**)&o_Calendar, "the calendar");
    GameCodeHook((void*)0x437290, (void*)&Hk_World, (void**)&o_World, "the world's clock");
    GameCodeHook((void*)0x7a74a0, (void*)&Hk_Fight, (void**)&o_Fight, "the fights' clock");
    GameCodeHook((void*)0x6ea9b0, (void*)&Hk_Image, (void**)&o_Image, "the picture effects' clock");
    WriteCall(0x74ff66, 0x749cc0, (void*)&Hk_PatrolTime, "Patrols far away");
    GameCodeHook((void*)0x46bff0, (void*)&Hk_Drops, (void**)&o_Drops, "blood drops");
}
// clocks <seconds>: how far each of them goes, against the time on the wall
void ClockReport(FILE* f, int sec) {
    Calendar* c = &At<Calendar>(0x1079f68); LARGE_INTEGER a, b, q; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a);
    const float h = c->hour->value, d = c->days->value, w = At<float>(0x106caf8), g = At<float>(0x108cba0), i = At<float>(0x1070bfc); Sleep(sec * 1000); QueryPerformanceCounter(&b);
    const double t = (double)(b.QuadPart - a.QuadPart) / q.QuadPart, s = c->scale->value; double dh = c->hour->value - h; if (dh < 0) dh += 24;
    fprintf(f, "%.1f s, timescale %.0f: hour %.4f by %.1f%%, days %.5f by %.1f%%, world %.1f by %.1f%%, fights %.1f by %.1f%%, picture %.1f by %.1f%%; day %.0f of month %.0f, %.0f\n", t, s, c->hour->value, 100 * dh * 3600 / (t * s), c->days->value, 100.0 * (c->days->value - d) * 86400 / (t * s),
        w, 100 * (At<float>(0x106caf8) - w) / t, g, 100 * (At<float>(0x108cba0) - g) / t, i, 100 * (At<float>(0x1070bfc) - i) / t, c->day->value, c->month->value, c->year->value);
}
