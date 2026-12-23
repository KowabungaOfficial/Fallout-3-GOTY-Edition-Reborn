// Fixes to the game's data: quests, dialogue, scripts, items, placed things. The game's files stay as they are. Whenever the
// engine opens a record of one of them (0x447470 reads its header), the list in Fallout3Reborn\fixes.bin says whether it has
// a mistake; the parts that are wrong are replaced in memory, and only if they are exactly the wrong ones the list knows.
// A mod of somebody else that brings its own version of a record is read from its own file and stays untouched.
// The list is written by source/tools/fixes (each fix is a line there that says what was wrong).
#include "common.h"
#include <zlib-ng.h>
#include <string.h>
#include <vector>
#include <string>
namespace {
#pragma pack(push, 1)
struct Entry { uint8_t file, own; uint16_t ops; uint32_t id, type, flagsWas, flagsNow, at; };
struct Op { uint8_t kind, pad; uint16_t index; uint32_t type, crc, was, now; };   // then `now` bytes. kind: 0 replace, 1 remove, 2 put before, 3 change bytes of it
#pragma pack(pop)
const char* const kFiles[] = {"Fallout3.esm", "Anchorage.esm", "ThePitt.esm", "BrokenSteel.esm", "PointLookout.esm", "Zeta.esm"};
std::vector<uint8_t> s_list; const Entry* s_e = nullptr; uint32_t s_n = 0; uint8_t s_maybe[8192]; std::vector<uint8_t> s_done;   // 1 applied, 2 did not fit
inline uint32_t& U(uint8_t* f, int o) { return *(uint32_t*)(f + o); }
void* GameNew(uint32_t n) { return ((void* (__thiscall*)(void*, uint32_t))0x86b930)((void*)0x1090a78, n); }
void GameDelete(void* p) { ((void (__thiscall*)(void*, void*))0x86ba60)((void*)0x1090a78, p); }

const Entry* Find(uint8_t* f) {
    const uint32_t id = U(f, 0x24c), low = id & 0xffffff;
    if (!(s_maybe[(low & 0xffff) >> 3] & (1 << (low & 7)))) return nullptr;
    int file = -1; const char* name = (const char*)f + 0x20;
    for (int i = 0; i < 6; ++i) if (!_stricmp(name, kFiles[i])) file = i;
    if (file < 0) return nullptr;
    const uint8_t own = (id >> 24) == f[0x40c]; if (!own && (id >> 24)) return nullptr;
    uint32_t a = 0, b = s_n;
    const uint64_t want = (uint64_t)(file * 2 + own) << 32 | low;
    while (a < b) { const uint32_t m = (a + b) / 2; const uint64_t k = (uint64_t)(s_e[m].file * 2 + s_e[m].own) << 32 | s_e[m].id; if (k < want) a = m + 1; else b = m; }
    return a < s_n && s_e[a].file == file && s_e[a].own == own && s_e[a].id == low && s_e[a].type == U(f, 0x240) ? &s_e[a] : nullptr;
}

// writes the record anew; false: something in it is not what the list expects
bool Apply(const Entry& e, const uint8_t* d, uint32_t n, std::vector<uint8_t>& out) {
    const uint8_t* q = s_list.data() + e.at; uint32_t left = e.ops, index = 0, p = 0; out.clear(); out.reserve(n + 256);
    auto put = [&](uint32_t type, const uint8_t* v, uint32_t len) {
        if (len > 0xffff) { const uint32_t x[1] = {len}; out.insert(out.end(), {'X', 'X', 'X', 'X', 4, 0}); out.insert(out.end(), (const uint8_t*)x, (const uint8_t*)x + 4); }
        const uint16_t l = len > 0xffff ? 0 : (uint16_t)len; out.insert(out.end(), (uint8_t*)&type, (uint8_t*)&type + 4); out.insert(out.end(), (uint8_t*)&l, (uint8_t*)&l + 2); out.insert(out.end(), v, v + len);
    };
    for (;;) {
        const bool end = p + 6 > n; uint32_t type = 0, len = 0; const uint8_t* v = nullptr;
        if (!end) {
            type = *(uint32_t*)(d + p); len = *(uint16_t*)(d + p + 4); p += 6;
            if (type == 0x58585858) { if (p + 10 > n) return false; const uint32_t big = *(uint32_t*)(d + p); type = *(uint32_t*)(d + p + 4); p += 10; len = big; }
            v = d + p; if (p + len > n) return false; p += len;
        }
        bool keep = !end;
        while (left) {
            const Op& o = *(const Op*)q; if (o.index != index) break;
            const uint8_t* nv = q + sizeof(Op);
            if (o.kind == 2) put(o.type, nv, o.now);
            else {
                if (end || !keep || type != o.type || len != o.was || zng_crc32(0, v, len) != o.crc) return false;
                keep = false; if (o.kind == 0) put(o.type, nv, o.now);
                if (o.kind == 3) {                          // the new length, then pieces: where, how many, the bytes
                    const uint32_t len2 = *(const uint32_t*)nv; if (len2 < len) return false;
                    std::vector<uint8_t> t(len2); memcpy(t.data(), v, len);
                    for (uint32_t a = 4; a + 6 <= o.now;) { const uint32_t at = *(const uint32_t*)(nv + a); const uint32_t cnt = *(const uint16_t*)(nv + a + 4); a += 6; if (at + cnt > len2 || a + cnt > o.now) return false; memcpy(t.data() + at, nv + a, cnt); a += cnt; }
                    put(o.type, t.data(), len2);
                }
            }
            q = nv + o.now; --left;
        }
        if (end) break;
        if (keep) put(type, v, len);
        ++index;
    }
    return !left;
}

int s_at[6] = {-1, -1, -1, -1, -1, -1};   // where each file stands in the load order
bool (__fastcall* o_Header)(uint8_t*, void*);
bool __fastcall Hk_Header(uint8_t* f, void* e) {
    const bool ok = o_Header(f, e); if (!ok || !s_n || U(f, 0x240) == 0x50555247) return ok;
    const Entry* x = Find(f); if (!x) return ok;
    s_at[x->file] = f[0x40c];
    uint8_t& done = s_done[x - s_e];
    uint8_t* stream = *(uint8_t**)(f + 0x10); const uint32_t size = U(f, 0x244), back = U(f, 0x264) + 0x18;
    if (!stream || !size) return ok;
    std::vector<uint8_t> was, now; const bool packed = (U(f, 0x248) & 0x40000) != 0;
    if (U(f, 0x420)) { GameDelete(*(void**)(f + 0x420)); U(f, 0x420) = 0; U(f, 0x424) = 0; }
    if (packed) {
        ((void (__thiscall*)(void*))0x447650)(f); if (!U(f, 0x420)) return ok;
        was.assign(*(uint8_t**)(f + 0x420), *(uint8_t**)(f + 0x420) + U(f, 0x424));
    } else {
        was.resize(size); const uint32_t got = ((uint32_t (__thiscall*)(void*, void*, uint32_t))0xbcd510)(stream, was.data(), size);
        ((void (__thiscall*)(void*, int32_t, uint32_t))(*(void***)stream)[5])(stream, (int32_t)back, *(uint32_t*)0xe2c4d0);
        if (got != size) return ok;
    }
    if ((U(f, 0x248) & ~0x40000u) != (x->flagsWas & ~0x40000u) || !Apply(*x, was.data(), (uint32_t)was.size(), now)) {
        if (done != 2) { done = 2; Log("Data fix: record %08X of %s is not as expected, left alone", U(f, 0x24c), (const char*)f + 0x20); }
        return ok;
    }
    uint8_t* mem = (uint8_t*)GameNew((uint32_t)now.size() + 1); if (!mem) return ok;
    memcpy(mem, now.data(), now.size()); mem[now.size()] = 0;
    if (U(f, 0x420)) GameDelete(*(void**)(f + 0x420));
    *(uint8_t**)(f + 0x420) = mem; U(f, 0x424) = (uint32_t)now.size();
    U(f, 0x248) = x->flagsNow | 0x40000;   // "packed": the engine then takes the pieces from memory
    done = 1; return ok;
}

// What the game would say about its data and scripts, if its log had not been taken out (0x887DA0 only returns). For tests.
FILE* s_say = nullptr; std::vector<uint32_t> s_said; CRITICAL_SECTION s_sayLock;
bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION m; if (!VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)m.BaseAddress + m.RegionSize;
}
int __cdecl Say(const char* fmt, ...) {
    if ((uintptr_t)fmt < 0xd9b000 || (uintptr_t)fmt >= 0xf42000) return 0;
    int letters = 0; for (const char* c = fmt; *c && c < fmt + 400; ++c) { if ((uint8_t)*c < 9 || (uint8_t)*c > 126) return 0; letters += isalpha((uint8_t)*c) != 0; }
    if (letters < 10 || !strchr(fmt, ' ')) return 0;
    va_list a; va_start(a, fmt); va_list t = a; bool ok = true;
    for (const char* c = fmt; *c && ok; ++c) if (*c == '%') {
        ++c; while (*c && strchr("0123456789.-+ #l", *c)) ++c;
        if (*c == 's') { const char* s = va_arg(t, const char*); ok = s && Readable(s, 1); }
        else if (*c && strchr("fgeG", *c)) va_arg(t, double); else if (*c && *c != '%') va_arg(t, int); if (!*c) break;
    }
    char b[1200]; if (ok) vsnprintf(b, sizeof b, fmt, a); else snprintf(b, sizeof b, "(%s)", fmt); va_end(a);
    EnterCriticalSection(&s_sayLock); const uint32_t h = (uint32_t)zng_crc32(0, (const uint8_t*)b, (uint32_t)strlen(b)); bool old = false;
    for (uint32_t x : s_said) if (x == h) { old = true; break; }
    if (!old && s_said.size() < 30000 && s_say) { s_said.push_back(h); for (char* c = b; *c; ++c) if (*c == '\r' || *c == '\n') *c = ' '; fprintf(s_say, "%s\n", b); fflush(s_say); }
    LeaveCriticalSection(&s_sayLock); return 0;
}
}  // namespace

