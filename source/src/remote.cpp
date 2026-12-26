// Debug only ([Debug] dbgRemote=1): commands from a file, for testing. Fallout3Reborn\cmd.txt is read a few times a second
// and deleted; the answers go to Fallout3Reborn\out.txt. One command a line, see Run() below.
#include <windows.h>
#include <mmsystem.h>
#include <psapi.h>
#include "common.h"
#include <stdio.h>
#include <tlhelp32.h>
#include <sstream>
#include <algorithm>
static std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }
#include <math.h>
#include <deque>
#include <map>

volatile LONG g_shotWanted = 0;
char g_shotName[64];
static int g_crop[4];
static volatile LONG g_remoteFrames = 0;

bool ReadMem(uint32_t a, void* o, size_t n) { SIZE_T g = 0; return ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)a, o, n, &g) && g == n; }

static void Describe(DWORD a, std::string& out) {
    HMODULE m = nullptr; wchar_t path[MAX_PATH]; char b[128];
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)(uintptr_t)a, &mbi, sizeof(mbi)) || !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE))) return;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(uintptr_t)a, &m) || !m || !GetModuleFileNameW(m, path, MAX_PATH)) {
        snprintf(b, sizeof(b), " %08lX", a); out += b; return; }
    const wchar_t* nm = wcsrchr(path, L'\\'); nm = nm ? nm + 1 : path;
    if (m == GetModuleHandleW(nullptr)) snprintf(b, sizeof(b), " %08lX", a); else snprintf(b, sizeof(b), " %ls+%lX", nm, a - (DWORD)(uintptr_t)m);
    out += b;
}
void DumpStacks(FILE* f, DWORD only, int maxWords) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te = {sizeof(te)};
    DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self || (only && te.th32ThreadID != only)) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (!t) continue;
        CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        static DWORD stack[1024]; SIZE_T got = 0;
        if (SuspendThread(t) != (DWORD)-1) {
            if (GetThreadContext(t, &c)) for (SIZE_T want = sizeof(stack); want >= 256 && !got; want /= 2)
                if (!ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)c.Esp, stack, want, &got)) got = 0;
            ResumeThread(t);
        }
        CloseHandle(t);
        std::string s; Describe(c.Eip, s); s += " <-";
        for (SIZE_T i = 0; i < got / 4 && (int)i < maxWords; ++i) Describe(stack[i], s);
        if (f) fprintf(f, "thread %lu:%s\n", te.th32ThreadID, s.c_str()); else Log("thread %lu:%s", te.th32ThreadID, s.substr(0, 3000).c_str());
    }
    CloseHandle(snap);
}

// Where the main thread spends its time: its place is looked at every millisecond.
static void Prof(FILE* f, int ms) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, GetWindowThreadProcessId(g_hwnd, nullptr)); if (!t) return;
    std::map<std::string, int> at, from; int n = 0; timeBeginPeriod(1);
    for (DWORD t0 = timeGetTime(); timeGetTime() - t0 < (DWORD)ms; Sleep(1)) {
        CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL; static DWORD st[512]; SIZE_T got = 0;
        if (SuspendThread(t) == (DWORD)-1) break;
        if (GetThreadContext(t, &c)) ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)c.Esp, st, sizeof st, &got);
        ResumeThread(t);
        HMODULE m = nullptr; char name[MAX_PATH] = "?", b[96]; GetModuleHandleExA(6, (LPCSTR)(uintptr_t)c.Eip, &m); if (m) GetModuleFileNameA(m, name, MAX_PATH);
        const char* sn = strrchr(name, '\\'); sn = sn ? sn + 1 : name; const bool exe = (uintptr_t)m == 0x400000;
        if (exe) snprintf(b, sizeof b, "exe %06X", (unsigned)(c.Eip & ~0xffu)); else snprintf(b, sizeof b, "%s +%06X", sn, (unsigned)((c.Eip - (uintptr_t)m) & ~0xffu));
        ++at[b]; ++n;
        std::string chain; int k = 0; for (SIZE_T i = 0; i < got / 4 && k < 4; ++i) if (st[i] > 0x401005 && st[i] < 0xd99000 && *(const uint8_t*)(uintptr_t)(st[i] - 5) == 0xE8) { snprintf(b, sizeof b, " %06X", (unsigned)st[i]); chain += b; ++k; }
        ++from[(exe ? "exe" : sn) + chain];
    }
    CloseHandle(t);
    for (auto* m : {&at, &from}) { std::vector<std::pair<int, std::string>> v; for (auto& e : *m) v.push_back({e.second, e.first}); std::sort(v.rbegin(), v.rend()); fprintf(f, "-- of %d\n", n); for (size_t i = 0; i < v.size() && i < 22; ++i) fprintf(f, "%4d %s\n", v[i].first, v[i].second.c_str()); }
}

