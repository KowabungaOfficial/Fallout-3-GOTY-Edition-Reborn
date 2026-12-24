// [Debug] What the game really loads and draws (remote commands texaudit, samplers, dumpcfg, drawn): is each texture as large
// as its file, how is it read, what are the engine's settings, how much is drawn.
#include "common.h"
#include <map>
#include <string>
#include <mutex>
static std::mutex s_mx;
static bool Mem(uint32_t a, void* o, size_t n) { SIZE_T g = 0; return ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)a, o, n, &g) && g == n; }

// ------------------------------------------------------------------ textures against their files
struct Tex { UINT fw, fh, fm, w, h, m; DWORD ff, f; int n; };
static std::map<std::string, Tex> s_tex; const char* TexturePath();
static int s_loads = 0; static std::map<void*, std::string> s_byPtr;
typedef HRESULT (WINAPI* FromMem_t)(IDirect3DDevice9*, const void*, UINT, IDirect3DTexture9**); static FromMem_t o_FromMem;
static HRESULT WINAPI Hk_FromMem(IDirect3DDevice9* d, const void* p, UINT n, IDirect3DTexture9** t) {
    const HRESULT hr = o_FromMem(d, p, n, t);
    if (SUCCEEDED(hr) && t && *t && n >= 128 && *(const uint32_t*)p == 0x20534444) {
        const uint32_t* h = (const uint32_t*)p; D3DSURFACE_DESC sd = {}; (*t)->GetLevelDesc(0, &sd);
        Tex x = {h[4], h[3], h[7] ? h[7] : 1, sd.Width, sd.Height, (*t)->GetLevelCount(), h[21], (DWORD)sd.Format, 1};
        std::lock_guard<std::mutex> l(s_mx); ++s_loads; s_byPtr[*t] = TexturePath() ? TexturePath() : "?"; auto r = s_tex.emplace(TexturePath() ? TexturePath() : "?", x); if (!r.second) { const int k = r.first->second.n; r.first->second = x; r.first->second.n = k + 1; }
    }
    return hr;
}
std::string AuditName(void* t) { std::lock_guard<std::mutex> l(s_mx); auto it = s_byPtr.find(t); return it == s_byPtr.end() ? "?" : it->second; }
void AuditTextures(FILE* f) {
    std::lock_guard<std::mutex> l(s_mx); int small = 0, mips = 0; FILE* g = _wfopen((g_modDir + L"textures.txt").c_str(), L"w");
    for (auto& e : s_tex) {
        const Tex& x = e.second; const bool s = x.w < x.fw || x.h < x.fh, m = x.m < x.fm; small += s; mips += m;
        char a[8] = {}, b[8] = {}; if (x.ff > 0xffff) memcpy(a, &x.ff, 4); else snprintf(a, 8, "%lu", x.ff); if (x.f > 0xffff) memcpy(b, &x.f, 4); else snprintf(b, 8, "%lu", x.f);
        if (g) fprintf(g, "%s|%ux%u %u %s|%ux%u %u %s|%d%s\n", e.first.c_str(), x.fw, x.fh, x.fm, a, x.w, x.h, x.m, b, x.n, s ? " SMALLER" : m ? " FEWER" : x.w != x.fw || x.h != x.fh ? " LARGER" : "");
    }
    if (g) fclose(g);
    fprintf(f, "%d loads, %d textures, %d smaller than the file, %d with fewer levels; the engine leaves out %d levels\n", s_loads, (int)s_tex.size(), small, mips, *(int*)0x109172c);
}

