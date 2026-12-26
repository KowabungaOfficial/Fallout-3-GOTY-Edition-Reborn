// Fog that is not the engine's distance fog: sheets of mist, clouds of dust and wisps of smoke are objects of their own, thousands of
// them, in rooms and outside. With "Fog Indoors" or "Fog Outdoors" off they are not drawn. Real smoke (fires, chimneys, explosions),
// steam from pipes and falling snow stay. The shafts of light from windows, lamps and holes in the roof ("Light Shafts") and the glow
// painted around lamps ("Lamp Glow") are such objects, too.
// The things of a cell are a list of references at +0xac; a reference's kind is at +0x1c, its picture at +0x5c, +0x14. It is gone
// through while the engine's other threads rest (from the main clock): the player's room, or one cell a frame of those around him.
#include "common.h"
#include <unordered_map>
namespace {
template <class T> T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
enum { MIST = 1, SHAFT = 2, GLOW = 4 };
std::unordered_map<const uint8_t*, int> s_kinds; int s_hidden = 0, s_seen = 0; bool s_any = false; uint8_t* s_room = nullptr; uint32_t s_turn = 0; uint8_t* s_cells[256] = {};
int Name(const char* path) {
    const char* f = strrchr(path, '\\'); f = f ? f + 1 : path;
    for (const char* k : {"dlc01", "dlc03", "dlc04", "dlc05", "dlcanch", "dlcpitt"}) if (!_strnicmp(f, k, strlen(k))) { f += strlen(k); break; }
    if (!_strnicmp(f, "ind", 3) && !_strnicmp(f + 3, "fx", 2)) f += 3;
    const bool fx = !_strnicmp(f, "fx", 2); if (fx) f += 2;
    if (!_strnicmp(f, "mister", 6)) return 0;               // Mister Handy
    for (const char* k : {"mist", "rivermist", "mountmist", "fog", "fakefog", "volumefog", "lightbeamsfog", "smokewisps", "dustsimple", "dustmesh", "dustwhirlwind", "ambdust", "lightdustparticles", "radiationdust", "swampgas", "muckgas",
                          "floorsmoke", "smokewall", "smokestairs", "cloudside"}) if (!_strnicmp(f, k, strlen(k))) return MIST;
    for (const char* k : {"lightbeam", "introlightbeam", "lightray", "ltray", "megatonfanltray", "megatonsaloonltray"}) if (!_strnicmp(f, k, strlen(k))) return SHAFT;
    if (fx) for (const char* k : {"glowsimp", "basicglowbillboard", "llcustomglow", "rwdoorlightglow"}) if (!_strnicmp(f, k, strlen(k))) return GLOW;
    return 0;
}
int Kind(const uint8_t* base) {
    auto it = s_kinds.find(base); if (it != s_kinds.end()) return it->second;
    int yes = 0;
    for (int o : {0x34, 0x40}) {                               // where the kinds of objects keep their file's name (and its length)
        const char* n = *(const char* const*)(base + o); const uint16_t len = *(const uint16_t*)(base + o + 4);
        if (*(const uint16_t*)(base + o + 6) != len || len < 8 || len > 120 || IsBadReadPtr(n, len + 1) || n[len] || _stricmp(n + len - 4, ".nif")) continue;
        yes = Name(n); break;
    }
    if (s_kinds.size() > 20000) s_kinds.clear();
    return s_kinds[base] = yes;
}
void Cell(uint8_t* cell, int off) {
    struct Ref { uint8_t* ref; Ref* next; }; int n = 0;
    for (Ref* r = (Ref*)(cell + 0xac); r && n < 20000; r = r->next, ++n) {
        uint8_t* base = r->ref ? *(uint8_t**)(r->ref + 0x1c) : nullptr, *pic = r->ref ? *(uint8_t**)(r->ref + 0x5c) : nullptr;
        if (!base || !pic || (base[4] != 0x20 && base[4] != 0x22 && base[4] != 0x15)) continue;
        const int kind = Kind(base); if (!kind) continue; const bool away = (kind & off) != 0;
        uint8_t* node = *(uint8_t**)(pic + 0x14); if (!node) continue;
        uint32_t& flags = *(uint32_t*)(node + 0x30); ++s_seen; if (away && !(flags & 1)) ++s_hidden; flags = away ? flags | 1 : flags & ~1u;
    }
    if (off) s_any = true;
}
}
void MistTick() {
    uint8_t *pl = At<uint8_t*>(0x107a104), *tes = At<uint8_t*>(0x107a0d8); if (!pl || !tes) return;
    uint8_t* cell = *(uint8_t**)(pl + 0x3c); if (!cell) return;
    static int wasIn = -1, wasOut = -1; const int light = (g_cfg.lightShafts ? 0 : SHAFT) | (g_cfg.lampGlow ? 0 : GLOW);
    if (cell[0x24] & 1) {                                      // a room
        const int off = light | (g_cfg.fogIndoors ? 0 : MIST); const bool fresh = cell != s_room || wasIn != off; s_room = cell; memset(s_cells, 0, sizeof s_cells);
        if ((off || (fresh && s_any)) && (fresh || ++s_turn % 60 == 0)) Cell(cell, off);          // (now and then again: something may have been loaded since)
        wasIn = off; if (!off) s_any = false; return;
    }
    s_room = nullptr; const int off = light | (g_cfg.fog ? 0 : MIST); if (off != wasOut) memset(s_cells, 0, sizeof s_cells); const uint8_t* grid = *(uint8_t**)(tes + 8); if (!grid) return;
    const uint32_t side = *(const uint32_t*)(grid + 0xc), all = std::min(side * side, 256u); uint8_t* const* cells = *(uint8_t* const* const*)(grid + 0x10); if (!cells || !all) return;
    if (off) { const uint32_t now = ++s_turn % all; for (uint32_t i = 0; i < all; ++i) if (cells[i] && (i == now || cells[i] != s_cells[i])) { s_cells[i] = cells[i]; Cell(cells[i], off); } }
    else if (wasOut > 0 || s_any) { for (uint32_t i = 0; i < all; ++i) if (cells[i]) Cell(cells[i], 0); s_any = false; memset(s_cells, 0, sizeof s_cells); }
    wasOut = off;
}
void MistReport(FILE* f) { fprintf(f, "mist: %d put away so far, %d looked at, %u kinds known\n", s_hidden, s_seen, (unsigned)s_kinds.size()); s_hidden = s_seen = 0; }
