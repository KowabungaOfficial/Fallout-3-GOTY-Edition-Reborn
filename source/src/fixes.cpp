// Bugs of the engine itself, put right where they are: the sunlight, the light on the first-person weapon, what saved games
// drag along, and the old decompressor. Each was traced in the game's own code.
#include "common.h"
#include <algorithm>
#include <vector>
#include <math.h>
#include <zlib-ng.h>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }

// ------------------------------------------------------------------ the sunlight
// The sun stands at (x, y, z) in the sky; its light should come from there, that is, travel along (-x, -y, -z). The engine
// (0x580876) turns x round but not y: the light comes from the north although the sun is in the south.
static float s_sunY = 0.f; static bool s_sun = false;
static void SunNow() { if (s_sun) s_sunY = g_cfg.fixLight ? -At<float>(0xf5e10c) : At<float>(0xf5e10c); }

// ------------------------------------------------------------------ the first-person weapon
// The hands are drawn near the middle of the world (their real place would cost precision): their place is taken off
// everything. The engine does that to the lights, but not to the eye (0xAFBA40), so their shine is reckoned for an eye far
// away and never shows; and it leaves the lights that hang on the weapon itself (the muzzle's flash) moved twice.
struct Mat16 { float m[16]; };
static void (__stdcall* o_Eye)(uint32_t, const uint8_t*, Mat16);
static const float* HandsOffset() { const uint8_t* s = At<uint8_t*>(0x116efb8); return s ? (const float*)(s + 0x1e4) : nullptr; }
int g_eyeSeen = 0;
static void __stdcall Hk_Eye(uint32_t pass, const uint8_t* x, Mat16 m) {
    const float* o = HandsOffset(); float* eye = &At<float>(0x1170020);
    if (!o || (o[0] == 0.f && o[1] == 0.f && o[2] == 0.f)) { o_Eye(pass, x, m); return; }
    // the hands' camera (0x107BA78) tells where the eye is among the moved things; when it is there already, nothing is left to do
    const uint8_t* cam = At<uint8_t*>(0x107ba78); const float* c = cam ? (const float*)(cam + 0x8c) : nullptr; float now = 0, then = 0;
    for (int k = 0; c && k < 3; ++k) { now += fabsf(eye[k] - c[k]); then += fabsf(eye[k] + o[k] - c[k]); }
    if (g_cfg.dbgRemote && g_eyeSeen++ == 0 && c) Log("Hands: eye %.1f %.1f %.1f offset %.1f %.1f %.1f camera %.1f %.1f %.1f pass %u", eye[0], eye[1], eye[2], o[0], o[1], o[2], c[0], c[1], c[2], pass);
    if (!g_cfg.fixLight || !c || then >= now) { o_Eye(pass, x, m); return; }
    const float was[3] = {eye[0], eye[1], eye[2]};
    for (int k = 0; k < 3; ++k) eye[k] += o[k];
    o_Eye(pass, x, m);
    memcpy(eye, was, 12);
}
static int LightsUnder(uint8_t* n, const float* o, int depth) {
    if (!n || depth > 40) return 0;
    const uint32_t vt = *(uint32_t*)n; int k = 0;
    if (vt == 0xe23624 || vt == 0xe25a7c) {                       // NiPointLight, NiSpotLight
        const uint8_t* p = *(uint8_t**)(n + 0x18); if (!p) return 0;
        // where it hangs: its parent's turn, size and place on its own place. Already put right (the Pip-Boy's light): not there.
        const float *r = (const float*)(p + 0x68), *t = (const float*)(p + 0x8c), *l = (const float*)(n + 0x58), s = *(const float*)(p + 0x98); float* w = (float*)(n + 0x8c); float d = 0;
        for (int a = 0; a < 3; ++a) d += fabsf(w[a] - (t[a] + s * (r[a * 3] * l[0] + r[a * 3 + 1] * l[1] + r[a * 3 + 2] * l[2])));
        if (d > 1.f) return 0;
        for (int a = 0; a < 3; ++a) w[a] -= o[a];
        return 1;
    }
    typedef uint8_t* (__thiscall* IsNode_t)(uint8_t*);
    if (uint8_t* node = ((IsNode_t)(*(void***)n)[3])(n)) {        // the same test as the engine's: a node, or null
        uint8_t** c = *(uint8_t***)(node + 0xa0); const int m = *(uint16_t*)(node + 0xa6);
        for (int i = 0; c && i < m; ++i) k += LightsUnder(c[i], o, depth + 1);
    }
    return k;
}
int g_handLights = 0;
void FixHandLights() {                                            // the hands' camera is set: everything is in its place, nothing is drawn yet
    const float* o = HandsOffset(); uint8_t* player = At<uint8_t*>(0x107a104);
    if (!g_cfg.fixLight || !player || !o || (o[0] == 0.f && o[1] == 0.f && o[2] == 0.f)) return;
    const int n = LightsUnder(*(uint8_t**)(player + 0x5f0), o, 0); if (n) g_handLights += n;
}

// ------------------------------------------------------------------ the Pip-Boy's light on the land
// A piece of land takes three lights, the first three that ever reached it (0xB61670). Near a camp or a street lamp the
// Pip-Boy's light came too late and lit everything but the ground. A light the player carries now always is among the three.
struct LightNode { LightNode *next, *prev; uint8_t* light; };
static void (__fastcall* o_Land)(uint8_t*, void*, uint32_t, uint32_t, short*, uint32_t, uint8_t*, uint32_t, uint32_t); int g_landLights = 0;
static void __fastcall Hk_Land(uint8_t* p, void* e, uint32_t a1, uint32_t a2, short* a3, uint32_t a4, uint8_t* a5, uint32_t a6, uint32_t a7) {
    const uint8_t* player = At<uint8_t*>(0x107a104);
    if (g_cfg.fixLight && player && p) {
        const float* at = (const float*)(player + 0x2c); LightNode* third = nullptr; int k = 0;
        for (LightNode* n = *(LightNode**)(p + 0x60); n && k < 64; n = n->next) {
            const uint8_t* s = n->light; if (!s) break;
            const uint8_t* l = *(const uint8_t* const*)(s + 0xf8); const float* c = (const float*)(l + 0xd4);       // the same lights as the engine's search: on, not a shadow's, not black
            if (*(const short*)(s + 0x110) == 0xff || (l[0x30] & 1) || s[0xec] == 1 || (c[0] == 0.f && c[1] == 0.f && c[2] == 0.f)) continue;
            if (++k == 3) third = n;
            if (k <= 3) continue;
            const float *w = (const float*)(l + 0x8c), x = w[0] - at[0], y = w[1] - at[1], z = w[2] - at[2] - 70.f;
            if (x * x + y * y + z * z < 150.f * 150.f) { std::swap(n->light, third->light); ++g_landLights; break; }
        }
    }
    o_Land(p, e, a1, a2, a3, a4, a5, a6, a7);
}

