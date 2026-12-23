// The blur of single events, each with its own switch: hits, explosions and a crippled head ("Hit Blur"); alcohol, chems,
// irradiated water and radiation sickness ("Drink/Rad Blur"). The engine starts an effect (an image space modifier) for each
// and adds its strengths up every frame. Only the blur is taken out of the sum: flashes, tints and fades stay.
#include "common.h"
enum { BK_NONE = 0, BK_HIT = 1, BK_DRINK = 2, BK_VATS = 3 };
static struct { void* volatile inst; void* form; int kind; } s_kind[64]; static volatile LONG s_at = 0;
static volatile LONG s_magic = 0; static DWORD s_magicThread = 0;   // a harmful effect of something eaten, drunk or of radiation is starting
int g_blurSeen[4] = {}, g_blurCut[4] = {};                       // debug

// By the effect itself: what the engine names on its own, and saved games bring back.
static int KindOfForm(uint32_t id) {
    switch (id) {
    case 0x162: case 0x164: case 0x166: return BK_HIT;           // GetHit, ImageSpaceConcussion (crippled head), ExplosionInFace
    case 0x19482: case 0xa18f7: case 0x3bde9: case 0x348e3: case 0x19ced: case 0x1512d: case 0x72c27: case 0x2e5d4: return BK_HIT;   // explosions, shocks
    case 0x58677: return BK_DRINK;                               // Addiction01ISFX: a drink or chem wears off
    case 0x2a139: case 0x24e65: case 0x24e60: case 0xa9e9c: case 0x7dc93: case 0xa0944: case 0x53bcd: case 0x28fa1: case 0x28691: return BK_VATS;
    }
    return BK_NONE;
}
static int KindOfCaller(uint32_t ra, uint32_t id) {
    if (ra >= 0x7bf200 && ra < 0x7bfe2b) return BK_HIT;          // an explosion near the player
    if (ra >= 0x6b77c0 && ra < 0x6b7a20) return BK_DRINK;        // now addicted
    if (id == 0x162 && s_magic > 0 && s_magicThread == GetCurrentThreadId()) return BK_DRINK;
    return KindOfForm(id);
}
static void* (__cdecl* o_Start)(uint8_t*, uint32_t, void*);
static void* __cdecl Hk_Start(uint8_t* form, uint32_t strength, void* at) {
    const uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);
    void* r = o_Start(form, strength, at);
    if (r && form) {
        const int k = KindOfCaller(ra, *(uint32_t*)(form + 0xc)); auto& e = s_kind[(uint32_t)InterlockedIncrement(&s_at) & 63];
        for (auto& o : s_kind) if (o.inst == r) o.inst = nullptr;
        e.form = form; e.kind = k; e.inst = r;
        if (g_cfg.dbgRemote) Log("Image effect %08x starts, kind %d, from %08x, strength %.2f", *(unsigned*)(form + 0xc), k, (unsigned)ra, *(float*)&strength);
    }
    return r;
}
// A harmful effect begins on the player (0x722AE0): of what it is, says its item: enchantments and poison are attacks.
static void (__fastcall* o_Magic)(void*, void*, uint8_t*);
static void __fastcall Hk_Magic(void* self, void* e, uint8_t* effect) {
    void** item = effect ? *(void***)(effect + 8) : nullptr; int type = -1;
    if (item) type = ((int (__thiscall*)(void*))(*(void***)item)[6])(item);
    const bool own = item && type != 6 && type != 5; const DWORD t = GetCurrentThreadId();
    if (own) { s_magicThread = t; InterlockedIncrement(&s_magic); }
    o_Magic(self, e, effect);
    if (own) InterlockedDecrement(&s_magic);
}
static void (__fastcall* o_Apply)(uint8_t*);
static void __fastcall Hk_Apply(uint8_t* inst) {
    uint8_t *form = *(uint8_t**)(inst + 0x1c), *sum = *(uint8_t**)0x116ef9c; int k = BK_NONE;
    if (form) { k = KindOfForm(*(uint32_t*)(form + 0xc)); for (auto& o : s_kind) if (o.inst == inst && o.form == form) { k = o.kind; break; } }
    const bool cut = sum && ((k == BK_HIT && !g_cfg.radialBlur) || (k == BK_DRINK && !g_cfg.drinkBlur) || (k == BK_VATS && !g_cfg.motionBlur));
    ++g_blurSeen[k];
    if (!cut) { o_Apply(inst); return; }
    // blur 0x25c, double vision 0x264, radial blur 0x26c to 0x2a3, motion blur 0x2f0
    uint8_t was[0x48], motion[8]; memcpy(was, sum + 0x25c, sizeof(was)); memcpy(motion, sum + 0x2f0, sizeof(motion));
    o_Apply(inst);
    memcpy(sum + 0x25c, was, sizeof(was)); memcpy(sum + 0x2f0, motion, sizeof(motion));
    ++g_blurCut[k];
}
void BlurInstall() {
    GameCodeHook((void*)0x4c2700, (void*)&Hk_Start, (void**)&o_Start, "the start of image effects");
    GameCodeHook((void*)0x722ae0, (void*)&Hk_Magic, (void**)&o_Magic, "harmful effects");
    GameCodeHook((void*)0x4c2170, (void*)&Hk_Apply, (void**)&o_Apply, "image effects");
}
