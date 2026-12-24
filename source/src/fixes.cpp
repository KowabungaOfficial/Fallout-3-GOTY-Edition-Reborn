// Bugs of the engine itself, put right where they are: the sunlight, the light on the first-person weapon, what saved games
// drag along, and the old decompressor. Each was traced in the game's own code.
#include "common.h"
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
static void __fastcall Hk_FlashLight(uint8_t* m) { o_FlashLight(m); if (uint8_t* l = *(uint8_t**)(m + 0x10)) if (NewLight()) *(float*)(l + 0xc4) *= Bright(*(uint8_t**)(m + 0x14), 0x74); if (uint8_t* l = *(uint8_t**)(m + 0x10)) Seen(1, *(float*)(l + 0xc4)); }
static void __fastcall Hk_ShotLight(uint8_t* p) { o_ShotLight(p); if (uint8_t* l = *(uint8_t**)(p + 0x10c)) if (NewLight() && (*(uint32_t*)(p + 0xc0) >> 5 & 1)) *(float*)(l + 0xc4) *= Bright(*(uint8_t**)(p + 0x1c), 0x70); if (uint8_t* l = *(uint8_t**)(p + 0x10c)) Seen(2, *(float*)(l + 0xc4)); }

// ------------------------------------------------------------------ repairs
// How much the worn armor protects is worked out once and kept until something about it changes. A repair did not say so: after
// one by a trader the player was as badly protected as before, until he put something on or was hit.
static void (__stdcall *o_Repair)(void*), (__fastcall *o_RepairPaid)(void*, void*, void*);
static void NewRating() { uint8_t* p = At<uint8_t*>(0x107a104); if (p && !g_dbgOldFixes) ((void (__thiscall*)(void*))(*(void***)p)[0x3c0 / 4])(p); }
static void __stdcall Hk_Repair(void* item) { o_Repair(item); NewRating(); }
static void __fastcall Hk_RepairPaid(void* menu, void* e, void* item) { if (!item) return; o_RepairPaid(menu, e, item); NewRating(); }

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
void FixesFrame() { SunNow(); DataFixes(); }
// Water that somebody placed tells who is in it, the player too, and asks his cell how high the water stands. While he is moved
// to another place he has no cell for a moment (a crash in a test at 0x4D5350, when he landed in such water).
static uint8_t (__fastcall* o_InWater)(void*, void*, void*);
static uint8_t __fastcall Hk_InWater(void* t, void* e, void* who) { const uint8_t* p = At<uint8_t*>(0x107a104); return p && !*(void* const*)(p + 0x3c) ? 0 : o_InWater(t, e, who); }

void FixesInstall() {
    static const uint8_t kSun[6] = {0xd9, 0x05, 0x0c, 0xe1, 0xf5, 0x00}; s_sunY = At<float>(0xf5e10c);
    if (!memcmp((void*)0x580876, kSun, 6)) { const uint32_t to = (uint32_t)(uintptr_t)&s_sunY; s_sun = WriteMem((void*)0x580878, &to, 4); }
    if (!s_sun) Log("The sunlight is left alone");
    GameCodeHook((void*)0x4fc970, (void*)&Hk_GrassRoom, (void**)&o_GrassRoom, "the room for grass"); GameCodeHook((void*)0xadd8f0, (void*)&Hk_ShadowRoom, (void**)&o_ShadowRoom, "the room for shadows");
    GameCodeHook((void*)0xafba40, (void*)&Hk_Eye, (void**)&o_Eye, "the eye of the lighting");
    GameCodeHook((void*)0xb61670, (void*)&Hk_Land, (void**)&o_Land, "the lights on the land");
    GameCodeHook((void*)0x7bca90, (void*)&Hk_BlastLight, (void**)&o_BlastLight, "explosions' light"); GameCodeHook((void*)0x7c6d70, (void*)&Hk_FlashLight, (void**)&o_FlashLight, "muzzle flashes' light"); GameCodeHook((void*)0x7c91f0, (void*)&Hk_ShotLight, (void**)&o_ShotLight, "shots' light");
    if (g_cfg.fixData) { GameCodeHook((void*)0x6720c0, (void*)&Hk_Repair, (void**)&o_Repair, "repairs"); GameCodeHook((void*)0x6739e0, (void*)&Hk_RepairPaid, (void**)&o_RepairPaid, "repairs by a trader"); }
     GameCodeHook((void*)0x8e8970, (void*)&Hk_Aside, (void**)&o_Aside, "people turning aside");
    GameCodeHook((void*)0x433c10, (void*)&Hk_Near, (void**)&o_Near, "what is loaded first");
    GameCodeHook((void*)0x5a1e00, (void*)&Hk_CauseNew, (void**)&o_CauseNew, "who caused a shot"); GameCodeHook((void*)0x5a1cc0, (void*)&Hk_CauseLoaded, (void**)&o_CauseLoaded, "who caused a shot (loading)");
    if (g_cfg.fixCrashes) GameCodeHook((void*)0x573170, (void*)&Hk_InWater, (void**)&o_InWater, "who is in the water");
    if (g_cfg.fixCrashes) GameCodeHook((void*)0xaab350, (void*)&Hk_Part, (void**)&o_Part, "the search for parts");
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