// ------------------------------------------------------------------ the brightness of short lights
// Lights have a brightness of their own in the game's data (most explosions' is 2, the laser rifle's muzzle flash's 1.2, the
// Gauss rifle's 2.4). Where the engine makes a light it uses it; then the updates of explosions, muzzle flashes and flying
// shots write how far the light has faded (1 to 0) over it. Here the two are multiplied, as with every other light.
bool g_dbgOldFixes = false;                                       // for tests: the fixes of 1.07 off
static float Bright(const uint8_t* base, int at) { const uint8_t* l = base ? *(const uint8_t* const*)(base + at) : nullptr; if (!l || l[4] != 0x1e) return 1.f; const float f = *(const float*)(l + 0xb4); return f > 0.f && f < 20.f ? f : 1.f; }
float g_lightMax[3] = {};                                         // for tests: the brightest of explosions, muzzle flashes, shots
static void Seen(int k, float v) { if (v > g_lightMax[k]) g_lightMax[k] = v; }
static bool NewLight() { return g_cfg.fixLight && !g_dbgOldFixes; }
static void (__fastcall *o_BlastLight)(uint8_t*), (__fastcall *o_FlashLight)(uint8_t*), (__fastcall *o_ShotLight)(uint8_t*);
static void __fastcall Hk_BlastLight(uint8_t* e) { o_BlastLight(e); if (uint8_t* l = *(uint8_t**)(e + 0xbc)) if (NewLight()) *(float*)(l + 0xc4) *= Bright(*(uint8_t**)(e + 0x1c), 0x80); if (uint8_t* l = *(uint8_t**)(e + 0xbc)) Seen(0, *(float*)(l + 0xc4)); }
void FlashOver(uint8_t* m);
static void __fastcall Hk_FlashLight(uint8_t* m) { o_FlashLight(m); FlashOver(m); if (uint8_t* l = *(uint8_t**)(m + 0x10)) if (NewLight()) *(float*)(l + 0xc4) *= Bright(*(uint8_t**)(m + 0x14), 0x74); if (uint8_t* l = *(uint8_t**)(m + 0x10)) Seen(1, *(float*)(l + 0xc4)); }
static void __fastcall Hk_ShotLight(uint8_t* p) { o_ShotLight(p); if (uint8_t* l = *(uint8_t**)(p + 0x10c)) if (NewLight() && (*(uint32_t*)(p + 0xc0) >> 5 & 1)) *(float*)(l + 0xc4) *= Bright(*(uint8_t**)(p + 0x1c), 0x70); if (uint8_t* l = *(uint8_t**)(p + 0x10c)) Seen(2, *(float*)(l + 0xc4)); }

// ------------------------------------------------------------------ repairs
// How much the worn armor protects is worked out once and kept until something about it changes. A repair did not say so: after
// one by a trader the player was as badly protected as before, until he put something on or was hit.
static void (__stdcall *o_Repair)(void*), (__fastcall *o_RepairPaid)(void*, void*, void*);
static void NewRating() { uint8_t* p = At<uint8_t*>(0x107a104); if (p && !g_dbgOldFixes) ((void (__thiscall*)(void*))(*(void***)p)[0x3c0 / 4])(p); }
static void __stdcall Hk_Repair(void* item) { o_Repair(item); NewRating(); }
static void __fastcall Hk_RepairPaid(void* menu, void* e, void* item) { if (!item) return; o_RepairPaid(menu, e, item); NewRating(); }

// A pile on the ground counts to 32,767. More caps or rounds dropped at once came out as a number below zero: whoever picked the
// pile up again had less than before. They fall in several piles now.
static void* (__fastcall* o_Drop)(uint8_t*, void*, void*, void*, int, void*, void*);
static void* __fastcall Hk_Drop(uint8_t* p, void* e, void* what, void* extra, int count, void* at, void* turn) {
    for (int k = 0; count > 32767 && !extra && !g_dbgOldFixes && k < 64; ++k) { o_Drop(p, e, what, extra, 32767, at, turn); count -= 32767; }
    return o_Drop(p, e, what, extra, count, at, turn);
}

// A place that has not been visited for days is made anew: who died there and comes back stands there again, but the pile of ash (or
// goo) he had become stayed on the floor for good, and opening it meant talking to him. Every death by energy weapons left one more.
static uint8_t (__fastcall* o_Expired)(uint8_t*); int g_ashGone = 0;
static uint8_t __fastcall Hk_Expired(uint8_t* cell) {
    const uint8_t r = o_Expired(cell); if (g_dbgOldFixes) return r;
    struct Node { uint8_t* ref; Node* next; }; uint8_t* found[64]; int n = 0; void *ash = At<void*>(0x1071698), *goo = At<void*>(0x107169c);
    for (Node* o = (Node*)(cell + 0xac); o && n < 64; o = o->next) if (uint8_t* p = o->ref) { void* base = *(void**)(p + 0x1c); if (base && (base == ash || base == goo) && !(*(uint32_t*)(p + 8) & 0x20)) found[n++] = p; }
    auto Link = [](uint8_t* p) { return ((uint8_t* (__thiscall*)(void*))0x40c8d0)(p + 0x40); };
    for (int i = 0; i < n; ++i) {
        uint8_t* who = Link(found[i]); if (!who) continue; void** vt = *(void***)who;
        if (!((char (__thiscall*)(void*))vt[0x100 / 4])(who) || ((char (__thiscall*)(void*, int))vt[0x22c / 4])(who, 0)) continue;      // not a person, or dead
        if (Link(who) == found[i]) ((void (__thiscall*)(void*, void*))0x411bd0)(who + 0x40, nullptr);
        ((void (__thiscall*)(void*, void*))0x411bd0)(found[i] + 0x40, nullptr); ((void (__thiscall*)(void*))0x4e7d50)(found[i]); ++g_ashGone;
    }
    return r;
}

// ------------------------------------------------------------------ what went by frames instead of time
// People who bump into each other are turned aside, less with every frame (0.05 each, made for 60 a second).
static long double (__fastcall* o_Aside)(uint8_t*, void*, float, float);
static long double __fastcall Hk_Aside(uint8_t* c, void* e, float turn, float dt) {
    if (g_dbgOldFixes) return o_Aside(c, e, turn, dt);
    float &by = *(float*)(c + 0x3b4), &left = *(float*)(c + 0x3b8);
    if (left <= 0.f) { by = 0.f; return turn; }
    const float now = by, t = std::min(left, dt); left -= dt; by -= 3.f * dt; return (long double)now * t + turn;
}