int RecordsFileIndex(int file) { return s_at[file]; }
void RecordsReport(FILE* f, bool all) {
    uint32_t a = 0, b = 0; for (uint8_t d : s_done) { a += d == 1; b += d == 2; }
    fprintf(f, "data fixes: %u records in the list, %u applied so far, %u did not fit\n", s_n, a, b);
    if (all) for (uint32_t i = 0; i < s_n; ++i) if (s_done[i] != 1) fprintf(f, "  %s %.4s %06X %s\n", kFiles[s_e[i].file], (const char*)&s_e[i].type, s_e[i].id, s_done[i] ? "DID NOT FIT" : "not read yet");
}
void RecordsClose() { if (!s_say) return; EnterCriticalSection(&s_sayLock); fclose(s_say); s_say = nullptr; DeleteFileW((g_modDir + L"game.txt").c_str()); LeaveCriticalSection(&s_sayLock); }   // the test is over
void RecordsInstall() {
    if (g_cfg.dbgRemote) {
        InitializeCriticalSection(&s_sayLock); s_say = _wfopen((g_modDir + L"game.txt").c_str(), L"wb"); uint8_t* p = (uint8_t*)0x887da0; DWORD old;
        if (p[0] == 0x33 && p[2] == 0xc3 && p[3] == 0xcc && p[4] == 0xcc && VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) { const int32_t to = (int32_t)((uint8_t*)&Say - p - 5); memcpy(p + 1, &to, 4); p[0] = 0xe9; VirtualProtect(p, 5, old, &old); }
    }
    if (!g_cfg.fixData) return;
    FILE* f = _wfopen((g_modDir + L"fixes.bin").c_str(), L"rb"); if (!f) { Log("Data fixes: fixes.bin is missing"); return; }
    std::vector<uint8_t> z; fseek(f, 0, SEEK_END); z.resize((size_t)ftell(f)); rewind(f); const bool got = z.size() > 12 && fread(z.data(), 1, z.size(), f) == z.size(); fclose(f);
    if (!got || memcmp(z.data(), "F3FX", 4)) { Log("Data fixes: fixes.bin cannot be read"); return; }
    const uint32_t n = *(uint32_t*)&z[4], size = *(uint32_t*)&z[8]; s_list.resize(size); size_t len = size;
    if (zng_uncompress(s_list.data(), &len, z.data() + 12, z.size() - 12) != Z_OK || len != size || (uint64_t)n * sizeof(Entry) > size) { Log("Data fixes: fixes.bin is damaged"); s_list.clear(); return; }
    s_e = (const Entry*)s_list.data(); s_done.assign(n, 0);
    for (uint32_t i = 0; i < n; ++i) s_maybe[(s_e[i].id & 0xffff) >> 3] |= 1 << (s_e[i].id & 7);
    if (GameCodeHook((void*)0x447470, (void*)&Hk_Header, (void**)&o_Header, "reading records")) { s_n = n; Log("Data fixes: %u records", n); }
}
