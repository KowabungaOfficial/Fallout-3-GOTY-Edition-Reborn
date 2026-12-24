// For tests only ([Debug] dbgRemote=1). anim: in how many of the drawn frames everybody near has a new pose and a new place;
// with a file name, the nearest one's place and some of his bones frame by frame. tiles: the menus' parts and their values.
#include "common.h"
#include <cmath>
#include <string>
#include <vector>
extern void (*g_animFrame)(); extern float g_dt; extern volatile LONG g_mainTurns;
namespace {
template <class T> T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
struct One { uint32_t id, base; float dist; int frames, posed, placed, rooted; uint32_t pose; float pos[3], root[3]; const uint8_t* at; const uint8_t* bone[12]; float rot[12][9]; int turned[12], still[12], longest[12]; int lod[9]; bool low; int levels, hidden, frozen, frozenMax, frozenNow; };
One s_one[64]; int s_n = 0; FILE* s_file = nullptr; volatile LONG s_frames = 0; 
const char* const kBone[12] = {"Bip01", "Bip01 Pelvis", "Bip01 Spine1", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot", "Bip01 L Toe0", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand", "Bip01 L Finger1", "Bip01 Head"};
const uint8_t* Root(const uint8_t* ref) { const uint8_t* p = *(const uint8_t* const*)(ref + 0x5c); return p ? *(const uint8_t* const*)(p + 0x14) : nullptr; }
const uint8_t* Find(const uint8_t* root, const char* n) { return ((const uint8_t* (__cdecl*)(const void*, const char*, int))0xaab350)(root, n, 1); }
// each line of the file: time, frame time, who, how far, place, place drawn, 12 bones' own turn (9) and place in the world (3)
void Frame() {
    static LONG last = 0; if (g_mainTurns == last) return; last = g_mainTurns;
    InterlockedIncrement(&s_frames); uint8_t* const* a = At<uint8_t* const*>(0x107c0a8); const uint32_t n = std::max(At<uint32_t>(0x107c0c4), At<uint32_t>(0x107c0d0)), hi = At<uint32_t>(0x107c0c4); const uint8_t* pl = At<uint8_t*>(0x107a104); if (!a || !pl) return; const float* me = (const float*)(pl + 0x2c); LARGE_INTEGER t, q; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&q);
    for (uint32_t i = 0; i < n && i < 3000; ++i) {
        const uint8_t* r = a[i]; if (!r || r == pl) continue; const uint8_t* root = Root(r); if (!root) continue; const uint32_t id = *(const uint32_t*)(r + 0xc); int k = 0; for (; k < s_n && s_one[k].id != id; ++k) {}
        const float* p = (const float*)(r + 0x2c); const float* w = (const float*)(root + 0x8c);
        if (k == s_n) { if (s_n == 64) continue; One& o = s_one[s_n++]; memset(&o, 0, sizeof o); o.id = id; o.low = i >= hi; const uint8_t* b = *(const uint8_t* const*)(r + 0x1c); o.base = b ? *(const uint32_t*)(b + 0xc) : 0; memcpy(o.pos, p, 12); memcpy(o.root, w, 12); }
        One& o = s_one[k]; if (o.at != root) { o.at = root; for (int j = 0; j < 12; ++j) { o.bone[j] = Find(root, kBone[j]); if (o.bone[j]) memcpy(o.rot[j], o.bone[j] + 0x34, 36); } }
        const uint8_t* pr = *(const uint8_t* const*)(r + 0x60); int lod = -9; if (pr && ((int (__thiscall*)(const void*))0x7650b0)(r) == 0) { lod = *(const int*)(pr + 0x2e0); const uint8_t* lc = *(const uint8_t* const*)(pr + 0x2dc); o.levels = lc ? *(const int*)(lc + 0x38) : -1; } ++o.lod[lod < -1 ? 8 : lod > 6 ? 7 : lod + 1]; const bool hid = *(const uint32_t*)(root + 0x30) & (1u << 20); if (hid) ++o.hidden; if (!hid && lod == -1) { ++o.frozen; if (++o.frozenNow > o.frozenMax) o.frozenMax = o.frozenNow; } else o.frozenNow = 0;
        ++o.frames; if (memcmp(o.pos, p, 12)) ++o.placed; if (memcmp(o.root, w, 12)) ++o.rooted; memcpy(o.pos, p, 12); memcpy(o.root, w, 12); o.dist = sqrtf((p[0] - me[0]) * (p[0] - me[0]) + (p[1] - me[1]) * (p[1] - me[1]));
        for (int j = 0; j < 12; ++j) if (o.bone[j]) { const uint8_t* m = o.bone[j] + 0x34; if (memcmp(m, o.rot[j], 36)) { ++o.turned[j]; o.still[j] = 0; memcpy(o.rot[j], m, 36); } else if (++o.still[j] > o.longest[j]) o.longest[j] = o.still[j]; }
        if (s_file) {
            float v[10 + 144] = {}; double tt = (double)t.QuadPart / q.QuadPart; memcpy(v, &tt, 8); v[2] = g_dt; memcpy(v + 3, &id, 4); v[4] = o.dist; memcpy(v + 5, p, 12); v[8] = w[0]; v[9] = lod + (hid ? 100.f : 0.f);
            for (int j = 0; j < 12; ++j) if (o.bone[j]) { memcpy(v + 10 + j * 12, o.bone[j] + 0x34, 36); memcpy(v + 19 + j * 12, o.bone[j] + 0x8c, 12); }
            fwrite(v, 4, 154, s_file);
        }
    }
}
}
void AnimCommand(FILE* f, int ms, const std::string& name) {
    s_n = 0; s_frames = 0; if (!name.empty()) { s_file = _wfopen((g_modDir + std::wstring(name.begin(), name.end()) + L".txt").c_str(), L"wb"); if (s_file) setvbuf(s_file, nullptr, _IOFBF, 1 << 22); } g_animFrame = Frame;
    Sleep(ms); g_animFrame = nullptr; Sleep(60); if (s_file) { fclose(s_file); s_file = nullptr; }
    fprintf(f, "%ld frames; new turn of", s_frames); for (const char* b : kBone) fprintf(f, " %s,", b[5] ? b + 6 : b); fprintf(f, "\n");
    for (int i = 0; i < s_n; ++i) { const One& o = s_one[i]; fprintf(f, "%s %08X %08X %5.0f away: %4d frames, new place %4d, drawn %4d | ", o.low ? "L" : " ", o.id, o.base, o.dist, o.frames, o.placed, o.rooted); for (int j = 0; j < 12; ++j) if (o.bone[j]) fprintf(f, " %d(%d)", o.turned[j], o.longest[j]); else fprintf(f, " -"); fprintf(f, " | hidden %d, SEEN BUT STIFF %d (%d in a row), bone detail %d levels: none %d, 0..: %d %d %d %d %d %d %d, other %d\n", o.hidden, o.frozen, o.frozenMax, o.levels, o.lod[0], o.lod[1], o.lod[2], o.lod[3], o.lod[4], o.lod[5], o.lod[6], o.lod[7], o.lod[8]); }
}
// ---- the menus' parts: children +4 (next, -, part), name +0x20, values +0x14 (count +0x18): trait, -, number +8, text +0xc
static void Tile(FILE* f, const uint8_t* t, const std::string& want, int deep, bool in) {
    if (!t || deep > 40) return; const char* n = *(const char* const*)(t + 0x20); const std::string name = n ? n : ""; const bool hit = in || want.empty() || strstr(name.c_str(), want.c_str());
    if (hit) {
        fprintf(f, "%*s%s:", deep * 2, "", name.c_str()); const uint8_t* const* v = *(const uint8_t* const* const*)(t + 0x14); const uint32_t c = *(const uint32_t*)(t + 0x18);
        for (uint32_t i = 0; v && i < c && i < 200; ++i) if (v[i]) { const char* tn = ((const char* (__cdecl*)(uint32_t))0xbeab00)(*(const uint32_t*)v[i]); const char* s = *(const char* const*)(v[i] + 0xc); if (s && *s) fprintf(f, " %s=\"%.40s\"", tn ? tn : "?", s); else fprintf(f, " %s=%g", tn ? tn : "?", *(const float*)(v[i] + 8)); }
        fprintf(f, "\n");
    }
    struct Node { Node* next; Node* prev; const uint8_t* t; }; for (const Node* k = *(const Node* const*)(t + 4); k; k = k->next) Tile(f, k->t, want, deep + 1, hit);
}
void TilesCommand(FILE* f, const std::string& want) { const uint8_t* m = At<uint8_t*>(0x1075b24); if (m) Tile(f, *(const uint8_t* const*)(m + 0x9c), want, 0, false); }