// ------------------------------------------------------------------ what is loaded first
// Places near the player are to be loaded first. Of the distances to the east and to the north the engine takes the larger one,
// but it compares them with their signs: what lies to the west or south could count as close by. (0x433C10, the last answer kept at 0x106CD5C)
static int (__fastcall* o_Near)(uint8_t*, void*, uint8_t*, const float*);
static int __fastcall Hk_Near(uint8_t* tes, void* e, uint8_t* cell, const float* at) {
    if (g_dbgOldFixes || !cell || (cell[0x24] & 1)) return o_Near(tes, e, cell, at);
    const int x = ((int (__thiscall*)(void*))0x4d3430)(cell), y = ((int (__thiscall*)(void*))0x4d3450)(cell);
    const int cx = at ? (int)lrintf(at[0]) >> 12 : *(int*)(tes + 0x24), cy = at ? (int)lrintf(at[1]) >> 12 : *(int*)(tes + 0x28);
    return std::max(abs(x - cx), abs(y - cy)) <= 1 ? 1 : 3;
}

// ------------------------------------------------------------------ saved games
// Each shot and explosion remembers who caused it, and who saw him at that moment. For the player that list holds everyone
// he ever met, thousands in a long game. Nothing reads it, but it is written into every saved game. For the player it stays
// empty; a game saved before is cleaned when it is loaded.
struct Cause { uint8_t* actor; void* seen; float pos[3]; int id, refs; };
static Cause* (__fastcall* o_CauseNew)(Cause*, void*, uint8_t*); static void (__fastcall* o_CauseLoaded)(Cause*, void*, void*);
int g_causes[3] = {};                                             // debug: made for the player, entries kept out, entries cleaned away
static int Entries(const void* l) { int n = 0; for (auto p = (void* const*)l; p && n < 1000000; p = (void* const*)p[1]) if (p[0]) ++n; return n; }
static void EmptyCause(Cause* c) {
    uint8_t* a = c->actor; float p[3]; memcpy(p, c->pos, 12);
    ((void (__thiscall*)(Cause*))0x5a1eb0)(c);                   // the engine's own: gives the list back and forgets the rest
    c->actor = a; memcpy(c->pos, p, 12);
}
static Cause* __fastcall Hk_CauseNew(Cause* c, void* e, uint8_t* actor) {
    if (!actor || actor != At<uint8_t*>(0x107a104)) return o_CauseNew(c, e, actor);
    if (g_cfg.dbgRemote && !g_cfg.fixSaves) { o_CauseNew(c, e, actor); ++g_causes[0]; g_causes[1] += Entries(c->seen); return c; }
    if (!g_cfg.fixSaves) return o_CauseNew(c, e, actor);
    o_CauseNew(c, e, nullptr); c->actor = actor; memcpy(c->pos, actor + 0x2c, 12); ++g_causes[0]; return c;
}
static void __fastcall Hk_CauseLoaded(Cause* c, void* e, void* file) {
    o_CauseLoaded(c, e, file);
    if (g_cfg.fixSaves && c->seen && c->actor && c->actor == At<uint8_t*>(0x107a104)) { g_causes[2] += Entries(c->seen); EmptyCause(c); }
}

// ------------------------------------------------------------------ the room for grass
// The engine makes room for the grass of one spot once, as much as the density set at that moment needs (0x4FC970). A denser
// one chosen later (Grass Density, while playing) was written beyond it: a crash a few places later. Room for the densest, always.
static void* (__fastcall* o_GrassRoom)(void*);
static void* __fastcall Hk_GrassRoom(void* g) {
    int& size = At<int>(0x1071844); const int was = size;
    if (size > 40) size = 40;
    void* r = o_GrassRoom(g); size = was; return r;
}

// The same with the shadows: places for as many as were set at the start (0xADD8F0), and nobody looks whether there is one
// left when the number is raised (or shadows are turned on) while playing. Places for 16, always; they are small.
static void (__cdecl* o_ShadowRoom)();
static void __cdecl Hk_ShadowRoom() { uint32_t& n = At<uint32_t>(0x116ef5c); if (g_cfg.dbgRemote) Log("Room for shadows: %u", n); if (n < 16) n = 16; o_ShadowRoom(); }

// ------------------------------------------------------------------ a crash
// Looks for a part of a body or a thing by its name (0xAAB350). It asks the list of names that hangs on the thing; that of
// a body which is just being thrown away is empty, and the engine went on without looking (an actor changes his weapon
// while his place is left behind). Then the parts themselves are searched.
static uint8_t* (__cdecl* o_Part)(uint8_t*, const char*, char); int g_partSaved = 0;
static uint8_t* __cdecl Hk_Part(uint8_t* thing, const char* name, char deep) {
    if (thing && name) {
        const uint8_t* names = ((uint8_t* (__thiscall*)(uint8_t*, const void*))0x825200)(thing, (const void*)0x1091f04);
        if (names && !*(void* const*)(names + 0x78)) {
            if (!g_partSaved++) Log("A part (%s) of a thing without its list of names: the game would have crashed here", name);
            if (!deep) return nullptr;
            const char* s = ((const char* (__cdecl*)(const char*))0x8242a0)(name);
            uint8_t* r = ((uint8_t* (__thiscall*)(uint8_t*, const char**))(*(void***)thing)[0x9c / 4])(thing, &s);
            if (s != At<const char*>(0xe207a8)) InterlockedDecrement((volatile LONG*)(s - 8));
            return r;
        }
    }
    return o_Part(thing, name, deep);
}