// ------------------------------------------------------------------ how they are read, and how much is drawn
volatile int g_auditSamplers = 0; static std::map<std::string, std::pair<int, std::string>> s_how; static int s_draws[3] = {}, s_tris[3] = {}, s_lastDraws[3] = {}, s_lastTris[3] = {};
void AuditDraw(IDirect3DDevice9* d, int stage, const char* ps, UINT tris) {
    const int k = stage < 0 ? 0 : stage > 2 ? 2 : stage; ++s_draws[k]; s_tris[k] += tris;
    if (!g_auditSamplers || k == 0) return;
    { DWORD at, ref, fn, bl, sb, db, zw, cl; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHAREF, &ref); d->GetRenderState(D3DRS_ALPHAFUNC, &fn); d->GetRenderState(D3DRS_ALPHABLENDENABLE, &bl); d->GetRenderState(D3DRS_SRCBLEND, &sb); d->GetRenderState(D3DRS_DESTBLEND, &db); d->GetRenderState(D3DRS_ZWRITEENABLE, &zw); d->GetRenderState(D3DRS_CULLMODE, &cl);
      char q[200]; snprintf(q, sizeof(q), "alpha test %s, blend %s, z write %lu, cull %lu", at ? (std::to_string(ref) + " func " + std::to_string(fn)).c_str() : "off", bl ? (std::to_string(sb) + "/" + std::to_string(db)).c_str() : "off", zw, cl); auto& e = s_how[q]; ++e.first; char w[80]; snprintf(w, sizeof(w), " %s;", ps); if (e.second.size() < 900 && e.second.find(w) == std::string::npos) e.second += w; }
    if (g_auditSamplers) { DWORD at = 0, ref = 0; d->GetRenderState(D3DRS_ALPHATESTENABLE, &at); d->GetRenderState(D3DRS_ALPHAREF, &ref); IDirect3DBaseTexture9* t = nullptr; d->GetTexture(0, &t); if (t) { t->Release(); if (at) { std::lock_guard<std::mutex> l(s_mx); auto it = s_byPtr.find(t); char q[300]; snprintf(q, sizeof q, "cut out at %3lu: %s (%s)", ref, it == s_byPtr.end() ? "?" : it->second.c_str(), ps); ++s_how[q].first; } } }
    for (DWORD i = 0; i < 12; ++i) {
        IDirect3DBaseTexture9* t = nullptr; d->GetTexture(i, &t); if (!t) continue;
        if (t->GetType() == D3DRTYPE_TEXTURE && t->GetLevelCount() > 1) {
            D3DSURFACE_DESC sd = {}; ((IDirect3DTexture9*)t)->GetLevelDesc(0, &sd); DWORD mn, mg, mp, an, mx, bi; d->GetSamplerState(i, D3DSAMP_MINFILTER, &mn); d->GetSamplerState(i, D3DSAMP_MAGFILTER, &mg); d->GetSamplerState(i, D3DSAMP_MIPFILTER, &mp);
            d->GetSamplerState(i, D3DSAMP_MAXANISOTROPY, &an); d->GetSamplerState(i, D3DSAMP_MAXMIPLEVEL, &mx); d->GetSamplerState(i, D3DSAMP_MIPMAPLODBIAS, &bi); float b; memcpy(&b, &bi, 4);
            char q[200]; snprintf(q, sizeof(q), "min %lu mag %lu mip %lu aniso %lu maxmip %lu bias %.2f setlod %lu", mn, mg, mp, an, mx, b, t->GetLOD());
            char w[160]; snprintf(w, sizeof(w), " %s s%lu %ux%u;", ps, i, sd.Width, sd.Height); auto& e = s_how[q]; ++e.first; if (e.second.size() < 700 && e.second.find(w) == std::string::npos) e.second += w;
        }
        t->Release();
    }
}
void AuditPresent() { for (int i = 0; i < 3; ++i) { s_lastDraws[i] = s_draws[i]; s_lastTris[i] = s_tris[i]; s_draws[i] = s_tris[i] = 0; } if (g_auditSamplers > 0) --g_auditSamplers; }
void AuditSamplers(FILE* f) {
    s_how.clear(); g_auditSamplers = 2; for (int i = 0; i < 100 && g_auditSamplers; ++i) Sleep(20);
    for (auto& e : s_how) fprintf(f, "%6d x %s:%s\n", e.second.first, e.first.c_str(), e.second.second.c_str());
}
void AuditMemory(FILE* f) {
    MEMORY_BASIC_INFORMATION m; size_t used = 0, big = 0, free = 0; for (uint8_t* p = nullptr; VirtualQuery(p, &m, sizeof(m)) && (uintptr_t)p + m.RegionSize > (uintptr_t)p; p += m.RegionSize) { if (m.State == MEM_FREE) { free += m.RegionSize; big = std::max(big, (size_t)m.RegionSize); } else used += m.RegionSize; }
    fprintf(f, "memory: %u MB in use, %u MB free, largest piece %u MB\n", (unsigned)(used >> 20), (unsigned)(free >> 20), (unsigned)(big >> 20));
}
void AuditDrawn(FILE* f) { fprintf(f, "drawn: world %d draws %d triangles, hands %d draws %d triangles, the rest %d draws; ", s_lastDraws[1], s_lastTris[1], s_lastDraws[2], s_lastTris[2], s_lastDraws[0]); AuditMemory(f); }

// ------------------------------------------------------------------ all the engine's settings: allcfg.txt has names and places
void AuditSettings(FILE* f) {
    FILE* in = _wfopen((g_modDir + L"allcfg.txt").c_str(), L"r"); FILE* out = in ? _wfopen((g_modDir + L"cfgnow.txt").c_str(), L"w") : nullptr; if (!out) { if (in) fclose(in); fprintf(f, "no allcfg.txt\n"); return; }
    char n[200]; unsigned a; int r, c = 0;
    while (fscanf(in, "%199s %x %d", n, &a, &r) == 3) {
        uint32_t v = 0; if (!Mem(a, &v, 4)) continue; ++c;
        if (n[0] == 'b') fprintf(out, "%s=%d (%d)\n", n, (int)(uint8_t)v, r); else if (n[0] == 'f') { float x; memcpy(&x, &v, 4); fprintf(out, "%s=%g (%d)\n", n, x, r); }
        else if (n[0] == 's' || n[0] == 'S') { char t[120] = ""; if (v) Mem(v, t, 119); t[119] = 0; fprintf(out, "%s=%s (%d)\n", n, t, r); } else fprintf(out, "%s=%d (%d)\n", n, (int)v, r);
    }
    fclose(in); fclose(out);
    fprintf(f, "%d settings; fades:", c); for (uint32_t p = 0x1067af4; p < 0x1067b30; p += 4) fprintf(f, " %g", *(float*)(uintptr_t)p); fprintf(f, "\n");
}
void AuditInstall() {
    if (!g_cfg.dbgRemote) return;
    IatHook(GetModuleHandleW(nullptr), "d3dx9_38.dll", "D3DXCreateTextureFromFileInMemory", (void*)&Hk_FromMem, (void**)&o_FromMem);
}