// Every thread: where it starts, and the processor time it took over ms.
typedef LONG (WINAPI* NtQIT)(HANDLE, int, void*, ULONG, ULONG*);
static double CpuMs(HANDLE t) { FILETIME a, b, k, u; if (!GetThreadTimes(t, &a, &b, &k, &u)) return 0; return (((uint64_t)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((uint64_t)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 1e4; }
static void Threads(FILE* f, int ms) {
    static NtQIT q = (NtQIT)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
    struct T { DWORD id; HANDLE h; double t; }; std::vector<T> v; THREADENTRY32 te = {sizeof(te)}; HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) if (te.th32OwnerProcessID == GetCurrentProcessId()) if (HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID)) v.push_back({te.th32ThreadID, h, CpuMs(h)});
    CloseHandle(snap); Sleep(ms);
    for (auto& t : v) {
        const double d = CpuMs(t.h) - t.t; void* st = nullptr; if (q) q(t.h, 9, &st, 4, nullptr);
        if (d > ms * 0.002) { HMODULE m = nullptr; char n[MAX_PATH] = "?"; GetModuleHandleExA(6, (LPCSTR)st, &m); if (m) GetModuleFileNameA(m, n, MAX_PATH); const char* sn = strrchr(n, '\\'); fprintf(f, "%6lu %5.1f%% pri %d start %s+%X\n", t.id, d * 100 / ms, GetThreadPriority(t.h), sn ? sn + 1 : n, (unsigned)((uintptr_t)st - (uintptr_t)m)); }
        CloseHandle(t.h);
    }
}
// Samples of one thread (0: the game's main one) to a file, for the tools: place and the return addresses on its stack.
static void Samples(FILE* f, int ms, DWORD id, const std::string& name) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id ? id : GetWindowThreadProcessId(g_hwnd, nullptr)); if (!t) { fprintf(f, "no thread\n"); return; }
    FILE* o = _wfopen((g_modDir + std::wstring(name.begin(), name.end())).c_str(), L"wb"); if (!o) { CloseHandle(t); return; }
    HMODULE mods[256]; DWORD need = 0; EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need); const uint32_t nm = std::min<uint32_t>(256, need / 4); fwrite(&nm, 4, 1, o);
    struct R { uint32_t a, b; }; std::vector<R> code;
    for (uint32_t i = 0; i < nm; ++i) { MODULEINFO mi = {}; GetModuleInformation(GetCurrentProcess(), mods[i], &mi, sizeof mi); char n[64] = {}; GetModuleBaseNameA(GetCurrentProcess(), mods[i], n, 63); const uint32_t v[2] = {(uint32_t)(uintptr_t)mi.lpBaseOfDll, mi.SizeOfImage}; fwrite(v, 4, 2, o); fwrite(n, 1, 64, o); code.push_back({v[0], v[0] + v[1]}); }
    timeBeginPeriod(1); int n = 0; static uint32_t st[3072]; static uint32_t rec[260];
    const int64_t f1 = PerfNow(); LARGE_INTEGER fr; QueryPerformanceFrequency(&fr);
    for (int64_t next = f1; (PerfNow() - f1) * 1000 / fr.QuadPart < ms;) {
        next += fr.QuadPart / 2000; while (PerfNow() < next) YieldProcessor();
        CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL; SIZE_T got = 0;
        if (SuspendThread(t) == (DWORD)-1) break;
        if (GetThreadContext(t, &c)) { MEMORY_BASIC_INFORMATION mb; size_t len = sizeof st; if (VirtualQuery((void*)(uintptr_t)c.Esp, &mb, sizeof mb)) len = std::min<size_t>(len, (uintptr_t)mb.BaseAddress + mb.RegionSize - c.Esp); ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)c.Esp, st, len, &got); }
        ResumeThread(t);
        uint32_t k = 1; rec[k++] = c.Eip;
        for (SIZE_T i = 0; i < got / 4 && k < 250; ++i) for (auto& m : code) if (st[i] > m.a + 0x1000 && st[i] < m.b) {
            const uint8_t* q = (const uint8_t*)(uintptr_t)st[i]; uint8_t w[7]; if (!ReadMem(st[i] - 7, w, 7)) break;
            if (w[2] == 0xE8 || (w[5] == 0xFF && (w[6] & 0x38) == 0x10) || (w[4] == 0xFF && (w[5] & 0x38) == 0x10) || (w[1] == 0xFF && (w[2] & 0x38) == 0x10)) rec[k++] = st[i];
            (void)q; break; }
        rec[0] = k - 1; fwrite(rec, 4, k, o); ++n;
    }
    fclose(o); CloseHandle(t); fprintf(f, "%d samples\n", n);
}
// [10770ac]+1a0  ->  address
static uint32_t Eval(const char*& p) {
    uint32_t v = 0; bool first = true; int sign = 1;
    while (*p && *p != ' ' && *p != ']') {
        uint32_t t = 0;
        if (*p == '+') { sign = 1; ++p; continue; }
        if (*p == '-') { sign = -1; ++p; continue; }
        if (*p == '[') { ++p; uint32_t a = Eval(p); if (*p == ']') ++p; if (!ReadMem(a, &t, 4)) t = 0; }
        else { char* e; t = strtoul(p, &e, 16); if (e == p) break; p = e; }
        v += sign * t; first = false; sign = 1;
    }
    (void)first;
    return v;
}
static void Find(FILE* f, const std::string& hex) {
    std::vector<uint8_t> pat; std::istringstream is(hex); std::string t;
    while (is >> t) pat.push_back((uint8_t)strtoul(t.c_str(), nullptr, 16));
    if (pat.size() < 3) { fprintf(f, "too short\n"); return; }
    std::vector<uint8_t> buf(1 << 20); int n = 0;
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t a = 0x10000; a < 0xFFFE0000u && n < 40 && VirtualQuery((void*)a, &mbi, sizeof(mbi));) {
        uintptr_t b = (uintptr_t)mbi.BaseAddress; size_t sz = mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (mbi.Protect & 0xEE))
            for (size_t o = 0; o < sz && n < 40; o += buf.size() - 64) {
                SIZE_T g = 0; size_t w = std::min(buf.size(), sz - o);
                if (!ReadProcessMemory(GetCurrentProcess(), (void*)(b + o), buf.data(), w, &g)) continue;
                for (size_t i = 0; i + pat.size() <= g && n < 40; ++i)
                    if (buf[i] == pat[0] && !memcmp(&buf[i], pat.data(), pat.size()) && &buf[0] != (uint8_t*)(b + o)) { fprintf(f, "  %08X\n", (unsigned)(b + o + i)); ++n; }
            }
        if (b + sz <= a) break;
        a = b + sz;
    }
    fprintf(f, "%d found\n", n);
}
// the commanded controller
static XINPUT_GAMEPAD s_pad; static DWORD s_padUntil = 0; static bool s_padOn = false;
static void PadCommand(const std::string& k, int ms, bool waits = true) {
    if (k == "off") { s_padOn = false; return; }
    XINPUT_GAMEPAD g = {};
    std::istringstream is(k); std::string t;
    static const struct { const char* n; WORD b; } kB[] = {{"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000}, {"y", 0x8000}, {"lb", 0x100}, {"rb", 0x200}, {"start", 0x10}, {"back", 0x20},
        {"up", 1}, {"down", 2}, {"left", 4}, {"right", 8}, {"l3", 0x40}, {"r3", 0x80}};
    while (std::getline(is, t, '+')) {
        for (auto& b : kB) if (t == b.n) g.wButtons |= b.b;
        if (t == "lt") g.bLeftTrigger = 255;
        if (t == "rt") g.bRightTrigger = 255;
        if (t.size() > 3 && t[2] == '=') {
            SHORT v = (SHORT)(std::max(-1.0, std::min(1.0, atof(t.c_str() + 3))) * 32767);
            if (t[0] == 'l' && t[1] == 'x') g.sThumbLX = v; else if (t[0] == 'l') g.sThumbLY = v; else if (t[1] == 'x') g.sThumbRX = v; else g.sThumbRY = v;
        }
    }
    s_pad = g; s_padUntil = GetTickCount() + ms; s_padOn = true;
    if (waits) Sleep(ms);
}
bool RemotePad(XINPUT_GAMEPAD& g) {
    if (!s_padOn) return false;
    if ((int)(s_padUntil - GetTickCount()) > 0) g = s_pad; else memset(&g, 0, sizeof(g));
    return true;
}

// ------------------------------------------------------------------ keyboard and mouse, as the game reads them (input.cpp)
struct KeyEv { int dik; int dx, dy, btn; DWORD ms; };
static uint8_t s_keys[256]; static int s_mx = 0, s_my = 0, s_mb = 0, s_mz = 0;
void RemoteKeys(uint8_t* keys) { for (int i = 0; i < 256; ++i) if (s_keys[i]) keys[i] = 0x80; }
void RemoteMouse(LONG* x, LONG* y, LONG* z, BYTE* b) { *x += InterlockedExchange((LONG*)&s_mx, 0); *y += InterlockedExchange((LONG*)&s_my, 0); *z += InterlockedExchange((LONG*)&s_mz, 0); if (s_mb & 1) b[0] = 0x80; if (s_mb & 2) b[1] = 0x80; }
// the same keys one after the other, as the menus and the console read them (0xBE9190: 1 down, 2 up)
static CRITICAL_SECTION s_evCs; static bool s_evOk = false; static std::deque<std::pair<int, int>> s_ev; static int (__fastcall* o_NextKey)(void*, void*, int*);
static int __fastcall Hk_NextKey(void* c, void* e, int* key) { EnterCriticalSection(&s_evCs); if (!s_ev.empty()) { const auto v = s_ev.front(); s_ev.pop_front(); LeaveCriticalSection(&s_evCs); *key = v.first; return v.second; } LeaveCriticalSection(&s_evCs); return o_NextKey(c, e, key); }
static void (__fastcall* o_DropKeys)(void*); static void __fastcall Hk_DropKeys(void* c) { EnterCriticalSection(&s_evCs); s_ev.clear(); LeaveCriticalSection(&s_evCs); o_DropKeys(c); }      // the game forgets what was typed before a menu
static void KeyEvent(int dik, bool down) { if (!s_evOk) return; EnterCriticalSection(&s_evCs); s_ev.push_back({dik, down ? 1 : 2}); LeaveCriticalSection(&s_evCs); }
void RemoteKeySet(int dik, bool on) { dik &= 255; if ((s_keys[dik] != 0) != on) KeyEvent(dik, on); s_keys[dik] = on; }
void RemoteMouseAdd(int x, int y, int z) { s_mx += x; s_my += y; s_mz += z; }
void RemoteButton(int b) { s_mb = b; }
void ProbeCommand(FILE* f, const std::string& c, std::istringstream& is); void Fuzz(FILE* f, int sec, uint32_t seed, const std::string& kind);
static int Dik(const std::string& k) {
    static const struct { const char* n; int d; } t[] = {{"esc", 1}, {"1", 2}, {"2", 3}, {"3", 4}, {"4", 5}, {"5", 6}, {"6", 7}, {"7", 8}, {"8", 9}, {"9", 10}, {"0", 11}, {"tab", 15}, {"q", 16}, {"w", 17}, {"e", 18}, {"r", 19}, {"t", 20},
        {"y", 21}, {"u", 22}, {"i", 23}, {"o", 24}, {"p", 25}, {"enter", 28}, {"ctrl", 29}, {"a", 30}, {"s", 31}, {"d", 32}, {"f", 33}, {"g", 34}, {"h", 35}, {"j", 36}, {"k", 37}, {"l", 38}, {"tilde", 41}, {"shift", 42}, {"z", 44}, {"x", 45},
        {"c", 46}, {"v", 47}, {"b", 48}, {"n", 49}, {"m", 50}, {"space", 57}, {"f1", 59}, {"f2", 60}, {"f3", 61}, {"x", 45}, {"f5", 63}, {"f9", 67}, {"up", 200}, {"left", 203}, {"right", 205}, {"down", 208}, {"back", 14}, {"alt", 56}, {"f10", 68}};
    for (auto& e : t) if (k == e.n) return e.d;
    return 0;
}
// ------------------------------------------------------------------ on the game's own thread
static std::deque<std::string> s_console; static CRITICAL_SECTION s_cs; static bool s_csOk = false;
bool ConsoleRun(const char* line);                      // engine.cpp
// Questions to the game's own functions, asked on its own thread:
// talk <topic> <speaker> [listener] [times]: which answers it picks (0x564650); ask <answer> <speaker> [listener]: do the conditions hold (0x5ADE90);
// tell <console command>: the command and what the console says to it;
// perk <perk> <owner> <weapon> <target>: does each effect of the perk count (BGSEntryPointPerkEntry's first function)
static std::string s_answer; static volatile bool s_answered = false; static bool s_listen = false; static std::string s_heard;
static int __cdecl Hk_Print(const char* fmt, ...) { if (!s_listen) return 0; char b[1000]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); s_heard += "  | "; s_heard += b; s_heard += "\n"; return 0; }
static void ConsoleSay(const std::string& l) {      // what the console would show comes back as text
    static bool hooked = false; static void* o = nullptr; if (!hooked) { hooked = true; GameCodeHook((void*)0x6195d0, (void*)&Hk_Print, &o, "the console's text"); }
    uint8_t* tls = (*(uint8_t***)(__readfsdword(0x18) + 0x2c))[*(uint32_t*)0x1179af4]; const uint8_t was = tls[0x250]; s_heard.clear(); s_listen = true; tls[0x250] = 1; ConsoleRun(l.c_str()); tls[0x250] = was; s_listen = false;
}
static uint32_t s_markRef, s_markId;
static std::string AskGame(const std::string& q) {
    if (q.compare(0, 4, "tell") == 0) { ConsoleSay(q.substr(5)); return "\n" + s_heard; }
    std::istringstream is(q); std::string c, a, b, d, e; is >> c >> a >> b >> d >> e; char t[200]; std::string r;
    if (c == "mtell") {          // mtell <command>: the console's answer, with the marked person selected
        uint8_t* ref = ((uint8_t* (__cdecl*)(uint32_t))0x455190)(s_markId); if (!ref) return "gone"; void **sel = (void**)(*(uint8_t**)0x1075b24 + 0xf0), *was = *sel; *sel = ref; ConsoleSay(q.substr(6)); *sel = was; return "\n" + s_heard; }
    if (c == "mset") {           // mset <offset, hexadecimal> <value, hexadecimal> [mask]: a number in the marked person's memory
        uint8_t* ref = ((uint8_t* (__cdecl*)(uint32_t))0x455190)(s_markId); if (!ref) return "gone"; uint32_t& v = *(uint32_t*)(ref + strtoul(a.c_str(), nullptr, 16)); const uint32_t was = v; if (!b.empty()) v |= strtoul(b.c_str(), nullptr, 16); snprintf(t, sizeof t, "%08X -> %08X", was, v); return t; }
    if (c == "bugtest") { std::string BugTest(int); return BugTest(atoi(a.c_str())); }
    if (c == "nulltest") {       // the game's own code is given nothing to work with: rescue.cpp
        const int x = ((int (__thiscall*)(void*))0x4d3430)(nullptr); return "went on, answer " + std::to_string(x); }
    if (c == "howmany") {        // howmany <base form, 0: made while playing>: how many of these things are in the player's cell
        const uint32_t id = strtoul(a.c_str(), nullptr, 16); uint8_t* p = *(uint8_t**)0x107a104; uint8_t* cell = p ? *(uint8_t**)(p + 0x3c) : nullptr; if (!cell) return "no cell"; int n = 0, gone = 0, all = 0; r = "";
        struct Node { uint8_t* ref; Node* next; }; for (Node* o = (Node*)(cell + 0xac); o; o = o->next) { uint8_t* q = o->ref; if (!q) continue; ++all; uint8_t* base = *(uint8_t**)(q + 0x1c); if (id ? !base || *(uint32_t*)(base + 0xc) != id : *(uint32_t*)(q + 0xc) >> 24 != 0xff) continue; ++n; if (*(uint32_t*)(q + 8) & 0x820) ++gone; if (n <= 12) { snprintf(t, 200, " %08X(%08X,%x)", *(uint32_t*)(q + 0xc), base ? *(uint32_t*)(base + 0xc) : 0, *(uint32_t*)(q + 8)); r += t; } }
        snprintf(t, 200, "%d of %d, %d of them off:", n, all, gone); return t + r; }
    if (c == "ash") {            // the piles of ash and goo in every loaded thing's place: whose, and whether he lives
        extern int g_ashGone; int n = 0, alive = 0, off = 0; r = ""; uint8_t* const* tab = *(uint8_t* const* const*)0x107c0a8; const uint32_t many = *(uint32_t*)0x107c0c4; (void)tab; (void)many;
        std::vector<uint8_t*> cells; uint8_t* p = *(uint8_t**)0x107a104; uint8_t* own = p ? *(uint8_t**)(p + 0x3c) : nullptr; if (own) cells.push_back(own);
        for (uint32_t i = 0; tab && i < many; ++i) if (tab[i]) { uint8_t* q = *(uint8_t**)(tab[i] + 0x3c); bool old = !q; for (uint8_t* x : cells) old |= x == q; if (!old) cells.push_back(q); }
        struct Node { uint8_t* ref; Node* next; }; for (uint8_t* q : cells) for (Node* o = (Node*)(q + 0xac); o; o = o->next) { uint8_t* x = o->ref; if (!x) continue; void* base = *(void**)(x + 0x1c); if (!base || (base != *(void**)0x1071698 && base != *(void**)0x107169c)) continue; ++n; if (*(uint32_t*)(x + 8) & 0x820) ++off;
            uint8_t* who = ((uint8_t* (__thiscall*)(void*))0x40c8d0)(x + 0x40); if (who && !((char (__thiscall*)(void*, int))(*(void***)who)[0x22c / 4])(who, 0)) ++alive; }
        snprintf(t, 200, "%d piles in %d places, %d of somebody alive, %d off; taken away so far %d", n, (int)cells.size(), alive, off, g_ashGone); return t; }
    if (c == "pdrop") {          // pdrop <base form> <how many>: the player drops them, as in the Pip-Boy
        uint8_t* p = *(uint8_t**)0x107a104; uint8_t* f = ((uint8_t* (__cdecl*)(uint32_t))0x455190)(strtoul(a.c_str(), nullptr, 16)); if (!p || !f) return "no such thing"; float at[3] = {}; ((char (__thiscall*)(void*, void*, float*, int, int))0x785750)(p, f, at, 1, 1);
        ((void* (__thiscall*)(void*, void*, void*, int, float*, void*))(*(void***)p)[0x3c8 / 4])(p, f, nullptr, atoi(b.c_str()), at, nullptr); snprintf(t, 200, "at %.0f %.0f %.0f", at[0], at[1], at[2]); return t; }
    if (c == "pick") {           // pick <base form>: the player takes (activates) the first of these things in his cell
        const uint32_t id = strtoul(a.c_str(), nullptr, 16); uint8_t* p = *(uint8_t**)0x107a104; uint8_t* cell = p ? *(uint8_t**)(p + 0x3c) : nullptr; if (!cell) return "no cell";
        struct Node { uint8_t* ref; Node* next; }; for (Node* o = (Node*)(cell + 0xac); o; o = o->next) { uint8_t* r = o->ref; uint8_t* base = r ? *(uint8_t**)(r + 0x1c) : nullptr; if (!base || *(uint32_t*)(base + 0xc) != id || (*(uint32_t*)(r + 8) & 0x820)) continue;
            const bool ok = ((char (__thiscall*)(void*, void*, int, int, int))0x4ee000)(r, p, 0, 0, 1) != 0; return ok ? "taken" : "not taken"; }
        return "none here"; }
    if (c == "ropen" || c == "rclick") {      // ropen <n>: the Repair window for the n-th entry of the Pip-Boy's list; rclick <0/1>: its first other entry is clicked, 1: with none chosen
        auto menu = [](uint32_t id) { uint8_t* m = ((uint8_t* (__cdecl*)(uint32_t))0xbeaf00)(id); return m ? ((uint8_t* (__thiscall*)(void*))0xbeab90)(m) : nullptr; };
        struct Item { uint8_t *tile, *data; }; struct Node { Item* it; Node* next; }; uint8_t* m = menu(c == "ropen" ? 0x3ea : 0x40b); if (!m) return "no such menu"; int n = 0;
        if (c == "ropen") { for (Node* o = (Node*)(m + 0x98); o; o = o->next) if (o->it && n++ == atoi(a.c_str())) { *(uint8_t**)0x1076864 = o->it->data; ((void (__cdecl*)(void*))0x672d90)(o->it->data); return "open"; } return "only " + std::to_string(n); }
        uint8_t* pick = nullptr; for (Node* o = (Node*)(m + 0x60); o; o = o->next) if (o->it) { ++n; if (!pick && o->it->data != *(uint8_t**)0x1076eec) pick = o->it->tile; } if (!pick) return "nothing to repair with, " + std::to_string(n);
        *(uint8_t**)(m + 0x6c) = atoi(a.c_str()) ? nullptr : pick; ((void (__thiscall*)(void*, int, void*))(*(void***)m)[3])(m, 0xe, pick); return "clicked, before: " + std::to_string(n); }
    if (c == "mpage") { bool MenuPage(int); return MenuPage((int)strtoul(a.c_str(), nullptr, 16)) ? "shown" : "no menu"; }      // a page of the Settings menu
    if (c == "mclick") {         // mclick <menu's class, hexadecimal> <button>
        uint8_t* m = ((uint8_t* (__cdecl*)(uint32_t))0xbeaf00)(strtoul(a.c_str(), nullptr, 16)); if (m) m = ((uint8_t* (__thiscall*)(void*))0xbeab90)(m); if (!m) return "no such menu";
        ((void (__thiscall*)(void*, int, void*))(*(void***)m)[3])(m, atoi(b.c_str()), nullptr); return "pressed"; }
    auto form = [](const std::string& x) { return x.empty() ? (uint8_t*)nullptr : ((uint8_t* (__cdecl*)(uint32_t))0x455190)(strtoul(x.c_str(), nullptr, 16)); };
    uint8_t *A = form(a), *B = form(b), *D = form(d.empty() ? "14" : d); if (!A || !B || !D) return "no such thing: " + std::string(!A ? a : !B ? b : d);
    if (c == "talk") {
        std::vector<std::pair<uint32_t, int>> seen; int n = e.empty() ? 1 : atoi(e.c_str());
        for (int i = 0; i < n; ++i) { uint8_t x = 0; uint8_t* f = ((uint8_t* (__cdecl*)(uint8_t*, uint8_t*, uint8_t*, uint8_t*, int, int, int))0x564650)(A, &x, B, D, 0, 0, 0);
            const uint32_t id = f ? *(uint32_t*)(f + 0xc) : 0; bool old = false; for (auto& s : seen) if (s.first == id) { ++s.second; old = true; } if (!old) seen.push_back({id, 1}); }
        for (auto& s : seen) { snprintf(t, 200, "%08X x%d  ", s.first, s.second); r += t; } return r;
    }
    if (c == "ask") { uint8_t x = 0; const bool ok = ((uint8_t (__thiscall*)(void*, void*, void*, uint8_t*, int))0x5ade90)(A + 0x18, B, D, &x, 0) != 0; return ok ? "yes" : "no"; }
    if (c == "perk") {      // here: a perk, b owner, d weapon, e target
        uint8_t* T = form(e); if (!T) return "no target"; void* args[3] = {B, D, T};
        for (int o = 0x18; o < 0x90; o += 4) { uint32_t v[2]; if (!ReadMem((uint32_t)(uintptr_t)A + o, v, 8) || !v[0]) continue; uint32_t vt = 0; if (!ReadMem(v[0], &vt, 4) || vt != 0xde1d74) continue;
            for (uint32_t* n = (uint32_t*)(A + o); n && n[0]; n = (uint32_t*)n[1]) { uint8_t* en = (uint8_t*)n[0]; if (*(uint32_t*)en != 0xde1d74) continue;
                const bool ok = en[10] == 3 && ((uint8_t (__thiscall*)(void*, uint32_t, void**))0x5464c0)(en, 3, args) != 0; snprintf(t, 200, "effect %d (point %d, %d parts): %s  ", (int)en[4], (int)en[8], (int)en[10], ok ? "counts" : "does not count"); r += t; }
            return r; }
        return "no effects found";
    }
    return "?";
}
static volatile float s_turnZ = 0, s_turnX = 0, s_walk = 0;
static void TurnTick() {       // debug: the player turns (degrees a second) and walks (units a second) by himself
    extern float g_dt; uint8_t* p = *(uint8_t**)0x107a104; if (!p || (s_turnZ == 0 && s_turnX == 0 && s_walk == 0)) return;
    float* r = (float*)(p + 0x20); r[2] += s_turnZ * 0.01745329f * g_dt; r[0] += s_turnX * 0.01745329f * g_dt;
}
void RemoteGameTick() { { void HeapTick(), PlayerTick(); HeapTick(); PlayerTick(); }
    TurnTick();
    if (!s_csOk) return;
    EnterCriticalSection(&s_cs); std::string l; if (!s_console.empty()) { l = s_console.front(); s_console.pop_front(); } LeaveCriticalSection(&s_cs);
    if (!l.empty() && l[0] == '@') { s_answer = AskGame(l.substr(1)); MemoryBarrier(); s_answered = true; return; }
    if (!l.empty() && l[0] == '#') {     // "#<reference> <command>": as if it had been clicked in the console
        uint8_t* ref = ((uint8_t* (__cdecl*)(uint32_t))0x455190)(strtoul(l.c_str() + 1, nullptr, 16)); void** sel = (void**)(*(uint8_t**)0x1075b24 + 0xf0), *was = *sel;
        if (ref) { *sel = ref; Log("Console: %s -> %d", l.c_str(), ConsoleRun(l.c_str() + 10)); *sel = was; } return; }
    if (!l.empty()) Log("Console: %s -> %d", l.c_str(), ConsoleRun(l.c_str()));
}
// film <name> <pictures> <a second>: what the screen shows, 1280 wide, each picture the same step of the game's time later (raw 4:2:0)
void RemoteConsole(const std::string& s);
static struct { FILE* f; volatile int left; int w, h; } s_film = {};
static void FilmFrame(IDirect3DDevice9* dev) {
    if (s_film.left <= 0 || !s_film.f) return;
    IDirect3DSurface9 *bb = nullptr, *rt = nullptr, *sys = nullptr; D3DSURFACE_DESC d; D3DLOCKED_RECT r;
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && SUCCEEDED(bb->GetDesc(&d))) {
        const int w = 1280, h = (int)(1280.0 * d.Height / d.Width / 2 + 0.5) * 2;
        if (!s_film.w) { s_film.w = w; s_film.h = h; const int hd[4] = {0x4d4c4946, w, h, s_film.left}; fwrite(hd, 4, 4, s_film.f); }
        // by halves, so that every point of the picture counts
        IDirect3DSurface9* from = bb; from->AddRef(); int fw = d.Width, fh = d.Height;
        while (from) {
            const bool last = fw / 2 <= w; const int tw = last ? w : fw / 2, th = last ? h : fh / 2; IDirect3DSurface9* to = nullptr;
            if (FAILED(dev->CreateRenderTarget(tw, th, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &to, nullptr)) || FAILED(dev->StretchRect(from, nullptr, to, nullptr, D3DTEXF_LINEAR))) { if (to) to->Release(); from->Release(); from = nullptr; break; }
            from->Release(); from = nullptr; if (last) { rt = to; break; } from = to; fw = tw; fh = th;
        }
        if (rt && SUCCEEDED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr)) && SUCCEEDED(dev->GetRenderTargetData(rt, sys)) && SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
            std::vector<uint8_t> Y(w * h), U(w * h / 4), V(w * h / 4);
            for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) {
                int sr = 0, sg = 0, sb = 0;
                for (int k = 0; k < 4; ++k) { const uint8_t* p = (uint8_t*)r.pBits + (y + (k >> 1)) * r.Pitch + 4 * (x + (k & 1)); const int B = p[0], G = p[1], R = p[2]; sr += R; sg += G; sb += B; Y[(y + (k >> 1)) * w + x + (k & 1)] = (uint8_t)((47 * R + 157 * G + 16 * B + 128) / 256 + 16); }
                const int i = y / 2 * (w / 2) + x / 2; U[i] = (uint8_t)((-26 * sr - 87 * sg + 112 * sb + 512) / 1024 + 128); V[i] = (uint8_t)((112 * sr - 102 * sg - 10 * sb + 512) / 1024 + 128);
            }
            sys->UnlockRect(); fwrite(Y.data(), 1, Y.size(), s_film.f); fwrite(U.data(), 1, U.size(), s_film.f); fwrite(V.data(), 1, V.size(), s_film.f);
        }
    }
    if (sys) sys->Release(); if (rt) rt->Release(); if (bb) bb->Release();
    --s_film.left;
}
static void Shot(FILE* f, int kind) { InterlockedExchange(&g_shotWanted, kind); for (int i = 0; i < 100 && g_shotWanted; ++i) Sleep(50); fprintf(f, g_shotWanted ? "no frame\n" : "saved\n"); }
static void Note(const char* t) { if (FILE* n = _wfopen((g_modDir + L"times.txt").c_str(), L"a")) { fprintf(n, "%s\n", t); fclose(n); } }      // (goes on over restarts)
void CamLogNow(); void DrawListNow(); bool BsaExtract(FILE* f, const std::string& bsa, const std::string& pat);
static void Run(FILE* f, const std::string& line) {
    std::istringstream is(line); std::string c; is >> c;
    if (c.empty()) return;
    fprintf(f, "> %s\n", line.c_str());
    if (c == "quit") { fclose(f); Log("Debug remote: quit"); std::string a; is >> a; if (a == "clean") { RecordsClose(); DeleteFileW((g_modDir + L"out.txt").c_str()); DeleteFileW((g_modDir + L"test.ini").c_str()); } TerminateProcess(GetCurrentProcess(), 0); }
    else if (c == "records") { std::string w; is >> w; RecordsReport(f, w == "all"); }
    else if (c == "where") {     // where <reference>... or where @<list in the mod's folder>: where things are: by the record, and by what is drawn
        std::vector<uint32_t> L; std::string w; while (is >> w) if (w[0] == '@') { FILE* t = _wfopen((g_modDir + Wide(w.substr(1))).c_str(), L"rb"); char l[64]; while (t && fgets(l, sizeof l, t)) L.push_back(strtoul(l, nullptr, 16)); if (t) fclose(t); } else L.push_back(strtoul(w.c_str(), nullptr, 16));
        for (uint32_t id : L) {
            const uint8_t* r = ((const uint8_t* (__cdecl*)(uint32_t))0x455190)(id); if (!r) { fprintf(f, "%08X -\n", id); continue; }
            const float* p = (const float*)(r + 0x2c); const uint8_t* m = *(const uint8_t* const*)(r + 0x5c); m = m ? *(const uint8_t* const*)(m + 0x14) : nullptr; const float* q = m ? (const float*)(m + 0x8c) : nullptr;
            fprintf(f, "%08X %.2f %.2f %.2f", id, p[0], p[1], p[2]); if (q) fprintf(f, " drawn %.2f %.2f %.2f", q[0], q[1], q[2]); fprintf(f, " flags %X\n", *(const uint32_t*)(r + 8));
        }
    }
    else if (c == "tree") {      // tree [3]: the first-person (or third-person) body's nodes: place in their parent, place in the world
        int third = 0; is >> third; const uint8_t* p = *(uint8_t**)0x107a104; const uint8_t* r = nullptr;
        if (p) { if (third) { r = *(const uint8_t* const*)(p + 0x5c); r = r ? *(const uint8_t* const*)(r + 0x14) : nullptr; } else r = *(const uint8_t* const*)(p + 0x5f0); }
        struct W { static void Go(FILE* f, const uint8_t* n, int d) {
            const float* l = (const float*)(n + 0x58), * w = (const float*)(n + 0x8c); const char* nm = *(const char* const*)(n + 8);
            fprintf(f, "%*s%s [%p] %.2f %.2f %.2f | %.2f %.2f %.2f fl %x\n", d, "", nm ? nm : "-", n, l[0], l[1], l[2], w[0], w[1], w[2], *(const uint32_t*)(n + 0x30));
            const void* isNode = ((void* (__thiscall*)(const void*))(*(void***)n)[3])(n); if (!isNode || d > 40) return;      // AsNode
            const uint8_t* const* ch = *(const uint8_t* const* const*)(n + 0xa0); const int c = *(const uint16_t*)(n + 0xa6); for (int i = 0; ch && i < c; ++i) if (ch[i]) Go(f, ch[i], d + 1);
        } };
        if (r) W::Go(f, r, 0); else fprintf(f, "none\n");
    }
    else if (c == "bobon") {     // bobon <name>: like bob, until the next bobon without a name
        extern FILE* g_bobLog; std::string nm; is >> nm; FILE* b = g_bobLog; g_bobLog = nullptr; Sleep(50); if (b) fclose(b); if (!nm.empty()) g_bobLog = _wfopen((g_modDir + Wide(nm + ".txt")).c_str(), L"wb");
    }
    else if (c == "seqs") {      // the first-person body's running animations
        const uint8_t* p = *(uint8_t**)0x107a104; const uint8_t* a = p ? *(const uint8_t* const*)(p + 0x5ec) : nullptr;
        for (int k = 0; a && k < 8; ++k) { const uint8_t* q = *(const uint8_t* const*)(a + 0xe0 + 4 * k); const int16_t g = *(const int16_t*)(a + 0x4c + 2 * k); if (!q) continue;
            const float* w = (const float*)q; fprintf(f, " %d group %04x %s w %.2f state %d cyc %d t %.2f..%.2f last %.3f\n", k, (uint16_t)g, *(const char* const*)(q + 8), w[7], *(const int*)(q + 0x44), *(const int*)(q + 0x24), w[11], w[12], w[13]); }
    }
    else if (c == "bob") {       // bob <ms>: every frame: the player, the first-person root, its Bip01, its camera, the weapon: place and turn
        extern FILE* g_bobLog; int ms = 2000; is >> ms; std::string nm = "bob"; is >> nm; g_bobLog = _wfopen((g_modDir + Wide(nm + ".txt")).c_str(), L"wb"); Sleep(ms); FILE* b = g_bobLog; g_bobLog = nullptr; Sleep(50); if (b) fclose(b);
    }
    else if (c == "parts") {     // parts <list in the mod's folder: file|offset|bytes> <name> <MB>: many pieces one after the other, in <name>0, <name>1..., cut every so many MB
        std::string l, to; int mb = 300; is >> l >> to >> mb; FILE* t = _wfopen((g_modDir + Wide(l)).c_str(), L"rb"); FILE *a = nullptr, *b = nullptr; std::string open; char line[400]; long long done = 0; int n = 0; std::vector<char> buf(1 << 20);
        while (t && fgets(line, sizeof line, t)) {
            char* p1 = strchr(line, '|'); char* p2 = p1 ? strchr(p1 + 1, '|') : nullptr; if (!p2) continue; *p1 = 0; const long long at = atoll(p1 + 1); long long len = atoll(p2 + 1);
            if (open != line) { if (a) fclose(a); a = _wfopen((g_gameDir + Wide(line)).c_str(), L"rb"); open = line; if (!a) { fprintf(f, "cannot open %s\n", line); open.clear(); continue; } }
            _fseeki64(a, at, SEEK_SET);
            while (len > 0) {
                if (!b || done >= (long long)mb << 20) { if (b) fclose(b); b = _wfopen((g_modDir + Wide(to + std::to_string(n++) + ".bin")).c_str(), L"wb"); done = 0; if (!b) break; }
                const size_t k = fread(buf.data(), 1, (size_t)std::min<long long>(len, (long long)buf.size()), a); if (!k) { fprintf(f, "short: %s %lld\n", line, at); break; }
                fwrite(buf.data(), 1, k, b); len -= k; done += k;
            }
        }
        fprintf(f, "%d files\n", n); if (a) fclose(a); if (b) fclose(b); if (t) fclose(t);
    }
    else if (c == "part") {      // part <file under the game's folder, spaces as *> <offset> <bytes> <name>: a piece of a big file
        std::string n, to; long long at = 0, len = 0; is >> n >> at >> len >> to; for (char& x : n) if (x == '*') x = ' ';
        FILE* a = _wfopen((g_gameDir + Wide(n)).c_str(), L"rb"); FILE* b = _wfopen((g_modDir + Wide(to)).c_str(), L"wb"); long long done = 0;
        if (a && b) { _fseeki64(a, at, SEEK_SET); std::vector<char> t(1 << 20); while (done < len) { const size_t k = fread(t.data(), 1, (size_t)std::min<long long>(len - done, (long long)t.size()), a); if (!k) break; fwrite(t.data(), 1, k, b); done += k; } }
        fprintf(f, "%lld bytes%s\n", done, a && b ? "" : ", cannot open"); if (a) fclose(a); if (b) fclose(b);
    }
    else if (c == "update") {   // a new build from Fallout3Reborn\new.dll, then the game starts again
        std::wstring nw = g_modDir + L"new.dll", cur = g_gameDir + L"d3d9.dll", old = g_modDir + L"old.dll";
        DeleteFileW(old.c_str());
        bool ok = GetFileAttributesW(nw.c_str()) != INVALID_FILE_ATTRIBUTES && MoveFileW(cur.c_str(), old.c_str());
        if (ok && !MoveFileW(nw.c_str(), cur.c_str())) { MoveFileW(old.c_str(), cur.c_str()); ok = false; }
        fprintf(f, ok ? "updated\n" : "update failed %lu\n", GetLastError());
        if (ok) { fflush(f); RestartGame(); }
    }
    else if (c == "talk" || c == "ask" || c == "perk" || c == "tell" || c == "mclick" || c == "mpage" || c == "ropen" || c == "rclick" || c == "pdrop" || c == "ash" || c == "pick" || c == "howmany" || c == "nulltest" || c == "mtell" || c == "mset" || c == "bugtest") { s_answered = false; EnterCriticalSection(&s_cs); s_console.push_back("@" + line); LeaveCriticalSection(&s_cs); for (int i = 0; i < 300 && !s_answered; ++i) Sleep(10); fprintf(f, "  %s\n", s_answered ? s_answer.c_str() : "no answer"); }
    else if (c == "restart") RestartGame();
    else if (c == "fixes") { void FixesReport(FILE*); FixesReport(f); }
    else if (c == "oldzlib") { extern int g_oldZlib; is >> g_oldZlib; }
    else if (c == "blurs") { extern int g_blurSeen[4], g_blurCut[4]; fprintf(f, "frames with effects: other %d, hits %d (%d without blur), drinks %d (%d), VATS %d (%d)\n", g_blurSeen[0], g_blurSeen[1], g_blurCut[1], g_blurSeen[2], g_blurCut[2], g_blurSeen[3], g_blurCut[3]); memset(g_blurSeen, 0, 16); memset(g_blurCut, 0, 16); }
    else if (c == "texaudit") { void AuditTextures(FILE*); AuditTextures(f); }
    else if (c == "samplers") { void AuditSamplers(FILE*); AuditSamplers(f); }
    else if (c == "kinds") { void GrassKinds(FILE*); GrassKinds(f); }
    else if (c == "onlygrass") { extern UINT g_grassOnly; is >> g_grassOnly; }
    else if (c == "drawn") { void AuditDrawn(FILE*); AuditDrawn(f); }
    else if (c == "dumpcfg") { void AuditSettings(FILE*); AuditSettings(f); }
    else if (c == "poke") { std::string a; float v = 0; is >> a >> v; const uint32_t p = strtoul(a.c_str(), nullptr, 16); if (p > 0x400000 && p < 0x1180000) { DWORD o; VirtualProtect((void*)(uintptr_t)p, 4, PAGE_READWRITE, &o); *(float*)(uintptr_t)p = v; } }
    else if (c == "motionoff") { extern int g_motionOff; is >> g_motionOff; }
    else if (c == "face") {     // look at the nearest person or creature of this cell; face low: one that lies on the ground; face reach: go up to it
        std::string how; is >> how; const bool low = how == "low";
        const uint8_t* p = *(uint8_t**)0x107a104; const uint8_t* cell = p ? *(uint8_t* const*)(p + 0x3c) : nullptr; if (!cell) return;
        const float* at = (const float*)(p + 0x2c); float best = 1e9f, bz = 0, bx = 0, gx = 0, gy = 0; int n = 0;
        struct Node { const uint8_t* ref; const Node* next; }; uint32_t v[2];
        for (const Node* o = (const Node*)(cell + 0xac); o && n < 20000 && ReadMem((uint32_t)(uintptr_t)o, v, 8); o = o->next, ++n) {
            const uint8_t* r = o->ref; uint32_t base = 0, t = 0; float q[3]; if (!r || r == p || !ReadMem((uint32_t)(uintptr_t)r + 0x1c, &base, 4) || !base || !ReadMem(base + 4, &t, 1) || (t != 0x2a && t != 0x2b) || !ReadMem((uint32_t)(uintptr_t)r + 0x2c, q, 12)) continue;
            const float dx = q[0] - at[0], dy = q[1] - at[1], d = sqrtf(dx * dx + dy * dy);
            if (d < best) { best = d; const float k = d > 1.f ? 70.f / d : 0.f; gx = q[0] - dx * k; gy = q[1] - dy * k; bz = atan2f(dx, dy) * 57.29578f; bx = atan2f(at[2] + 110.f - q[2] - (low ? 6.f : 90.f), d) * 57.29578f; }
        }
        fprintf(f, "%d objects, nearest at %.0f, angle %.1f\n", n, best, bz); if (best > 1e8f) return;
        char b[80]; EnterCriticalSection(&s_cs); if (how == "reach") { snprintf(b, 80, "player.setpos x %.1f", gx); s_console.push_back(b); snprintf(b, 80, "player.setpos y %.1f", gy); s_console.push_back(b); } snprintf(b, 80, "player.setangle z %.1f", bz < 0 ? bz + 360 : bz); s_console.push_back(b); snprintf(b, 80, "player.setangle x %.1f", bx); s_console.push_back(b); LeaveCriticalSection(&s_cs); Sleep(300);
    }
    else if (c == "mark" || c == "follow") {     // mark: the person or creature nearest to the player; follow <ms>: where it goes, every second
        uint32_t &ref = s_markRef, &id = s_markId; const uint8_t* p = *(uint8_t**)0x107a104; const float* at = (const float*)(p + 0x2c);
        if (c == "mark") {
            const uint8_t* cell = *(uint8_t* const*)(p + 0x3c); struct Node { const uint8_t* ref; const Node* next; }; uint32_t v[2]; float best = 1e9f; ref = id = 0; int n = 0; if (!cell) return;
            for (const Node* o = (const Node*)(cell + 0xac); o && n < 20000 && ReadMem((uint32_t)(uintptr_t)o, v, 8); o = o->next, ++n) {
                const uint8_t* r = o->ref; uint32_t base = 0, t = 0; float q[3]; if (!r || r == p || !ReadMem((uint32_t)(uintptr_t)r + 0x1c, &base, 4) || !base || !ReadMem(base + 4, &t, 1) || (t != 0x2a && t != 0x2b) || !ReadMem((uint32_t)(uintptr_t)r + 0x2c, q, 12)) continue;
                uint32_t fl = 0; if (!ReadMem((uint32_t)(uintptr_t)r + 8, &fl, 4) || (fl & 0x820)) continue; const float d = sqrtf((q[0] - at[0]) * (q[0] - at[0]) + (q[1] - at[1]) * (q[1] - at[1])); if (d < best) { best = d; ref = (uint32_t)(uintptr_t)r; ReadMem(ref + 0xc, &id, 4); }
            }
            fprintf(f, "%08x at %.0f\n", id, best);
        } else {
            int ms = 10000; is >> ms; for (int i = 0; i <= ms / 1000; ++i) {
                float q[3]; uint32_t now = 0; if (!ref || !ReadMem(ref + 0xc, &now, 4) || now != id || !ReadMem(ref + 0x2c, q, 12)) { fprintf(f, "gone\n"); return; }
                fprintf(f, "%d(%.0f %.0f %.0f) ", (int)sqrtf((q[0] - at[0]) * (q[0] - at[0]) + (q[1] - at[1]) * (q[1] - at[1]) + (q[2] - at[2]) * (q[2] - at[2])), q[0], q[1], q[2]); Sleep(1000);
            }
            fprintf(f, "\n");
        }
    }
    else if (c == "voices") { int SoundVoices(); fprintf(f, "voices opened: %d\n", SoundVoices()); }
    else if (c == "sample") { int ms = 2000; is >> ms; void PerfSample(int); PerfSample(ms); }
    else if (c == "note") { std::string r; std::getline(is, r); Note(r.c_str()); }
    else if (c == "say") { std::string r; std::getline(is, r); MenuNote(r.c_str(), 6000); }      // one of the mod's messages
    else if (c == "env") { std::string k, v; is >> k >> v; SetEnvironmentVariableA(k.c_str(), v.empty() ? nullptr : v.c_str()); }
    else if (c == "saverestart") { void SaveAndRestart(); SaveAndRestart(); }
    else if (c == "still") { extern int g_stillLog; is >> g_stillLog; Sleep(300); }
    else if (c == "press") { std::string k; int on = 1; is >> k >> on; if (int x = Dik(k)) RemoteKeySet(x, on != 0); }
    else if (c == "step") { extern volatile float g_dbgStep; float v = 0; is >> v; g_dbgStep = v > 0 ? 1.f / v : 0.f; }
    else if (c == "rec") {      // rec <name> <x y w h> <frames> <pictures for the true one> <frames a second of the game's time>
        std::string n; float fps = 120; TaaRec r = {}; is >> n >> r.x >> r.y >> r.w >> r.h >> r.frames >> r.refs >> fps; r.step = 1.f / fps;
        r.f = _wfopen((g_modDir + L"rec_" + std::wstring(n.begin(), n.end()) + L".bin").c_str(), L"wb"); if (!r.f) return;
        const int hd[8] = {0x32434552, r.x, r.y, r.w, r.h, r.frames, g_bbW, g_bbH}; fwrite(hd, 4, 8, r.f);
        r.phase = r.refs; r.frame = -1; g_rec = r; MemoryBarrier(); g_rec.on = true;
        for (int i = 0; i < 3000 && g_rec.on; ++i) Sleep(50);
        fprintf(f, g_rec.on ? "not finished: %d\n" : "recorded\n", g_rec.frame);
    }
    else if (c == "aotune") { extern float g_aoTune[4], g_aoTune2; is >> g_aoTune2 >> g_aoTune[0] >> g_aoTune[1] >> g_aoTune[2] >> g_aoTune[3]; }
    else if (c == "grassnew") { extern bool g_taaGrassOff; extern float g_aoTune[4], g_aoTune2; int on = 1; is >> on; g_taaGrassOff = !(on & 1); const bool ao = (on & 2) != 0; g_aoTune2 = ao ? 0.004f : 9.f; g_aoTune[0] = ao ? 1.f : 0.f; g_aoTune[1] = ao ? 0.004f : 0.002f; }     // 0 as in 1.09, 1 TAA, 2 occlusion, 3 both
    else if (c == "taacycle") { extern int g_taaCycle; is >> g_taaCycle; g_taaCycle = std::max(1, g_taaCycle); }
    else if (c == "ghost") {    // the picture of a moment in motion, and right after it the true one of the same moment (32 or more places in the pixel)
        std::string n; is >> n >> g_crop[0] >> g_crop[1] >> g_crop[2] >> g_crop[3]; extern bool g_shotFreeze;
        g_shotFreeze = true; snprintf(g_shotName, sizeof(g_shotName), "%s_a", n.c_str()); Shot(f, 2);
        extern int TaaRefReset(); g_taaRef = 0; Sleep(30); g_taaRef = 64; TaaRefReset(); Sleep(900);
        snprintf(g_shotName, sizeof(g_shotName), "%s_b", n.c_str()); Shot(f, 2); g_taaRef = 0; g_dbgFreeze = false;
    }
    else if (c == "film") {
        std::string n; int k = 150; float fps = 30; is >> n >> k >> fps; extern volatile float g_dbgStep;
        FILE* o = _wfopen((g_modDir + L"film_" + std::wstring(n.begin(), n.end()) + L".yuv").c_str(), L"wb"); if (!o) return; setvbuf(o, nullptr, _IOFBF, 1 << 20);
        g_dbgStep = 1.f / fps; Sleep(100); s_film.w = 0; s_film.f = o; std::string say; std::getline(is, say); s_film.left = k; for (int i = 0; i < 6000 && s_film.left > 0; ++i) { if (!say.empty() && s_film.left < k / 2) { RemoteConsole(say.c_str() + 1); say.clear(); } Sleep(20); }      // (what follows goes to the console half way through)
       
        s_film.left = 0; Sleep(60); s_film.f = nullptr; fclose(o); g_dbgStep = 0.f; fprintf(f, "%dx%d\n", s_film.w, s_film.h);
    }
    else if (c == "chain") { if (FILE* a = _wfopen((g_modDir + L"Fallout3Reborn.log").c_str(), L"rb")) { if (FILE* b = _wfopen((g_modDir + L"log-all.txt").c_str(), L"ab")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, a)) > 0) fwrite(t, 1, n, b); fclose(b); } fclose(a); } std::string n; is >> n; wchar_t w[64]; MultiByteToWideChar(CP_ACP, 0, n.c_str(), -1, w, 64); if (MoveFileExW((g_modDir + w).c_str(), (g_modDir + L"cmd.txt").c_str(), MOVEFILE_REPLACE_EXISTING)) RestartGame(); else fprintf(f, "no such file\n"); }
    else if (c == "fresh") { SetEnvironmentVariableW(L"F3R_FRESH", L"1"); RestartGame(); }
    else if (c == "looks") { int v = 1; is >> v; SettingsLook(v); PatchesUpdate(); fprintf(f, "look now %d\n", SettingsLookNow()); }
    else if (c == "shot") { std::string n; is >> n; snprintf(g_shotName, sizeof(g_shotName), "%s", n.c_str()); Shot(f, 1); }
    else if (c == "crop") { std::string n; is >> n >> g_crop[0] >> g_crop[1] >> g_crop[2] >> g_crop[3]; snprintf(g_shotName, sizeof(g_shotName), "%s", n.c_str()); Shot(f, 2); }
    else if (c == "oldfix") { extern bool g_dbgOldFixes; int on = 1; is >> on; g_dbgOldFixes = on != 0; }
    else if (c == "lights") { extern float g_lightMax[3]; fprintf(f, "brightest since the last time: explosions %.2f, muzzle flashes %.2f, shots %.2f\n", g_lightMax[0], g_lightMax[1], g_lightMax[2]); memset(g_lightMax, 0, sizeof g_lightMax); }
    else if (c == "actors") {    // actors [base]: who is near: reference, base, place, size, state of life
        std::string b; is >> b; const uint32_t want = strtoul(b.c_str(), nullptr, 16); uint8_t* const* a = *(uint8_t* const* const*)0x107c0a8; const uint32_t n = *(uint32_t*)0x107c0c4;
        for (uint32_t i = 0; a && i < n && i < 500; ++i) { const uint8_t* r = a[i]; uint32_t vt; if (!r || !ReadMem((uint32_t)(uintptr_t)r, &vt, 4)) continue; const uint8_t* base = *(const uint8_t* const*)(r + 0x1c); if (!base) continue;
            const uint32_t id = *(const uint32_t*)(base + 0xc); if (want && (id & 0xffffff) != want && id != want) continue; const float* p = (const float*)(r + 0x2c);
            fprintf(f, "  %08X base %08X at %.0f %.0f %.0f size %.4f life %d\n", *(const uint32_t*)(r + 0xc), id, p[0], p[1], p[2], (double)((long double (__thiscall*)(const void*))0x4e6d80)(r), *(const int*)(r + 0xfc)); }
    }
    else if (c == "each") {      // each <console command>: for everyone who is near
        std::string r; std::getline(is, r); uint8_t* const* a = *(uint8_t* const* const*)0x107c0a8; const uint32_t n = *(uint32_t*)0x107c0c4; int k = 0;
        for (uint32_t i = 0; a && i < n && i < 500; ++i) { const uint8_t* q = a[i]; uint32_t vt; if (!q || q == *(uint8_t**)0x107a104 || !ReadMem((uint32_t)(uintptr_t)q, &vt, 4) || *(const int*)(q + 0xfc) == 2) continue; char b[200]; snprintf(b, sizeof b, "#%08x %s", *(const uint32_t*)(q + 0xc), r.c_str() + (r[0] == ' ')); EnterCriticalSection(&s_cs); s_console.push_back(b); LeaveCriticalSection(&s_cs); ++k; }
        fprintf(f, "%d\n", k);
    }
    else if (c == "blocks") {    // blocks <seconds>: how long people keep their guard up
        int sec = 10; is >> sec; std::map<const uint8_t*, DWORD> up; int n = 0, frames = 0; double all = 0, most = 0; const DWORD t0 = timeGetTime(); timeBeginPeriod(1); InterlockedExchange(&g_remoteFrames, 0);
        while (timeGetTime() - t0 < (DWORD)sec * 1000) {
            uint8_t* const* a = *(uint8_t* const* const*)0x107c0a8; const uint32_t c2 = *(uint32_t*)0x107c0c4;
            for (uint32_t i = 0; a && i < c2 && i < 500; ++i) { const uint8_t* q = a[i]; uint32_t vt; if (!q || q == *(uint8_t**)0x107a104 || !ReadMem((uint32_t)(uintptr_t)q, &vt, 4)) continue;
                const bool on = ((char (__thiscall*)(const void*))0x6fcb00)(q) != 0; auto it = up.find(q); if (on && it == up.end()) up[q] = timeGetTime(); else if (!on && it != up.end()) { const double d = (timeGetTime() - it->second) / 1000.0; all += d; most = std::max(most, d); ++n; up.erase(it); } }
            Sleep(1);
        }
        frames = g_remoteFrames; fprintf(f, "%.0f fps: %d times the guard up, %.3f s on average, %.2f s at most\n", frames / (double)sec, n, n ? all / n : 0, most);
    }
    else if (c == "gyro") { extern float g_gyroTest[3], g_gyroGravity[3], g_gyroSum[2]; float v[6] = {0, 0, 0, 0, 1, 0}; int n = 0; while (n < 6 && is >> v[n]) ++n; memcpy(g_gyroTest, v, 12); if (n > 3) memcpy(g_gyroGravity, v + 3, 12); fprintf(f, "so far %.2f left, %.2f up\n", g_gyroSum[0], g_gyroSum[1]); g_gyroSum[0] = g_gyroSum[1] = 0; }      // degrees a second to the left, up (sdlpad 1 or 2)
    else if (c == "angle") { const float* r = (const float*)(*(uint8_t**)0x107a104 + 0x20); fprintf(f, "angle: %.1f to the right, %.1f down\n", r[2] * 57.29578f, r[0] * 57.29578f); }
    else if (c == "padtell") { void PadTell(FILE*); PadTell(f); }
    else if (c == "clocks") { int sec = 10; is >> sec; void ClockReport(FILE*, int); ClockReport(f, sec); }
    else if (c == "oldjump") { int on = 1; is >> on; g_dbgOldJump = on != 0; }
    else if (c == "freeze") { int on = 1; is >> on; g_dbgFreeze = on != 0; }
    else if (c == "stack") DumpStacks(f, 0, 400);
    else if (c == "wait") { int ms = 0; is >> ms; Sleep(ms); }
    else if (c == "fps") { int ms = 2000; is >> ms; InterlockedExchange(&g_remoteFrames, 0); Sleep(ms); fprintf(f, "%.1f fps\n", g_remoteFrames * 1000.0 / ms); }
    else if (c == "front") { extern bool g_wantFront; g_wantFront = true; Sleep(1500); }     // keys only reach a game that is in front
    else if (c == "set") { std::string k, v; is >> k >> v; fprintf(f, SettingsSet(k.c_str(), v.c_str()) ? "ok\n" : "unknown key\n"); PatchesUpdate(); }
    else if (c == "save") SettingsSave();
    else if (c == "taaref") { int n = 0; is >> n; g_taaRef = 0; Sleep(60); g_taaRef = n; if (n) { extern int TaaRefReset(); TaaRefReset(); } }
    else if (c == "taainfo") { extern int g_taaStat[8]; memset(g_taaStat, 0, sizeof g_taaStat); Sleep(500); fprintf(f, "frames %d history %d mask %d nocam %d noinv %d nomotion %d\n", g_taaStat[0], g_taaStat[1], g_taaStat[2], g_taaStat[4], g_taaStat[5], g_taaStat[6]); }
    else if (c == "taadbg") { is >> g_tsDbg; }
    else if (c == "menu") {     // until the main menu is there
        Sleep(12000);
    } else if (c == "world") {  // until the world is up and running
        extern volatile int g_worldRun; int n = 60; is >> n; const DWORD t0 = timeGetTime(); Sleep(600); int i = 0; uint32_t was = 0; int turn = 0; for (; i < 4500 && g_worldRun < n; ++i) { Sleep(10); if (i % 60 != 59 || g_worldRun) continue;
            uint8_t* im = *(uint8_t**)0x1075b24; const uint32_t top = im ? ((uint32_t (__thiscall*)(void*))0x61e200)(im) : 0; turn = top == was ? turn + 1 : 0; was = top; if (top < 0x3e8 && i % 300 != 299) continue;
            static const char* kTry[] = {"tab", "x", "tab", "x"}; if (!turn) fprintf(f, "  menu %x\n", top); const char* key = top == 0x3f5 ? "esc" : top == 0x3e9 || top == 0x423 || top == 0x3f6 || top == 0x3f0 ? "e" : kTry[turn % 4]; const int k = Dik(key); RemoteKeySet(k, true); Sleep(80); RemoteKeySet(k, false); Sleep(250); }     // (a menu left open is closed) if (i >= 4500) fprintf(f, "no world\n"); else { const DWORD ms = timeGetTime() - t0; fprintf(f, "after %lu ms\n", ms); char b[32]; snprintf(b, 32, "%lu", ms); Note(b); }
    } else if (c == "cfg") {    // cfg: all of the engine's settings; cfg <part of a name>; cfg <name> <value>
        static const struct { const char* n; uint32_t a; int k; } kCfg[] = {
#include "cfg_names.inc"
        };
        std::string n, v; is >> n >> v;
        for (auto& e : kCfg) {
            if (!v.empty()) { if (n != e.n) continue; if (e.k == 1) *(float*)(uintptr_t)e.a = (float)atof(v.c_str()); else if (e.k == 2) *(uint8_t*)(uintptr_t)e.a = atoi(v.c_str()) != 0; else *(int*)(uintptr_t)e.a = atoi(v.c_str()); }
            else if (!n.empty() && !strstr(e.n, n.c_str())) continue;
            if (e.k == 1) fprintf(f, "%s=%g ", e.n, *(float*)(uintptr_t)e.a); else fprintf(f, "%s=%d ", e.n, e.k == 2 ? *(uint8_t*)(uintptr_t)e.a : *(int*)(uintptr_t)e.a);
        }
        fprintf(f, "\n");
    } else if (c == "hdr") { extern int g_hdrLog; g_hdrLog = 1; Sleep(150);
    } else if (c == "opts") {   // the entries of the game's Settings
        for (uint32_t base : {0xF6B3A8u, 0xF6B3B8u}) {
            const uint32_t *a = *(uint32_t**)(uintptr_t)(base + 4), n = *(uint32_t*)(uintptr_t)(base + 8);
            for (uint32_t i = 0; i < n && i < 200; ++i) { const uint32_t* o = (const uint32_t*)a[i]; if (!o) continue;
                char nm[64] = "?"; if (!ReadMem(o[1], nm, 60)) strcpy(nm, "?"); nm[60] = 0;
                fprintf(f, "%s %u: %s cb %08X flags %X", base == 0xF6B3A8u ? "option" : "user", i, nm, o[2], o[3]); if (base != 0xF6B3A8u) fprintf(f, " type %d value %d default %d w %d count %d onSelect %08X", (int)o[4], (int)o[5], (int)o[6], (int)o[7], (int)o[8], o[11]); fprintf(f, "\n"); }
        }
    } else if (c == "order") { extern int g_orderSay; is >> g_orderSay;
    } else if (c == "planttune") { extern float g_plantTune[4]; is >> g_plantTune[0] >> g_plantTune[1] >> g_plantTune[2] >> g_plantTune[3];
    } else if (c == "aoold") { extern int g_aoOld; is >> g_aoOld;
    } else if (c == "latesolid") { extern int g_lateSolid, g_worldAgain; fprintf(f, "solid things drawn after the first plant: %d; world drawn anew: %d\n", g_lateSolid, g_worldAgain); g_lateSolid = g_worldAgain = 0;
    } else if (c == "aoshow") { extern int g_aoShow; is >> g_aoShow; }
    else if (c == "motion") { extern int g_motionStat[4]; memset(g_motionStat, 0, sizeof g_motionStat); Sleep(500); fprintf(f, "seen %d drawn %d new %d still %d\n", g_motionStat[0], g_motionStat[1], g_motionStat[2], g_motionStat[3]); }
    else if (c == "sdlpad") { is >> g_sdlTest; Sleep(300); fprintf(f, "%s", InputDescribePads().c_str()); }
    else if (c == "pad") { std::string k; int ms = 100; is >> k >> ms; PadCommand(k, ms); }
    else if (c == "hold") { std::string k; int ms = 100; is >> k >> ms; PadCommand(k, ms, false); }
    else if (c == "key") { std::string k; int ms = 80; is >> k >> ms; std::vector<int> d; std::istringstream ks(k); std::string t; while (std::getline(ks, t, '+')) if (int x = Dik(t)) d.push_back(x); for (int x : d) RemoteKeySet(x, true); Sleep(ms); for (int x : d) RemoteKeySet(x, false); Sleep(60); }
    else if (c == "mouse") { int x = 0, y = 0; is >> x >> y; s_mx += x; s_my += y; Sleep(60); }      // in the mouse's own steps
    else if (c == "button") { int b = 0; is >> b; s_mb = b; }       // a mouse button held until "button 0"
    else if (c == "shadowdbg") { extern int g_shadowDbg; is >> g_shadowDbg; }
    else if (c == "tbias") { extern float g_tBias; is >> g_tBias; }
    else if (c == "shadowmaps") { extern int g_rtStat; g_rtStat = 1; Sleep(1200); g_rtStat = 0; Sleep(200); }
    else if (c == "click") { int b = 1; is >> b; s_mb = b; Sleep(90); s_mb = 0; Sleep(60); }
    else if (c == "wheel") { int z = -120; is >> z; s_mz += z; Sleep(60); }
    else if (c == "con") { std::string r; std::getline(is, r); while (!r.empty() && r[0] == ' ') r.erase(0, 1); EnterCriticalSection(&s_cs); s_console.push_back(r); LeaveCriticalSection(&s_cs); Sleep(120); }
    else if (c == "q") { std::string r; std::getline(is, r); while (!r.empty() && r[0] == ' ') r.erase(0, 1); EnterCriticalSection(&s_cs); s_console.push_back(r); LeaveCriticalSection(&s_cs); Sleep(15); }      // like con, without waiting
    else if (c == "sun") { extern int g_sunLog; g_sunLog = 1; }
    else if (c == "turn") { float z = 0, x = 0; is >> z >> x; s_turnZ = z; s_turnX = x; }
    else if (c == "cams") { CamLogNow(); Sleep(200); }
    else if (c == "jump" || c == "walk") {   // how high and long the player jumps, how fast he walks: the same at every frame rate
        const uint8_t* p = *(uint8_t**)0x107a104; if (!p) { fprintf(f, "no player\n"); return; }
        auto pos = [&](int k) { return *(const volatile float*)(p + 0x2c + 4 * k); };
        timeBeginPeriod(1);
        if (c == "jump") {
            int run = 0; is >> run; if (run) { s_keys[17] = 1; Sleep(700); }
            const float z0 = pos(2); float top = z0, x0 = 0, y0 = 0, way = 0; DWORD t0 = timeGetTime(), up = 0, down = 0; s_keys[57] = 1;
            for (DWORD t; (t = timeGetTime() - t0) < 2500;) {
                if (t > 80) s_keys[57] = 0;
                const float z = pos(2); if (z > top) top = z;
                if (!up && z > z0 + 2) up = t, x0 = pos(0), y0 = pos(1); if (up && !down && t > up + 150 && z < z0 + 2) { down = t; const float dx = pos(0) - x0, dy = pos(1) - y0; way = sqrtf(dx * dx + dy * dy); if (run) s_keys[17] = 0; }
                Sleep(1);
            }
            s_keys[17] = 0; fprintf(f, "jump: %.2f high, %lu ms in the air, %.0f far\n", top - z0, down ? down - up : 0, way);
        } else {
            int ms = 1500; is >> ms; s_keys[17] = 1; Sleep(600);
            const float x0 = pos(0), y0 = pos(1); const DWORD t0 = timeGetTime(); Sleep(ms);
            const float dx = pos(0) - x0, dy = pos(1) - y0; const DWORD t = timeGetTime() - t0; s_keys[17] = 0;
            fprintf(f, "walk: %.1f units a second\n", sqrtf(dx * dx + dy * dy) * 1000.f / t);
        }
    }
    else if (c == "del") {       // the test's own files in the mod's folder: del <name or pattern, one folder deep at most>
        std::string n; is >> n; if (n.empty() || n.find("..") != std::string::npos || n.find(':') != std::string::npos || n[0] == '\\' || n[0] == '*') { fprintf(f, "no\n"); return; }
        std::wstring w(n.begin(), n.end()), dir = g_modDir; const size_t k = w.rfind(L'\\'); if (k != std::wstring::npos) dir += w.substr(0, k + 1);
        WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((g_modDir + w).c_str(), &d); int done = 0, left = 0;
        if (h != INVALID_HANDLE_VALUE) { do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) (DeleteFileW((dir + d.cFileName).c_str()) ? done : left)++; while (FindNextFileW(h, &d)); FindClose(h); }
        fprintf(f, "%d deleted, %d left\n", done, left);
    }
    else if (c == "env") { std::string n, v; is >> n >> v; SetEnvironmentVariableA(n.c_str(), v.empty() ? nullptr : v.c_str()); }
    else if (c == "savepath") {  // savepath <times> <1: the game's function, 0: strings only>: does the path come out right every time
        int n = 1000, game = 1, bad = 0; is >> n >> game; std::string first;
        for (int i = 0; i < n; ++i) {
            char now[MAX_PATH * 2] = {}; if (game) SavePath("autosave", now); else strcpy(now, "C:\\Users\\Somebody\\Documents\\My Games\\Fallout3\\Saves\\autosave.fos");
            const std::string p = now; const uint32_t* w = (const uint32_t*)&p; const size_t len = strlen(now);
            if (first.empty() && p.size() < 520) first = p;
            if (p.size() != len || len != first.size() || p.size() > 519 || memcmp(p.data(), first.data(), len)) { if (bad++ < 8) fprintf(f, "%d: string %08x %08x %08x %08x %08x %08x, path %u long: %.80s\n", i, w[0], w[1], w[2], w[3], w[4], w[5], (unsigned)len, now), fflush(f); if (p.size() > 519) *(uint32_t*)((uint32_t*)&p + 1) = 0; }
        }
        fprintf(f, "%d times, %d wrong: %s\n", n, bad, first.c_str());
    }
    else if (c == "delsave") {   // the test's own saves
        std::string n; std::getline(is >> std::ws, n); char now[MAX_PATH * 2] = {}; SavePath("autosave", now); std::string p = now; const size_t k = p.rfind('\\');
        if (k != std::string::npos && n.find('\\') == std::string::npos && n.find("..") == std::string::npos) { p = p.substr(0, k + 1) + n; fprintf(f, "%s %s\n", DeleteFileA(p.c_str()) ? "deleted" : "not deleted", p.c_str()); }
    }
    else if (c == "newer") { void UpdateTest(FILE*, const std::string&, const std::string&, const std::string&); std::string a, b, d; is >> a >> b >> d; UpdateTest(f, a, b, d); }      // newer check <repository> [version] | noapi <0/1> | zip <file> [look]
    else if (c == "saves") {     // the list of saved games
        char now[MAX_PATH * 2] = {}; SavePath("autosave", now); std::string p = now; p = p.substr(0, p.rfind('\\') + 1);
        WIN32_FIND_DATAA d; HANDLE h = FindFirstFileA((p + "*").c_str(), &d); if (h != INVALID_HANDLE_VALUE) { do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { SYSTEMTIME t; FileTimeToSystemTime(&d.ftLastWriteTime, &t); fprintf(f, "  %02d:%02d:%02d %8lu %s\n", t.wHour, t.wMinute, t.wSecond, d.nFileSizeLow, d.cFileName); } while (FindNextFileA(h, &d)); FindClose(h); }
    }
    else if (c == "sheet") {     // sheet <name> <first> <last>: the pictures cap_<name><first>.bmp to <last> small on one, sheet_<name><first>.bmp
        std::string n; int a = 0, b = 0; is >> n >> a >> b; const int w = 480, h = 270, cols = 4, rows = (b - a) / cols + 1; std::vector<uint8_t> o((size_t)w * cols * h * rows * 3);
        for (int k = a; k <= b; ++k) {
            FILE* q = _wfopen((g_modDir + L"cap_" + std::wstring(n.begin(), n.end()) + std::to_wstring(k) + L".bmp").c_str(), L"rb"); if (!q) continue;
            BITMAPFILEHEADER fh; BITMAPINFOHEADER ih; if (fread(&fh, sizeof fh, 1, q) != 1 || fread(&ih, sizeof ih, 1, q) != 1 || ih.biBitCount != 24) { fclose(q); continue; }
            const int W = ih.biWidth, H = abs(ih.biHeight), st = (W * 3 + 3) & ~3; std::vector<uint8_t> d((size_t)st * H); fseek(q, fh.bfOffBits, SEEK_SET); const size_t got = fread(d.data(), 1, d.size(), q); fclose(q); if (got != d.size()) continue;
            const int cx = (k - a) % cols * w, cy = (k - a) / cols * h;
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                const int x0 = x * W / w, x1 = std::max(x0 + 1, (x + 1) * W / w), y0 = y * H / h, y1 = std::max(y0 + 1, (y + 1) * H / h); unsigned t[3] = {}, m = 0;
                for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u) { const uint8_t* e = &d[(size_t)(ih.biHeight > 0 ? H - 1 - v : v) * st + u * 3]; t[0] += e[0]; t[1] += e[1]; t[2] += e[2]; ++m; }
                uint8_t* e = &o[((size_t)(rows * h - 1 - (cy + y)) * w * cols + cx + x) * 3]; for (int j = 0; j < 3; ++j) e[j] = (uint8_t)(t[j] / m);
            }
        }
        BITMAPFILEHEADER fh = {0x4d42, (DWORD)(54 + o.size()), 0, 0, 54}; BITMAPINFOHEADER ih = {40, w * cols, h * rows, 1, 24, 0, (DWORD)o.size(), 0, 0, 0, 0};
        if (FILE* q = _wfopen((g_modDir + L"sheet_" + std::wstring(n.begin(), n.end()) + std::to_wstring(a) + L".bmp").c_str(), L"wb")) { fwrite(&fh, 1, 14, q); fwrite(&ih, 1, 40, q); fwrite(o.data(), 1, o.size(), q); fclose(q); fprintf(f, "%d pictures\n", b - a + 1); }
    }
    else if (c == "count" || c == "counts" || c == "notes" || c == "uaf") ProbeCommand(f, c, is);
    else if (c == "play") PlayReport(f);
    else if (c == "fonts") { extern bool g_fontShow; int on = 1; is >> on; g_fontShow = on != 0; void FontReport(FILE*); if (on) FontReport(f); }
    else if (c == "fuzz") { int n = 30; uint32_t seed = 1; std::string k = "pip"; is >> n >> seed >> k; Fuzz(f, n, seed, k); }
    else if (c == "ring") { void UafCommand(FILE*, int, int); int n = -1, mb = 64; is >> n >> mb; UafCommand(f, n, mb); }      // ring <blocks> [MB]: memory that is given back is filled and kept for a while: who still uses it?
    else if (c == "rough") { extern bool g_dbgRough; int v = 0; is >> v; g_dbgRough = v != 0; }
    else if (c == "steps") {      // the last frames' times: measured, given to the game (ms), the physics' steps
        extern float g_steps[3][256]; extern volatile LONG g_stepAt; float t[3][256]; const int at = g_stepAt; memcpy(t, g_steps, sizeof t);
        double m[2] = {}, d[2] = {}; for (int k = 0; k < 2; ++k) { for (float x : t[k]) m[k] += x / 256; for (float x : t[k]) d[k] += (x - m[k]) * (x - m[k]) / 256; }
        fprintf(f, "  measured %.3f ms +- %.3f, given %.3f ms +- %.3f:", m[0] * 1e3, sqrt(d[0]) * 1e3, m[1] * 1e3, sqrt(d[1]) * 1e3);
        for (int i = 24; i > 0; --i) { const int k = (at - i + 256) % 256; fprintf(f, " %.1f>%.2f", t[0][k] * 1e3, t[1][k] * 1e3); } fprintf(f, "\n");
    }
    else if (c == "grass") { void GrassTell(FILE*); GrassTell(f); }
    else if (c == "bugs") { void BugsTell(FILE*); BugsTell(f); }
    else if (c == "ownerwait") { extern int g_ownerWait; is >> g_ownerWait; }
    else if (c == "guard") { void GuardCommand(FILE*, uint32_t, uint32_t); uint32_t size = 0, mb = 1000; is >> std::hex >> size >> std::dec >> mb; GuardCommand(f, size, mb); }      // guard <size, hexadecimal> [MB of address space]; guard: what was found
    else if (c == "refs") { void RefsCommand(FILE*, int); int d = -1; is >> d; RefsCommand(f, d); }       // refs [delay in microseconds]: who counts what the engine shares; refs: what was found
    else if (c == "sync") { void SyncCommand(FILE*, int, int); int on = -1, slow = -1; is >> on >> slow; if (!is && slow != -1) slow = -1; SyncCommand(f, on, slow); }      // sync [bits] [milliseconds]: threads that take turns, see sync.cpp
    else if (c == "heap") { void HeapCommand(FILE*, int); int n = -1; is >> n; HeapCommand(f, n); }      // heap [walk through at each so-manieth piece of memory taken]: is the engine's heap in order
    else if (c == "plwatch") { void PlayerWatch(FILE*); PlayerWatch(f); }      // plwatch: who exchanges the player's process
    else if (c == "loops") { void LoopsReport(FILE*); extern bool g_dbgOldLoops; int v = -1; is >> v; if (v >= 0) g_dbgOldLoops = !v; LoopsReport(f); }     // loops 0: animations loaded from now on stay as they are in the files
    else if (c == "mapsize") { void LocalMapSize(); extern int g_dbgMap; is >> g_dbgMap; LocalMapSize(); }     // the local map's pictures from now on (0: as set for the screen)
    else if (c == "taarate") { extern int g_taaRate; is >> g_taaRate; }
    else if (c == "rims") { extern int g_rimOff, g_rimDraws; is >> g_rimOff; g_rimDraws = 0; Sleep(1000); fprintf(f, "grass drawn with rims in a second: %d\n", g_rimDraws); }      // 0 even edges, 1 as the game cuts, 2 without the rims
    else if (c == "cutoff") { extern int g_cutOff; is >> g_cutOff; }
    else if (c == "cuts") { extern int g_cutDraws; g_cutDraws = 0; Sleep(1000); fprintf(f, "draws with clean edges in a second: %d\n", g_cutDraws); }
    else if (c == "glowoff") { extern int g_glowOff; is >> g_glowOff; }      // 1 the Pip-Boy's glow as the game draws it
    else if (c == "oldpip") { extern bool g_dbgSmallPip; void MenuPictureSize(int); extern int g_bbW; int n = 0; is >> n; g_dbgSmallPip = n; MenuPictureSize(g_bbW); }
    else if (c == "mist") { void MistReport(FILE*); MistReport(f); }
    else if (c == "anim") { void AnimCommand(FILE*, int, const std::string&); int ms = 3000; std::string n; is >> ms >> n; AnimCommand(f, ms, n); }     // anim <ms> [file]: how often everybody near is drawn in a new pose
    else if (c == "tiles") { void TilesCommand(FILE*, const std::string&); std::string n; is >> n; TilesCommand(f, n); }     // tiles <part of a name>: the menus' parts of that name with their values
    else if (c == "track") { void TrackCommand(FILE*); TrackCommand(f); }
    else if (c == "exit") TerminateProcess(GetCurrentProcess(), 0);
    else if (c == "poolbreak") { void PoolBreak(FILE*, uint32_t, uint32_t); uint32_t size = 0x1c, link = 0; is >> std::hex >> size >> link >> std::dec; PoolBreak(f, size, link); }      // poolbreak <size> <link>, hexadecimal
    else if (c == "rescue") { void RescueList(FILE*); void RescueForget(); std::string w; is >> w; RescueList(f); if (w == "forget") RescueForget(); }
    else if (c == "inject") { void RescueInject(FILE*, uint32_t, int, int); std::string a; int purge = 0, every = 0; is >> a >> purge >> every; RescueInject(f, strtoul(a.c_str(), nullptr, 16), purge, every); }     // inject <function> <bytes it takes off the stack> <every so many calls it answers 0; 0: never>
    else if (c == "timefn") { void RescueTime(FILE*, uint32_t, int); std::string a; int ms = 3000; is >> a >> ms; RescueTime(f, strtoul(a.c_str(), nullptr, 16), ms); }     // timefn <function without arguments on the stack> <ms>
    else if (c == "mods") {     // mods <part of a name>: the DLLs that are loaded
        std::string w; is >> w; HMODULE m[1024]; DWORD n = 0; if (EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n)) for (DWORD i = 0; i < n / sizeof(HMODULE) && i < 1024; ++i) { char b[MAX_PATH] = ""; GetModuleFileNameA(m[i], b, MAX_PATH); std::string l = b; for (char& ch : l) ch = (char)tolower(ch); if (w.empty() || l.find(w) != std::string::npos) fprintf(f, "  %s\n", b); }
    }
    else if (c == "turns") TurnsReport(f);      // how often the loading picture and the main thread met
    else if (c == "threads") { int ms = 3000; is >> ms; Threads(f, ms); }
    else if (c == "samp") { int ms = 3000; DWORD id = 0; std::string n = "samp.bin"; is >> ms >> id >> n; Samples(f, ms, id, n); }
    else if (c == "prof") { int ms = 3000; is >> ms; Prof(f, ms); }
    else if (c == "skip") { extern char g_dbgSkip[32]; std::string n; is >> n; snprintf(g_dbgSkip, 32, "%s", n.c_str()); }
    else if (c == "plain") { extern int g_dbgPlain; is >> g_dbgPlain; }
    else if (c == "water") { extern int g_waterAlways; is >> g_waterAlways; }
    else if (c == "waterinfo") { extern int g_waterStat[3]; int WaterPart(); memset(g_waterStat, 0, sizeof g_waterStat); Sleep(500); fprintf(f, "%d frames, %d with a reflection, %d counts late, %.3f%% of the picture\n", g_waterStat[0], g_waterStat[1], g_waterStat[2], WaterPart() * 1e-4); }
    else if (c == "motion") { extern int g_motionStat[4]; memset(g_motionStat, 0, 16); const LONG a = g_remoteFrames; Sleep(1000); const LONG n = std::max(1L, g_remoteFrames - a); fprintf(f, "a frame: %ld things, %ld still, %ld drawn again, %ld new\n", g_motionStat[0] / n, g_motionStat[3] / n, g_motionStat[1] / n, g_motionStat[2] / n); }
    else if (c == "gpu") { extern std::string GpuProfRun(); extern int g_gpuSplit; g_gpuSplit = 0; is >> g_gpuSplit; fprintf(f, "%s", GpuProfRun().c_str()); }
    else if (c == "passes") { extern std::string PassList(int); fprintf(f, "%s", PassList(500).c_str()); }
    else if (c == "draws") { DrawListNow(); Sleep(400); }
    else if (c == "bsa") { std::string a, p; is >> a; std::getline(is, p); while (!p.empty() && p[0] == ' ') p.erase(0, 1); for (auto& ch : a) if (ch == '_') ch = ' '; BsaExtract(f, a, p); }
    else if (c == "peek") {
        std::string a; int n = 8; is >> a >> n; const char* p = a.c_str(); uint32_t at = Eval(p);
        for (int i = 0; i < n && i < 4096; ++i) {
            uint32_t v; if (!ReadMem(at + i * 4, &v, 4)) { fprintf(f, " unreadable\n"); break; }
            float fl; memcpy(&fl, &v, 4);
            if (i % 4 == 0) fprintf(f, "%s%08X +%03X:", i ? "\n" : "", at + i * 4, i * 4);
            fprintf(f, " %08X(%.5g)", v, fl);
        }
        fprintf(f, "\n");
    } else if (c == "poke") {
        std::string a, v; is >> a >> v; const char* p = a.c_str(); uint32_t at = Eval(p), x = strtoul(v.c_str(), nullptr, 16);
        fprintf(f, WriteMem((void*)(uintptr_t)at, &x, 4) ? "ok %08X\n" : "failed %08X\n", at);
    } else if (c == "pokef") {
        std::string a; float v = 0; is >> a >> v; const char* p = a.c_str(); uint32_t at = Eval(p); fprintf(f, WriteMem((void*)(uintptr_t)at, &v, 4) ? "ok %08X\n" : "failed %08X\n", at);
    } else if (c == "find") { std::string r; std::getline(is, r); Find(f, r); }
    else fprintf(f, "?\n");
}
// Debug: files out of one of the game's archives (Data\<name>.bsa) whose path contains pat, to Fallout3Reborn\bsa\ .
bool BsaExtract(FILE* out, const std::string& bsa, const std::string& pat) {
    FILE* f = _wfopen((g_gameDir + L"Data\\" + std::wstring(bsa.begin(), bsa.end()) + L".bsa").c_str(), L"rb");
    if (!f) { fprintf(out, "no archive\n"); return false; }
    uint32_t h[9]; fread(h, 4, 9, f); struct Dir { uint32_t a, b, n, o; }; std::vector<Dir> d(h[4]); fread(d.data(), 16, h[4], f);
    struct Ent { std::string dir, name; uint32_t size, off; }; std::vector<Ent> e;
    for (auto& x : d) { uint8_t n = 0; fread(&n, 1, 1, f); std::string s(n, 0); fread(&s[0], 1, n, f); s.resize(strlen(s.c_str())); for (uint32_t i = 0; i < x.n; ++i) { uint32_t r[4]; fread(r, 4, 4, f); e.push_back({s, "", r[2], r[3]}); } }
    std::string nm(h[7], 0); fread(&nm[0], 1, h[7], f); size_t p = 0; for (auto& x : e) { x.name = nm.c_str() + p; p += x.name.size() + 1; }
    int n = 0; FILE* idx = _wfopen((g_modDir + L"bsa.bin").c_str(), L"wb");      // one file: name\0 size flags bytes (unpacked on the other side)
    for (auto& x : e) { std::string full = x.dir + "\\" + x.name; if (!pat.empty() && full.find(pat) == std::string::npos) continue;
        uint32_t sz = x.size & 0x3fffffff, fl = ((h[3] & 4) ? 1 : 0) ^ ((x.size & 0x40000000) ? 1 : 0) ? 1 : 0; if (h[3] & 0x100) fl |= 2;
        std::vector<uint8_t> b(sz); _fseeki64(f, x.off, SEEK_SET); fread(b.data(), 1, sz, f); fwrite(full.c_str(), 1, full.size() + 1, idx); fwrite(&sz, 4, 1, idx); fwrite(&fl, 4, 1, idx); fwrite(b.data(), 1, sz, idx); ++n; }
    fclose(idx); fclose(f); fprintf(out, "%d of %d files\n", n, (int)e.size()); return true;
}
// for tests: the main thread has not come round for 25 seconds: where everything stands goes to the log, and the game ends
extern volatile LONG g_mainTurns;
static DWORD WINAPI Watch(LPVOID) {
    LONG was = 0; int still = 0;
    for (;;) { Sleep(1000); const LONG now = g_mainTurns; still = now && now == was ? still + 1 : 0; was = now; if (still < 25) continue; Log("HANGS"); DumpStacks(nullptr, 0, 200); TurnsReport(nullptr); TerminateProcess(GetCurrentProcess(), 3); }
}
static DWORD WINAPI Thread(LPVOID) {
    std::wstring cmd = g_modDir + L"cmd.txt", out = g_modDir + L"out.txt";
    CopyFileW(out.c_str(), (g_modDir + L"out-before.txt").c_str(), FALSE);
    if (FILE* a = _wfopen(out.c_str(), L"rb")) { if (FILE* b = _wfopen((g_modDir + L"out-all.txt").c_str(), L"ab")) { char t[4096]; size_t n; while ((n = fread(t, 1, sizeof t, a)) > 0) fwrite(t, 1, n, b); fputs("--------\n", b); fclose(b); } fclose(a); }
    for (;;) {
        Sleep(150);
        FILE* c = _wfopen(cmd.c_str(), L"rb");
        if (!c) continue;
        std::string t; char b[4096]; size_t n; while ((n = fread(b, 1, sizeof(b), c)) > 0) t.append(b, n);
        fclose(c);
        if (t.empty()) continue;
        DeleteFileW(cmd.c_str());
        FILE* f = _wfopen(out.c_str(), L"wb"); if (!f) continue;
        std::istringstream is(t); std::string l;
        while (std::getline(is, l)) { while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); if (DeleteFileW((g_modDir + L"stop.txt").c_str())) { fprintf(f, "stopped\n"); break; } Run(f, l); fflush(f); }
        fprintf(f, "done\n"); fclose(f);
    }
}
void RemoteStart() { if (!g_cfg.dbgRemote && !g_freshRun) return; MoveFileExW((g_modDir + L"next.txt").c_str(), (g_modDir + L"cmd.txt").c_str(), MOVEFILE_REPLACE_EXISTING); InitializeCriticalSection(&s_cs); s_csOk = true; InitializeCriticalSection(&s_evCs); s_evOk = GameCodeHook((void*)0xbe9190, (void*)&Hk_NextKey, (void**)&o_NextKey, "the test's keys") && GameCodeHook((void*)0xbe8140, (void*)&Hk_DropKeys, (void**)&o_DropKeys, "the test's keys, forgotten"); CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr); CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr); }
// Present: the picture to a BMP.
// While it is tested, the game goes on when another window is clicked: it is not told.
static WNDPROC s_wndProc = nullptr;
static LRESULT CALLBACK TestWndProc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if ((m == WM_ACTIVATEAPP && !a) || (m == WM_ACTIVATE && LOWORD(a) == WA_INACTIVE) || (m == WM_NCACTIVATE && !a) || m == WM_KILLFOCUS) return DefWindowProcA(w, m, a, b);
    return CallWindowProcA(s_wndProc, w, m, a, b);
}
void RemoteConsole(const std::string& s) { EnterCriticalSection(&s_cs); s_console.push_back(s); LeaveCriticalSection(&s_cs); Sleep(120); }
bool g_shotFreeze = false; void RecPresent();
void RemoteFrame(IDirect3DDevice9* dev) {
    RecPresent(); FilmFrame(dev);
    if (!s_wndProc && g_hwnd) { s_wndProc = (WNDPROC)GetWindowLongPtrA(GetAncestor(g_hwnd, GA_ROOT), GWLP_WNDPROC); SetWindowLongPtrA(GetAncestor(g_hwnd, GA_ROOT), GWLP_WNDPROC, (LONG_PTR)&TestWndProc); }
    InterlockedIncrement(&g_remoteFrames);
    if (!g_shotWanted) return;
    if (g_shotFreeze) { g_shotFreeze = false; g_dbgFreeze = true; return; }      // (the next picture shows the last step, then nothing moves any more)
    IDirect3DSurface9 *bb = nullptr, *rt = nullptr, *sys = nullptr;
    if (SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb) {
        D3DSURFACE_DESC d; bb->GetDesc(&d);
        UINT w = d.Width, h = d.Height; while (w > 1920) { w /= 2; h /= 2; }
        RECT rc = {}, *from = nullptr;
        if (g_shotWanted == 2) {
            rc.left = std::max(0, std::min(g_crop[0], (int)d.Width - 16)); rc.top = std::max(0, std::min(g_crop[1], (int)d.Height - 16));
            w = std::max(16, std::min(g_crop[2], (int)d.Width - (int)rc.left)); h = std::max(16, std::min(g_crop[3], (int)d.Height - (int)rc.top));
            rc.right = rc.left + w; rc.bottom = rc.top + h; from = &rc;
        }
        if (SUCCEEDED(dev->CreateRenderTarget(w, h, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, nullptr)) &&
            SUCCEEDED(dev->StretchRect(bb, from, rt, nullptr, from ? D3DTEXF_NONE : D3DTEXF_LINEAR)) &&
            SUCCEEDED(dev->CreateOffscreenPlainSurface(w, h, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, nullptr)) && SUCCEEDED(dev->GetRenderTargetData(rt, sys))) {
            D3DLOCKED_RECT r;
            if (SUCCEEDED(sys->LockRect(&r, nullptr, D3DLOCK_READONLY))) {
                wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%lscap_%hs.bmp", g_modDir.c_str(), g_shotName);
                if (FILE* f = _wfopen(p, L"wb")) {
                    UINT row = (w * 3 + 3) & ~3u; std::vector<uint8_t> line(row);
                    BITMAPFILEHEADER fh = {0x4D42, (DWORD)(54 + row * h), 0, 0, 54}; BITMAPINFOHEADER ih = {40, (LONG)w, (LONG)h, 1, 24, 0, row * h, 0, 0, 0, 0};
                    fwrite(&fh, 14, 1, f); fwrite(&ih, 40, 1, f);
                    for (UINT y = h; y-- > 0;) { const uint8_t* s = (const uint8_t*)r.pBits + y * r.Pitch; for (UINT x = 0; x < w; ++x) memcpy(&line[x * 3], s + x * 4, 3); fwrite(line.data(), 1, row, f); }
                    fclose(f);
                }
                sys->UnlockRect();
            }
        }
        if (sys) sys->Release();
        if (rt) rt->Release();
        bb->Release();
    }
    InterlockedExchange(&g_shotWanted, 0);
}