// A place keeps a list of its things whose scripts run (and one of those that activate others). When a thing goes, it is only taken
// off when it still has a script, and somebody who had it from an item he carried has lost that by then: the game went on running
// the script of a thing whose memory belonged to others already (found by letting 1,800 people come and go).
static void (__fastcall* o_LeaveCell)(uint8_t*, void*, uint8_t*); int g_leftOn = 0;
static void __fastcall Hk_LeaveCell(uint8_t* cell, void* e, uint8_t* ref) {
    o_LeaveCell(cell, e, ref);
    uint8_t* loaded = cell && ref ? *(uint8_t**)(cell + 0xc4) : nullptr; if (!loaded || g_dbgOldFixes) return;
    struct Node { uint8_t* ref; Node* next; };
    for (int at : {0x4c, 0x54}) for (int guard = 0; guard < 8; ++guard) {
        bool there = false; for (const Node* n = (const Node*)(loaded + at); n; n = n->next) if (n->ref == ref) { there = true; break; }
        if (!there) break;
        ((void (__thiscall*)(void*, uint8_t**))0x421610)(loaded + at, &ref);
        if (!g_leftOn++) Log("A thing that is gone was still on its place's list of scripts: taken off");
    }
}
// Somebody is sent away (disabled) while he talks to the player: what he does in a conversation goes on for a moment, but what he
// was doing is gone with him.
static void (__fastcall *o_Talks)(uint8_t*, void*, uint32_t, uint32_t, uint32_t), (__fastcall *o_TalksToo)(uint8_t*, void*, float);
static void __fastcall Hk_Talks(uint8_t* a, void* e, uint32_t x, uint32_t y, uint32_t z) { if (a && *(void**)(a + 0x60)) o_Talks(a, e, x, y, z); }
static void __fastcall Hk_TalksToo(uint8_t* a, void* e, float dt) { if (a && *(void**)(a + 0x60)) o_TalksToo(a, e, dt); }
static void (__fastcall* o_TalkState)(uint8_t*, void*, uint32_t);
static void __fastcall Hk_TalkState(uint8_t* a, void* e, uint32_t on) { if (a && *(void**)(a + 0x60)) o_TalkState(a, e, on); }
static void (__cdecl* o_LastWord)(int, int);
static void __cdecl Hk_LastWord(int a, int keep) {                 // the one who spoke last (0x107AC98) puts his face at rest
    uint8_t*& who = At<uint8_t*>(0x107ac98); if (!who || *(void**)(who + 0x60)) { o_LastWord(a, keep); return; }
    who = nullptr; if (!(keep & 0xff)) At<float>(0x1076144) = At<float>(0xf63264);
}
// Somebody who comes back from the dead has no body for the physics yet, and is moved already (0x768DE6).
static void (__fastcall* o_MoveStill)(void*, void*, void*, int);
static void __fastcall Hk_MoveStill(void* body, void* e, void* how, int player) { if (body) o_MoveStill(body, e, how, player); }
// V.A.T.S. aims at somebody who is gone in that moment (a script takes him away): his place in the list of targets stayed, and his
// picture was drawn all the same, each frame. When he loses his body (0x7D0570) he comes off the list, as a mine does that has gone
// off (0x691300): the next one is aimed at, or V.A.T.S. closes.
static void (__fastcall* o_DrawAim)(uint8_t*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
static void __fastcall Hk_DrawAim(uint8_t* t, void* e, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t f, uint32_t g) {
    void* who = *(void**)(t + 4); if (who && !((void* (__thiscall*)(void*))(*(void***)who)[0x1d0 / 4])(who)) return;
    void TurnBegin(), TurnEnd(); TurnBegin(); o_DrawAim(t, e, a, b, c, d, f, g); TurnEnd();      // (in turns with the loading picture: turns.cpp)
}
// Whoever comes off that list was looked at once more after his place in it had been given back, to see who comes next (0x69137D): with
// two or more aimed at, the engine went on from there through memory that was somebody else's. (Also when a mine is shot in V.A.T.S.)
static void (__cdecl* o_NoTarget)(void*); int g_offList = 0;
static void __cdecl Hk_NoTarget(void* who) {
    if (g_dbgOldFixes) { o_NoTarget(who); return; }
    struct Node { void** it; Node* next; }; Node* const list = (Node*)0x10774a8; auto find = [&] { Node* o = list; while (o && !(o->it && *o->it == who)) o = o->next; return o; };
    for (int k = 0; k < 64 && find(); ++k) {
        void* menu = At<void*>(0x1077448); if (At<void*>(0x108d014) == who && menu) ((void (__thiscall*)(void*, int, void*))(*(void***)menu)[3])(menu, 2, nullptr);      // on to the next one
        if (Node* o = find()) { ((void (__thiscall*)(void*, void*))0x421610)(list, o); ++g_offList; }
        if (!list->it && !list->next && At<void*>(0x1077448)) ((void (__thiscall*)(void*))0x68db00)(At<void*>(0x1077448));
    }
}
static void (__fastcall* o_LoseAim)(void*, void*, void*);
static void __fastcall Hk_LoseAim(void* vats, void* e, void* who) {
    struct Node { void** it; Node* next; }; bool listed = false;
    if (who && GetCurrentThreadId() == GetWindowThreadProcessId(g_hwnd, nullptr)) {
        for (Node* o = (Node*)0x10774a8; o && !listed; o = o->next) listed = o->it && *o->it == who;
        if (listed) ((void (__cdecl*)(void*))0x691300)(who);
        uint8_t* fx = ((uint8_t* (__cdecl*)())0x619e50)(); if (fx && *(void**)(fx + 4) == who) ((void (__thiscall*)(void*, void*, int, int))0x69e4e0)(fx, nullptr, -1, 0);
    }
    o_LoseAim(vats, e, who);
}
// A voice ends because its speaker (a door's intercom, a robot in the wall) is taken away: his mouth is looked for in a body that
// is gone already (0x7675D3).
static void* __fastcall FindInBody(void* body, void*, void* kind) { return body ? ((void* (__thiscall*)(void*, void*))0x825200)(body, kind) : nullptr; }
// A saved game holds each thing that was made while playing with its place: the land it is in, or its room. The engine makes up a place
// that is not in the game's files as somebody goes there, and can forget its land behind him (seen in DLC01Raidertime, The Pitt). A
// pile of ash left there keeps a note of where it belongs (0x4EEB90), but no land, and the engine asked for the number of nothing: a
// crash in every save and autosave from then on (0x6D3856). The place in the note is written now; at loading the engine throws the
// thing away if it does not find it. One without even that is left out. A thing of the game's own files is written without a place
// then, as the engine reads it back.
int g_noPlace = 0;
static bool InMemory(const void* p) { MEMORY_BASIC_INFORMATION m; return VirtualQuery(p, &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)); }
static uint8_t* FormOf(uint32_t id) { return ((uint8_t* (__cdecl*)(uint32_t))0x455190)(id); }
static uint8_t* PlaceOf(uint8_t* ref) {
    uint8_t* c = *(uint8_t**)(ref + 0x3c); if (c) return c;
    c = ((uint8_t* (__thiscall*)(void*))**(void***)(ref + 0x18))(ref + 0x18); return c && InMemory(c + 0xc) && FormOf(*(uint32_t*)(c + 0xc)) == c ? c : nullptr;      // it can be gone itself
}
static void SaveNote(uint8_t* r, const char* what, uint8_t* place) {
    if (g_noPlace++ >= 8) return;
    const uint8_t* base = *(uint8_t**)(r + 0x1c); Log("Saving: %08x (%08x, kind %02x, flags %08x) %s %08x", *(uint32_t*)(r + 0xc), base ? *(const uint32_t*)(base + 0xc) : 0, r[4], *(uint32_t*)(r + 8), what, place ? *(uint32_t*)(place + 0xc) : 0);
}
static uint8_t* __cdecl FormToSave(uint32_t id) {
    uint8_t* r = FormOf(id); if (!r || id < 0xff000000 || !((uint8_t (__cdecl*)(uint32_t))0x4e68c0)(r[4]) || (PlaceOf(r) && *(void**)(r + 0x1c))) return r;
    SaveNote(r, "has no place any more and is left out", nullptr); return g_dbgOldFixes ? r : nullptr;
}
static void* __fastcall WorldToSave(uint8_t* ref) {
    static uint32_t nowhere[16]; void* w = ((void* (__thiscall*)(void*))0x4e8880)(ref);
    if (w || *(void**)(ref + 0x3c)) return w;
    uint8_t* p = PlaceOf(ref); SaveNote(ref, "belongs to", p); return g_dbgOldFixes ? nullptr : p ? (void*)p : nowhere;
}
// While a saved game is read, links between things are still their numbers, until each has had its turn (0x6CF2B0). The player's turn
// shows the line about what he looks at again. A pile of ash there answered with the number of whose it is, taken for him: a crash at
// 0x4E66C0. Nothing is looked at while a game is read.
int g_lineAtLoad = 0;
static void (__cdecl* o_LineAgain)();
static void __cdecl Hk_LineAgain() {
    const uint8_t* s = At<uint8_t*>(0x1079858); if (!s || !(*(const uint32_t*)(s + 0x244) & 8) || g_dbgOldFixes) { o_LineAgain(); return; }
    const uint8_t* hud = At<uint8_t*>(0x10762b4); if (hud && *(void* const*)(hud + 0x188)) { ++g_lineAtLoad; ((void (__cdecl*)(void*, int, int))0x64a130)(nullptr, 0, 0); }
}
// "activate" in the console, for a thing that talks but is nobody: the console wants the name of who offers his services (0x512570).
static const char* __fastcall NameOf(void* ref) { return ref ? ((const char* (__thiscall*)(void*))0x4e9a10)(ref) : "Nobody"; }
// And the window of the conversation asks what he is doing, each frame and once more when it closes. Without an answer it closes now.
__attribute__((naked)) static void AskDoing() { asm("mov 0x60(%eax),%ecx\n test %ecx,%ecx\n jz 1f\n cmpl $0,0x28(%ecx)\n ret\n1: cmp $0,%esp\n ret"); }      // (not zero: he is not near any more)
__attribute__((naked)) static void EndDoing() { asm("mov 0x60(%edi),%ecx\n test %ecx,%ecx\n jz 1f\n mov (%ecx),%edx\n push $0x63d1a2\n ret\n1: push $0x63d1ac\n ret"); }
__attribute__((naked)) static void EndDoing2() { asm("mov 0x60(%esi),%ecx\n test %ecx,%ecx\n jz 1f\n flds 0xf5e8e4\n push $0x63d1b5\n ret\n1: push $0x63d1c3\n ret"); }
static void DialogWindow() {
    static const uint8_t a[7] = {0x8b, 0x48, 0x60, 0x83, 0x79, 0x28, 0x00}, b[5] = {0x8b, 0x4f, 0x60, 0x8b, 0x11}, c[9] = {0x8b, 0x4e, 0x60, 0xd9, 0x05, 0xe4, 0xe8, 0xf5, 0x00};
    if (memcmp((void*)0x63f088, a, 7) || memcmp((void*)0x63d19d, b, 5) || memcmp((void*)0x63d1ac, c, 9)) { Log("The window of a conversation is left alone"); return; }
    auto go = [](uint32_t at, uint8_t op, void* to, int len) { uint8_t p[9]; memset(p, 0x90, 9); p[0] = op; const int32_t d = (int32_t)((uint32_t)(uintptr_t)to - at - 5); memcpy(p + 1, &d, 4); WriteMem((void*)(uintptr_t)at, p, len); };
    go(0x63f088, 0xe8, (void*)&AskDoing, 7); go(0x63d19d, 0xe9, (void*)&EndDoing, 5); go(0x63d1ac, 0xe9, (void*)&EndDoing2, 9);
}
// Somebody whose model has no movements of its own is killed: the engine stops all of them without looking whether there are any.
static void (__fastcall* o_StopAll)(uint8_t*, void*, int);
static void __fastcall Hk_StopAll(uint8_t* m, void* e, int how) { if (m) o_StopAll(m, e, how); }

// People far from the player are kept with less about them than those near (Actor::ChangeProcessLevel, 0x6FB550), by whether the
// cell they stand in is loaded. That was asked about the player too: when he is moved several cells at once (player.setpos), his old
// cell goes while he still stands in it. He was kept like somebody far away then, and the rest of the game, which knows that he never
// is, took what lies behind his shortened data for lists, and gave back memory that belonged to others (a crash within a frame or two).
static uint32_t (__fastcall* o_Level)(uint8_t*); static int s_far = 0;
static uint32_t __fastcall Hk_Level(uint8_t* who) {
    if (who && who == At<uint8_t*>(0x107a104)) { if (const uint8_t* p = *(uint8_t**)(who + 0x60)) if (!*(int*)(p + 0x28)) { const int to = ((int (__thiscall*)(void*))0x766d80)(who); if (to && !s_far++) Log("The player stays with the people near him (the engine wanted level %d)", to); return 1; } }
    return o_Level(who);
}

// ------------------------------------------------------------------ values in the game's data
// Each was found wrong in Fallout3.esm against its own kind; only the wrong value is replaced, so what another mod has
// changed stays as that mod wants it. Weapons: damage type +0x16C (52 fire, 60 energy, 61 electric pulse), critical hit's
// damage +0x17C, its multiplier +0x180; food and chems: chance of an addiction +0xC4.
static const struct { uint32_t id; int at; bool real; float was, now; } kData[] = {
    {0x0bf7c5, 0xc4, true, 0.f, 0.05f}, {0x0bf7c6, 0xc4, true, 0.f, 0.05f}, {0x0bf7c7, 0xc4, true, 0.f, 0.05f},     // Grape, Berry, Orange Mentats: an addiction, but no chance of it (Mentats: 5%)
    {0x0c0327, 0x180, true, 0.f, 1.f}, {0x01a333, 0x180, true, 0.f, 1.f}, {0x0b2943, 0x180, true, 0.f, 1.f}, {0x0389af, 0x180, true, 0.f, 1.f},    // BB Gun, Fawkes' Gatling Laser, Rolling Pin, sentry bots' laser: critical damage, but never a critical hit
    {0x004342, 0x16c, false, -1, 52},                              // Nuka-Grenade: its fire went through all protection
    {0x07b237, 0x16c, false, -1, 60}, {0x07b239, 0x16c, false, -1, 60}, {0x07b23a, 0x16c, false, -1, 60},      // turrets' lasers: went through energy protection (robots' and people's do not)
    {0x0bff62, 0x16c, false, -1, 61},                              // The Shocker: electric, but robots were no weaker or stronger against it
};
// file: 1 Anchorage, 2 The Pitt, 3 Broken Steel, 4 Point Lookout, 5 Mothership Zeta
static const struct { uint32_t list; int file; uint32_t id; } kLists[] = {
    {0x034248, 2, 0x00737c}, {0x075205, 2, 0x009383}, {0x0be9e8, 2, 0x008b8a}, {0x0be9da, 4, 0x00d5c0},    // repaired with each other: the Infiltrator, The Pitt's metal armor, welder's helmets, workman's coveralls
    {0x031da5, 5, 0x002a71}, {0x031da5, 5, 0x006fc0},                                                                // Demolition Expert: cryo grenade and mine
    {0x0b01d2, 3, 0x001081}, {0x0b01d2, 3, 0x002480}, {0x08945e, 3, 0x001081}, {0x08945e, 3, 0x002480}, {0x08945e, 2, 0x00b50f}, {0x0cc824, 3, 0x001080},   // gestures that go through armor
};
int RecordsFileIndex(int file);
int g_dataFixed = 0;
static void DataFixes() {
    static bool done = false; static DWORD since = 0; if (done || !g_cfg.fixData) return;
    auto form = [](uint32_t id) { return ((uint8_t* (__cdecl*)(uint32_t))0x455190)(id); };
    if (!form(0x0bff62) || !form(0x0bf7c7)) { since = 0; return; }
    if (!since) since = GetTickCount(); if (GetTickCount() - since < 2000) return;      // the game's data are in place
    done = true;
    for (auto& d : kData) {
        uint8_t* f = form(d.id); if (!f) continue;
        if (d.real) { float& v = *(float*)(f + d.at); if (fabsf(v - d.was) < 1e-6f) { v = d.now; ++g_dataFixed; } }
        else { int& v = *(int*)(f + d.at); if (v == (int)d.was) { v = (int)d.now; ++g_dataFixed; } }
    }
    Log("Values in the game's data: %d of %d put right", g_dataFixed, (int)(sizeof(kData) / sizeof(kData[0])));
    // Things of the add-ons that belong on lists of the main game, which its file cannot name. They go to the end of a list and
    // are not counted as added by a script, so nothing of it gets into saved games.
    int lists = 0, all = 0;
    for (auto& a : kLists) {
        const int at = RecordsFileIndex(a.file); if (at < 0) continue; ++all;
        uint8_t* l = form(a.list); uint8_t* f = form((uint32_t)at << 24 | a.id); if (!l || !f || l[4] != 0x55) continue;
        void** n = (void**)(l + 0x18); bool there = false;
        for (;;) { if (n[0] == f) { there = true; break; } if (!n[1]) break; n = (void**)n[1]; }
        if (there) { ++lists; continue; }
        if (!n[0]) { n[0] = f; ++lists; continue; }
        void** m = (void**)((void* (__thiscall*)(void*, uint32_t))0x86b930)((void*)0x1090a78, 8); if (!m) continue;
        m[0] = f; m[1] = nullptr; n[1] = m; ++lists;
    }
    Log("Lists of the main game: %d of %d things of the add-ons put on them", lists, all);
}

// ------------------------------------------------------------------ the decompressor
// The game's archives, people and land are packed with zlib 1.2.1 of 2003. The same streams through zlib-ng of today.
static int (__cdecl* o_InfInit)(zng_stream*, const char*, int); static int (__cdecl* o_Inf)(zng_stream*, int); static int (__cdecl* o_InfEnd)(zng_stream*);
static const unsigned long kOurs = 0x5a4e4721; int g_oldZlib = 0; volatile LONG64 g_infTime = 0; volatile LONG g_infOut = 0, g_infCalls = 0;
static int __cdecl Hk_InfInit(zng_stream* s, const char* v, int n) {
    if (!s || n != (int)sizeof(zng_stream) || g_oldZlib) { if (s && n == (int)sizeof(zng_stream)) s->reserved = 0; return o_InfInit(s, v, n); }
    s->zalloc = nullptr; s->zfree = nullptr; s->opaque = nullptr; s->state = nullptr;      // (theirs hands out a fixed piece, made for the old version's size)
    const int r = zng_inflateInit(s); s->reserved = kOurs; return r;
}
static int __cdecl Hk_Inf(zng_stream* s, int flush) {
    const bool ours = s && s->reserved == kOurs; if (!g_cfg.dbgRemote) return ours ? zng_inflate(s, flush) : o_Inf(s, flush);
    LARGE_INTEGER a, b; QueryPerformanceCounter(&a); const uint32_t out = s->avail_out;
    const int r = ours ? zng_inflate(s, flush) : o_Inf(s, flush);
    QueryPerformanceCounter(&b); InterlockedExchangeAdd64(&g_infTime, b.QuadPart - a.QuadPart); InterlockedExchangeAdd(&g_infOut, (LONG)(out - s->avail_out)); InterlockedIncrement(&g_infCalls);
    return r;
}
static int __cdecl Hk_InfEnd(zng_stream* s) {
    if (!s || s->reserved != kOurs) return o_InfEnd(s);
    const int r = zng_inflateEnd(s); s->state = nullptr; return r;
}

void FixesReport(FILE* f) {
    LARGE_INTEGER q; QueryPerformanceFrequency(&q);
    fprintf(f, "decompression (%s): %ld calls, %.1f MB, %.1f ms; player's causes %d, %d entries, %d cleaned; lights on the hands %d; hands' eye %d; carried light on the land %d\n", g_oldZlib ? "old" : "new", g_infCalls, g_infOut / 1048576.0, g_infTime * 1000.0 / q.QuadPart,
        g_causes[0], g_causes[1], g_causes[2], g_handLights, g_eyeSeen, g_landLights);
    g_infTime = 0; g_infOut = g_infCalls = 0; memset(g_causes, 0, sizeof(g_causes)); g_handLights = g_eyeSeen = g_landLights = 0;
}
void RescueFrame();
void FixesFrame() { SunNow(); DataFixes(); RescueFrame(); }
// Water that somebody placed tells who is in it, the player too, and asks his cell how high the water stands. While he is moved
// to another place he has no cell for a moment (a crash in a test at 0x4D5350, when he landed in such water).
// And it keeps a list of the bodies in it, for the swimming. A dead creature has a dozen of them, and when it is taken away only one
// comes off the list: the engine takes the others for the same (0x573170). They were asked for their place from then on, long after
// their memory had been given to something else. Who left the water and is still on the list is remembered here, and comes off it
// when the body is taken apart.
// The same goes for those who wait to be taken off (+0x34), with their main body (the engine drops them too when somebody is taken away,
// but the bodies that leave the water a moment later are put there again).
static std::vector<std::pair<uint8_t*, uint8_t*>> s_left; static CRITICAL_SECTION s_leftCs; int g_waterLeft = 0, g_waterGone = 0, g_waterWait = 0;      // the water's list and the body's part (+0x10)
static bool InWaters(uint8_t* list, uint8_t* part, bool off) {
    bool any = false;
    for (uint8_t *z = *(uint8_t**)(list + 0x18), *nz; z; z = nz) { nz = *(uint8_t**)(z + 8); if (nz) nz -= 4;
        for (uint8_t *t = *(uint8_t**)(z + 0x14), *nt; t; t = nt) { nt = *(uint8_t**)(t + 0x14); if (nt) nt -= 0x10;
            uint8_t** a = *(uint8_t***)(t + 0x54); uint32_t& n = *(uint32_t*)(t + 0x58); bool here = false;
            for (uint32_t i = 0; a && i < n; ++i) if (a[i] == part) { any = here = true; if (!off) return true; memmove(a + i, a + i + 1, (n - i - 1) * 4); --n; --i; }
            if (here && !n) ((void (__thiscall*)(void*, void*))0x567f60)(z, t); } }      // nobody of him is left in it
    return any;
}
static void NoWait(uint8_t* list, void* part, void* main) {      // who waits: himself, main body, water, zone, part
    for (void** n = *(void***)(list + 0x34); n;) { void** w = (void**)n[2]; if (!w || (w[4] != part && w[1] != main)) { n = (void**)*n; continue; }
        if (!g_waterWait++) Log("A body that is gone was still waiting to leave a water: taken off"); ((int (__thiscall*)(void*, void***))0x573460)(list + 0x34, &n); ((void (__thiscall*)(void*, void*))0x86ba60)((void*)0x1090a78, w); }
}
static uint8_t (__fastcall* o_InWater)(void*, void*, void*);
static uint8_t __fastcall Hk_InWater(void* t, void* e, void* who) {
    const uint8_t* p = At<uint8_t*>(0x107a104); const uint8_t r = p && !*(void* const*)(p + 0x3c) ? 0 : o_InWater(t, e, who);
    uint8_t* part = who ? *(uint8_t**)((uint8_t*)who + 0x28) : nullptr; if (!part || g_dbgOldFixes) return r;
    EnterCriticalSection(&s_leftCs); const std::pair<uint8_t*, uint8_t*> me((uint8_t*)t, part);
    bool on = InWaters(me.first, part, false); for (void** n = *(void***)(me.first + 0x34); n && !on; n = (void**)*n) on = n[2] && ((void**)n[2])[4] == part;
    if (on && std::find(s_left.begin(), s_left.end(), me) == s_left.end()) { s_left.push_back(me); ++g_waterLeft; }
    LeaveCriticalSection(&s_leftCs); return r;
}
static void (__fastcall* o_BodyEnds)(uint8_t*);
static void __fastcall Hk_BodyEnds(uint8_t* body) {
    if (!s_left.empty()) { EnterCriticalSection(&s_leftCs);
        for (size_t i = s_left.size(); i-- > 0;) if (s_left[i].second == body + 0x10) {
            uint8_t* list = s_left[i].first; s_left.erase(s_left.begin() + i);
            if (InWaters(list, body + 0x10, true) && !g_waterGone++) Log("A body that is gone was still on the list of a water: taken off");
            NoWait(list, body + 0x10, nullptr); }
        LeaveCriticalSection(&s_leftCs); }
    o_BodyEnds(body);
}
static void (__fastcall* o_MainEnds)(void*);
static void __fastcall Hk_MainEnds(void* main) {
    if (!s_left.empty()) { EnterCriticalSection(&s_leftCs); uint8_t* last = nullptr; for (auto& x : s_left) if (x.first != last) NoWait(last = x.first, nullptr, main); LeaveCriticalSection(&s_leftCs); }
    o_MainEnds(main);
}
static void (__fastcall* o_WaterEnds)(uint8_t*);
static void __fastcall Hk_WaterEnds(uint8_t* list) {
    o_WaterEnds(list); EnterCriticalSection(&s_leftCs); s_left.erase(std::remove_if(s_left.begin(), s_left.end(), [list](const std::pair<uint8_t*, uint8_t*>& x) { return x.first == list; }), s_left.end()); LeaveCriticalSection(&s_leftCs);
}

void BugsInstall();
void FixesInstall() {
    BugsInstall();
    static const uint8_t kSun[6] = {0xd9, 0x05, 0x0c, 0xe1, 0xf5, 0x00}; s_sunY = At<float>(0xf5e10c);
    if (!memcmp((void*)0x580876, kSun, 6)) { const uint32_t to = (uint32_t)(uintptr_t)&s_sunY; s_sun = WriteMem((void*)0x580878, &to, 4); }
    if (!s_sun) Log("The sunlight is left alone");
    GameCodeHook((void*)0x4fc970, (void*)&Hk_GrassRoom, (void**)&o_GrassRoom, "the room for grass"); GameCodeHook((void*)0xadd8f0, (void*)&Hk_ShadowRoom, (void**)&o_ShadowRoom, "the room for shadows");
    GameCodeHook((void*)0xafba40, (void*)&Hk_Eye, (void**)&o_Eye, "the eye of the lighting");
    GameCodeHook((void*)0xb61670, (void*)&Hk_Land, (void**)&o_Land, "the lights on the land");
    GameCodeHook((void*)0x7bca90, (void*)&Hk_BlastLight, (void**)&o_BlastLight, "explosions' light"); GameCodeHook((void*)0x7c6d70, (void*)&Hk_FlashLight, (void**)&o_FlashLight, "muzzle flashes' light"); GameCodeHook((void*)0x7c91f0, (void*)&Hk_ShotLight, (void**)&o_ShotLight, "shots' light");
    if (g_cfg.fixData) { GameCodeHook((void*)0x6720c0, (void*)&Hk_Repair, (void**)&o_Repair, "repairs"); GameCodeHook((void*)0x6739e0, (void*)&Hk_RepairPaid, (void**)&o_RepairPaid, "repairs by a trader"); }
    GameCodeHook((void*)0x7769f0, (void*)&Hk_Drop, (void**)&o_Drop, "dropping");
     GameCodeHook((void*)0x8e8970, (void*)&Hk_Aside, (void**)&o_Aside, "people turning aside");
    GameCodeHook((void*)0x433c10, (void*)&Hk_Near, (void**)&o_Near, "what is loaded first");
    GameCodeHook((void*)0x5a1e00, (void*)&Hk_CauseNew, (void**)&o_CauseNew, "who caused a shot"); GameCodeHook((void*)0x5a1cc0, (void*)&Hk_CauseLoaded, (void**)&o_CauseLoaded, "who caused a shot (loading)");
    if (g_cfg.fixData) GameCodeHook((void*)0x4dec50, (void*)&Hk_Expired, (void**)&o_Expired, "places made anew");
    if (g_cfg.fixCrashes) { InitializeCriticalSection(&s_leftCs); GameCodeHook((void*)0x573170, (void*)&Hk_InWater, (void**)&o_InWater, "who is in the water"); GameCodeHook((void*)0x90bf00, (void*)&Hk_BodyEnds, (void**)&o_BodyEnds, "the end of a body"); GameCodeHook((void*)0x900710, (void*)&Hk_MainEnds, (void**)&o_MainEnds, "the end of a main body"); GameCodeHook((void*)0x573a40, (void*)&Hk_WaterEnds, (void**)&o_WaterEnds, "the end of a water"); }
    if (g_cfg.fixCrashes) GameCodeHook((void*)0xaab350, (void*)&Hk_Part, (void**)&o_Part, "the search for parts");
    if (g_cfg.fixCrashes) GameCodeHook((void*)0x691300, (void*)&Hk_NoTarget, (void**)&o_NoTarget, "V.A.T.S. without a target");
    if (g_cfg.fixCrashes) { GameCodeHook((void*)0x4de880, (void*)&Hk_LeaveCell, (void**)&o_LeaveCell, "things that leave a place"); GameCodeHook((void*)0x45c7f0, (void*)&Hk_StopAll, (void**)&o_StopAll, "stopping movements"); GameCodeHook((void*)0x6fe810, (void*)&Hk_Talks, (void**)&o_Talks, "conversations"); GameCodeHook((void*)0x6fecd0, (void*)&Hk_TalksToo, (void**)&o_TalksToo, "conversations"); GameCodeHook((void*)0x765e40, (void*)&Hk_TalkState, (void**)&o_TalkState, "conversations"); GameCodeHook((void*)0x6f99e0, (void*)&Hk_LastWord, (void**)&o_LastWord, "conversations"); GameCodeHook((void*)0x8ed680, (void*)&Hk_MoveStill, (void**)&o_MoveStill, "moving without a body"); GameCodeHook((void*)0x69ff10, (void*)&Hk_DrawAim, (void**)&o_DrawAim, "aiming in V.A.T.S."); GameCodeHook((void*)0x7d0570, (void*)&Hk_LoseAim, (void**)&o_LoseAim, "aiming in V.A.T.S."); WriteCall(0x7675d3, 0x825200, (void*)&FindInBody, "the end of a voice"); GameCodeHook((void*)0x64bfb0, (void*)&Hk_LineAgain, (void**)&o_LineAgain, "the line about what you look at, while loading"); WriteCall(0x6cea3e, 0x455190, (void*)&FormToSave, "what is saved"); for (uint32_t at : { 0x6d37d4u, 0x6d3832u, 0x6d391bu }) WriteCall(at, 0x4e8880, (void*)&WorldToSave, "the place in a saved game"); WriteCall(0x5125cb, 0x4e9a10, (void*)&NameOf, "names in the console"); WriteCall(0x5125e4, 0x4e9a10, (void*)&NameOf, "names in the console"); DialogWindow(); }
    if (g_cfg.fixCrashes) GameCodeHook((void*)0x6fb550, (void*)&Hk_Level, (void**)&o_Level, "who is near");
    if (g_cfg.fixZip && GameCodeHook((void*)0xb9bd50, (void*)&Hk_InfInit, (void**)&o_InfInit, "decompression") && GameCodeHook((void*)0xb9d230, (void*)&Hk_InfEnd, (void**)&o_InfEnd, "decompression"))
        GameCodeHook((void*)0xb9be60, (void*)&Hk_Inf, (void**)&o_Inf, "decompression");
}

// ------------------------------------------------------------------ the Pip-Boy's and the terminals' screens
// Their pages are drawn into a picture first that is always 1280 pixels wide (LookupTextureParameters 0xaef570), but the menus' lines
// are made thinner the higher the resolution is: two pixels of the screen. At 3840x2160 that is two thirds of a pixel of the picture,
// and every third line fell between its pixels: outlines around the buttons had no right side. The picture is as wide as the screen now.
extern bool g_dbgSmallPip; bool g_dbgSmallPip = false;
void MenuPictureSize(int w) {
    const uint32_t v = g_dbgSmallPip ? 1280u : (uint32_t)std::min(std::max(w, 1280), 4096);
    static const uint8_t is[3] = {0xc7, 0x45, 0x00};           // mov dword ptr [ebp], 1280
    for (uint32_t at : {0xaeffd6u, 0xaf0169u}) { const uint32_t now = *(const uint32_t*)(at + 3); if (memcmp((const void*)at, is, 3) || (now != 1280 && (now < 1280 || now > 4096))) { Log("The Pip-Boy's picture: unexpected code at %06X", at); return; } if (now != v) WriteMem((void*)(at + 3), &v, 4); }
    // Lists, notes and maps are cut off at their windows' edges, reckoned in the page's pixels: 1280 wide in the engine (0x61A690, 0x61A6A0).
    static float wide; static double high; wide = (float)v; high = v;
    static const uint8_t a[2] = {0xd9, 0x05}; const float* pw = &wide; const double* ph = &high;
    if (!memcmp((const void*)0x61a690, a, 2) && *(const uint8_t*)0x61a696 == 0xc3) WriteMem((void*)0x61a692, &pw, 4); else Log("The Pip-Boy's windows: unexpected code");
    if (*(const uint16_t*)0x61a711 == 0x0ddc) WriteMem((void*)0x61a713, &ph, 4); else Log("The Pip-Boy's windows: unexpected code");
    Log("The Pip-Boy's and the terminals' pages are drawn %u pixels wide", v);
}
// The local map is made of pictures of the land from above, 128 pixels square for a cell, which a page 3840 pixels wide shows fourteen
// times as large (LookupTextureParameters, cases 0x1b to 0x1d). At 512, the size the engine itself uses for pictures of the maps, walls are lines; at
// 1024 the lines get too thin and faint.
int g_dbgMap = 0;
void LocalMapSize() {
    const uint32_t v = g_dbgMap ? (uint32_t)g_dbgMap : 512u;
    for (uint32_t at : {0xaf0288u, 0xaf02b9u}) { const uint32_t now = *(const uint32_t*)(at + 1); if (*(const uint8_t*)at != 0x05 || (now & (now - 1)) || now < 128 || now > 2048) { Log("The local map: unexpected code at %06X", at); return; } if (now != v) WriteMem((void*)(at + 1), &v, 4); }
}
// The lines themselves: two pixels of the screen at any resolution, which at 3840x2160 is half as wide as the menus were drawn for.
// Not thinner than they are at 2560x1440 (globals.xml, _line_thickness; the menus' lines are reckoned from it).
void MenuLines() {
    static uint32_t n = 0; if (n++ % 30 || g_dbgSmallPip) return;
    uint8_t *im = *(uint8_t**)0x1075b24, *g = im ? *(uint8_t**)(im + 0xa0) : nullptr; if (!g) return;
    static uint32_t trait = 0; if (!trait) trait = ((uint32_t (__cdecl*)(const char*))0xbea9e0)("_line_thickness");
    if (trait == 0x80000000u || !trait) return;
    const float now = ((float (__thiscall*)(void*, uint32_t))0xbecf40)(g, trait);
    if (now > 0.05f && now < 1.3f) { ((void (__thiscall*)(void*, uint32_t, float, int))0xbee190)(g, trait, 4.f / 3.f, 1); static bool said = false; if (!said) { said = true; Log("The menus' lines: %.2f wide, now %.2f", now, 4.f / 3.f); } }
}
